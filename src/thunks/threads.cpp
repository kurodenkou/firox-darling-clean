// Guest threads.
//
// Every guest pthread is a host thread running its own Cpu: guest addresses
// are host addresses, so threads share memory for free, and synchronization
// maps onto host primitives (glibc mutexes and condition variables kept
// inside, or hung off, Darwin's larger objects; futexes for os_unfair_lock
// and __ulock). Dynarmic instances share one exclusive monitor, and ARMv8.1
// atomics are emulated with host atomics (see cpu.cpp).
//
// pthread_t is a pointer to a ThreadRec. Thread-specific data uses host keys
// (one guest thread = one host thread); destructors are guest code run at
// thread exit. Thread-local variables (__thread / thread_local) go through
// _tlv_bootstrap, which every TLV descriptor's thunk is bound to: it returns
// this thread's copy of the image's template plus the variable's offset.
#include <linux/futex.h>
#include <sched.h>
#include <signal.h>
#include <sys/mman.h>
#include <sys/syscall.h>
#include <time.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <climits>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <memory>
#include <mutex>
#include <vector>

#include "cpu/cpu.h"
#include "darwin/abi.h"
#include "darwin/process.h"
#include "log.h"
#include "thunks/thunks.h"

namespace boxarm {

namespace {

namespace dw = darwin;

template <typename T = void>
T* gp(uint64_t v) {
    return reinterpret_cast<T*>(v);
}
uint64_t hp(const void* p) { return reinterpret_cast<uint64_t>(p); }
uint64_t sext32(int v) { return static_cast<uint64_t>(static_cast<int64_t>(v)); }

constexpr uint64_t kPage = 4096;
constexpr uint64_t kDefaultStack = 512ull << 10;  // Darwin's secondary-thread default
constexpr uint64_t kMinStack = 16ull << 10;
constexpr uint64_t kDefaultGuard = 16ull << 10;
constexpr int kDJoinable = 1, kDDetached = 2;  // Darwin PTHREAD_CREATE_*

// Darwin errno values used directly.
constexpr int kDEINVAL = 22, kDESRCH = 3, kDEDEADLK = 11, kDEAGAIN = 35, kDENOMEM = 12;

// --- thread records ----------------------------------------------------------

constexpr uint64_t kThreadMagic = 0x44524854584f42ull;  // "BOXTHRD"

struct ThreadRec {
    uint64_t tsd[256] = {};  // Darwin TSD block (TPIDRRO_EL0); slot 0 = self
    uint64_t magic = kThreadMagic;
    bool is_main = false;
    pthread_t host{};
    pid_t tid = 0;
    uint64_t start = 0, arg = 0, result = 0;
    uint64_t stack_lo = 0, stack_size = 0;  // usable guest stack
    void* stack_map = nullptr;              // our mapping (nullptr: caller's stack)
    size_t stack_map_size = 0;
    std::unique_ptr<Cpu> cpu;
    std::vector<uint8_t*> tlv;                            // by TLV key - 1
    std::vector<std::pair<uint64_t, uint64_t>> tlv_dtors;  // _tlv_atexit (fn, obj)

