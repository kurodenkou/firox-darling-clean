/* GPL-3.0-or-later */
#include "protocol.h"
#include "objc-dispatch.h"
#include <CoreFoundation/CoreFoundation.h>
#include <signal.h>
#if !defined(__x86_64__) || !defined(__APPLE__)
#error Native framework helper must be x86_64 Mach-O
#endif
struct slot { CFStringRef object; uint64_t id; uint32_t refs; };
static struct slot slots[FB_SLOTS];
static uint64_t next_id = 1;
static struct slot *lookup(uint64_t id) {
    if (id) for (size_t i = 0; i < FB_SLOTS; ++i)
        if (slots[i].object && slots[i].id == id) return &slots[i];
    return NULL;
}
static struct fb_reply dispatch(struct fb_request q, const unsigned char *bytes) {
    struct fb_reply r = {FB_MAGIC, FB_BAD_REQUEST, 0};
    if (q.reserved || (q.operation != FB_CREATE && q.operation != FB_OBJC_SCALAR && q.length)) return r;
    if (q.operation == FB_QUIT) { if (!q.handle) r.status = FB_OK; return r; }
    if (q.operation == FB_CREATE) {
        if (q.handle) return r;
        size_t i = 0;
        while (i < FB_SLOTS && slots[i].object) ++i;
        if (i == FB_SLOTS || !next_id) { r.status = FB_LIMIT; return r; }
        CFStringRef s = CFStringCreateWithBytes(kCFAllocatorDefault, bytes,
            q.length, kCFStringEncodingUTF8, false);
        if (!s) { r.status = FB_BAD_UTF8; return r; }
        slots[i] = (struct slot){s, next_id++, 1};
        r.status = FB_OK; r.value = slots[i].id; return r;
    }
    if (q.operation != FB_LENGTH && q.operation != FB_RETAIN && q.operation != FB_RELEASE && q.operation != FB_OBJC_SCALAR) return r;
    struct slot *s = lookup(q.handle);
    if (!s) { r.status = FB_BAD_HANDLE; return r; }
    r.status = FB_OK;
    switch (q.operation) {
    case FB_OBJC_SCALAR:
        if (fb_objc_scalar(s->object, bytes, q.length, &r.value)) r.status = FB_BAD_SELECTOR;
        break;
    case FB_LENGTH: r.value = (uint64_t)CFStringGetLength(s->object); break;
    case FB_RETAIN:
        if (s->refs == UINT32_MAX) { r.status = FB_LIMIT; break; }
        CFRetain(s->object); ++s->refs; break;
    case FB_RELEASE:
        CFRelease(s->object);
        if (!--s->refs) *s = (struct slot){0};
        break;
    }
    return r;
}
int main(void) {
    unsigned char bytes[FB_MAX];
    int result = 0;
    signal(SIGPIPE, SIG_IGN);
    for (;;) {
        struct fb_request q;
        int n = fb_transfer(STDIN_FILENO, &q, sizeof q, 0);
        if (n == 1) break;
        if (n || q.magic != FB_MAGIC || q.length > FB_MAX ||
            fb_transfer(STDIN_FILENO, bytes, q.length, 0)) { result = 1; break; }
        struct fb_reply r = dispatch(q, bytes);
        if (fb_transfer(STDOUT_FILENO, &r, sizeof r, 1)) { result = 1; break; }
        if (q.operation == FB_QUIT && r.status == FB_OK) break;
    }
    for (size_t i = 0; i < FB_SLOTS; ++i)
        while (slots[i].refs) { CFRelease(slots[i].object); --slots[i].refs; }
    return result;
}
