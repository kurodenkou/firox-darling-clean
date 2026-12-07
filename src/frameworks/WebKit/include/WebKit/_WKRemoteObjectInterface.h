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

#include <Foundation/Foundation.h>

@interface _WKRemoteObjectInterface : NSObject {
    Protocol *_protocol;
    NSString *_identifier;
    NSMutableDictionary *_argumentClasses;
}
+ (instancetype)remoteObjectInterfaceWithProtocol:(Protocol *)protocol;
- (instancetype)initWithProtocol:(Protocol *)protocol identifier:(NSString *)identifier;
@property (readonly, nonatomic) Protocol *protocol;
@property (readonly, nonatomic, copy) NSString *identifier;
- (NSSet *)classesForSelector:(SEL)selector argumentIndex:(NSUInteger)index ofReply:(BOOL)ofReply;
- (void)setClasses:(NSSet *)classes forSelector:(SEL)selector argumentIndex:(NSUInteger)index ofReply:(BOOL)ofReply;
- (NSSet *)classesForSelector:(SEL)selector argumentIndex:(NSUInteger)index;
- (void)setClasses:(NSSet *)classes forSelector:(SEL)selector argumentIndex:(NSUInteger)index;

@end
