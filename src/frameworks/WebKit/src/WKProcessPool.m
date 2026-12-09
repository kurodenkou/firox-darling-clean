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

#import <WebKit/WKProcessPool.h>
#import <WebKit/_WKProcessPoolConfiguration.h>

@implementation WKProcessPool

- (instancetype)_initWithConfiguration:(_WKProcessPoolConfiguration *)configuration
{
    self = [super init];
    if (self)
        _configuration = configuration ? [configuration copy] : [[_WKProcessPoolConfiguration alloc] init];
    return self;
}

- (instancetype)init
{
    return [self _initWithConfiguration:nil];
}

- (_WKProcessPoolConfiguration *)_configuration
{
    return [[_configuration copy] autorelease];
}

- (void *)getContext
{
    // WebKitGTK contexts live in the renderer helper and cannot be exposed as WKContextRef.
    return NULL;
}

- (void)_registerURLSchemeAsBypassingContentSecurityPolicy:(NSString *)scheme
{
    // WebKitGTK cannot assign CSP exemptions to registered custom schemes.
    (void)scheme;
}

- (void)_setObject:(id)object forBundleParameter:(NSString *)name
{
    if (!name.length)
        return;
    if (object) {
        if (!_bundleParameters)
            _bundleParameters = [[NSMutableDictionary alloc] init];
        [_bundleParameters setObject:object forKey:name];
    } else {
        [_bundleParameters removeObjectForKey:name];
    }
}

- (id)_objectForBundleParameter:(NSString *)name
{
    return name ? [_bundleParameters objectForKey:name] : nil;
}

- (void)dealloc
{
    [_bundleParameters release];
    [_configuration release];
    [super dealloc];
}

- (NSMethodSignature *)methodSignatureForSelector:(SEL)aSelector {
    return [NSMethodSignature signatureWithObjCTypes: "v@:"];
}

- (void)forwardInvocation:(NSInvocation *)anInvocation {
    NSLog(@"Stub called: %@ in %@", NSStringFromSelector([anInvocation selector]), [self class]);
}

@end
