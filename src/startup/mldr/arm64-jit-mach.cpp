/*
 This file is part of Darling.
 Copyright (C) 2026 Darling Developers
 Licensed under GPLv3.
*/

#include "arm64-jit-internal.h"

// ----- Mach trap numbers (Apple ARM64) -----
#define MACH_TRAP_PORT_DEALLOCATE       -18
#define MACH_TRAP_PORT_MOD_REFS         -19
#define MACH_TRAP_PORT_INSERT_RIGHT     -21
#define MACH_TRAP_PORT_ALLOCATE         -16
#define MACH_TRAP_MSG_OVERWRITE         -32
#define MACH_TRAP_MSG                   -31  // mach_msg
#define MACH_TRAP_REPLY_PORT            -26  // mach_reply_port
#define MACH_TRAP_THREAD_SELF           -27  // mach_thread_self
#define MACH_TRAP_TASK_SELF             -28  // mach_task_self
#define MACH_TRAP_HOST_SELF             -29  // mach_host_self
#define MACH_TRAP_VM_ALLOCATE            -10  // vm_allocate
#define MACH_TRAP_VM_DEALLOCATE          -12  // vm_deallocate
#define MACH_TRAP_VM_PROTECT             -14  // vm_protect
#define MACH_TRAP_VM_MAP                 -15   // vm_map
#define MACH_TRAP_MACH_TIME              -3  // mach_absolute_time
#define MACH_TRAP_TIMEBASE_INFO         -89  // mach_timebase_info
#define MACH_TRAP_SWITCH                 -61  // thread_switch
#define MACH_TRAP_SEMAPHORE_SIGNAL       -33  // semaphore_signal
#define MACH_TRAP_SEMAPHORE_WAIT         -36  // semaphore_wait
#define MACH_TRAP_SEMAPHORE_SIGNAL_ALL   -34  // semaphore_signal_all
#define MACH_TRAP_SEMAPHORE_WAIT_SIGNAL  -37  // semaphore_wait_signal
#define MACH_TRAP_PID_FOR_TASK           -46  // pid_for_task
#define MACH_TRAP_TASK_NAME_FOR_PID      -44  // task_name_for_pid
#define MACH_TRAP_WAIT4                 -106
#define MACH_TRAP_MKPEXIT               -107

// For xnu/darling emulation, the mach trap numbers are signed integers.
// Positive values are Unix syscalls. Negative values are mach traps.
// We encode them in x16: positive for Unix syscall, negative for mach trap.

