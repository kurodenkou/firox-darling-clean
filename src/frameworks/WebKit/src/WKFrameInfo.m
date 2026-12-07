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

#import <WebKit/WKFrameInfo.h>

@implementation WKFrameInfo

@synthesize mainFrame = _mainFrame, request = _request, webView = _webView;

- (instancetype)_initWithRequest:(NSURLRequest *)request webView:(WKWebView *)view mainFrame:(BOOL)mainFrame
{
    self = [super init];
    if (self) {
        _request = [request copy];
        _webView = [view retain];
        _mainFrame = mainFrame;
    }
    return self;
}

- (id)copyWithZone:(NSZone *)zone
{
    return [self retain];
}

- (void)dealloc
{
    [_request release];
    [_webView release];
    [super dealloc];
}

@end
