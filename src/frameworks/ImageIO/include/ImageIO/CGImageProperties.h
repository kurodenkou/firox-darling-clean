/* Copyright (c) 2008 Christopher J. W. Lloyd

Permission is hereby granted, free of charge, to any person obtaining a copy of this software and associated documentation files (the "Software"), to deal in the Software without restriction, including without limitation the rights to use, copy, modify, merge, publish, distribute, sublicense, and/or sell copies of the Software, and to permit persons to whom the Software is furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE. */

#ifndef _IMAGEIO_CGIMAGEPROPERTIES_H_
#define _IMAGEIO_CGIMAGEPROPERTIES_H_

#include <ImageIO/ImageIOBase.h>
#include <CoreFoundation/CoreFoundation.h>

IMAGEIO_EXTERN const CFStringRef kCGImagePropertyDPIWidth;
IMAGEIO_EXTERN const CFStringRef kCGImagePropertyDPIHeight;
IMAGEIO_EXTERN const CFStringRef kCGImagePropertyPixelHeight;
IMAGEIO_EXTERN const CFStringRef kCGImagePropertyPixelWidth;
IMAGEIO_EXTERN const CFStringRef kCGImagePropertyOrientation;

// Values stored under kCGImagePropertyOrientation (EXIF/TIFF orientation).
typedef CF_ENUM(uint32_t, CGImagePropertyOrientation) {
    kCGImagePropertyOrientationUp = 1,
    kCGImagePropertyOrientationUpMirrored = 2,
    kCGImagePropertyOrientationDown = 3,
    kCGImagePropertyOrientationDownMirrored = 4,
    kCGImagePropertyOrientationLeftMirrored = 5,
    kCGImagePropertyOrientationRight = 6,
    kCGImagePropertyOrientationRightMirrored = 7,
    kCGImagePropertyOrientationLeft = 8,
};

IMAGEIO_EXTERN const CFStringRef kCGImagePropertyTIFFDictionary;
IMAGEIO_EXTERN const CFStringRef kCGImagePropertyExifDictionary;

IMAGEIO_EXTERN const CFStringRef kCGImagePropertyTIFFXResolution;
IMAGEIO_EXTERN const CFStringRef kCGImagePropertyTIFFYResolution;
IMAGEIO_EXTERN const CFStringRef kCGImagePropertyTIFFOrientation;

IMAGEIO_EXTERN const CFStringRef kCGImagePropertyHasAlpha;
IMAGEIO_EXTERN const CFStringRef kCGImagePropertyPNGXPixelsPerMeter;
IMAGEIO_EXTERN const CFStringRef kCGImagePropertyPNGYPixelsPerMeter;

IMAGEIO_EXTERN const CFStringRef kCGImagePropertyJFIFDictionary;
IMAGEIO_EXTERN const CFStringRef kCGImagePropertyJFIFVersion;
IMAGEIO_EXTERN const CFStringRef kCGImagePropertyJFIFXDensity;
IMAGEIO_EXTERN const CFStringRef kCGImagePropertyJFIFYDensity;
IMAGEIO_EXTERN const CFStringRef kCGImagePropertyJFIFDensityUnit;
IMAGEIO_EXTERN const CFStringRef kCGImagePropertyJFIFIsProgressive;

#endif
