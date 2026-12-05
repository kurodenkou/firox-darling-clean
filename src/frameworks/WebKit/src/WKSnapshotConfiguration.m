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

#import <WebKit/WKSnapshotConfiguration.h>

#include <math.h>

@implementation WKSnapshotConfiguration

@synthesize rect = _rect;
@synthesize snapshotWidth = _snapshotWidth;
@synthesize afterScreenUpdates = _afterScreenUpdates;

- (instancetype)init
{
    self = [super init];
    if (self) {
        // CGRectNull, including in CLI builds without CoreGraphics.
        _rect = CGRectMake(INFINITY, INFINITY, 0, 0);
        _afterScreenUpdates = YES;
    }
    return self;
}

- (id)copyWithZone:(NSZone *)zone
{
    WKSnapshotConfiguration *copy = [[[self class] allocWithZone:zone] init];
    copy.rect = self.rect;
    copy.snapshotWidth = self.snapshotWidth;
    copy.afterScreenUpdates = self.afterScreenUpdates;
    return copy;
}

- (void)dealloc
{
    [_snapshotWidth release];
    [super dealloc];
}

@end
