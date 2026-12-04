/* GPL-3.0-or-later */
#ifndef FB_PROXY_H
#define FB_PROXY_H
#include "client.h"
#ifdef __OBJC__
#import <Foundation/Foundation.h>
/* Explicit proxy, not a transparent NSString subclass. Client must outlive proxy. */
@interface FBStringProxy : NSObject {
    struct fb_client *_client;
    uint64_t _handle;
}
- (instancetype)initWithClient:(struct fb_client *)client UTF8:(const char *)bytes length:(uint32_t)length;
- (BOOL)getLength:(uint64_t *)length;
- (BOOL)invokeCallback:(uint64_t *)result;
@end
#endif
#endif
