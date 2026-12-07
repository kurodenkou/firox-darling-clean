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

#import <WebKit/_WKRemoteObjectRegistry.h>
#import <WebKit/_WKRemoteObjectInterface.h>

@implementation _WKRemoteObjectRegistry

- (instancetype)init
{
    self = [super init];
    if (self)
        _exports = [[NSMutableDictionary alloc] init];
    return self;
}

- (void)registerExportedObject:(id)object interface:(_WKRemoteObjectInterface *)interface
{
    NSString *identifier = interface.identifier;
    if (!object || !identifier || _exports[identifier])
        [NSException raise:NSInvalidArgumentException format:@"Invalid or duplicate remote export %@", identifier];
    _exports[identifier] = @[object, interface];
}

- (void)unregisterExportedObject:(id)object interface:(_WKRemoteObjectInterface *)interface
{
    NSString *identifier = interface.identifier;
    NSArray *entry = identifier ? _exports[identifier] : nil;
    if (entry && entry[0] == object && entry[1] == interface)
        [_exports removeObjectForKey:identifier];
}

- (id)remoteObjectProxyWithInterface:(_WKRemoteObjectInterface *)interface
{
    // A GTK renderer without a Cocoa injected-bundle endpoint has no remote receiver.
    return nil;
}

- (void)dealloc
{
    [_exports release];
    [super dealloc];
}

@end
