// The blocks runtime (libsystem_blocks): copying stack blocks to the heap,
// reference counting, __block variables. Layouts and flags follow Apple's
// libclosure; copy/dispose helpers are guest code. Block isa pointers are
// the Objective-C runtime's block classes (objc.cpp).
#include <cstdint>
#include <cstdlib>
#include <cstring>

#include "log.h"
#include "thunks/thunks.h"

namespace boxarm {

namespace {

template <typename T = void>
T* gp(uint64_t v) {
    return reinterpret_cast<T*>(v);
}
uint64_t hp(const void* p) { return reinterpret_cast<uint64_t>(p); }

constexpr int32_t kRefcountMask = 0xfffe;
constexpr int32_t kNeedsFree = 1 << 24;
constexpr int32_t kHasCopyDispose = 1 << 25;
constexpr int32_t kIsGlobal = 1 << 28;
constexpr int32_t kByrefLayoutExtended = 1 << 28;

struct Block {
    uint64_t isa;
    int32_t flags;
    int32_t reserved;
    uint64_t invoke;
    uint64_t descriptor;
};
struct Descriptor {
    uint64_t reserved, size;
    uint64_t copy, dispose;  // if kHasCopyDispose
};
struct Byref {
    uint64_t isa;
    uint64_t forwarding;
    int32_t flags;
    uint32_t size;
    uint64_t keep, destroy;  // if kHasCopyDispose
    uint64_t layout;         // if kByrefLayoutExtended (after keep/destroy when present)
};

void latching_incr(int32_t* flags) {
    int32_t old = __atomic_load_n(flags, __ATOMIC_RELAXED);
    for (;;) {
        if ((old & kRefcountMask) == kRefcountMask) return;  // pinned
        if (__atomic_compare_exchange_n(flags, &old, old + 2, true, __ATOMIC_ACQ_REL, __ATOMIC_RELAXED)) return;
    }
}

// True when the count reached zero.
bool latching_decr(int32_t* flags) {
    int32_t old = __atomic_load_n(flags, __ATOMIC_RELAXED);
    for (;;) {
        if ((old & kRefcountMask) == kRefcountMask) return false;  // pinned
        if ((old & kRefcountMask) == 0) return false;               // underflow: ignore
        const int32_t nv = old - 2;
        if (__atomic_compare_exchange_n(flags, &old, nv, true, __ATOMIC_ACQ_REL, __ATOMIC_RELAXED))
            return (nv & kRefcountMask) == 0;
    }
}

uint64_t byref_copy(uint64_t arg) {
    auto* src = gp<Byref>(arg);
    auto* fwd = gp<Byref>(src->forwarding);
    if ((fwd->flags & kRefcountMask) == 0) {  // still on the stack
        auto* copy = static_cast<Byref*>(std::malloc(src->size));
        if (!copy) fatal("out of memory copying a __block variable");
        copy->isa = 0;
        copy->flags = src->flags | kNeedsFree | 4;  // one for the caller, one for the stack
        copy->forwarding = hp(copy);
        src->forwarding = hp(copy);
        copy->size = src->size;
        if (src->flags & kHasCopyDispose) {
            copy->keep = src->keep;
            copy->destroy = src->destroy;
            if (src->flags & kByrefLayoutExtended) copy->layout = src->layout;
            call_guest(src->keep, {hp(copy), hp(src)});
        } else {
            const size_t head = 24;  // isa, forwarding, flags, size
            std::memmove(reinterpret_cast<uint8_t*>(copy) + head, reinterpret_cast<uint8_t*>(src) + head,
                         src->size - head);
        }
        return hp(copy);
    }
    if (fwd->flags & kNeedsFree) latching_incr(&fwd->flags);
    return hp(fwd);
}

void byref_release(uint64_t arg) {
    auto* b = gp<Byref>(gp<Byref>(arg)->forwarding);
    if (!(b->flags & kNeedsFree)) return;  // stack
    if (latching_decr(&b->flags)) {
        if (b->flags & kHasCopyDispose) call_guest(b->destroy, {hp(b)});
        std::free(b);
    }
}

void h_block_copy(CallCtx& c) { c.ret(block_copy(c.arg(0))); }
void h_block_release(CallCtx& c) {
    block_release(c.arg(0));
    c.ret(0);
}

// _Block_object_assign(dest, object, flags)
void h_block_object_assign(CallCtx& c) {
    auto* dest = gp<uint64_t>(c.arg(0));
    const uint64_t obj = c.arg(1);
    const int flags = int(c.arg(2));
    switch (flags & 0x9f) {
    case 7: *dest = block_copy(obj); break;                // BLOCK_FIELD_IS_BLOCK
    case 8: case 8 | 16: *dest = byref_copy(obj); break;  // BLOCK_FIELD_IS_BYREF (weak)
    default: *dest = obj; break;  // objects (no Objective-C runtime: nothing to retain), caller-side copies
    }
    c.ret(0);
}

// _Block_object_dispose(object, flags)
void h_block_object_dispose(CallCtx& c) {
    const uint64_t obj = c.arg(0);
    switch (int(c.arg(1)) & 0x9f) {
    case 7: block_release(obj); break;
    case 8: case 8 | 16: byref_release(obj); break;
    default: break;
    }
    c.ret(0);
}

void add(ThunkManager& m, const char* name, ThunkHandler h) {
    ThunkDef d;
    d.name = name;
    d.handler = h;
    m.add(std::move(d));
}

}  // namespace

uint64_t block_copy(uint64_t arg) {
    if (!arg) return 0;
    auto* b = gp<Block>(arg);
    if (b->flags & kNeedsFree) {  // already on the heap
        latching_incr(&b->flags);
        return arg;
    }
    if (b->flags & kIsGlobal) return arg;
    const auto* d = gp<Descriptor>(b->descriptor);
    auto* copy = static_cast<Block*>(std::malloc(d->size));
    if (!copy) fatal("out of memory copying a block");
    std::memcpy(copy, b, d->size);
    copy->flags &= ~(kRefcountMask | 1);
    copy->flags |= kNeedsFree | 2;
    if (void* isa = objc_block_class(1)) copy->isa = hp(isa);  // __NSMallocBlock__
    if (b->flags & kHasCopyDispose) call_guest(d->copy, {hp(copy), arg});
    return hp(copy);
}

void block_release(uint64_t arg) {
    if (!arg) return;
    auto* b = gp<Block>(arg);
    if (!(b->flags & kNeedsFree)) return;  // global or stack
    if (latching_decr(&b->flags)) {
        const auto* d = gp<Descriptor>(b->descriptor);
        if (b->flags & kHasCopyDispose) call_guest(d->dispose, {arg});
        std::free(b);
    }
}

void register_blocks(ThunkManager& m) {
    add(m, "_Block_copy", h_block_copy);
    add(m, "_Block_release", h_block_release);
    add(m, "_Block_object_assign", h_block_object_assign);
    add(m, "_Block_object_dispose", h_block_object_dispose);
    // The class objects blocks point at are the Objective-C runtime's block
    // classes, so blocks can be messaged (-copy, -retain, -release...).
    m.add_data({"_NSConcreteStackBlock", 0, nullptr, [] { return objc_block_class(0); }});
    m.add_data({"_NSConcreteMallocBlock", 0, nullptr, [] { return objc_block_class(1); }});
    m.add_data({"_NSConcreteGlobalBlock", 0, nullptr, [] { return objc_block_class(2); }});
    m.add_data({"_NSConcreteAutoBlock", 0, nullptr, [] { return objc_block_class(3); }});
    m.add_data({"_NSConcreteFinalizingBlock", 0, nullptr, [] { return objc_block_class(4); }});
    m.add_data({"_NSConcreteWeakBlockVariable", 0, nullptr, [] { return objc_block_class(5); }});
}

}  // namespace boxarm
