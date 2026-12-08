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
#import "AVPlayerVideoPrivate.h"
#import <QuartzCore/CALayerContext.h>

@implementation AVPlayerLayer

- (AVPlayer *)player
{
    return _player;
}

- (void)_videoFrameChanged:(NSNotification *)notification
{
    self.contents = (id)[_player _currentVideoFrame];
    [_context _requestDisplay];
}

- (void)setPlayer:(AVPlayer *)player
{
    if (_player == player)
        return;
    NSNotificationCenter *center = [NSNotificationCenter defaultCenter];
    if (_player)
        [center removeObserver:self name:@"DarlingAVPlayerVideoFrameChanged" object:_player];
    [player retain];
    [_player release];
    _player = player;
    if (player)
        [center addObserver:self selector:@selector(_videoFrameChanged:)
                       name:@"DarlingAVPlayerVideoFrameChanged" object:player];
    [self _videoFrameChanged:nil];
}

- (AVLayerVideoGravity)videoGravity
{
    return _videoGravity;
}

- (void)setVideoGravity:(AVLayerVideoGravity)gravity
{
    gravity = [(gravity ?: AVLayerVideoGravityResizeAspect) copy];
    [_videoGravity release];
    _videoGravity = gravity;
    if ([gravity isEqualToString:AVLayerVideoGravityResize])
        self.contentsGravity = kCAGravityResize;
    else if ([gravity isEqualToString:AVLayerVideoGravityResizeAspectFill])
        self.contentsGravity = kCAGravityResizeAspectFill;
    else
        self.contentsGravity = kCAGravityResizeAspect;
}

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
        self.videoGravity = AVLayerVideoGravityResizeAspect;
    return self;
}

- (void)dealloc
{
    [[NSNotificationCenter defaultCenter] removeObserver:self];
    [_player release];
    [_videoGravity release];
    [super dealloc];
}

@end
