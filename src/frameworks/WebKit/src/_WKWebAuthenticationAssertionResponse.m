#import "WKWebAuthenticationPrivate.h"

@implementation _WKWebAuthenticationAssertionResponse

@synthesize name = _name, displayName = _displayName, userHandle = _userHandle;
@synthesize synchronizable = _synchronizable, group = _group, credentialID = _credentialID;
@synthesize accessGroup = _accessGroup;

- (instancetype)_initWithCredentialID:(NSData *)credentialID
                           userHandle:(NSData *)userHandle
                                  name:(NSString *)name
                           displayName:(NSString *)displayName
                                 group:(NSString *)group
                           accessGroup:(NSString *)accessGroup
                        synchronizable:(BOOL)synchronizable
{
    self = [super init];
    if (self) {
        _credentialID = [credentialID copy];
        _userHandle = [userHandle copy];
        _name = [name copy];
        _displayName = [displayName copy];
        _group = [group copy];
        _accessGroup = [accessGroup copy];
        _synchronizable = synchronizable;
    }
    return self;
}

- (void)setLAContext:(LAContext *)context
{
    [(id)context retain];
    [(id)_context release];
    _context = context;
}

- (void)dealloc
{
    [_name release];
    [_displayName release];
    [_userHandle release];
    [_group release];
    [_credentialID release];
    [_accessGroup release];
    [(id)_context release];
    [super dealloc];
}

@end
