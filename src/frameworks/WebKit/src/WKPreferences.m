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

#import <WebKit/WKPreferences.h>

#include <math.h>
#include <stdint.h>

@implementation WKPreferences

@synthesize javaScriptEnabled = _javaScriptEnabled;
@synthesize minimumFontSize = _minimumFontSize;

- (void)setMinimumFontSize:(CGFloat)size
{
    if (!isfinite(size) || size < 0 || (double)size > UINT32_MAX)
        [NSException raise:NSInvalidArgumentException format:@"Minimum font size is outside the supported range"];
    _minimumFontSize = size;
}

- (instancetype)init
{
    self = [super init];
    if (self)
        _javaScriptEnabled = YES;
    return self;
}

@end
