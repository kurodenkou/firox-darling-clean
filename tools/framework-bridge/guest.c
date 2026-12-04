/* GPL-3.0-or-later */
#include "client.h"
#include <stdio.h>
#include <string.h>
#if !defined(__aarch64__) || !defined(__APPLE__)
#error Guest must be arm64 Mach-O
#endif
static uint64_t callback_handle;
static int callback(struct fb_client *c, uint64_t argument, uint64_t *result, void *context) {
    (void)context;
    struct fb_reply nested;
    if (fb_call(c, FB_LENGTH, callback_handle, NULL, 0, &nested) ||
        nested.status != FB_OK || nested.value != argument) return -1;
    *result = argument + 17;
    return 0;
}
static int request(uint32_t op, uint64_t handle, const char *data, uint32_t length,
                   uint32_t status, uint64_t *value) {
    static struct fb_client client = {.input=STDIN_FILENO, .output=STDOUT_FILENO, .callback=callback};
    struct fb_reply r;
    if (fb_call(&client, op, handle, data, length, &r) || r.status != status) return 1;
    if (value) *value = r.value;
    return 0;
}
int main(int argc, char **argv) {
    if (argc != 2 || strlen(argv[1]) > FB_MAX) return 2;
    uint64_t id, length, replacement, objc_length, numeric, callback_result;
    if (request(FB_CREATE, 0, argv[1], strlen(argv[1]), FB_OK, &id) || !id ||
        request(FB_RETAIN, id, NULL, 0, FB_OK, NULL) ||
        request(FB_RELEASE, id, NULL, 0, FB_OK, NULL) ||
        request(FB_LENGTH, id, NULL, 0, FB_OK, &length) ||
        request(FB_OBJC_SCALAR, id, "length", 6, FB_OK, &objc_length) || objc_length != length ||
        request(FB_OBJC_SCALAR, id, "release", 7, FB_BAD_SELECTOR, NULL) ||
        (callback_handle = id, request(FB_INVOKE_CALLBACK, id, NULL, 0, FB_OK, &callback_result)) || callback_result != length + 17 ||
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
