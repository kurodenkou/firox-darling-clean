#pragma once
#include <_boxarm_sdk.h>
__BOXARM_BEGIN
__attribute__((noreturn)) void __assert_rtn(const char *, const char *, int, const char *);
#define assert(e) (__builtin_expect(!(e), 0) ? __assert_rtn(__func__, __FILE__, __LINE__, #e) : (void)0)
__BOXARM_END
