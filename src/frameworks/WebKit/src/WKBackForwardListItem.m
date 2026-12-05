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

#import <WebKit/WKBackForwardListItem.h>

@implementation WKBackForwardListItem

@synthesize URL = _URL;
@synthesize initialURL = _initialURL;
@synthesize title = _title;

- (instancetype)_initWithIdentifier:(uint32_t)identifier
{
    self = [super init];
    if (self)
        _identifier = identifier;
    return self;
}

- (uint32_t)_historyIdentifier
{
    return _identifier;
}

- (void)_setURL:(NSURL *)url initialURL:(NSURL *)initialURL title:(NSString *)title
{
    NSURL *newURL = [url copy];
    NSURL *newInitialURL = [initialURL copy];
    NSString *newTitle = [title copy];
    [_URL release];
    [_initialURL release];
    [_title release];
    _URL = newURL;
    _initialURL = newInitialURL;
    _title = newTitle;
}

- (void)_recordVisit
{
    _lastVisitedTimeInterval = [NSDate timeIntervalSinceReferenceDate];
}

- (NSTimeInterval)_lastVisitedTimeInterval
{
    return _lastVisitedTimeInterval;
}

- (void)dealloc
{
    [_URL release];
    [_initialURL release];
    [_title release];
    [super dealloc];
}

@end
