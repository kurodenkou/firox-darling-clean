// Guest signal handlers: delivery from raise/kill, while blocked in a
// syscall, and in the middle of a pure compute loop; masks; siginfo;
// SA_RESETHAND; and siglongjmp out of a handler.
#include <setjmp.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <sys/time.h>
#include <sys/wait.h>
#include <unistd.h>

static int checks, failures;
#define CHECK(cond)                                                    \
    do {                                                               \
        checks++;                                                      \
        if (!(cond)) {                                                 \
            failures++;                                                \
            fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
        }                                                              \
    } while (0)

static volatile int usr1, usr2, alarms, chld, winch, last_signo, last_code;
static volatile pid_t last_pid;

static void on_usr1(int sig, siginfo_t *si, void *uc) {
    (void)uc;
    usr1++;
    last_signo = si->si_signo;
    last_code = si->si_code;
    last_pid = si->si_pid;
    (void)sig;
}
static void on_usr2(int sig) { usr2 += sig == SIGUSR2; }
static void on_alarm(int sig) { alarms += sig == SIGALRM; }
static void on_chld(int sig) { chld += sig == SIGCHLD; }
static void on_winch(int sig) { winch += sig == SIGWINCH; }

static sigjmp_buf env;
static void on_int(int sig) { siglongjmp(env, sig); }

int main(void) {
    struct sigaction sa;
    memset(&sa, 0, sizeof sa);
    sa.sa_sigaction = on_usr1;
    sa.sa_flags = SA_SIGINFO;
    CHECK(sigaction(SIGUSR1, &sa, NULL) == 0);
    CHECK(raise(SIGUSR1) == 0);
    CHECK(usr1 == 1 && last_signo == SIGUSR1 && last_code == SI_USER && last_pid == getpid());
    CHECK(kill(getpid(), SIGUSR1) == 0);
    CHECK(usr1 == 2);
    struct sigaction old;
    CHECK(sigaction(SIGUSR1, NULL, &old) == 0 && old.sa_sigaction == on_usr1 && (old.sa_flags & SA_SIGINFO));
    printf("delivery ok\n");

    // Blocked signals wait in sigpending until unblocked.
    CHECK(signal(SIGUSR2, on_usr2) == SIG_DFL);
    sigset_t set, cur, pend;
    sigemptyset(&set);
    sigaddset(&set, SIGUSR2);
    CHECK(sigprocmask(SIG_BLOCK, &set, NULL) == 0);
    raise(SIGUSR2);
    CHECK(usr2 == 0);
    CHECK(sigpending(&pend) == 0 && sigismember(&pend, SIGUSR2));
    CHECK(sigprocmask(SIG_UNBLOCK, &set, &cur) == 0 && sigismember(&cur, SIGUSR2));
    CHECK(usr2 == 1);
    printf("masks ok\n");

    // A timer firing in the middle of guest-only code (no syscalls).
    signal(SIGALRM, on_alarm);
    struct itimerval it = {{0, 0}, {0, 20000}};
    CHECK(setitimer(ITIMER_REAL, &it, NULL) == 0);
    volatile unsigned long spins = 0;
    while (!alarms) spins++;
    CHECK(alarms == 1 && spins > 0);
    // ...and while blocked in a syscall.
    alarm(1);
    pause();
    CHECK(alarms == 2);
    printf("async ok\n");

    signal(SIGCHLD, on_chld);
    pid_t p = fork();
    if (p == 0) _exit(0);
    int st;
    while (waitpid(p, &st, 0) < 0) {
    }
    while (!chld) usleep(1000);
    CHECK(chld >= 1);
    printf("sigchld ok\n");

    memset(&sa, 0, sizeof sa);
    sa.sa_handler = on_winch;
    sa.sa_flags = SA_RESETHAND;
    CHECK(sigaction(SIGWINCH, &sa, NULL) == 0);
    raise(SIGWINCH);
    raise(SIGWINCH);  // default action for SIGWINCH: ignore
    CHECK(winch == 1);
    printf("resethand ok\n");

    signal(SIGINT, on_int);
    int r = sigsetjmp(env, 1);
    if (r == 0) {
        raise(SIGINT);
        CHECK(0);  // not reached
    }
    CHECK(r == SIGINT);
    sigprocmask(SIG_SETMASK, NULL, &cur);
    CHECK(!sigismember(&cur, SIGINT));  // the handler's mask was undone
    raise(SIGUSR1);
    CHECK(usr1 == 3);  // still delivering afterwards
    printf("siglongjmp ok\n");

    printf("%d checks, %d failed\n", checks, failures);
    return failures != 0;
}
