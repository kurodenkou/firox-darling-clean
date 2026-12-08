#import <AVFoundation/AVPlayer.h>
#import <CoreGraphics/CGImage.h>

@interface AVPlayer (VideoPlayback)
- (CGImageRef)_currentVideoFrame;
@end
