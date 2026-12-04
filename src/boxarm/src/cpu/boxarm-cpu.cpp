#include "cpu/boxarm-cpu.h"

#include "cpu/cpu.h"
#include "cpu/native-call.h"

struct boxarm_cpu {
    boxarm_cpu_svc_handler svc = nullptr;
    void* svc_context = nullptr;
    boxarm::Cpu core;

    explicit boxarm_cpu(uint32_t counter_frequency)
        : core([this](boxarm::Cpu& cpu, uint32_t immediate) {
            if (svc)
                svc(this, immediate, svc_context);
            else
                cpu.halt();
        }, 128u << 20, counter_frequency) {}
};

boxarm_cpu* boxarm_cpu_create(uint32_t counter_frequency) {
    try {
        return new boxarm_cpu(counter_frequency);
    } catch (...) {
        return nullptr;
    }
}

void boxarm_cpu_destroy(boxarm_cpu* cpu) { delete cpu; }

void boxarm_cpu_set_svc_handler(boxarm_cpu* cpu, boxarm_cpu_svc_handler handler, void* context) {
    cpu->svc = handler;
    cpu->svc_context = context;
}

void boxarm_cpu_set_interrupt_hook(boxarm_cpu* cpu, boxarm_cpu_interrupt_hook hook, void* context) {
    if (hook) {
        cpu->core.set_interrupt_hook([cpu, hook, context](boxarm::Cpu&) { hook(cpu, context); });
    } else {
        cpu->core.set_interrupt_hook({});
    }
}

void boxarm_cpu_prepare_guest_call(boxarm_cpu* inner, const boxarm_cpu* outer,
                                   uint64_t entry, uint64_t return_address,
                                   const uint64_t* args, size_t count) {
    inner->core.prepare_guest_call(outer->core, entry, return_address, {args, count});
}

void boxarm_cpu_run(boxarm_cpu* cpu) { cpu->core.run(); }
void boxarm_cpu_halt(boxarm_cpu* cpu) { cpu->core.halt(); }
void boxarm_cpu_interrupt(boxarm_cpu* cpu) { cpu->core.interrupt(); }
uint64_t boxarm_cpu_get_reg(const boxarm_cpu* cpu, unsigned index) { return cpu->core.reg(index); }
void boxarm_cpu_set_reg(boxarm_cpu* cpu, unsigned index, uint64_t value) { cpu->core.set_reg(index, value); }
uint64_t boxarm_cpu_get_pc(const boxarm_cpu* cpu) { return cpu->core.pc(); }
void boxarm_cpu_set_pc(boxarm_cpu* cpu, uint64_t value) { cpu->core.set_pc(value); }
uint64_t boxarm_cpu_get_sp(const boxarm_cpu* cpu) { return cpu->core.sp(); }
void boxarm_cpu_set_sp(boxarm_cpu* cpu, uint64_t value) { cpu->core.set_sp(value); }
void boxarm_cpu_get_vec(const boxarm_cpu* cpu, unsigned index, uint64_t value[2]) {
    auto vec = cpu->core.vec(index);
    value[0] = vec[0];
    value[1] = vec[1];
}

void boxarm_cpu_set_vec(boxarm_cpu* cpu, unsigned index, const uint64_t value[2]) {
    cpu->core.set_vec(index, {value[0], value[1]});
}

uint32_t boxarm_cpu_get_fpcr(const boxarm_cpu* cpu) { return cpu->core.fpcr(); }
uint32_t boxarm_cpu_get_fpsr(const boxarm_cpu* cpu) { return cpu->core.fpsr(); }
void boxarm_cpu_set_fpsr(boxarm_cpu* cpu, uint32_t value) { cpu->core.set_fpsr(value); }
void boxarm_cpu_set_fpcr(boxarm_cpu* cpu, uint32_t value) { cpu->core.set_fpcr(value); }
void boxarm_cpu_set_carry(boxarm_cpu* cpu, int carry) { cpu->core.set_carry(carry != 0); }
void boxarm_cpu_set_tpidr(boxarm_cpu* cpu, uint64_t value) { cpu->core.tpidr_el0() = value; }
void boxarm_cpu_set_tpidrro(boxarm_cpu* cpu, uint64_t value) { cpu->core.tpidrro_el0() = value; }
int boxarm_cpu_call_native_leaf(boxarm_cpu* cpu, void* fn, const char* signature) {
    return boxarm::call_native_leaf(cpu->core, fn, signature);
}

void boxarm_cpu_invalidate_all(uint64_t address, uint64_t size) { boxarm::Cpu::invalidate_all(address, size); }
