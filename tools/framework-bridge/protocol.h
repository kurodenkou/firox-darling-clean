/* GPL-3.0-or-later */
#ifndef FIROX_FRAMEWORK_BRIDGE_H
#define FIROX_FRAMEWORK_BRIDGE_H
#include <stdint.h>
#include <stddef.h>
#include <unistd.h>
#include <errno.h>
#define FB_MAGIC UINT32_C(0x46425234)
#define FB_MAX 4096
#define FB_SLOTS 256
#define FB_DEPTH 16
enum { FB_CREATE = 1, FB_LENGTH, FB_RETAIN, FB_RELEASE, FB_QUIT, FB_OBJC_SCALAR, FB_INVOKE_CALLBACK, FB_CALLBACK_RETURN };
enum { FB_OK = 0, FB_BAD_REQUEST, FB_BAD_UTF8, FB_BAD_HANDLE, FB_LIMIT, FB_BAD_SELECTOR, FB_BAD_CALLBACK, FB_CALLBACK_EVENT };
struct fb_request { uint32_t magic, operation, length, reserved; uint64_t handle; };
struct fb_reply { uint32_t magic, status; uint64_t value; };
_Static_assert(sizeof(struct fb_request) == 24, "request layout");
_Static_assert(sizeof(struct fb_reply) == 16, "reply layout");
/* 0 success, 1 clean EOF before any bytes, -1 error or truncated frame. */
static inline int fb_transfer(int fd, void *buf, size_t size, int writing) {
    unsigned char *p = buf;
    size_t remaining = size;
    while (remaining) {
        ssize_t n = writing ? write(fd, p, remaining) : read(fd, p, remaining);
        if (n < 0 && errno == EINTR) continue;
        if (n == 0) return !writing && remaining == size ? 1 : -1;
        if (n < 0) return -1;
        p += n; remaining -= (size_t)n;
    }
    return 0;
}
#endif
