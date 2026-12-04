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
/* Nested requests are served while waiting for a guest callback result. */
static int serve(unsigned depth, uint64_t *callback_value, int *callback_error) {
    unsigned char bytes[FB_MAX];
    for (;;) {
        struct fb_request q;
        int n = fb_transfer(STDIN_FILENO, &q, sizeof q, 0);
        if (n == 1 && !depth) return 0;
        if (n || q.magic != FB_MAGIC || q.length > FB_MAX ||
            fb_transfer(STDIN_FILENO, bytes, q.length, 0)) return -1;
        if (q.operation == FB_CALLBACK_RETURN) {
            if (!depth || q.length || q.reserved > 1) return -1;
            *callback_value = q.handle;
            *callback_error = q.reserved;
            return 0;
        }
        struct fb_reply r = {FB_MAGIC, FB_BAD_REQUEST, 0};
        if (q.operation == FB_INVOKE_CALLBACK && !q.length && !q.reserved) {
            struct slot *s = lookup(q.handle);
            if (!s) r.status = FB_BAD_HANDLE;
            else if (depth + 1 >= FB_DEPTH) r.status = FB_LIMIT;
            else {
                struct fb_reply event = {FB_MAGIC, FB_CALLBACK_EVENT, (uint64_t)CFStringGetLength(s->object)};
                if (fb_transfer(STDOUT_FILENO, &event, sizeof event, 1)) return -1;
                int error = 0;
                if (serve(depth + 1, &r.value, &error)) return -1;
                r.status = error ? FB_BAD_CALLBACK : FB_OK;
            }
        } else if (!(depth && q.operation == FB_QUIT)) r = dispatch(q, bytes);
        if (fb_transfer(STDOUT_FILENO, &r, sizeof r, 1)) return -1;
        if (q.operation == FB_QUIT && r.status == FB_OK) return 0;
    }
}
int main(void) {
    signal(SIGPIPE, SIG_IGN);
    int result = serve(0, NULL, NULL) != 0;
    for (size_t i = 0; i < FB_SLOTS; ++i)
        while (slots[i].refs) { CFRelease(slots[i].object); --slots[i].refs; }
    return result;
}
