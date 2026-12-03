#pragma once
#include <_boxarm_sdk.h>
__BOXARM_BEGIN
typedef int jmp_buf[48];
int setjmp(jmp_buf);
__attribute__((noreturn)) void longjmp(jmp_buf, int);
__BOXARM_END
