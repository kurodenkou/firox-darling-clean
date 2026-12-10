#ifndef _COREVIDEO_CVBUFFER_H_
#define _COREVIDEO_CVBUFFER_H_

#include <sys/cdefs.h>
#include <CoreVideo/CVBase.h>
#include <CoreFoundation/CoreFoundation.h>

__BEGIN_DECLS

typedef struct CV_BRIDGED_TYPE(id) __CVBuffer* CVBufferRef;
extern const CFStringRef kCVBufferPropagatedAttachmentsKey;

typedef uint32_t CVAttachmentMode;
enum {
    kCVAttachmentMode_ShouldNotPropagate = 0,
    kCVAttachmentMode_ShouldPropagate = 1,
};

CFTypeRef CVBufferGetAttachment(CVBufferRef buffer, CFStringRef key, CVAttachmentMode *mode);
CFDictionaryRef CVBufferGetAttachments(CVBufferRef buffer, CVAttachmentMode mode);
CFDictionaryRef CVBufferCopyAttachments(CVBufferRef buffer, CVAttachmentMode mode);
void CVBufferSetAttachment(CVBufferRef buffer, CFStringRef key, CFTypeRef value, CVAttachmentMode mode);
void CVBufferRemoveAttachment(CVBufferRef buffer, CFStringRef key);

__END_DECLS

#endif // _COREVIDEO_CVBUFFER_H_
