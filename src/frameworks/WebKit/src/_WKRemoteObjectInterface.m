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

#import <WebKit/_WKRemoteObjectInterface.h>
#import <objc/runtime.h>

@implementation _WKRemoteObjectInterface

@synthesize protocol = _protocol, identifier = _identifier;

+ (instancetype)remoteObjectInterfaceWithProtocol:(Protocol *)protocol
{
    return [[[self alloc] initWithProtocol:protocol identifier:protocol ? NSStringFromProtocol(protocol) : nil] autorelease];
}

- (instancetype)initWithProtocol:(Protocol *)protocol identifier:(NSString *)identifier
{
    if (!protocol || !identifier.length) {
        [self release];
        return nil;
    }
    self = [super init];
    if (self) {
        _protocol = protocol;
        _identifier = [identifier copy];
        _argumentClasses = [[NSMutableDictionary alloc] init];
    }
    return self;
}

static NSArray *argumentKey(SEL selector, NSUInteger index, BOOL ofReply)
{
    if (!selector)
        [NSException raise:NSInvalidArgumentException format:@"A remote method selector is required"];
    return @[NSStringFromSelector(selector), @(index), @(ofReply)];
}

- (NSSet *)classesForSelector:(SEL)selector argumentIndex:(NSUInteger)index ofReply:(BOOL)ofReply
{
    return _argumentClasses[argumentKey(selector, index, ofReply)];
}

- (void)setClasses:(NSSet *)classes forSelector:(SEL)selector argumentIndex:(NSUInteger)index ofReply:(BOOL)ofReply
{
    if (!selector || (!protocol_getMethodDescription(_protocol, selector, YES, YES).types
                       && !protocol_getMethodDescription(_protocol, selector, NO, YES).types))
        [NSException raise:NSInvalidArgumentException format:@"The selector is absent from %@", _identifier];

    NSArray *key = argumentKey(selector, index, ofReply);
    if (classes)
        _argumentClasses[key] = [[classes copy] autorelease];
    else
        [_argumentClasses removeObjectForKey:key];
}

- (NSSet *)classesForSelector:(SEL)selector argumentIndex:(NSUInteger)index
{
    return [self classesForSelector:selector argumentIndex:index ofReply:NO];
}

- (void)setClasses:(NSSet *)classes forSelector:(SEL)selector argumentIndex:(NSUInteger)index
{
    [self setClasses:classes forSelector:selector argumentIndex:index ofReply:NO];
}

- (void)dealloc
{
    [_identifier release];
    [_argumentClasses release];
    [super dealloc];
}

@end
