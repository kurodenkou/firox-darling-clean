// Grand Central Dispatch (libdispatch), implemented natively.
//
// Work items are guest blocks (copied with _Block_copy, invoked through the
// block's invoke pointer) or function/context pairs; they run on a pool of
// guest worker threads (start_guest_worker) through call_guest. The main
// queue is drained by the main thread in dispatch_main().
//
// Queues: global queues hand items straight to the pool. Private queues keep
// a FIFO with a running count and a barrier flag; a serial queue is one
// whose every item is a barrier. A queue whose target is a private queue
// runs its items as items of the target, so targeting serializes as in GCD.
// dispatch_sync runs the block on the calling thread once the queue lets it
// through.
//
// Sources: timers (one timer thread), DATA_ADD/OR/REPLACE, READ/WRITE and
// PROC exit (one epoll thread; dup'd fds, pidfds), SIGNAL (fed by
// deliver_signals), and MEMORYPRESSURE (never fires). Mach and vnode sources
// are not supported (dispatch_source_create returns NULL).
//
// dispatch_time_t follows Darwin: mach ticks (24 MHz, as mach_absolute_time),
// wall clock as negated nanoseconds (bits 63 and 62 set), continuous time
// with bit 63 set.
#include <sys/epoll.h>
#include <sys/ioctl.h>
#include <sys/syscall.h>
#include <fcntl.h>
#include <signal.h>
#include <time.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <climits>
#include <condition_variable>
#include <cstring>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

#include "cpu/cpu.h"
#include "darwin/process.h"
#include "log.h"
#include "thunks/thunks.h"

namespace boxarm {

namespace {

template <typename T = void>
T* gp(uint64_t v) {
    return reinterpret_cast<T*>(v);
}
uint64_t hp(const void* p) { return reinterpret_cast<uint64_t>(p); }

using Clock = std::chrono::steady_clock;
using Work = std::function<void()>;

constexpr uint64_t kTimeForever = ~0ull;
constexpr uint64_t kTimeMonoMask = 1ull << 63;
constexpr uint64_t kTimeWallMask = 1ull << 62;
constexpr uint64_t kWalltimeNow = ~1ull;
constexpr int kTimedOut = 49;  // KERN_OPERATION_TIMED_OUT

// --- time ------------------------------------------------------------------------------

int64_t clock_ns(clockid_t id) {
    timespec ts;
    ::clock_gettime(id, &ts);
    return int64_t(ts.tv_sec) * 1000000000 + ts.tv_nsec;
}
uint64_t now_ticks() { return uint64_t(clock_ns(CLOCK_MONOTONIC)) / 125 * 3; }  // as mach_absolute_time
int64_t ns_to_ticks(int64_t ns) { return ns < 0 ? -(-ns / 125 * 3) : ns / 125 * 3; }
int64_t ticks_to_ns(uint64_t t) { return int64_t(t / 3 * 125 + (t % 3) * 125 / 3); }

// nullopt = forever
std::optional<Clock::time_point> deadline(uint64_t t) {
    if (t == kTimeForever) return std::nullopt;
    if (t == 0) return Clock::now();
    if (int64_t(t) < 0) {
        if (t & kTimeWallMask) {
            const int64_t rt = clock_ns(CLOCK_REALTIME);
            const int64_t wall = t == kWalltimeNow ? rt : -int64_t(t);
            return Clock::now() + std::chrono::nanoseconds(wall - rt);
        }
        t &= ~kTimeMonoMask;
    }
    return Clock::time_point(std::chrono::nanoseconds(ticks_to_ns(t)));
}

// --- objects -------------------------------------------------------------------------------

constexpr uint64_t kObjMagic = 0x4843544150534944ull;  // "DISPATCH"
enum class Kind { Queue, Group, Semaphore, Source, Attr };

struct Queue;

struct Obj {
    uint64_t magic = kObjMagic;
    Kind kind;
    std::atomic<int> refs{1};
    uint64_t ctx = 0, finalizer = 0;
    Queue* target = nullptr;
    explicit Obj(Kind k) : kind(k) {}
    virtual ~Obj() = default;
};

struct SyncWait {
    std::mutex m;
    std::condition_variable cv;
    bool go = false, done = false;
};

struct Item {
    Work fn;
    bool barrier = false;
    // dispatch_sync: let the waiting thread run. Shared, because the main
    // queue waits on it for `done` after the waiter may have returned.
    std::shared_ptr<SyncWait> sync = nullptr;
};

struct Queue : Obj {
    std::string label;
    int width = 1;  // 1 serial, INT_MAX concurrent
    bool global = false, is_main = false;
    std::mutex mu;
    std::deque<Item> items;
    int running = 0;
    bool barrier_running = false;
    int suspended = 0;
    bool inactive = false;  // created inactive: dispatch_activate resumes it
    std::mutex specific_mu;
    std::unordered_map<uint64_t, uint64_t> specific;  // key -> context
    Queue() : Obj(Kind::Queue) {}
};

struct AttrObj : Obj {  // dispatch_queue_attr_make_initially_inactive & co.
    bool concurrent = false, inactive = false;
    AttrObj() : Obj(Kind::Attr) {}
};

struct Group : Obj {
    std::mutex mu;
    std::condition_variable cv;
    long count = 0;
    std::vector<std::pair<Queue*, Work>> notify;
    Group() : Obj(Kind::Group) {}
};

struct Semaphore : Obj {
    std::mutex mu;
    std::condition_variable cv;
    long value;
    long waiters = 0;
    explicit Semaphore(long v) : Obj(Kind::Semaphore), value(v) {}
};

enum class SrcType { DataAdd, DataOr, DataReplace, Read, Write, Signal, Timer, Proc, MemoryPressure, Vnode, MachSend,
                     MachRecv };

struct Handler {
    uint64_t block = 0;  // a copied block, or
    uint64_t fn = 0;     // a function called with the source's context
};

struct Source : Obj {
    SrcType type;
    uint64_t handle = 0, mask = 0;
    Queue* q = nullptr;
    std::mutex mu;
    uint64_t pending = 0, data = 0;
    bool scheduled = false, cancelled = false, activated = false, cancel_delivered = false;
    int suspended = 1;  // sources start suspended
    Handler event, cancel, reg;
    // timers
    uint64_t start = 0, interval = kTimeForever;
    uint64_t timer_id = 0;
    Clock::time_point next{};
    // read/write/proc
    int fd = -1;
    bool armed = false;
    Source() : Obj(Kind::Source) {}
};

Obj* obj_of(uint64_t h);

// --- the guest-visible cells ----------------------------------------------------------------

uint64_t g_main_cell = 0, g_concurrent_cell = 0;
std::unordered_map<uint64_t, SrcType> g_type_cells;
Queue* g_main_q = nullptr;
Queue* g_globals[4] = {};  // background, utility, default, user-initiated/interactive
std::thread::id g_main_thread;
long g_ncpu = 1;

uint64_t handle(Queue* q) {
    if (q == g_main_q && g_main_cell) return g_main_cell;
    return hp(q);
}

Obj* obj_of(uint64_t h) {
    if (h && h == g_main_cell) return g_main_q;
    auto* o = gp<Obj>(h);
    if (!o || o->magic != kObjMagic) fatal("libdispatch: %#lx is not a dispatch object", h);
    return o;
}

Queue* queue_of(uint64_t h) {
    Obj* o = obj_of(h);
    if (o->kind != Kind::Queue) fatal("libdispatch: %#lx is not a queue", h);
    return static_cast<Queue*>(o);
}

template <typename T, Kind K>
T* as(uint64_t h) {
    Obj* o = obj_of(h);
    if (o->kind != K) fatal("libdispatch: %#lx has the wrong type", h);
    return static_cast<T*>(o);
}

// --- current queue -------------------------------------------------------------------------------

thread_local std::vector<Queue*> t_queues;

struct CurrentQueue {
    explicit CurrentQueue(Queue* q) { t_queues.push_back(q); }
    ~CurrentQueue() { t_queues.pop_back(); }
};

Queue* current_queue() { return t_queues.empty() ? nullptr : t_queues.back(); }

// --- worker pool -----------------------------------------------------------------------------------

class Pool {
public:
    void submit(Work w) {
        bool spawn = false;
        {
            std::lock_guard lk(mu_);
            q_.push_back(std::move(w));
            if (idle_ + starting_ < static_cast<int>(q_.size()) && total_ < soft_limit()) {
                total_++;
                starting_++;
                spawn = true;
            } else {
                cv_.notify_one();
            }
            if (!watchdog_) {
                watchdog_ = true;
                std::thread([this] { watchdog(); }).detach();
            }
        }
        if (spawn) start_worker();
    }

private:
    static int soft_limit() { return std::max<int>(4, int(g_ncpu)); }
    static constexpr int kHardLimit = 255;

