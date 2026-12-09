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

#import <WebKit/_WKVisitedLinkStore.h>

@implementation _WKVisitedLinkStore

- (instancetype)init
{
    self = [super init];
    if (self)
        _visitedLinks = [[NSMutableSet alloc] init];
    return self;
}

- (void)addVisitedLinkWithURL:(NSURL *)url
{
    [self addVisitedLinkWithString:url.absoluteString];
}

- (void)addVisitedLinkWithString:(NSString *)string
{
    if (string.length)
        [_visitedLinks addObject:[[string copy] autorelease]];
}

- (void)removeAll
{
    [_visitedLinks removeAllObjects];
}

- (BOOL)containsVisitedLinkWithURL:(NSURL *)url
{
    NSString *string = url.absoluteString;
    return string && [_visitedLinks containsObject:string];
}

- (void)removeVisitedLinkWithURL:(NSURL *)url
{
    NSString *string = url.absoluteString;
    if (string)
        [_visitedLinks removeObject:string];
}

- (void)dealloc
{
    [_visitedLinks release];
    [super dealloc];
}

@end
