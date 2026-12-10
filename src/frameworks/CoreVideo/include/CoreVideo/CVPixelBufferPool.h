#ifndef _COREVIDEO_CVPIXELBUFFERPOOL_H_
#define _COREVIDEO_CVPIXELBUFFERPOOL_H_

#include <sys/cdefs.h>
#include <CoreVideo/CVBase.h>

typedef struct __CVPixelBufferPool *CVPixelBufferPoolRef;

__BEGIN_DECLS

extern const CFStringRef kCVPixelBufferPoolMaximumBufferAgeKey;
extern const CFStringRef kCVPixelBufferPoolMinimumBufferCountKey;
extern const CFStringRef kCVPixelBufferPoolAllocationThresholdKey;

__END_DECLS

#endif
