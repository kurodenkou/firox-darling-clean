// Guest signal handlers.
//
// A guest handler is never run from host signal context. The host handler
// only records the signal and interrupts the running Cpu; Dynarmic stops at
// the next block boundary (or right after the thunk the guest is blocked in
// returns, typically with EINTR), and the Cpu's interrupt hook runs the guest
// handler on a nested Cpu with the handler's mask blocked, then resumes the
// interrupted code exactly where it was. A handler that leaves through
// siglongjmp unwinds to the interrupted Cpu (see finish_unwind()).
//
// Masks are real host masks: blocking a signal on the host blocks it for the
// guest, so sigprocmask & co. translate and pass through.
#include <signal.h>
#include <unistd.h>

#include <atomic>
#include <mutex>
#include <cerrno>
#include <cstring>

#include "cpu/cpu.h"
#include "darwin/abi.h"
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

// Darwin sa_flags
constexpr int kDOnstack = 0x1, kDRestart = 0x2, kDResethand = 0x4, kDNocldstop = 0x8, kDNodefer = 0x10,
              kDNocldwait = 0x20, kDSiginfo = 0x40;

struct DarwinSigaction {  // user-side struct sigaction
    uint64_t handler;
    uint32_t mask;
    int32_t flags;
};

// Darwin siginfo_t (104 bytes)
struct DarwinSiginfo {
    int32_t signo, err, code;
    int32_t pid;
    uint32_t uid;
    int32_t status;
    uint64_t addr;
    uint64_t value;
    int64_t band;
    uint64_t pad[7];
};
static_assert(sizeof(DarwinSiginfo) == 104);

struct GuestAction {
    uint64_t handler = 0;  // 0 SIG_DFL, 1 SIG_IGN, else guest code
    uint32_t mask = 0;
    int flags = 0;
    bool set = false;  // guest changed it (else ask the host)
};

GuestAction g_actions[32];  // by Darwin signal number
int g_watch[32];            // dispatch signal sources per Darwin signal (under g_watch_mu)
std::mutex g_watch_mu;
std::atomic<uint64_t> g_pending{0};  // bit n = Linux signal n
siginfo_t g_info[65];                // last siginfo per Linux signal

void host_handler(int lsig, siginfo_t* si, void*) {
    const int saved = errno;
    if (lsig > 0 && lsig < 65) {
        if (si) g_info[lsig] = *si;
        g_pending.fetch_or(uint64_t(1) << lsig);
    }
    if (Cpu* c = Cpu::running()) c->interrupt();
    errno = saved;
}

int flags_to_linux(int d) {
    int f = 0;
    if (d & kDRestart) f |= SA_RESTART;
    if (d & kDNocldstop) f |= SA_NOCLDSTOP;
    if (d & kDNocldwait) f |= SA_NOCLDWAIT;
    return f;
}

int flags_from_linux(int l) {
    int d = 0;
    if (l & SA_RESTART) d |= kDRestart;
    if (l & SA_NOCLDSTOP) d |= kDNocldstop;
    if (l & SA_NOCLDWAIT) d |= kDNocldwait;
    if (l & SA_RESETHAND) d |= kDResethand;
    if (l & SA_NODEFER) d |= kDNodefer;
    if (l & SA_ONSTACK) d |= kDOnstack;
    return d;
}

bool synchronous(int lsig) { return lsig == SIGSEGV || lsig == SIGBUS || lsig == SIGILL || lsig == SIGFPE || lsig == SIGTRAP; }

// The current disposition as the guest should see it.
DarwinSigaction current(int dsig, int lsig) {
    const GuestAction& g = g_actions[dsig];
    if (g.set) return {g.handler, g.mask, g.flags};
    struct sigaction old {};
    ::sigaction(lsig, nullptr, &old);
    DarwinSigaction d{};
    if (old.sa_handler == SIG_IGN) d.handler = 1;
    d.mask = dw::sigset_from_linux(old.sa_mask);
    d.flags = flags_from_linux(old.sa_flags);
    return d;
}

