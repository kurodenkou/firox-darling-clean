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

#import "AVPlayerVideoPrivate.h"
#import <AVFoundation/AVPlayerItem.h>
#import <AVFoundation/AVURLAsset.h>

#if defined(DARLING_AV_VIDEO)
#import "AVVideoDecoder.h"
#import <QuartzCore/CABase.h>
#include <math.h>
#endif

#if defined(DARLING_AV_VIDEO)
@interface AVPlayerVideoObserver : NSObject {
@public
    double interval;
    double nextDelivery;
    dispatch_queue_t queue;
    void (^callback)(CMTime);
    BOOL removed;
}
@end

@implementation AVPlayerVideoObserver
- (void)dealloc
{
    [callback release];
    if (queue)
        dispatch_release(queue);
    [super dealloc];
}
@end

@interface AVPlayerVideoPlayback : NSObject {
@public
    AVVideoDecoder *decoder;
    NSMutableArray *observers;
    NSTimer *timer;
    double clockOrigin;
    double nextFrameTime;
    CGImageRef nextFrame;
    CGImageRef currentFrame;
    BOOL drained;
}
@end

@implementation AVPlayerVideoPlayback
- (instancetype)init
{
    self = [super init];
    if (self)
        observers = [[NSMutableArray alloc] init];
    return self;
}

- (void)dealloc
{
    [timer invalidate];
    [timer release];
    [observers release];
    if (nextFrame)
        CGImageRelease(nextFrame);
    if (currentFrame)
        CGImageRelease(currentFrame);
    AVVideoDecoderClose(decoder);
    [super dealloc];
}
@end

static BOOL validPlaybackTime(CMTime time)
{
    return (time.flags & kCMTimeFlags_Valid) &&
        !(time.flags & kCMTimeFlags_ImpliedValueFlagsMask) && time.timescale > 0;
}

static CMTime playbackTime(double seconds)
{
    return (CMTime){llround(seconds * 1000000000), 1000000000, kCMTimeFlags_Valid, 0};
}
#endif

@implementation AVPlayer

@synthesize currentItem = _currentItem;

- (instancetype)init
{
    return [self initWithPlayerItem:nil];
}

- (instancetype)initWithPlayerItem:(AVPlayerItem *)item
{
    self = [super init];
    if (self) {
        _currentItem = [item retain];
#if defined(DARLING_AV_VIDEO)
        _videoPlayback = [[AVPlayerVideoPlayback alloc] init];
#endif
        _currentTime = (CMTime){0, 1, kCMTimeFlags_Valid, 0};
    }
    return self;
}

- (void)dealloc
{
    [_videoPlayback release];
    [_currentItem release];
    [super dealloc];
}

#if defined(DARLING_AV_VIDEO)
- (BOOL)_openVideoDecoder
{
    AVPlayerVideoPlayback *playback = _videoPlayback;
    if (playback->decoder)
        return YES;
    AVAsset *asset = [_currentItem asset];
    if (![asset isKindOfClass:[AVURLAsset class]])
        return NO;
    NSURL *url = [(AVURLAsset *)asset URL];
    if (![url isFileURL])
        return NO;
    playback->decoder = AVVideoDecoderOpen([[url path] fileSystemRepresentation]);
    return playback->decoder != NULL;
}

- (void)_deliverTimeObservers
{
    AVPlayerVideoPlayback *playback = _videoPlayback;
    CMTime time = [self currentTime];
    double seconds = time.value / (double)time.timescale;
    for (AVPlayerVideoObserver *observer in [[playback->observers copy] autorelease]) {
        if (seconds < observer->nextDelivery)
            continue;
        observer->nextDelivery = seconds + observer->interval;
        dispatch_async(observer->queue, ^{
            @synchronized(observer) {
                if (observer->removed)
                    return;
            }
            observer->callback(time);
        });
    }
}

- (void)_advanceVideoPlayback
{
    AVPlayerVideoPlayback *playback = _videoPlayback;
    double seconds = MAX(0, CACurrentMediaTime() - playback->clockOrigin);
    double duration = AVVideoDecoderDuration(playback->decoder);
    if (isfinite(duration))
        seconds = MIN(seconds, duration);

    BOOL changed = NO;
    for (unsigned attempt = 0; attempt < 8 && !playback->drained; attempt++) {
        if (!playback->nextFrame) {
            bool ended = false;
            playback->nextFrame = AVVideoDecoderCopyNextFrame(playback->decoder, &playback->nextFrameTime, &ended);
            if (!playback->nextFrame) {
                if (!ended) {
                    [self pause];
                    return;
                }
                playback->drained = YES;
                break;
            }
        }
        if (playback->nextFrameTime > seconds)
            break;
        if (playback->currentFrame)
            CGImageRelease(playback->currentFrame);
        playback->currentFrame = playback->nextFrame;
        playback->nextFrame = NULL;
        changed = YES;
    }

    @synchronized(self) {
        _currentTime = playbackTime(seconds);
    }
    if (changed)
        [[NSNotificationCenter defaultCenter] postNotificationName:@"DarlingAVPlayerVideoFrameChanged" object:self];
    [self _deliverTimeObservers];
    if (playback->drained && (!isfinite(duration) || seconds >= duration)) {
        [self pause];
        [[NSNotificationCenter defaultCenter] postNotificationName:AVPlayerItemDidPlayToEndTimeNotification
                                                            object:_currentItem];
    }
}
#endif

