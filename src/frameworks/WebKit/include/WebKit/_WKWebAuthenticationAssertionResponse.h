#ifndef DARLING_WKWEBAUTHENTICATIONASSERTIONRESPONSE_H
#define DARLING_WKWEBAUTHENTICATIONASSERTIONRESPONSE_H

#import <Foundation/Foundation.h>

@class LAContext;

@interface _WKWebAuthenticationAssertionResponse : NSObject {
@private
    NSString *_name;
    NSString *_displayName;
    NSData *_userHandle;
    BOOL _synchronizable;
    NSString *_group;
    NSData *_credentialID;
    NSString *_accessGroup;
    LAContext *_context;
}

@property (nonatomic, readonly, copy) NSString *name;
@property (nonatomic, readonly, copy) NSString *displayName;
@property (nonatomic, readonly, copy) NSData *userHandle;
@property (nonatomic, readonly) BOOL synchronizable;
@property (nonatomic, readonly, copy) NSString *group;
@property (nonatomic, readonly, copy) NSData *credentialID;
@property (nonatomic, readonly, copy) NSString *accessGroup;

- (void)setLAContext:(LAContext *)context;

@end

#endif