// Installs `act` for Darwin signal `dsig`. Returns 0 or a Linux errno.
int install(int dsig, const DarwinSigaction& act) {
    const int lsig = dw::signal_to_linux(dsig);
    if (lsig <= 0) {
        // SIGEMT/SIGINFO never arrive on Linux: remember, accept.
        g_actions[dsig] = {act.handler, act.mask, act.flags, true};
        return 0;
    }
    if (lsig == SIGKILL || lsig == SIGSTOP) return EINVAL;
    struct sigaction sa {};
    sa.sa_mask = dw::sigset_to_linux(act.mask);
    sa.sa_flags = flags_to_linux(act.flags);
    if (act.handler <= 1 && g_watch[dsig] > 0) {
        // A dispatch source watches this signal: keep catching it.
        sa.sa_sigaction = host_handler;
        sa.sa_flags |= SA_SIGINFO | SA_RESTART;
    } else if (act.handler <= 1) {
        sa.sa_handler = act.handler ? SIG_IGN : SIG_DFL;
    } else if (synchronous(lsig)) {
        // These come from boxARM's own faults, not the guest's; leave them.
        BOXARM_INFO("sigaction(%d): guest handlers for synchronous faults are not delivered", dsig);
        g_actions[dsig] = {act.handler, act.mask, act.flags, true};
        return 0;
    } else {
        sa.sa_sigaction = host_handler;
        sa.sa_flags |= SA_SIGINFO;
    }
    if (::sigaction(lsig, &sa, nullptr) != 0) return errno;
    g_actions[dsig] = {act.handler, act.mask, act.flags, true};
    return 0;
}

int si_code_from_linux(int code) {
    switch (code) {
    case SI_USER:
    case SI_TKILL: return 0x10001;  // raise() is tgkill on Linux
    case SI_QUEUE: return 0x10002;
    case SI_TIMER: return 0x10003;
    case SI_ASYNCIO: return 0x10004;
    case SI_MESGQ: return 0x10005;
    default: return code;  // CLD_*, POLL_* ... share values
    }
}

// --- thunks ----------------------------------------------------------------

void h_sigaction(CallCtx& c) {
    const int dsig = int(c.arg(0));
    if (dsig < 1 || dsig > 31) {
        errno = EINVAL;
        return c.ret(static_cast<uint64_t>(-1));
    }
    const int lsig = dw::signal_to_linux(dsig);
    const DarwinSigaction old = current(dsig, lsig);
    if (const auto* act = gp<const DarwinSigaction>(c.arg(1))) {
        if (const int e = install(dsig, *act)) {
            errno = e;
            return c.ret(static_cast<uint64_t>(-1));
        }
    }
    if (auto* o = gp<DarwinSigaction>(c.arg(2))) *o = old;
    c.ret(0);
}

void h_signal(CallCtx& c) {  // BSD semantics: restartable, not reset
    const int dsig = int(c.arg(0));
    if (dsig < 1 || dsig > 31) {
        errno = EINVAL;
        return c.ret(static_cast<uint64_t>(-1));  // SIG_ERR
    }
    const DarwinSigaction old = current(dsig, dw::signal_to_linux(dsig));
    if (const int e = install(dsig, {c.arg(1), 0, kDRestart})) {
        errno = e;
        return c.ret(static_cast<uint64_t>(-1));
    }
    c.ret(old.handler);
}

int how_to_linux(int how) {
    switch (how) {
    case 1: return SIG_BLOCK;
    case 2: return SIG_UNBLOCK;
    case 3: return SIG_SETMASK;
    default: return -1;
    }
}

int sigmask_common(int how, uint64_t set, uint64_t oset) {
    sigset_t s, old;
    sigset_t* sp = nullptr;
    int lhow = SIG_BLOCK;
    if (set) {
        lhow = how_to_linux(how);
        if (lhow < 0) return EINVAL;
        s = dw::sigset_to_linux(*gp<const uint32_t>(set));
        sp = &s;
    }
    const int r = ::pthread_sigmask(lhow, sp, &old);
    if (r == 0 && oset) *gp<uint32_t>(oset) = dw::sigset_from_linux(old);
    return r;
}

void h_sigprocmask(CallCtx& c) {
    const int r = sigmask_common(int(c.arg(0)), c.arg(1), c.arg(2));
    if (r) errno = r;
    c.ret(r ? static_cast<uint64_t>(-1) : 0);
}

void h_pthread_sigmask(CallCtx& c) {
    c.ret(dw::errno_from_linux(sigmask_common(int(c.arg(0)), c.arg(1), c.arg(2))));
}

void h_sigsuspend(CallCtx& c) {
    const sigset_t s = dw::sigset_to_linux(*gp<const uint32_t>(c.arg(0)));
    c.ret(sext32(::sigsuspend(&s)));  // always -1/EINTR; the handler runs right after
}

void h_sigpending(CallCtx& c) {
    sigset_t s;
    const int r = ::sigpending(&s);
    if (r == 0) *gp<uint32_t>(c.arg(0)) = dw::sigset_from_linux(s);
    c.ret(sext32(r));
}

void h_sigaltstack(CallCtx& c) {  // handlers run on a nested Cpu's stack anyway
    if (auto* o = gp<uint8_t>(c.arg(1))) {
        std::memset(o, 0, 24);
        *reinterpret_cast<int32_t*>(o + 16) = 4;  // SS_DISABLE
    }
    c.ret(0);
}

