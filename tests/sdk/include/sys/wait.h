#pragma once
#include <_boxarm_sdk.h>
__BOXARM_BEGIN
#define WNOHANG 0x1
#define WUNTRACED 0x2
#define _WSTATUS(x) ((x) & 0177)
#define WIFEXITED(x) (_WSTATUS(x) == 0)
#define WEXITSTATUS(x) (((x) >> 8) & 0xff)
#define WIFSIGNALED(x) (_WSTATUS(x) != 0177 && _WSTATUS(x) != 0)
#define WTERMSIG(x) (_WSTATUS(x))
#define WIFSTOPPED(x) (_WSTATUS(x) == 0177 && ((x) >> 8) != 0x13)
#define WSTOPSIG(x) ((x) >> 8)
pid_t wait(int *);
pid_t waitpid(pid_t, int *, int);
__BOXARM_END
