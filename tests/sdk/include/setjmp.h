#pragma once
#include <_boxarm_sdk.h>
__BOXARM_BEGIN
typedef int jmp_buf[48];
int setjmp(jmp_buf);
__attribute__((noreturn)) void longjmp(jmp_buf, int);
typedef int sigjmp_buf[48 + 1];
int sigsetjmp(sigjmp_buf, int);
__attribute__((noreturn)) void siglongjmp(sigjmp_buf, int);
__BOXARM_END
