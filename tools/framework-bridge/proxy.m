/* GPL-3.0-or-later */
#import "proxy.h"
@implementation FBStringProxy
- (instancetype)initWithClient:(struct fb_client *)client UTF8:(const char *)bytes length:(uint32_t)length {
    self = [super init];
    if (!self) return nil;
    struct fb_reply reply;
    if (fb_call(client, FB_CREATE, 0, bytes, length, &reply) || reply.status != FB_OK || !reply.value) {
        [self release]; return nil;
    }
    _client = client; _handle = reply.value;
    return self;
}
- (BOOL)getLength:(uint64_t *)length {
    struct fb_reply reply;
    if (!length || fb_call(_client, FB_LENGTH, _handle, NULL, 0, &reply) || reply.status != FB_OK) return NO;
    *length = reply.value; return YES;
}
- (BOOL)invokeCallback:(uint64_t *)result {
    struct fb_reply reply;
    if (!result || fb_call(_client, FB_INVOKE_CALLBACK, _handle, NULL, 0, &reply) || reply.status != FB_OK) return NO;
    *result = reply.value; return YES;
}
- (void)dealloc {
    struct fb_reply reply;
    if (_handle) fb_call(_client, FB_RELEASE, _handle, NULL, 0, &reply);
    [super dealloc];
}
@end
