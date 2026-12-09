#ifndef DARLING_WKINTERNALDEBUGFEATURE_H
#define DARLING_WKINTERNALDEBUGFEATURE_H

#import <Foundation/Foundation.h>

@interface _WKFeature : NSObject {
    NSString *_key;
    NSString *_name;
    NSString *_details;
}
@property (readonly, copy) NSString *key;
@property (readonly, copy) NSString *name;
@property (readonly, copy) NSString *details;
@property (readonly) BOOL defaultValue;
@property (readonly) NSInteger category;
@property (readonly, getter=isHidden) BOOL hidden;
@end

@interface _WKInternalDebugFeature : _WKFeature
@end

#endif
