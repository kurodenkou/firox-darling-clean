/*
 This file is part of Darling.

 Copyright (C) 2026 Darling Developers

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

#import <MediaPlayer/MediaPlayer.h>

NSString *const MPMediaItemPropertyAlbumTitle = @"albumTitle";
NSString *const MPMediaItemPropertyAlbumTrackCount = @"albumTrackCount";
NSString *const MPMediaItemPropertyAlbumTrackNumber = @"albumTrackNumber";
NSString *const MPMediaItemPropertyArtist = @"artist";
NSString *const MPMediaItemPropertyArtwork = @"artwork";
NSString *const MPMediaItemPropertyComposer = @"composer";
NSString *const MPMediaItemPropertyDiscCount = @"discCount";
NSString *const MPMediaItemPropertyDiscNumber = @"discNumber";
NSString *const MPMediaItemPropertyGenre = @"genre";
NSString *const MPMediaItemPropertyPlaybackDuration = @"playbackDuration";
NSString *const MPMediaItemPropertyTitle = @"title";
NSString *const MPNowPlayingInfoPropertyElapsedPlaybackTime = @"elapsedPlaybackTime";
NSString *const MPNowPlayingInfoPropertyIsLiveStream = @"isLiveStream";
NSString *const MPNowPlayingInfoPropertyPlaybackProgress = @"playbackProgress";
NSString *const MPNowPlayingInfoPropertyPlaybackRate = @"playbackRate";

static MPNowPlayingInfoCenter *defaultCenter = nil;

@implementation MPNowPlayingInfoCenter

@synthesize nowPlayingInfo = _nowPlayingInfo;
@synthesize playbackState = _playbackState;

+ (MPNowPlayingInfoCenter *) defaultCenter {
    @synchronized (self) {
        if (defaultCenter == nil)
            defaultCenter = [[MPNowPlayingInfoCenter alloc] init];
    }
    return defaultCenter;
}

- (void) dealloc {
    [_nowPlayingInfo release];
    [super dealloc];
}

// Anything else: log it and carry on
- (NSMethodSignature *) methodSignatureForSelector: (SEL) aSelector {
    return [super methodSignatureForSelector: aSelector] ?: [NSMethodSignature signatureWithObjCTypes: "v@:"];
}

- (void) forwardInvocation: (NSInvocation *) anInvocation {
    NSLog(@"Stub called: %@ in %@", NSStringFromSelector([anInvocation selector]), [self class]);
}

@end
