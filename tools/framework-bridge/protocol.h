/* GPL-3.0-or-later */
#ifndef FIROX_FRAMEWORK_BRIDGE_H
#define FIROX_FRAMEWORK_BRIDGE_H
#include <stdint.h>
#include <stddef.h>
#include <unistd.h>
#include <errno.h>
#define FB_MAGIC UINT32_C(0x46425231)
#define FB_MAX 4096
enum { FB_STRING_LENGTH = 1 };
enum { FB_OK = 0, FB_BAD_REQUEST = 1, FB_BAD_UTF8 = 2 };
/* Both supported architectures are little endian. No pointers on the wire. */
struct fb_request { uint32_t magic, operation, length, reserved; };
struct fb_reply { uint32_t magic, status; uint64_t value; };
_Static_assert(sizeof(struct fb_request) == 16, "request layout");
_Static_assert(sizeof(struct fb_reply) == 16, "reply layout");
static inline int fb_transfer(int fd, void *buf, size_t size, int writing) {
    unsigned char *p = buf;
    while (size) {
        ssize_t n = writing ? write(fd, p, size) : read(fd, p, size);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) return -1;
        p += n; size -= (size_t)n;
    }
    return 0;
}
#endif
