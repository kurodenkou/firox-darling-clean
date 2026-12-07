#import <WebKit/WKWebsiteDataStore.h>
#import <WebKit/WKHTTPCookieStore.h>
#include "WebKitGTK.h"

@interface WKWebsiteDataStore (DarlingEngine)
- (void)_attachEngine:(WebKitGTKView *)engine;
- (void)_detachEngine:(WebKitGTKView *)engine;
@end

@interface WKHTTPCookieStore (DarlingEngine)
- (instancetype)_initWithEngines:(NSArray *)engines;
- (void)_applyCookiePolicyToEngine:(WebKitGTKView *)engine;
@end
