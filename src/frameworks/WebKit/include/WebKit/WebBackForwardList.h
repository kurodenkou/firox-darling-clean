#pragma once

#import <Foundation/Foundation.h>

@class WKBackForwardList;
@class WebHistoryItem;

@interface WebBackForwardList : NSObject {
@private
    WKBackForwardList *_browserHistory;
    NSMutableArray *_entries;
}

@property (nonatomic, readonly) WebHistoryItem *currentItem;
@property (nonatomic, readonly) WebHistoryItem *backItem;
@property (nonatomic, readonly) WebHistoryItem *forwardItem;
@property (nonatomic, readonly) int backListCount;
@property (nonatomic, readonly) int forwardListCount;

- (NSArray<WebHistoryItem *> *)backListWithLimit:(int)limit;
- (NSArray<WebHistoryItem *> *)forwardListWithLimit:(int)limit;
- (WebHistoryItem *)itemAtIndex:(int)index;
- (BOOL)containsItem:(WebHistoryItem *)item;

@end
