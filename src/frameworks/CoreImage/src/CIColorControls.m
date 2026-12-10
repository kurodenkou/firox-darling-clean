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

#import <CoreImage/CIColorControls.h>

@implementation CIColorControls

@synthesize inputImage = _inputImage;
@synthesize inputBrightness = _inputBrightness;
@synthesize inputContrast = _inputContrast;
@synthesize inputSaturation = _inputSaturation;

- (instancetype)init
{
    if ((self = [super init])) {
        _inputBrightness = [@(0) retain];
        _inputContrast = [@(1) retain];
        _inputSaturation = [@(1) retain];
    }
    return self;
}

- (void)dealloc
{
    [_inputImage release];
    [_inputBrightness release];
    [_inputContrast release];
    [_inputSaturation release];
    [super dealloc];
}

@end