void h_siginterrupt(CallCtx& c) {
    const int dsig = int(c.arg(0));
    if (dsig < 1 || dsig > 31) {
        errno = EINVAL;
        return c.ret(static_cast<uint64_t>(-1));
    }
    DarwinSigaction a = current(dsig, dw::signal_to_linux(dsig));
    if (c.arg(1)) a.flags &= ~kDRestart;
    else a.flags |= kDRestart;
    if (const int e = install(dsig, a)) {
        errno = e;
        return c.ret(static_cast<uint64_t>(-1));
    }
    c.ret(0);
}

void add(ThunkManager& m, const char* name, ThunkHandler h) {
    ThunkDef d;
    d.name = name;
    d.handler = h;
    m.add(std::move(d));
}

thread_local int t_delivering = 0;

bool default_kills_or_stops(int lsig) {
    switch (lsig) {
    case SIGCHLD:
    case SIGWINCH:
    case SIGURG:
    case SIGCONT: return false;
    default: return true;
    }
}

}  // namespace

void deliver_signals(Cpu& cpu) {
    if (t_delivering > 32) return;  // pathological nesting: let it wait
    while (uint64_t p = g_pending.load()) {
        const int lsig = __builtin_ctzll(p);
        g_pending.fetch_and(~(uint64_t(1) << lsig));
        const int dsig = dw::signal_from_linux(lsig);
        if (dsig < 1 || dsig > 31) continue;
        const GuestAction a = g_actions[dsig];
        if (g_watch[dsig] > 0) {
            signal_sources_fire(dsig);
            if (a.handler == 0 && default_kills_or_stops(lsig)) {
                // Sources don't change the disposition: SIG_DFL still applies.
                ::signal(lsig, SIG_DFL);
                sigset_t one;
                sigemptyset(&one);
                sigaddset(&one, lsig);
                ::pthread_sigmask(SIG_UNBLOCK, &one, nullptr);
                ::raise(lsig);
                std::lock_guard lk(g_watch_mu);
                install(dsig, {a.handler, a.mask, a.flags});  // resumed after a stop
            }
        }
        if (!a.set || a.handler <= 1) continue;  // changed since it was raised

        sigset_t block = dw::sigset_to_linux(a.mask), old;
        if (!(a.flags & kDNodefer)) sigaddset(&block, lsig);
        ::pthread_sigmask(SIG_BLOCK, &block, &old);
        if (a.flags & kDResethand) install(dsig, {0, 0, 0});

        DarwinSiginfo info{};
        const siginfo_t& si = g_info[lsig];
        info.signo = dsig;
        info.err = dw::errno_from_linux(si.si_errno);
        info.code = si_code_from_linux(si.si_code);
        info.pid = si.si_pid;
        info.uid = si.si_uid;
        if (lsig == SIGCHLD) {
            info.status = si.si_code == CLD_EXITED ? si.si_status : dw::signal_from_linux(si.si_status);
        }
        info.value = hp(si.si_ptr);

        BOXARM_DEBUG("delivering signal %d to guest handler %#lx", dsig, a.handler);
        t_delivering++;
        call_guest(a.handler, {static_cast<uint64_t>(dsig), hp(&info), 0});
        t_delivering--;
        ::pthread_sigmask(SIG_SETMASK, &old, nullptr);
        if (finish_unwind(cpu)) return;  // the handler longjmp'd further out
    }
}

void signal_source_watch(int dsig, bool on) {
    if (dsig < 1 || dsig > 31) return;
    std::lock_guard lk(g_watch_mu);
    const int before = g_watch[dsig];
    g_watch[dsig] += on ? 1 : -1;
    if (g_watch[dsig] < 0) g_watch[dsig] = 0;
    if ((before == 0) != (g_watch[dsig] == 0)) {
        const DarwinSigaction cur = current(dsig, dw::signal_to_linux(dsig));
        install(dsig, cur);  // re-evaluates whether a host handler is needed
    }
}

void poll_guest_signals() {
    if (!g_pending.load()) return;
    if (Cpu* c = current_thread().cpu) deliver_signals(*c);
}

void register_signals(ThunkManager& m) {
    add(m, "sigaction", h_sigaction);
    add(m, "signal", h_signal);
    add(m, "sigprocmask", h_sigprocmask);
    add(m, "pthread_sigmask", h_pthread_sigmask);
    add(m, "sigsuspend", h_sigsuspend);
    add(m, "sigpending", h_sigpending);
    add(m, "sigaltstack", h_sigaltstack);
    add(m, "siginterrupt", h_siginterrupt);
}

}  // namespace boxarm
