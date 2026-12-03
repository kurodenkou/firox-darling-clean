#pragma once
#include <_boxarm_sdk.h>
__BOXARM_BEGIN
typedef struct {
    intmax_t quot;
    intmax_t rem;
} imaxdiv_t;
imaxdiv_t imaxdiv(intmax_t, intmax_t);
__BOXARM_END
