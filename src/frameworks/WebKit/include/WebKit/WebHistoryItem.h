#pragma once

#import <Foundation/Foundation.h>

@class WKBackForwardListItem;

@interface WebHistoryItem : NSObject <NSCopying> {
@private
    WKBackForwardListItem *_browserItem;
    NSString *_URLString;
    NSString *_originalURLString;
    NSString *_title;
    NSString *_alternateTitle;
    NSTimeInterval _lastVisitedTimeInterval;
}

- (instancetype)initWithURLString:(NSString *)URLString title:(NSString *)title
    lastVisitedTimeInterval:(NSTimeInterval)time;

@property (nonatomic, readonly, copy) NSString *URLString;
@property (nonatomic, readonly, copy) NSString *originalURLString;
@property (nonatomic, readonly, copy) NSString *title;
@property (nonatomic, copy) NSString *alternateTitle;
@property (nonatomic, readonly) NSTimeInterval lastVisitedTimeInterval;

@end
