/*
 This file is part of Darling.

 Darling is free software: you can redistribute it and/or modify
 it under the terms of the GNU General Public License as published by
 the Free Software Foundation, either version 3 of the License, or
 (at your option) any later version.
*/

// Minimal CPU-memory CVPixelBuffer: a single-plane, packed buffer with 16-byte row alignment.
// There is no IOSurface or pool backing.

#include <CoreFoundation/CoreFoundation.h>
#include <CoreFoundation/CFRuntime.h>
#include <CoreVideo/CVPixelBuffer.h>
#include <dispatch/dispatch.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

struct __CVBuffer {
	CFRuntimeBase runtime;
	size_t width;
	size_t height;
	size_t bytesPerRow;
	OSType pixelFormat;
	uint8_t* base;
	CVPixelBufferReleaseBytesCallback releaseBytes;
	void *releaseRefCon;
	Boolean ownsBytes;
	CFMutableDictionaryRef attachments[2];
};
static void pixelBufferFinalize(CFTypeRef object)
{
	CVPixelBufferRef buffer = (CVPixelBufferRef)object;
	for (size_t mode = 0; mode < 2; ++mode) {
		if (buffer->attachments[mode])
			CFRelease(buffer->attachments[mode]);
	}
	if (buffer->ownsBytes)
		free(buffer->base);
	else if (buffer->releaseBytes)
		buffer->releaseBytes(buffer->releaseRefCon, buffer->base);
}

CFTypeID CVPixelBufferGetTypeID(void)
{
	static CFTypeID type;
	static dispatch_once_t once;
	dispatch_once(&once, ^{
		static const CFRuntimeClass cls = {
			.className = "CVPixelBuffer",
			.finalize = pixelBufferFinalize,
		};
		type = _CFRuntimeRegisterClass(&cls);
	});
	return type;
}

// Bytes per pixel for packed formats commonly used for CPU drawing; 0 means unsupported.
static size_t bytesPerPixelForFormat(OSType format)
{
	switch (format) {
		case 0x00000020: // kCVPixelFormatType_32ARGB
		case 'BGRA':     // kCVPixelFormatType_32BGRA
		case 'RGBA':     // kCVPixelFormatType_32RGBA
		case 'ABGR':     // kCVPixelFormatType_32ABGR
			return 4;
		case 0x00000018: // kCVPixelFormatType_24RGB
		case '24BG':     // kCVPixelFormatType_24BGR
			return 3;
		case 'L008':   // kCVPixelFormatType_OneComponent8
		case 0x00000008: // kCVPixelFormatType_8Indexed
			return 1;
		case 'RGhA':   // kCVPixelFormatType_64RGBAHalf
			return 8;
		default:
			return 0;
	}
}

CVReturn CVPixelBufferCreate(CFAllocatorRef allocator, size_t width, size_t height, OSType pixelFormatType,
	CFDictionaryRef pixelBufferAttributes, CVPixelBufferRef* pixelBufferOut)
{
	if (pixelBufferOut == NULL)
		return kCVReturnInvalidArgument;
	*pixelBufferOut = NULL;
	if (width == 0 || height == 0)
		return kCVReturnInvalidArgument;

	size_t bpp = bytesPerPixelForFormat(pixelFormatType);
	if (bpp == 0)
		return kCVReturnInvalidPixelFormat;
	if (width > (SIZE_MAX - 15) / bpp)
		return kCVReturnAllocationFailed;

	size_t bytesPerRow = (width * bpp + 15) & ~(size_t)15;
	if (height > SIZE_MAX / bytesPerRow)
		return kCVReturnAllocationFailed;

	CVPixelBufferRef buffer = (CVPixelBufferRef)_CFRuntimeCreateInstance(allocator,
		CVPixelBufferGetTypeID(), sizeof(*buffer) - sizeof(CFRuntimeBase), NULL);
	if (buffer == NULL)
		return kCVReturnAllocationFailed;
	buffer->ownsBytes = true;
	buffer->base = calloc(height, bytesPerRow);
	if (buffer->base == NULL) {
		CFRelease(buffer);
		return kCVReturnAllocationFailed;
	}

	buffer->width = width;
	buffer->height = height;
	buffer->bytesPerRow = bytesPerRow;
	buffer->pixelFormat = pixelFormatType;
	*pixelBufferOut = buffer;
	return kCVReturnSuccess;
}

