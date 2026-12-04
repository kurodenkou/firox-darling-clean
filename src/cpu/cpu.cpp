#include "cpu/cpu.h"

#include <time.h>

#include <cinttypes>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <thread>
#include <unordered_set>
#include <vector>

#include <dynarmic/interface/A64/a64.h>
#include <dynarmic/interface/A64/config.h>
#include <dynarmic/interface/exclusive_monitor.h>

#include "log.h"

namespace boxarm {

using Dynarmic::A64::Exception;
using Dynarmic::A64::VAddr;
using Dynarmic::A64::Vector;

namespace {

// Apple Silicon reports a 24 MHz generic timer.
constexpr uint32_t kCntfrq = 24'000'000;

template <typename T>
T load(VAddr a) {
    T v;
    std::memcpy(&v, reinterpret_cast<const void*>(a), sizeof(T));
    return v;
}

template <typename T>
void store(VAddr a, T v) {
    std::memcpy(reinterpret_cast<void*>(a), &v, sizeof(T));
}

template <typename T>
bool cas(VAddr a, T value, T expected) {
    return __atomic_compare_exchange_n(reinterpret_cast<T*>(a), &expected, value, false, __ATOMIC_SEQ_CST,
                                       __ATOMIC_SEQ_CST);
}

const char* exception_name(Exception e) {
    switch (e) {
    case Exception::UnallocatedEncoding: return "unallocated encoding";
    case Exception::ReservedValue: return "reserved value";
    case Exception::UnpredictableInstruction: return "unpredictable instruction";
    case Exception::WaitForInterrupt: return "wfi";
    case Exception::WaitForEvent: return "wfe";
    case Exception::SendEvent: return "sev";
    case Exception::SendEventLocal: return "sevl";
    case Exception::Yield: return "yield";
    case Exception::Breakpoint: return "brk";
    case Exception::NoExecuteFault: return "no-execute fault";
    }
    return "?";
}


// --- processor ids for the shared exclusive monitor -------------------------

constexpr size_t kMaxCpus = 1024;

Dynarmic::ExclusiveMonitor& monitor() {
    static Dynarmic::ExclusiveMonitor m(kMaxCpus);
    return m;
}

std::mutex g_ids_mu;
std::vector<size_t> g_free_ids;
size_t g_next_id = 0;

size_t alloc_processor_id() {
    std::lock_guard lk(g_ids_mu);
    if (!g_free_ids.empty()) {
        const size_t id = g_free_ids.back();
        g_free_ids.pop_back();
        return id;
    }
    if (g_next_id >= kMaxCpus) fatal("more than %zu guest CPUs alive", kMaxCpus);
    return g_next_id++;
}

void free_processor_id(size_t id) {
    monitor().ClearProcessor(id);
    std::lock_guard lk(g_ids_mu);
    g_free_ids.push_back(id);
}

// --- every live Cpu, for invalidation from any thread -----------------------

std::mutex g_cpus_mu;
std::unordered_set<Cpu*> g_cpus;

// --- ARMv8.1+ instructions Dynarmic does not decode --------------------------
//
// Apple's arm64 baseline (apple-m1) has LSE atomics and RCpc loads, and
// compilers emit them inline. Dynarmic hands undecodable instructions to
// InterpreterFallback with the guest state synced, so they are
// emulated here with host atomics (all sequentially consistent, which is at
// least as strong as any acquire/release variant).

template <typename T>
T* at(uint64_t a) {
    return reinterpret_cast<T*>(a);
}

uint64_t xreg(const Cpu& c, unsigned r) { return r == 31 ? 0 : c.reg(int(r)); }
void set_xreg(Cpu& c, unsigned r, uint64_t v) {
    if (r != 31) c.set_reg(int(r), v);
}
uint64_t base_reg(const Cpu& c, unsigned rn) { return rn == 31 ? c.sp() : c.reg(int(rn)); }

template <typename T>
uint64_t do_cas(uint64_t addr, uint64_t expected, uint64_t desired) {
    T e = T(expected);
    __atomic_compare_exchange_n(at<T>(addr), &e, T(desired), false, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST);
    return e;  // the value that was in memory
}

uint64_t cas_sized(unsigned size, uint64_t addr, uint64_t expected, uint64_t desired) {
    switch (size) {
    case 0: return do_cas<uint8_t>(addr, expected, desired);
    case 1: return do_cas<uint16_t>(addr, expected, desired);
    case 2: return do_cas<uint32_t>(addr, expected, desired);
    default: return do_cas<uint64_t>(addr, expected, desired);
    }
}

template <typename T>
uint64_t do_rmw(unsigned op, uint64_t addr, uint64_t operand) {
    using S = std::make_signed_t<T>;
    T* p = at<T>(addr);
    const T v = T(operand);
    switch (op) {
    case 0: return __atomic_fetch_add(p, v, __ATOMIC_SEQ_CST);
    case 1: return __atomic_fetch_and(p, T(~v), __ATOMIC_SEQ_CST);  // CLR
    case 2: return __atomic_fetch_xor(p, v, __ATOMIC_SEQ_CST);
    case 3: return __atomic_fetch_or(p, v, __ATOMIC_SEQ_CST);  // SET
    case 8: return __atomic_exchange_n(p, v, __ATOMIC_SEQ_CST);  // SWP
    default: break;
    }
    // min/max: CAS loop
    T old = __atomic_load_n(p, __ATOMIC_SEQ_CST);
    for (;;) {
        T nv;
        switch (op) {
        case 4: nv = S(old) > S(v) ? old : v; break;
        case 5: nv = S(old) < S(v) ? old : v; break;
        case 6: nv = old > v ? old : v; break;
        default: nv = old < v ? old : v; break;
        }
        if (__atomic_compare_exchange_n(p, &old, nv, true, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST)) return old;
    }
}

uint64_t rmw_sized(unsigned size, unsigned op, uint64_t addr, uint64_t operand) {
    switch (size) {
    case 0: return do_rmw<uint8_t>(op, addr, operand);
    case 1: return do_rmw<uint16_t>(op, addr, operand);
    case 2: return do_rmw<uint32_t>(op, addr, operand);
    default: return do_rmw<uint64_t>(op, addr, operand);
    }
}

uint64_t load_sized(unsigned size, uint64_t addr) {
    switch (size) {
    case 0: return __atomic_load_n(at<uint8_t>(addr), __ATOMIC_SEQ_CST);
    case 1: return __atomic_load_n(at<uint16_t>(addr), __ATOMIC_SEQ_CST);
    case 2: return __atomic_load_n(at<uint32_t>(addr), __ATOMIC_SEQ_CST);
    default: return __atomic_load_n(at<uint64_t>(addr), __ATOMIC_SEQ_CST);
    }
}

void store_sized(unsigned size, uint64_t addr, uint64_t v) {
    switch (size) {
    case 0: __atomic_store_n(at<uint8_t>(addr), uint8_t(v), __ATOMIC_SEQ_CST); break;
    case 1: __atomic_store_n(at<uint16_t>(addr), uint16_t(v), __ATOMIC_SEQ_CST); break;
    case 2: __atomic_store_n(at<uint32_t>(addr), uint32_t(v), __ATOMIC_SEQ_CST); break;
    default: __atomic_store_n(at<uint64_t>(addr), v, __ATOMIC_SEQ_CST); break;
    }
}

int64_t sign_extend(uint64_t v, unsigned bits) {
    const unsigned s = 64 - bits;
    return static_cast<int64_t>(v << s) >> s;
}

}  // namespace

// Emulates one instruction. False if it is not one we know.
bool emulate_extension(Cpu& c, uint32_t insn) {
    const unsigned rt = insn & 31, rn = (insn >> 5) & 31, rs = (insn >> 16) & 31;
    const unsigned size = insn >> 30;

    // CAS{A,L,AL}{B,H,}: size 0010001 L 1 Rs o0 11111 Rn Rt
    if ((insn & 0x3FA07C00) == 0x08A07C00) {
        const uint64_t addr = base_reg(c, rn);
        const uint64_t old = cas_sized(size, addr, xreg(c, rs), xreg(c, rt));
        set_xreg(c, rs, old);  // W forms zero-extend: old already is
        return true;
    }
    // CASP{A,L,AL}: 0 sz 0010000 L 1 Rs o0 11111 Rn Rt (Rs, Rt even)
    if ((insn & 0xBFA07C00) == 0x08207C00) {
        if ((rs & 1) || (rt & 1)) return false;
        const uint64_t addr = base_reg(c, rn);
        if (size & 1) {  // 64-bit pair
            const unsigned __int128 want = (unsigned __int128)xreg(c, rs + 1) << 64 | xreg(c, rs);
            const unsigned __int128 d = (unsigned __int128)xreg(c, rt + 1) << 64 | xreg(c, rt);
            const unsigned __int128 e = __sync_val_compare_and_swap(at<unsigned __int128>(addr), want, d);
            set_xreg(c, rs, uint64_t(e));
            set_xreg(c, rs + 1, uint64_t(e >> 64));
        } else {  // 32-bit pair
            const uint64_t e = (xreg(c, rs + 1) & 0xffffffff) << 32 | (xreg(c, rs) & 0xffffffff);
            const uint64_t d = (xreg(c, rt + 1) & 0xffffffff) << 32 | (xreg(c, rt) & 0xffffffff);
            const uint64_t old = do_cas<uint64_t>(addr, e, d);
            set_xreg(c, rs, old & 0xffffffff);
            set_xreg(c, rs + 1, old >> 32);
        }
        return true;
    }
    // LD<op>/SWP/LDAPR: size 111 0 00 A R 1 Rs o3 opc 00 Rn Rt
    if ((insn & 0x3F200C00) == 0x38200000) {
        const unsigned o3 = (insn >> 15) & 1, opc = (insn >> 12) & 7;
        const uint64_t addr = base_reg(c, rn);
        if (!o3) {
            set_xreg(c, rt, rmw_sized(size, opc, addr, xreg(c, rs)));
            return true;
        }
        if (opc == 0) {  // SWP
            set_xreg(c, rt, rmw_sized(size, 8, addr, xreg(c, rs)));
            return true;
        }
        if (opc == 4 && rs == 31 && ((insn >> 22) & 3) == 2) {  // LDAPR
            set_xreg(c, rt, load_sized(size, addr));
            return true;
        }
        return false;
    }
    // LDAPUR*/STLUR*: size 011001 opc 0 imm9 00 Rn Rt
    if ((insn & 0x3F200C00) == 0x19000000) {
        const unsigned opc = (insn >> 22) & 3;
        const uint64_t addr = base_reg(c, rn) + sign_extend((insn >> 12) & 0x1ff, 9);
        switch (opc) {
        case 0: store_sized(size, addr, xreg(c, rt)); return true;  // STLUR
        case 1: set_xreg(c, rt, load_sized(size, addr)); return true;  // LDAPUR
        case 2:                                                         // LDAPURS (64-bit)
            if (size == 3) return false;  // PRFM-like / unallocated
            set_xreg(c, rt, uint64_t(sign_extend(load_sized(size, addr), 8u << size)));
            return true;
        default:  // LDAPURS (32-bit)
            if (size >= 2) return false;
            set_xreg(c, rt, uint64_t(sign_extend(load_sized(size, addr), 8u << size)) & 0xffffffff);
            return true;
        }
    }
    return false;
}

namespace {
}  // namespace

struct Cpu::Callbacks final : Dynarmic::A64::UserCallbacks {
    Cpu* cpu = nullptr;
    uint32_t counter_frequency = kCntfrq;

