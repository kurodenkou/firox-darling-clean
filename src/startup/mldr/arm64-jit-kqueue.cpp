/*
 This file is part of Darling.
 Copyright (C) 2026 Darling Developers
 Licensed under GPLv3.
*/

#include "arm64-jit-internal.h"
#include "arm64-kqueue.h"

// The guest kqueue implementation uses Linux event and timer descriptors.
// Return negative Darwin errno for POSIX failures and RPC status for dserver calls.
long Arm64JitCallbacks::handle_kqueue_call() {
    const auto op = jit_ptr->reg(16);
    uint64_t args[5];
    for (unsigned i = 0; i < 5; ++i)
        args[i] = jit_ptr->reg(i);
    const auto fd = static_cast<int>(args[0]);
    long result;
    switch (op) {
    case ARM64_KQ_EPOLL_CREATE:
        result = epoll_create(fd);
        break;
    case ARM64_KQ_EPOLL_CTL: {
        auto* event = reinterpret_cast<epoll_event*>(guest_buffer(args[3], sizeof(epoll_event)));
        if (!event && args[1] != EPOLL_CTL_DEL)
            return -14;
        result = epoll_ctl(fd, args[1], args[2], event);
        break;
    }
    case ARM64_KQ_EPOLL_WAIT: {
        const auto count = static_cast<int>(args[2]);
        if (count <= 0)
            return -22;
        auto* events = reinterpret_cast<epoll_event*>(guest_buffer(args[1], count * sizeof(epoll_event)));
        if (!events)
            return -14;
        result = epoll_wait(fd, events, count, args[3]);
        break;
    }
    case ARM64_KQ_EVENTFD:
        result = eventfd(static_cast<unsigned>(args[0]), args[1]);
        break;
    case ARM64_KQ_EVENTFD_WRITE:
        result = eventfd_write(fd, args[1]);
        break;
    case ARM64_KQ_INOTIFY_INIT:
        result = inotify_init1(static_cast<int>(args[0]));
        break;
    case ARM64_KQ_INOTIFY_ADD_WATCH: {
        const auto path = guest_path(args[1]);
        if (!path)
            return -14;
        result = inotify_add_watch(fd, path->c_str(), args[2]);
        break;
    }
    case ARM64_KQ_SIGNALFD: {
        auto* buffer = guest_buffer(args[1], sizeof(uint32_t));
        if (!buffer)
            return -14;
        uint32_t mask;
        std::memcpy(&mask, buffer, sizeof(mask));
        int flags = 0;
        if (args[2] & 0x4) flags |= SFD_NONBLOCK;
        if (args[2] & 0x01000000) flags |= SFD_CLOEXEC;
        // EVFILT_SIGNAL sees every signal sent, as on macOS, not only
        // blocked ones (see arm64_signals::watch).
        const int watch = arm64_signals::watch(fd, mask, flags);
        if (watch >= 0 || fd < 0 || watch != -EBADF) {
            if (watch < 0) errno = -watch;
            result = watch < 0 ? -1 : watch;
            break;
        }
        sigset_t linux_mask;  // a signalfd the guest got some other way
        sigemptyset(&linux_mask);
        apply_guest_signal_mask(linux_mask, mask, false);
        result = signalfd(fd, &linux_mask, flags);
        break;
    }
    case ARM64_KQ_TIMERFD_CREATE:
        result = timerfd_create(fd, args[1]);
        break;
    case ARM64_KQ_TIMERFD_SETTIME: {
        auto* value = reinterpret_cast<const itimerspec*>(guest_buffer(args[2], sizeof(itimerspec)));
        auto* previous = reinterpret_cast<itimerspec*>(guest_buffer(args[3], sizeof(itimerspec)));
        if (!value || (args[3] && !previous))
            return -14;
        result = timerfd_settime(fd, args[1], value, previous);
        break;
    }
    case ARM64_KQ_CLOSE:
        result = arm64_signals::unwatch(fd) ? 0 : close(fd);
        break;
    case ARM64_KQ_DUP:
        result = dup(fd);
        break;
    case ARM64_KQ_MACH_PORT_OPEN: {
        auto* buffer = guest_buffer(args[1], args[2]);
        auto* output = guest_buffer(args[4], sizeof(int));
        if (!output || (args[2] && !buffer))
            return -14;
        int socket;
        const int status = dserver_rpc_kqchan_mach_port_open(args[0], buffer, args[2], args[3], &socket);
        if (status == 0)
            std::memcpy(output, &socket, sizeof(socket));
        return status;
    }
    case ARM64_KQ_PROC_OPEN: {
        auto* output = guest_buffer(args[2], sizeof(int));
        if (!output)
            return -14;
        int socket;
        const int status = dserver_rpc_kqchan_proc_open(args[0], args[1], &socket);
        if (status == 0)
            std::memcpy(output, &socket, sizeof(socket));
        return status;
    }
    default:
        return -78;
    }
    if (result >= 0)
        return result;
    switch (errno) {
    case EAGAIN: return -35;
    case ENOTSUP: return -45;
    case ENOSYS: return -78;
    default: return -errno;
    }
}
