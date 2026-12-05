#import <WebKit/WebBackForwardList.h>
#import <WebKit/WebHistoryItem.h>
#import <WebKit/WKBackForwardList.h>
#import <WebKit/WKBackForwardListItem.h>

@interface WebHistoryItem (DarlingHistory)
- (instancetype)_initWithBrowserItem:(WKBackForwardListItem *)item;
- (WKBackForwardListItem *)_browserItem;
@end

@interface WKBackForwardList (DarlingHistory)
- (BOOL)_containsItem:(WKBackForwardListItem *)item;
@end

@implementation WebBackForwardList

- (instancetype)_initWithBrowserHistory:(WKBackForwardList *)history
{
    self = [super init];
    if (self) {
        _browserHistory = [history retain];
        _entries = [[NSMutableArray alloc] init];
    }
    return self;
}

- (void)dealloc
{
    [_browserHistory release];
    [_entries release];
    [super dealloc];
}

- (WebHistoryItem *)_wrapperForItem:(WKBackForwardListItem *)item
{
    if (!item)
        return nil;

    for (NSUInteger index = _entries.count; index > 0; --index) {
        WebHistoryItem *entry = [_entries objectAtIndex:index - 1];
        if (![_browserHistory _containsItem:[entry _browserItem]])
            [_entries removeObjectAtIndex:index - 1];
    }
    for (WebHistoryItem *entry in _entries) {
        if ([entry _browserItem] == item)
            return entry;
    }

    WebHistoryItem *entry = [[[WebHistoryItem alloc] _initWithBrowserItem:item] autorelease];
    [_entries addObject:entry];
    return entry;
}

- (WebHistoryItem *)itemAtIndex:(int)index
{
    return [self _wrapperForItem:[_browserHistory itemAtIndex:index]];
}

- (WebHistoryItem *)currentItem
{
    return [self itemAtIndex:0];
}

- (WebHistoryItem *)backItem
{
    return [self itemAtIndex:-1];
}

- (WebHistoryItem *)forwardItem
{
    return [self itemAtIndex:1];
}

- (int)backListCount
{
    return (int)_browserHistory.backList.count;
}

- (int)forwardListCount
{
    return (int)_browserHistory.forwardList.count;
}

- (NSArray *)_wrapList:(NSArray *)items range:(NSRange)range
{
    if (!range.length)
        return nil;
    NSMutableArray *wrappedItems = [NSMutableArray arrayWithCapacity:range.length];
    for (WKBackForwardListItem *item in [items subarrayWithRange:range])
        [wrappedItems addObject:[self _wrapperForItem:item]];
    return [[wrappedItems copy] autorelease];
}

- (NSArray *)backListWithLimit:(int)limit
{
    NSArray *items = _browserHistory.backList;
    NSUInteger count = limit > 0 ? MIN((NSUInteger)limit, items.count) : 0;
    return [self _wrapList:items range:NSMakeRange(items.count - count, count)];
}

- (NSArray *)forwardListWithLimit:(int)limit
{
    NSArray *items = _browserHistory.forwardList;
    NSUInteger count = limit > 0 ? MIN((NSUInteger)limit, items.count) : 0;
    return [self _wrapList:items range:NSMakeRange(0, count)];
}

- (BOOL)containsItem:(WebHistoryItem *)item
{
    return [_browserHistory _containsItem:[item _browserItem]];
}

@end
