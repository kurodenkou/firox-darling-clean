// A native Objective-C runtime (libobjc.A.dylib) for guest code.
//
// The guest's compiled metadata (class_t, class_ro_t, method/ivar/property/
// protocol lists, categories, selector references) is read in place: memory
// is identity-mapped, so the runtime walks the arm64 image's own structures.
// What libobjc keeps per class (method tables, caches, flags) lives in a
// host-side Cls, reached through the class_t's cache word, which only
// objc_msgSend ever reads on Darwin.
//
// Native classes (NSObject, the block classes, constant strings, Protocol)
// are class_t objects the runtime allocates; their methods are thunk stubs,
// so guest classes can subclass them, guest categories can extend them and
// native code reaches guest overrides through call_guest.
//
// objc_msgSend looks the method up and jumps to it: the stub's handler sets
// the guest PC to the IMP and leaves every argument register (x0-x7, v0-v7,
// x8, the stack) as the caller left them, so any signature works.
#include <sys/mman.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <cinttypes>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <mutex>
#include <shared_mutex>
#include <string>
#include <string_view>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "cpu/cpu.h"
#include "darwin/process.h"
#include "log.h"
#include "thunks/thunks.h"

namespace boxarm {

namespace {

template <typename T = void>
T* gp(uint64_t v) {
    return reinterpret_cast<T*>(v);
}
uint64_t hp(const void* p) { return reinterpret_cast<uint64_t>(p); }

// --- Darwin arm64 metadata layouts (objc4's objc-runtime-new.h) ----------------------

constexpr uint64_t kFastDataMask = 0x00007ffffffffff8ULL;
constexpr uint32_t RO_META = 1 << 0;
constexpr uint32_t RO_ROOT = 1 << 1;
constexpr uint32_t RO_HAS_CXX_STRUCTORS = 1 << 2;
constexpr uint32_t RO_HAS_CXX_DTOR_ONLY = 1 << 8;
constexpr uint32_t kSmallMethodList = 0x80000000;
constexpr uint32_t kDirectSelectors = 0x40000000;
constexpr uint32_t kEntsizeMask = 0x0000fffc;

struct class_t {
    uint64_t isa, superclass, cache, vtable, bits;
};
struct class_ro_t {
    uint32_t flags, instanceStart, instanceSize, reserved;
    uint64_t ivarLayout, name, baseMethods, baseProtocols, ivars, weakIvarLayout, baseProperties;
};
struct list_header {
    uint32_t entsize_and_flags, count;
};
struct ivar_t {
    uint64_t offset;  // int32_t*
    uint64_t name, type;
    uint32_t alignment_raw, size;
};
struct property_t {
    uint64_t name, attributes;
};
struct protocol_t {
    uint64_t isa, name, protocols, instanceMethods, classMethods, optionalInstanceMethods,
        optionalClassMethods, instanceProperties;
    uint32_t size, flags;
};
struct category_t {
    uint64_t name, cls, instanceMethods, classMethods, protocols, instanceProperties;
};
struct objc_super {
    uint64_t receiver, cls;
};
// What a guest Method handle points at: method_t's big layout.
struct Method {
    uint64_t name, types, imp;
};
// CFConstantString / our heap strings.
struct StringObj {
    uint64_t isa, info, ptr;
    int64_t length;
};
constexpr uint64_t kStringUnicode = 0x10;  // __kCFIsUnicode: ptr holds UTF-16

constexpr uint64_t kMagic = 0x626f7861726d436cULL;  // "boxarmCl"

enum class Kind { normal, statik, block };  // statik: instances are never allocated or freed

struct Cls {
    uint64_t magic = kMagic;
    class_t* self = nullptr;
    Cls* super = nullptr;
    Cls* meta = nullptr;     // classes: their metaclass
    Cls* nonmeta = nullptr;  // metaclasses: their class
    bool is_meta = false;
    bool registered = false;     // findable by name
    bool cxx_ctor = false, cxx_dtor = false;
    Kind kind = Kind::normal;
    const char* name = "";
    uint32_t instance_size = 8;
    uint64_t load_imp = 0;  // metaclasses: +load from the base method list
    std::unordered_map<uint64_t, Method*> methods;  // own methods, SEL -> method
    std::vector<uint64_t> protocols;                // protocol_t*
    std::vector<uint64_t> ivars;                    // ivar_t*
    std::vector<uint64_t> properties;               // property_t*
    std::unordered_map<uint64_t, uint64_t> cache;   // SEL -> IMP, inherited ones included
    std::atomic<int> custom_rr{-1};                 // overrides retain/release/autorelease
    std::atomic<int> init_state{0};                 // classes: 0 none, 1 running, 2 done
    std::thread::id init_owner;
};

// --- runtime state ---------------------------------------------------------------------

ThunkManager* g_tm = nullptr;
std::shared_mutex g_lock;  // classes, methods, caches
std::unordered_map<std::string_view, Cls*> g_classes;  // registered, by name
std::vector<Cls*> g_all;                                // every Cls
uint64_t g_empty_cache[4];

std::mutex g_sel_mu;
std::unordered_map<std::string_view, uint64_t> g_sels;

std::mutex g_proto_mu;
std::unordered_map<std::string_view, uint64_t> g_protocols;  // canonical protocol_t*

std::deque<ThunkDef> g_defs;  // thunk definitions of native methods and block IMPs
std::mutex g_defs_mu;

std::vector<std::pair<uint64_t, uint64_t>> g_ro_ranges;  // read-only image segments
std::vector<std::pair<uint64_t, int>> g_ro_prots;

Cls *g_NSObject, *g_NSBlock, *g_StackBlock, *g_MallocBlock, *g_GlobalBlock, *g_OtherBlock[3];
Cls *g_NSString, *g_ConstString, *g_HeapString, *g_Protocol;

uint64_t g_uncaught_handler = 0, g_mutation_handler = 0;

// Selectors the runtime sends.
uint64_t S_alloc, S_allocWithZone, S_init, S_new, S_dealloc, S_retain, S_release, S_autorelease,
    S_initialize, S_load, S_copy, S_copyWithZone, S_mutableCopy, S_mutableCopyWithZone, S_class,
    S_isKindOfClass, S_respondsToSelector, S_resolveInstanceMethod, S_resolveClassMethod,
    S_forwardingTarget, S_doesNotRecognize, S_description, S_cxx_construct, S_cxx_destruct, S_reason,
    S_name, S_UTF8String, S_retainWeakReference;

// Native IMPs the fast paths compare against.
uint64_t I_alloc, I_allocWithZone, I_retain, I_release, I_autorelease, I_dealloc, I_initialize, I_new,
    I_resolveInstance, I_resolveClass, I_forwardingTarget;

// --- helpers -----------------------------------------------------------------------------

void poke(uint64_t addr, uint64_t v) {
    for (size_t i = 0; i < g_ro_ranges.size(); i++) {
        auto [lo, hi] = g_ro_ranges[i];
        if (addr >= lo && addr + 8 <= hi) {
            const long page = sysconf(_SC_PAGESIZE);
            void* pg = reinterpret_cast<void*>(addr & ~uint64_t(page - 1));
            ::mprotect(pg, page, PROT_READ | PROT_WRITE);
            __atomic_store_n(gp<uint64_t>(addr), v, __ATOMIC_RELEASE);
            ::mprotect(pg, page, g_ro_prots[i].second);
            return;
        }
    }
    __atomic_store_n(gp<uint64_t>(addr), v, __ATOMIC_RELEASE);
}

uint64_t sel_register(const char* s, bool copy) {
    std::lock_guard<std::mutex> l(g_sel_mu);
    if (auto it = g_sels.find(s); it != g_sels.end()) return it->second;
    const char* stored = copy ? strdup(s) : s;
    g_sels.emplace(std::string_view(stored), hp(stored));
    return hp(stored);
}

bool is_tagged(uint64_t obj) { return int64_t(obj) < 0; }

Cls* known(uint64_t c) {
    const uint64_t w = __atomic_load_n(&gp<class_t>(c)->cache, __ATOMIC_ACQUIRE);
    if (w && w != hp(g_empty_cache)) {
        Cls* k = gp<Cls>(w);
        if (k->magic == kMagic && k->self == gp<class_t>(c)) return k;
    }
    return nullptr;
}

Cls* realize_locked(uint64_t c);

Cls* cls_of(uint64_t c) {
    if (!c) return nullptr;
    if (Cls* k = known(c)) return k;
    std::unique_lock<std::shared_mutex> l(g_lock);
    return realize_locked(c);
}

Cls* class_of(uint64_t obj) {
    if (is_tagged(obj)) fatal("Objective-C tagged pointer %#" PRIx64 " (not supported)", obj);
    return cls_of(*gp<uint64_t>(obj));
}

Cls* nonmeta(Cls* k) { return k->is_meta ? k->nonmeta : k; }

bool inherits(Cls* k, Cls* base) {
    for (; k; k = k->super)
        if (k == base) return true;
    return false;
}

// --- methods and lookup --------------------------------------------------------------

Method* new_method(uint64_t sel, uint64_t types, uint64_t imp) { return new Method{sel, types, imp}; }

// Adds a method_list_t; later entries (categories) replace earlier ones.
void add_method_list(Cls* k, uint64_t list, bool is_base) {
    if (!list) return;
    const auto* h = gp<list_header>(list);
    const bool small = h->entsize_and_flags & kSmallMethodList;
    const uint32_t entsize = h->entsize_and_flags & kEntsizeMask;
    for (uint32_t i = 0; i < h->count; i++) {
        const uint64_t e = list + sizeof(list_header) + uint64_t(i) * entsize;
        uint64_t name, types, imp;
        if (small) {
            const auto* off = gp<int32_t>(e);
            const uint64_t name_at = e + off[0];
            name = (h->entsize_and_flags & kDirectSelectors) ? name_at : *gp<uint64_t>(name_at);
            types = e + 4 + off[1];
            imp = off[2] ? e + 8 + off[2] : 0;
        } else {
            const auto* m = gp<Method>(e);
            name = m->name, types = m->types, imp = m->imp;
        }
        const uint64_t sel = sel_register(gp<const char>(name), false);
        k->methods[sel] = new_method(sel, types, imp);
        if (is_base && k->is_meta && sel == S_load) k->load_imp = imp;
    }
}

void flush_caches_locked() {
    for (Cls* k : g_all) {
        k->cache.clear();
        k->custom_rr = -1;
    }
}

Method* find_method_locked(Cls* k, uint64_t sel) {
    for (; k; k = k->super)
        if (auto it = k->methods.find(sel); it != k->methods.end()) return it->second;
    return nullptr;
}

uint64_t lookup_imp(Cls* k, uint64_t sel) {
    {
        std::shared_lock<std::shared_mutex> l(g_lock);
        if (auto it = k->cache.find(sel); it != k->cache.end()) return it->second;
    }
    std::unique_lock<std::shared_mutex> l(g_lock);
    Method* m = find_method_locked(k, sel);
    if (!m || !m->imp) return 0;
    k->cache[sel] = m->imp;
    return m->imp;
}

bool has_custom_rr(Cls* k) {
    int v = k->custom_rr.load(std::memory_order_relaxed);
    if (v < 0) {
        v = lookup_imp(k, S_retain) != I_retain || lookup_imp(k, S_release) != I_release ||
            lookup_imp(k, S_autorelease) != I_autorelease;
        k->custom_rr = v;
    }
    return v;
}

// --- realization ---------------------------------------------------------------------

void read_protocols(std::vector<uint64_t>& out, uint64_t list) {
    if (!list) return;
    const uint64_t n = *gp<uint64_t>(list);
    for (uint64_t i = 0; i < n; i++) out.push_back(gp<uint64_t>(list + 8)[i]);
}

void read_list(std::vector<uint64_t>& out, uint64_t list) {  // ivar / property lists
    if (!list) return;
    const auto* h = gp<list_header>(list);
    const uint32_t entsize = h->entsize_and_flags & ~3u;
    for (uint32_t i = 0; i < h->count; i++) out.push_back(list + sizeof(list_header) + uint64_t(i) * entsize);
}

Cls* realize_locked(uint64_t c) {
    if (!c) return nullptr;
    if (Cls* k = known(c)) return k;
    auto* ct = gp<class_t>(c);
    const auto* ro = gp<class_ro_t>(ct->bits & kFastDataMask);
    if (!ro) fatal("Objective-C class %#" PRIx64 " has no class_ro_t", c);
    if (ct->bits & 3) BOXARM_INFO("Swift class %s: treated as a plain Objective-C class", gp<const char>(ro->name));
    Cls* k = new Cls;
    k->self = ct;
    k->is_meta = ro->flags & RO_META;
    k->name = gp<const char>(ro->name);
    k->instance_size = ro->instanceSize;
    k->cxx_ctor = (ro->flags & RO_HAS_CXX_STRUCTORS) && !(ro->flags & RO_HAS_CXX_DTOR_ONLY);
    k->cxx_dtor = ro->flags & RO_HAS_CXX_STRUCTORS;
    poke(hp(&ct->cache), hp(k));  // before recursing: root metaclasses point back at themselves
    g_all.push_back(k);

    // A root class has no superclass; a root metaclass inherits from its root class.
    k->super = (!k->is_meta && (ro->flags & RO_ROOT)) ? nullptr : realize_locked(ct->superclass);
    if (!k->is_meta) {
        k->meta = realize_locked(ct->isa);
        if (k->meta) k->meta->nonmeta = k;
    }
    if (k->super) k->kind = k->super->kind;

    // Non-fragile ivars: slide them if the superclass grew past what the
    // compiler assumed.
    read_list(k->ivars, ro->ivars);
    if (k->super && !k->is_meta && ro->instanceStart < k->super->instance_size) {
        uint32_t align = 8;
        for (uint64_t iv : k->ivars) {
            const uint32_t a = gp<ivar_t>(iv)->alignment_raw == ~0u ? 8 : 1u << gp<ivar_t>(iv)->alignment_raw;
            align = std::max(align, a);
        }
        const uint32_t diff = (k->super->instance_size - ro->instanceStart + align - 1) & ~(align - 1);
        for (uint64_t iv : k->ivars)
            if (auto* off = gp<int32_t>(gp<ivar_t>(iv)->offset)) *off += int32_t(diff);
        k->instance_size += diff;
    }
    add_method_list(k, ro->baseMethods, true);
    read_protocols(k->protocols, ro->baseProtocols);
    read_list(k->properties, ro->baseProperties);
    if (!k->is_meta && !g_classes.count(k->name)) {
        g_classes[k->name] = k;
        k->registered = true;
    }
    return k;
}

// Native class pair. `size` 0 = the superclass's.
Cls* make_class_locked(const char* name, Cls* super, uint32_t size, Kind kind, bool reg = true) {
    auto* ct = new class_t{};
    auto* mt = new class_t{};
    Cls* k = new Cls;
    Cls* m = new Cls;
    k->self = ct, m->self = mt;
    k->name = m->name = name;
    m->is_meta = true;
    k->meta = m, m->nonmeta = k;
    k->super = super;
    m->super = super ? super->meta : k;  // the root metaclass inherits from the root class
    k->instance_size = size ? size : (super ? super->instance_size : 8);
    m->instance_size = 40;
    k->kind = kind;
    ct->isa = hp(mt);
    ct->superclass = super ? hp(super->self) : 0;
    Cls* root = k;
    while (root->super) root = root->super;
    mt->isa = hp(root->meta->self);
    mt->superclass = hp(m->super->self);
    ct->cache = hp(k), mt->cache = hp(m);
    g_all.push_back(k), g_all.push_back(m);
    if (reg) {
        g_classes[k->name] = k;
        k->registered = true;
    }
    return k;
}

// --- protocols -------------------------------------------------------------------------

uint64_t canonical_protocol(uint64_t p) {
    if (!p) return 0;
    std::lock_guard<std::mutex> l(g_proto_mu);
    auto [it, fresh] = g_protocols.emplace(gp<const char>(gp<protocol_t>(p)->name), p);
    if (fresh) poke(hp(&gp<protocol_t>(p)->isa), hp(g_Protocol->self));
    return it->second;
}

bool protocol_conforms(uint64_t p, uint64_t target) {
    p = canonical_protocol(p);
    if (!p) return false;
    if (p == target) return true;
    if (const uint64_t list = gp<protocol_t>(p)->protocols) {
        const uint64_t n = *gp<uint64_t>(list);
        for (uint64_t i = 0; i < n; i++)
            if (protocol_conforms(gp<uint64_t>(list + 8)[i], target)) return true;
    }
    return false;
}

bool class_conforms(Cls* k, uint64_t proto) {
    proto = canonical_protocol(proto);
    if (!proto) return false;
    std::vector<uint64_t> list;
    for (; k; k = k->super) {
        {
            std::shared_lock<std::shared_mutex> l(g_lock);
            list = k->protocols;
        }
        for (uint64_t p : list)
            if (protocol_conforms(p, proto)) return true;
    }
    return false;
}

// --- messaging ---------------------------------------------------------------------------

uint64_t resolve_send(uint64_t& self, Cls* k, uint64_t sel);

void ensure_initialized(Cls* k) {
    Cls* cls = nonmeta(k);
    if (!cls || cls->init_state.load(std::memory_order_acquire) == 2) return;
    if (cls->super) ensure_initialized(cls->super);
    static std::recursive_mutex mu;
    std::lock_guard<std::recursive_mutex> l(mu);
    if (cls->init_state == 2) return;
    if (cls->init_state == 1) return;  // this thread is inside its +initialize
    cls->init_state = 1;
    cls->init_owner = std::this_thread::get_id();
    const uint64_t imp = lookup_imp(cls->meta, S_initialize);
    if (imp && imp != I_initialize) call_guest(imp, {hp(cls->self), S_initialize});
    cls->init_state.store(2, std::memory_order_release);
}

[[noreturn]] void unrecognized(uint64_t self, Cls* k, uint64_t sel) {
    std::fflush(stdout);
    std::fprintf(stderr, "*** %c[%s %s]: unrecognized selector sent to %s %#" PRIx64 "\n", k->is_meta ? '+' : '-',
                 nonmeta(k)->name, gp<const char>(sel), k->is_meta ? "class" : "instance", self);
    std::fprintf(stderr, "*** Terminating app due to uncaught exception 'NSInvalidArgumentException'\n");
    std::abort();
}

// The IMP `self` gets for `sel`, after +initialize, dynamic method
// resolution and fast forwarding (which may replace `self`).
uint64_t resolve_send(uint64_t& self, Cls* k, uint64_t sel) {
    for (int hops = 0; hops < 16; hops++) {
        ensure_initialized(k);
        if (uint64_t imp = lookup_imp(k, sel)) return imp;
        // +resolveInstanceMethod: / +resolveClassMethod:
        Cls* cls = nonmeta(k);
        const uint64_t rsel = k->is_meta ? S_resolveClassMethod : S_resolveInstanceMethod;
        const uint64_t rimp = lookup_imp(cls->meta, rsel);
        if (rimp && rimp != I_resolveInstance && rimp != I_resolveClass) {
            call_guest(rimp, {hp(cls->self), rsel, sel});
            if (uint64_t imp = lookup_imp(k, sel)) return imp;
        }
        // -forwardingTargetForSelector:
        const uint64_t fimp = lookup_imp(k, S_forwardingTarget);
        if (fimp && fimp != I_forwardingTarget) {
            const uint64_t target = call_guest(fimp, {self, S_forwardingTarget, sel});
            if (target && target != self) {
                self = target;
                k = class_of(target);
                continue;
            }
        }
        if (uint64_t dimp = lookup_imp(k, S_doesNotRecognize)) call_guest(dimp, {self, S_doesNotRecognize, sel});
        unrecognized(self, k, sel);
    }
    fatal("forwarding loop sending %s", gp<const char>(sel));
}

uint64_t send(uint64_t obj, uint64_t sel, uint64_t a = 0, uint64_t b = 0, uint64_t c = 0) {
    if (!obj) return 0;
    const uint64_t imp = resolve_send(obj, class_of(obj), sel);
    return call_guest(imp, {obj, sel, a, b, c});
}

void nil_return(Cpu& cpu) {
    cpu.set_reg(0, 0);
    cpu.set_reg(1, 0);
    for (int i = 0; i < 4; i++) cpu.set_vec(i, {0, 0});
}

void h_msgSend(CallCtx& c) {
    uint64_t self = c.arg(0);
    if (!self) return nil_return(c.cpu);
    const uint64_t imp = resolve_send(self, class_of(self), c.arg(1));
    c.cpu.set_reg(0, self);
    c.cpu.set_pc(imp);
}

void super_send(CallCtx& c, bool super2) {
    const auto* s = gp<objc_super>(c.arg(0));
    if (!s->receiver) return nil_return(c.cpu);
    Cls* start = cls_of(s->cls);
    if (super2) start = start->super;
    uint64_t self = s->receiver;
    const uint64_t imp = start ? resolve_send(self, start, c.arg(1)) : 0;
    if (!imp) unrecognized(self, class_of(self), c.arg(1));
    c.cpu.set_reg(0, self);
    c.cpu.set_pc(imp);
}

void h_msgSendSuper(CallCtx& c) { super_send(c, false); }
void h_msgSendSuper2(CallCtx& c) { super_send(c, true); }

void h_msgForward(CallCtx& c) {  // _objc_msgForward: the IMP of "no IMP"
    uint64_t self = c.arg(0);
    Cls* k = class_of(self);
    const uint64_t fimp = lookup_imp(k, S_forwardingTarget);
    if (fimp && fimp != I_forwardingTarget) {
        const uint64_t target = call_guest(fimp, {self, S_forwardingTarget, c.arg(1)});
        if (target && target != self) {
            c.cpu.set_reg(0, target);
            c.cpu.set_pc(resolve_send(self = target, class_of(target), c.arg(1)));
            return;
        }
    }
    unrecognized(self, k, c.arg(1));
}

// --- objects, reference counts ------------------------------------------------------------

struct Side {
    uint64_t extra = 0;  // retain count - 1
    bool deallocating = false, weak = false, assoc = false;
};
struct Shard {
    std::mutex mu;
    std::unordered_map<uint64_t, Side> map;
};
Shard g_sides[64];
Shard& shard(uint64_t o) { return g_sides[(o >> 4) & 63]; }

void side_retain(uint64_t o) {
    Shard& s = shard(o);
    std::lock_guard<std::mutex> l(s.mu);
    s.map[o].extra++;
}

// True when the object must be deallocated now.
bool side_release(uint64_t o) {
    Shard& s = shard(o);
    std::lock_guard<std::mutex> l(s.mu);
    auto it = s.map.find(o);
    if (it == s.map.end() || it->second.extra == 0) {
        Side& e = s.map[o];
        if (e.deallocating) return false;  // over-release during dealloc
        e.deallocating = true;
        return true;
    }
    Side& e = it->second;
    if (--e.extra == 0 && !e.weak && !e.assoc && !e.deallocating) s.map.erase(it);
    return false;
}

uint64_t side_count(uint64_t o) {
    Shard& s = shard(o);
    std::lock_guard<std::mutex> l(s.mu);
    auto it = s.map.find(o);
    return it == s.map.end() ? 1 : it->second.extra + 1;
}

bool side_deallocating(uint64_t o) {
    Shard& s = shard(o);
    std::lock_guard<std::mutex> l(s.mu);
    auto it = s.map.find(o);
    return it != s.map.end() && it->second.deallocating;
}

uint64_t create_instance(Cls* k, uint64_t extra) {
    const size_t size = std::max<size_t>(k->instance_size + extra, 16);
    void* p = std::calloc(1, size);
    if (!p) return 0;
    *static_cast<uint64_t*>(p) = hp(k->self);
    const uint64_t obj = hp(p);
    // .cxx_construct, root class first.
    std::vector<Cls*> chain;
    for (Cls* c = k; c; c = c->super)
        if (c->cxx_ctor) chain.push_back(c);
    for (auto it = chain.rbegin(); it != chain.rend(); ++it) {
        uint64_t imp = 0;
        {
            std::shared_lock<std::shared_mutex> l(g_lock);
            if (auto m = (*it)->methods.find(S_cxx_construct); m != (*it)->methods.end()) imp = m->second->imp;
        }
        if (imp && !call_guest(imp, {obj, S_cxx_construct})) {
            std::free(p);
            return 0;
        }
    }
    return obj;
}

void weak_clear(uint64_t obj);
void assoc_remove(uint64_t obj);

void object_dispose(uint64_t obj) {
    if (!obj) return;
    Cls* k = class_of(obj);
    // .cxx_destruct, most derived class first.
    for (Cls* c = k; c; c = c->super) {
        if (!c->cxx_dtor) continue;
        uint64_t imp = 0;
        {
            std::shared_lock<std::shared_mutex> l(g_lock);
            if (auto m = c->methods.find(S_cxx_destruct); m != c->methods.end()) imp = m->second->imp;
        }
        if (imp) call_guest(imp, {obj, S_cxx_destruct});
    }
    // Weak references are cleared while the side-table entry still says
    // "deallocating", so a racing objc_loadWeakRetained cannot revive the
    // object; the entry goes last.
    Shard& s = shard(obj);
    Side side;
    {
        std::lock_guard<std::mutex> l(s.mu);
        if (auto it = s.map.find(obj); it != s.map.end()) side = it->second;
    }
    if (side.assoc) assoc_remove(obj);
    if (side.weak) weak_clear(obj);
    {
        std::lock_guard<std::mutex> l(s.mu);
        s.map.erase(obj);
    }
    std::free(gp(obj));
}

void dealloc(uint64_t obj) {
    const uint64_t imp = lookup_imp(class_of(obj), S_dealloc);
    if (imp == I_dealloc) return object_dispose(obj);
    call_guest(imp, {obj, S_dealloc});
}

bool is_malloc_block(Cls* k) { return k == g_MallocBlock; }

thread_local std::vector<uint64_t> t_pool;

// The operations behind -retain/-release/-autorelease, minus the
// custom-override check.
uint64_t do_retain(uint64_t obj, Cls* k) {
    if (k->is_meta || k->kind == Kind::statik) return obj;
    if (k->kind == Kind::block) return is_malloc_block(k) ? block_copy(obj) : obj;
    side_retain(obj);
    return obj;
}

void do_release(uint64_t obj, Cls* k) {
    if (k->is_meta || k->kind == Kind::statik) return;
    if (k->kind == Kind::block) {
        if (is_malloc_block(k)) block_release(obj);
        return;
    }
    if (side_release(obj)) dealloc(obj);
}

uint64_t do_autorelease(uint64_t obj, Cls* k) {
    if (k->is_meta || k->kind == Kind::statik) return obj;
    if (k->kind == Kind::block && !is_malloc_block(k)) return obj;
    t_pool.push_back(obj);
    return obj;
}

uint64_t rt_retain(uint64_t obj) {
    if (!obj || is_tagged(obj)) return obj;
    Cls* k = class_of(obj);
    if (has_custom_rr(k)) return send(obj, S_retain);
    return do_retain(obj, k);
}

void rt_release(uint64_t obj) {
    if (!obj || is_tagged(obj)) return;
    Cls* k = class_of(obj);
    if (has_custom_rr(k)) {
        send(obj, S_release);
        return;
    }
    do_release(obj, k);
}

uint64_t rt_autorelease(uint64_t obj) {
    if (!obj || is_tagged(obj)) return obj;
    Cls* k = class_of(obj);
    if (has_custom_rr(k)) return send(obj, S_autorelease);
    return do_autorelease(obj, k);
}

uint64_t pool_push() {
    t_pool.push_back(0);
    return t_pool.size();  // opaque token: 1 + the boundary's index
}

void pool_pop(uint64_t token) {
    if (!token || token > t_pool.size()) return;
    while (t_pool.size() >= token) {
        const uint64_t obj = t_pool.back();
        t_pool.pop_back();
        if (obj) rt_release(obj);  // may autorelease more: they land above and are popped too
    }
}

// Return-value handoff: a callee's objc_autoreleaseReturnValue skips the pool
// when its caller is about to objc_retainAutoreleasedReturnValue the result
// (the caller marks the call with `mov x29, x29`).
thread_local uint64_t t_handoff = 0;
constexpr uint32_t kHandoffMarker = 0xaa1d03fd;

uint64_t autorelease_return(Cpu& cpu, uint64_t obj) {
    const uint64_t ra = cpu.reg(30);
    if (obj && ra && *gp<uint32_t>(ra) == kHandoffMarker) {
        t_handoff = obj;
        return obj;
    }
    return rt_autorelease(obj);
}

uint64_t retain_autoreleased(uint64_t obj) {
    if (obj && t_handoff == obj) {
        t_handoff = 0;
        return obj;
    }
    t_handoff = 0;
    return rt_retain(obj);
}

// --- weak references -------------------------------------------------------------------

std::mutex g_weak_mu;
std::unordered_map<uint64_t, std::vector<uint64_t*>> g_weak;

bool refcounted(uint64_t obj, Cls** out = nullptr) {
    Cls* k = class_of(obj);
    if (out) *out = k;
    return !k->is_meta && k->kind == Kind::normal;
}

void weak_unregister_locked(uint64_t old, uint64_t* loc) {
    auto it = g_weak.find(old);
    if (it == g_weak.end()) return;
    auto& v = it->second;
    v.erase(std::remove(v.begin(), v.end(), loc), v.end());
    if (v.empty()) g_weak.erase(it);
}

uint64_t store_weak(uint64_t* loc, uint64_t obj) {
    std::lock_guard<std::mutex> l(g_weak_mu);
    if (const uint64_t old = *loc) weak_unregister_locked(old, loc);
    if (obj && !is_tagged(obj) && refcounted(obj)) {
        Shard& s = shard(obj);
        std::lock_guard<std::mutex> sl(s.mu);
        auto it = s.map.find(obj);
        if (it != s.map.end() && it->second.deallocating) {
            obj = 0;
        } else {
            s.map[obj].weak = true;
            g_weak[obj].push_back(loc);
        }
    }
    *loc = obj;
    return obj;
}

uint64_t load_weak_retained(uint64_t* loc) {
    uint64_t obj;
    Cls* k = nullptr;
    {
        std::lock_guard<std::mutex> l(g_weak_mu);
        obj = *loc;
        if (!obj || is_tagged(obj) || !refcounted(obj, &k)) return obj;
        if (!has_custom_rr(k)) {
            Shard& s = shard(obj);
            std::lock_guard<std::mutex> sl(s.mu);
            Side& e = s.map[obj];
            if (e.deallocating) return 0;
            e.extra++;
            return obj;
        }
        if (side_deallocating(obj)) return 0;
    }
    return send(obj, S_retain);
}

void weak_clear(uint64_t obj) {
    std::lock_guard<std::mutex> l(g_weak_mu);
    auto it = g_weak.find(obj);
    if (it == g_weak.end()) return;
    for (uint64_t* loc : it->second)
        if (*loc == obj) *loc = 0;
    g_weak.erase(it);
}

// --- associated objects --------------------------------------------------------------

struct Assoc {
    uint64_t value;
    uint64_t policy;
};
std::mutex g_assoc_mu;
std::unordered_map<uint64_t, std::unordered_map<uint64_t, Assoc>> g_assoc;

bool policy_retains(uint64_t p) { return (p & 3) == 1 || (p & 3) == 3; }

void set_associated(uint64_t obj, uint64_t key, uint64_t value, uint64_t policy) {
    if (value) {
        if ((policy & 3) == 3)
            value = send(value, S_copy);
        else if ((policy & 3) == 1)
            value = rt_retain(value);
    }
    Assoc old{0, 0};
    {
        std::lock_guard<std::mutex> l(g_assoc_mu);
        auto& m = g_assoc[obj];
        if (auto it = m.find(key); it != m.end()) {
            old = it->second;
            m.erase(it);
        }
        if (value) m[key] = {value, policy};
    }
    if (value) {
        Shard& s = shard(obj);
        std::lock_guard<std::mutex> l(s.mu);
        s.map[obj].assoc = true;
    }
    if (old.value && policy_retains(old.policy)) rt_release(old.value);
}

uint64_t get_associated(uint64_t obj, uint64_t key) {
    Assoc a{0, 0};
    {
        std::lock_guard<std::mutex> l(g_assoc_mu);
        auto it = g_assoc.find(obj);
        if (it == g_assoc.end()) return 0;
        auto jt = it->second.find(key);
        if (jt == it->second.end()) return 0;
        a = jt->second;
    }
    if (a.policy & 01400) return rt_autorelease(rt_retain(a.value));  // atomic policies
    return a.value;
}

void assoc_remove(uint64_t obj) {
    std::unordered_map<uint64_t, Assoc> m;
    {
        std::lock_guard<std::mutex> l(g_assoc_mu);
        auto it = g_assoc.find(obj);
        if (it == g_assoc.end()) return;
        m = std::move(it->second);
        g_assoc.erase(it);
    }
    for (auto& [k, a] : m)
        if (policy_retains(a.policy)) rt_release(a.value);
}

// --- strings ---------------------------------------------------------------------------

bool is_string(uint64_t obj) { return obj && !is_tagged(obj) && inherits(class_of(obj), g_NSString); }

std::mutex g_utf8_mu;
std::unordered_map<uint64_t, std::string> g_utf8;  // UTF-16 constants converted once

const char* string_utf8(uint64_t obj) {
    const auto* s = gp<StringObj>(obj);
    if (!(s->info & kStringUnicode)) return gp<const char>(s->ptr);
    std::lock_guard<std::mutex> l(g_utf8_mu);
    auto [it, fresh] = g_utf8.emplace(obj, std::string());
    if (fresh) {
        const auto* u = gp<const uint16_t>(s->ptr);
        std::string& out = it->second;
        for (int64_t i = 0; i < s->length; i++) {
            uint32_t cp = u[i];
            if (cp >= 0xd800 && cp < 0xdc00 && i + 1 < s->length && u[i + 1] >= 0xdc00 && u[i + 1] < 0xe000)
                cp = 0x10000 + ((cp - 0xd800) << 10) + (u[++i] - 0xdc00);
            if (cp < 0x80) {
                out += char(cp);
            } else if (cp < 0x800) {
                out += char(0xc0 | cp >> 6), out += char(0x80 | (cp & 0x3f));
            } else if (cp < 0x10000) {
                out += char(0xe0 | cp >> 12), out += char(0x80 | ((cp >> 6) & 0x3f)), out += char(0x80 | (cp & 0x3f));
            } else {
                out += char(0xf0 | cp >> 18), out += char(0x80 | ((cp >> 12) & 0x3f));
                out += char(0x80 | ((cp >> 6) & 0x3f)), out += char(0x80 | (cp & 0x3f));
            }
        }
    }
    return it->second.c_str();
}

uint64_t make_string(const std::string& text) {  // autoreleased
    const uint64_t obj = create_instance(g_HeapString, 0);
    auto* s = gp<StringObj>(obj);
    s->info = 0x7c8;
    s->ptr = hp(strdup(text.c_str()));
    s->length = int64_t(text.size());
    return rt_autorelease(obj);
}

// --- native methods ----------------------------------------------------------------------

uint64_t self_of(CallCtx& c) { return c.arg(0); }

void m_self(CallCtx& c) { c.ret(c.arg(0)); }
void m_nil(CallCtx& c) { c.ret(0); }
void m_no(CallCtx& c) { c.ret(0); }
void m_yes(CallCtx& c) { c.ret(1); }
void m_void(CallCtx&) {}

void m_alloc(CallCtx& c) {  // +alloc, +allocWithZone:
    Cls* k = cls_of(self_of(c));
    ensure_initialized(k);
    c.ret(create_instance(k, 0));
}
void m_new(CallCtx& c) { c.ret(send(send(self_of(c), S_alloc), S_init)); }
void m_dealloc(CallCtx& c) { object_dispose(self_of(c)); }
void m_retain(CallCtx& c) { c.ret(do_retain(self_of(c), class_of(self_of(c)))); }
void m_release(CallCtx& c) { do_release(self_of(c), class_of(self_of(c))); }
void m_autorelease(CallCtx& c) { c.ret(do_autorelease(self_of(c), class_of(self_of(c)))); }
void m_retainCount(CallCtx& c) {
    Cls* k = class_of(self_of(c));
    c.ret(refcounted(self_of(c)) ? side_count(self_of(c)) : (k->kind == Kind::block ? 1 : UINT64_MAX));
}
void m_isDeallocating(CallCtx& c) { c.ret(side_deallocating(self_of(c))); }
void m_tryRetain(CallCtx& c) {
    if (side_deallocating(self_of(c))) return c.ret(0);
    side_retain(self_of(c));
    c.ret(1);
}
void m_class_i(CallCtx& c) { c.ret(hp(class_of(self_of(c))->self)); }
void m_superclass_i(CallCtx& c) {
    Cls* s = class_of(self_of(c))->super;
    c.ret(s ? hp(s->self) : 0);
}
void m_superclass_c(CallCtx& c) {
    Cls* s = cls_of(self_of(c))->super;
    c.ret(s ? hp(s->self) : 0);
}
void m_isKindOfClass(CallCtx& c) {
    Cls* target = cls_of(c.arg(2));
    c.ret(target && inherits(class_of(self_of(c)), target));
}
void m_isMemberOfClass(CallCtx& c) { c.ret(hp(class_of(self_of(c))->self) == c.arg(2)); }
void m_isSubclassOfClass(CallCtx& c) {
    Cls* target = cls_of(c.arg(2));
    c.ret(target && inherits(cls_of(self_of(c)), target));
}
void m_respondsToSelector(CallCtx& c) {
    Cls* k = class_of(self_of(c));
    ensure_initialized(k);
    c.ret(c.arg(2) && lookup_imp(k, c.arg(2)) != 0);
}
void m_instancesRespondToSelector(CallCtx& c) { c.ret(c.arg(2) && lookup_imp(cls_of(self_of(c)), c.arg(2)) != 0); }
void m_conformsToProtocol_i(CallCtx& c) { c.ret(class_conforms(nonmeta(class_of(self_of(c))), c.arg(2))); }
void m_conformsToProtocol_c(CallCtx& c) { c.ret(class_conforms(cls_of(self_of(c)), c.arg(2))); }
void m_isEqual(CallCtx& c) { c.ret(self_of(c) == c.arg(2)); }
void m_hash(CallCtx& c) { c.ret(self_of(c)); }
void m_description_i(CallCtx& c) {
    char buf[64];
    std::snprintf(buf, sizeof buf, ": %#" PRIx64 ">", self_of(c));
    c.ret(make_string(std::string("<") + class_of(self_of(c))->name + buf));
}
void m_description_c(CallCtx& c) { c.ret(make_string(cls_of(self_of(c))->name)); }
void m_debugDescription(CallCtx& c) { c.ret(send(self_of(c), S_description)); }
void m_copy(CallCtx& c) { c.ret(send(self_of(c), S_copyWithZone, 0)); }
void m_mutableCopy(CallCtx& c) { c.ret(send(self_of(c), S_mutableCopyWithZone, 0)); }
void m_performSelector(CallCtx& c) { c.ret(send(self_of(c), c.arg(2), c.arg(3), c.arg(4))); }
void m_methodForSelector(CallCtx& c) { c.ret(lookup_imp(class_of(self_of(c)), c.arg(2))); }
void m_instanceMethodForSelector(CallCtx& c) { c.ret(lookup_imp(cls_of(self_of(c)), c.arg(2))); }
void m_doesNotRecognizeSelector(CallCtx& c) { unrecognized(self_of(c), class_of(self_of(c)), c.arg(2)); }

// NSBlock
void m_block_copy(CallCtx& c) { c.ret(block_copy(self_of(c))); }

// NSString family (CFConstantString layout)
void m_str_utf8(CallCtx& c) { c.ret(hp(string_utf8(self_of(c)))); }
void m_str_length(CallCtx& c) { c.ret(uint64_t(gp<StringObj>(self_of(c))->length)); }
void m_str_char_at(CallCtx& c) {
    const auto* s = gp<StringObj>(self_of(c));
    const int64_t i = int64_t(c.arg(2));
    if (i < 0 || i >= s->length) fatal("-[NSString characterAtIndex:]: index %" PRId64 " out of bounds", i);
    c.ret((s->info & kStringUnicode) ? gp<const uint16_t>(s->ptr)[i] : gp<const uint8_t>(s->ptr)[i]);
}
void m_str_isEqual(CallCtx& c) {
    const uint64_t o = c.arg(2);
    c.ret(o == self_of(c) || (is_string(o) && std::strcmp(string_utf8(self_of(c)), string_utf8(o)) == 0));
}
void m_str_hash(CallCtx& c) {
    uint64_t h = 1469598103934665603ULL;
    for (const char* p = string_utf8(self_of(c)); *p; p++) h = (h ^ uint8_t(*p)) * 1099511628211ULL;
    c.ret(h);
}
void m_str_copy(CallCtx& c) { c.ret(rt_retain(self_of(c))); }
void m_str_dealloc(CallCtx& c) {
    std::free(gp(gp<StringObj>(self_of(c))->ptr));
    object_dispose(self_of(c));
}

struct NativeMethod {
    Cls** cls;
    bool meta;
    const char* sel;
    const char* types;
    ThunkHandler h;
    uint64_t* imp_out = nullptr;
};

uint64_t native_stub(const std::string& name, ThunkHandler h, const void* data = nullptr) {
    ThunkDef* d;
    {
        std::lock_guard<std::mutex> l(g_defs_mu);
        d = &g_defs.emplace_back();
    }
    d->name = name;
    d->handler = h;
    d->data = data;
    return g_tm->make_stub(d, name);
}

void add_native(const NativeMethod& nm) {
    Cls* k = nm.meta ? (*nm.cls)->meta : *nm.cls;
    const std::string label = std::string(nm.meta ? "+[" : "-[") + (*nm.cls)->name + " " + nm.sel + "]";
    const uint64_t imp = native_stub(label, nm.h);
    const uint64_t sel = sel_register(nm.sel, false);
    k->methods[sel] = new_method(sel, hp(nm.types), imp);
    if (nm.imp_out) *nm.imp_out = imp;
}

void init_runtime(ThunkManager& m) {
    g_tm = &m;
    struct {
        uint64_t* out;
        const char* s;
    } sels[] = {
        {&S_alloc, "alloc"}, {&S_allocWithZone, "allocWithZone:"}, {&S_init, "init"}, {&S_new, "new"},
        {&S_dealloc, "dealloc"}, {&S_retain, "retain"}, {&S_release, "release"}, {&S_autorelease, "autorelease"},
        {&S_initialize, "initialize"}, {&S_load, "load"}, {&S_copy, "copy"}, {&S_copyWithZone, "copyWithZone:"},
        {&S_mutableCopy, "mutableCopy"}, {&S_mutableCopyWithZone, "mutableCopyWithZone:"}, {&S_class, "class"},
        {&S_isKindOfClass, "isKindOfClass:"}, {&S_respondsToSelector, "respondsToSelector:"},
        {&S_resolveInstanceMethod, "resolveInstanceMethod:"}, {&S_resolveClassMethod, "resolveClassMethod:"},
        {&S_forwardingTarget, "forwardingTargetForSelector:"},
        {&S_doesNotRecognize, "doesNotRecognizeSelector:"}, {&S_description, "description"},
        {&S_cxx_construct, ".cxx_construct"}, {&S_cxx_destruct, ".cxx_destruct"}, {&S_reason, "reason"},
        {&S_name, "name"}, {&S_UTF8String, "UTF8String"}, {&S_retainWeakReference, "retainWeakReference"},
    };
    for (auto& s : sels) *s.out = sel_register(s.s, false);

    std::unique_lock<std::shared_mutex> l(g_lock);
    g_NSObject = make_class_locked("NSObject", nullptr, 8, Kind::normal);
    g_NSBlock = make_class_locked("NSBlock", g_NSObject, 32, Kind::block);
    g_StackBlock = make_class_locked("__NSStackBlock__", g_NSBlock, 0, Kind::block);
    g_MallocBlock = make_class_locked("__NSMallocBlock__", g_NSBlock, 0, Kind::block);
    g_GlobalBlock = make_class_locked("__NSGlobalBlock__", g_NSBlock, 0, Kind::block);
    g_OtherBlock[0] = make_class_locked("__NSAutoBlock__", g_NSBlock, 0, Kind::block);
    g_OtherBlock[1] = make_class_locked("__NSFinalizingBlock__", g_NSBlock, 0, Kind::block);
    g_OtherBlock[2] = make_class_locked("__NSBlockVariable__", g_NSBlock, 0, Kind::block);
    g_NSString = make_class_locked("NSString", g_NSObject, 32, Kind::normal);
    g_ConstString = make_class_locked("__NSCFConstantString", g_NSString, 0, Kind::statik);
    g_HeapString = make_class_locked("__NSCFString", g_NSString, 0, Kind::normal);
    g_Protocol = make_class_locked("Protocol", g_NSObject, 40, Kind::statik);

    const NativeMethod methods[] = {
        // NSObject, class side
        {&g_NSObject, true, "alloc", "@16@0:8", m_alloc, &I_alloc},
        {&g_NSObject, true, "allocWithZone:", "@24@0:8^v16", m_alloc, &I_allocWithZone},
        {&g_NSObject, true, "new", "@16@0:8", m_new, &I_new},
        {&g_NSObject, true, "initialize", "v16@0:8", m_void, &I_initialize},
        {&g_NSObject, true, "class", "#16@0:8", m_self},
        {&g_NSObject, true, "self", "@16@0:8", m_self},
        {&g_NSObject, true, "superclass", "#16@0:8", m_superclass_c},
        {&g_NSObject, true, "isSubclassOfClass:", "B24@0:8#16", m_isSubclassOfClass},
        {&g_NSObject, true, "instancesRespondToSelector:", "B24@0:8:16", m_instancesRespondToSelector},
        {&g_NSObject, true, "conformsToProtocol:", "B24@0:8@16", m_conformsToProtocol_c},
        {&g_NSObject, true, "instanceMethodForSelector:", "^?24@0:8:16", m_instanceMethodForSelector},
        {&g_NSObject, true, "resolveInstanceMethod:", "B24@0:8:16", m_no, &I_resolveInstance},
        {&g_NSObject, true, "resolveClassMethod:", "B24@0:8:16", m_no, &I_resolveClass},
        {&g_NSObject, true, "description", "@16@0:8", m_description_c},
        {&g_NSObject, true, "copy", "@16@0:8", m_self},
        {&g_NSObject, true, "copyWithZone:", "@24@0:8^v16", m_self},
        {&g_NSObject, true, "mutableCopyWithZone:", "@24@0:8^v16", m_self},
        // NSObject, instance side (class objects inherit these too)
        {&g_NSObject, false, "init", "@16@0:8", m_self},
        {&g_NSObject, false, "dealloc", "v16@0:8", m_dealloc, &I_dealloc},
        {&g_NSObject, false, "retain", "@16@0:8", m_retain, &I_retain},
        {&g_NSObject, false, "release", "v16@0:8", m_release, &I_release},
        {&g_NSObject, false, "autorelease", "@16@0:8", m_autorelease, &I_autorelease},
        {&g_NSObject, false, "retainCount", "Q16@0:8", m_retainCount},
        {&g_NSObject, false, "_isDeallocating", "B16@0:8", m_isDeallocating},
        {&g_NSObject, false, "_tryRetain", "B16@0:8", m_tryRetain},
        {&g_NSObject, false, "allowsWeakReference", "B16@0:8", m_yes},
        {&g_NSObject, false, "retainWeakReference", "B16@0:8", m_tryRetain},
        {&g_NSObject, false, "class", "#16@0:8", m_class_i},
        {&g_NSObject, false, "superclass", "#16@0:8", m_superclass_i},
        {&g_NSObject, false, "self", "@16@0:8", m_self},
        {&g_NSObject, false, "isKindOfClass:", "B24@0:8#16", m_isKindOfClass},
        {&g_NSObject, false, "isMemberOfClass:", "B24@0:8#16", m_isMemberOfClass},
        {&g_NSObject, false, "respondsToSelector:", "B24@0:8:16", m_respondsToSelector},
        {&g_NSObject, false, "conformsToProtocol:", "B24@0:8@16", m_conformsToProtocol_i},
        {&g_NSObject, false, "isEqual:", "B24@0:8@16", m_isEqual},
        {&g_NSObject, false, "hash", "Q16@0:8", m_hash},
        {&g_NSObject, false, "isProxy", "B16@0:8", m_no},
        {&g_NSObject, false, "zone", "^v16@0:8", m_nil},
        {&g_NSObject, false, "description", "@16@0:8", m_description_i},
        {&g_NSObject, false, "debugDescription", "@16@0:8", m_debugDescription},
        {&g_NSObject, false, "copy", "@16@0:8", m_copy},
        {&g_NSObject, false, "mutableCopy", "@16@0:8", m_mutableCopy},
        {&g_NSObject, false, "performSelector:", "@24@0:8:16", m_performSelector},
        {&g_NSObject, false, "performSelector:withObject:", "@32@0:8:16@24", m_performSelector},
        {&g_NSObject, false, "performSelector:withObject:withObject:", "@40@0:8:16@24@32", m_performSelector},
        {&g_NSObject, false, "methodForSelector:", "^?24@0:8:16", m_methodForSelector},
        {&g_NSObject, false, "forwardingTargetForSelector:", "@24@0:8:16", m_nil, &I_forwardingTarget},
        {&g_NSObject, false, "doesNotRecognizeSelector:", "v24@0:8:16", m_doesNotRecognizeSelector},
        // Blocks: -retain etc. come from NSObject's, which know block kinds.
        {&g_NSBlock, false, "copy", "@16@0:8", m_block_copy},
        {&g_NSBlock, false, "copyWithZone:", "@24@0:8^v16", m_block_copy},
        // Strings
        {&g_NSString, false, "UTF8String", "r*16@0:8", m_str_utf8},
        {&g_NSString, false, "cStringUsingEncoding:", "r*24@0:8Q16", m_str_utf8},
        {&g_NSString, false, "length", "Q16@0:8", m_str_length},
        {&g_NSString, false, "characterAtIndex:", "S24@0:8Q16", m_str_char_at},
        {&g_NSString, false, "isEqual:", "B24@0:8@16", m_str_isEqual},
        {&g_NSString, false, "isEqualToString:", "B24@0:8@16", m_str_isEqual},
        {&g_NSString, false, "hash", "Q16@0:8", m_str_hash},
        {&g_NSString, false, "description", "@16@0:8", m_self},
        {&g_NSString, false, "copy", "@16@0:8", m_str_copy},
        {&g_NSString, false, "copyWithZone:", "@24@0:8^v16", m_str_copy},
        {&g_HeapString, false, "dealloc", "v16@0:8", m_str_dealloc},
    };
    for (const auto& nm : methods) add_native(nm);
    for (Cls* k : {g_NSObject, g_NSString}) k->meta->init_state = 2, k->init_state = 2;
}

// --- image mapping ---------------------------------------------------------------------

void attach_category(uint64_t cat) {
    const auto* c = gp<category_t>(cat);
    if (!c->cls) return;  // weak-linked class that is missing
    std::unique_lock<std::shared_mutex> l(g_lock);
    Cls* k = realize_locked(c->cls);
    add_method_list(k, c->instanceMethods, false);
    add_method_list(k->meta, c->classMethods, false);
    read_protocols(k->protocols, c->protocols);
    read_list(k->properties, c->instanceProperties);
    flush_caches_locked();
}

template <typename F>
void each_pointer(const macho::LoadedImage& img, const char* sect, F f) {
    for (const auto& s : img.sections) {
        if (s.name != sect) continue;
        for (uint64_t a = s.addr; a + 8 <= s.addr + s.size; a += 8) f(a, *gp<uint64_t>(a));
    }
}

bool has_objc(const macho::LoadedImage& img) {
    for (const auto& s : img.sections)
        if (s.name.compare(0, 7, "__objc_") == 0) return true;
    return false;
}

std::unordered_set<Cls*> g_loaded;

void call_class_load(Cls* k) {
    if (!k || g_loaded.count(k)) return;
    call_class_load(k->super);
    g_loaded.insert(k);
    if (k->meta && k->meta->load_imp) call_guest(k->meta->load_imp, {hp(k->self), S_load});
}

}  // namespace

void* objc_block_class(int kind) {
    if (!g_NSObject) return nullptr;  // runtime not registered (binder tests)
    Cls* k = kind == 0 ? g_StackBlock : kind == 1 ? g_MallocBlock : kind == 2 ? g_GlobalBlock : g_OtherBlock[(kind - 3) % 3];
    return k->self;
}

uint64_t objc_pool_push() { return pool_push(); }
void objc_pool_pop(uint64_t token) { pool_pop(token); }

void objc_map_images(const macho::Program& program) {
    bool any = false;
    for (const auto& img : program.images) any |= has_objc(*img);
    if (!any) return;
    if (!g_NSObject) fatal("Objective-C image loaded but the runtime is not registered");
    for (const auto& img : program.images)
        for (const auto& seg : img->segments)
            if (!(seg.prot & PROT_WRITE)) {
                g_ro_ranges.emplace_back(seg.start, seg.start + seg.size);
                g_ro_prots.emplace_back(seg.start, seg.prot);
            }
    for (const auto& img : program.images) {
        each_pointer(*img, "__objc_selrefs", [](uint64_t slot, uint64_t s) {
            if (s) poke(slot, sel_register(gp<const char>(s), false));
        });
        each_pointer(*img, "__objc_protolist", [](uint64_t, uint64_t p) { canonical_protocol(p); });
    }
    for (const auto& img : program.images)
        each_pointer(*img, "__objc_protorefs", [](uint64_t slot, uint64_t p) { poke(slot, canonical_protocol(p)); });
    for (const auto& img : program.images)
        each_pointer(*img, "__objc_classlist", [](uint64_t, uint64_t c) { cls_of(c); });
    for (const auto& img : program.images) {
        each_pointer(*img, "__objc_catlist", [](uint64_t, uint64_t c) { attach_category(c); });
        each_pointer(*img, "__objc_catlist2", [](uint64_t, uint64_t c) { attach_category(c); });
    }
}

void objc_call_loads(const macho::LoadedImage& img) {
    if (!has_objc(img)) return;
    each_pointer(img, "__objc_nlclslist", [](uint64_t, uint64_t c) { call_class_load(cls_of(c)); });
    each_pointer(img, "__objc_nlcatlist", [](uint64_t, uint64_t cat) {
        const auto* c = gp<category_t>(cat);
        if (!c->cls || !c->classMethods) return;
        Cls* k = cls_of(c->cls);
        Cls tmp;  // scan the category's own list for +load
        tmp.is_meta = true;
        add_method_list(&tmp, c->classMethods, true);
        if (tmp.load_imp) call_guest(tmp.load_imp, {hp(k->self), S_load});
    });
}

// --- exports -----------------------------------------------------------------------------

namespace {

void add(ThunkManager& m, const char* name, ThunkHandler h, const void* data = nullptr) {
    ThunkDef d;
    d.name = name;
    d.handler = h;
    d.data = data;
    m.add(std::move(d));
}

uint64_t ret_class(Cls* k) { return k ? hp(k->self) : 0; }

uint64_t* copy_array(const std::vector<uint64_t>& v, uint64_t out_count) {
    if (out_count) *gp<uint32_t>(out_count) = uint32_t(v.size());
    if (v.empty()) return nullptr;
    auto* a = static_cast<uint64_t*>(std::calloc(v.size() + 1, 8));
    std::copy(v.begin(), v.end(), a);
    return a;
}

Cls* class_arg(CallCtx& c, int i) { return c.arg(i) ? cls_of(c.arg(i)) : nullptr; }

std::mutex g_prop_mu[16];
std::mutex& prop_lock(uint64_t addr) { return g_prop_mu[(addr >> 4) & 15]; }

void set_property(uint64_t self, uint64_t offset, uint64_t value, bool atomic, int copy) {
    auto* slot = gp<uint64_t>(self + offset);
    if (copy == 1)
        value = send(value, S_copyWithZone, 0);
    else if (copy == 2)
        value = send(value, S_mutableCopyWithZone, 0);
    else {
        if (*slot == value) return;
        value = rt_retain(value);
    }
    uint64_t old;
    if (atomic) {
        std::lock_guard<std::mutex> l(prop_lock(hp(slot)));
        old = *slot;
        *slot = value;
    } else {
        old = *slot;
        *slot = value;
    }
    rt_release(old);
}

struct SyncLock {
    std::recursive_mutex mu;
    std::thread::id owner;
    int depth = 0;
};
std::mutex g_sync_mu;
std::unordered_map<uint64_t, SyncLock*> g_sync;

SyncLock* sync_lock(uint64_t obj) {
    std::lock_guard<std::mutex> l(g_sync_mu);
    SyncLock*& s = g_sync[obj];
    if (!s) s = new SyncLock;
    return s;
}

std::mutex g_block_imps_mu;
std::unordered_map<uint64_t, uint64_t> g_block_imps;  // IMP -> block

void h_block_imp(CallCtx& c) {  // (self, _cmd, args...) -> block(self, args...)
    const uint64_t block = hp(c.def.data);
    c.cpu.set_reg(1, c.arg(0));
    c.cpu.set_reg(0, block);
    c.cpu.set_pc(gp<uint64_t>(block)[2]);  // Block_layout.invoke
}

[[noreturn]] void h_exception_throw(CallCtx& c) {
    const uint64_t ex = c.arg(0);
    if (g_uncaught_handler) call_guest(g_uncaught_handler, {ex});
    std::fflush(stdout);
    std::string reason, name;
    if (ex) {
        Cls* k = class_of(ex);
        if (lookup_imp(k, S_reason)) {
            const uint64_t r = send(ex, S_reason);
            if (is_string(r)) reason = string_utf8(r);
        }
        if (lookup_imp(k, S_name)) {
            const uint64_t n = send(ex, S_name);
            if (is_string(n)) name = string_utf8(n);
        }
        if (is_string(ex)) reason = string_utf8(ex);
        if (name.empty()) name = nonmeta(k)->name;
    }
    std::fprintf(stderr, "*** Terminating app due to uncaught exception '%s', reason: '%s'\n", name.c_str(),
                 reason.c_str());
    std::fprintf(stderr, "boxarm: Objective-C exceptions cannot be caught yet (no guest unwinder)\n");
    std::abort();
}

[[noreturn]] void h_no_unwind(CallCtx& c) {
    fatal("%s: unwinding guest frames is not supported yet", c.def.name.c_str());
}

}  // namespace

void register_objc(ThunkManager& m) {
    if (!g_NSObject) init_runtime(m);

    // Class objects and other data.
    auto cls_data = [&](const char* name, void* (*addr)()) { m.add_data({name, 0, nullptr, addr}); };
    cls_data("OBJC_CLASS_$_NSObject", [] { return static_cast<void*>(g_NSObject->self); });
    cls_data("OBJC_METACLASS_$_NSObject", [] { return static_cast<void*>(g_NSObject->meta->self); });
    cls_data("OBJC_CLASS_$_Protocol", [] { return static_cast<void*>(g_Protocol->self); });
    cls_data("OBJC_METACLASS_$_Protocol", [] { return static_cast<void*>(g_Protocol->meta->self); });
    cls_data("_objc_empty_cache", [] { return static_cast<void*>(g_empty_cache); });
    cls_data("__CFConstantStringClassReference", [] { return static_cast<void*>(g_ConstString->self); });
    cls_data("OBJC_CLASS_$___NSCFConstantString", [] { return static_cast<void*>(g_ConstString->self); });

    // Messaging.
    add(m, "objc_msgSend", h_msgSend);
    add(m, "objc_msgSendSuper", h_msgSendSuper);
    add(m, "objc_msgSendSuper2", h_msgSendSuper2);
    add(m, "_objc_msgForward", h_msgForward);
    add(m, "objc_msgLookup", [](CallCtx& c) {  // returns the IMP in x17 (and x0) without calling it
        uint64_t self = c.arg(0);
        const uint64_t imp = self ? resolve_send(self, class_of(self), c.arg(1)) : 0;
        c.cpu.set_reg(17, imp);
    });

    // Allocation and reference counting.
    add(m, "objc_alloc", [](CallCtx& c) {
        Cls* k = class_arg(c, 0);
        if (!k) return c.ret(0);
        const uint64_t a = lookup_imp(k->meta, S_alloc), z = lookup_imp(k->meta, S_allocWithZone);
        if (a == I_alloc && z == I_allocWithZone) {
            ensure_initialized(k);
            return c.ret(create_instance(k, 0));
        }
        c.ret(send(c.arg(0), S_alloc));
    });
    add(m, "objc_allocWithZone", [](CallCtx& c) { c.ret(c.arg(0) ? send(c.arg(0), S_allocWithZone, 0) : 0); });
    add(m, "objc_alloc_init", [](CallCtx& c) { c.ret(c.arg(0) ? send(send(c.arg(0), S_alloc), S_init) : 0); });
    add(m, "objc_opt_new", [](CallCtx& c) { c.ret(c.arg(0) ? send(c.arg(0), S_new) : 0); });
    add(m, "objc_opt_self", [](CallCtx& c) { c.ret(c.arg(0)); });
    add(m, "objc_opt_class", [](CallCtx& c) { c.ret(c.arg(0) ? send(c.arg(0), S_class) : 0); });
    add(m, "objc_opt_isKindOfClass", [](CallCtx& c) { c.ret(c.arg(0) ? send(c.arg(0), S_isKindOfClass, c.arg(1)) & 1 : 0); });
    add(m, "objc_opt_respondsToSelector", [](CallCtx& c) {
        c.ret(c.arg(0) ? send(c.arg(0), S_respondsToSelector, c.arg(1)) & 1 : 0);
    });
    add(m, "class_createInstance", [](CallCtx& c) { c.ret(c.arg(0) ? create_instance(cls_of(c.arg(0)), c.arg(1)) : 0); });
    add(m, "object_dispose", [](CallCtx& c) {
        object_dispose(c.arg(0));
        c.ret(0);
    });
    add(m, "objc_retain", [](CallCtx& c) { c.ret(rt_retain(c.arg(0))); });
    add(m, "objc_release", [](CallCtx& c) { rt_release(c.arg(0)); });
    add(m, "objc_autorelease", [](CallCtx& c) { c.ret(rt_autorelease(c.arg(0))); });
    add(m, "objc_retainAutorelease", [](CallCtx& c) { c.ret(rt_autorelease(rt_retain(c.arg(0)))); });
    add(m, "objc_retainBlock", [](CallCtx& c) { c.ret(block_copy(c.arg(0))); });
    add(m, "objc_autoreleaseReturnValue", [](CallCtx& c) { c.ret(autorelease_return(c.cpu, c.arg(0))); });
    add(m, "objc_retainAutoreleaseReturnValue",
        [](CallCtx& c) { c.ret(autorelease_return(c.cpu, rt_retain(c.arg(0)))); });
    add(m, "objc_retainAutoreleasedReturnValue", [](CallCtx& c) { c.ret(retain_autoreleased(c.arg(0))); });
    add(m, "objc_claimAutoreleasedReturnValue", [](CallCtx& c) { c.ret(retain_autoreleased(c.arg(0))); });
    add(m, "objc_unsafeClaimAutoreleasedReturnValue", [](CallCtx& c) {
        const uint64_t obj = c.arg(0);
        if (obj && t_handoff == obj) {
            t_handoff = 0;
            rt_release(obj);
        }
        c.ret(obj);
    });
    add(m, "objc_storeStrong", [](CallCtx& c) {
        auto* loc = gp<uint64_t>(c.arg(0));
        const uint64_t obj = c.arg(1), old = *loc;
        if (obj == old) return;
        *loc = rt_retain(obj);
        rt_release(old);
    });
    for (const char* n : {"objc_retainedObject", "objc_unretainedObject", "objc_unretainedPointer"})
        add(m, n, [](CallCtx& c) { c.ret(c.arg(0)); });
    // objc_retain_x1..x28 / objc_release_x1..x28: the object is in that register.
    static std::vector<std::string> reg_names;
    reg_names.reserve(64);
    for (uint64_t r = 1; r <= 28; r++) {
        if (r >= 16 && r <= 18) continue;
        reg_names.push_back("objc_retain_x" + std::to_string(r));
        add(m, reg_names.back().c_str(), [](CallCtx& c) { c.ret(rt_retain(c.cpu.reg(int(hp(c.def.data))))); }, gp(r));
        reg_names.push_back("objc_release_x" + std::to_string(r));
        add(m, reg_names.back().c_str(), [](CallCtx& c) { rt_release(c.cpu.reg(int(hp(c.def.data)))); }, gp(r));
    }

    // Autorelease pools.
    add(m, "objc_autoreleasePoolPush", [](CallCtx& c) { c.ret(pool_push()); });
    add(m, "objc_autoreleasePoolPop", [](CallCtx& c) { pool_pop(c.arg(0)); });
    add(m, "_objc_autoreleasePoolPrint", [](CallCtx&) {
        std::fprintf(stderr, "objc: %zu pool entries on this thread\n", t_pool.size());
    });

    // Weak references.
    add(m, "objc_storeWeak", [](CallCtx& c) { c.ret(store_weak(gp<uint64_t>(c.arg(0)), c.arg(1))); });
    add(m, "objc_storeWeakOrNil", [](CallCtx& c) { c.ret(store_weak(gp<uint64_t>(c.arg(0)), c.arg(1))); });
    add(m, "objc_initWeak", [](CallCtx& c) {
        *gp<uint64_t>(c.arg(0)) = 0;
        c.ret(store_weak(gp<uint64_t>(c.arg(0)), c.arg(1)));
    });
    add(m, "objc_initWeakOrNil", [](CallCtx& c) {
        *gp<uint64_t>(c.arg(0)) = 0;
        c.ret(store_weak(gp<uint64_t>(c.arg(0)), c.arg(1)));
    });
    add(m, "objc_destroyWeak", [](CallCtx& c) { store_weak(gp<uint64_t>(c.arg(0)), 0); });
    add(m, "objc_loadWeakRetained", [](CallCtx& c) { c.ret(load_weak_retained(gp<uint64_t>(c.arg(0)))); });
    add(m, "objc_loadWeak", [](CallCtx& c) { c.ret(rt_autorelease(load_weak_retained(gp<uint64_t>(c.arg(0))))); });
    add(m, "objc_copyWeak", [](CallCtx& c) {
        const uint64_t obj = load_weak_retained(gp<uint64_t>(c.arg(1)));
        *gp<uint64_t>(c.arg(0)) = 0;
        store_weak(gp<uint64_t>(c.arg(0)), obj);
        rt_release(obj);
    });
    add(m, "objc_moveWeak", [](CallCtx& c) {
        const uint64_t obj = load_weak_retained(gp<uint64_t>(c.arg(1)));
        *gp<uint64_t>(c.arg(0)) = 0;
        store_weak(gp<uint64_t>(c.arg(0)), obj);
        store_weak(gp<uint64_t>(c.arg(1)), 0);
        rt_release(obj);
    });

    // Properties.
    add(m, "objc_getProperty", [](CallCtx& c) {  // (self, _cmd, offset, atomic)
        auto* slot = gp<uint64_t>(c.arg(0) + c.arg(2));
        if (!(c.arg(3) & 0xff)) return c.ret(*slot);
        uint64_t v;
        {
            std::lock_guard<std::mutex> l(prop_lock(hp(slot)));
            v = rt_retain(*slot);
        }
        c.ret(autorelease_return(c.cpu, v));  // synthesized getters tail-call this
    });
    add(m, "objc_setProperty", [](CallCtx& c) {  // (self, _cmd, offset, value, atomic, shouldCopy)
        const int copy = int(c.arg(5) & 0xff);
        set_property(c.arg(0), c.arg(2), c.arg(3), c.arg(4) & 0xff, copy == 2 ? 2 : copy ? 1 : 0);
    });
    // objc_setProperty_{atomic,nonatomic}[_copy](self, _cmd, value, offset)
    add(m, "objc_setProperty_atomic", [](CallCtx& c) { set_property(c.arg(0), c.arg(3), c.arg(2), true, 0); });
    add(m, "objc_setProperty_nonatomic", [](CallCtx& c) { set_property(c.arg(0), c.arg(3), c.arg(2), false, 0); });
    add(m, "objc_setProperty_atomic_copy", [](CallCtx& c) { set_property(c.arg(0), c.arg(3), c.arg(2), true, 1); });
    add(m, "objc_setProperty_nonatomic_copy", [](CallCtx& c) { set_property(c.arg(0), c.arg(3), c.arg(2), false, 1); });
    add(m, "objc_copyStruct", [](CallCtx& c) {  // (dest, src, size, atomic, hasStrong)
        if (c.arg(3) & 0xff) {
            std::lock_guard<std::mutex> l(prop_lock(c.arg(1)));
            std::memmove(gp(c.arg(0)), gp(c.arg(1)), c.arg(2));
        } else {
            std::memmove(gp(c.arg(0)), gp(c.arg(1)), c.arg(2));
        }
    });

    // Associated objects, @synchronized.
    add(m, "objc_setAssociatedObject", [](CallCtx& c) { set_associated(c.arg(0), c.arg(1), c.arg(2), c.arg(3)); });
    add(m, "objc_getAssociatedObject", [](CallCtx& c) { c.ret(get_associated(c.arg(0), c.arg(1))); });
    add(m, "objc_removeAssociatedObjects", [](CallCtx& c) { assoc_remove(c.arg(0)); });
    add(m, "objc_sync_enter", [](CallCtx& c) {
        if (c.arg(0)) {
            SyncLock* s = sync_lock(c.arg(0));
            s->mu.lock();
            s->owner = std::this_thread::get_id();
            s->depth++;
        }
        c.ret(0);
    });
    add(m, "objc_sync_exit", [](CallCtx& c) {
        if (!c.arg(0)) return c.ret(0);
        SyncLock* s = sync_lock(c.arg(0));
        if (s->depth == 0 || s->owner != std::this_thread::get_id()) return c.ret(uint64_t(-1));  // not owner
        if (--s->depth == 0) s->owner = {};
        s->mu.unlock();
        c.ret(0);
    });

    // Classes.
    add(m, "objc_getClass", [](CallCtx& c) {
        if (!c.arg(0)) return c.ret(0);
        std::shared_lock<std::shared_mutex> l(g_lock);
        auto it = g_classes.find(gp<const char>(c.arg(0)));
        c.ret(it == g_classes.end() ? 0 : hp(it->second->self));
    });
    add(m, "objc_lookUpClass", [](CallCtx& c) {
        if (!c.arg(0)) return c.ret(0);
        std::shared_lock<std::shared_mutex> l(g_lock);
        auto it = g_classes.find(gp<const char>(c.arg(0)));
        c.ret(it == g_classes.end() ? 0 : hp(it->second->self));
    });
    add(m, "objc_getRequiredClass", [](CallCtx& c) {
        std::shared_lock<std::shared_mutex> l(g_lock);
        auto it = g_classes.find(gp<const char>(c.arg(0)));
        if (it == g_classes.end()) fatal("objc_getRequiredClass: class %s not found", gp<const char>(c.arg(0)));
        c.ret(hp(it->second->self));
    });
    add(m, "objc_getMetaClass", [](CallCtx& c) {
        std::shared_lock<std::shared_mutex> l(g_lock);
        auto it = g_classes.find(gp<const char>(c.arg(0)));
        c.ret(it == g_classes.end() ? 0 : hp(it->second->meta->self));
    });
    add(m, "objc_getClassList", [](CallCtx& c) {
        std::shared_lock<std::shared_mutex> l(g_lock);
        auto* out = gp<uint64_t>(c.arg(0));
        const uint64_t cap = uint32_t(c.arg(1));
        uint64_t i = 0;
        for (auto& [n, k] : g_classes) {
            if (out && i < cap) out[i] = hp(k->self);
            i++;
        }
        c.ret(i);
    });
    add(m, "objc_copyClassList", [](CallCtx& c) {
        std::vector<uint64_t> v;
        {
            std::shared_lock<std::shared_mutex> l(g_lock);
            for (auto& [n, k] : g_classes) v.push_back(hp(k->self));
        }
        c.ret(hp(copy_array(v, c.arg(0))));
    });
    add(m, "class_getName", [](CallCtx& c) { c.ret(hp(c.arg(0) ? cls_of(c.arg(0))->name : "nil")); });
    add(m, "class_getSuperclass", [](CallCtx& c) { c.ret(c.arg(0) ? ret_class(cls_of(c.arg(0))->super) : 0); });
    add(m, "class_isMetaClass", [](CallCtx& c) { c.ret(c.arg(0) && cls_of(c.arg(0))->is_meta); });
    add(m, "class_getInstanceSize", [](CallCtx& c) { c.ret(c.arg(0) ? cls_of(c.arg(0))->instance_size : 0); });
    add(m, "class_respondsToSelector", [](CallCtx& c) {
        c.ret(c.arg(0) && c.arg(1) && lookup_imp(cls_of(c.arg(0)), c.arg(1)) != 0);
    });
    add(m, "class_getMethodImplementation", [](CallCtx& c) {
        uint64_t imp = c.arg(0) && c.arg(1) ? lookup_imp(cls_of(c.arg(0)), c.arg(1)) : 0;
        if (!imp) imp = c.proc.thunks().resolve({"__objc_msgForward", "/usr/lib/libobjc.A.dylib", false});
        c.ret(imp);
    });
    add(m, "class_getInstanceMethod", [](CallCtx& c) {
        if (!c.arg(0) || !c.arg(1)) return c.ret(0);
        Cls* k = cls_of(c.arg(0));
        std::shared_lock<std::shared_mutex> l(g_lock);
        c.ret(hp(find_method_locked(k, c.arg(1))));
    });
    add(m, "class_getClassMethod", [](CallCtx& c) {
        if (!c.arg(0) || !c.arg(1)) return c.ret(0);
        Cls* k = cls_of(c.arg(0));
        if (!k->is_meta) k = k->meta;
        std::shared_lock<std::shared_mutex> l(g_lock);
        c.ret(hp(find_method_locked(k, c.arg(1))));
    });
    add(m, "class_addMethod", [](CallCtx& c) {  // (cls, sel, imp, types)
        if (!c.arg(0) || !c.arg(1)) return c.ret(0);
        Cls* k = cls_of(c.arg(0));
        std::unique_lock<std::shared_mutex> l(g_lock);
        if (k->methods.count(c.arg(1))) return c.ret(0);
        k->methods[c.arg(1)] = new_method(c.arg(1), c.arg(3), c.arg(2));
        flush_caches_locked();
        c.ret(1);
    });
    add(m, "class_replaceMethod", [](CallCtx& c) {  // returns the previous own IMP
        if (!c.arg(0) || !c.arg(1)) return c.ret(0);
        Cls* k = cls_of(c.arg(0));
        std::unique_lock<std::shared_mutex> l(g_lock);
        uint64_t old = 0;
        if (auto it = k->methods.find(c.arg(1)); it != k->methods.end()) {
            old = it->second->imp;
            it->second->imp = c.arg(2);
        } else {
            k->methods[c.arg(1)] = new_method(c.arg(1), c.arg(3), c.arg(2));
        }
        flush_caches_locked();
        c.ret(old);
    });
    add(m, "class_copyMethodList", [](CallCtx& c) {
        std::vector<uint64_t> v;
        if (c.arg(0)) {
            Cls* k = cls_of(c.arg(0));
            std::shared_lock<std::shared_mutex> l(g_lock);
            for (auto& [s, meth] : k->methods) v.push_back(hp(meth));
        }
        c.ret(hp(copy_array(v, c.arg(1))));
    });
    add(m, "class_addProtocol", [](CallCtx& c) {
        if (!c.arg(0) || !c.arg(1)) return c.ret(0);
        Cls* k = cls_of(c.arg(0));
        if (class_conforms(k, c.arg(1))) return c.ret(0);
        const uint64_t p = canonical_protocol(c.arg(1));
        std::unique_lock<std::shared_mutex> l(g_lock);
        k->protocols.push_back(p);
        c.ret(1);
    });
    add(m, "class_conformsToProtocol", [](CallCtx& c) { c.ret(c.arg(0) && class_conforms(cls_of(c.arg(0)), c.arg(1))); });
    add(m, "class_copyProtocolList", [](CallCtx& c) {
        std::vector<uint64_t> v;
        if (c.arg(0)) {
            Cls* k = cls_of(c.arg(0));
            std::shared_lock<std::shared_mutex> l(g_lock);
            v = k->protocols;
        }
        for (auto& p : v) p = canonical_protocol(p);
        c.ret(hp(copy_array(v, c.arg(1))));
    });
    add(m, "class_getInstanceVariable", [](CallCtx& c) {
        if (!c.arg(0) || !c.arg(1)) return c.ret(0);
        std::shared_lock<std::shared_mutex> l(g_lock);
        for (Cls* k = cls_of(c.arg(0)); k; k = k->super)
            for (uint64_t iv : k->ivars)
                if (!std::strcmp(gp<const char>(gp<ivar_t>(iv)->name), gp<const char>(c.arg(1)))) return c.ret(iv);
        c.ret(0);
    });
    add(m, "class_copyIvarList", [](CallCtx& c) {
        std::vector<uint64_t> v;
        if (c.arg(0)) {
            Cls* k = cls_of(c.arg(0));
            std::shared_lock<std::shared_mutex> l(g_lock);
            v = k->ivars;
        }
        c.ret(hp(copy_array(v, c.arg(1))));
    });
    add(m, "class_getProperty", [](CallCtx& c) {
        if (!c.arg(0) || !c.arg(1)) return c.ret(0);
        std::shared_lock<std::shared_mutex> l(g_lock);
        for (Cls* k = cls_of(c.arg(0)); k; k = k->super)
            for (uint64_t p : k->properties)
                if (!std::strcmp(gp<const char>(gp<property_t>(p)->name), gp<const char>(c.arg(1)))) return c.ret(p);
        c.ret(0);
    });
    add(m, "class_copyPropertyList", [](CallCtx& c) {
        std::vector<uint64_t> v;
        if (c.arg(0)) {
            Cls* k = cls_of(c.arg(0));
            std::shared_lock<std::shared_mutex> l(g_lock);
            v = k->properties;
        }
        c.ret(hp(copy_array(v, c.arg(1))));
    });
    add(m, "class_addIvar", [](CallCtx& c) {  // (cls, name, size, log2 alignment, types)
        if (!c.arg(0) || !c.arg(1)) return c.ret(0);
        Cls* k = cls_of(c.arg(0));
        std::unique_lock<std::shared_mutex> l(g_lock);
        if (k->registered || k->is_meta) return c.ret(0);  // only before objc_registerClassPair
        const uint32_t align = 1u << (c.arg(3) & 31);
        const uint32_t off = (k->instance_size + align - 1) & ~(align - 1);
        auto* iv = new ivar_t{hp(new int32_t(int32_t(off))), hp(strdup(gp<const char>(c.arg(1)))),
                              hp(strdup(c.arg(4) ? gp<const char>(c.arg(4)) : "")), uint32_t(c.arg(3)),
                              uint32_t(c.arg(2))};
        k->ivars.push_back(hp(iv));
        k->instance_size = off + uint32_t(c.arg(2));
        c.ret(1);
    });
    add(m, "objc_allocateClassPair", [](CallCtx& c) {  // (superclass, name, extraBytes)
        Cls* super = class_arg(c, 0);
        const char* name = gp<const char>(c.arg(1));
        std::unique_lock<std::shared_mutex> l(g_lock);
        if (g_classes.count(name)) return c.ret(0);
        Cls* k = make_class_locked(strdup(name), super, 0, super ? super->kind : Kind::normal, false);
        c.ret(hp(k->self));
    });
    add(m, "objc_registerClassPair", [](CallCtx& c) {
        Cls* k = cls_of(c.arg(0));
        std::unique_lock<std::shared_mutex> l(g_lock);
        if (!g_classes.count(k->name)) g_classes[k->name] = k;
        k->registered = true;
    });
    add(m, "objc_disposeClassPair", [](CallCtx& c) {
        Cls* k = cls_of(c.arg(0));
        std::unique_lock<std::shared_mutex> l(g_lock);
        if (auto it = g_classes.find(k->name); it != g_classes.end() && it->second == k) g_classes.erase(it);
    });
    add(m, "objc_duplicateClass", [](CallCtx& c) { c.ret(c.arg(0)); });

    // Objects.
    add(m, "object_getClass", [](CallCtx& c) { c.ret(c.arg(0) && !is_tagged(c.arg(0)) ? *gp<uint64_t>(c.arg(0)) : 0); });
    add(m, "object_setClass", [](CallCtx& c) {
        if (!c.arg(0)) return c.ret(0);
        cls_of(c.arg(1));
        c.ret(__atomic_exchange_n(gp<uint64_t>(c.arg(0)), c.arg(1), __ATOMIC_ACQ_REL));
    });
    add(m, "object_getClassName", [](CallCtx& c) { c.ret(hp(c.arg(0) ? nonmeta(class_of(c.arg(0)))->name : "nil")); });
    add(m, "object_isClass", [](CallCtx& c) { c.ret(c.arg(0) && class_of(c.arg(0))->is_meta); });
    add(m, "object_getIvar", [](CallCtx& c) {
        if (!c.arg(0) || !c.arg(1)) return c.ret(0);
        c.ret(*gp<uint64_t>(c.arg(0) + *gp<int32_t>(gp<ivar_t>(c.arg(1))->offset)));
    });
    add(m, "object_setIvar", [](CallCtx& c) {
        if (c.arg(0) && c.arg(1)) *gp<uint64_t>(c.arg(0) + *gp<int32_t>(gp<ivar_t>(c.arg(1))->offset)) = c.arg(2);
    });
    add(m, "ivar_getName", [](CallCtx& c) { c.ret(c.arg(0) ? gp<ivar_t>(c.arg(0))->name : 0); });
    add(m, "ivar_getTypeEncoding", [](CallCtx& c) { c.ret(c.arg(0) ? gp<ivar_t>(c.arg(0))->type : 0); });
    add(m, "ivar_getOffset", [](CallCtx& c) { c.ret(c.arg(0) ? uint64_t(int64_t(*gp<int32_t>(gp<ivar_t>(c.arg(0))->offset))) : 0); });
    add(m, "property_getName", [](CallCtx& c) { c.ret(gp<property_t>(c.arg(0))->name); });
    add(m, "property_getAttributes", [](CallCtx& c) { c.ret(gp<property_t>(c.arg(0))->attributes); });

    // Selectors and methods.
    add(m, "sel_registerName", [](CallCtx& c) { c.ret(c.arg(0) ? sel_register(gp<const char>(c.arg(0)), true) : 0); });
    add(m, "sel_getUid", [](CallCtx& c) { c.ret(c.arg(0) ? sel_register(gp<const char>(c.arg(0)), true) : 0); });
    add(m, "sel_getName", [](CallCtx& c) { c.ret(c.arg(0) ? c.arg(0) : hp("<null selector>")); });
    add(m, "sel_isEqual", [](CallCtx& c) { c.ret(c.arg(0) == c.arg(1)); });
    add(m, "method_getName", [](CallCtx& c) { c.ret(c.arg(0) ? gp<Method>(c.arg(0))->name : 0); });
    add(m, "method_getImplementation", [](CallCtx& c) { c.ret(c.arg(0) ? gp<Method>(c.arg(0))->imp : 0); });
    add(m, "method_getTypeEncoding", [](CallCtx& c) { c.ret(c.arg(0) ? gp<Method>(c.arg(0))->types : 0); });
    add(m, "method_setImplementation", [](CallCtx& c) {
        if (!c.arg(0)) return c.ret(0);
        std::unique_lock<std::shared_mutex> l(g_lock);
        const uint64_t old = gp<Method>(c.arg(0))->imp;
        gp<Method>(c.arg(0))->imp = c.arg(1);
        flush_caches_locked();
        c.ret(old);
    });
    add(m, "method_exchangeImplementations", [](CallCtx& c) {
        if (!c.arg(0) || !c.arg(1)) return;
        std::unique_lock<std::shared_mutex> l(g_lock);
        std::swap(gp<Method>(c.arg(0))->imp, gp<Method>(c.arg(1))->imp);
        flush_caches_locked();
    });
    add(m, "imp_implementationWithBlock", [](CallCtx& c) {
        const uint64_t block = block_copy(c.arg(0));
        const uint64_t imp = native_stub("<imp_implementationWithBlock>", h_block_imp, gp(block));
        std::lock_guard<std::mutex> l(g_block_imps_mu);
        g_block_imps[imp] = block;
        c.ret(imp);
    });
    add(m, "imp_getBlock", [](CallCtx& c) {
        std::lock_guard<std::mutex> l(g_block_imps_mu);
        auto it = g_block_imps.find(c.arg(0));
        c.ret(it == g_block_imps.end() ? 0 : it->second);
    });
    add(m, "imp_removeBlock", [](CallCtx& c) {  // the stub stays; its block is kept alive
        std::lock_guard<std::mutex> l(g_block_imps_mu);
        c.ret(g_block_imps.count(c.arg(0)));
    });

    // Protocols.
    add(m, "objc_getProtocol", [](CallCtx& c) {
        if (!c.arg(0)) return c.ret(0);
        std::lock_guard<std::mutex> l(g_proto_mu);
        auto it = g_protocols.find(gp<const char>(c.arg(0)));
        c.ret(it == g_protocols.end() ? 0 : it->second);
    });
    add(m, "protocol_getName", [](CallCtx& c) { c.ret(c.arg(0) ? gp<protocol_t>(c.arg(0))->name : 0); });
    add(m, "protocol_conformsToProtocol", [](CallCtx& c) {
        c.ret(c.arg(0) && c.arg(1) && protocol_conforms(c.arg(0), canonical_protocol(c.arg(1))));
    });
    add(m, "protocol_isEqual", [](CallCtx& c) { c.ret(canonical_protocol(c.arg(0)) == canonical_protocol(c.arg(1))); });

    // Exceptions and enumeration.
    add(m, "objc_exception_throw", h_exception_throw);
    add(m, "objc_exception_rethrow", h_no_unwind);
    add(m, "objc_begin_catch", h_no_unwind);
    add(m, "objc_end_catch", h_no_unwind);
    add(m, "objc_terminate", [](CallCtx&) {
        std::fflush(stdout);
        std::fprintf(stderr, "objc_terminate\n");
        std::abort();
    });
    add(m, "__objc_personality_v0", h_no_unwind);
    add(m, "_Unwind_Resume", h_no_unwind);
    add(m, "objc_setUncaughtExceptionHandler", [](CallCtx& c) {
        const uint64_t old = g_uncaught_handler;
        g_uncaught_handler = c.arg(0);
        c.ret(old);
    });
    add(m, "objc_setEnumerationMutationHandler", [](CallCtx& c) { g_mutation_handler = c.arg(0); });
    add(m, "objc_enumerationMutation", [](CallCtx& c) {
        if (g_mutation_handler) {
            call_guest(g_mutation_handler, {c.arg(0)});
            return;
        }
        std::fflush(stdout);
        std::fprintf(stderr, "*** Collection %#" PRIx64 " was mutated while being enumerated.\n", c.arg(0));
        std::abort();
    });
}

}  // namespace boxarm
