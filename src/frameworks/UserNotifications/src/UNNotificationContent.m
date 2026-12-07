/*
 This file is part of Darling.

 Copyright (C) 2021 Lubos Dolezel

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

#import <UserNotifications/UNNotificationContent.h>
#import <UserNotifications/UNMutableNotificationContent.h>

@implementation UNNotificationContent

@synthesize title = _title, body = _body, categoryIdentifier = _categoryIdentifier;
@synthesize userInfo = _userInfo, sound = _sound;

- (instancetype)init
{
    if ((self = [super init])) {
        _title = @"";
        _body = @"";
        _categoryIdentifier = @"";
        _userInfo = @{};
    }
    return self;
}

- (UNNotificationContent *)copyFieldsToContent:(UNNotificationContent *)content
{
    content->_title = [_title copy];
    content->_body = [_body copy];
    content->_categoryIdentifier = [_categoryIdentifier copy];
    content->_userInfo = [_userInfo copy];
    content->_sound = _sound;
    return content;
}

- (id)copyWithZone:(NSZone *)zone
{
    return [self copyFieldsToContent:[[UNNotificationContent allocWithZone:zone] init]];
}

- (id)mutableCopyWithZone:(NSZone *)zone
{
    return [self copyFieldsToContent:[[UNMutableNotificationContent allocWithZone:zone] init]];
}

- (NSMethodSignature *)methodSignatureForSelector:(SEL)aSelector
{
    return [NSMethodSignature signatureWithObjCTypes: "v@:"];
}

- (void)forwardInvocation:(NSInvocation *)anInvocation
{
    NSLog(@"Stub called: %@ in %@", NSStringFromSelector([anInvocation selector]), [self class]);
}

@end
