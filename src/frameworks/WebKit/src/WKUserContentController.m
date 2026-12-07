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

#import <WebKit/WKUserContentController.h>

#import <WebKit/WKUserScript.h>
#import <WebKit/WKContentWorld.h>
#import "WebKitUserContentPrivate.h"
#include <string.h>

@interface WKContentWorld (DarlingEngine)
- (NSString *)_engineName;
@end

NSString *const DarlingWebKitMessageHandlersChanged = @"DarlingWebKitMessageHandlersChanged";
NSString *const DarlingWebKitUserScriptsChanged = @"DarlingWebKitUserScriptsChanged";

@implementation WKUserContentController

- (NSArray *)userScripts
{
    return _userScripts ? [[_userScripts copy] autorelease] : @[];
}

- (void)addUserScript:(WKUserScript *)userScript
{
    if (!userScript.source)
        return;
    if (!_userScripts)
        _userScripts = [[NSMutableArray alloc] init];
    [_userScripts addObject:userScript];
    [[NSNotificationCenter defaultCenter] postNotificationName:DarlingWebKitUserScriptsChanged object:self];
}

- (void)removeAllUserScripts
{
    if (!_userScripts.count)
        return;
    [_userScripts removeAllObjects];
    [[NSNotificationCenter defaultCenter] postNotificationName:DarlingWebKitUserScriptsChanged object:self];
}

- (void)removeAllContentRuleLists
{
    // This backend does not install compiled content rule lists.
}

- (void)addScriptMessageHandler:(id<WKScriptMessageHandler>)handler name:(NSString *)name
{
    [self addScriptMessageHandler:handler contentWorld:[WKContentWorld pageWorld] name:name];
}

- (void)addScriptMessageHandler:(id<WKScriptMessageHandler>)handler contentWorld:(WKContentWorld *)world
    name:(NSString *)name
{
    [self _addMessageHandler:handler contentWorld:world name:name withReply:NO];
}

- (void)addScriptMessageHandlerWithReply:(id<WKScriptMessageHandlerWithReply>)handler
    contentWorld:(WKContentWorld *)world name:(NSString *)name
{
    [self _addMessageHandler:handler contentWorld:world name:name withReply:YES];
}

- (void)_addMessageHandler:(id)handler contentWorld:(WKContentWorld *)world name:(NSString *)name withReply:(BOOL)withReply
{
    NSData *bytes = [name dataUsingEncoding:NSUTF8StringEncoding];
    if (!handler || !bytes.length || memchr(bytes.bytes, 0, bytes.length)
        || [_messageHandlers objectForKey:name])
        [NSException raise:NSInvalidArgumentException format:@"Invalid or duplicate script message handler name"];

    if (!_messageHandlers)
        _messageHandlers = [[NSMutableDictionary alloc] init];
    [_messageHandlers setObject:@[handler, world ?: [WKContentWorld pageWorld], @(withReply)] forKey:name];
    [[NSNotificationCenter defaultCenter] postNotificationName:DarlingWebKitMessageHandlersChanged object:self];
}

- (void)removeScriptMessageHandlerForName:(NSString *)name
{
    [self removeScriptMessageHandlerForName:name contentWorld:[WKContentWorld pageWorld]];
}

- (void)removeScriptMessageHandlerForName:(NSString *)name contentWorld:(WKContentWorld *)world
{
    if (!name || ![[self _messageHandlerWorldForName:name] isEqualToString:[world _engineName] ?: @""])
        return;
    [_messageHandlers removeObjectForKey:name];
    [[NSNotificationCenter defaultCenter] postNotificationName:DarlingWebKitMessageHandlersChanged object:self];
}

- (void)removeAllScriptMessageHandlersFromContentWorld:(WKContentWorld *)world
{
    NSString *worldName = [world _engineName] ?: @"";
    BOOL changed = NO;
    for (NSString *name in [_messageHandlers allKeys]) {
        if ([[self _messageHandlerWorldForName:name] isEqualToString:worldName]) {
            [_messageHandlers removeObjectForKey:name];
            changed = YES;
        }
    }
    if (changed)
        [[NSNotificationCenter defaultCenter] postNotificationName:DarlingWebKitMessageHandlersChanged object:self];
}

- (void)removeAllScriptMessageHandlers
{
    if (!_messageHandlers.count)
        return;
    [_messageHandlers removeAllObjects];
    [[NSNotificationCenter defaultCenter] postNotificationName:DarlingWebKitMessageHandlersChanged object:self];
}

- (NSArray *)_messageHandlerNames
{
    return [_messageHandlers allKeys];
}

- (NSString *)_messageHandlerWorldForName:(NSString *)name
{
    NSArray *registration = [_messageHandlers objectForKey:name];
    return registration ? [[registration objectAtIndex:1] _engineName] ?: @"" : nil;
}

- (BOOL)_messageHandlerExpectsReply:(NSString *)name
{
    return [[[_messageHandlers objectForKey:name] objectAtIndex:2] boolValue];
}

- (id)_messageHandlerForName:(NSString *)name world:(NSString *)world withReply:(BOOL)withReply
    contentWorld:(WKContentWorld **)contentWorld
{
    NSArray *registration = [_messageHandlers objectForKey:name];
    if (![[self _messageHandlerWorldForName:name] isEqualToString:world]
        || [[registration objectAtIndex:2] boolValue] != withReply)
        return nil;
    *contentWorld = [registration objectAtIndex:1];
    return [registration objectAtIndex:0];
}

- (void)dealloc
{
    [_userScripts release];
    [_messageHandlers release];
    [super dealloc];
}

@end
