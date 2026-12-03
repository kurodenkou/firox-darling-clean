#pragma once
#include <time.h>
__BOXARM_BEGIN
struct timeval {
    time_t tv_sec;
    suseconds_t tv_usec;
};
int gettimeofday(struct timeval *, void *);
__BOXARM_END
