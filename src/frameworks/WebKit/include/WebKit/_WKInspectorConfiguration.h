#ifndef DARLING_WKINSPECTORCONFIGURATION_H
#define DARLING_WKINSPECTORCONFIGURATION_H

#import <Foundation/Foundation.h>

@class WKProcessPool;
@protocol WKURLSchemeHandler;

@interface _WKInspectorConfiguration : NSObject <NSCopying> {
    WKProcessPool *_processPool;
    NSString *_groupIdentifier;
    NSMutableDictionary *_schemeHandlers;
}
@property (nonatomic, retain) WKProcessPool *processPool;
@property (nonatomic, copy) NSString *groupIdentifier;
- (void)setURLSchemeHandler:(id<WKURLSchemeHandler>)handler forURLScheme:(NSString *)scheme;
@end

#endif
