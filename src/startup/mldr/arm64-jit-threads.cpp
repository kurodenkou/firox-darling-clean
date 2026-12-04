/*
 This file is part of Darling.
 Copyright (C) 2026 Darling Developers
 Licensed under GPLv3.
*/

#include "arm64-jit-internal.h"

int Arm64JitCallbacks::create_guest_thread(const uint64_t* args) {
    constexpr uint32_t custom_stack = 0x01000000;
    constexpr uint32_t suspended = 0x20000000;
    constexpr uint32_t tsd_base_set = 0x10000000;
    const auto stack = args[2];
    const auto self = args[3];
    const auto flags = static_cast<uint32_t>(args[4]);
    auto space = address_space_.shared_from_this();
    if (!space->thread_entry || !(flags & custom_stack) || (flags & suspended) ||
        (stack & 15) || stack < 16 || !guest_buffer(stack - 16, 16))
        return EINVAL;
    auto* port_slot = guest_buffer(self + space->tsd_offset + space->thread_port_offset, sizeof(uint32_t));
    if (!self || !port_slot || !guest_buffer(self + space->tsd_offset, sizeof(uint64_t)))
        return EFAULT;

    std::promise<int> started;
    auto status = started.get_future();
    size_t processor = 1;
    {
        std::lock_guard<std::mutex> lock(space->mutex);
        while (processor < space->processor_count && space->workers.test(processor))
            ++processor;
        if (processor == space->processor_count)
            return EAGAIN;
        space->workers.set(processor);
    }
    const auto function = args[0];
    const auto argument = args[1];
    try {
        std::thread([space, processor, stack, self, function, argument, flags, port_slot,
                     root = root_path, started = std::move(started)]() mutable {
            Arm64JitCallbacks child(*space);
            child.root_path = std::move(root);
            const uint64_t tsd = self + space->tsd_offset;
            const int fd = __mldr_create_rpc_socket();
            __mldr_worker_rpc_socket_fd = fd;
            int stack_marker;
            const bool checked_in = fd >= 0 && dserver_rpc_checkin(false, &stack_marker, -1) == 0;
            uint32_t port = 0;
            if (!checked_in || dserver_rpc_thread_self_trap(&port) < 0 || !port ||
                dserver_rpc_set_thread_handles(self, tsd + space->dispatch_offset) < 0) {
                started.set_value(EAGAIN);
            } else {
                std::memcpy(port_slot, &port, sizeof(port));
                boxarm::Cpu jit([&child](boxarm::Cpu&, uint32_t immediate) {
                    child.CallSVC(immediate);
                }, 32u << 20, 1'000'000'000);
                jit.tpidrro_el0() = tsd;
                child.attach_cpu(jit);
                jit.set_pc(space->thread_entry);
                jit.set_sp(stack);
                jit.set_reg(0, self);
                jit.set_reg(1, port);
                jit.set_reg(2, function);
                jit.set_reg(3, argument);
                jit.set_reg(4, stack);
                jit.set_reg(5, flags | tsd_base_set);
                started.set_value(0);
                {
                    arm64_signals::ThreadScope signal_scope(jit);
                    jit.run();
                }
                if (!child.thread_exited)
                    _exit(1);
            }
            if (checked_in)
                dserver_rpc_checkout(-1, false);
            if (fd >= 0)
                __mldr_close_rpc_socket(fd);
            std::lock_guard<std::mutex> lock(space->mutex);
            space->workers.reset(processor);
        }).detach();
    } catch (const std::system_error&) {
        std::lock_guard<std::mutex> lock(space->mutex);
        space->workers.reset(processor);
        return EAGAIN;
    }
    return status.get();
}
