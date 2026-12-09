#import <CoreGraphics/CGImage.h>

typedef struct AVVideoDecoder AVVideoDecoder;

// The decoder owns its input and returns retained images in presentation order.
AVVideoDecoder *AVVideoDecoderOpen(const char *path);
void AVVideoDecoderClose(AVVideoDecoder *decoder);
double AVVideoDecoderDuration(AVVideoDecoder *decoder);
bool AVVideoDecoderSeek(AVVideoDecoder *decoder, double seconds);
CGImageRef AVVideoDecoderCopyNextFrame(AVVideoDecoder *decoder, double *seconds, bool *ended);
