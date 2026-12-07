/*
 This file is part of Darling.

 Copyright (C) 2017 Lubos Dolezel

 Darling is free software: you can redistribute it and/or modify
 it under the terms of the GNU General Public License as published by
 the Free Software Foundation, either version 3 of the License, or
 (at your option) any later version.

 Darling is distributed in the hope that it will be useful,
 but WITHOUT ANY WARRANTY; without even the implied warranty of
 MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 GNU General Public License for more details.

 You should have received a copy of the GNU General Public License
 along with Darling.  If not, see <http://www.gnu.org/licenses/>.
*/

#import <WebKit/WKWebsiteDataStore.h>
#import <WebKit/_WKResourceLoadStatistics.h>
#import <WebKit/_WKWebsiteDataStoreConfiguration.h>
#import <WebKit/WKHTTPCookieStore.h>
#import <dispatch/dispatch.h>
#ifdef DARLING_WEBKIT_APPKIT
#import "WebKitWebsiteDataStorePrivate.h"

static void deliverSummary(const void *bytes, size_t length, void *context)
{
    void (^completion)(NSArray *) = context;
    NSString *text = length ? [[[NSString alloc] initWithBytes:bytes length:length
                                                      encoding:NSUTF8StringEncoding] autorelease] : nil;
    NSMutableArray *summary = [NSMutableArray array];
    NSMutableArray *firstParties = nil;
    NSString *thirdDomain = nil;
    for (NSString *line in [text componentsSeparatedByString:@"\n"]) {
        if (!line.length)
            continue;
        NSArray *fields = [line componentsSeparatedByString:@"\t"];
        if (fields.count == 1) {
            if (thirdDomain) {
                [summary addObject:[[[_WKResourceLoadStatisticsThirdParty alloc]
                    initWithDomain:thirdDomain firstParties:firstParties] autorelease]];
            }
            thirdDomain = line;
            firstParties = [NSMutableArray array];
        } else if (fields.count == 3 && thirdDomain) {
            [firstParties addObject:[[[_WKResourceLoadStatisticsFirstParty alloc]
                initWithDomain:fields[0] storageAccess:[fields[1] boolValue]
                updated:[fields[2] doubleValue]] autorelease]];
        }
    }
    if (thirdDomain)
        [summary addObject:[[[_WKResourceLoadStatisticsThirdParty alloc]
            initWithDomain:thirdDomain firstParties:firstParties] autorelease]];
    dispatch_async(dispatch_get_main_queue(), ^{ completion(summary); });
    [completion release];
}
#endif

@implementation _WKResourceLoadStatisticsFirstParty
@synthesize firstPartyDomain = _firstPartyDomain, storageAccess = _storageAccess, timeLastUpdated = _timeLastUpdated;

- (instancetype)initWithDomain:(NSString *)domain storageAccess:(BOOL)access updated:(NSTimeInterval)updated
{
    self = [super init];
    if (self) {
        _firstPartyDomain = [domain copy];
        _storageAccess = access;
        _timeLastUpdated = updated;
    }
    return self;
}

- (BOOL)thirdPartyStorageAccessGranted { return _storageAccess; }

- (void)dealloc
{
    [_firstPartyDomain release];
    [super dealloc];
}
@end

@implementation _WKResourceLoadStatisticsThirdParty
@synthesize thirdPartyDomain = _thirdPartyDomain, underFirstParties = _underFirstParties;

- (instancetype)initWithDomain:(NSString *)domain firstParties:(NSArray *)parties
{
    self = [super init];
    if (self) {
        _thirdPartyDomain = [domain copy];
        _underFirstParties = [parties copy];
    }
    return self;
}

- (void)dealloc
{
    [_thirdPartyDomain release];
    [_underFirstParties release];
    [super dealloc];
}
@end

NSString *const WKWebsiteDataTypeCookies = @"WKWebsiteDataTypeCookies";
NSString *const WKWebsiteDataTypeDiskCache = @"WKWebsiteDataTypeDiskCache";
NSString *const WKWebsiteDataTypeFetchCache = @"WKWebsiteDataTypeFetchCache";
NSString *const WKWebsiteDataTypeIndexedDBDatabases = @"WKWebsiteDataTypeIndexedDBDatabases";
NSString *const WKWebsiteDataTypeLocalStorage = @"WKWebsiteDataTypeLocalStorage";
NSString *const WKWebsiteDataTypeMemoryCache = @"WKWebsiteDataTypeMemoryCache";
NSString *const WKWebsiteDataTypeOfflineWebApplicationCache = @"WKWebsiteDataTypeOfflineWebApplicationCache";
NSString *const WKWebsiteDataTypeServiceWorkerRegistrations = @"WKWebsiteDataTypeServiceWorkerRegistrations";
NSString *const WKWebsiteDataTypeWebSQLDatabases = @"WKWebsiteDataTypeWebSQLDatabases";

