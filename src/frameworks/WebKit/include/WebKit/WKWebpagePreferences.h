#pragma once

#import <Foundation/Foundation.h>

@interface WKWebpagePreferences : NSObject <NSCopying> {
@private
    BOOL _allowsContentJavaScript;
    NSUInteger _networkConnectionIntegrityPolicy;
}

@property (nonatomic) BOOL allowsContentJavaScript;
@property (nonatomic, setter=_setNetworkConnectionIntegrityPolicy:) NSUInteger _networkConnectionIntegrityPolicy;

@end
