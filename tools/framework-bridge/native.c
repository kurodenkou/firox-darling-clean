/* GPL-3.0-or-later */
/* Compile as x86_64 Mach-O, not Linux ELF. */
#include "protocol.h"
#include <CoreFoundation/CoreFoundation.h>
#include <signal.h>
#include <stdio.h>
#if !defined(__x86_64__) || !defined(__APPLE__)
#error Native framework helper must be x86_64 Mach-O
#endif
int main(void) {
    struct fb_request request;
    struct fb_reply reply = {FB_MAGIC, FB_BAD_REQUEST, 0};
    unsigned char bytes[FB_MAX];
    signal(SIGPIPE, SIG_IGN);
    if (fb_transfer(STDIN_FILENO, &request, sizeof request, 0)) return 1;
    if (request.magic == FB_MAGIC && request.operation == FB_STRING_LENGTH &&
        request.reserved == 0 && request.length <= FB_MAX) {
        if (fb_transfer(STDIN_FILENO, bytes, request.length, 0)) return 1;
        CFStringRef s = CFStringCreateWithBytes(kCFAllocatorDefault, bytes,
            request.length, kCFStringEncodingUTF8, false);
        if (s) {
            reply.status = FB_OK;
            reply.value = (uint64_t)CFStringGetLength(s);
            CFRelease(s);
        } else reply.status = FB_BAD_UTF8;
    }
    return fb_transfer(STDOUT_FILENO, &reply, sizeof reply, 1) != 0;
}
