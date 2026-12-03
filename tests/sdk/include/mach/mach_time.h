#pragma once
#include <_boxarm_sdk.h>
__BOXARM_BEGIN
typedef struct { uint32_t numer, denom; } mach_timebase_info_data_t;
uint64_t mach_absolute_time(void);
int mach_timebase_info(mach_timebase_info_data_t *);
__BOXARM_END