    void start_worker() {
        if (!start_guest_worker([this] { loop(); })) {
            std::lock_guard lk(mu_);
            total_--;
            starting_--;
            if (total_ == 0) fatal("libdispatch: cannot start a worker thread");
        }
    }

    void loop() {
        std::unique_lock lk(mu_);
        starting_--;
        for (;;) {
            idle_++;
            cv_.wait(lk, [&] { return !q_.empty(); });
            idle_--;
            Work w = std::move(q_.front());
            q_.pop_front();
            lk.unlock();
            const uint64_t pool = objc_pool_push();  // as GCD's threads: drained after each item
            w();
            w = nullptr;
            objc_pool_pop(pool);
            lk.lock();
            completed_++;
        }
    }

    // GCD adds threads when its workers block; here: work waiting, nobody
    // idle and nothing finished for a while means grow past the soft limit.
    void watchdog() {
        sigset_t all;
        sigfillset(&all);
        ::pthread_sigmask(SIG_BLOCK, &all, nullptr);
        uint64_t last = 0;
        for (;;) {
            std::this_thread::sleep_for(std::chrono::milliseconds(50));
            bool spawn = false;
            {
                std::lock_guard lk(mu_);
                if (!q_.empty() && idle_ == 0 && starting_ == 0 && completed_ == last && total_ < kHardLimit) {
                    total_++;
                    starting_++;
                    spawn = true;
                }
                last = completed_;
            }
            if (spawn) start_worker();
        }
    }

