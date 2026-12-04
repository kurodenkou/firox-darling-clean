/* GPL-3.0-or-later */
#ifndef FB_CLIENT_H
#define FB_CLIENT_H
#include "protocol.h"
struct fb_client { int input, output, failed; };
/* Single caller per connection; transport failure permanently poisons it. */
int fb_call(struct fb_client *, uint32_t, uint64_t, const void *, uint32_t, struct fb_reply *);
#endif
