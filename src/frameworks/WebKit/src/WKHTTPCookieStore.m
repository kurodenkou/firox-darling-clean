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

#import <WebKit/WKHTTPCookieStore.h>
#import <dispatch/dispatch.h>

#ifdef DARLING_WEBKIT_APPKIT
#import "WebKitWebsiteDataStorePrivate.h"
#include <string.h>

static void cookiesReceived(const void *bytes, size_t length, void *context)
{
    void (^completion)(NSArray *) = context;
    NSMutableArray *cookies = [NSMutableArray array];
    const char *cursor = bytes;
    while (length >= sizeof(WebKitGTKCookieRecord)) {
        WebKitGTKCookieRecord record;
        memcpy(&record, cursor, sizeof(record));
        cursor += sizeof(record);
        length -= sizeof(record);
        NSString *keys[] = {NSHTTPCookieName, NSHTTPCookieValue, NSHTTPCookieDomain, NSHTTPCookiePath};
        NSMutableDictionary *properties = [NSMutableDictionary dictionary];
        for (NSUInteger field = 0; field < 4; ++field) {
            size_t size = record.fieldLengths[field];
            if (size > length) {
                length = 0;
                break;
            }
            NSString *value = [[[NSString alloc] initWithBytes:cursor length:size encoding:NSUTF8StringEncoding] autorelease];
            if (value)
                properties[keys[field]] = value;
            cursor += size;
            length -= size;
        }
        if (properties.count != 4)
            continue;
        properties[NSHTTPCookieSecure] = (record.flags & WebKitGTKCookieSecure) ? @YES : @NO;
        properties[@"HTTPOnly"] = (record.flags & WebKitGTKCookieHTTPOnly) ? @YES : @NO;
        if (record.flags & WebKitGTKCookieHasExpiration)
            properties[NSHTTPCookieExpires] = [NSDate dateWithTimeIntervalSince1970:record.expires];
        NSHTTPCookie *cookie = [NSHTTPCookie cookieWithProperties:properties];
        if (cookie)
            [cookies addObject:cookie];
    }
    dispatch_async(dispatch_get_main_queue(), ^{ completion(cookies); });
    [completion release];
}
#endif

@implementation WKHTTPCookieStore

- (instancetype)_initWithEngines:(NSArray *)engines
{
    self = [super init];
    if (self) {
        _engines = [engines retain];
        _acceptPolicy = -1;
    }
    return self;
}

#ifdef DARLING_WEBKIT_APPKIT
static void cookiePolicyApplied(const void *bytes, size_t length, void *data)
{
    dispatch_group_t group = data;
    dispatch_group_leave(group);
}
#endif

- (void)_applyCookiePolicyToEngine:(WebKitGTKView *)engine
{
#ifdef DARLING_WEBKIT_APPKIT
    if (_acceptPolicy >= 0)
        WebKitGTKSetCookiePolicy(engine, (uint32_t)_acceptPolicy, NULL, NULL);
#endif
}

- (void)_setCookieAcceptPolicy:(NSHTTPCookieAcceptPolicy)policy completionHandler:(void (^)(void))completion
{
    if (policy > NSHTTPCookieAcceptPolicyOnlyFromMainDocumentDomain)
        [NSException raise:NSInvalidArgumentException format:@"Unknown cookie acceptance policy %lu", (unsigned long)policy];
    dispatch_async(dispatch_get_main_queue(), ^{
        _acceptPolicy = policy;
#ifdef DARLING_WEBKIT_APPKIT
        if (completion) {
            dispatch_group_t group = dispatch_group_create();
            for (NSValue *value in _engines) {
                dispatch_group_enter(group);
                WebKitGTKSetCookiePolicy([value pointerValue], (uint32_t)policy, cookiePolicyApplied, group);
            }
            dispatch_group_notify(group, dispatch_get_main_queue(), completion);
            dispatch_release(group);
        } else {
            for (NSValue *value in _engines)
                [self _applyCookiePolicyToEngine:[value pointerValue]];
        }
#else
        if (completion)
            completion();
#endif
    });
}

- (void)getAllCookies:(void (^)(NSArray *))completion
{
    [self _getCookiesForURL:nil completionHandler:completion];
}

- (void)_getCookiesForURL:(NSURL *)url completionHandler:(void (^)(NSArray *))completion
{
    if (!completion)
        return;
    dispatch_async(dispatch_get_main_queue(), ^{
#ifdef DARLING_WEBKIT_APPKIT
        NSString *scheme = url.scheme.lowercaseString;
        BOOL valid = !url || ([scheme isEqualToString:@"http"] || [scheme isEqualToString:@"https"]);
        WebKitGTKView *engine = [[_engines lastObject] pointerValue];
        if (engine && valid) {
            WebKitGTKGetCookies(engine, url.absoluteString.UTF8String, cookiesReceived, [completion copy]);
            return;
        }
#endif
        completion(@[]);
    });
}

- (void)dealloc
{
    [_engines release];
    [super dealloc];
}

@end
