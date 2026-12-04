/* GPL-3.0-or-later */
/* Compile as arm64 Mach-O. The transport is two inherited file descriptors. */
#include "protocol.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#if !defined(__aarch64__) || !defined(__APPLE__)
#error Guest must be arm64 Mach-O
#endif
int main(int argc, char **argv) {
    if (argc != 2 || strlen(argv[1]) > FB_MAX) return 2;
    struct fb_request request = {FB_MAGIC, FB_STRING_LENGTH,
        (uint32_t)strlen(argv[1]), 0};
    struct fb_reply reply;
    if (fb_transfer(STDOUT_FILENO, &request, sizeof request, 1) ||
        fb_transfer(STDOUT_FILENO, argv[1], request.length, 1) ||
        fb_transfer(STDIN_FILENO, &reply, sizeof reply, 0)) return 1;
    if (reply.magic != FB_MAGIC || reply.status != FB_OK) {
        fprintf(stderr, "framework bridge rejected request\n");
        return 1;
    }
    fprintf(stderr, "framework bridge UTF-16 length: %llu\n",
        (unsigned long long)reply.value);
    return 0;
}
