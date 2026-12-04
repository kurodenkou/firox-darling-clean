/* GPL-3.0-or-later */
#include "protocol.h"
#include <stdio.h>
#include <string.h>
#if !defined(__aarch64__) || !defined(__APPLE__)
#error Guest must be arm64 Mach-O
#endif
static int request(uint32_t op, uint64_t handle, const char *data, uint32_t length,
                   uint32_t status, uint64_t *value) {
    struct fb_request q = {FB_MAGIC, op, length, 0, handle};
    struct fb_reply r;
    if (fb_transfer(STDOUT_FILENO, &q, sizeof q, 1) ||
        (length && fb_transfer(STDOUT_FILENO, (void *)data, length, 1)) ||
        fb_transfer(STDIN_FILENO, &r, sizeof r, 0) ||
        r.magic != FB_MAGIC || r.status != status) return 1;
    if (value) *value = r.value;
    return 0;
}
int main(int argc, char **argv) {
    if (argc != 2 || strlen(argv[1]) > FB_MAX) return 2;
    uint64_t id, length, replacement;
    if (request(FB_CREATE, 0, argv[1], strlen(argv[1]), FB_OK, &id) || !id ||
        request(FB_RETAIN, id, NULL, 0, FB_OK, NULL) ||
        request(FB_RELEASE, id, NULL, 0, FB_OK, NULL) ||
        request(FB_LENGTH, id, NULL, 0, FB_OK, &length) ||
        request(FB_RELEASE, id, NULL, 0, FB_OK, NULL) ||
        request(FB_LENGTH, id, NULL, 0, FB_BAD_HANDLE, NULL) ||
        request(FB_RELEASE, id, NULL, 0, FB_BAD_HANDLE, NULL) ||
        request(FB_CREATE, 0, "x", 1, FB_OK, &replacement) || replacement == id ||
        request(FB_LENGTH, id, NULL, 0, FB_BAD_HANDLE, NULL) ||
        request(FB_RELEASE, replacement, NULL, 0, FB_OK, NULL) ||
        request(FB_CREATE, 0, "\xff", 1, FB_BAD_UTF8, NULL) ||
        request(FB_QUIT, 0, NULL, 0, FB_OK, NULL)) return 1;
    fprintf(stderr, "framework bridge UTF-16 length: %llu\n", (unsigned long long)length);
    return 0;
}