    std::optional<uint32_t> MemoryReadCode(VAddr address) override {
        if (cpu->code_reader_) return cpu->code_reader_(address);
        return load<uint32_t>(address);
    }

    std::uint8_t MemoryRead8(VAddr a) override { return load<uint8_t>(a); }
    std::uint16_t MemoryRead16(VAddr a) override { return load<uint16_t>(a); }
    std::uint32_t MemoryRead32(VAddr a) override { return load<uint32_t>(a); }
    std::uint64_t MemoryRead64(VAddr a) override { return load<uint64_t>(a); }
    Vector MemoryRead128(VAddr a) override { return {load<uint64_t>(a), load<uint64_t>(a + 8)}; }

    void MemoryWrite8(VAddr a, std::uint8_t v) override { store(a, v); }
    void MemoryWrite16(VAddr a, std::uint16_t v) override { store(a, v); }
    void MemoryWrite32(VAddr a, std::uint32_t v) override { store(a, v); }
    void MemoryWrite64(VAddr a, std::uint64_t v) override { store(a, v); }
    void MemoryWrite128(VAddr a, Vector v) override {
        store(a, v[0]);
        store(a + 8, v[1]);
    }

    bool MemoryWriteExclusive8(VAddr a, std::uint8_t v, std::uint8_t e) override { return cas(a, v, e); }
    bool MemoryWriteExclusive16(VAddr a, std::uint16_t v, std::uint16_t e) override { return cas(a, v, e); }
    bool MemoryWriteExclusive32(VAddr a, std::uint32_t v, std::uint32_t e) override { return cas(a, v, e); }
    bool MemoryWriteExclusive64(VAddr a, std::uint64_t v, std::uint64_t e) override { return cas(a, v, e); }
    bool MemoryWriteExclusive128(VAddr a, Vector v, Vector e) override {
        unsigned __int128 nv = (unsigned __int128)v[1] << 64 | v[0];
        unsigned __int128 ev = (unsigned __int128)e[1] << 64 | e[0];
        return __sync_bool_compare_and_swap(reinterpret_cast<unsigned __int128*>(a), ev, nv);
    }