// ---------------------------------------------------------------------------
// Mach trap dispatch
// ---------------------------------------------------------------------------
void Arm64JitCallbacks::handle_mach_trap() {
    const int32_t trap_num = static_cast<int32_t>(jit_ptr->reg(16));

    switch (trap_num) {
    case MACH_TRAP_PORT_ALLOCATE: {
        auto* name = reinterpret_cast<uint32_t*>(
                guest_buffer(jit_ptr->reg(2), sizeof(uint32_t)));
        const int result = name ? dserver_rpc_mach_port_allocate(
                jit_ptr->reg(0), jit_ptr->reg(1), name) : 4;
        jit_ptr->set_reg(0, static_cast<uint32_t>(result));
        break;
    }
    case MACH_TRAP_PORT_DEALLOCATE:
        jit_ptr->set_reg(0, dserver_rpc_mach_port_deallocate(
                jit_ptr->reg(0), jit_ptr->reg(1)));
        break;
    case MACH_TRAP_PORT_INSERT_RIGHT:
        jit_ptr->set_reg(0, static_cast<uint32_t>(dserver_rpc_mach_port_insert_right(
                jit_ptr->reg(0), jit_ptr->reg(1),
                jit_ptr->reg(2), jit_ptr->reg(3))));
        break;
    case MACH_TRAP_PORT_MOD_REFS:
        jit_ptr->set_reg(0, dserver_rpc_mach_port_mod_refs(
                jit_ptr->reg(0), jit_ptr->reg(1),
                jit_ptr->reg(2), jit_ptr->reg(3)));
        break;
    case -20: // mach_port_move_member
        jit_ptr->set_reg(0, dserver_rpc_mach_port_move_member(
                jit_ptr->reg(0), jit_ptr->reg(1), jit_ptr->reg(2)));
        break;
    case -22: // mach_port_insert_member
        jit_ptr->set_reg(0, dserver_rpc_mach_port_insert_member(
                jit_ptr->reg(0), jit_ptr->reg(1), jit_ptr->reg(2)));
        break;
    case -23: // mach_port_extract_member
        jit_ptr->set_reg(0, dserver_rpc_mach_port_extract_member(
                jit_ptr->reg(0), jit_ptr->reg(1), jit_ptr->reg(2)));
        break;
    case -24: { // mach_port_construct
        constexpr size_t options_size = 24;
        void* options = guest_buffer(jit_ptr->reg(1), options_size);
        auto* name = reinterpret_cast<uint32_t*>(
                guest_buffer(jit_ptr->reg(3), sizeof(uint32_t)));
        const int result = options && name ? dserver_rpc_mach_port_construct(
                jit_ptr->reg(0), options, jit_ptr->reg(2), name) : 4;
        jit_ptr->set_reg(0, static_cast<uint32_t>(result));
        break;
    }
    case -25: // mach_port_destruct
        jit_ptr->set_reg(0, dserver_rpc_mach_port_destruct(
                jit_ptr->reg(0), jit_ptr->reg(1),
                jit_ptr->reg(2), jit_ptr->reg(3)));
        break;
    case -59: // swtch_pri
    case -60: // swtch
        sched_yield();
        jit_ptr->set_reg(0, 0);
        break;
    case -91: { // mk_timer_create
        uint32_t name = 0;
        const int status = dserver_rpc_mk_timer_create(&name);
        jit_ptr->set_reg(0, status == 0 ? name : 0);
        break;
    }
    case -92: // mk_timer_destroy
        jit_ptr->set_reg(0, dserver_rpc_mk_timer_destroy(jit_ptr->reg(0)));
        break;
    case -93: // mk_timer_arm
        jit_ptr->set_reg(0, dserver_rpc_mk_timer_arm(
                jit_ptr->reg(0), jit_ptr->reg(1)));
        break;
    case -94: { // mk_timer_cancel
        const uint64_t address = jit_ptr->reg(1);
        auto* result_time = reinterpret_cast<uint64_t*>(guest_buffer(address, sizeof(uint64_t)));
        const int status = address && !result_time ? 4 :
            dserver_rpc_mk_timer_cancel(jit_ptr->reg(0), result_time);
        jit_ptr->set_reg(0, static_cast<uint32_t>(status));
        break;
    }
    case MACH_TRAP_MSG_OVERWRITE:
    case MACH_TRAP_MSG:
        mach_msg_trap();
        break;
    case MACH_TRAP_REPLY_PORT:
        mach_reply_port();
        break;
    case MACH_TRAP_THREAD_SELF:
        mach_thread_self();
        break;
    case MACH_TRAP_TASK_SELF:
        mach_task_self();
        break;
    case MACH_TRAP_HOST_SELF:
        mach_host_self();
        break;
    case MACH_TRAP_VM_DEALLOCATE:
        vm_deallocate_trap();
        break;
    case MACH_TRAP_VM_PROTECT:
        vm_protect_trap();
        break;
    case MACH_TRAP_VM_ALLOCATE:
    case MACH_TRAP_VM_MAP:
        vm_map_trap();
        break;
    case MACH_TRAP_MACH_TIME:
        mach_absolute_time_trap();
        break;
    case MACH_TRAP_TIMEBASE_INFO: {
        const uint32_t timebase[]{1, 1}; // mach_absolute_time returns nanoseconds.
        auto* output = guest_buffer(jit_ptr->reg(0), sizeof(timebase));
        if (output)
            std::memcpy(output, timebase, sizeof(timebase));
        jit_ptr->set_reg(0, output ? 0 : 4); // KERN_INVALID_ARGUMENT
        break;
    }
    case MACH_TRAP_SWITCH:
        thread_switch_trap();
        break;
    case MACH_TRAP_SEMAPHORE_SIGNAL:
        semaphore_signal_trap();
        break;
    case MACH_TRAP_SEMAPHORE_WAIT:
        semaphore_wait_trap();
        break;
    case MACH_TRAP_SEMAPHORE_SIGNAL_ALL:
        semaphore_signal_all_trap();
        break;
    case MACH_TRAP_SEMAPHORE_WAIT_SIGNAL:
        semaphore_wait_signal_trap();
        break;
    case -38: // semaphore_timedwait
    case -39: { // semaphore_timedwait_signal
        const auto wait_name = jit_ptr->reg(0);
        const int result = trap_num == -38
            ? dserver_rpc_semaphore_timedwait(wait_name, jit_ptr->reg(1), jit_ptr->reg(2))
            : dserver_rpc_semaphore_timedwait_signal(wait_name, jit_ptr->reg(1),
                jit_ptr->reg(2), jit_ptr->reg(3));
        jit_ptr->set_reg(0, result == -EINTR ? 14 : result < 0 ? 5 : result);
        break;
    }
    case MACH_TRAP_PID_FOR_TASK:
        pid_for_task_trap();
        break;
    case MACH_TRAP_TASK_NAME_FOR_PID:
        task_name_for_pid_trap();
        break;
    default:
        fprintf(stderr, "arm64 JIT: unhandled mach trap %lld (0x%llx)\n",
                (long long)trap_num, (long long)trap_num);
        jit_ptr->set_reg(0, 46); // KERN_NOT_SUPPORTED
        jit_ptr->set_reg(1, 0);
        break;
    }
}

