// /usr/lib/libz.1.dylib, bound to the host's zlib. z_stream and gzFile have
// the same LP64 layout on both sides; what needs care is guest function
// pointers zlib would call: custom allocators (zalloc/zfree) and
// inflateBack's input/output callbacks.
#include <zlib.h>

#include <cstdint>

#include "log.h"
#include "thunks/thunks.h"

namespace boxarm {

namespace {

template <typename T = void>
T* gp(uint64_t v) {
    return reinterpret_cast<T*>(v);
}
uint64_t hp(const void* p) { return reinterpret_cast<uint64_t>(p); }
uint64_t sext32(int v) { return static_cast<uint64_t>(static_cast<int64_t>(v)); }

// A stream with guest allocators gets native ones that call them; the guest's
// opaque pointer moves into this record (leaked with the stream: small, rare).
struct GuestAlloc {
    uint64_t zalloc, zfree, opaque;
};

voidpf call_zalloc(voidpf opaque, uInt items, uInt size) {
    auto* g = static_cast<GuestAlloc*>(opaque);
    return gp(call_guest(g->zalloc, {g->opaque, items, size}));
}
void call_zfree(voidpf opaque, voidpf address) {
    auto* g = static_cast<GuestAlloc*>(opaque);
    if (g->zfree) call_guest(g->zfree, {g->opaque, hp(address)});
}

void wrap_allocators(z_streamp s) {
    if (!s || (!s->zalloc && !s->zfree)) return;
    auto* g = new GuestAlloc{hp(reinterpret_cast<void*>(s->zalloc)), hp(reinterpret_cast<void*>(s->zfree)),
                             hp(s->opaque)};
    s->zalloc = call_zalloc;
    s->zfree = call_zfree;
    s->opaque = g;
}

void h_deflateInit_(CallCtx& c) {
    auto* s = gp<z_stream>(c.arg(0));
    wrap_allocators(s);
    c.ret(sext32(deflateInit_(s, int(c.arg(1)), gp<const char>(c.arg(2)), int(c.arg(3)))));
}
void h_deflateInit2_(CallCtx& c) {
    auto* s = gp<z_stream>(c.arg(0));
    wrap_allocators(s);
    c.ret(sext32(deflateInit2_(s, int(c.arg(1)), int(c.arg(2)), int(c.arg(3)), int(c.arg(4)), int(c.arg(5)),
                               gp<const char>(c.arg(6)), int(c.arg(7)))));
}
void h_inflateInit_(CallCtx& c) {
    auto* s = gp<z_stream>(c.arg(0));
    wrap_allocators(s);
    c.ret(sext32(inflateInit_(s, gp<const char>(c.arg(1)), int(c.arg(2)))));
}
void h_inflateInit2_(CallCtx& c) {
    auto* s = gp<z_stream>(c.arg(0));
    wrap_allocators(s);
    c.ret(sext32(inflateInit2_(s, int(c.arg(1)), gp<const char>(c.arg(2)), int(c.arg(3)))));
}
void h_inflateBackInit_(CallCtx& c) {
    auto* s = gp<z_stream>(c.arg(0));
    wrap_allocators(s);
    c.ret(sext32(inflateBackInit_(s, int(c.arg(1)), gp<unsigned char>(c.arg(2)), gp<const char>(c.arg(3)),
                                  int(c.arg(4)))));
}

// inflateBack(strm, in, in_desc, out, out_desc): the descriptors are opaque
// to zlib, so they carry the guest callback with them.
struct BackCall {
    uint64_t fn, desc;
};
unsigned back_in(void* d, z_const unsigned char** buf) {
    auto* b = static_cast<BackCall*>(d);
    return static_cast<unsigned>(call_guest(b->fn, {b->desc, hp(buf)}));
}
int back_out(void* d, unsigned char* buf, unsigned len) {
    auto* b = static_cast<BackCall*>(d);
    return static_cast<int>(call_guest(b->fn, {b->desc, hp(buf), len}));
}
void h_inflateBack(CallCtx& c) {
    BackCall in{c.arg(1), c.arg(2)}, out{c.arg(3), c.arg(4)};
    c.ret(sext32(inflateBack(gp<z_stream>(c.arg(0)), back_in, &in, back_out, &out)));
}

struct Generic {
    const char* name;
    const char* sig;
    void* fn;
};
#define Z(name, sig) {#name, sig, reinterpret_cast<void*>(&name)}
const Generic kGeneric[] = {
    Z(zlibVersion, "p:"),
    Z(zlibCompileFlags, "L:"),
    Z(zError, "p:i"),
    Z(deflate, "i:pi"),
    Z(deflateEnd, "i:p"),
    Z(deflateReset, "i:p"),
    Z(deflateParams, "i:pii"),
    Z(deflatePending, "i:ppp"),
    Z(deflatePrime, "i:pii"),
    Z(deflateSetDictionary, "i:ppu"),
    Z(deflateGetDictionary, "i:ppp"),
    Z(deflateBound, "L:pL"),
    Z(deflateTune, "i:piiii"),
    Z(deflateCopy, "i:pp"),
    Z(deflateSetHeader, "i:pp"),
    Z(inflate, "i:pi"),
    Z(inflateEnd, "i:p"),
    Z(inflateReset, "i:p"),
    Z(inflateReset2, "i:pi"),
    Z(inflateSetDictionary, "i:ppu"),
    Z(inflateGetDictionary, "i:ppp"),
    Z(inflateSync, "i:p"),
    Z(inflateCopy, "i:pp"),
    Z(inflatePrime, "i:pii"),
    Z(inflateMark, "l:p"),
    Z(inflateGetHeader, "i:pp"),
    Z(inflateBackEnd, "i:p"),
    Z(compress, "i:pppL"),
    Z(compress2, "i:pppLi"),
    Z(compressBound, "L:L"),
    Z(uncompress, "i:pppL"),
    Z(uncompress2, "i:pppp"),
    Z(adler32, "L:Lpu"),
    Z(adler32_z, "L:LpL"),
    Z(adler32_combine, "L:LLl"),
    Z(crc32, "L:Lpu"),
    Z(crc32_z, "L:LpL"),
    Z(crc32_combine, "L:LLl"),
    Z(get_crc_table, "p:"),
    Z(gzopen, "p:pp"),
    Z(gzdopen, "p:ip"),
    Z(gzbuffer, "i:pu"),
    Z(gzsetparams, "i:pii"),
    Z(gzread, "i:ppu"),
    Z(gzfread, "L:pLLp"),
    Z(gzwrite, "i:ppu"),
    Z(gzfwrite, "L:pLLp"),
    Z(gzputs, "i:pp"),
    Z(gzgets, "p:ppi"),
    Z(gzputc, "i:pi"),
    Z(gzgetc_, "i:p"),
    Z(gzungetc, "i:ip"),
    Z(gzflush, "i:pi"),
    Z(gzseek, "l:pli"),
    Z(gzrewind, "i:p"),
    Z(gztell, "l:p"),
    Z(gzoffset, "l:p"),
    Z(gzeof, "i:p"),
    Z(gzdirect, "i:p"),
    Z(gzclose, "i:p"),
    Z(gzclose_r, "i:p"),
    Z(gzclose_w, "i:p"),
    Z(gzerror, "p:pp"),
    Z(gzclearerr, "v:p"),
};
#undef Z

void add(ThunkManager& m, const char* name, ThunkHandler h) {
    ThunkDef d;
    d.name = name;
    d.handler = h;
    m.add(std::move(d));
}

}  // namespace

void register_zlib(ThunkManager& m) {
    for (const auto& g : kGeneric) {
        ThunkDef d;
        d.name = g.name;
        d.sig = g.sig;
        d.native = g.fn;
        m.add(std::move(d));
    }
    // gzgetc is a macro over gzgetc_ in zlib.h, but also exported.
    {
        ThunkDef d;
        d.name = "gzgetc";
        d.sig = "i:p";
        d.native = reinterpret_cast<void*>(&gzgetc_);
        m.add(std::move(d));
    }
    add(m, "deflateInit_", h_deflateInit_);
    add(m, "deflateInit2_", h_deflateInit2_);
    add(m, "inflateInit_", h_inflateInit_);
    add(m, "inflateInit2_", h_inflateInit2_);
    add(m, "inflateBackInit_", h_inflateBackInit_);
    add(m, "inflateBack", h_inflateBack);
}

}  // namespace boxarm
