/*
 This file is part of Darling.
 Copyright (C) 2026 Darling Developers
 Licensed under GPLv3.
*/

// Freestanding arm64 guest for the signal-delivery test, linked flat at 0
// (link.ld) with only PC-relative addressing. It uses Darwin syscall numbers
// and its own copy of libplatform's _sigtramp. Syscall 3 (check) and
// 900-914 (signals from other host threads, watches) belong to the driver.
typedef unsigned long u64;
#define SIGUSR1 30
#define SIGUSR2 31
#define SA_ONSTACK 1
#define SA_RESETHAND 4
#define SA_SIGINFO 0x40

static long sc(long n, long a, long b, long c) {
    register long x16 __asm__("x16") = n;
    register long x0 __asm__("x0") = a;
    register long x1 __asm__("x1") = b;
    register long x2 __asm__("x2") = c;
    __asm__ volatile("svc #0x80" : "+r"(x0), "+r"(x1), "+r"(x2) : "r"(x16) : "memory", "cc");
    return x0;
}
#define CHECK(c) sc(3, (c) ? 1 : 0, __LINE__, 0)

struct siginfo { int signo, err, code, pid; unsigned uid; int status; u64 addr, value; long band; u64 pad[7]; };
struct stack { u64 sp, size; int flags, pad; };
struct mcontext { u64 far; unsigned esr, exc; u64 x[29], fp, lr, sp, pc; unsigned cpsr, flags; };
struct ucontext { int onstack; unsigned mask; struct stack st; u64 link, mcsize; struct mcontext* mc; };
struct sa_in { u64 handler, tramp; unsigned mask, flags; };
struct sa_out { u64 handler; unsigned mask, flags; };

// libplatform's generic _sigtramp
static void tramp(void (*h)(int, struct siginfo*, struct ucontext*), int style, int sig,
                  struct siginfo* si, struct ucontext* uc, long token) {
    (void)style;
    h(sig, si, uc);
    sc(184, (long)uc, 30, token);
    __builtin_trap();
}

static void set(int sig, void* handler, unsigned mask, unsigned flags) {
    struct sa_in in = {(u64)handler, (u64)tramp, mask, flags};
    CHECK(sc(46, sig, (long)&in, 0) == 0);
}
static void raise_sig(int sig) { sc(37, 0, sig, 0); }
static void block(int sig, int how) {  // how 1 block, 2 unblock
    unsigned m = 1u << (sig - 1);
    sc(48, how, (long)&m, 0);
}

static volatile int count1, count2, last_signo, order[8], norder, flag;
static volatile u64 handler_sp;
static volatile int handler_onstack;

static void h1(int sig, struct siginfo* si, struct ucontext* uc) {
    count1++;
    last_signo = si->signo;
    order[norder++] = 1;
    // Clobber FP registers: the interrupted code's must survive.
    volatile double x = 3.0;
    for (int i = 0; i < 10; i++) x = x * 1.1 + 0.5;
    (void)x;
    (void)sig; (void)uc;
}

static void h2_raises(int sig, struct siginfo* si, struct ucontext* uc) {
    (void)si; (void)uc; (void)sig;
    order[norder++] = 2;
    raise_sig(SIGUSR1);   // handled (h1) inside this handler
    order[norder++] = 3;
}

static void h_alt(int sig, struct siginfo* si, struct ucontext* uc) {
    (void)sig; (void)si; (void)uc;
    int local;
    handler_sp = (u64)&local;
    struct stack cur;
    sc(53, 0, (long)&cur, 0);
    handler_onstack = cur.flags;
}

static void h_flag(int sig, struct siginfo* si, struct ucontext* uc) {
    (void)sig; (void)si; (void)uc;
    flag = 1;
}

static void h_count2(int sig, struct siginfo* si, struct ucontext* uc) {
    (void)sig; (void)si; (void)uc;
    count2++;
}

static void landing(long v) {
    CHECK(v == 77);
    sc(1, 0, 0, 0);  // exit
    __builtin_trap();
}
static void h_redirect(int sig, struct siginfo* si, struct ucontext* uc) {
    (void)sig; (void)si;
    uc->mc->pc = (u64)landing;
    uc->mc->x[0] = 77;
}

static char altstack[65536] __attribute__((aligned(16)));

