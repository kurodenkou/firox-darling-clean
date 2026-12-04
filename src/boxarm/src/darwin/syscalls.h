#pragma once

#include <cstdint>

namespace boxarm {

class Cpu;
class Process;

// Darwin BSD syscall result: on error the kernel sets the carry flag and puts
// the (Darwin) errno in x0.
struct BsdResult {
    uint64_t x0 = 0;
    uint64_t x1 = 0;
    bool error = false;
    bool set_x1 = false;

    static BsdResult ok(uint64_t v) { return {v, 0, false, false}; }
    static BsdResult err(int darwin_errno) { return {uint64_t(darwin_errno), 0, true, false}; }
};

// Where guest traps go. LinuxBackend translates straight to Linux; a Darling
// backend (darlingserver + Darling's Mach emulation) implements the same
// interface for full macOS semantics.
class SyscallBackend {
public:
    virtual ~SyscallBackend() = default;
    virtual BsdResult bsd(Process& proc, Cpu& cpu, int number, const uint64_t* args) = 0;
    virtual uint64_t mach_trap(Process& proc, Cpu& cpu, int number, const uint64_t* args) = 0;
};

class LinuxBackend final : public SyscallBackend {
public:
    BsdResult bsd(Process& proc, Cpu& cpu, int number, const uint64_t* args) override;
    uint64_t mach_trap(Process& proc, Cpu& cpu, int number, const uint64_t* args) override;
};

// Entry point wired into Cpu as the SVC handler.
void dispatch_svc(Process& proc, SyscallBackend& backend, Cpu& cpu, uint32_t imm);

// Linux errno -> Darwin errno.
int darwin_errno(int linux_errno);

}  // namespace boxarm
