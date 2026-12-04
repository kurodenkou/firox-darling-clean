/*
 This file is part of Darling.
 Copyright (C) 2026 Darling Developers
 Licensed under GPLv3.
*/

// Guest signal delivery for the ARM64 loader, as XNU does it on arm64.
//
// A host handler only records a signal and interrupts the guest CPU of the
// thread it ran on. At the next block boundary the CPU's interrupt hook
// pushes a Darwin siginfo, ucontext and mcontext64 onto the guest stack (or
// the alternate signal stack) and enters the trampoline the guest passed to
// __sigaction (libplatform's _sigtramp), which calls the handler and then
// __sigreturn. sigreturn restores every register and the signal mask from
// the ucontext, so handlers may also leave through siglongjmp or switch
// contexts, as on macOS.
//
// This file depends only on the BoxArm CPU and libc, so it can be tested
// outside Darling.

#pragma once

#include <signal.h>

#include <cstddef>
#include <cstdint>
#include <functional>
#include <iterator>

#include "cpu/cpu.h"

// Darwin signal numbers to Linux ones. Darwin's sigset_t is 32 bits wide,
// bit n - 1 standing for signal n.
inline constexpr int guest_signals[] = {
    0, SIGHUP, SIGINT, SIGQUIT, SIGILL, SIGTRAP, SIGABRT, 0, SIGFPE,
    SIGKILL, SIGBUS, SIGSEGV, SIGSYS, SIGPIPE, SIGALRM, SIGTERM, SIGURG,
    SIGSTOP, SIGTSTP, SIGCONT, SIGCHLD, SIGTTIN, SIGTTOU, SIGIO,
    SIGXCPU, SIGXFSZ, SIGVTALRM, SIGPROF, SIGWINCH, 0, SIGUSR1, SIGUSR2,
};

inline void apply_guest_signal_mask(sigset_t& host, uint32_t guest, bool replace) {
    for (unsigned i = 1; i < std::size(guest_signals); ++i) {
        const int signal = guest_signals[i];
        if (!signal) continue;
        if (guest & (uint32_t{1} << (i - 1)))
            sigaddset(&host, signal);
        else if (replace)
            sigdelset(&host, signal);
    }
}

inline uint32_t host_to_guest_signal_mask(const sigset_t& host) {
    uint32_t guest = 0;
    for (unsigned i = 1; i < std::size(guest_signals); ++i)
        if (guest_signals[i] && sigismember(&host, guest_signals[i]) == 1)
            guest |= uint32_t{1} << (i - 1);
    return guest;
}

namespace arm64_signals {

// struct __sigaction as libc passes it to the __sigaction syscall.
struct GuestSigactionIn {
    uint64_t handler;
    uint64_t trampoline;
    uint32_t mask;
    uint32_t flags;
};
// struct sigaction as the syscall returns the old one.
struct GuestSigaction {
    uint64_t handler;
    uint32_t mask;
    uint32_t flags;
};
// stack_t
struct GuestStack {
    uint64_t sp;
    uint64_t size;
    int32_t flags;
    int32_t padding;
};
static_assert(sizeof(GuestSigactionIn) == 24 && sizeof(GuestSigaction) == 16 && sizeof(GuestStack) == 24);

// Darwin sa_flags
inline constexpr uint32_t kOnStack = 0x01, kRestart = 0x02, kResetHand = 0x04, kNoCldStop = 0x08,
                          kNoDefer = 0x10, kNoCldWait = 0x20, kSigInfo = 0x40;
// stack_t flags
inline constexpr int32_t kSsOnStack = 0x1, kSsDisable = 0x4;
inline constexpr uint64_t kMinSigStackSize = 32768;
// sigreturn styles (x1)
inline constexpr int kUcTrad = 1, kUcFlavor = 30;
inline constexpr uint32_t kUcSetAltStack = 0x40000000, kUcResetAltStack = 0x80000000;

// Whether guest memory [address, address + size) is mapped and writable.
using GuestMemory = std::function<bool(uint64_t address, size_t size)>;

// The syscalls. Each returns 0 or a Linux errno.
int sigaction(unsigned signal, const GuestSigactionIn* action, GuestSigaction* old);
int sigaltstack(const boxarm::Cpu& cpu, const GuestStack* stack, GuestStack* old);
// On success the CPU's registers are the ones in the ucontext: the caller
// must not write a syscall result.
int sigreturn(boxarm::Cpu& cpu, uint64_t ucontext, uint64_t style, const GuestMemory& memory);
// Signals pending for this thread (caught but not yet delivered), as a
// Darwin mask, to add to the host's sigpending().
uint32_t pending();

// sigsuspend returned: the thread's mask is still the suspend mask. The
// next frame restores `original` on sigreturn, as XNU does; if nothing is
// delivered, `original` is restored right away.
void suspended(boxarm::Cpu& cpu, const sigset_t& original);

// Call after the thread's signal mask changed: signals it unblocked that
// are pending get delivered once the current syscall returns.
void mask_changed(boxarm::Cpu& cpu);

// The interrupt hook's part: deliver what is pending and not blocked.
void deliver(boxarm::Cpu& cpu, const GuestMemory& memory);

// EVFILT_SIGNAL for the guest's kqueue (ARM64_KQ_SIGNALFD). macOS records
// every attempt to send a watched signal, whatever its disposition and
// whether it is blocked, and still delivers it normally. A Linux signalfd
// only sees signals that are blocked, so instead a watch is a pipe yielding
// struct signalfd_siginfo records (Linux numbering, as from signalfd):
//  - while a signal is watched, the host handler stays installed even if
//    the guest's disposition is SIG_DFL or SIG_IGN; it writes a record to
//    each watch, then the guest's disposition applies as usual;
//  - a helper thread that blocks every signal drains a real signalfd for
//    the watched signals, so a process-directed signal that every guest
//    thread blocks is still recorded; it then stays pending for the guest.
// fd < 0 opens a watch (returns its descriptor), a watch's descriptor
// changes its mask. `flags` takes SFD_NONBLOCK and SFD_CLOEXEC. Returns a
// negative Linux errno on failure.
int watch(int fd, uint32_t guest_mask, int flags);
// Closes `fd` if it is a watch. False if it is not one.
bool unwatch(int fd);

// Registers a guest CPU for the run of one thread, so that a signal caught
// by a thread without one (a native library's helper thread, say) still
// reaches a guest thread.
class ThreadScope {
public:
    explicit ThreadScope(boxarm::Cpu& cpu);
    ~ThreadScope();
    ThreadScope(const ThreadScope&) = delete;
    ThreadScope& operator=(const ThreadScope&) = delete;

private:
    int slot_ = -1;
};

}  // namespace arm64_signals