// ============================================================================
// Mach trap implementations
// ============================================================================

// mach_msg trap - the core of all Mach IPC
// In Darwin arm64: mach_msg(msg, option, send_size, rcv_size, rcv_name, timeout, notify)
void Arm64JitCallbacks::mach_msg_trap() {
    const bool overwrite = static_cast<int32_t>(jit_ptr->reg(16)) == MACH_TRAP_MSG_OVERWRITE;
    auto* msg = host_pointer(jit_ptr->reg(0));
    auto* receive_msg = overwrite ? host_pointer(jit_ptr->reg(7)) : msg;
    const int32_t option = jit_ptr->reg(1);
    int result;
    do {
        result = dserver_rpc_mach_msg_overwrite(msg, option, jit_ptr->reg(2),
                jit_ptr->reg(3), jit_ptr->reg(4), jit_ptr->reg(5),
                jit_ptr->reg(6), receive_msg);
    } while (result == -EINTR && !(option & (0x40 | 0x400)));
    if (result == -EINTR)
        result = (option & 0x1) && (option & 0x40) ? 0x10000007 : 0x10004005;
    else if (result < 0) {
        fprintf(stderr, "arm64 JIT: mach_msg RPC failed: %d\n", result);
        result = 0x10000003; // MACH_SEND_INVALID_DEST
    }
    jit_ptr->set_reg(0, static_cast<uint32_t>(result));
}

void Arm64JitCallbacks::mach_reply_port() {
    uint32_t port = 0;
    dserver_rpc_mach_reply_port(&port);
    jit_ptr->set_reg(0, port);
}

void Arm64JitCallbacks::mach_thread_self() {
    uint32_t port = 0;
    dserver_rpc_thread_self_trap(&port);
    jit_ptr->set_reg(0, port);
}

void Arm64JitCallbacks::mach_task_self() {
    uint32_t port = 0;
    dserver_rpc_task_self_trap(&port);
    jit_ptr->set_reg(0, port);
}

void Arm64JitCallbacks::mach_host_self() {
    uint32_t port = 0;
    dserver_rpc_host_self_trap(&port);
    jit_ptr->set_reg(0, port);
}

