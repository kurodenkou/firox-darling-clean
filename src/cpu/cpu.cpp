#include "cpu/cpu.h"

#include <time.h>

#include <cinttypes>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include <dynarmic/interface/A64/a64.h>
#include <dynarmic/interface/A64/config.h>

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

}  // namespace

struct Cpu::Callbacks final : Dynarmic::A64::UserCallbacks {
    Cpu* cpu = nullptr;

    std::optional<std::uint32_t> MemoryReadCode(VAddr a) override { return load<uint32_t>(a); }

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
        BOXARM_ERROR("no interpreter fallback for %zu instruction(s) at %#" PRIx64 " (opcode %08x)",
                     num_instructions, pc, load<uint32_t>(pc));
        cpu->dump_state();
        fatal("unsupported guest instruction");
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
                     load<uint32_t>(pc));
        cpu->dump_state();
        fatal("guest crashed");
    }

    void AddTicks(std::uint64_t) override {}
    std::uint64_t GetTicksRemaining() override { return UINT64_MAX; }

    std::uint64_t GetCNTPCT() override {
        timespec ts;
        clock_gettime(CLOCK_MONOTONIC, &ts);
        return uint64_t(ts.tv_sec) * kCntfrq + uint64_t(ts.tv_nsec) * (kCntfrq / 1'000'000) / 1000;
    }
};

Cpu::Cpu(SvcHandler svc, size_t code_cache_size) : callbacks_(std::make_unique<Callbacks>()), svc_(std::move(svc)) {
    callbacks_->cpu = this;

    Dynarmic::A64::UserConfig cfg;
    cfg.callbacks = callbacks_.get();
    cfg.tpidr_el0 = &tpidr_el0_;
    cfg.tpidrro_el0 = &tpidrro_el0_;
    cfg.cntfrq_el0 = kCntfrq;
    cfg.dczid_el0 = 4;  // DC ZVA block = 64 bytes, as on Apple cores
    cfg.enable_cycle_counting = false;
    cfg.define_unpredictable_behaviour = true;
    cfg.code_cache_size = code_cache_size;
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
}

Cpu::~Cpu() = default;

namespace {
thread_local Cpu* t_running = nullptr;
}

Cpu* Cpu::running() { return t_running; }

void Cpu::run() {
    halted_ = false;
    Cpu* const outer = t_running;
    t_running = this;
    while (!halted_) {
        jit_->Run();
        if (!halted_ && interrupt_hook_) interrupt_hook_(*this);
    }
    t_running = outer;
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
uint32_t Cpu::nzcv() const { return jit_->GetPstate() & 0xf0000000; }
void Cpu::set_nzcv(uint32_t v) { jit_->SetPstate((jit_->GetPstate() & 0x0fffffff) | (v & 0xf0000000)); }

void Cpu::set_carry(bool c) {
    constexpr uint32_t kC = 1u << 29;
    const uint32_t p = jit_->GetPstate();
    jit_->SetPstate(c ? (p | kC) : (p & ~kC));
}

void Cpu::invalidate(uint64_t addr, uint64_t size) { jit_->InvalidateCacheRange(addr, size); }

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
