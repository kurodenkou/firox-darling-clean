/* GPL-3.0-or-later */
#include "client.h"
int fb_call(struct fb_client *c, uint32_t op, uint64_t handle,
            const void *data, uint32_t length, struct fb_reply *reply) {
    if (!c || !reply || c->failed || length > FB_MAX || (length && !data)) return -1;
    struct fb_request q = {FB_MAGIC, op, length, 0, handle};
    if (fb_transfer(c->output, &q, sizeof q, 1) ||
        (length && fb_transfer(c->output, (void *)data, length, 1)) ||
        fb_transfer(c->input, reply, sizeof *reply, 0) || reply->magic != FB_MAGIC) {
        c->failed = 1;
        return -1;
    }
    return 0;
}
