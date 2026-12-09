#import <WebKit/_WKInspectorConfiguration.h>

@implementation _WKInspectorConfiguration

@synthesize processPool = _processPool, groupIdentifier = _groupIdentifier;

- (instancetype)init
{
    self = [super init];
    if (self)
        _schemeHandlers = [[NSMutableDictionary alloc] init];
    return self;
}

- (void)setURLSchemeHandler:(id<WKURLSchemeHandler>)handler forURLScheme:(NSString *)scheme
{
    if (scheme.length == 0)
        [NSException raise:NSInvalidArgumentException format:@"An inspector URL scheme is required"];
    NSString *key = [scheme lowercaseString];
    if (handler)
        [_schemeHandlers setObject:handler forKey:key];
    else
        [_schemeHandlers removeObjectForKey:key];
}

- (id)copyWithZone:(NSZone *)zone
{
    _WKInspectorConfiguration *copy = [[[self class] allocWithZone:zone] init];
    copy.processPool = _processPool;
    copy.groupIdentifier = _groupIdentifier;
    [copy->_schemeHandlers addEntriesFromDictionary:_schemeHandlers];
    return copy;
}

- (void)dealloc
{
    [_processPool release];
    [_groupIdentifier release];
    [_schemeHandlers release];
    [super dealloc];
}

@end
