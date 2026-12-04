/* GPL-3.0-or-later */
#include "client.h"
#include <stdio.h>
#include <string.h>
#if !defined(__aarch64__) || !defined(__APPLE__)
#error Guest must be arm64 Mach-O
#endif
static int request(uint32_t op, uint64_t handle, const char *data, uint32_t length,
                   uint32_t status, uint64_t *value) {
    static struct fb_client client = {STDIN_FILENO, STDOUT_FILENO, 0};
    struct fb_reply r;
    if (fb_call(&client, op, handle, data, length, &r) || r.status != status) return 1;
    if (value) *value = r.value;
    return 0;
}
int main(int argc, char **argv) {
    if (argc != 2 || strlen(argv[1]) > FB_MAX) return 2;
    uint64_t id, length, replacement, objc_length, numeric;
    if (request(FB_CREATE, 0, argv[1], strlen(argv[1]), FB_OK, &id) || !id ||
        request(FB_RETAIN, id, NULL, 0, FB_OK, NULL) ||
        request(FB_RELEASE, id, NULL, 0, FB_OK, NULL) ||
        request(FB_LENGTH, id, NULL, 0, FB_OK, &length) ||
        request(FB_OBJC_SCALAR, id, "length", 6, FB_OK, &objc_length) || objc_length != length ||
        request(FB_OBJC_SCALAR, id, "release", 7, FB_BAD_SELECTOR, NULL) ||
        request(FB_RELEASE, id, NULL, 0, FB_OK, NULL) ||
        request(FB_LENGTH, id, NULL, 0, FB_BAD_HANDLE, NULL) ||
        request(FB_RELEASE, id, NULL, 0, FB_BAD_HANDLE, NULL) ||
        request(FB_CREATE, 0, "-42", 3, FB_OK, &replacement) || replacement == id ||
        request(FB_LENGTH, id, NULL, 0, FB_BAD_HANDLE, NULL) ||
        request(FB_OBJC_SCALAR, replacement, "intValue", 8, FB_OK, &numeric) || numeric != (uint64_t)(int64_t)-42 ||
        request(FB_RELEASE, replacement, NULL, 0, FB_OK, NULL) ||
        request(FB_CREATE, 0, "\xff", 1, FB_BAD_UTF8, NULL) ||
        request(FB_QUIT, 0, NULL, 0, FB_OK, NULL)) return 1;
    fprintf(stderr, "framework bridge UTF-16 length: %llu\n", (unsigned long long)length);
    return 0;
}
