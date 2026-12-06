#ifndef DARLING_WKRESOURCECONFIGURATION_H
#define DARLING_WKRESOURCECONFIGURATION_H

#import <Foundation/Foundation.h>

@interface WKResourceConfiguration : NSObject {
@private
    BOOL _disableCSP;
    BOOL _upgradeToSecure;
    NSString *_redirectURL;
    NSDictionary *_customHeaders;
}

@property (nonatomic) BOOL disableCSP;
@property (nonatomic) BOOL upgradeToSecure;
@property (nonatomic, copy) NSString *redirectURL;
@property (nonatomic, copy) NSDictionary<NSString *, NSString *> *customHeaders;

@end

#endif