void Arm64JitCallbacks::vm_deallocate_trap() {
    uint64_t a[7];
    for (int i = 0; i < 7; i++)
        a[i] = jit_ptr->reg(i);

    // vm_deallocate(task, addr, size)
    uint64_t addr = a[1];
    uint64_t size = a[2];

    const auto start = addr & ~uint64_t{4095};
    if (size > UINT64_MAX - (addr - start) - 4095) {
        jit_ptr->set_reg(0, 4); // KERN_INVALID_ARGUMENT
        return;
    }
    const auto length = page_round(size + (addr - start));
    if (length && (!is_identity_mapping(start, length) ||
                   munmap(reinterpret_cast<void*>(start), length) != 0)) {
        jit_ptr->set_reg(0, 4); // KERN_INVALID_ARGUMENT
        return;
    }
    if (length) {
        remove_mapping(start, length);
        boxarm::Cpu::invalidate_all(start, length);
    }
    jit_ptr->set_reg(0, 0); // KERN_SUCCESS
    jit_ptr->set_reg(1, 0);
}

void Arm64JitCallbacks::vm_protect_trap() {
    uint64_t a[7];
    for (int i = 0; i < 7; i++)
        a[i] = jit_ptr->reg(i);

    // vm_protect(task, addr, size, set_max, new_protection)
    uint64_t addr = a[1];
    uint64_t size = a[2];
    int prot = (int)a[4];

    int linux_prot = 0;
    if (prot & 0x1) linux_prot |= PROT_READ;
    if (prot & 0x2) linux_prot |= PROT_WRITE;
    if (prot & 0x4) linux_prot |= PROT_EXEC;

    if (!is_identity_mapping(addr, size) ||
        mprotect(reinterpret_cast<void*>(addr), size, linux_prot) < 0) {
        jit_ptr->set_reg(0, 4); // KERN_INVALID_ARGUMENT
        return;
    }
    boxarm::Cpu::invalidate_all(addr, page_round(size));
    jit_ptr->set_reg(0, 0); // KERN_SUCCESS
    jit_ptr->set_reg(1, 0);
}

void Arm64JitCallbacks::vm_map_trap() {
    auto* output = guest_buffer(jit_ptr->reg(1), sizeof(uint64_t));
    const auto size = jit_ptr->reg(2);
    const bool allocate = static_cast<int32_t>(jit_ptr->reg(16)) == MACH_TRAP_VM_ALLOCATE;
    const auto mask = allocate ? 0 : jit_ptr->reg(3);
    const auto flags = jit_ptr->reg(allocate ? 3 : 4);
    const auto protection = allocate ? PROT_READ | PROT_WRITE : jit_ptr->reg(5) & 7;
    const auto alignment = mask + 1;
    if (!output || !size || size > UINT64_MAX - 4095 || !alignment || (mask & alignment)) {
        jit_ptr->set_reg(0, 4); // KERN_INVALID_ARGUMENT
        return;
    }

    uint64_t hint;
    std::memcpy(&hint, output, sizeof(hint));
    const auto length = page_round(size);
    const bool anywhere = (flags & 1) != 0; // VM_FLAGS_ANYWHERE
    const auto padding = anywhere && alignment > 4096 ? alignment - 4096 : 0;
    if (length > UINT64_MAX - padding || (!anywhere && (hint & (mask | 4095)))) {
        jit_ptr->set_reg(0, 4); // KERN_INVALID_ARGUMENT
        return;
    }
    int map_flags = MAP_ANONYMOUS | MAP_PRIVATE;
    if (!anywhere)
        map_flags |= MAP_FIXED_NOREPLACE;

    const auto mapped_length = length + padding;
    void* mapping = mmap(reinterpret_cast<void*>(hint), mapped_length, protection,
                         map_flags, -1, 0);
    if (mapping == MAP_FAILED) {
        jit_ptr->set_reg(0, 3); // KERN_NO_SPACE
        return;
    }
    const auto base = reinterpret_cast<uintptr_t>(mapping);
    if (!anywhere && base != hint) {
        munmap(mapping, mapped_length);
        jit_ptr->set_reg(0, 3); // KERN_NO_SPACE
        return;
    }
    const auto aligned = (base + mask) & ~mask;
    const auto leading = aligned - base;
    const auto trailing = padding - leading;
    if (leading)
        munmap(mapping, leading);
    if (trailing)
        munmap(reinterpret_cast<void*>(aligned + length), trailing);
    add_mapping(aligned, length, reinterpret_cast<uint8_t*>(aligned));
    std::memcpy(output, &aligned, sizeof(aligned));
    jit_ptr->set_reg(0, 0);
}