- (CGImageRef)_currentVideoFrame
{
#if defined(DARLING_AV_VIDEO)
    return ((AVPlayerVideoPlayback *)_videoPlayback)->currentFrame;
#else
    return NULL;
#endif
}

- (void)play
{
#if defined(DARLING_AV_VIDEO)
    if (![NSThread isMainThread]) {
        dispatch_async(dispatch_get_main_queue(), ^{ [self play]; });
        return;
    }
    AVPlayerVideoPlayback *playback = _videoPlayback;
    if (playback->timer || ![self _openVideoDecoder])
        return;
    CMTime time = [self currentTime];
    playback->clockOrigin = CACurrentMediaTime() - time.value / (double)time.timescale;
    __block AVPlayer *player = self;
    playback->timer = [[NSTimer timerWithTimeInterval:1.0 / 120 repeats:YES
        block:^(NSTimer *timer) {
            AVPlayer *activePlayer = [player retain];
            [activePlayer _advanceVideoPlayback];
            [activePlayer release];
        }] retain];
    [[NSRunLoop mainRunLoop] addTimer:playback->timer forMode:NSRunLoopCommonModes];
#endif
}

- (void)pause
{
#if defined(DARLING_AV_VIDEO)
    if (![NSThread isMainThread]) {
        dispatch_async(dispatch_get_main_queue(), ^{ [self pause]; });
        return;
    }
    AVPlayerVideoPlayback *playback = _videoPlayback;
    [playback->timer invalidate];
    [playback->timer release];
    playback->timer = nil;
#endif
}

- (CMTime)currentTime
{
    @synchronized(self) {
        return _currentTime;
    }
}

- (void)seekToTime:(CMTime)time completionHandler:(void (^)(BOOL))completionHandler
{
#if defined(DARLING_AV_VIDEO)
    dispatch_async(dispatch_get_main_queue(), ^{
        AVPlayerVideoPlayback *playback = _videoPlayback;
        double seconds = validPlaybackTime(time) ? time.value / (double)time.timescale : -1;
        BOOL valid = seconds >= 0 && [self _openVideoDecoder] &&
            AVVideoDecoderSeek(playback->decoder, seconds);
        if (valid) {
            if (playback->nextFrame)
                CGImageRelease(playback->nextFrame);
            playback->nextFrame = NULL;
            playback->drained = NO;
            playback->clockOrigin = CACurrentMediaTime() - seconds;
            @synchronized(self) {
                _currentTime = time;
            }
            for (AVPlayerVideoObserver *observer in playback->observers)
                observer->nextDelivery = seconds;
            [self _advanceVideoPlayback];
        }
        if (completionHandler)
            completionHandler(valid);
    });
#else
    BOOL valid = _currentItem && (time.flags & kCMTimeFlags_Valid) &&
        !(time.flags & kCMTimeFlags_ImpliedValueFlagsMask) && time.timescale > 0;
    if (valid) {
        @synchronized(self) {
            _currentTime = time;
        }
    }
    if (completionHandler)
        dispatch_async(dispatch_get_main_queue(), ^{ completionHandler(valid); });
#endif
}

- (id)addPeriodicTimeObserverForInterval:(CMTime)interval queue:(dispatch_queue_t)queue
    usingBlock:(void (^)(CMTime))block
{
#if defined(DARLING_AV_VIDEO)
    if (!validPlaybackTime(interval) || interval.value <= 0 || !block)
        return nil;
    AVPlayerVideoObserver *observer = [[[AVPlayerVideoObserver alloc] init] autorelease];
    observer->interval = interval.value / (double)interval.timescale;
    observer->queue = queue ?: dispatch_get_main_queue();
    dispatch_retain(observer->queue);
    observer->callback = [block copy];
    void (^add)(void) = ^{
        [((AVPlayerVideoPlayback *)_videoPlayback)->observers addObject:observer];
    };
    if ([NSThread isMainThread])
        add();
    else
        dispatch_async(dispatch_get_main_queue(), add);
    return observer;
#else
    return [[[NSObject alloc] init] autorelease];
#endif
}

- (void)removeTimeObserver:(id)observer
{
#if defined(DARLING_AV_VIDEO)
    if (![observer isKindOfClass:[AVPlayerVideoObserver class]])
        return;
    @synchronized(observer) {
        ((AVPlayerVideoObserver *)observer)->removed = YES;
    }
    void (^remove)(void) = ^{
        [((AVPlayerVideoPlayback *)_videoPlayback)->observers removeObjectIdenticalTo:observer];
    };
    if ([NSThread isMainThread])
        remove();
    else
        dispatch_async(dispatch_get_main_queue(), remove);
#endif
}

- (NSMethodSignature *)methodSignatureForSelector:(SEL)aSelector {
    return [NSMethodSignature signatureWithObjCTypes: "v@:"];
}

- (void)forwardInvocation:(NSInvocation *)anInvocation {
    NSLog(@"Stub called: %@ in %@", NSStringFromSelector([anInvocation selector]), [self class]);
}

@end