    std::mutex mu;
    std::condition_variable cv;
    bool finished = false;
    bool detached = false;
    bool joined = false;
};

Process* g_proc = nullptr;
std::atomic<int> g_live{0};  // secondary guest threads not yet finished
std::mutex g_live_mu;
std::condition_variable g_live_cv;
std::atomic<bool> g_main_exited{false};
uint64_t g_exit_stub = 0;  // pthread_exit thunk: where start routines return to
ThreadRec* g_main = nullptr;
thread_local ThreadRec* t_self = nullptr;

ThreadRec* self() {
    if (!t_self) {
        // The main thread (or a host thread we did not create): adopt it.
        auto* r = new ThreadRec;
        r->host = ::pthread_self();
        r->tid = static_cast<pid_t>(::syscall(SYS_gettid));
        if (Cpu* c = current_thread().cpu) {
            // Keep using the TSD block the thread already has.
            if (c->tpidrro_el0()) std::memcpy(r->tsd, gp<uint64_t>(c->tpidrro_el0()), 8);
        }
        r->tsd[0] = hp(r);
        r->tsd[3] = static_cast<uint64_t>(r->tid);
        t_self = r;
    }
    return t_self;
}

ThreadRec* rec(uint64_t t) {
    auto* r = gp<ThreadRec>(t);
    if (!r || r->magic != kThreadMagic) return nullptr;
    return r;
}

void free_thread(ThreadRec* r) {
    if (r->stack_map) ::munmap(r->stack_map, r->stack_map_size);
    r->magic = 0;
    delete r;
}

// --- thread-specific data ----------------------------------------------------

std::mutex g_keys_mu;
std::vector<uint64_t> g_key_dtors;  // by host key

// --- thread-local variables --------------------------------------------------

std::vector<const macho::LoadedImage*> g_tlv_images;  // by key - 1

uint8_t* tlv_block(ThreadRec* r, uint64_t key) {
    if (key == 0 || key > g_tlv_images.size()) fatal("bad thread-local variable key %lu", key);
    if (r->tlv.size() < key) r->tlv.resize(key, nullptr);
    uint8_t*& b = r->tlv[key - 1];
    if (!b) {
        const macho::LoadedImage* img = g_tlv_images[key - 1];
        const size_t size = std::max<uint64_t>(img->tlv_size, 16);
        b = static_cast<uint8_t*>(std::aligned_alloc(64, (size + 63) & ~size_t(63)));
        if (!b) fatal("out of memory for thread-local variables");
        std::memcpy(b, gp(img->tlv_template), img->tlv_init_size);
        std::memset(b + img->tlv_init_size, 0, size - img->tlv_init_size);
    }
    return b;
}

// Thread exit: TLV destructors (C++ thread_local), then TSD destructors, as
// Darwin's libpthread does.
void run_exit_hooks(ThreadRec* r) {
    while (!r->tlv_dtors.empty()) {
        auto list = std::move(r->tlv_dtors);
        r->tlv_dtors.clear();
        for (auto it = list.rbegin(); it != list.rend(); ++it) call_guest(it->first, {it->second});
    }
    for (int round = 0; round < 4; round++) {  // PTHREAD_DESTRUCTOR_ITERATIONS
        std::vector<std::pair<uint64_t, uint64_t>> todo;  // (destructor, value)
        {
            std::lock_guard lk(g_keys_mu);
            for (size_t k = 0; k < g_key_dtors.size(); k++) {
                if (!g_key_dtors[k]) continue;
                void* v = ::pthread_getspecific(pthread_key_t(k));
                if (!v) continue;
                ::pthread_setspecific(pthread_key_t(k), nullptr);
                todo.emplace_back(g_key_dtors[k], hp(v));
            }
        }
        if (todo.empty()) break;
        for (auto [fn, v] : todo) call_guest(fn, {v});
    }
    for (uint8_t* b : r->tlv) std::free(b);
    r->tlv.clear();
}

// --- thread start/exit -------------------------------------------------------

void* thread_main(void* p) {
    auto* r = static_cast<ThreadRec*>(p);
    {
        std::lock_guard lk(r->mu);
        r->host = ::pthread_self();
    }
    t_self = r;
    r->tid = static_cast<pid_t>(::syscall(SYS_gettid));
    r->tsd[3] = static_cast<uint64_t>(r->tid);
    r->cpu = g_proc->new_cpu(64u << 20);
    Cpu& cpu = *r->cpu;
    cpu.tpidrro_el0() = hp(r->tsd);
    cpu.set_sp((r->stack_lo + r->stack_size) & ~uint64_t(15));
    cpu.set_reg(0, r->arg);
    cpu.set_reg(30, g_exit_stub);  // returning from the start routine = pthread_exit(x0)
    cpu.set_pc(r->start);

    GuestThread& t = current_thread();
    t = GuestThread{};
    t.proc = g_proc;
    t.cpu = &cpu;
    cpu.run();  // until pthread_exit (directly or by returning)
    t.exiting = false;
    run_exit_hooks(r);
    t = GuestThread{};
    g_proc->release_thread_cpus();
    r->cpu.reset();

    bool free_now;
    {
        std::lock_guard lk(r->mu);
        r->finished = true;
        free_now = r->detached;
    }
    r->cv.notify_all();
    t_self = nullptr;
    if (free_now) free_thread(r);
    {
        std::lock_guard lk(g_live_mu);
        g_live--;
    }
    g_live_cv.notify_all();
    return nullptr;
}

// Host-driven guest threads (libdispatch workers): a guest stack, TSD and a
// Cpu to call guest code from, but no start routine of their own.
std::atomic<int> g_workers{0};

struct WorkerStart {
    ThreadRec* rec;
    std::function<void()> body;
};

void* worker_main(void* p) {
    std::unique_ptr<WorkerStart> ws(static_cast<WorkerStart*>(p));
    ThreadRec* r = ws->rec;
    {
        std::lock_guard lk(r->mu);
        r->host = ::pthread_self();
    }
    // Like GCD's workers: asynchronous signals go to the program's own threads.
    sigset_t all;
    sigfillset(&all);
    for (int s : {SIGSEGV, SIGBUS, SIGILL, SIGFPE, SIGTRAP}) sigdelset(&all, s);
    ::pthread_sigmask(SIG_BLOCK, &all, nullptr);
    t_self = r;
    r->tid = static_cast<pid_t>(::syscall(SYS_gettid));
    r->tsd[3] = static_cast<uint64_t>(r->tid);
    r->cpu = g_proc->new_cpu(64u << 20);
    Cpu& cpu = *r->cpu;
    cpu.tpidrro_el0() = hp(r->tsd);
    cpu.set_sp((r->stack_lo + r->stack_size) & ~uint64_t(15));
    GuestThread& t = current_thread();
    t = GuestThread{};
    t.proc = g_proc;
    t.cpu = &cpu;
    ws->body();
    t.exiting = false;
    run_exit_hooks(r);
    t = GuestThread{};
    g_proc->release_thread_cpus();
    r->cpu.reset();
    t_self = nullptr;
    free_thread(r);
    g_workers--;
    return nullptr;
}

// Darwin pthread_attr_t: { long sig; char opaque[56]; }, our layout inside.
constexpr uint64_t kAttrSig = 0x54544154584f42ull;  // "BOXATTT"
struct DarwinAttr {
    uint64_t sig;
    uint64_t detach;
    uint64_t stacksize;
    uint64_t stackaddr;  // Darwin: the high end
    uint64_t guardsize;
    int32_t policy, priority;
    uint64_t pad[2];
};
static_assert(sizeof(DarwinAttr) == 64);

DarwinAttr default_attr() { return {kAttrSig, kDJoinable, kDefaultStack, 0, kDefaultGuard, 1, 31, {}}; }

DarwinAttr* attr(uint64_t a) {
    auto* p = gp<DarwinAttr>(a);
    if (p && p->sig != kAttrSig) *p = default_attr();  // not initialized: be lenient
    return p;
}

void h_pthread_create(CallCtx& c) {
    const DarwinAttr a = c.arg(1) ? *attr(c.arg(1)) : default_attr();
    auto* r = new ThreadRec;
    r->tsd[0] = hp(r);
    r->start = c.arg(2);
    r->arg = c.arg(3);
    r->detached = a.detach == kDDetached;
    if (a.stackaddr) {
        r->stack_size = a.stacksize;
        r->stack_lo = a.stackaddr - a.stacksize;
    } else {
        const uint64_t size = (std::max(a.stacksize, kMinStack) + kPage - 1) & ~(kPage - 1);
        const uint64_t guard = (a.guardsize + kPage - 1) & ~(kPage - 1);
        void* m = ::mmap(nullptr, size + guard, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
        if (m == MAP_FAILED || ::mprotect(static_cast<uint8_t*>(m) + guard, size, PROT_READ | PROT_WRITE) != 0) {
            if (m != MAP_FAILED) ::munmap(m, size + guard);
            delete r;
            return c.ret(kDEAGAIN);
        }
        r->stack_map = m;
        r->stack_map_size = size + guard;
        r->stack_lo = hp(m) + guard;
        r->stack_size = size;
    }

    // A detached thread may finish and free `r` before pthread_create even
    // returns: from here on, only locals.
    const bool detached = r->detached;
    pthread_attr_t ha;
    ::pthread_attr_init(&ha);
    ::pthread_attr_setstacksize(&ha, 8u << 20);  // host side: thunks, nested callbacks
    if (detached) ::pthread_attr_setdetachstate(&ha, PTHREAD_CREATE_DETACHED);
    {
        std::lock_guard lk(g_live_mu);
        g_live++;
    }
    pthread_t host;
    const int e = ::pthread_create(&host, &ha, thread_main, r);
    ::pthread_attr_destroy(&ha);
    if (e != 0) {
        {
            std::lock_guard lk(g_live_mu);
            g_live--;
        }
        free_thread(r);
        return c.ret(dw::errno_from_linux(e));
    }
    if (!detached) {  // so pthread_kill & co. work before the thread has run at all
        std::lock_guard lk(r->mu);
        r->host = host;
    }
    BOXARM_DEBUG("pthread_create: thread %p start %#lx", static_cast<void*>(r), c.arg(2));
    *gp<uint64_t>(c.arg(0)) = hp(r);
    c.ret(0);
}

void h_pthread_exit(CallCtx& c) {
    ThreadRec* r = self();
    r->result = c.arg(0);
    GuestThread& t = current_thread();
    if (r->is_main || r == g_main) g_main_exited = true;
    // Stop this Cpu; call_guest() propagates the exit out through any
    // callbacks we are nested in, up to thread_main (or Process::run).
    t.exiting = true;
    c.cpu.halt();
}

void h_pthread_join(CallCtx& c) {
    ThreadRec* r = rec(c.arg(0));
    if (!r || r->is_main) return c.ret(kDESRCH);
    if (r == t_self) return c.ret(kDEDEADLK);
    {
        std::unique_lock lk(r->mu);
        if (r->detached || r->joined) return c.ret(kDEINVAL);
        r->joined = true;
        r->cv.wait(lk, [&] { return r->finished; });
    }
    ::pthread_join(r->host, nullptr);
    if (c.arg(1)) *gp<uint64_t>(c.arg(1)) = r->result;
    free_thread(r);
    c.ret(0);
}

void h_pthread_detach(CallCtx& c) {
    ThreadRec* r = rec(c.arg(0));
    if (!r || r->is_main) return c.ret(kDESRCH);
    bool free_now;
    pthread_t host;
    {
        std::lock_guard lk(r->mu);
        if (r->detached || r->joined) return c.ret(kDEINVAL);
        r->detached = true;
        free_now = r->finished;
        host = r->host;
    }
    ::pthread_detach(host);  // (r is the exiting thread's to free unless it already finished)
    if (free_now) free_thread(r);
    c.ret(0);
}

void h_pthread_self(CallCtx& c) { c.ret(hp(self())); }
void h_pthread_equal(CallCtx& c) { c.ret(c.arg(0) == c.arg(1)); }
void h_pthread_main_np(CallCtx& c) { c.ret(self() == g_main ? 1 : 0); }

void h_pthread_threadid_np(CallCtx& c) {
    ThreadRec* r = c.arg(0) ? rec(c.arg(0)) : self();
    if (!r) return c.ret(kDESRCH);
    if (c.arg(1)) *gp<uint64_t>(c.arg(1)) = static_cast<uint64_t>(r->tid);
    c.ret(0);
}

void h_pthread_mach_thread_np(CallCtx& c) {
    ThreadRec* r = c.arg(0) ? rec(c.arg(0)) : self();
    c.ret(r ? static_cast<uint64_t>(r->tid) : 0);
}

void h_pthread_kill(CallCtx& c) {
    ThreadRec* r = rec(c.arg(0));
    if (!r) return c.ret(kDESRCH);
    const int dsig = int(c.arg(1));
    const int lsig = dsig == 0 ? 0 : dw::signal_to_linux(dsig);
    if (lsig < 0) return c.ret(kDEINVAL);
    c.ret(dw::errno_from_linux(::pthread_kill(r->host, lsig)));
}

void h_pthread_setname_np(CallCtx& c) {  // Darwin: names the calling thread only
    char name[16] = {};
    if (const char* n = gp<const char>(c.arg(0))) std::strncpy(name, n, sizeof(name) - 1);
    c.ret(dw::errno_from_linux(::pthread_setname_np(::pthread_self(), name)));
}

void h_pthread_getname_np(CallCtx& c) {
    ThreadRec* r = rec(c.arg(0));
    if (!r) return c.ret(kDESRCH);
    char name[16] = {};
    const int e = ::pthread_getname_np(r->host, name, sizeof(name));
    if (e == 0 && c.arg(2)) {
        std::strncpy(gp<char>(c.arg(1)), name, c.arg(2) - 1);
        gp<char>(c.arg(1))[c.arg(2) - 1] = 0;
    }
    c.ret(dw::errno_from_linux(e));
}

void h_pthread_get_stacksize_np(CallCtx& c) {
    ThreadRec* r = rec(c.arg(0));
    if (!r || r == g_main || r->is_main) return c.ret(c.proc.guest_stack_size);
    c.ret(r->stack_size);
}

void h_pthread_get_stackaddr_np(CallCtx& c) {  // the high end, as on Darwin
    ThreadRec* r = rec(c.arg(0));
    if (!r || r == g_main || r->is_main) return c.ret(c.proc.guest_stack_top);
    c.ret(r->stack_lo + r->stack_size);
}

// --- attributes --------------------------------------------------------------

void h_attr_init(CallCtx& c) {
    *gp<DarwinAttr>(c.arg(0)) = default_attr();
    c.ret(0);
}
void h_attr_destroy(CallCtx& c) {
    gp<DarwinAttr>(c.arg(0))->sig = 0;
    c.ret(0);
}
void h_attr_setdetachstate(CallCtx& c) {
    const uint64_t s = c.arg(1) & 0xffffffff;
    if (s != kDJoinable && s != kDDetached) return c.ret(kDEINVAL);
    attr(c.arg(0))->detach = s;
    c.ret(0);
}
void h_attr_getdetachstate(CallCtx& c) {
    *gp<int>(c.arg(1)) = int(attr(c.arg(0))->detach);
    c.ret(0);
}
void h_attr_setstacksize(CallCtx& c) {
    if (c.arg(1) < kMinStack || (c.arg(1) & (kPage - 1))) return c.ret(kDEINVAL);
    attr(c.arg(0))->stacksize = c.arg(1);
    c.ret(0);
}
void h_attr_getstacksize(CallCtx& c) {
    *gp<uint64_t>(c.arg(1)) = attr(c.arg(0))->stacksize;
    c.ret(0);
}
void h_attr_setstackaddr(CallCtx& c) {
    attr(c.arg(0))->stackaddr = c.arg(1);
    c.ret(0);
}
void h_attr_getstackaddr(CallCtx& c) {
    *gp<uint64_t>(c.arg(1)) = attr(c.arg(0))->stackaddr;
    c.ret(0);
}
void h_attr_setstack(CallCtx& c) {  // (attr, lowest address, size)
    DarwinAttr* a = attr(c.arg(0));
    a->stacksize = c.arg(2);
    a->stackaddr = c.arg(1) + c.arg(2);
    c.ret(0);
}
void h_attr_getstack(CallCtx& c) {
    DarwinAttr* a = attr(c.arg(0));
    *gp<uint64_t>(c.arg(1)) = a->stackaddr ? a->stackaddr - a->stacksize : 0;
    *gp<uint64_t>(c.arg(2)) = a->stacksize;
    c.ret(0);
}
void h_attr_setguardsize(CallCtx& c) {
    attr(c.arg(0))->guardsize = c.arg(1);
    c.ret(0);
}
void h_attr_getguardsize(CallCtx& c) {
    *gp<uint64_t>(c.arg(1)) = attr(c.arg(0))->guardsize;
    c.ret(0);
}
void h_attr_setschedpolicy(CallCtx& c) {
    attr(c.arg(0))->policy = int(c.arg(1));
    c.ret(0);
}
void h_attr_getschedpolicy(CallCtx& c) {
    *gp<int>(c.arg(1)) = attr(c.arg(0))->policy;
    c.ret(0);
}
void h_attr_setschedparam(CallCtx& c) {  // struct sched_param { int priority; char opaque[4]; }
    attr(c.arg(0))->priority = *gp<int>(c.arg(1));
    c.ret(0);
}
void h_attr_getschedparam(CallCtx& c) {
    *gp<int>(c.arg(1)) = attr(c.arg(0))->priority;
    c.ret(0);
}
void h_attr_getscope(CallCtx& c) {
    *gp<int>(c.arg(1)) = 1;  // PTHREAD_SCOPE_SYSTEM
    c.ret(0);
}
void h_ok_noop(CallCtx& c) { c.ret(0); }

void h_pthread_setcancelstate(CallCtx& c) {  // cancellation is not supported: always "enabled"
    if (c.arg(1)) *gp<int>(c.arg(1)) = 1;
    c.ret(0);
}
void h_pthread_setcanceltype(CallCtx& c) {
    if (c.arg(1)) *gp<int>(c.arg(1)) = 2;  // PTHREAD_CANCEL_DEFERRED
    c.ret(0);
}
void h_pthread_cancel(CallCtx& c) {
    BOXARM_WARN("pthread_cancel is not supported");
    c.ret(kDESRCH);
}

void h_pthread_getschedparam(CallCtx& c) {
    if (c.arg(1)) *gp<int>(c.arg(1)) = 1;  // SCHED_OTHER
    if (c.arg(2)) *gp<int>(c.arg(2)) = 31;
    c.ret(0);
}

// --- mutexes -----------------------------------------------------------------

// Darwin pthread_mutex_t: { long sig; char opaque[56]; }. glibc's 40-byte
// mutex lives inside `opaque`. Static initializers carry their own sig; the
// first use turns them into a real mutex under a global lock.
constexpr uint64_t kMutexReady = 0x58544d4258414f42ull;  // "BOXABMTX"
constexpr uint64_t kMutexAttrSig = 0x52544142584f42ull;

struct DarwinMutex {
    uint64_t sig;
    pthread_mutex_t m;
    uint8_t pad[56 - sizeof(pthread_mutex_t)];
};
static_assert(sizeof(DarwinMutex) == 64);

std::mutex g_init_mu;  // lazy initialization of static mutexes/conds

int darwin_mutex_type_to_linux(int t) {
    switch (t) {
    case 1: return PTHREAD_MUTEX_ERRORCHECK;
    case 2: return PTHREAD_MUTEX_RECURSIVE;
    default: return PTHREAD_MUTEX_NORMAL;
    }
}

void mutex_init_type(DarwinMutex* m, int linux_type) {
    pthread_mutexattr_t a;
    ::pthread_mutexattr_init(&a);
    ::pthread_mutexattr_settype(&a, linux_type);
    ::pthread_mutex_init(&m->m, &a);
    ::pthread_mutexattr_destroy(&a);
    __atomic_store_n(&m->sig, kMutexReady, __ATOMIC_RELEASE);
}

DarwinMutex* mutex_ready(uint64_t addr) {
    auto* m = gp<DarwinMutex>(addr);
    if (__atomic_load_n(&m->sig, __ATOMIC_ACQUIRE) == kMutexReady) return m;
    std::lock_guard lk(g_init_mu);
    switch (m->sig) {
    case kMutexReady: break;
    case 0x32AAABA1: mutex_init_type(m, PTHREAD_MUTEX_ERRORCHECK); break;  // ERRORCHECK initializer
    case 0x32AAABA2: mutex_init_type(m, PTHREAD_MUTEX_RECURSIVE); break;   // RECURSIVE initializer
    default: mutex_init_type(m, PTHREAD_MUTEX_NORMAL); break;              // 0x32AAABA7 and others
    }
    return m;
}

void h_mutexattr_init(CallCtx& c) {
    auto* a = gp<uint64_t>(c.arg(0));
    a[0] = kMutexAttrSig;
    a[1] = 0;
    c.ret(0);
}
void h_mutexattr_settype(CallCtx& c) {
    if (c.arg(1) > 2) return c.ret(kDEINVAL);
    gp<uint64_t>(c.arg(0))[1] = c.arg(1) & 0xffffffff;
    c.ret(0);
}
void h_mutexattr_gettype(CallCtx& c) {
    *gp<int>(c.arg(1)) = int(gp<uint64_t>(c.arg(0))[1]);
    c.ret(0);
}
void h_mutex_init(CallCtx& c) {
    const auto* a = gp<const uint64_t>(c.arg(1));
    const int type = (a && a[0] == kMutexAttrSig) ? darwin_mutex_type_to_linux(int(a[1])) : PTHREAD_MUTEX_NORMAL;
    mutex_init_type(gp<DarwinMutex>(c.arg(0)), type);
    c.ret(0);
}
void h_mutex_lock(CallCtx& c) { c.ret(dw::errno_from_linux(::pthread_mutex_lock(&mutex_ready(c.arg(0))->m))); }
void h_mutex_trylock(CallCtx& c) { c.ret(dw::errno_from_linux(::pthread_mutex_trylock(&mutex_ready(c.arg(0))->m))); }
void h_mutex_unlock(CallCtx& c) { c.ret(dw::errno_from_linux(::pthread_mutex_unlock(&mutex_ready(c.arg(0))->m))); }
void h_mutex_destroy(CallCtx& c) {
    DarwinMutex* m = mutex_ready(c.arg(0));
    const int r = ::pthread_mutex_destroy(&m->m);
    if (r == 0) m->sig = 0;
    c.ret(dw::errno_from_linux(r));
}

// --- condition variables -------------------------------------------------------

// Darwin pthread_cond_t: { long sig; char opaque[40]; }. glibc's is 48 bytes,
// so it is allocated and its address kept in the first opaque word.
constexpr uint64_t kCondReady = 0x444e4f4358414f42ull;  // "BOXACOND"
struct DarwinCond {
    uint64_t sig;
    pthread_cond_t* c;
    uint64_t pad[4];
};
static_assert(sizeof(DarwinCond) == 48);

void cond_init(DarwinCond* d) {
    auto* c = new pthread_cond_t;
    ::pthread_cond_init(c, nullptr);
    d->c = c;
    __atomic_store_n(&d->sig, kCondReady, __ATOMIC_RELEASE);
}

pthread_cond_t* cond_ready(uint64_t addr) {
    auto* d = gp<DarwinCond>(addr);
    if (__atomic_load_n(&d->sig, __ATOMIC_ACQUIRE) != kCondReady) {
        std::lock_guard lk(g_init_mu);
        if (d->sig != kCondReady) cond_init(d);  // PTHREAD_COND_INITIALIZER (0x3CB0B1BB)
    }
    return d->c;
}

void h_cond_init(CallCtx& c) {
    cond_init(gp<DarwinCond>(c.arg(0)));
    c.ret(0);
}
void h_cond_destroy(CallCtx& c) {
    auto* d = gp<DarwinCond>(c.arg(0));
    if (d->sig == kCondReady) {
        ::pthread_cond_destroy(d->c);
        delete d->c;
    }
    d->sig = 0;
    d->c = nullptr;
    c.ret(0);
}
void h_cond_signal(CallCtx& c) { c.ret(dw::errno_from_linux(::pthread_cond_signal(cond_ready(c.arg(0))))); }
void h_cond_broadcast(CallCtx& c) { c.ret(dw::errno_from_linux(::pthread_cond_broadcast(cond_ready(c.arg(0))))); }
void h_cond_wait(CallCtx& c) {
    pthread_cond_t* cv = cond_ready(c.arg(0));
    c.ret(dw::errno_from_linux(::pthread_cond_wait(cv, &mutex_ready(c.arg(1))->m)));
}
void h_cond_timedwait(CallCtx& c) {  // absolute CLOCK_REALTIME; Darwin timespec == Linux
    pthread_cond_t* cv = cond_ready(c.arg(0));
    const auto* ts = gp<const timespec>(c.arg(2));
    c.ret(dw::errno_from_linux(::pthread_cond_timedwait(cv, &mutex_ready(c.arg(1))->m, ts)));
}
void h_cond_timedwait_relative_np(CallCtx& c) {
    pthread_cond_t* cv = cond_ready(c.arg(0));
    const auto* rel = gp<const timespec>(c.arg(2));
    timespec abs;
    ::clock_gettime(CLOCK_REALTIME, &abs);
    abs.tv_sec += rel->tv_sec;
    abs.tv_nsec += rel->tv_nsec;
    if (abs.tv_nsec >= 1000000000) {
        abs.tv_sec++;
        abs.tv_nsec -= 1000000000;
    }
    c.ret(dw::errno_from_linux(::pthread_cond_timedwait(cv, &mutex_ready(c.arg(1))->m, &abs)));
}
void h_condattr_init(CallCtx& c) {
    std::memset(gp(c.arg(0)), 0, 16);
    c.ret(0);
}

// --- pthread_once ------------------------------------------------------------

// pthread_once_t: { long sig; char opaque[8]; }; opaque word: 0 new,
// 1 running, 2 done.
std::mutex g_once_mu;
std::condition_variable g_once_cv;

void h_pthread_once(CallCtx& c) {
    auto* state = gp<uint64_t>(c.arg(0)) + 1;
    if (__atomic_load_n(state, __ATOMIC_ACQUIRE) == 2) return c.ret(0);
    uint64_t expected = 0;
    if (__atomic_compare_exchange_n(state, &expected, 1, false, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
        call_guest(c.arg(1), {});
        {
            std::lock_guard lk(g_once_mu);
            __atomic_store_n(state, 2, __ATOMIC_RELEASE);
        }
        g_once_cv.notify_all();
        return c.ret(0);
    }
    std::unique_lock lk(g_once_mu);
    g_once_cv.wait(lk, [&] { return __atomic_load_n(state, __ATOMIC_ACQUIRE) == 2; });
    c.ret(0);
}

// --- keys --------------------------------------------------------------------

void h_key_create(CallCtx& c) {  // Darwin pthread_key_t is unsigned long
    pthread_key_t k;
    const int r = ::pthread_key_create(&k, nullptr);
    if (r == 0) {
        std::lock_guard lk(g_keys_mu);
        if (g_key_dtors.size() <= k) g_key_dtors.resize(k + 1, 0);
        g_key_dtors[k] = c.arg(1);
        *gp<uint64_t>(c.arg(0)) = k;
    }
    c.ret(dw::errno_from_linux(r));
}
void h_key_delete(CallCtx& c) {
    const auto k = pthread_key_t(c.arg(0));
    {
        std::lock_guard lk(g_keys_mu);
        if (k < g_key_dtors.size()) g_key_dtors[k] = 0;
    }
    c.ret(dw::errno_from_linux(::pthread_key_delete(k)));
}
void h_getspecific(CallCtx& c) { c.ret(hp(::pthread_getspecific(pthread_key_t(c.arg(0))))); }
void h_setspecific(CallCtx& c) {
    c.ret(dw::errno_from_linux(::pthread_setspecific(pthread_key_t(c.arg(0)), gp(c.arg(1)))));
}

// --- thread-local variables ----------------------------------------------------

// x0 = descriptor {thunk, key, offset}; returns the variable's address and
// leaves every other register alone (compilers rely on that).
void h_tlv_bootstrap(CallCtx& c) {
    const auto* d = gp<const uint64_t>(c.arg(0));
    c.ret(hp(tlv_block(self(), d[1]) + d[2]));
}

void h_tlv_atexit(CallCtx& c) {  // _tlv_atexit(fn, obj) / __cxa_thread_atexit(fn, obj, dso)
    self()->tlv_dtors.emplace_back(c.arg(0), c.arg(1));
    c.ret(0);
}

// --- futex-based primitives ------------------------------------------------------

long futex(void* addr, int op, uint32_t val, const timespec* ts = nullptr) {
    return ::syscall(SYS_futex, addr, op, val, ts, nullptr, 0);
}

// os_unfair_lock: a 32-bit word, 0 = unlocked (0 / 1 locked / 2 contended).
void h_unfair_lock(CallCtx& c) {
    auto* w = gp<uint32_t>(c.arg(0));
    uint32_t v = 0;
    if (__atomic_compare_exchange_n(w, &v, 1, false, __ATOMIC_ACQUIRE, __ATOMIC_RELAXED)) return c.ret(0);
    if (v != 2) v = __atomic_exchange_n(w, 2, __ATOMIC_ACQUIRE);
    while (v != 0) {
        futex(w, FUTEX_WAIT_PRIVATE, 2);
        v = __atomic_exchange_n(w, 2, __ATOMIC_ACQUIRE);
    }
    c.ret(0);
}
void h_unfair_trylock(CallCtx& c) {
    uint32_t v = 0;
    c.ret(__atomic_compare_exchange_n(gp<uint32_t>(c.arg(0)), &v, 1, false, __ATOMIC_ACQUIRE, __ATOMIC_RELAXED));
}
void h_unfair_unlock(CallCtx& c) {
    auto* w = gp<uint32_t>(c.arg(0));
    if (__atomic_exchange_n(w, 0, __ATOMIC_RELEASE) == 2) futex(w, FUTEX_WAKE_PRIVATE, 1);
    c.ret(0);
}

// __ulock_wait(op, addr, value, timeout_us) / __ulock_wake(op, addr, wake_value):
// libc++'s std::atomic::wait and friends.
constexpr uint32_t kUlCompareAndWait = 1, kUlCompareAndWait64 = 5, kUlfWakeAll = 0x100;

void h_ulock_wait(CallCtx& c) {
    const uint32_t op = uint32_t(c.arg(0)) & 0xff;
    const uint64_t value = c.arg(2);
    const uint32_t timeout_us = uint32_t(c.arg(3));
    timespec ts{timeout_us / 1000000, long(timeout_us % 1000000) * 1000};
    long r;
    if (op == kUlCompareAndWait64) {
        auto* p = gp<uint64_t>(c.arg(1));
        if (__atomic_load_n(p, __ATOMIC_SEQ_CST) != value) return c.ret(0);
        r = futex(p, FUTEX_WAIT_PRIVATE, uint32_t(value), timeout_us ? &ts : nullptr);  // low half (little-endian)
    } else if (op == kUlCompareAndWait || op == 2 /* UL_UNFAIR_LOCK */) {
        r = futex(gp(c.arg(1)), FUTEX_WAIT_PRIVATE, uint32_t(value), timeout_us ? &ts : nullptr);
    } else {
        errno = EINVAL;
        return c.ret(static_cast<uint64_t>(-1));
    }
    if (r < 0 && errno == EAGAIN) return c.ret(0);  // value already changed
    c.ret(static_cast<uint64_t>(r < 0 ? -1 : 0));
}

void h_ulock_wake(CallCtx& c) {
    const uint32_t op = uint32_t(c.arg(0));
    futex(gp(c.arg(1)), FUTEX_WAKE_PRIVATE, (op & kUlfWakeAll) ? INT_MAX : 1);
    c.ret(0);
}

void h_sched_yield(CallCtx& c) { c.ret(sext32(::sched_yield())); }

void add(ThunkManager& m, const char* name, ThunkHandler h) {
    ThunkDef d;
    d.name = name;
    d.handler = h;
    m.add(std::move(d));
}

}  // namespace

void threads_process_started(Process& proc) {
    g_proc = &proc;
    g_main = self();
    g_main->is_main = true;
    // The main thread's TSD block is the one Process set up; keep slot 0 = self.
    if (Cpu* c = current_thread().cpu) {
        if (uint64_t tsd = c->tpidrro_el0()) {
            gp<uint64_t>(tsd)[0] = hp(g_main);
            gp<uint64_t>(tsd)[3] = static_cast<uint64_t>(g_main->tid);
        }
    }
    g_exit_stub = proc.thunks().resolve({"_pthread_exit", "/usr/lib/libSystem.B.dylib", false});

    // Number every image with thread-local variables and point its
    // descriptors' key at it.
    for (const auto& img : proc.program().images) {
        if (img->tlv_descriptors.empty()) continue;
        g_tlv_images.push_back(img.get());
        const uint64_t key = g_tlv_images.size();
        for (auto [addr, size] : img->tlv_descriptors) {
            const uint64_t lo = addr & ~(kPage - 1), hi = (addr + size + kPage - 1) & ~(kPage - 1);
            ::mprotect(gp(lo), hi - lo, PROT_READ | PROT_WRITE);  // usually __DATA already
            for (uint64_t o = 0; o + 24 <= size; o += 24) gp<uint64_t>(addr + o)[1] = key;
        }
    }
}

bool threads_main_exited() { return g_main_exited; }
int threads_alive() { return g_live.load() + g_workers.load(); }

bool start_guest_worker(std::function<void()> body, uint64_t stack_size) {
    auto* r = new ThreadRec;
    r->tsd[0] = hp(r);
    r->detached = true;
    const uint64_t size = (std::max(stack_size, kMinStack) + kPage - 1) & ~(kPage - 1);
    const uint64_t guard = kDefaultGuard;
    void* m = ::mmap(nullptr, size + guard, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
    if (m == MAP_FAILED || ::mprotect(static_cast<uint8_t*>(m) + guard, size, PROT_READ | PROT_WRITE) != 0) {
        if (m != MAP_FAILED) ::munmap(m, size + guard);
        delete r;
        return false;
    }
    r->stack_map = m;
    r->stack_map_size = size + guard;
    r->stack_lo = hp(m) + guard;
    r->stack_size = size;
    pthread_attr_t ha;
    ::pthread_attr_init(&ha);
    ::pthread_attr_setstacksize(&ha, 8u << 20);
    ::pthread_attr_setdetachstate(&ha, PTHREAD_CREATE_DETACHED);
    g_workers++;
    pthread_t host;
    const int e = ::pthread_create(&host, &ha, worker_main, new WorkerStart{r, std::move(body)});
    ::pthread_attr_destroy(&ha);
    if (e != 0) {
        g_workers--;
        free_thread(r);
        return false;
    }
    return true;
}

void threads_wait_all() {
    std::unique_lock lk(g_live_mu);
    g_live_cv.wait(lk, [] { return g_live.load() == 0; });
}

void threads_main_exit_hooks() {
    if (ThreadRec* r = t_self) {
        current_thread().exiting = false;
        run_exit_hooks(r);
    }
}

void register_threads(ThunkManager& m) {
    add(m, "pthread_create", h_pthread_create);
    add(m, "pthread_exit", h_pthread_exit);
    add(m, "pthread_join", h_pthread_join);
    add(m, "pthread_detach", h_pthread_detach);
    add(m, "pthread_self", h_pthread_self);
    add(m, "pthread_equal", h_pthread_equal);
    add(m, "pthread_main_np", h_pthread_main_np);
    add(m, "pthread_threadid_np", h_pthread_threadid_np);
    add(m, "pthread_mach_thread_np", h_pthread_mach_thread_np);
    add(m, "pthread_kill", h_pthread_kill);
    add(m, "pthread_setname_np", h_pthread_setname_np);
    add(m, "pthread_getname_np", h_pthread_getname_np);
    add(m, "pthread_get_stacksize_np", h_pthread_get_stacksize_np);
    add(m, "pthread_get_stackaddr_np", h_pthread_get_stackaddr_np);
    add(m, "pthread_setcancelstate", h_pthread_setcancelstate);
    add(m, "pthread_setcanceltype", h_pthread_setcanceltype);
    add(m, "pthread_testcancel", h_ok_noop);
    add(m, "pthread_cancel", h_pthread_cancel);
    add(m, "pthread_getschedparam", h_pthread_getschedparam);
    add(m, "pthread_setschedparam", h_ok_noop);
    add(m, "pthread_set_qos_class_self_np", h_ok_noop);

    add(m, "pthread_attr_init", h_attr_init);
    add(m, "pthread_attr_destroy", h_attr_destroy);
    add(m, "pthread_attr_setdetachstate", h_attr_setdetachstate);
    add(m, "pthread_attr_getdetachstate", h_attr_getdetachstate);
    add(m, "pthread_attr_setstacksize", h_attr_setstacksize);
    add(m, "pthread_attr_getstacksize", h_attr_getstacksize);
    add(m, "pthread_attr_setstackaddr", h_attr_setstackaddr);
    add(m, "pthread_attr_getstackaddr", h_attr_getstackaddr);
    add(m, "pthread_attr_setstack", h_attr_setstack);
    add(m, "pthread_attr_getstack", h_attr_getstack);
    add(m, "pthread_attr_setguardsize", h_attr_setguardsize);
    add(m, "pthread_attr_getguardsize", h_attr_getguardsize);
    add(m, "pthread_attr_setschedpolicy", h_attr_setschedpolicy);
    add(m, "pthread_attr_getschedpolicy", h_attr_getschedpolicy);
    add(m, "pthread_attr_setschedparam", h_attr_setschedparam);
    add(m, "pthread_attr_getschedparam", h_attr_getschedparam);
    add(m, "pthread_attr_setscope", h_ok_noop);
    add(m, "pthread_attr_getscope", h_attr_getscope);
    add(m, "pthread_attr_setinheritsched", h_ok_noop);
    add(m, "pthread_attr_set_qos_class_np", h_ok_noop);

    add(m, "pthread_mutexattr_init", h_mutexattr_init);
    add(m, "pthread_mutexattr_destroy", h_ok_noop);
    add(m, "pthread_mutexattr_settype", h_mutexattr_settype);
    add(m, "pthread_mutexattr_gettype", h_mutexattr_gettype);
    add(m, "pthread_mutexattr_setpshared", h_ok_noop);
    add(m, "pthread_mutexattr_setprotocol", h_ok_noop);
    add(m, "pthread_mutexattr_setpolicy_np", h_ok_noop);
    add(m, "pthread_mutex_init", h_mutex_init);
    add(m, "pthread_mutex_lock", h_mutex_lock);
    add(m, "pthread_mutex_trylock", h_mutex_trylock);
    add(m, "pthread_mutex_unlock", h_mutex_unlock);
    add(m, "pthread_mutex_destroy", h_mutex_destroy);

    add(m, "pthread_cond_init", h_cond_init);
    add(m, "pthread_cond_destroy", h_cond_destroy);
    add(m, "pthread_cond_signal", h_cond_signal);
    add(m, "pthread_cond_broadcast", h_cond_broadcast);
    add(m, "pthread_cond_wait", h_cond_wait);
    add(m, "pthread_cond_timedwait", h_cond_timedwait);
    add(m, "pthread_cond_timedwait_relative_np", h_cond_timedwait_relative_np);
    add(m, "pthread_condattr_init", h_condattr_init);
    add(m, "pthread_condattr_destroy", h_ok_noop);
    add(m, "pthread_condattr_setpshared", h_ok_noop);

    add(m, "pthread_once", h_pthread_once);
    add(m, "pthread_key_create", h_key_create);
    add(m, "pthread_key_delete", h_key_delete);
    add(m, "pthread_getspecific", h_getspecific);
    add(m, "pthread_setspecific", h_setspecific);

    add(m, "_tlv_bootstrap", h_tlv_bootstrap);
    add(m, "_tlv_atexit", h_tlv_atexit);
    add(m, "__cxa_thread_atexit", h_tlv_atexit);

    add(m, "os_unfair_lock_lock", h_unfair_lock);
    add(m, "os_unfair_lock_trylock", h_unfair_trylock);
    add(m, "os_unfair_lock_unlock", h_unfair_unlock);
    add(m, "os_unfair_lock_assert_owner", h_ok_noop);
    add(m, "os_unfair_lock_assert_not_owner", h_ok_noop);
    add(m, "__ulock_wait", h_ulock_wait);
    add(m, "__ulock_wake", h_ulock_wake);
    add(m, "sched_yield", h_sched_yield);
}

}  // namespace boxarm
