#pragma once
#include <_boxarm_sdk.h>
__BOXARM_BEGIN
/* Darwin: wctype_t is a 32-bit mask and wctrans_t an int, where glibc uses
 * pointers; boxARM hands out small integer handles. */
#ifndef __BOXARM_WINT_T
#define __BOXARM_WINT_T
typedef int wint_t;
#endif
typedef uint32_t wctype_t;
typedef int wctrans_t;
#define WEOF ((wint_t)-1)
wctype_t wctype(const char *);
int iswctype(wint_t, wctype_t);
wctrans_t wctrans(const char *);
wint_t towctrans(wint_t, wctrans_t);
__BOXARM_END
