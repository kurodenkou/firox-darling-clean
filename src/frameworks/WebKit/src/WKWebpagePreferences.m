#import <WebKit/WKWebpagePreferences.h>

@implementation WKWebpagePreferences

@synthesize allowsContentJavaScript = _allowsContentJavaScript;
@synthesize _networkConnectionIntegrityPolicy;

- (instancetype)init
{
    self = [super init];
    if (self)
        _allowsContentJavaScript = YES;
    return self;
}

- (id)copyWithZone:(NSZone *)zone
{
    WKWebpagePreferences *copy = [[[self class] allocWithZone:zone] init];
    copy.allowsContentJavaScript = self.allowsContentJavaScript;
    copy._networkConnectionIntegrityPolicy = self._networkConnectionIntegrityPolicy;
    return copy;
}

@end
