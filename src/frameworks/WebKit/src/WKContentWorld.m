#import <WebKit/WKContentWorld.h>
#import <dispatch/dispatch.h>
#include <string.h>

@implementation WKContentWorld

@synthesize name = _name;

- (instancetype)_initWithName:(NSString *)name engineName:(NSString *)engineName
{
    self = [super init];
    if (self) {
        _name = [name copy];
        _engineName = [engineName copy];
    }
    return self;
}

+ (WKContentWorld *)pageWorld
{
    static WKContentWorld *world;
    static dispatch_once_t once;
    dispatch_once(&once, ^{
        world = [[WKContentWorld alloc] _initWithName:nil engineName:nil];
    });
    return world;
}

+ (WKContentWorld *)defaultClientWorld
{
    static WKContentWorld *world;
    static dispatch_once_t once;
    dispatch_once(&once, ^{
        world = [[WKContentWorld alloc] _initWithName:nil engineName:@"darling.client"];
    });
    return world;
}

+ (WKContentWorld *)worldWithName:(NSString *)name
{
    NSData *bytes = [name dataUsingEncoding:NSUTF8StringEncoding];
    if (!bytes.length || memchr(bytes.bytes, 0, bytes.length))
        [NSException raise:NSInvalidArgumentException format:@"Invalid content world name"];

    static NSMapTable *worlds;
    static dispatch_once_t once;
    dispatch_once(&once, ^{
        worlds = [[NSMapTable strongToWeakObjectsMapTable] retain];
    });
    @synchronized (worlds) {
        WKContentWorld *world = [worlds objectForKey:name];
        if (!world) {
            world = [[[WKContentWorld alloc] _initWithName:name
                engineName:[@"darling.named." stringByAppendingString:name]] autorelease];
            [worlds setObject:world forKey:world.name];
        }
        return world;
    }
}

- (NSString *)_engineName
{
    return _engineName;
}

- (void)dealloc
{
    [_name release];
    [_engineName release];
    [super dealloc];
}

@end
