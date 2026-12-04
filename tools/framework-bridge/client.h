/* GPL-3.0-or-later */
#ifndef FB_CLIENT_H
#define FB_CLIENT_H
#include "protocol.h"
struct fb_client;
typedef int (*fb_callback)(struct fb_client *, uint64_t, uint64_t *, void *);
struct fb_client {
    int input, output, failed;
    unsigned depth;
    fb_callback callback;
    void *context;
};
/* One owning thread; nested calls from callbacks are supported. */
int fb_call(struct fb_client *, uint32_t, uint64_t, const void *, uint32_t, struct fb_reply *);
#endif