    std::mutex mu_;
    std::condition_variable cv_;
    std::deque<Work> q_;
    int idle_ = 0, starting_ = 0, total_ = 0;
    uint64_t completed_ = 0;
    bool watchdog_ = false;
};

Pool& pool() {
    static Pool* p = new Pool;  // never destroyed: workers outlive static teardown
    return *p;
}

// --- timers -------------------------------------------------------------------------------------------

class Timers {
public:
    uint64_t add(Clock::time_point when, Work fn) {
        std::lock_guard lk(mu_);
        const uint64_t id = ++seq_;
        timers_.emplace(std::make_pair(when, id), std::move(fn));
        when_[id] = when;
        if (!started_) {
            started_ = true;
            std::thread([this] { loop(); }).detach();
        }
        cv_.notify_one();
        return id;
    }
    void cancel(uint64_t id) {
        std::lock_guard lk(mu_);
        auto it = when_.find(id);
        if (it == when_.end()) return;
        timers_.erase({it->second, id});
        when_.erase(it);
    }

private:
    void loop() {
        sigset_t all;
        sigfillset(&all);
        ::pthread_sigmask(SIG_BLOCK, &all, nullptr);
        std::unique_lock lk(mu_);
        for (;;) {
            if (timers_.empty()) {
                cv_.wait(lk);
                continue;
            }
            auto first = timers_.begin();
            if (first->first.first > Clock::now()) {
                cv_.wait_until(lk, first->first.first);
                continue;
            }
            Work fn = std::move(first->second);
            when_.erase(first->first.second);
            timers_.erase(first);
            lk.unlock();
            fn();
            lk.lock();
        }
    }
    std::mutex mu_;
    std::condition_variable cv_;
    std::map<std::pair<Clock::time_point, uint64_t>, Work> timers_;
    std::unordered_map<uint64_t, Clock::time_point> when_;
    uint64_t seq_ = 0;
    bool started_ = false;
};

Timers& timers() {
    static Timers* t = new Timers;
    return *t;
}

// --- queues ----------------------------------------------------------------------------------------------

void enqueue(Queue* q, Item it);
void complete(Queue* q, bool barrier);

struct Launch {
    Item item;
    bool barrier;
};

// Under q->mu: takes every item the queue may start now.
void pump_locked(Queue* q, std::vector<Launch>& out) {
    while (!q->suspended && !q->items.empty() && !q->barrier_running) {
        Item& front = q->items.front();
        const bool barrier = front.barrier || q->width == 1;
        if (barrier) {
            if (q->running > 0) break;
            q->barrier_running = true;
        } else {
            q->running++;
        }
        out.push_back({std::move(front), barrier});
        q->items.pop_front();
    }
}

void run_on_target(Queue* q, Work fn) {
    Queue* t = q->target;
    if (!t || t->global) pool().submit(std::move(fn));
    else enqueue(t, Item{std::move(fn)});
}

void launch_all(Queue* q, std::vector<Launch>& out) {
    for (auto& l : out) {
        if (l.item.sync) {
            std::lock_guard lk(l.item.sync->m);
            l.item.sync->go = true;
            l.item.sync->cv.notify_all();
            continue;
        }
        run_on_target(q, [q, fn = std::move(l.item.fn), barrier = l.barrier] {
            {
                CurrentQueue cq(q);
                fn();
            }
            complete(q, barrier);
        });
    }
}

void complete(Queue* q, bool barrier) {
    std::vector<Launch> out;
    {
        std::lock_guard lk(q->mu);
        if (barrier) q->barrier_running = false;
        else q->running--;
        pump_locked(q, out);
    }
    launch_all(q, out);
}

std::mutex g_main_mu;
std::condition_variable g_main_cv;
std::deque<Item> g_main_items;

void enqueue(Queue* q, Item it) {
    if (q->is_main) {
        {
            std::lock_guard lk(g_main_mu);
            g_main_items.push_back(std::move(it));
        }
        g_main_cv.notify_all();
        return;
    }
    if (q->global) {
        pool().submit([q, fn = std::move(it.fn)] {
            CurrentQueue cq(q);
            fn();
        });
        return;
    }
    std::vector<Launch> out;
    {
        std::lock_guard lk(q->mu);
        q->items.push_back(std::move(it));
        pump_locked(q, out);
    }
    launch_all(q, out);
}

void async(Queue* q, Work fn, bool barrier = false) { enqueue(q, Item{std::move(fn), barrier}); }

void wait_go(SyncWait& w) {
    std::unique_lock lk(w.m);
    w.cv.wait(lk, [&] { return w.go; });
}

void sync(Queue* q, const Work& fn, bool barrier) {
    if (q->global) {
        CurrentQueue cq(q);
        fn();
        return;
    }
    if (q->is_main) {
        if (std::this_thread::get_id() == g_main_thread) {  // GCD would deadlock; just run it
            CurrentQueue cq(q);
            fn();
            return;
        }
        const auto w = std::make_shared<SyncWait>();
        enqueue(q, Item{nullptr, true, w});
        wait_go(*w);
        {
            CurrentQueue cq(q);
            fn();
        }
        std::lock_guard lk(w->m);
        w->done = true;
        w->cv.notify_all();
        return;
    }
    const auto w = std::make_shared<SyncWait>();
    const bool effective = barrier || q->width == 1;
    enqueue(q, Item{nullptr, barrier, w});
    wait_go(*w);
    {
        CurrentQueue cq(q);
        fn();
    }
    complete(q, effective);
}

void resume_queue(Queue* q) {
    std::vector<Launch> out;
    {
        std::lock_guard lk(q->mu);
        if (q->suspended == 0) fatal("libdispatch: over-resume of queue %s", q->label.c_str());
        q->suspended--;
        pump_locked(q, out);
    }
    launch_all(q, out);
}

// --- work from guest arguments ---------------------------------------------------------------------------

uint64_t invoke_of(uint64_t block) { return gp<uint64_t>(block)[2]; }

Work block_work(uint64_t block) {  // async: the block is copied and released after it runs
    const uint64_t b = block_copy(block);
    return [b] {
        call_guest(invoke_of(b), {b});
        block_release(b);
    };
}
Work block_now(uint64_t block) {  // sync: runs before the call returns
    return [block] { call_guest(invoke_of(block), {block}); };
}
Work fn_work(uint64_t ctx, uint64_t fn) {
    return [ctx, fn] { call_guest(fn, {ctx}); };
}

// --- dispatch_main / main queue -----------------------------------------------------------------------------

[[noreturn]] void drain_main_forever() {
    for (;;) {
        Item it;
        {
            std::unique_lock lk(g_main_mu);
            // Wake now and then: pending guest signals are delivered from here.
            g_main_cv.wait_for(lk, std::chrono::milliseconds(50), [] {
                return !g_main_items.empty() && !g_main_q->suspended;
            });
            if (g_main_items.empty() || g_main_q->suspended) {
                lk.unlock();
                poll_guest_signals();
                continue;
            }
            it = std::move(g_main_items.front());
            g_main_items.pop_front();
        }
        poll_guest_signals();
        if (it.sync) {
            std::unique_lock lk(it.sync->m);
            it.sync->go = true;
            it.sync->cv.notify_all();
            it.sync->cv.wait(lk, [&] { return it.sync->done; });
            continue;
        }
        CurrentQueue cq(g_main_q);
        it.fn();
    }
}

// --- groups, semaphores ---------------------------------------------------------------------------------------

void group_enter(Group* g) {
    std::lock_guard lk(g->mu);
    if (g->count++ == 0) g->refs++;  // a busy group stays alive, as in GCD
}

void group_leave(Group* g) {
    std::vector<std::pair<Queue*, Work>> notify;
    bool idle;
    {
        std::lock_guard lk(g->mu);
        if (--g->count < 0) fatal("libdispatch: unbalanced dispatch_group_leave");
        idle = g->count == 0;
        if (idle) notify.swap(g->notify);
    }
    g->cv.notify_all();
    for (auto& [q, w] : notify) async(q, std::move(w));
    if (idle && --g->refs == 0) {  // the caller released it while busy
        g->magic = 0;
        delete g;
    }
}

void group_notify(Group* g, Queue* q, Work w) {
    {
        std::lock_guard lk(g->mu);
        if (g->count > 0) {
            g->notify.emplace_back(q, std::move(w));
            return;
        }
    }
    async(q, std::move(w));
}

template <typename Pred>
bool wait_until(std::condition_variable& cv, std::unique_lock<std::mutex>& lk, uint64_t timeout, Pred pred) {
    const auto dl = deadline(timeout);
    if (!dl) {
        cv.wait(lk, pred);
        return true;
    }
    return cv.wait_until(lk, *dl, pred);
}

// --- sources --------------------------------------------------------------------------------------------------

std::mutex g_sig_mu;
std::vector<Source*> g_sig_sources[32];

int g_epoll = -1;
std::once_flag g_epoll_once;

void run_handler(Source* s, const Handler& h) {
    if (h.block) call_guest(invoke_of(h.block), {h.block});
    else if (h.fn) call_guest(h.fn, {s->ctx});
}

void deliver(Source* s);
void arm_fd(Source* s);

void schedule_locked(Source* s, bool& launch) {
    if (!s->scheduled && !s->cancelled && s->suspended == 0 && s->pending) {
        s->scheduled = true;
        launch = true;
    }
}

void fire(Source* s, uint64_t v) {
    bool launch = false;
    {
        std::lock_guard lk(s->mu);
        switch (s->type) {
        case SrcType::DataOr:
        case SrcType::Proc: s->pending |= v; break;
        case SrcType::DataReplace:
        case SrcType::Read:
        case SrcType::Write: s->pending = v; break;
        default: s->pending += v; break;
        }
        schedule_locked(s, launch);
    }
    if (launch) async(s->q, [s] { deliver(s); });
}

void deliver(Source* s) {
    {
        std::lock_guard lk(s->mu);
        if (s->cancelled) {
            s->scheduled = false;
            return;
        }
        s->data = s->pending;
        s->pending = 0;
    }
    run_handler(s, s->event);
    bool again = false;
    {
        std::lock_guard lk(s->mu);
        s->scheduled = false;
        schedule_locked(s, again);
    }
    if (again) async(s->q, [s] { deliver(s); });
    else if ((s->type == SrcType::Read || s->type == SrcType::Write) && !s->cancelled) arm_fd(s);
}

void epoll_loop() {
    sigset_t all;
    sigfillset(&all);
    ::pthread_sigmask(SIG_BLOCK, &all, nullptr);
    epoll_event ev[32];
    for (;;) {
        const int n = ::epoll_wait(g_epoll, ev, 32, -1);
        for (int i = 0; i < n; i++) {
            auto* s = static_cast<Source*>(ev[i].data.ptr);
            {
                std::lock_guard lk(s->mu);
                s->armed = false;
                if (s->cancelled) continue;
            }
            uint64_t v = 1;
            if (s->type == SrcType::Read) {
                int avail = 0;
                if (::ioctl(s->fd, FIONREAD, &avail) == 0) v = avail > 0 ? uint64_t(avail) : 1;
            } else if (s->type == SrcType::Write) {
                v = 65536;  // an estimate of the buffer space
            } else if (s->type == SrcType::Proc) {
                v = 0x80000000u & s->mask;  // NOTE_EXIT
                if (!v) continue;
            }
            fire(s, v);
        }
    }
}

void arm_fd(Source* s) {
    std::call_once(g_epoll_once, [] {
        g_epoll = ::epoll_create1(EPOLL_CLOEXEC);
        std::thread(epoll_loop).detach();
    });
    std::lock_guard lk(s->mu);
    if (s->cancelled || s->armed || s->fd < 0) return;
    epoll_event ev{};
    ev.events = (s->type == SrcType::Write ? EPOLLOUT : EPOLLIN) | EPOLLONESHOT;
    ev.data.ptr = s;
    if (::epoll_ctl(g_epoll, EPOLL_CTL_MOD, s->fd, &ev) != 0) ::epoll_ctl(g_epoll, EPOLL_CTL_ADD, s->fd, &ev);
    s->armed = true;
}

void timer_fired(Source* s, uint64_t id);

void arm_timer_locked(Source* s) {
    if (s->timer_id) timers().cancel(s->timer_id);
    s->timer_id = 0;
    if (s->cancelled || !s->activated || s->start == kTimeForever) return;
    const auto dl = deadline(s->start);
    if (!dl) return;
    s->next = *dl;
    const uint64_t id = timers().add(s->next, [s] { timer_fired(s, 0); });
    s->timer_id = id;
}

void timer_fired(Source* s, uint64_t) {
    uint64_t fires = 1;
    {
        std::lock_guard lk(s->mu);
        if (s->cancelled) return;
        s->timer_id = 0;
        if (s->interval != kTimeForever && s->interval > 0) {
            const auto iv = std::chrono::nanoseconds(s->interval);
            s->next += iv;
            const auto now = Clock::now();
            if (s->next <= now) {  // missed intervals count as fires
                const auto behind = (now - s->next) / iv + 1;
                fires += behind;
                s->next += iv * behind;
            }
            s->timer_id = timers().add(s->next, [s] { timer_fired(s, 0); });
        }
    }
    fire(s, fires);
}

void activate_source(Source* s) {  // first resume (s->mu not held)
    switch (s->type) {
    case SrcType::Timer: {
        std::lock_guard lk(s->mu);
        arm_timer_locked(s);
        break;
    }
    case SrcType::Read:
    case SrcType::Write:
    case SrcType::Proc: arm_fd(s); break;
    case SrcType::Signal: {
        const int dsig = int(s->handle);
        {
            std::lock_guard lk(g_sig_mu);
            g_sig_sources[dsig].push_back(s);
        }
        signal_source_watch(dsig, true);
        break;
    }
    default: break;
    }
}

void deliver_cancel(Source* s) {
    {
        std::lock_guard lk(s->mu);
        if (s->cancel_delivered || s->suspended) return;
        s->cancel_delivered = true;
    }
    if (s->cancel.block || s->cancel.fn) async(s->q, [s] { run_handler(s, s->cancel); });
}

void cancel_source(Source* s) {
    bool was_active;
    {
        std::lock_guard lk(s->mu);
        if (s->cancelled) return;
        s->cancelled = true;
        was_active = s->activated;
        if (s->timer_id) timers().cancel(s->timer_id);
        s->timer_id = 0;
        if (s->fd >= 0) {
            if (g_epoll >= 0) ::epoll_ctl(g_epoll, EPOLL_CTL_DEL, s->fd, nullptr);
            ::close(s->fd);
            s->fd = -1;
        }
    }
    if (s->type == SrcType::Signal && was_active) {
        {
            std::lock_guard lk(g_sig_mu);
            auto& v = g_sig_sources[s->handle];
            v.erase(std::remove(v.begin(), v.end(), s), v.end());
        }
        signal_source_watch(int(s->handle), false);
    }
    deliver_cancel(s);
}

void resume_source(Source* s) {
    bool activate = false, launch = false;
    {
        std::lock_guard lk(s->mu);
        if (s->suspended == 0) fatal("libdispatch: over-resume of a source");
        if (--s->suspended == 0) {
            if (!s->activated && !s->cancelled) {
                s->activated = true;
                activate = true;
            }
            schedule_locked(s, launch);
        }
    }
    if (activate) {
        if (s->reg.block || s->reg.fn) async(s->q, [s] { run_handler(s, s->reg); });
        activate_source(s);
    }
    if (launch) async(s->q, [s] { deliver(s); });
    if (s->cancelled) deliver_cancel(s);
}

Handler make_handler(uint64_t block, uint64_t fn) {
    Handler h;
    if (block) h.block = block_copy(block);
    h.fn = fn;
    return h;
}

void set_handler(Source* s, Handler Source::*which, Handler h) {
    Handler old;
    {
        std::lock_guard lk(s->mu);
        old = s->*which;
        s->*which = h;
    }
    if (old.block) block_release(old.block);
}

// --- thunks: objects ------------------------------------------------------------------------------------------

bool is_static(Obj* o) {
    if (o->kind != Kind::Queue) return false;
    auto* q = static_cast<Queue*>(o);
    return q->global || q->is_main;
}

void h_retain(CallCtx& c) {
    Obj* o = obj_of(c.arg(0));
    if (!is_static(o)) o->refs++;
    c.ret(0);
}

void h_release(CallCtx& c) {
    Obj* o = obj_of(c.arg(0));
    if (is_static(o)) return c.ret(0);
    if (--o->refs > 0) return c.ret(0);
    if (o->finalizer) call_guest(o->finalizer, {o->ctx});
    // Groups and semaphores go now; queues and sources may still be
    // referenced by work in flight, so they are kept.
    if (o->kind == Kind::Group || o->kind == Kind::Semaphore || o->kind == Kind::Attr) {
        o->magic = 0;
        delete o;
    }
    c.ret(0);
}

void h_set_context(CallCtx& c) {
    obj_of(c.arg(0))->ctx = c.arg(1);
    c.ret(0);
}
void h_get_context(CallCtx& c) { c.ret(obj_of(c.arg(0))->ctx); }
void h_set_finalizer_f(CallCtx& c) {
    obj_of(c.arg(0))->finalizer = c.arg(1);
    c.ret(0);
}

void h_suspend(CallCtx& c) {
    Obj* o = obj_of(c.arg(0));
    if (o->kind == Kind::Queue) {
        auto* q = static_cast<Queue*>(o);
        if (q->is_main) {
            std::lock_guard lk(g_main_mu);
            q->suspended++;
        } else if (!q->global) {
            std::lock_guard lk(q->mu);
            q->suspended++;
        }
    } else if (o->kind == Kind::Source) {
        auto* s = static_cast<Source*>(o);
        std::lock_guard lk(s->mu);
        s->suspended++;
    }
    c.ret(0);
}

void h_resume(CallCtx& c) {
    Obj* o = obj_of(c.arg(0));
    if (o->kind == Kind::Queue) {
        auto* q = static_cast<Queue*>(o);
        if (q->is_main) {
            {
                std::lock_guard lk(g_main_mu);
                if (q->suspended) q->suspended--;
            }
            g_main_cv.notify_all();
        } else if (!q->global) {
            resume_queue(q);
        }
    } else if (o->kind == Kind::Source) {
        resume_source(static_cast<Source*>(o));
    }
    c.ret(0);
}

void h_activate(CallCtx& c) {  // dispatch_activate: an inactive object starts
    Obj* o = obj_of(c.arg(0));
    if (o->kind == Kind::Queue) {
        auto* q = static_cast<Queue*>(o);
        bool resume = false;
        {
            std::lock_guard lk(q->mu);
            resume = q->inactive;
            q->inactive = false;
        }
        if (resume) resume_queue(q);
    } else if (o->kind == Kind::Source) {
        auto* s = static_cast<Source*>(o);
        bool resume;
        {
            std::lock_guard lk(s->mu);
            resume = !s->activated && s->suspended > 0;
        }
        if (resume) resume_source(s);
    }
    c.ret(0);
}

// --- thunks: queues -------------------------------------------------------------------------------------------

Queue* make_queue(const char* label, uint64_t attr, Queue* target) {
    auto* q = new Queue;
    q->label = label ? label : "";
    q->width = 1;
    bool inactive = false;
    if (attr == g_concurrent_cell && attr) {
        q->width = INT_MAX;
    } else if (attr) {
        auto* a = gp<AttrObj>(attr);
        if (a->magic == kObjMagic && a->kind == Kind::Attr) {
            if (a->concurrent) q->width = INT_MAX;
            inactive = a->inactive;
        }
    }
    q->target = target;
    if (inactive) {
        q->suspended = 1;
        q->inactive = true;
    }
    return q;
}

void h_queue_create(CallCtx& c) { c.ret(hp(make_queue(gp<const char>(c.arg(0)), c.arg(1), nullptr))); }
void h_queue_create_with_target(CallCtx& c) {
    c.ret(hp(make_queue(gp<const char>(c.arg(0)), c.arg(1), c.arg(2) ? queue_of(c.arg(2)) : nullptr)));
}
void h_workloop_create(CallCtx& c) { c.ret(hp(make_queue(gp<const char>(c.arg(0)), 0, nullptr))); }
void h_workloop_create_inactive(CallCtx& c) {
    Queue* q = make_queue(gp<const char>(c.arg(0)), 0, nullptr);
    q->suspended = 1;
    q->inactive = true;
    c.ret(hp(q));
}

AttrObj* attr_copy(uint64_t attr) {
    auto* a = new AttrObj;
    if (attr == g_concurrent_cell && attr) {
        a->concurrent = true;
    } else if (attr) {
        auto* old = gp<AttrObj>(attr);
        if (old->magic == kObjMagic && old->kind == Kind::Attr) {
            a->concurrent = old->concurrent;
            a->inactive = old->inactive;
        }
    }
    a->refs = 1 << 20;  // attrs are effectively immortal
    return a;
}
void h_attr_passthrough(CallCtx& c) { c.ret(c.arg(0)); }  // qos class, autorelease frequency
void h_attr_inactive(CallCtx& c) {
    AttrObj* a = attr_copy(c.arg(0));
    a->inactive = true;
    c.ret(hp(a));
}

void h_get_global_queue(CallCtx& c) {
    const long id = static_cast<long>(static_cast<int64_t>(c.arg(0)));
    int idx = 2;
    switch (id) {
    case 0x21:
    case 0x19:
    case 2: idx = 3; break;  // user-interactive / user-initiated / HIGH
    case 0x11:
    case -2: idx = 1; break;  // utility / LOW
    case 0x09:
    case INT16_MIN: idx = 0; break;  // background
    default: idx = 2; break;
    }
    c.ret(hp(g_globals[idx]));
}

void h_get_current_queue(CallCtx& c) {
    Queue* q = current_queue();
    if (!q) q = std::this_thread::get_id() == g_main_thread ? g_main_q : g_globals[2];
    c.ret(handle(q));
}

void h_queue_get_label(CallCtx& c) {
    Queue* q = c.arg(0) ? queue_of(c.arg(0)) : current_queue();
    if (!q) q = std::this_thread::get_id() == g_main_thread ? g_main_q : g_globals[2];
    c.ret(hp(q->label.c_str()));
}

void h_queue_get_qos_class(CallCtx& c) {
    if (c.arg(1)) *gp<int>(c.arg(1)) = 0;
    c.ret(0x15);  // QOS_CLASS_DEFAULT
}

void h_set_target_queue(CallCtx& c) {
    Obj* o = obj_of(c.arg(0));
    Queue* t = c.arg(1) ? queue_of(c.arg(1)) : nullptr;
    if (o->kind == Kind::Source) {
        auto* s = static_cast<Source*>(o);
        s->q = t ? t : g_globals[2];
    } else if (!is_static(o)) {
        o->target = (t && t != o) ? t : nullptr;
    }
    c.ret(0);
}

void h_queue_set_specific(CallCtx& c) {
    if (!c.arg(1)) return c.ret(0);
    Queue* q = queue_of(c.arg(0));
    std::lock_guard lk(q->specific_mu);
    if (c.arg(2)) q->specific[c.arg(1)] = c.arg(2);
    else q->specific.erase(c.arg(1));
    c.ret(0);
}

uint64_t specific_on_queue(Queue* q, uint64_t key) {
    if (!q || !key) return 0;
    std::lock_guard lk(q->specific_mu);
    auto it = q->specific.find(key);
    return it == q->specific.end() ? 0 : it->second;
}

void h_queue_get_specific(CallCtx& c) {
    c.ret(specific_on_queue(queue_of(c.arg(0)), c.arg(1)));
}

void h_get_specific(CallCtx& c) {
    const auto key = c.arg(0);
    auto* q = current_queue();
    for (int depth = 0; key && q && depth < 64; ++depth, q = q->target) {
        if (const auto value = specific_on_queue(q, key)) {
            c.ret(value);
            return;
        }
    }
    c.ret(0);
}

bool on_queue(Queue* q) {
    if (q == g_main_q && std::this_thread::get_id() == g_main_thread) return true;
    for (auto it = t_queues.rbegin(); it != t_queues.rend(); ++it)
        for (Queue* x = *it; x; x = x->target)
            if (x == q) return true;
    return false;
}
void h_assert_queue(CallCtx& c) {
    Queue* q = queue_of(c.arg(0));
    if (!on_queue(q)) fatal("BUG IN CLIENT OF LIBDISPATCH: assertion failed: block not running on queue %s",
                            q->label.c_str());
    c.ret(0);
}
void h_assert_queue_not(CallCtx& c) {
    Queue* q = queue_of(c.arg(0));
    if (on_queue(q)) fatal("BUG IN CLIENT OF LIBDISPATCH: assertion failed: block running on queue %s",
                           q->label.c_str());
    c.ret(0);
}

void h_async(CallCtx& c) {
    async(queue_of(c.arg(0)), block_work(c.arg(1)));
    c.ret(0);
}
void h_async_f(CallCtx& c) {
    async(queue_of(c.arg(0)), fn_work(c.arg(1), c.arg(2)));
    c.ret(0);
}
void h_barrier_async(CallCtx& c) {
    async(queue_of(c.arg(0)), block_work(c.arg(1)), true);
    c.ret(0);
}
void h_barrier_async_f(CallCtx& c) {
    async(queue_of(c.arg(0)), fn_work(c.arg(1), c.arg(2)), true);
    c.ret(0);
}
void h_sync(CallCtx& c) {
    sync(queue_of(c.arg(0)), block_now(c.arg(1)), false);
    c.ret(0);
}
void h_sync_f(CallCtx& c) {
    sync(queue_of(c.arg(0)), fn_work(c.arg(1), c.arg(2)), false);
    c.ret(0);
}
void h_barrier_sync(CallCtx& c) {
    sync(queue_of(c.arg(0)), block_now(c.arg(1)), true);
    c.ret(0);
}
void h_barrier_sync_f(CallCtx& c) {
    sync(queue_of(c.arg(0)), fn_work(c.arg(1), c.arg(2)), true);
    c.ret(0);
}

void after(uint64_t when, Queue* q, Work w) {
    const auto dl = deadline(when);
    if (!dl) return;  // FOREVER: never
    if (*dl <= Clock::now()) return async(q, std::move(w));
    timers().add(*dl, [q, w = std::move(w)]() mutable { async(q, std::move(w)); });
}
void h_after(CallCtx& c) {
    after(c.arg(0), queue_of(c.arg(1)), block_work(c.arg(2)));
    c.ret(0);
}
void h_after_f(CallCtx& c) {
    after(c.arg(0), queue_of(c.arg(1)), fn_work(c.arg(2), c.arg(3)));
    c.ret(0);
}

thread_local bool t_in_apply = false;

void apply(size_t n, uint64_t qh, const std::function<void(size_t)>& body) {
    if (n == 0) return;
    Queue* q = qh ? queue_of(qh) : nullptr;  // NULL = DISPATCH_APPLY_AUTO
    const bool parallel = n > 1 && !t_in_apply && (!q || q->global || q->width > 1);
    if (!parallel) {
        for (size_t i = 0; i < n; i++) body(i);
        return;
    }
    struct State {
        std::atomic<size_t> next{0};
        std::mutex m;
        std::condition_variable cv;
        int active = 0;
    };
    auto st = std::make_shared<State>();
    const int helpers = int(std::min<size_t>(n, size_t(g_ncpu))) - 1;
    st->active = helpers + 1;
    auto run = [st, n, &body] {
        const bool outer = t_in_apply;
        t_in_apply = true;
        for (size_t i; (i = st->next.fetch_add(1)) < n;) body(i);
        t_in_apply = outer;
        std::lock_guard lk(st->m);
        if (--st->active == 0) st->cv.notify_all();
    };
    for (int i = 0; i < helpers; i++) pool().submit(run);
    run();
    std::unique_lock lk(st->m);
    st->cv.wait(lk, [&] { return st->active == 0; });
}
void h_apply(CallCtx& c) {
    const uint64_t b = c.arg(2);
    apply(c.arg(0), c.arg(1), [b](size_t i) { call_guest(invoke_of(b), {b, i}); });
    c.ret(0);
}
void h_apply_f(CallCtx& c) {
    const uint64_t ctx = c.arg(2), fn = c.arg(3);
    apply(c.arg(0), c.arg(1), [ctx, fn](size_t i) { call_guest(fn, {ctx, i}); });
    c.ret(0);
}

// dispatch_once: the predicate is a long; Darwin's inline fast path tests
// for ~0 (done).
std::mutex g_once_mu;
std::condition_variable g_once_cv;
void once(uint64_t pred, const Work& w) {
    auto* p = gp<uint64_t>(pred);
    if (__atomic_load_n(p, __ATOMIC_ACQUIRE) == ~0ull) return;
    uint64_t expected = 0;
    if (__atomic_compare_exchange_n(p, &expected, 1, false, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
        w();
        {
            std::lock_guard lk(g_once_mu);
            __atomic_store_n(p, ~0ull, __ATOMIC_RELEASE);
        }
        g_once_cv.notify_all();
        return;
    }
    std::unique_lock lk(g_once_mu);
    g_once_cv.wait(lk, [&] { return __atomic_load_n(p, __ATOMIC_ACQUIRE) == ~0ull; });
}
void h_once(CallCtx& c) {
    once(c.arg(0), block_now(c.arg(1)));
    c.ret(0);
}
void h_once_f(CallCtx& c) {
    once(c.arg(0), fn_work(c.arg(1), c.arg(2)));
    c.ret(0);
}

void h_main(CallCtx& c) {
    (void)c;
    if (std::this_thread::get_id() != g_main_thread) fatal("dispatch_main() called off the main thread");
    drain_main_forever();
}

// --- thunks: groups, semaphores --------------------------------------------------------------------------------

void h_group_create(CallCtx& c) { c.ret(hp(new Group)); }
void h_group_enter(CallCtx& c) {
    group_enter(as<Group, Kind::Group>(c.arg(0)));
    c.ret(0);
}
void h_group_leave(CallCtx& c) {
    group_leave(as<Group, Kind::Group>(c.arg(0)));
    c.ret(0);
}
void h_group_wait(CallCtx& c) {
    Group* g = as<Group, Kind::Group>(c.arg(0));
    std::unique_lock lk(g->mu);
    c.ret(wait_until(g->cv, lk, c.arg(1), [&] { return g->count == 0; }) ? 0 : kTimedOut);
}
void group_async(Group* g, Queue* q, Work w) {
    group_enter(g);
    async(q, [g, w = std::move(w)] {
        w();
        group_leave(g);
    });
}
void h_group_async(CallCtx& c) {
    group_async(as<Group, Kind::Group>(c.arg(0)), queue_of(c.arg(1)), block_work(c.arg(2)));
    c.ret(0);
}
void h_group_async_f(CallCtx& c) {
    group_async(as<Group, Kind::Group>(c.arg(0)), queue_of(c.arg(1)), fn_work(c.arg(2), c.arg(3)));
    c.ret(0);
}
void h_group_notify(CallCtx& c) {
    group_notify(as<Group, Kind::Group>(c.arg(0)), queue_of(c.arg(1)), block_work(c.arg(2)));
    c.ret(0);
}
void h_group_notify_f(CallCtx& c) {
    group_notify(as<Group, Kind::Group>(c.arg(0)), queue_of(c.arg(1)), fn_work(c.arg(2), c.arg(3)));
    c.ret(0);
}

void h_semaphore_create(CallCtx& c) {
    const long v = static_cast<long>(c.arg(0));
    c.ret(v < 0 ? 0 : hp(new Semaphore(v)));
}
void h_semaphore_wait(CallCtx& c) {
    Semaphore* s = as<Semaphore, Kind::Semaphore>(c.arg(0));
    std::unique_lock lk(s->mu);
    s->waiters++;
    const bool ok = wait_until(s->cv, lk, c.arg(1), [&] { return s->value > 0; });
    s->waiters--;
    if (!ok) return c.ret(kTimedOut);
    s->value--;
    c.ret(0);
}
void h_semaphore_signal(CallCtx& c) {
    Semaphore* s = as<Semaphore, Kind::Semaphore>(c.arg(0));
    bool woke;
    {
        std::lock_guard lk(s->mu);
        s->value++;
        woke = s->waiters > 0;
    }
    s->cv.notify_one();
    c.ret(woke ? 1 : 0);
}

// --- thunks: time -----------------------------------------------------------------------------------------------

void h_time(CallCtx& c) {
    const uint64_t when = c.arg(0);
    const int64_t delta = static_cast<int64_t>(c.arg(1));
    if (when == kTimeForever) return c.ret(kTimeForever);
    if (int64_t(when) < 0) {
        if (when & kTimeWallMask) {
            int64_t ns = (when == kWalltimeNow ? clock_ns(CLOCK_REALTIME) : -int64_t(when)) + delta;
            if (ns < 2) ns = 2;
            return c.ret(static_cast<uint64_t>(-ns));
        }
        int64_t t = int64_t(when & ~kTimeMonoMask);
        if (t == 0) t = int64_t(now_ticks());
        t += ns_to_ticks(delta);
        if (t < 1) t = 1;
        return c.ret(uint64_t(t) | kTimeMonoMask);
    }
    const int64_t t = int64_t(when ? when : now_ticks()) + ns_to_ticks(delta);
    if (t >= int64_t(kTimeWallMask)) return c.ret(kTimeForever);
    c.ret(t < 1 ? 1 : uint64_t(t));
}

void h_walltime(CallCtx& c) {
    int64_t ns;
    if (const auto* ts = gp<const timespec>(c.arg(0))) ns = int64_t(ts->tv_sec) * 1000000000 + ts->tv_nsec;
    else ns = clock_ns(CLOCK_REALTIME);
    ns += static_cast<int64_t>(c.arg(1));
    if (ns < 2) ns = 2;
    c.ret(static_cast<uint64_t>(-ns));
}

// --- thunks: sources -------------------------------------------------------------------------------------------

void h_source_create(CallCtx& c) {
    auto it = g_type_cells.find(c.arg(0));
    if (it == g_type_cells.end()) return c.ret(0);
    const SrcType type = it->second;
    if (type == SrcType::Vnode || type == SrcType::MachSend || type == SrcType::MachRecv) {
        BOXARM_INFO("dispatch_source_create: vnode and Mach port sources are not supported");
        return c.ret(0);
    }
    auto* s = new Source;
    s->type = type;
    s->handle = c.arg(1);
    s->mask = c.arg(2);
    s->q = c.arg(3) ? queue_of(c.arg(3)) : g_globals[2];
    switch (type) {
    case SrcType::Read:
    case SrcType::Write:
        s->fd = ::fcntl(int(s->handle), F_DUPFD_CLOEXEC, 0);  // one epoll registration per source
        if (s->fd < 0) {
            delete s;
            return c.ret(0);
        }
        break;
    case SrcType::Proc:
        s->fd = static_cast<int>(::syscall(SYS_pidfd_open, pid_t(s->handle), 0));
        if (s->fd < 0) {
            delete s;
            return c.ret(0);
        }
        break;
    case SrcType::Signal:
        if (s->handle < 1 || s->handle > 31) {
            delete s;
            return c.ret(0);
        }
        break;
    default: break;
    }
    c.ret(hp(s));
}

Source* src(uint64_t h) { return as<Source, Kind::Source>(h); }

void h_source_set_event_handler(CallCtx& c) {
    set_handler(src(c.arg(0)), &Source::event, make_handler(c.arg(1), 0));
    c.ret(0);
}
void h_source_set_event_handler_f(CallCtx& c) {
    set_handler(src(c.arg(0)), &Source::event, make_handler(0, c.arg(1)));
    c.ret(0);
}
void h_source_set_cancel_handler(CallCtx& c) {
    set_handler(src(c.arg(0)), &Source::cancel, make_handler(c.arg(1), 0));
    c.ret(0);
}
void h_source_set_cancel_handler_f(CallCtx& c) {
    set_handler(src(c.arg(0)), &Source::cancel, make_handler(0, c.arg(1)));
    c.ret(0);
}
void h_source_set_registration_handler(CallCtx& c) {
    set_handler(src(c.arg(0)), &Source::reg, make_handler(c.arg(1), 0));
    c.ret(0);
}
void h_source_set_registration_handler_f(CallCtx& c) {
    set_handler(src(c.arg(0)), &Source::reg, make_handler(0, c.arg(1)));
    c.ret(0);
}
void h_source_cancel(CallCtx& c) {
    cancel_source(src(c.arg(0)));
    c.ret(0);
}
void h_source_testcancel(CallCtx& c) {
    Source* s = src(c.arg(0));
    std::lock_guard lk(s->mu);
    c.ret(s->cancelled ? 1 : 0);
}
void h_source_get_handle(CallCtx& c) { c.ret(src(c.arg(0))->handle); }
void h_source_get_mask(CallCtx& c) { c.ret(src(c.arg(0))->mask); }
void h_source_get_data(CallCtx& c) {
    Source* s = src(c.arg(0));
    std::lock_guard lk(s->mu);
    c.ret(s->data);
}
void h_source_merge_data(CallCtx& c) {
    Source* s = src(c.arg(0));
    if (s->type == SrcType::DataAdd || s->type == SrcType::DataOr || s->type == SrcType::DataReplace)
        fire(s, c.arg(1));
    c.ret(0);
}
void h_source_set_timer(CallCtx& c) {
    Source* s = src(c.arg(0));
    if (s->type != SrcType::Timer) return c.ret(0);
    std::lock_guard lk(s->mu);
    s->start = c.arg(1);
    s->interval = c.arg(2);
    s->pending = 0;
    arm_timer_locked(s);
    c.ret(0);
}

void add(ThunkManager& m, const char* name, ThunkHandler h, bool raw = false) {
    ThunkDef d;
    d.name = name;
    d.handler = h;
    d.raw_name = raw;
    m.add(std::move(d));
}

Queue* make_static(const char* label, int width, bool global, bool is_main) {
    auto* q = new Queue;
    q->label = label;
    q->width = width;
    q->global = global;
    q->is_main = is_main;
    q->refs = 1 << 30;
    return q;
}

}  // namespace

void signal_sources_fire(int dsig) {
    std::vector<Source*> list;
    {
        std::lock_guard lk(g_sig_mu);
        if (dsig > 0 && dsig < 32) list = g_sig_sources[dsig];
    }
    for (Source* s : list) fire(s, 1);
}

void register_dispatch(ThunkManager& m) {
    g_main_thread = std::this_thread::get_id();
    g_ncpu = std::max(1L, ::sysconf(_SC_NPROCESSORS_ONLN));
    g_main_q = make_static("com.apple.main-thread", 1, false, true);
    g_globals[0] = make_static("com.apple.root.background-qos", INT_MAX, true, false);
    g_globals[1] = make_static("com.apple.root.utility-qos", INT_MAX, true, false);
    g_globals[2] = make_static("com.apple.root.default-qos", INT_MAX, true, false);
    g_globals[3] = make_static("com.apple.root.user-initiated-qos", INT_MAX, true, false);

    m.add_data({"_dispatch_main_q", 128, [](void* p) { g_main_cell = hp(p); }});
    m.add_data({"_dispatch_queue_attr_concurrent", 64, [](void* p) { g_concurrent_cell = hp(p); }});
    static const std::pair<const char*, SrcType> kTypes[] = {
        {"_dispatch_source_type_data_add", SrcType::DataAdd},
        {"_dispatch_source_type_data_or", SrcType::DataOr},
        {"_dispatch_source_type_data_replace", SrcType::DataReplace},
        {"_dispatch_source_type_read", SrcType::Read},
        {"_dispatch_source_type_write", SrcType::Write},
        {"_dispatch_source_type_signal", SrcType::Signal},
        {"_dispatch_source_type_timer", SrcType::Timer},
        {"_dispatch_source_type_proc", SrcType::Proc},
        {"_dispatch_source_type_memorypressure", SrcType::MemoryPressure},
        {"_dispatch_source_type_vnode", SrcType::Vnode},
        {"_dispatch_source_type_mach_send", SrcType::MachSend},
        {"_dispatch_source_type_mach_recv", SrcType::MachRecv},
    };
    // One init function per type (data-cell inits take no context).
#define TYPE_INIT(i) [](void* p) { g_type_cells[hp(p)] = kTypes[i].second; }
    void (*inits[])(void*) = {TYPE_INIT(0), TYPE_INIT(1), TYPE_INIT(2), TYPE_INIT(3),  TYPE_INIT(4),  TYPE_INIT(5),
                              TYPE_INIT(6), TYPE_INIT(7), TYPE_INIT(8), TYPE_INIT(9), TYPE_INIT(10), TYPE_INIT(11)};
#undef TYPE_INIT
    for (size_t i = 0; i < std::size(kTypes); i++) m.add_data({kTypes[i].first, 64, inits[i]});

    add(m, "dispatch_retain", h_retain);
    add(m, "dispatch_release", h_release);
    add(m, "dispatch_set_context", h_set_context);
    add(m, "dispatch_get_context", h_get_context);
    add(m, "dispatch_set_finalizer_f", h_set_finalizer_f);
    add(m, "dispatch_suspend", h_suspend);
    add(m, "dispatch_resume", h_resume);
    add(m, "dispatch_activate", h_activate);
    add(m, "dispatch_set_target_queue", h_set_target_queue);
    add(m, "dispatch_set_qos_class_floor", h_attr_passthrough);

    add(m, "dispatch_queue_create", h_queue_create);
    add(m, "dispatch_queue_create_with_target", h_queue_create_with_target);
    add(m, "_dispatch_queue_create_with_target$V2", h_queue_create_with_target, true);
    add(m, "dispatch_workloop_create", h_workloop_create);
    add(m, "dispatch_workloop_create_inactive", h_workloop_create_inactive);
    add(m, "dispatch_queue_attr_make_with_qos_class", h_attr_passthrough);
    add(m, "dispatch_queue_attr_make_with_autorelease_frequency", h_attr_passthrough);
    add(m, "dispatch_queue_attr_make_initially_inactive", h_attr_inactive);
    add(m, "dispatch_get_global_queue", h_get_global_queue);
    add(m, "dispatch_get_current_queue", h_get_current_queue);
    add(m, "dispatch_queue_get_label", h_queue_get_label);
    add(m, "dispatch_queue_get_qos_class", h_queue_get_qos_class);
    add(m, "dispatch_queue_set_specific", h_queue_set_specific);
    add(m, "dispatch_queue_get_specific", h_queue_get_specific);
    add(m, "dispatch_get_specific", h_get_specific);
    add(m, "dispatch_assert_queue", h_assert_queue);
    add(m, "_dispatch_assert_queue$V2", h_assert_queue, true);
    add(m, "dispatch_assert_queue_barrier", h_assert_queue);
    add(m, "dispatch_assert_queue_not", h_assert_queue_not);
    add(m, "_dispatch_assert_queue_not$V2", h_assert_queue_not, true);

    add(m, "dispatch_async", h_async);
    add(m, "dispatch_async_f", h_async_f);
    add(m, "dispatch_barrier_async", h_barrier_async);
    add(m, "dispatch_barrier_async_f", h_barrier_async_f);
    add(m, "dispatch_sync", h_sync);
    add(m, "dispatch_sync_f", h_sync_f);
    add(m, "dispatch_async_and_wait", h_sync);
    add(m, "dispatch_async_and_wait_f", h_sync_f);
    add(m, "dispatch_barrier_sync", h_barrier_sync);
    add(m, "dispatch_barrier_sync_f", h_barrier_sync_f);
    add(m, "dispatch_barrier_async_and_wait", h_barrier_sync);
    add(m, "dispatch_barrier_async_and_wait_f", h_barrier_sync_f);
    add(m, "dispatch_after", h_after);
    add(m, "dispatch_after_f", h_after_f);
    add(m, "dispatch_apply", h_apply);
    add(m, "dispatch_apply_f", h_apply_f);
    add(m, "dispatch_once", h_once);
    add(m, "dispatch_once_f", h_once_f);
    add(m, "dispatch_main", h_main);

    add(m, "dispatch_group_create", h_group_create);
    add(m, "dispatch_group_enter", h_group_enter);
    add(m, "dispatch_group_leave", h_group_leave);
    add(m, "dispatch_group_wait", h_group_wait);
    add(m, "dispatch_group_async", h_group_async);
    add(m, "dispatch_group_async_f", h_group_async_f);
    add(m, "dispatch_group_notify", h_group_notify);
    add(m, "dispatch_group_notify_f", h_group_notify_f);
    add(m, "dispatch_semaphore_create", h_semaphore_create);
    add(m, "dispatch_semaphore_wait", h_semaphore_wait);
    add(m, "dispatch_semaphore_signal", h_semaphore_signal);

    add(m, "dispatch_time", h_time);
    add(m, "dispatch_walltime", h_walltime);

    add(m, "dispatch_source_create", h_source_create);
    add(m, "dispatch_source_set_event_handler", h_source_set_event_handler);
    add(m, "dispatch_source_set_event_handler_f", h_source_set_event_handler_f);
    add(m, "dispatch_source_set_cancel_handler", h_source_set_cancel_handler);
    add(m, "dispatch_source_set_cancel_handler_f", h_source_set_cancel_handler_f);
    add(m, "dispatch_source_set_registration_handler", h_source_set_registration_handler);
    add(m, "dispatch_source_set_registration_handler_f", h_source_set_registration_handler_f);
    add(m, "dispatch_source_cancel", h_source_cancel);
    add(m, "dispatch_source_testcancel", h_source_testcancel);
    add(m, "dispatch_source_get_handle", h_source_get_handle);
    add(m, "dispatch_source_get_mask", h_source_get_mask);
    add(m, "dispatch_source_get_data", h_source_get_data);
    add(m, "dispatch_source_merge_data", h_source_merge_data);
    add(m, "dispatch_source_set_timer", h_source_set_timer);
}

}  // namespace boxarm
