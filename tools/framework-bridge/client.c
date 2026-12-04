/* GPL-3.0-or-later */
#include "client.h"
int fb_call(struct fb_client *c, uint32_t op, uint64_t handle,
            const void *data, uint32_t length, struct fb_reply *reply) {
    if (!c || !reply || c->failed || length > FB_MAX || (length && !data) ||
        c->depth >= FB_DEPTH || op == FB_CALLBACK_RETURN || (c->depth && op == FB_QUIT)) return -1;
    ++c->depth;
    struct fb_request q = {FB_MAGIC, op, length, 0, handle};
    if (fb_transfer(c->output, &q, sizeof q, 1) ||
        (length && fb_transfer(c->output, (void *)data, length, 1))) goto fail;
    for (;;) {
        if (fb_transfer(c->input, reply, sizeof *reply, 0) || reply->magic != FB_MAGIC) goto fail;
        if (reply->status != FB_CALLBACK_EVENT) break;
        if (op != FB_INVOKE_CALLBACK) goto fail;
        uint64_t result = 0;
        int error = !c->callback || c->callback(c, reply->value, &result, c->context);
        if (c->failed) goto fail;
        struct fb_request response = {FB_MAGIC, FB_CALLBACK_RETURN, 0, error ? 1u : 0u, result};
        if (fb_transfer(c->output, &response, sizeof response, 1)) goto fail;
    }
    --c->depth;
    return 0;
fail:
    c->failed = 1;
    --c->depth;
    return -1;
}
