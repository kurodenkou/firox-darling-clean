#import <WebKit/WKWebpagePreferences.h>

@implementation WKWebpagePreferences

@synthesize allowsContentJavaScript = _allowsContentJavaScript;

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
    return copy;
}

@end
