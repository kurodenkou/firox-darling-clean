#pragma once

#import <Foundation/Foundation.h>

@interface WKContentWorld : NSObject {
@private
    NSString *_name;
    NSString *_engineName;
}

@property (class, nonatomic, readonly) WKContentWorld *pageWorld;
@property (class, nonatomic, readonly) WKContentWorld *defaultClientWorld;
@property (nonatomic, readonly, copy) NSString *name;

+ (WKContentWorld *)worldWithName:(NSString *)name;

@end
