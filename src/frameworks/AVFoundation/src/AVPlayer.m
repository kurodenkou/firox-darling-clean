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

#import <AVFoundation/AVPlayer.h>

@implementation AVPlayer

@synthesize currentItem = _currentItem;

- (instancetype)initWithPlayerItem:(AVPlayerItem *)item
{
    self = [super init];
    if (self) {
        _currentItem = [item retain];
        _currentTime = (CMTime){0, 1, kCMTimeFlags_Valid, 0};
    }
    return self;
}

- (void)dealloc
{
    [_currentItem release];
    [super dealloc];
}

- (void)play
{
    // AVPlayer has no playback backend yet.
}

- (void)pause
{
}

- (CMTime)currentTime
{
    return _currentTime;
}

- (void)seekToTime:(CMTime)time completionHandler:(void (^)(BOOL))completionHandler
{
    BOOL valid = _currentItem && (time.flags & kCMTimeFlags_Valid) &&
        !(time.flags & kCMTimeFlags_ImpliedValueFlagsMask) && time.timescale > 0;
    if (valid)
        _currentTime = time;
    if (completionHandler)
        dispatch_async(dispatch_get_main_queue(), ^{ completionHandler(valid); });
}

- (id)addPeriodicTimeObserverForInterval:(CMTime)interval queue:(dispatch_queue_t)queue
    usingBlock:(void (^)(CMTime))block
{
    // The playback clock does not advance without a backend.
    return [[[NSObject alloc] init] autorelease];
}

- (void)removeTimeObserver:(id)observer
{
}

- (NSMethodSignature *)methodSignatureForSelector:(SEL)aSelector {
    return [NSMethodSignature signatureWithObjCTypes: "v@:"];
}

- (void)forwardInvocation:(NSInvocation *)anInvocation {
    NSLog(@"Stub called: %@ in %@", NSStringFromSelector([anInvocation selector]), [self class]);
}

@end
