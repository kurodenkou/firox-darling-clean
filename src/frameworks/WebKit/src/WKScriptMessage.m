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

#import <WebKit/WKScriptMessage.h>

@implementation WKScriptMessage

@synthesize name = _name;
@synthesize body = _body;
@synthesize world = _world;

- (instancetype)_initWithName:(NSString *)name body:(id)body webView:(WKWebView *)webView
    world:(WKContentWorld *)world
{
    self = [super init];
    if (self) {
        _name = [name copy];
        _body = [body retain];
        _world = [world retain];
        _webViewReference = [[NSHashTable weakObjectsHashTable] retain];
        [_webViewReference addObject:webView];
    }
    return self;
}

- (WKWebView *)webView
{
    return [_webViewReference anyObject];
}

- (void)dealloc
{
    [_name release];
    [_body release];
    [_world release];
    [_webViewReference release];
    [super dealloc];
}

@end
