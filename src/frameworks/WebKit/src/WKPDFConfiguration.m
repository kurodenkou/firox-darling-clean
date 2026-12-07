#import <WebKit/WKPDFConfiguration.h>
#include <math.h>

@implementation WKPDFConfiguration

@synthesize rect = _rect, allowTransparentBackground = _allowTransparentBackground;

- (instancetype)init
{
    self = [super init];
    if (self)
        _rect = CGRectMake(INFINITY, INFINITY, 0, 0);
    return self;
}

- (id)copyWithZone:(NSZone *)zone
{
    WKPDFConfiguration *copy = [[[self class] allocWithZone:zone] init];
    copy.rect = self.rect;
    copy.allowTransparentBackground = self.allowTransparentBackground;
    return copy;
}

@end