    void InterpreterFallback(VAddr pc, size_t num_instructions) override {
        // Dynarmic can merge adjacent instructions into one fallback call.
        for (size_t i = 0; i < num_instructions; ++i, pc += sizeof(uint32_t)) {
            const auto instruction = MemoryReadCode(pc);
            // Guest pointers are unsigned, so XPACI and XPACD leave them unchanged.
            // XPAC<I|D> Xd is 1101101011000001010 D 0011111 Rd.
            if (instruction && ((*instruction & 0xfffffbe0U) == 0xdac143e0U ||
                                emulate_extension(*cpu, *instruction)))
                continue;
            cpu->set_pc(pc);
            BOXARM_ERROR("no interpreter fallback at %#" PRIx64 " (opcode %08x)",
                         pc, instruction.value_or(0));
            cpu->dump_state();
            if (cpu->fault_hook_) cpu->fault_hook_();
            fatal("unsupported guest instruction");
        }
        cpu->set_pc(pc);
    }

    void CallSVC(std::uint32_t imm) override { cpu->svc_(*cpu, imm); }

    void ExceptionRaised(VAddr pc, Exception e) override {
        switch (e) {
        case Exception::Yield:
        case Exception::WaitForEvent:
        case Exception::WaitForInterrupt:
        case Exception::SendEvent:
        case Exception::SendEventLocal:
            return;  // hints: nops (Dynarmic has already moved PC past them)
        default:
            break;
        }
        BOXARM_ERROR("guest exception: %s at %#" PRIx64 " (opcode %08x)", exception_name(e), pc,
                     MemoryReadCode(pc).value_or(0));
        cpu->dump_state();
        if (cpu->fault_hook_) cpu->fault_hook_();
        fatal("guest crashed");
    }

