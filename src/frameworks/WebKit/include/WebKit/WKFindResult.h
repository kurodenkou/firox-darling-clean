#pragma once

#import <Foundation/Foundation.h>

@interface WKFindResult : NSObject {
@private
    BOOL _matchFound;
}

@property (nonatomic, readonly) BOOL matchFound;

@end
