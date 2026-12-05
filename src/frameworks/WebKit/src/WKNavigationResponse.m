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

#import <WebKit/WKNavigationResponse.h>

@implementation WKNavigationResponse

@synthesize response = _response;
@synthesize forMainFrame = _forMainFrame;
@synthesize canShowMIMEType = _canShowMIMEType;

- (instancetype)_initWithResponse:(NSURLResponse *)response mainFrame:(BOOL)mainFrame canShowMIMEType:(BOOL)canShow
{
    self = [super init];
    if (self) {
        _response = [response copy];
        _forMainFrame = mainFrame;
        _canShowMIMEType = canShow;
    }
    return self;
}

- (void)dealloc
{
    [_response release];
    [super dealloc];
}

@end
