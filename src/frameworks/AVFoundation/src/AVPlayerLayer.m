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

#import <AVFoundation/AVPlayerLayer.h>

@implementation AVPlayerLayer

@synthesize player = _player;
@synthesize videoGravity = _videoGravity;

+ (instancetype)playerLayerWithPlayer:(AVPlayer *)player
{
    AVPlayerLayer *layer = [self layer];
    layer.player = player;
    return layer;
}

- (instancetype)init
{
    self = [super init];
    if (self)
        _videoGravity = [AVLayerVideoGravityResizeAspect copy];
    return self;
}

- (void)dealloc
{
    [_player release];
    [_videoGravity release];
    [super dealloc];
}

@end