CVReturn CVPixelBufferCreateWithBytes(CFAllocatorRef allocator, size_t width, size_t height,
	OSType pixelFormatType, void *baseAddress, size_t bytesPerRow,
	CVPixelBufferReleaseBytesCallback releaseCallback, void *releaseRefCon,
	CFDictionaryRef pixelBufferAttributes, CVPixelBufferRef *pixelBufferOut)
{
	if (pixelBufferOut == NULL)
		return kCVReturnInvalidArgument;
	*pixelBufferOut = NULL;

	size_t bpp = bytesPerPixelForFormat(pixelFormatType);
	if (bpp == 0)
		return kCVReturnInvalidPixelFormat;
	if (baseAddress == NULL || width == 0 || height == 0 ||
	    width > bytesPerRow / bpp || height > SIZE_MAX / bytesPerRow)
		return kCVReturnInvalidArgument;

	CVPixelBufferRef buffer = (CVPixelBufferRef)_CFRuntimeCreateInstance(allocator,
		CVPixelBufferGetTypeID(), sizeof(*buffer) - sizeof(CFRuntimeBase), NULL);
	if (buffer == NULL)
		return kCVReturnAllocationFailed;
	buffer->width = width;
	buffer->height = height;
	buffer->bytesPerRow = bytesPerRow;
	buffer->pixelFormat = pixelFormatType;
	buffer->base = baseAddress;
	buffer->releaseBytes = releaseCallback;
	buffer->releaseRefCon = releaseRefCon;
	*pixelBufferOut = buffer;
	return kCVReturnSuccess;
}

CVPixelBufferRef CVPixelBufferRetain(CVPixelBufferRef buffer)
{
	if (buffer)
		CFRetain(buffer);
	return buffer;
}

void CVPixelBufferRelease(CVPixelBufferRef buffer)
{
	if (buffer)
		CFRelease(buffer);
}

CVBufferRef CVBufferRetain(CVBufferRef buffer)
{
	return CVPixelBufferRetain(buffer);
}

void CVBufferRelease(CVBufferRef buffer)
{
	CVPixelBufferRelease(buffer);
}

CFDictionaryRef CVBufferGetAttachments(CVBufferRef buffer, CVAttachmentMode mode)
{
	return buffer && mode <= kCVAttachmentMode_ShouldPropagate ? buffer->attachments[mode] : NULL;
}

CFDictionaryRef CVBufferCopyAttachments(CVBufferRef buffer, CVAttachmentMode mode)
{
	CFDictionaryRef attachments = CVBufferGetAttachments(buffer, mode);
	return attachments ? CFDictionaryCreateCopy(kCFAllocatorDefault, attachments) : NULL;
}

CFTypeRef CVBufferGetAttachment(CVBufferRef buffer, CFStringRef key, CVAttachmentMode *modeOut)
{
	if (!buffer || !key)
		return NULL;

	for (CVAttachmentMode mode = kCVAttachmentMode_ShouldNotPropagate;
	     mode <= kCVAttachmentMode_ShouldPropagate; ++mode) {
		CFDictionaryRef attachments = buffer->attachments[mode];
		CFTypeRef value = attachments ? CFDictionaryGetValue(attachments, key) : NULL;
		if (value) {
			if (modeOut)
				*modeOut = mode;
			return value;
		}
	}
	return NULL;
}

void CVBufferRemoveAttachment(CVBufferRef buffer, CFStringRef key)
{
	if (!buffer || !key)
		return;

	for (size_t mode = 0; mode < 2; ++mode) {
		if (buffer->attachments[mode])
			CFDictionaryRemoveValue(buffer->attachments[mode], key);
	}
}

void CVBufferSetAttachment(CVBufferRef buffer, CFStringRef key, CFTypeRef value, CVAttachmentMode mode)
{
	if (!buffer || !key || !value || mode > kCVAttachmentMode_ShouldPropagate)
		return;

	CFMutableDictionaryRef *attachments = &buffer->attachments[mode];
	if (!*attachments)
		*attachments = CFDictionaryCreateMutable(kCFAllocatorDefault, 0,
			&kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
	if (!*attachments)
		return;

	CFDictionarySetValue(*attachments, key, value);
	CFMutableDictionaryRef other = buffer->attachments[1 - mode];
	if (other)
		CFDictionaryRemoveValue(other, key);
}

size_t CVPixelBufferGetWidth(CVPixelBufferRef buffer)
{
	return buffer ? buffer->width : 0;
}

size_t CVPixelBufferGetHeight(CVPixelBufferRef buffer)
{
	return buffer ? buffer->height : 0;
}

size_t CVPixelBufferGetBytesPerRow(CVPixelBufferRef buffer)
{
	return buffer ? buffer->bytesPerRow : 0;
}

OSType CVPixelBufferGetPixelFormatType(CVPixelBufferRef buffer)
{
	return buffer ? buffer->pixelFormat : 0;
}

size_t CVPixelBufferGetDataSize(CVPixelBufferRef buffer)
{
	return buffer ? buffer->bytesPerRow * buffer->height : 0;
}

void* CVPixelBufferGetBaseAddress(CVPixelBufferRef buffer)
{
	return buffer ? buffer->base : NULL;
}

size_t CVPixelBufferGetPlaneCount(CVPixelBufferRef buffer)
{
	return 0; // not planar
}

Boolean CVPixelBufferIsPlanar(CVPixelBufferRef buffer)
{
	return false;
}

CVReturn CVPixelBufferLockBaseAddress(CVPixelBufferRef buffer, CVPixelBufferLockFlags flags)
{
	return buffer ? kCVReturnSuccess : kCVReturnInvalidArgument;
}

CVReturn CVPixelBufferUnlockBaseAddress(CVPixelBufferRef buffer, CVPixelBufferLockFlags flags)
{
	return buffer ? kCVReturnSuccess : kCVReturnInvalidArgument;
}
