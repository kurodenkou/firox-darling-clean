/*
 This file is part of Darling.
 Copyright (C) 2026 Darling Developers
 Licensed under GPLv3.
*/

#include "arm64-jit-signals.h"

#include <fcntl.h>
#include <poll.h>
#include <pthread.h>
#include <sched.h>
#include <sys/eventfd.h>
#include <sys/signalfd.h>
#include <unistd.h>

#include <atomic>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <thread>

#include "darwin/errno.h"

namespace arm64_signals {
namespace {

// --- Darwin arm64 user structures (XNU's user64 layouts) ---------------------

struct alignas(16) Vector128 {
    uint64_t low, high;
};

struct Mcontext64 {
    // __darwin_arm_exception_state64
    uint64_t far;
    uint32_t esr;
    uint32_t exception;
    // __darwin_arm_thread_state64
    uint64_t x[29];
    uint64_t fp, lr, sp, pc;
    uint32_t cpsr;
    uint32_t flags;
    // __darwin_arm_neon_state64
    Vector128 v[32];
    uint32_t fpsr;
    uint32_t fpcr;
};
static_assert(offsetof(Mcontext64, x) == 16 && offsetof(Mcontext64, cpsr) == 280 &&
              offsetof(Mcontext64, v) == 288 && offsetof(Mcontext64, fpsr) == 800 &&
              sizeof(Mcontext64) == 816);

struct Ucontext64 {
    int32_t onstack;
    uint32_t sigmask;
    GuestStack stack;
    uint64_t link;
    uint64_t mcsize;
    uint64_t mcontext;
};
static_assert(offsetof(Ucontext64, stack) == 8 && offsetof(Ucontext64, mcontext) == 48 &&
              sizeof(Ucontext64) == 56);

struct Siginfo {
    int32_t signo, error, code, pid;
    uint32_t uid;
    int32_t status;
    uint64_t address;
    uint64_t value;
    int64_t band;
    uint64_t padding[7];
};
static_assert(sizeof(Siginfo) == 104);

constexpr uint64_t kRedZone = 128;

// --- dispositions -----------------------------------------------------------

struct Action {
    uint64_t handler = 0;  // 0 SIG_DFL, 1 SIG_IGN, else guest code
    uint64_t trampoline = 0;
    uint32_t mask = 0;
    uint32_t flags = 0;
    bool set = false;  // else the host's disposition is the guest's
};

std::mutex g_actions_mutex;
Action g_actions[std::size(guest_signals)];

constexpr std::pair<uint32_t, int> kFlags[] = {
    {kOnStack, SA_ONSTACK}, {kRestart, SA_RESTART}, {kResetHand, SA_RESETHAND},
    {kNoCldStop, SA_NOCLDSTOP}, {kNoDefer, SA_NODEFER}, {kNoCldWait, SA_NOCLDWAIT},
    {kSigInfo, SA_SIGINFO},
};

int guest_number(int host_signal) {
    for (unsigned i = 1; i < std::size(guest_signals); ++i)
        if (guest_signals[i] == host_signal) return static_cast<int>(i);
    return 0;
}

// Faults of the emulated code. Dynarmic's fastmem owns the host SIGSEGV
// handler and the CPU reports its own faults, so guest handlers for these
// are recorded but not installed on the host.
bool synchronous(int host_signal) {
    return host_signal == SIGSEGV || host_signal == SIGBUS || host_signal == SIGILL ||
           host_signal == SIGFPE || host_signal == SIGTRAP;
}

bool default_is_fatal(int host_signal) {
    return host_signal != SIGCHLD && host_signal != SIGURG && host_signal != SIGWINCH &&
           host_signal != SIGCONT;
}

// --- pending signals ----------------------------------------------------------
//
// A signal caught on a thread running guest code is that thread's. One
// caught elsewhere (a native library's thread) goes to the process set, which
// any guest thread that does not block it claims.

thread_local uint64_t t_pending;  // bit n: host signal n (all guest signals are < 64)
thread_local siginfo_t t_info[64];
std::atomic<uint64_t> g_process_pending{0};
siginfo_t g_process_info[64];

constexpr int kSlots = 256;
std::atomic<boxarm::Cpu*> g_cpus[kSlots];
std::atomic<int> g_scanning{0};

// --- signal watches (EVFILT_SIGNAL) -----------------------------------------------

struct Watch {
    std::atomic<int> write_fd{-1};
    std::atomic<uint64_t> mask{0};  // host signals
    int read_fd = -1;
};
constexpr int kWatches = 64;
Watch g_watches[kWatches];
std::atomic<uint64_t> g_watched{0};  // union of every watch's mask
std::mutex g_watch_mutex;            // opening, changing and closing watches
int g_signalfd = -1;                 // the helper thread's, for g_watched
std::atomic<int> g_forwarding{0};    // forward() calls in progress

// Async-signal-safe.
void forward(const signalfd_siginfo& record) {
    if (record.ssi_signo >= 64) return;
    const uint64_t bit = uint64_t{1} << record.ssi_signo;
    g_forwarding.fetch_add(1);
    for (auto& watch : g_watches) {
        const int fd = watch.write_fd.load();
        if (fd >= 0 && (watch.mask.load() & bit)) {
            // A full pipe drops the record; Linux coalesces signals too.
            [[maybe_unused]] const ssize_t written = write(fd, &record, sizeof(record));
        }
    }
    g_forwarding.fetch_sub(1);
}

signalfd_siginfo record_of(int host_signal, const siginfo_t* info) {
    signalfd_siginfo record;
    std::memset(&record, 0, sizeof(record));
    record.ssi_signo = static_cast<uint32_t>(host_signal);
    if (info) {
        record.ssi_errno = info->si_errno;
        record.ssi_code = info->si_code;
        record.ssi_pid = static_cast<uint32_t>(info->si_pid);
        record.ssi_uid = info->si_uid;
        if (host_signal == SIGCHLD) record.ssi_status = info->si_status;
        record.ssi_ptr = reinterpret_cast<uint64_t>(info->si_ptr);
    }
    return record;
}

siginfo_t siginfo_of(const signalfd_siginfo& record) {
    siginfo_t info;
    std::memset(&info, 0, sizeof(info));
    info.si_signo = static_cast<int>(record.ssi_signo);
    info.si_errno = record.ssi_errno;
    info.si_code = record.ssi_code;
    info.si_pid = static_cast<pid_t>(record.ssi_pid);
    info.si_uid = record.ssi_uid;
    info.si_status = record.ssi_status;
    info.si_ptr = reinterpret_cast<void*>(record.ssi_ptr);
    return info;
}

void host_handler(int host_signal, siginfo_t* info, void*) {
    const int saved_errno = errno;
    if (host_signal > 0 && host_signal < 64) {
        const uint64_t bit = uint64_t{1} << host_signal;
        if (g_watched.load() & bit) forward(record_of(host_signal, info));
        if (boxarm::Cpu* cpu = boxarm::Cpu::running()) {
            if (info) t_info[host_signal] = *info;
            __atomic_fetch_or(&t_pending, bit, __ATOMIC_SEQ_CST);
            cpu->interrupt();
        } else {
            if (info) g_process_info[host_signal] = *info;
            g_process_pending.fetch_or(bit);
            g_scanning.fetch_add(1);
            for (auto& slot : g_cpus)
                if (boxarm::Cpu* cpu = slot.load()) cpu->interrupt();
            g_scanning.fetch_sub(1);
        }
    }
    errno = saved_errno;
}

sigset_t current_mask() {
    sigset_t mask;
    pthread_sigmask(SIG_SETMASK, nullptr, &mask);
    return mask;
}

// Host signals pending for this thread that its mask lets through.
uint64_t deliverable(const sigset_t& mask) {
    uint64_t candidates = __atomic_load_n(&t_pending, __ATOMIC_SEQ_CST) | g_process_pending.load();
    uint64_t result = 0;
    while (candidates) {
        const int host_signal = __builtin_ctzll(candidates);
        candidates &= candidates - 1;
        if (sigismember(&mask, host_signal) != 1) result |= uint64_t{1} << host_signal;
    }
    return result;
}

// Takes one deliverable signal, with its siginfo. False if there is none.
bool claim(const sigset_t& mask, int& host_signal, siginfo_t& info) {
    for (uint64_t mine = __atomic_load_n(&t_pending, __ATOMIC_SEQ_CST); mine; mine &= mine - 1) {
        const int candidate = __builtin_ctzll(mine);
        if (sigismember(&mask, candidate) == 1) continue;
        const uint64_t bit = uint64_t{1} << candidate;
        // The host handler only adds bits, so this cannot lose one.
        if (__atomic_fetch_and(&t_pending, ~bit, __ATOMIC_SEQ_CST) & bit) {
            host_signal = candidate;
            info = t_info[candidate];
            return true;
        }
    }
    for (uint64_t shared = g_process_pending.load(); shared; shared &= shared - 1) {
        const int candidate = __builtin_ctzll(shared);
        if (sigismember(&mask, candidate) == 1) continue;
        const uint64_t bit = uint64_t{1} << candidate;
        if (g_process_pending.fetch_and(~bit) & bit) {  // another thread may have taken it
            host_signal = candidate;
            info = g_process_info[candidate];
            return true;
        }
    }
    return false;
}

// The host disposition for a guest signal: the host handler while the guest
// has a handler or the signal is watched, else the guest's SIG_DFL/SIG_IGN.
// Call with g_actions_mutex held. Returns 0 or a Linux errno.
int apply_host_locked(unsigned guest_signal) {
    const int host_signal = guest_signals[guest_signal];
    if (!host_signal || synchronous(host_signal)) return 0;
    const Action& action = g_actions[guest_signal];
    const bool watched = g_watched.load() & (uint64_t{1} << host_signal);
    struct sigaction install {};
    sigemptyset(&install.sa_mask);
    apply_guest_signal_mask(install.sa_mask, action.mask, false);
    if (action.handler > 1 || watched) {
        // The host handler only records the signal; SA_ONSTACK, SA_NODEFER
        // and SA_RESETHAND are applied when the guest frame is built. A
        // watched signal the guest ignores must not interrupt its syscalls.
        install.sa_sigaction = host_handler;
        install.sa_flags = SA_SIGINFO;
        if (action.handler <= 1 || (action.flags & kRestart)) install.sa_flags |= SA_RESTART;
        if (action.flags & kNoCldStop) install.sa_flags |= SA_NOCLDSTOP;
    } else {
        install.sa_handler = action.handler ? SIG_IGN : SIG_DFL;
        for (const auto& [guest_flag, host_flag] : kFlags)
            if (action.flags & guest_flag) install.sa_flags |= host_flag;
        install.sa_flags &= ~SA_SIGINFO;
    }
    return ::sigaction(host_signal, &install, nullptr) < 0 ? errno : 0;
}

// Before the host disposition changes for a signal the guest never set:
// keep what it was as the guest's. False if a native library's handler is
// installed, which is left alone.
bool capture_locked(unsigned guest_signal) {
    Action& slot = g_actions[guest_signal];
    if (slot.set) return true;
    const int host_signal = guest_signals[guest_signal];
    struct sigaction host {};
    if (!host_signal || ::sigaction(host_signal, nullptr, &host) < 0) return false;
    if ((host.sa_flags & SA_SIGINFO) && host.sa_sigaction == host_handler) return true;
    if (host.sa_handler != SIG_DFL && host.sa_handler != SIG_IGN) return false;
    slot = Action{host.sa_handler == SIG_IGN ? 1u : 0u, 0, host_to_guest_signal_mask(host.sa_mask), 0, true};
    for (const auto& [guest_flag, host_flag] : kFlags)
        if (host.sa_flags & host_flag) slot.flags |= guest_flag;
    slot.flags &= ~kSigInfo;
    return true;
}

void raise_default(int host_signal) {
    struct sigaction action {};
    action.sa_handler = SIG_DFL;
    sigaction(host_signal, &action, nullptr);
    sigset_t only;
    sigemptyset(&only);
    sigaddset(&only, host_signal);
    pthread_sigmask(SIG_UNBLOCK, &only, nullptr);
    raise(host_signal);
    // Still here: a stop signal, now continued. Put the disposition back.
    if (const int guest_signal = guest_number(host_signal)) {
        std::lock_guard lock(g_actions_mutex);
        apply_host_locked(static_cast<unsigned>(guest_signal));
    }
}

int guest_code(const siginfo_t& info) {
    switch (info.si_code) {
    case SI_USER:
    case SI_TKILL: return 0x10001;  // SI_USER: raise() and pthread_kill are tgkill on Linux
    case SI_QUEUE: return 0x10002;
    case SI_TIMER: return 0x10003;
    case SI_ASYNCIO: return 0x10004;
    case SI_MESGQ: return 0x10005;
    default: return info.si_code;  // CLD_*, POLL_* and the fault codes share values
    }
}

Siginfo guest_siginfo(int guest_signal, int host_signal, const siginfo_t& info) {
    Siginfo result{};
    result.signo = guest_signal;
    result.error = boxarm::darwin::errno_from_linux(info.si_errno);
    result.code = guest_code(info);
    result.pid = info.si_pid;
    result.uid = info.si_uid;
    if (host_signal == SIGCHLD)
        result.status = info.si_code == CLD_EXITED ? info.si_status : guest_number(info.si_status);
    result.value = reinterpret_cast<uint64_t>(info.si_ptr);
    return result;
}

// --- the alternate signal stack -------------------------------------------------

thread_local GuestStack t_altstack{0, 0, kSsDisable, 0};

// After sigsuspend: the mask the next frame's sigreturn restores.
thread_local bool t_has_saved_mask;
thread_local sigset_t t_saved_mask;

bool on_altstack(uint64_t sp) {
    return !(t_altstack.flags & kSsDisable) && sp > t_altstack.sp && sp <= t_altstack.sp + t_altstack.size;
}

// --- delivery -----------------------------------------------------------------

void install_default(unsigned guest_signal) {
    std::lock_guard lock(g_actions_mutex);
    g_actions[guest_signal] = Action{0, 0, 0, 0, true};
    apply_host_locked(guest_signal);
}

void deliver_one(boxarm::Cpu& cpu, int host_signal, const siginfo_t& info, const GuestMemory& memory) {
    const int guest_signal = guest_number(host_signal);
    if (!guest_signal) return;
    Action action;
    {
        std::lock_guard lock(g_actions_mutex);
        action = g_actions[guest_signal];
    }
    if (!action.set || action.handler <= 1) {
        // The disposition changed after the host caught the signal.
        if (action.handler == 0 && default_is_fatal(host_signal)) raise_default(host_signal);
        return;
    }

    const sigset_t old_mask = t_has_saved_mask ? t_saved_mask : current_mask();
    t_has_saved_mask = false;
    const uint64_t interrupted_sp = cpu.sp();
    const bool was_on_altstack = on_altstack(interrupted_sp);
    const bool switch_stack = (action.flags & kOnStack) && !(t_altstack.flags & kSsDisable) && !was_on_altstack;
    uint64_t top = switch_stack ? t_altstack.sp + t_altstack.size : interrupted_sp - kRedZone;
    top &= ~uint64_t{15};
    const uint64_t mcontext = (top - sizeof(Mcontext64)) & ~uint64_t{15};
    const uint64_t siginfo = (mcontext - sizeof(Siginfo)) & ~uint64_t{15};
    const uint64_t ucontext = (siginfo - sizeof(Ucontext64)) & ~uint64_t{15};
    if (!memory(ucontext, top - ucontext)) {
        // No room for a frame: the kernel kills the process here too.
        fprintf(stderr, "arm64 JIT: no guest stack to deliver signal %d (sp 0x%llx)\n", guest_signal,
                static_cast<unsigned long long>(interrupted_sp));
        raise_default(SIGSEGV);
        return;
    }

    Mcontext64 state{};
    for (int i = 0; i < 29; ++i) state.x[i] = cpu.reg(i);
    state.fp = cpu.reg(29);
    state.lr = cpu.reg(30);
    state.sp = interrupted_sp;
    state.pc = cpu.pc();
    state.cpsr = cpu.nzcv();
    for (int i = 0; i < 32; ++i) {
        const auto v = cpu.vec(i);
        state.v[i] = {v[0], v[1]};
    }
    state.fpsr = cpu.fpsr();
    state.fpcr = cpu.fpcr();
    std::memcpy(reinterpret_cast<void*>(mcontext), &state, sizeof(state));

    const Siginfo guest_info = guest_siginfo(guest_signal, host_signal, info);
    std::memcpy(reinterpret_cast<void*>(siginfo), &guest_info, sizeof(guest_info));

    Ucontext64 context{};
    context.onstack = was_on_altstack;
    context.sigmask = host_to_guest_signal_mask(old_mask);
    context.stack = t_altstack;
    if (was_on_altstack) context.stack.flags |= kSsOnStack;
    context.mcsize = sizeof(Mcontext64);
    context.mcontext = mcontext;
    std::memcpy(reinterpret_cast<void*>(ucontext), &context, sizeof(context));

    // The handler runs with its mask, and its own signal unless SA_NODEFER.
    sigset_t block;
    sigemptyset(&block);
    apply_guest_signal_mask(block, action.mask, false);
    if (!(action.flags & kNoDefer)) sigaddset(&block, host_signal);
    pthread_sigmask(SIG_BLOCK, &block, nullptr);
    if ((action.flags & kResetHand) && host_signal != SIGILL && host_signal != SIGTRAP)
        install_default(guest_signal);

    const int style = (action.flags & kSigInfo) ? kUcFlavor : kUcTrad;
    cpu.set_sp(ucontext);
    if (action.trampoline) {
        // _sigtramp(catcher, style, sig, siginfo, ucontext, token)
        cpu.set_reg(0, action.handler);
        cpu.set_reg(1, style);
        cpu.set_reg(2, guest_signal);
        cpu.set_reg(3, siginfo);
        cpu.set_reg(4, ucontext);
        cpu.set_reg(5, 0);
        cpu.set_pc(action.trampoline);
    } else {
        // No trampoline: call the handler itself. It cannot return.
        cpu.set_reg(0, guest_signal);
        cpu.set_reg(1, siginfo);
        cpu.set_reg(2, ucontext);
        cpu.set_reg(30, 0);
        cpu.set_pc(action.handler);
    }
}

}  // namespace

// --- syscalls -------------------------------------------------------------------

int sigaction(unsigned signal, const GuestSigactionIn* action, GuestSigaction* old) {
    if (!signal || signal >= std::size(guest_signals)) return EINVAL;
    const int host_signal = guest_signals[signal];  // 0 for SIGEMT and SIGINFO
    if (action && (host_signal == SIGKILL || host_signal == SIGSTOP)) return EINVAL;

    std::lock_guard lock(g_actions_mutex);
    struct sigaction host {};
    if (host_signal && ::sigaction(host_signal, nullptr, &host) < 0) return errno;
    const bool ours = (host.sa_flags & SA_SIGINFO) && host.sa_sigaction == host_handler;
    const bool foreign = !ours && host.sa_handler != SIG_DFL && host.sa_handler != SIG_IGN;
    Action& slot = g_actions[signal];

    GuestSigaction previous{};
    if (slot.set) {
        previous = {slot.handler, slot.mask, slot.flags};
    } else if (host_signal && !foreign) {
        previous.handler = host.sa_handler == SIG_IGN ? 1 : 0;
        previous.mask = host_to_guest_signal_mask(host.sa_mask);
        for (const auto& [guest_flag, host_flag] : kFlags)
            if (host.sa_flags & host_flag) previous.flags |= guest_flag;
    }

    if (action) {
        // A native library's handler is left alone. Fault signals are only
        // recorded (see synchronous()).
        if (foreign && !synchronous(host_signal)) return EOPNOTSUPP;
        const Action saved = slot;
        slot = Action{action->handler, action->trampoline, action->mask, action->flags, true};
        if (const int error = apply_host_locked(signal)) {
            slot = saved;
            return error;
        }
    }
    if (old) *old = previous;
    return 0;
}

int sigaltstack(const boxarm::Cpu& cpu, const GuestStack* stack, GuestStack* old) {
    const bool on = on_altstack(cpu.sp());
    GuestStack previous = t_altstack;
    if (on) previous.flags = kSsOnStack;
    if (stack) {
        if (on) return EPERM;
        if (stack->flags & ~kSsDisable) return EINVAL;
        if (stack->flags & kSsDisable) {
            t_altstack = {0, 0, kSsDisable, 0};
        } else {
            if (stack->size < kMinSigStackSize) return ENOMEM;
            t_altstack = {stack->sp, stack->size, 0, 0};
        }
    }
    if (old) *old = previous;
    return 0;
}

int sigreturn(boxarm::Cpu& cpu, uint64_t ucontext, uint64_t style, const GuestMemory& memory) {
    if (!ucontext) {
        // _sigunaltstack() from longjmp: the alternate stack's use is derived
        // from SP here, so there is nothing to reset.
        return style == kUcSetAltStack || style == kUcResetAltStack ? 0 : EINVAL;
    }
    if (!memory(ucontext, sizeof(Ucontext64))) return EFAULT;
    Ucontext64 context;
    std::memcpy(&context, reinterpret_cast<const void*>(ucontext), sizeof(context));
    if (context.mcsize < sizeof(Mcontext64) || !memory(context.mcontext, sizeof(Mcontext64))) return EINVAL;
    Mcontext64 state;
    std::memcpy(&state, reinterpret_cast<const void*>(context.mcontext), sizeof(state));

    for (int i = 0; i < 29; ++i) cpu.set_reg(i, state.x[i]);
    cpu.set_reg(29, state.fp);
    cpu.set_reg(30, state.lr);
    cpu.set_sp(state.sp);
    cpu.set_pc(state.pc);
    cpu.set_nzcv(state.cpsr);
    for (int i = 0; i < 32; ++i) cpu.set_vec(i, {state.v[i].low, state.v[i].high});
    cpu.set_fpsr(state.fpsr);
    cpu.set_fpcr(state.fpcr);

    sigset_t mask = current_mask();  // keeps host-only signals as they are
    apply_guest_signal_mask(mask, context.sigmask, true);
    pthread_sigmask(SIG_SETMASK, &mask, nullptr);
    mask_changed(cpu);
    return 0;
}

namespace {

void helper_main() {
    // Blocks everything, so the kernel only hands it signals that every
    // thread blocks: those it reads from the signalfd.
    sigset_t all;
    sigfillset(&all);
    pthread_sigmask(SIG_SETMASK, &all, nullptr);
    for (;;) {
        pollfd ready{g_signalfd, POLLIN, 0};
        if (poll(&ready, 1, -1) < 0) continue;
        signalfd_siginfo records[16];
        const ssize_t got = read(g_signalfd, records, sizeof(records));
        if (got <= 0) continue;
        for (size_t i = 0; i < size_t(got) / sizeof(records[0]); ++i) {
            const auto& record = records[i];
            forward(record);
            if (record.ssi_signo >= 64) continue;
            // Still pending for the guest, which blocks it everywhere.
            g_process_info[record.ssi_signo] = siginfo_of(record);
            g_process_pending.fetch_or(uint64_t{1} << record.ssi_signo);
            g_scanning.fetch_add(1);
            for (auto& slot : g_cpus)
                if (boxarm::Cpu* cpu = slot.load()) cpu->interrupt();
            g_scanning.fetch_sub(1);
        }
    }
}

// Call with g_watch_mutex held. Returns 0 or a Linux errno.
int update_watched_locked() {
    uint64_t now = 0;
    for (const auto& watch : g_watches)
        if (watch.write_fd.load() >= 0) now |= watch.mask.load();
    const uint64_t before = g_watched.exchange(now);
    sigset_t set;
    sigemptyset(&set);
    for (int host_signal = 1; host_signal < 64; ++host_signal)
        if (now & (uint64_t{1} << host_signal)) sigaddset(&set, host_signal);
    if (g_signalfd < 0 && now) {
        g_signalfd = signalfd(-1, &set, SFD_NONBLOCK | SFD_CLOEXEC);
        if (g_signalfd < 0) return errno;
        std::thread(helper_main).detach();
    } else if (g_signalfd >= 0) {
        signalfd(g_signalfd, &set, 0);
    }
    std::lock_guard lock(g_actions_mutex);
    for (unsigned guest_signal = 1; guest_signal < std::size(guest_signals); ++guest_signal) {
        const int host_signal = guest_signals[guest_signal];
        if (!host_signal || !((before ^ now) & (uint64_t{1} << host_signal))) continue;
        if (capture_locked(guest_signal)) apply_host_locked(guest_signal);
    }
    return 0;
}

}  // namespace

int watch(int fd, uint32_t guest_mask, int flags) {
    uint64_t mask = 0;
    for (unsigned i = 1; i < std::size(guest_signals); ++i) {
        const int host_signal = guest_signals[i];
        if (host_signal && (guest_mask & (uint32_t{1} << (i - 1))) && !synchronous(host_signal) &&
            host_signal != SIGKILL && host_signal != SIGSTOP)
            mask |= uint64_t{1} << host_signal;
    }
    std::lock_guard lock(g_watch_mutex);
    Watch* target = nullptr;
    if (fd >= 0) {
        for (auto& watch : g_watches)
            if (watch.read_fd == fd) target = &watch;
        if (!target) return -EBADF;
        target->mask = mask;
    } else {
        for (auto& watch : g_watches)
            if (watch.read_fd < 0) {
                target = &watch;
                break;
            }
        if (!target) return -EMFILE;
        int fds[2];
        if (pipe2(fds, O_CLOEXEC | O_NONBLOCK) < 0) return -errno;
        if (!(flags & SFD_NONBLOCK)) fcntl(fds[0], F_SETFL, fcntl(fds[0], F_GETFL) & ~O_NONBLOCK);
        if (!(flags & SFD_CLOEXEC)) fcntl(fds[0], F_SETFD, 0);
        target->read_fd = fds[0];
        target->mask = mask;
        target->write_fd = fds[1];
    }
    if (const int error = update_watched_locked()) return -error;
    return target->read_fd;
}

bool unwatch(int fd) {
    std::lock_guard lock(g_watch_mutex);
    for (auto& watch : g_watches) {
        if (watch.read_fd != fd || fd < 0) continue;
        const int write_fd = watch.write_fd.exchange(-1);
        watch.mask = 0;
        watch.read_fd = -1;
        update_watched_locked();
        // A handler may have loaded the descriptor before it was cleared.
        while (g_forwarding.load()) sched_yield();
        close(write_fd);
        close(fd);
        return true;
    }
    return false;
}

uint32_t pending() {
    uint64_t bits = __atomic_load_n(&t_pending, __ATOMIC_SEQ_CST) | g_process_pending.load();
    uint32_t mask = 0;
    while (bits) {
        const int host_signal = __builtin_ctzll(bits);
        bits &= bits - 1;
        if (const int guest = guest_number(host_signal)) mask |= uint32_t{1} << (guest - 1);
    }
    return mask;
}

void mask_changed(boxarm::Cpu& cpu) {
    if (deliverable(current_mask())) cpu.interrupt();  // stops after the current syscall
}

void deliver(boxarm::Cpu& cpu, const GuestMemory& memory) {
    // Each frame is built on the state the previous one left, so several
    // pending signals nest as they would on the kernel: the last one's
    // handler runs first.
    for (int frames = 0; frames < 32; ++frames) {
        int host_signal;
        siginfo_t info;
        if (!claim(current_mask(), host_signal, info)) break;
        deliver_one(cpu, host_signal, info, memory);
    }
    if (t_has_saved_mask) {  // sigsuspend woke for nothing deliverable
        t_has_saved_mask = false;
        pthread_sigmask(SIG_SETMASK, &t_saved_mask, nullptr);
    }
}

void suspended(boxarm::Cpu& cpu, const sigset_t& original) {
    t_saved_mask = original;
    t_has_saved_mask = true;
    cpu.interrupt();
}

ThreadScope::ThreadScope(boxarm::Cpu& cpu) {
    for (int i = 0; i < kSlots; ++i) {
        boxarm::Cpu* expected = nullptr;
        if (g_cpus[i].compare_exchange_strong(expected, &cpu)) {
            slot_ = i;
            break;
        }
    }
    if (g_process_pending.load()) cpu.interrupt();  // maybe one waits for an unblocked thread
}

ThreadScope::~ThreadScope() {
    if (slot_ < 0) return;
    g_cpus[slot_].store(nullptr);
    // A host handler on another thread may still be about to interrupt it.
    while (g_scanning.load()) sched_yield();
}

}  // namespace arm64_signals
