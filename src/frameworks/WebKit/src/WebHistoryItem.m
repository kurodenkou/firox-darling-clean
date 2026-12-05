#import <WebKit/WebHistoryItem.h>
#import <WebKit/WKBackForwardListItem.h>

@interface WKBackForwardListItem (DarlingLegacyHistory)
- (NSTimeInterval)_lastVisitedTimeInterval;
@end

@implementation WebHistoryItem

@synthesize alternateTitle = _alternateTitle;

- (instancetype)initWithURLString:(NSString *)URLString title:(NSString *)title
    lastVisitedTimeInterval:(NSTimeInterval)time
{
    self = [super init];
    if (self) {
        _URLString = [URLString copy];
        _originalURLString = [URLString copy];
        _title = [title copy];
        _lastVisitedTimeInterval = time;
    }
    return self;
}

- (instancetype)_initWithBrowserItem:(WKBackForwardListItem *)item
{
    self = [super init];
    if (self)
        _browserItem = [item retain];
    return self;
}

- (WKBackForwardListItem *)_browserItem
{
    return _browserItem;
}

- (NSString *)URLString
{
    return _browserItem ? _browserItem.URL.absoluteString : _URLString;
}

- (NSString *)originalURLString
{
    return _browserItem ? _browserItem.initialURL.absoluteString : _originalURLString;
}

- (NSString *)title
{
    return _browserItem ? _browserItem.title : _title;
}

- (NSTimeInterval)lastVisitedTimeInterval
{
    return _browserItem ? [_browserItem _lastVisitedTimeInterval] : _lastVisitedTimeInterval;
}

- (id)copyWithZone:(NSZone *)zone
{
    WebHistoryItem *copy = [[[self class] allocWithZone:zone] initWithURLString:self.URLString
        title:self.title lastVisitedTimeInterval:self.lastVisitedTimeInterval];
    [copy->_originalURLString release];
    copy->_originalURLString = [self.originalURLString copy];
    copy.alternateTitle = self.alternateTitle;
    return copy;
}

- (void)dealloc
{
    [_browserItem release];
    [_URLString release];
    [_originalURLString release];
    [_title release];
    [_alternateTitle release];
    [super dealloc];
}

@end