void Arm64JitCallbacks::mach_absolute_time_trap() {
    jit_ptr->set_reg(0, counter());
    jit_ptr->set_reg(1, 0);
}

void Arm64JitCallbacks::thread_switch_trap() {
    // thread_switch(thread, option, time)
    sched_yield();
    jit_ptr->set_reg(0, 0);
    jit_ptr->set_reg(1, 0);
}

void Arm64JitCallbacks::task_get_special_port_trap() {
    uint64_t a[7];
    for (int i = 0; i < 7; i++)
        a[i] = jit_ptr->reg(i);

    // task_get_special_port(task, which, *port)
    // which=1 -> TASK_KERNEL_PORT, which=2->TASK_HOST_PORT
    uint32_t which = (uint32_t)a[1];
    uint32_t port = 99; // dummy port

    uint8_t* port_ptr = host_pointer(a[2]);
    if (port_ptr) {
        uint32_t p = port;
        memcpy(port_ptr, &p, sizeof(p));
    }

    jit_ptr->set_reg(0, 0); // KERN_SUCCESS
    jit_ptr->set_reg(1, 0);
}

void Arm64JitCallbacks::task_set_special_port_trap() {
    jit_ptr->set_reg(0, 0);
    jit_ptr->set_reg(1, 0);
}

void Arm64JitCallbacks::pid_for_task_trap() {
    uint64_t a[7];
    for (int i = 0; i < 7; i++)
        a[i] = jit_ptr->reg(i);

    uint32_t pid = (uint32_t)getpid();
    uint8_t* pid_ptr = host_pointer(a[1]);
    if (pid_ptr) {
        memcpy(pid_ptr, &pid, sizeof(pid));
    }

    jit_ptr->set_reg(0, 0);
    jit_ptr->set_reg(1, 0);
}

void Arm64JitCallbacks::task_name_for_pid_trap() {
    uint64_t a[7];
    for (int i = 0; i < 7; i++)
        a[i] = jit_ptr->reg(i);

    // Use a dummy port
    uint32_t* port_out = (uint32_t*)host_pointer(a[2]);
    if (port_out) *port_out = 42;

    jit_ptr->set_reg(0, 0);
    jit_ptr->set_reg(1, 0);
}

void Arm64JitCallbacks::semaphore_signal_trap() {
    const int result = dserver_rpc_semaphore_signal(jit_ptr->reg(0));
    jit_ptr->set_reg(0, result < 0 ? 5 : result);
}

void Arm64JitCallbacks::semaphore_wait_trap() {
    const int result = dserver_rpc_semaphore_wait(jit_ptr->reg(0));
    jit_ptr->set_reg(0, result == -EINTR ? 14 : result < 0 ? 5 : result);
}

void Arm64JitCallbacks::semaphore_signal_all_trap() {
    const int result = dserver_rpc_semaphore_signal_all(jit_ptr->reg(0));
    jit_ptr->set_reg(0, result < 0 ? 5 : result);
}

void Arm64JitCallbacks::semaphore_wait_signal_trap() {
    const int result = dserver_rpc_semaphore_wait_signal(jit_ptr->reg(0), jit_ptr->reg(1));
    jit_ptr->set_reg(0, result == -EINTR ? 14 : result < 0 ? 5 : result);
}

void Arm64JitCallbacks::bootstrap_register_trap() {
    jit_ptr->set_reg(0, 0); // KERN_SUCCESS
    jit_ptr->set_reg(1, 0);
}
