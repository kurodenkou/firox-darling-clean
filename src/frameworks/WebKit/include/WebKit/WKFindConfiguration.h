#pragma once

#import <Foundation/Foundation.h>

@interface WKFindConfiguration : NSObject <NSCopying> {
@private
    BOOL _backwards;
    BOOL _caseSensitive;
    BOOL _wraps;
}

@property (nonatomic) BOOL backwards;
@property (nonatomic) BOOL caseSensitive;
@property (nonatomic) BOOL wraps;

@end
