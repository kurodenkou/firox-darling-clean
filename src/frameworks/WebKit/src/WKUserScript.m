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

#import <WebKit/WKUserScript.h>

#import <WebKit/WKContentWorld.h>
#include <string.h>

@implementation WKUserScript

@synthesize source = _source;
@synthesize injectionTime = _injectionTime;
@synthesize forMainFrameOnly = _forMainFrameOnly;

- (instancetype)initWithSource:(NSString *)source injectionTime:(WKUserScriptInjectionTime)injectionTime
    forMainFrameOnly:(BOOL)forMainFrameOnly
{
    return [self initWithSource:source injectionTime:injectionTime forMainFrameOnly:forMainFrameOnly
        inContentWorld:[WKContentWorld pageWorld]];
}

- (instancetype)initWithSource:(NSString *)source injectionTime:(WKUserScriptInjectionTime)injectionTime
    forMainFrameOnly:(BOOL)forMainFrameOnly inContentWorld:(WKContentWorld *)contentWorld
{
    NSData *bytes = [source dataUsingEncoding:NSUTF8StringEncoding];
    if (!bytes || (bytes.length && memchr(bytes.bytes, 0, bytes.length))
        || (injectionTime != WKUserScriptInjectionTimeAtDocumentStart
            && injectionTime != WKUserScriptInjectionTimeAtDocumentEnd)) {
        [self release];
        return nil;
    }
    self = [super init];
    if (self) {
        _source = [source copy];
        _contentWorld = [contentWorld retain];
        _injectionTime = injectionTime;
        _forMainFrameOnly = forMainFrameOnly;
    }
    return self;
}

- (WKContentWorld *)_contentWorld
{
    return _contentWorld;
}

- (void)dealloc
{
    [_source release];
    [_contentWorld release];
    [super dealloc];
}

@end
