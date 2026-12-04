#pragma once
#include <_boxarm_sdk.h>
__BOXARM_BEGIN
struct utsname {
    char sysname[256], nodename[256], release[256], version[256], machine[256];
};
int uname(struct utsname *);
__BOXARM_END
