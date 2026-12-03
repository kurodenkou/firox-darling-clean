/* Mini macOS SDK for boxARM tests: only the declarations the tests need,
 * following the Darwin arm64 ABI (type sizes, struct layouts, constants,
 * symbol names) as in Apple's open-source Libc/xnu headers. Not a real SDK. */
#pragma once
#include <stddef.h>
#include <stdint.h>
#include <stdarg.h>

#ifdef __cplusplus
#define __BOXARM_BEGIN extern "C" {
#define __BOXARM_END }
#else
#define __BOXARM_BEGIN
#define __BOXARM_END
#endif

typedef long ssize_t;
typedef long long off_t;
typedef unsigned short mode_t;
typedef int pid_t;
typedef unsigned int uid_t;
typedef unsigned int gid_t;
typedef int dev_t;
typedef unsigned long long ino_t;
typedef long time_t;
typedef unsigned long clock_t;
typedef int suseconds_t;
typedef unsigned int useconds_t;
typedef unsigned short nlink_t;
typedef int blksize_t;
typedef long long blkcnt_t;

#if defined(_FORTIFY_SOURCE) && _FORTIFY_SOURCE > 0 && defined(__OPTIMIZE__)
#define __BOXARM_FORTIFY 1
#define __boxarm_obsz(p) __builtin_object_size(p, _FORTIFY_SOURCE > 1 ? 1 : 0)
#define __boxarm_obsz0(p) __builtin_object_size(p, 0)
#endif
