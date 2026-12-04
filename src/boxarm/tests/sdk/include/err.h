#pragma once
#include <_boxarm_sdk.h>
__BOXARM_BEGIN
__attribute__((noreturn)) void err(int, const char *, ...);
__attribute__((noreturn)) void errx(int, const char *, ...);
void warn(const char *, ...);
void warnx(const char *, ...);
__BOXARM_END