    void AddTicks(std::uint64_t) override {}
    std::uint64_t GetTicksRemaining() override { return UINT64_MAX; }

    std::uint64_t GetCNTPCT() override {
        timespec ts;
        clock_gettime(CLOCK_MONOTONIC, &ts);
        return uint64_t(ts.tv_sec) * counter_frequency +
               uint64_t(ts.tv_nsec) * counter_frequency / 1'000'000'000;
    }
};

Cpu::Cpu(SvcHandler svc, size_t code_cache_size, uint32_t counter_frequency)
    : callbacks_(std::make_unique<Callbacks>()), svc_(std::move(svc)), processor_id_(alloc_processor_id()) {
    callbacks_->cpu = this;
    if (counter_frequency) callbacks_->counter_frequency = counter_frequency;

    Dynarmic::A64::UserConfig cfg;
    cfg.callbacks = callbacks_.get();
    cfg.tpidr_el0 = &tpidr_el0_;
    cfg.tpidrro_el0 = &tpidrro_el0_;
    cfg.cntfrq_el0 = callbacks_->counter_frequency;
    cfg.wall_clock_cntpct = true;
    cfg.dczid_el0 = 4;  // DC ZVA block = 64 bytes, as on Apple cores
    cfg.enable_cycle_counting = false;
    cfg.define_unpredictable_behaviour = true;
    cfg.code_cache_size = code_cache_size;
    // Exclusive loads/stores of all guest threads share one monitor.
    cfg.global_monitor = &monitor();
    cfg.processor_id = processor_id_;
    // Fastmem: guest addresses are host addresses, so loads and stores can be
    // emitted as direct host accesses based at 0 across the whole 64-bit
    // space. A faulting access falls back to the memory callbacks (and its
    // block is recompiled without fastmem).
    if (!getenv("BOXARM_NO_FASTMEM")) {
        cfg.fastmem_pointer = 0;
        cfg.fastmem_address_space_bits = 64;
        cfg.silently_mirror_fastmem = false;
        cfg.fastmem_exclusive_access = true;
    }
    jit_ = std::make_unique<Dynarmic::A64::Jit>(cfg);
    std::lock_guard lk(g_cpus_mu);
    g_cpus.insert(this);
}

Cpu::~Cpu() {
    {
        std::lock_guard lk(g_cpus_mu);
        g_cpus.erase(this);
    }
    jit_.reset();
    free_processor_id(processor_id_);
}

namespace {
thread_local Cpu* t_running = nullptr;
}

Cpu* Cpu::running() { return t_running; }

void Cpu::run() {
    halted_ = false;
    Cpu* const outer = t_running;
    t_running = this;
    owner_ = std::this_thread::get_id();
    while (!halted_) {
        apply_pending_invalidations();
        jit_->Run();
        if (!halted_ && interrupt_hook_) interrupt_hook_(*this);
    }
    t_running = outer;
}

void Cpu::prepare_guest_call(const Cpu& outer, uint64_t entry, uint64_t return_address,
                             std::span<const uint64_t> args) {
    if (args.size() > 8) fatal("guest callback has more than 8 register arguments");
    tpidrro_el0_ = outer.tpidrro_el0_;
    tpidr_el0_ = outer.tpidr_el0_;
    // Leave space below the outer frame and Darwin's 128-byte red zone.
    set_sp((outer.sp() - 1024) & ~uint64_t(15));
    for (size_t i = 0; i < args.size(); ++i) set_reg(static_cast<int>(i), args[i]);
    set_reg(30, return_address);
    set_pc(entry);
}

void Cpu::interrupt() { jit_->HaltExecution(); }

void Cpu::halt() {
    halted_ = true;
    jit_->HaltExecution();
}

uint64_t Cpu::reg(int i) const { return jit_->GetRegister(i); }
void Cpu::set_reg(int i, uint64_t v) { jit_->SetRegister(i, v); }
uint64_t Cpu::sp() const { return jit_->GetSP(); }
void Cpu::set_sp(uint64_t v) { jit_->SetSP(v); }
uint64_t Cpu::pc() const { return jit_->GetPC(); }
void Cpu::set_pc(uint64_t v) { jit_->SetPC(v); }
std::array<uint64_t, 2> Cpu::vec(int i) const { return jit_->GetVector(i); }
void Cpu::set_vec(int i, std::array<uint64_t, 2> v) { jit_->SetVector(i, v); }
uint32_t Cpu::fpcr() const { return jit_->GetFpcr(); }
uint32_t Cpu::fpsr() const { return jit_->GetFpsr(); }
void Cpu::set_fpsr(uint32_t value) { jit_->SetFpsr(value); }
void Cpu::set_fpcr(uint32_t value) { jit_->SetFpcr(value); }
uint32_t Cpu::nzcv() const { return jit_->GetPstate() & 0xf0000000; }
void Cpu::set_nzcv(uint32_t v) { jit_->SetPstate((jit_->GetPstate() & 0x0fffffff) | (v & 0xf0000000)); }

void Cpu::set_carry(bool c) {
    constexpr uint32_t kC = 1u << 29;
    const uint32_t p = jit_->GetPstate();
    jit_->SetPstate(c ? (p | kC) : (p & ~kC));
}

void Cpu::invalidate(uint64_t addr, uint64_t size) {
    {
        std::lock_guard lk(pending_mu_);
        pending_.emplace_back(addr, size);
        has_pending_.store(true, std::memory_order_release);
    }
    if (owner_ != std::this_thread::get_id()) interrupt();  // it applies them before it runs again
    else apply_pending_invalidations();
}

void Cpu::apply_pending_invalidations() {
    if (!has_pending_.load(std::memory_order_acquire)) return;
    std::vector<std::pair<uint64_t, uint64_t>> todo;
    {
        std::lock_guard lk(pending_mu_);
        todo.swap(pending_);
        has_pending_.store(false, std::memory_order_relaxed);
    }
    for (auto [a, n] : todo) jit_->InvalidateCacheRange(a, n);
}

void Cpu::invalidate_all(uint64_t addr, uint64_t size) {
    std::lock_guard lk(g_cpus_mu);
    for (Cpu* c : g_cpus) c->invalidate(addr, size);
}

void Cpu::dump_state() const {
    std::fprintf(stderr, "  pc  %016" PRIx64 "  sp  %016" PRIx64 "  nzcv %x\n", pc(), sp(), nzcv() >> 28);
    for (int i = 0; i < 31; i += 2) {
        if (i + 1 < 31)
            std::fprintf(stderr, "  x%-2d %016" PRIx64 "  x%-2d %016" PRIx64 "\n", i, reg(i), i + 1, reg(i + 1));
        else
            std::fprintf(stderr, "  x%-2d %016" PRIx64 "\n", i, reg(i));
    }
}

}  // namespace boxarm
