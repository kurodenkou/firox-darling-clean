#import <WebKit/WKResourceConfiguration.h>

@implementation WKResourceConfiguration

@synthesize disableCSP = _disableCSP, upgradeToSecure = _upgradeToSecure;
@synthesize redirectURL = _redirectURL, customHeaders = _customHeaders;

- (void)dealloc
{
    [_redirectURL release];
    [_customHeaders release];
    [super dealloc];
}

@end
