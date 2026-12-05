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

#import <WebKit/WKWebViewConfiguration.h>

#import <WebKit/WKPreferences.h>
#import <WebKit/WKWebpagePreferences.h>
#import <WebKit/WKUserContentController.h>

@implementation WKWebViewConfiguration

@synthesize applicationNameForUserAgent = _applicationNameForUserAgent;
@synthesize preferences = _preferences;
@synthesize defaultWebpagePreferences = _defaultWebpagePreferences;
@synthesize userContentController = _userContentController;

- (instancetype)init
{
    self = [super init];
    if (self) {
        _preferences = [[WKPreferences alloc] init];
        _defaultWebpagePreferences = [[WKWebpagePreferences alloc] init];
        _userContentController = [[WKUserContentController alloc] init];
    }
    return self;
}

- (id)copyWithZone:(NSZone *)zone
{
    WKWebViewConfiguration *copy = [[[self class] allocWithZone:zone] init];
    copy.applicationNameForUserAgent = self.applicationNameForUserAgent;
    copy.preferences = self.preferences;
    copy.defaultWebpagePreferences = self.defaultWebpagePreferences;
    copy.userContentController = self.userContentController;
    return copy;
}

- (void)dealloc
{
    [_applicationNameForUserAgent release];
    [_preferences release];
    [_defaultWebpagePreferences release];
    [_userContentController release];
    [super dealloc];
}

@end
