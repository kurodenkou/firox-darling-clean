#pragma once
#include <_boxarm_sdk.h>
__BOXARM_BEGIN
#define CTL_KERN 1
#define CTL_HW 6
#define KERN_OSTYPE 1
#define KERN_OSRELEASE 2
#define KERN_VERSION 4
#define KERN_HOSTNAME 10
#define HW_MACHINE 1
#define HW_NCPU 3
int sysctl(int *, unsigned int, void *, size_t *, void *, size_t);
int sysctlbyname(const char *, void *, size_t *, void *, size_t);
__BOXARM_END
