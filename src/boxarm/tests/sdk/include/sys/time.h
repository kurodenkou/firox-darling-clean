#pragma once
#include <time.h>
__BOXARM_BEGIN
struct timeval {
    time_t tv_sec;
    suseconds_t tv_usec;
};
int gettimeofday(struct timeval *, void *);
struct itimerval {
    struct timeval it_interval;
    struct timeval it_value;
};
#define ITIMER_REAL 0
int setitimer(int, const struct itimerval *, struct itimerval *);
typedef struct fd_set {
    int32_t fds_bits[32];
} fd_set;
#define FD_ZERO(p) __builtin_memset((p), 0, sizeof(*(p)))
#define FD_SET(n, p) ((p)->fds_bits[(n) / 32] |= (int32_t)(1u << ((n) % 32)))
#define FD_ISSET(n, p) (((p)->fds_bits[(n) / 32] >> ((n) % 32)) & 1)
int select(int, fd_set *, fd_set *, fd_set *, struct timeval *) __asm("_select$DARWIN_EXTSN");
__BOXARM_END