void entry(void) {
    // 1. Self-sent signal with SA_SIGINFO; state and FP regs survive.
    set(SIGUSR1, h1, 0, SA_SIGINFO);
    volatile double keep = 1.25;
    double d = keep * 2;
    raise_sig(SIGUSR1);
    CHECK(count1 == 1 && last_signo == SIGUSR1);
    CHECK(d == 2.5);

    // 2. Blocked signals wait, show as pending, run on unblock.
    block(SIGUSR1, 1);
    raise_sig(SIGUSR1);
    CHECK(count1 == 1);
    unsigned pend = 0;
    sc(52, (long)&pend, 0, 0);
    CHECK(pend & (1u << (SIGUSR1 - 1)));
    block(SIGUSR1, 2);
    CHECK(count1 == 2);

    // 3. A signal raised inside another handler runs inside it.
    set(SIGUSR2, h2_raises, 0, 0);
    norder = 0;
    raise_sig(SIGUSR2);
    CHECK(norder == 3 && order[0] == 2 && order[1] == 1 && order[2] == 3);

    // 4. The handler's own signal is blocked while it runs, and the mask is
    //    restored after.
    unsigned cur = 0;
    sc(48, 1, 0, (long)&cur);
    CHECK((cur & (3u << (SIGUSR1 - 1))) == 0);

    // 5. SA_RESETHAND: the disposition reverts to SIG_DFL.
    set(SIGUSR2, h1, 0, SA_RESETHAND);
    raise_sig(SIGUSR2);
    struct sa_out old = {123, 0, 0};
    sc(46, SIGUSR2, 0, (long)&old);
    CHECK(old.handler == 0 && count1 == 4);

    // 6. SA_ONSTACK on an alternate stack.
    struct stack st = {0, sizeof altstack, 0, 0};
    __asm__ volatile("adrp %0, altstack\n add %0, %0, :lo12:altstack" : "=r"(st.sp));
    CHECK(sc(53, (long)&st, 0, 0) == 0);
    set(SIGUSR2, h_alt, 0, SA_ONSTACK);
    raise_sig(SIGUSR2);
    CHECK(handler_sp > (u64)altstack && handler_sp < (u64)altstack + sizeof altstack);
    CHECK(handler_onstack == 1);
    struct stack after;
    sc(53, 0, (long)&after, 0);
    CHECK(after.flags == 0);  // off it again

    // 7. Caught by a thread with no guest CPU while blocked here.
    set(SIGUSR1, h1, 0, 0);
    block(SIGUSR1, 1);
    sc(900, 0, 0, 0);  // the driver's helper thread takes a SIGUSR1
    CHECK(count1 == 4);
    block(SIGUSR1, 2);
    CHECK(count1 == 5);

    // 8. Asynchronous: interrupts a loop with no syscalls.
    set(SIGUSR1, h_flag, 0, 0);
    sc(901, 0, 0, 0);  // the driver tgkills this thread in 20 ms
    while (!flag) {}
    CHECK(flag == 1);

    // 10. sigsuspend: the handler runs under the suspend mask, and the
    //     original mask (SIGUSR1 blocked) is back afterwards.
    flag = 0;
    block(SIGUSR1, 1);
    sc(901, 0, 0, 0);
    unsigned empty = 0;
    sc(111, (long)&empty, 0, 0);
    CHECK(flag == 1);
    unsigned now = 0;
    sc(48, 1, 0, (long)&now);
    CHECK(now & (1u << (SIGUSR1 - 1)));
    // A signal already caught and waiting makes sigsuspend return at once.
    flag = 0;
    raise_sig(SIGUSR1);  // blocked: stays pending
    sc(111, (long)&empty, 0, 0);
    CHECK(flag == 1);
    block(SIGUSR1, 2);

    // 11. EVFILT_SIGNAL watches record every attempt, whatever the
    //     disposition and mask, and leave the disposition to the guest.
    set(SIGUSR2, (void*)1, 0, 0);  // SIG_IGN
    long wfd = sc(910, 1u << (SIGUSR2 - 1), 0, 0);
    CHECK(wfd >= 0);
    int signo = 0;
    raise_sig(SIGUSR2);  // ignored, still recorded
    CHECK(sc(911, wfd, (long)&signo, 0) == 1 && signo == 12);  // Linux numbering, as signalfd
    block(SIGUSR2, 1);
    sc(913, SIGUSR2, 0, 0);  // to the process, blocked in every thread
    signo = 0;
    CHECK(sc(911, wfd, (long)&signo, 0) == 1 && signo == 12);
    block(SIGUSR2, 2);  // now delivered to the guest: ignored
    set(SIGUSR2, h_count2, 0, 0);
    raise_sig(SIGUSR2);
    CHECK(count2 == 1 && sc(911, wfd, (long)&signo, 0) == 1);
    set(SIGUSR2, (void*)1, 0, 0);
    sc(912, wfd, 0, 0);  // unwatch: the host ignores it again
    CHECK(sc(914, SIGUSR2, 0, 0) == 1);
    raise_sig(SIGUSR2);
    CHECK(count2 == 1);

    // 9. The handler edits the ucontext: sigreturn resumes there.
    set(SIGUSR2, h_redirect, 0, SA_SIGINFO);
    raise_sig(SIGUSR2);
    CHECK(0);  // not reached
    sc(1, 1, 0, 0);
}
