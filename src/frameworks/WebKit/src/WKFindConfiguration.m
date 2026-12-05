#import <WebKit/WKFindConfiguration.h>

@implementation WKFindConfiguration

@synthesize backwards = _backwards;
@synthesize caseSensitive = _caseSensitive;
@synthesize wraps = _wraps;

- (instancetype)init
{
    self = [super init];
    if (self)
        _wraps = YES;
    return self;
}

- (id)copyWithZone:(NSZone *)zone
{
    WKFindConfiguration *copy = [[[self class] allocWithZone:zone] init];
    copy.backwards = self.backwards;
    copy.caseSensitive = self.caseSensitive;
    copy.wraps = self.wraps;
    return copy;
}

@end
