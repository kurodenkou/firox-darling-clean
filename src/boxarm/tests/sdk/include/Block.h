#pragma once
#include <_boxarm_sdk.h>
__BOXARM_BEGIN
void *_Block_copy(const void *);
void _Block_release(const void *);
#define Block_copy(...) ((__typeof(__VA_ARGS__))_Block_copy((const void *)(__VA_ARGS__)))
#define Block_release(...) _Block_release((const void *)(__VA_ARGS__))
__BOXARM_END
