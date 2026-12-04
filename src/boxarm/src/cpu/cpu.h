#pragma once

#include <array>
#include <cstdint>
#include <functional>
#include <atomic>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <thread>
#include <utility>
#include <vector>

namespace Dynarmic::A64 {
class Jit;
}

namespace boxarm {

// One emulated arm64 thread. Guest addresses are host addresses (identity
// mapping), so memory callbacks dereference directly.
class Cpu {
public:
    // Called for `svc #imm`. PC already points past the svc.
    using SvcHandler = std::function<void(Cpu&, uint32_t imm)>;

    explicit Cpu(SvcHandler svc, size_t code_cache_size = 128u << 20,
                 uint32_t counter_frequency = 0);
    ~Cpu();
    Cpu(const Cpu&) = delete;
    Cpu& operator=(const Cpu&) = delete;

    // Runs until halt() is called or a fatal guest fault happens.
    void run();
    void halt();

    // Prepare this separate CPU for a nested AAPCS64 call with integer
    // register arguments. The owner installs its thread context before run().
    void prepare_guest_call(const Cpu& outer, uint64_t entry, uint64_t return_address,
                            std::span<const uint64_t> args);

    // Async-signal-safe: stop at the next block boundary and call the
    // interrupt hook (then keep running unless it halted us).
    void interrupt();
    using InterruptHook = std::function<void(Cpu&)>;
    void set_interrupt_hook(InterruptHook h) { interrupt_hook_ = std::move(h); }
    // The Cpu running guest code on this host thread (innermost), or nullptr.
    static Cpu* running();
    using FaultHook = std::function<void()>;
    void set_fault_hook(FaultHook hook) { fault_hook_ = std::move(hook); }
    using CodeReader = std::function<std::optional<uint32_t>(uint64_t)>;
    void set_code_reader(CodeReader reader) { code_reader_ = std::move(reader); }
    bool halted() const { return halted_; }

    uint64_t reg(int i) const;  // x0..x30
    void set_reg(int i, uint64_t v);
    uint64_t sp() const;
    void set_sp(uint64_t v);
    uint64_t pc() const;
    void set_pc(uint64_t v);
    std::array<uint64_t, 2> vec(int i) const;  // v0..v31 as {low, high}
    void set_vec(int i, std::array<uint64_t, 2> v);
    uint32_t fpcr() const;
    uint32_t fpsr() const;
    void set_fpsr(uint32_t value);
    void set_fpcr(uint32_t value);
    uint32_t nzcv() const;
    void set_nzcv(uint32_t v);
    void set_carry(bool c);

    // Called when guest code memory changes (munmap/mprotect/mmap over code).
    // Safe from any thread: a Cpu owned by another thread drops the range
    // before it next enters guest code.
    void invalidate(uint64_t addr, uint64_t size);
    // invalidate() on every live Cpu (all guest threads).
    static void invalidate_all(uint64_t addr, uint64_t size);

    uint64_t& tpidr_el0() { return tpidr_el0_; }
    uint64_t& tpidrro_el0() { return tpidrro_el0_; }

    void dump_state() const;

private:
    struct Callbacks;
    std::unique_ptr<Callbacks> callbacks_;
    std::unique_ptr<Dynarmic::A64::Jit> jit_;
    SvcHandler svc_;
    CodeReader code_reader_;
    FaultHook fault_hook_;
    uint64_t tpidr_el0_ = 0;
    uint64_t tpidrro_el0_ = 0;
    bool halted_ = false;
    InterruptHook interrupt_hook_;
    size_t processor_id_;
    std::thread::id owner_ = std::this_thread::get_id();
    std::mutex pending_mu_;
    std::vector<std::pair<uint64_t, uint64_t>> pending_;
    std::atomic<bool> has_pending_{false};

    void apply_pending_invalidations();
};

// Emulates one instruction Dynarmic does not decode (LSE atomics, RCpc).
bool emulate_extension(Cpu& cpu, uint32_t insn);

}  // namespace boxarm
