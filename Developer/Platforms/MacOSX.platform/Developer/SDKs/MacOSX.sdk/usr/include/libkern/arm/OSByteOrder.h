#ifndef _ARM_OSBYTEORDER_H
#define _ARM_OSBYTEORDER_H
#include <sys/_types.h>
static inline __uint16_t _OSSwapInt16(__uint16_t v) { return __builtin_bswap16(v); }
static inline __uint32_t _OSSwapInt32(__uint32_t v) { return __builtin_bswap32(v); }
static inline __uint64_t _OSSwapInt64(__uint64_t v) { return __builtin_bswap64(v); }
#define OSSwapInt16(x) __builtin_bswap16(x)
#define OSSwapInt32(x) __builtin_bswap32(x)
#define OSSwapInt64(x) __builtin_bswap64(x)
#endif
