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

#import <UserNotifications/UNMutableNotificationContent.h>

@implementation UNMutableNotificationContent

@dynamic title, body, categoryIdentifier, userInfo, sound;

- (void)setTitle:(NSString *)title { _title = [title copy]; }
- (void)setBody:(NSString *)body { _body = [body copy]; }
- (void)setCategoryIdentifier:(NSString *)identifier { _categoryIdentifier = [identifier copy]; }
- (void)setUserInfo:(NSDictionary *)userInfo { _userInfo = [userInfo copy]; }
- (void)setSound:(UNNotificationSound *)sound { _sound = sound; }

- (NSMethodSignature *)methodSignatureForSelector:(SEL)aSelector
{
    return [NSMethodSignature signatureWithObjCTypes: "v@:"];
}

- (void)forwardInvocation:(NSInvocation *)anInvocation
{
    NSLog(@"Stub called: %@ in %@", NSStringFromSelector([anInvocation selector]), [self class]);
}

@end
