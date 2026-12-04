#pragma once
#include <_boxarm_sdk.h>
__BOXARM_BEGIN
extern int *__error(void);
#define errno (*__error())
#define EPERM 1
#define ENOENT 2
#define ECHILD 10
#define EINTR 4
#define EIO 5
#define EBADF 9
#define ENOMEM 12
#define EACCES 13
#define EBUSY 16
#define EDEADLK 11
#define ETIMEDOUT 60
#define EEXIST 17
#define ENOTDIR 20
#define EISDIR 21
#define EINVAL 22
#define ERANGE 34
#define EAGAIN 35
#define ENAMETOOLONG 63
#define ENOTEMPTY 66
#define ENOSYS 78
__BOXARM_END
