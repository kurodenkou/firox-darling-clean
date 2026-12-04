/* GPL-3.0-or-later */
#ifndef FB_OBJC_DISPATCH_H
#define FB_OBJC_DISPATCH_H
#include <stdint.h>
/* Only audited zero-argument scalar selectors on CFString-backed NSString. */
int fb_objc_scalar(const void *object, const unsigned char *selector,
                   uint32_t length, uint64_t *result);
#endif
