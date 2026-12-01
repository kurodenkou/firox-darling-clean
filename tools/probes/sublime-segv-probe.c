#include <signal.h>
#include <sys/ucontext.h>
typedef struct {
    const char *path;
    void *base;
    const char *symbol;
    void *address;
} ImageInfo;

extern int backtrace(void **, int);
extern int dladdr(const void *, ImageInfo *);
extern int dprintf(int, const char *, ...);
extern long write(int, const void *, unsigned long);
extern void _exit(int);

static void reportTrap(int number, siginfo_t *info, void *context)
{
    write(2, "trap captured\n", 14);
    ucontext_t *state = context;
    void *frames[] = {(void *)state->uc_mcontext->__ss.__rip};
    unsigned long *stack = (unsigned long *)state->uc_mcontext->__ss.__rsp;
    dprintf(2, "trap rsp %p rbp %p rsi %p\n", stack,
            (void *)state->uc_mcontext->__ss.__rbp, (void *)state->uc_mcontext->__ss.__rsi);
    int count = 1;
    for (int i = 0; i < count; ++i) {
        ImageInfo info = {0};
        dladdr(frames[i], &info);
        dprintf(2, "trap frame %p %s + 0x%lx %s\n", frames[i],
                info.path ? info.path : "?",
                (unsigned long)frames[i] - (unsigned long)info.base,
                info.symbol ? info.symbol : "");
    }
    for (int i = 0; i < 320; ++i) {
        ImageInfo info = {0};
        if (dladdr((void *)stack[i], &info) && (i < 100 || __builtin_strstr(info.path, "sublime_text")))
            dprintf(2, "stack[%d] %s + 0x%lx %s\n", i, info.path,
                    stack[i] - (unsigned long)info.base, info.symbol ? info.symbol : "");
    }
    _exit(128 + number);
}

__attribute__((constructor)) static void installTrapProbe(void)
{
    struct sigaction action = {0};
    action.sa_sigaction = reportTrap;
    action.sa_flags = SA_SIGINFO;
    sigaction(SIGSEGV, &action, 0);
}