#import <WebKit/WKWebView.h>

#ifdef DARLING_WEBKIT_APPKIT
@interface WKWebView (DarlingSubresourceDomains)
- (void)_getLoadedSubresourceDomains:(void (^)(NSArray<NSString *> *))completion;
- (void)_clearLoadedSubresourceDomains;
@end
#endif
@implementation WKWebsiteDataStore

- (void)_loadedSubresourceDomainsFor:(WKWebView *)view
    completionHandler:(void (^)(NSArray<NSString *> *))completion
{
    if (!completion)
        return;
#ifdef DARLING_WEBKIT_APPKIT
    if (view) {
        [view _getLoadedSubresourceDomains:completion];
        return;
    }
#endif
    completion(nil);
}

- (void)_clearLoadedSubresourceDomainsFor:(WKWebView *)view
{
#ifdef DARLING_WEBKIT_APPKIT
    [view _clearLoadedSubresourceDomains];
#endif
}

@synthesize persistent = _persistent;

+ (WKWebsiteDataStore *)defaultDataStore
{
    static WKWebsiteDataStore *store;
    static dispatch_once_t once;
    dispatch_once(&once, ^{
        _WKWebsiteDataStoreConfiguration *configuration = [[_WKWebsiteDataStoreConfiguration alloc] init];
        store = [[WKWebsiteDataStore alloc] _initWithConfiguration:configuration];
        [configuration release];
    });
    return store;
}

+ (WKWebsiteDataStore *)nonPersistentDataStore
{
    _WKWebsiteDataStoreConfiguration *configuration = [[_WKWebsiteDataStoreConfiguration alloc] initNonPersistentConfiguration];
    WKWebsiteDataStore *store = [[[WKWebsiteDataStore alloc] _initWithConfiguration:configuration] autorelease];
    [configuration release];
    return store;
}

- (instancetype)_initWithConfiguration:(_WKWebsiteDataStoreConfiguration *)configuration
{
    self = [super init];
    if (self) {
        _storeConfiguration = [configuration copy];
        _persistent = configuration.isPersistent;
    }
    return self;
}

- (_WKWebsiteDataStoreConfiguration *)_configuration
{
    return [[_storeConfiguration copy] autorelease];
}

- (WKHTTPCookieStore *)httpCookieStore
{
#ifdef DARLING_WEBKIT_APPKIT
    if (!_engines)
        _engines = [[NSMutableArray alloc] init];
    if (!_cookieStore)
        _cookieStore = [[WKHTTPCookieStore alloc] _initWithEngines:_engines];
#else
    if (!_cookieStore)
        _cookieStore = [[WKHTTPCookieStore alloc] init];
#endif
    return _cookieStore;
}

- (void)_getResourceLoadStatisticsDataSummary:(void (^)(NSArray *))completion
{
    if (!completion)
        return;
    dispatch_async(dispatch_get_main_queue(), ^{
#ifdef DARLING_WEBKIT_APPKIT
        WebKitGTKView *engine = [[_engines lastObject] pointerValue];
        if (engine) {
            WebKitGTKGetITPSummary(engine, deliverSummary, [completion copy]);
            return;
        }
#endif
        completion(@[]);
    });
}

- (void)_setResourceLoadStatisticsEnabled:(BOOL)enabled
{
    dispatch_async(dispatch_get_main_queue(), ^{
        _statisticsConfigured = YES;
        _statisticsEnabled = enabled;
#ifdef DARLING_WEBKIT_APPKIT
        for (NSValue *value in _engines)
            WebKitGTKSetITPEnabled([value pointerValue], enabled);
#endif
    });
}

#ifdef DARLING_WEBKIT_APPKIT
- (void)_attachEngine:(WebKitGTKView *)engine
{
    if (!_engines)
        _engines = [[NSMutableArray alloc] init];
    [_engines addObject:[NSValue valueWithPointer:engine]];
    [_cookieStore _applyCookiePolicyToEngine:engine];
    if (_statisticsConfigured)
        WebKitGTKSetITPEnabled(engine, _statisticsEnabled);
}

- (void)_detachEngine:(WebKitGTKView *)engine
{
    [_engines removeObject:[NSValue valueWithPointer:engine]];
}
#endif

- (void)dealloc
{
    [_engines release];
    [_cookieStore release];
    [_storeConfiguration release];
    [super dealloc];
}

- (NSMethodSignature *)methodSignatureForSelector:(SEL)aSelector {
    return [NSMethodSignature signatureWithObjCTypes: "v@:"];
}

- (void)forwardInvocation:(NSInvocation *)anInvocation {
    NSLog(@"Stub called: %@ in %@", NSStringFromSelector([anInvocation selector]), [self class]);
}

@end
