/* GPL-3.0-or-later */
#import <Foundation/Foundation.h>
#include <string.h>
#include "objc-dispatch.h"
#if !defined(__x86_64__) || !defined(__APPLE__)
#error Native Objective-C dispatcher must be x86_64 Mach-O
#endif
int fb_objc_scalar(const void *object, const unsigned char *selector,
                   uint32_t length, uint64_t *result) {
    if (!object || !result) return -1;
    @autoreleasepool {
        NSString *s = (NSString *)object;
        if (length == 6 && !memcmp(selector, "length", 6)) {
            *result = (uint64_t)[s length];
            return 0;
        }
        if (length == 8 && !memcmp(selector, "intValue", 8)) {
            *result = (uint64_t)(int64_t)[s intValue];
            return 0;
        }
        if (length == 9 && !memcmp(selector, "boolValue", 9)) {
            *result = [s boolValue] ? 1 : 0;
            return 0;
        }
    }
    return -1;
}
