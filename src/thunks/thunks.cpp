#include "thunks/thunks.h"

#include <sys/mman.h>

#include <algorithm>
#include <cerrno>
#include <cinttypes>
#include <cstring>

#include "cpu/cpu.h"
#include "darwin/abi.h"
#include "darwin/process.h"
#include "darwin/stdio.h"
#include "log.h"

namespace boxarm {

namespace {

thread_local GuestThread t_thread;
thread_local int t_darwin_errno = 0;

constexpr uint32_t svc(uint32_t imm) { return 0xd4000001 | (imm << 5); }
constexpr uint32_t kRet = 0xd65f03c0;

constexpr size_t kStubBytes = 8;
constexpr size_t kStubAreaSize = 1 << 20;  // 128K stubs
constexpr size_t kDataAreaSize = 1 << 20;

std::string macho_name(const std::string& c_name) { return "_" + c_name; }

// --- the generic, signature-driven handler ---------------------------------

uint64_t sext32(uint64_t v) { return static_cast<uint64_t>(static_cast<int64_t>(static_cast<int32_t>(v))); }
uint64_t zext32(uint64_t v) { return v & 0xffffffffu; }

void generic_handler(CallCtx& c) {
    const std::string& sig = c.def.sig;
    const size_t colon = sig.find(':');
    if (colon != 1) fatal("thunk %s: malformed signature '%s'", c.def.name.c_str(), sig.c_str());
    const char ret = sig[0];

    GuestArgReader r(c.cpu);
    NativeArgs na;
    std::string fmt_storage;
    uint64_t last_int = 0;
    int last_int_index = -1;
    bool in_varargs = false;
    uint64_t* va = nullptr;
    uint64_t files[4];
    int nfiles = 0;

    for (size_t i = colon + 1; i < sig.size(); i++) {
        const char t = sig[i];
        if (t == '.') {
            in_varargs = true;
            va = r.varargs();
            continue;
        }
        if (in_varargs) {
            const uint64_t slot = *va++;
            switch (t) {
            case 'i': na.add_int(sext32(slot)); break;
            case 'u': na.add_int(zext32(slot)); break;
            case 'd': na.add_fp(slot); break;
            default: na.add_int(slot); break;
            }
            continue;
        }
        switch (t) {
        case 'i': na.add_int(last_int = sext32(r.next_int(4))); break;
        case 'u': na.add_int(last_int = zext32(r.next_int(4))); break;
        case 'l':
        case 'L':
        case 'p': na.add_int(last_int = r.next_int(8)); break;
        case 'F': {  // Darwin FILE* facade -> host FILE*
            const uint64_t g = r.next_int(8);
            if (nfiles < 4) files[nfiles++] = g;
            na.add_int(last_int = reinterpret_cast<uint64_t>(darwin::host_file(g)));
            break;
        }
        case 'f': na.add_fp(r.next_fp(4)); break;
        case 'd': na.add_fp(r.next_fp(8)); break;
        case 'V':
        case 'A':
        case 'W':
        case 'B': {
            const uint64_t* slots = (t == 'V' || t == 'W') ? r.varargs()
                                                           : reinterpret_cast<const uint64_t*>(r.next_int(8));
            const char* fmt = reinterpret_cast<const char*>(last_int);
            const int fmt_index = na.nint - 1;
            if (t == 'V' || t == 'A') {
                const char* f = marshal_printf(fmt, slots, na, fmt_storage);
                na.ints[fmt_index] = reinterpret_cast<uint64_t>(f);
            } else {
                marshal_scanf(fmt, slots, na, fmt_storage);
                if (!fmt_storage.empty()) na.ints[fmt_index] = reinterpret_cast<uint64_t>(fmt_storage.c_str());
            }
            break;
        }
        default:
            fatal("thunk %s: bad signature char '%c'", c.def.name.c_str(), t);
        }
        (void)last_int_index;
    }

    switch (ret) {
    case 'v': call_native_int(c.def.native, na); break;
    case 'i': c.ret(sext32(call_native_int(c.def.native, na))); break;
    case 'u': c.ret(zext32(call_native_int(c.def.native, na))); break;
    case 'l':
    case 'L':
    case 'p': c.ret(call_native_int(c.def.native, na)); break;
    case 'F': c.ret(darwin::guest_file(reinterpret_cast<FILE*>(call_native_int(c.def.native, na)))); break;
    case 'f': c.ret_fp(zext32(call_native_fp(c.def.native, na))); break;
    case 'd': c.ret_fp(call_native_fp(c.def.native, na)); break;
    default: fatal("thunk %s: bad return type '%c'", c.def.name.c_str(), ret);
    }
    for (int i = 0; i < nfiles; i++) darwin::sync_file(files[i]);
}

// --- format parsing ------------------------------------------------------------

enum class ArgClass : char { Int, Fp };

struct FormatScan {
    std::vector<std::pair<int, ArgClass>> args;  // (position or 0, class)
    bool positional = false;
    std::vector<size_t> drop;  // indices of 'L' to delete from the format
};

int parse_pos(const char*& p) {
    const char* q = p;
    int n = 0;
    while (*q >= '0' && *q <= '9') n = n * 10 + (*q++ - '0');
    if (q != p && *q == '$') {
        p = q + 1;
        return n;
    }
    return 0;
}

FormatScan scan_printf(const char* fmt) {
    FormatScan s;
    int seq = 0;
    for (const char* p = fmt; *p; p++) {
        if (*p != '%') continue;
        p++;
        if (*p == '%') continue;
        if (!*p) break;
        int pos = parse_pos(p);
        if (pos) s.positional = true;
        while (*p && std::strchr("-+ #0'", *p)) p++;
        if (*p == '*') {
            p++;
            const int wpos = parse_pos(p);
            s.args.push_back({wpos ? wpos : ++seq, ArgClass::Int});
        } else {
            while (*p >= '0' && *p <= '9') p++;
        }
        if (*p == '.') {
            p++;
            if (*p == '*') {
                p++;
                const int ppos = parse_pos(p);
                s.args.push_back({ppos ? ppos : ++seq, ArgClass::Int});
            } else {
                while (*p >= '0' && *p <= '9') p++;
            }
        }
        const char* len_l = nullptr;
        while (*p && std::strchr("hlLqjztv", *p)) {
            if (*p == 'L') len_l = p;
            p++;
        }
        if (!*p) break;
        ArgClass cls;
        switch (*p) {
        case 'e': case 'E': case 'f': case 'F': case 'g': case 'G': case 'a': case 'A':
            cls = ArgClass::Fp;
            if (len_l) s.drop.push_back(len_l - fmt);  // Apple long double is double
            break;
        case 'm': continue;  // glibc's %m takes no argument
        default: cls = ArgClass::Int; break;
        }
        s.args.push_back({pos ? pos : ++seq, cls});
    }
    return s;
}

const char* apply_drops(const char* fmt, const std::vector<size_t>& drop, std::string& storage) {
    if (drop.empty()) return fmt;
    storage = fmt;
    for (auto it = drop.rbegin(); it != drop.rend(); ++it) storage.erase(*it, 1);
    return storage.c_str();
}

}  // namespace

// --- NativeArgs / native calls ---------------------------------------------------

void NativeArgs::add_int(uint64_t v) {
    if (nint == kMaxInt) fatal("native call needs more than %d integer arguments", kMaxInt);
    ints[nint++] = v;
}

void NativeArgs::add_fp(uint64_t bits) {
    if (nfp == kMaxFp) fatal("native call needs more than %d floating-point arguments", kMaxFp);
    fps[nfp++] = bits;
}

namespace {
double as_double(uint64_t bits) {
    double d;
    std::memcpy(&d, &bits, 8);
    return d;
}
}  // namespace

// The callee is called through a variadic prototype: SysV places integer and
// SSE arguments the same way for variadic and fixed calls, and the variadic
// form makes the compiler set %al, which variadic natives such as printf need
// to find their SSE arguments. Integer arguments past the sixth go to the
// stack in order, after the eight SSE registers are filled.
using VarFnI = uint64_t (*)(uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, ...);
using VarFnD = double (*)(uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, ...);

#define BOXARM_NATIVE_ARGS                                                                                   \
    a.ints[0], a.ints[1], a.ints[2], a.ints[3], a.ints[4], a.ints[5], as_double(a.fps[0]), as_double(a.fps[1]), \
        as_double(a.fps[2]), as_double(a.fps[3]), as_double(a.fps[4]), as_double(a.fps[5]),                   \
        as_double(a.fps[6]), as_double(a.fps[7]), a.ints[6], a.ints[7], a.ints[8], a.ints[9], a.ints[10],     \
        a.ints[11], a.ints[12], a.ints[13], a.ints[14], a.ints[15]

uint64_t call_native_int(void* fn, const NativeArgs& a) {
    return reinterpret_cast<VarFnI>(fn)(BOXARM_NATIVE_ARGS);
}

uint64_t call_native_fp(void* fn, const NativeArgs& a) {
    const double d = reinterpret_cast<VarFnD>(fn)(BOXARM_NATIVE_ARGS);
    uint64_t bits;
    std::memcpy(&bits, &d, 8);
    return bits;
}

#undef BOXARM_NATIVE_ARGS

// --- guest argument reading --------------------------------------------------------

GuestArgReader::GuestArgReader(Cpu& cpu) : cpu_(cpu) {}

uint64_t GuestArgReader::next_int(int size) {
    if (ngrn_ < 8) return cpu_.reg(ngrn_++);
    stack_off_ = (stack_off_ + size - 1) & ~uint64_t(size - 1);
    uint64_t v = 0;
    std::memcpy(&v, reinterpret_cast<const void*>(cpu_.sp() + stack_off_), size);
    stack_off_ += size;
    return v;
}

uint64_t GuestArgReader::next_fp(int size) {
    if (nsrn_ < 8) {
        const uint64_t bits = cpu_.vec(nsrn_++)[0];
        return size == 4 ? (bits & 0xffffffffu) : bits;
    }
    stack_off_ = (stack_off_ + size - 1) & ~uint64_t(size - 1);
    uint64_t v = 0;
    std::memcpy(&v, reinterpret_cast<const void*>(cpu_.sp() + stack_off_), size);
    stack_off_ += size;
    return v;
}

uint64_t* GuestArgReader::varargs() {
    return reinterpret_cast<uint64_t*>(cpu_.sp() + ((stack_off_ + 7) & ~uint64_t(7)));
}

uint64_t CallCtx::arg(int i) const { return cpu.reg(i); }
uint64_t CallCtx::fp_arg(int i) const { return cpu.vec(i)[0]; }
uint64_t* CallCtx::stack() const { return reinterpret_cast<uint64_t*>(cpu.sp()); }
void CallCtx::ret(uint64_t v) { cpu.set_reg(0, v); }
void CallCtx::ret_fp(uint64_t bits) { cpu.set_vec(0, {bits, 0}); }

// --- printf / scanf ------------------------------------------------------------------

const char* marshal_printf(const char* fmt, const uint64_t* slots, NativeArgs& out, std::string& storage) {
    if (!fmt) return fmt;
    FormatScan s = scan_printf(fmt);
    if (s.positional) {
        // Arguments are consumed in position order whatever the format order.
        std::stable_sort(s.args.begin(), s.args.end(), [](auto& a, auto& b) { return a.first < b.first; });
        s.args.erase(std::unique(s.args.begin(), s.args.end(),
                                 [](auto& a, auto& b) { return a.first == b.first; }),
                     s.args.end());
    }
    for (const auto& [pos, cls] : s.args) {
        const uint64_t slot = slots[pos - 1];
        if (cls == ArgClass::Fp)
            out.add_fp(slot);
        else
            out.add_int(slot);
    }
    return apply_drops(fmt, s.drop, storage);
}

void marshal_scanf(const char* fmt, const uint64_t* slots, NativeArgs& out, std::string& storage) {
    if (!fmt) return;
    std::vector<size_t> drop;
    int n = 0;
    for (const char* p = fmt; *p; p++) {
        if (*p != '%') continue;
        p++;
        if (*p == '%') continue;
        bool suppress = false;
        if (*p == '*') {
            suppress = true;
            p++;
        }
        while (*p >= '0' && *p <= '9') p++;
        if (*p == '$') p++;  // positional: treated as sequential
        const char* len_l = nullptr;
        while (*p && std::strchr("hlLqjzt", *p)) {
            if (*p == 'L') len_l = p;
            p++;
        }
        if (!*p) break;
        if (*p == '[') {
            p++;
            if (*p == '^') p++;
            if (*p == ']') p++;
            while (*p && *p != ']') p++;
            if (!*p) break;
        } else if (len_l && std::strchr("eEfFgGaA", *p)) {
            drop.push_back(len_l - fmt);  // %Lf (long double* == double* on Apple arm64) -> %lf
        }
        if (!suppress) n++;
    }
    for (int i = 0; i < n; i++) out.add_int(slots[i]);
    if (!drop.empty()) {
        storage = fmt;
        for (size_t idx : drop) storage[idx] = 'l';
    }
}

// --- callbacks into guest code -------------------------------------------------------

GuestThread& current_thread() { return t_thread; }
int* darwin_errno_location() { return &t_darwin_errno; }

uint64_t call_guest(uint64_t fn, std::initializer_list<uint64_t> args) {
    GuestThread& t = t_thread;
    if (!t.proc || !t.cpu) fatal("guest callback with no current guest thread");
    if (t.exiting) return 0;  // the thread is leaving: run nothing more
    Cpu& outer = *t.cpu;
    Cpu& inner = t.proc->nested_cpu(t.depth + 1);
    inner.tpidrro_el0() = outer.tpidrro_el0();
    inner.tpidr_el0() = outer.tpidr_el0();
    // Below the caller's frame and Darwin's 128-byte red zone.
    inner.set_sp((outer.sp() - 1024) & ~uint64_t(15));
    int i = 0;
    for (uint64_t a : args) inner.set_reg(i++, a);
    inner.set_reg(30, t.proc->thunks().callback_return_stub());
    inner.set_pc(fn);

    const GuestThread saved = t;
    t.cpu = &inner;
    t.depth++;
    t.entry_sp = inner.sp();
    inner.run();
    const auto unwind = t.unwind;
    const bool exiting = t.exiting;
    t = saved;
    t.unwind = unwind;
    t.exiting = exiting;
    if (exiting) outer.halt();  // pthread_exit: keep unwinding outward
    return inner.reg(0);
}

// --- ThunkManager ----------------------------------------------------------------------

ThunkManager::ThunkManager() {
    void* s = ::mmap(nullptr, kStubAreaSize, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    void* d = ::mmap(nullptr, kDataAreaSize, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (s == MAP_FAILED || d == MAP_FAILED) fatal("cannot allocate thunk areas");
    stub_base_ = reinterpret_cast<uint64_t>(s);
    stub_cap_ = kStubAreaSize / kStubBytes;
    data_base_ = static_cast<uint8_t*>(d);
    data_cap_ = kDataAreaSize;

    // Stub 0: where guest callbacks return to.
    const uint32_t ret_stub[2] = {svc(kCallbackReturnSvc), svc(kCallbackReturnSvc)};
    std::memcpy(s, ret_stub, sizeof(ret_stub));
    stubs_.reserve(stub_cap_);
    stubs_.push_back({nullptr, "<callback return>"});
}

void ThunkManager::add(ThunkDef def) {
    const std::string key = def.raw_name ? def.name : macho_name(def.name);
    if (!def.handler && def.native && def.sig.size() >= 2 && def.sig[1] == ':') {
        const std::string args = def.sig.substr(2);
        const bool ret_ok = std::strchr("viulLp", def.sig[0]) != nullptr;
        bool args_ok = args.size() <= 6;
        for (char ch : args) args_ok &= std::strchr("iulLp", ch) != nullptr;
        if (ret_ok && args_ok) {
            def.fast_nargs = static_cast<int8_t>(args.size());
            def.fast_ret = def.sig[0];
            std::memcpy(def.fast_args, args.data(), args.size());
        }
    }
    funcs_[key] = std::move(def);
}

void ThunkManager::add_data(DataDef def) {
    const std::string key = macho_name(def.name);
    data_[key] = std::move(def);
}

uint64_t ThunkManager::make_stub(const ThunkDef* def, const std::string& name) { return new_stub(def, name); }

uint64_t ThunkManager::new_stub(const ThunkDef* def, const std::string& name) {
    std::lock_guard<std::mutex> l(stub_mu_);
    if (stubs_.size() >= stub_cap_) fatal("out of thunk stubs");
    const uint64_t addr = stub_base_ + stubs_.size() * kStubBytes;
    const uint32_t code[2] = {svc(kThunkSvc), kRet};
    std::memcpy(reinterpret_cast<void*>(addr), code, sizeof(code));
    stubs_.push_back({def, name});
    return addr;
}

uint64_t ThunkManager::resolve(const macho::BindRequest& req) {
    if (auto it = bound_.find(req.symbol); it != bound_.end()) return it->second;

    uint64_t addr = 0;
    if (auto f = funcs_.find(req.symbol); f != funcs_.end()) {
        addr = new_stub(&f->second, req.symbol);
    } else if (auto d = data_.find(req.symbol); d != data_.end() && d->second.address) {
        addr = reinterpret_cast<uint64_t>(d->second.address());
    } else if (d != data_.end()) {
        data_used_ = (data_used_ + 15) & ~size_t(15);
        if (data_used_ + d->second.size > data_cap_) fatal("out of thunk data space");
        void* cell = data_base_ + data_used_;
        data_used_ += d->second.size;
        if (d->second.init) d->second.init(cell);
        addr = reinterpret_cast<uint64_t>(cell);
    } else if (req.weak) {
        BOXARM_INFO("weak import %s (%s) not provided", req.symbol.c_str(), req.library.c_str());
        return 0;
    } else {
        missing_.push_back(req.symbol);
        BOXARM_INFO("import %s (%s) is not implemented; it traps if called", req.symbol.c_str(),
                    req.library.c_str());
        addr = new_stub(nullptr, req.symbol);
    }
    bound_[req.symbol] = addr;
    return addr;
}

void* ThunkManager::data_cell(const std::string& name) const {
    auto it = bound_.find(macho_name(name));
    if (it == bound_.end() || !data_.count(it->first)) return nullptr;
    return reinterpret_cast<void*>(it->second);
}

void ThunkManager::invoke(Process& proc, Cpu& cpu) {
    const uint64_t pc = cpu.pc() - 4;
    const uint64_t idx = (pc - stub_base_) / kStubBytes;
    if (pc < stub_base_ || idx >= stubs_.size() || (pc - stub_base_) % kStubBytes)
        fatal("thunk svc from %#" PRIx64 ", outside the stub area", pc);
    const Stub& stub = stubs_[idx];
    if (!stub.def) {
        BOXARM_ERROR("guest called %s, which boxARM does not implement yet (return address %#" PRIx64 ")",
                     stub.name.c_str(), cpu.reg(30));
        fatal("unimplemented libSystem function");
    }
    strace("call %s(%#" PRIx64 ", %#" PRIx64 ", %#" PRIx64 ")", stub.name.c_str(), cpu.reg(0), cpu.reg(1),
           cpu.reg(2));

    const ThunkDef& def = *stub.def;
    const int before = darwin::errno_to_linux(t_darwin_errno);
    errno = before;
    if (def.fast_nargs >= 0) {
        uint64_t a[6] = {};
        for (int i = 0; i < def.fast_nargs; i++) {
            const uint64_t v = cpu.reg(i);
            switch (def.fast_args[i]) {
            case 'i': a[i] = sext32(v); break;
            case 'u': a[i] = zext32(v); break;
            default: a[i] = v; break;
            }
        }
        using Fn = uint64_t (*)(uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t);
        const uint64_t r = reinterpret_cast<Fn>(def.native)(a[0], a[1], a[2], a[3], a[4], a[5]);
        switch (def.fast_ret) {
        case 'v': break;
        case 'i': cpu.set_reg(0, sext32(r)); break;
        case 'u': cpu.set_reg(0, zext32(r)); break;
        default: cpu.set_reg(0, r); break;
        }
    } else {
        CallCtx ctx{proc, cpu, def};
        (def.handler ? def.handler : generic_handler)(ctx);
    }
    if (errno != before) t_darwin_errno = darwin::errno_from_linux(errno);
}

std::vector<std::string> ThunkManager::exported_names() const {
    std::vector<std::string> out;
    for (const auto& [k, v] : funcs_) out.push_back(k);
    for (const auto& [k, v] : data_) out.push_back(k);
    std::sort(out.begin(), out.end());
    return out;
}

}  // namespace boxarm
