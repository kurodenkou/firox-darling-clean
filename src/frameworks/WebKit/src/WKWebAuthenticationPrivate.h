#import <WebKit/_WKWebAuthenticationAssertionResponse.h>

@interface _WKWebAuthenticationAssertionResponse (DarlingInitialization)
- (instancetype)_initWithCredentialID:(NSData *)credentialID
                           userHandle:(NSData *)userHandle
                                  name:(NSString *)name
                           displayName:(NSString *)displayName
                                 group:(NSString *)group
                           accessGroup:(NSString *)accessGroup
                        synchronizable:(BOOL)synchronizable;
@end
