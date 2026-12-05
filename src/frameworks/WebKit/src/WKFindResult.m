#import <WebKit/WKFindResult.h>

@implementation WKFindResult

@synthesize matchFound = _matchFound;

- (instancetype)_initWithMatchFound:(BOOL)found
{
    self = [super init];
    if (self)
        _matchFound = found;
    return self;
}

@end
