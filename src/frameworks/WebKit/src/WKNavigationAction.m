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

#import <WebKit/WKNavigationAction.h>

@implementation WKNavigationAction

@synthesize request = _request;
@synthesize navigationType = _navigationType;
@synthesize modifierFlags = _modifierFlags;
@synthesize buttonNumber = _buttonNumber;

- (instancetype)_initWithRequest:(NSURLRequest *)request type:(WKNavigationType)type
    modifiers:(NSEventModifierFlags)modifiers buttonNumber:(NSInteger)buttonNumber
{
    self = [super init];
    if (self) {
        _request = [request copy];
        _navigationType = type;
        _modifierFlags = modifiers;
        _buttonNumber = buttonNumber;
    }
    return self;
}

- (void)dealloc
{
    [_request release];
    [super dealloc];
}

@end
