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

#include <Foundation/Foundation.h>
#include <CoreMedia/CMTime.h>
#include <dispatch/dispatch.h>

@class AVPlayerItem;

@interface AVPlayer : NSObject {
@private
    AVPlayerItem *_currentItem;
    CMTime _currentTime;
    id _videoPlayback;
}

- (instancetype)initWithPlayerItem:(AVPlayerItem *)item;
@property(nonatomic, readonly, retain) AVPlayerItem *currentItem;
- (void)play;
- (void)pause;
- (CMTime)currentTime;
- (void)seekToTime:(CMTime)time completionHandler:(void (^)(BOOL finished))completionHandler;
- (id)addPeriodicTimeObserverForInterval:(CMTime)interval queue:(dispatch_queue_t)queue
    usingBlock:(void (^)(CMTime time))block;
- (void)removeTimeObserver:(id)observer;
@end
