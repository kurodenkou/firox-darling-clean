#ifndef BOXARM_CPU_H
#define BOXARM_CPU_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* One guest thread. Its mapped guest addresses must equal host addresses.
 * Create, run and destroy it on the owning host thread. */
typedef struct boxarm_cpu boxarm_cpu;
typedef void (*boxarm_cpu_svc_handler)(boxarm_cpu*, uint32_t immediate, void* context);
typedef void (*boxarm_cpu_interrupt_hook)(boxarm_cpu*, void* context);

/* A zero counter frequency selects the standalone default (24 MHz). */
boxarm_cpu* boxarm_cpu_create(uint32_t counter_frequency);
void boxarm_cpu_destroy(boxarm_cpu* cpu);
void boxarm_cpu_set_svc_handler(boxarm_cpu* cpu, boxarm_cpu_svc_handler handler, void* context);
void boxarm_cpu_set_interrupt_hook(boxarm_cpu* cpu, boxarm_cpu_interrupt_hook hook, void* context);
/* Prepare a separate CPU for a nested call with up to eight register
 * arguments. The caller runs it and handles the return stub's SVC. */
void boxarm_cpu_prepare_guest_call(boxarm_cpu* inner, const boxarm_cpu* outer,
                                   uint64_t entry, uint64_t return_address,
                                   const uint64_t* args, size_t count);
void boxarm_cpu_run(boxarm_cpu* cpu);
void boxarm_cpu_halt(boxarm_cpu* cpu);
void boxarm_cpu_interrupt(boxarm_cpu* cpu);
uint64_t boxarm_cpu_get_reg(const boxarm_cpu* cpu, unsigned index);
void boxarm_cpu_set_reg(boxarm_cpu* cpu, unsigned index, uint64_t value);
uint64_t boxarm_cpu_get_pc(const boxarm_cpu* cpu);
void boxarm_cpu_set_pc(boxarm_cpu* cpu, uint64_t value);
uint64_t boxarm_cpu_get_sp(const boxarm_cpu* cpu);
void boxarm_cpu_set_sp(boxarm_cpu* cpu, uint64_t value);
void boxarm_cpu_get_vec(const boxarm_cpu* cpu, unsigned index, uint64_t value[2]);
void boxarm_cpu_set_vec(boxarm_cpu* cpu, unsigned index, const uint64_t value[2]);
uint32_t boxarm_cpu_get_fpcr(const boxarm_cpu* cpu);
uint32_t boxarm_cpu_get_fpsr(const boxarm_cpu* cpu);
void boxarm_cpu_set_fpsr(boxarm_cpu* cpu, uint32_t value);
void boxarm_cpu_set_fpcr(boxarm_cpu* cpu, uint32_t value);
void boxarm_cpu_set_carry(boxarm_cpu* cpu, int carry);
void boxarm_cpu_set_tpidr(boxarm_cpu* cpu, uint64_t value);
void boxarm_cpu_set_tpidrro(boxarm_cpu* cpu, uint64_t value);
/* Returns zero if the scalar/pointer signature cannot be marshalled. */
int boxarm_cpu_call_native_leaf(boxarm_cpu* cpu, void* fn, const char* signature);
void boxarm_cpu_invalidate_all(uint64_t address, uint64_t size);

#ifdef __cplusplus
}
#endif
#endif
