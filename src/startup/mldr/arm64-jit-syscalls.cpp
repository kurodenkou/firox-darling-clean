/*
 This file is part of Darling.
 Copyright (C) 2026 Darling Developers
 Licensed under GPLv3.
*/

#include "arm64-jit-internal.h"
#include "darwin/errno.h"

// ----- Unix syscall numbers (arm64 macOS) -----
#define SYS_exit         1
#define SYS_fork         2
#define SYS_read         3
#define SYS_write        4
#define SYS_open         5
#define SYS_close        6
#define SYS_wait4        7
#define SYS_lseek        199
#define SYS_mmap         197
#define SYS_mprotect     74
#define SYS_munmap       73
#define SYS_getpid       20
#define SYS_getppid      39
#define DARWIN_SYS_thread_selfid 372
#define DARWIN_SYS_getentropy 500
#define SYS_socket       97
#define SYS_connect      98
#define SYS_bind         104
#define SYS_listen       106
#define SYS_accept       30
#define SYS_setsockopt   105
#define SYS_getsockopt   118
#define SYS_fcntl        92
#define SYS_ioctl        56
#define SYS_stat          188
#define DARWIN_SYS_stat64 338
#define DARWIN_SYS_fstat64 339
#define DARWIN_SYS_lstat64 340
#define SYS_fstat         189
#define SYS_lstat         190
#define SYS_getcwd        124
#define SYS_chdir        12
#define SYS_mkdir        136
#define SYS_unlink       10
#define SYS_rmdir        137
#define SYS_readlink     123
#define SYS_symlink      149
#define SYS_link          9
#define SYS_dup           13
#define SYS_pipe          42
#define SYS_getegid       43
#define SYS_geteuid       25
#define SYS_getgid        47
#define SYS_getuid        24
#define SYS_sigaction     46
#define SYS_sigprocmask   48
#define SYS_kill          37
#define SYS_gettimeofday  116
#define SYS_setitimer     83
#define SYS_getitimer     86
#define SYS_select        93
#define SYS_poll          112
#define SYS_nanosleep     147
#define SYS_clock_gettime 232
#define SYS_sysctl        202
#define SYS_access        33
#define SYS_brk           56  // actually not used on Darwin, but...
#define SYS_shm_open      166
#define SYS_shm_unlink    167
#define SYS_open_dprotected_np 230
#define SYS_shared_region_check 170
#define SYS_psynch_mutexwait 301
#define SYS_psynch_mutexdrop 302
#define SYS_psynch_cvwait 305
#define SYS_psynch_cvbroad 304
#define SYS_psynch_rw_rdlock  306
#define SYS_psynch_rw_wrlock  307
#define SYS_psynch_rw_unlock  308
#define SYS_lio_listio     162
#define SYS_aio_return     164
#define SYS_aio_suspend    165
#define SYS_aio_error      163
#define SYS_writev         121
#define SYS_readv          120
#define SYS_pread          153
#define DARWIN_SYS_pread_nocancel 414
#define SYS_pwrite         186
#define SYS_mkcompat       188
#define SYS_fsgetpath      342
#define SYS_maxpermit      506  // max syscall
#define SYS_madvise        75
#define SYS_mincore        78
#define SYS_getrlimit      194
#define SYS_setrlimit      195
#define SYS_issetugid      132

// ---------------------------------------------------------------------------
// Unix syscall dispatch
// ---------------------------------------------------------------------------
void Arm64JitCallbacks::handle_unix_syscall(bool darwin_abi) {
    const unsigned first_arg = darwin_abi && jit_ptr->reg(16) == 0 ? 1 : 0;
    const int32_t syscall_num = static_cast<int32_t>(jit_ptr->reg(first_arg ? 0 : 16));
    uint64_t a[8];
    for (unsigned i = 0; i < 8; ++i)
        a[i] = jit_ptr->reg(i + first_arg);

    auto set_result = [&](uint64_t ret, uint64_t err) {
        if (darwin_abi) {
            jit_ptr->set_carry(err != 0);
            jit_ptr->set_reg(0, err ? err : ret);
        } else {
            jit_ptr->set_reg(0, ret);
            jit_ptr->set_reg(1, err);
        }
    };
    auto set_error = [&](int bsd_err) {
        set_result(static_cast<uint64_t>(-1), bsd_err);
    };

    auto set_host_io_result = [&](ssize_t result) {
        if (result < 0) {
            set_error(darwin_abi ? boxarm::darwin::errno_from_linux(errno) : errno);
        } else {
            set_result(result, 0);
        }
    };

    auto report_sysctl = [&](const void* value, uint64_t required) {
        if (a[4]) { set_error(EPERM); return; }
        auto* length_ptr = guest_buffer(a[3], sizeof(uint64_t));
        if (!length_ptr) { set_error(EFAULT); return; }
        uint64_t available;
        std::memcpy(&available, length_ptr, sizeof(available));
        std::memcpy(length_ptr, &required, sizeof(required));
        if (a[2]) {
            if (available < required) { set_error(ENOMEM); return; }
            auto* output = guest_buffer(a[2], required);
            if (!output) { set_error(EFAULT); return; }
            std::memcpy(output, value, required);
        }
        set_result(0, 0);
    };

    auto report_sysctl_key = [&](std::string_view key) {
        if (key == "hw.ncpu" || key == "hw.activecpu" || key == "hw.logicalcpu" ||
            key == "hw.availcpu") {
            cpu_set_t mask;
            const int32_t count = sched_getaffinity(0, sizeof(mask), &mask) == 0
                ? std::max(1, CPU_COUNT(&mask)) : 1;
            report_sysctl(&count, sizeof(count));
            return;
        }
        if (key == "hw.pagesize") {
            const int32_t size = 4096;
            report_sysctl(&size, sizeof(size));
            return;
        }
        const char* value = nullptr;
        char hostname[256]{};
        if (key == "hw.machine" || key == "hw.machine_arch") value = "arm64";
        if (key == "kern.ostype") value = "Darwin";
        if (key == "kern.osrelease") value = "20.6.0";
        if (key == "kern.version") value = "Darwin Kernel Version 20.6.0";
        if (key == "kern.hostname") {
            if (gethostname(hostname, sizeof(hostname) - 1) != 0) {
                set_error(errno);
                return;
            }
            value = hostname;
        }
        if (value)
            report_sysctl(value, std::strlen(value) + 1);
        else
            set_error(ENOENT);
    };

    switch (syscall_num) {
    case 220: // getattrlist
        set_error(45); // ENOTSUP lets callers such as realpath fall back to lstat.
        break;
    case 327: // issetugid
        set_result(getuid() != geteuid() || getgid() != getegid(), 0);
        break;
    case 478: // bsdthread_ctl
        if (a[0] == 0x800) // BSDTHREAD_CTL_QOS_MAX_PARALLELISM
            set_result(1, 0);
        else
            set_error(EINVAL);
        break;
    case 367: // workq_open
        set_result(0, 0);
        break;
    case 368: // workq_kernreturn
        if (a[0] == 0x400) { // WQOPS_SETUP_DISPATCH
            // The native Darling backend accepts this registration as well.
            if (a[2] < sizeof(uint64_t) || !guest_buffer(a[1], a[2]))
                set_error(EINVAL);
            else
                set_result(0, 0);
        } else {
            set_error(45); // ENOTSUP
        }
        break;
    case 360: { // bsdthread_create
        const int error = create_guest_thread(a);
        set_result(a[3], darwin_abi ? boxarm::darwin::errno_from_linux(error) : error);
        break;
    }
    case 361: { // bsdthread_terminate
        const auto length = page_round(a[1]);
        if (length && is_identity_mapping(a[0], length) &&
            munmap(reinterpret_cast<void*>(a[0]), length) == 0)
            remove_mapping(a[0], length);
        if (a[3])
            dserver_rpc_semaphore_signal(a[3]);
        thread_exited = true;
        jit_ptr->halt();
        break;
    }
    case 366: { // bsdthread_register
        // Read the common prefix of the versioned, packed registration data.
        constexpr size_t dispatch_offset = 8;
        constexpr size_t tsd_offset = 24;
        constexpr size_t port_offset = 32;
        const auto* registration = guest_buffer(a[3], port_offset + sizeof(uint32_t));
        const auto* self_slot = guest_buffer(jit_ptr->tpidrro_el0() & ~7ULL, sizeof(uint64_t));
        if (!registration || !self_slot || a[4] < port_offset + sizeof(uint32_t)) {
            set_error(EINVAL);
            break;
        }
        uint64_t self;
        uint64_t queue_offset;
        uint32_t tsd;
        std::memcpy(&self, self_slot, sizeof(self));
        std::memcpy(&queue_offset, registration + dispatch_offset, sizeof(queue_offset));
        std::memcpy(&tsd, registration + tsd_offset, sizeof(tsd));
        if (!self || dserver_rpc_set_thread_handles(self, self + tsd + queue_offset) < 0) {
            set_error(EINVAL);
            break;
        }
        address_space_.thread_entry = a[0];
        address_space_.tsd_offset = tsd;
        address_space_.dispatch_offset = queue_offset;
        std::memcpy(&address_space_.thread_port_offset, registration + port_offset, sizeof(uint32_t));
        set_result(0, 0);
        break;
    }
    case SYS_exit: {
        _exit((int)a[0]); // unreachable
        break;
    }
    case 396: // read_nocancel
    case SYS_read: {
        uint8_t* buf = host_pointer(a[1]);
        if (!buf) { set_error(14); break; } // EFAULT
        ssize_t r = read((int)a[0], buf, (size_t)a[2]);
        set_host_io_result(r);
        break;
    }
    case 230: // poll
    case 417: { // poll_nocancel
        const auto count = static_cast<unsigned>(a[1]);
        struct rlimit limit;
        if (getrlimit(RLIMIT_NOFILE, &limit) != 0) {
            set_error(errno);
            break;
        }
        if (count > limit.rlim_cur) {
            set_error(EINVAL);
            break;
        }
        auto* guest_fds = guest_buffer(a[0], count * sizeof(pollfd));
        if (count && !guest_fds) {
            set_error(EFAULT);
            break;
        }
        constexpr short darwin_write_band = 0x0100;
        constexpr short common_events = POLLIN | POLLPRI | POLLOUT | POLLRDNORM |
            POLLRDBAND | POLLERR | POLLHUP | POLLNVAL;
        std::vector<pollfd> host_fds(count);
        for (unsigned i = 0; i < count; ++i) {
            pollfd entry;
            std::memcpy(&entry, guest_fds + i * sizeof(entry), sizeof(entry));
            host_fds[i].fd = entry.fd;
            host_fds[i].events = (entry.events & common_events) |
                ((entry.events & darwin_write_band) ? POLLWRBAND : 0);
        }
        const int result = poll(host_fds.data(), count, static_cast<int>(a[2]));
        if (result < 0) {
            set_error(errno == EAGAIN ? 35 : errno);
            break;
        }
        for (unsigned i = 0; i < count; ++i) {
            const short events = (host_fds[i].revents & common_events) |
                ((host_fds[i].revents & POLLWRBAND) ? darwin_write_band : 0);
            std::memcpy(guest_fds + i * sizeof(pollfd) +
                offsetof(pollfd, revents), &events, sizeof(events));
        }
        set_result(result, 0);
        break;
    }
    case DARWIN_SYS_pread_nocancel:
    case SYS_pread: {
        auto* buffer = host_pointer(a[1]);
        if (!buffer && a[2]) { set_error(14); break; }
        const ssize_t n = pread(static_cast<int>(a[0]), buffer, a[2], a[3]);
        set_host_io_result(n);
        break;
    }
    case 397: // write_nocancel
    case SYS_write: {
        uint8_t* buf = host_pointer(a[1]);
        if (!buf) { set_error(14); break; } // EFAULT
        ssize_t r = write((int)a[0], buf, (size_t)a[2]);
        set_host_io_result(r);
        break;
    }
    case 398: // open_nocancel
    case SYS_open: {
        const auto path = guest_path(a[0]);
        if (!path) { set_error(14); break; }
        int flags = static_cast<int>(a[1]);
        if (darwin_abi) {
            // Darwin and Linux share the access mode bits, but differ on
            // flags such as O_CREAT used to write VLC's plug-in cache.
            constexpr std::pair<int, int> open_flags[] = {
                {0x00000004, O_NONBLOCK}, {0x00000008, O_APPEND},
                {0x00000040, O_ASYNC},    {0x00000080, O_SYNC},
                {0x00000100, O_NOFOLLOW}, {0x00000200, O_CREAT},
                {0x00000400, O_TRUNC},    {0x00000800, O_EXCL},
                {0x00020000, O_NOCTTY},   {0x00100000, O_DIRECTORY},
                {0x00200000, O_PATH | O_NOFOLLOW},
                {0x00400000, O_DSYNC},    {0x01000000, O_CLOEXEC},
            };
            flags = a[1] & O_ACCMODE;
            for (const auto& [guest_flag, host_flag] : open_flags) {
                if (a[1] & guest_flag)
                    flags |= host_flag;
            }
        }
        int fd = open(path->c_str(), flags, (mode_t)a[2]);
        set_result((fd < 0) ? (uint64_t)-1 : (uint64_t)fd, (fd < 0) ? (uint64_t)(darwin_abi && errno == ENAMETOOLONG ? 63 : errno) : 0);
        break;
    }
    case 399: // close_nocancel
    case SYS_close: {
        int r = close((int)a[0]);
        set_result((r < 0) ? (uint64_t)-1 : 0, (r < 0) ? (uint64_t)errno : 0);
        break;
    }
    case 59: { // execve
        const uint64_t launch_args[] = {0, a[0], 0, a[1], a[2]};
        set_error(launch_guest_process(launch_args, true));
        break;
    }
    case 244: { // posix_spawn
        set_result(0, launch_guest_process(a, false));
        break;
    }
    case SYS_fork: {
        // A copied JIT registry can only resume safely with the calling CPU.
        std::unique_lock<std::mutex> lock(address_space_.mutex);
        if (address_space_.workers.any()) { set_error(45); break; } // ENOTSUP
        const pid_t pid = fork();
        const int fork_error = pid < 0 ? errno : 0;
        lock.unlock();
        if (pid == 0) {
            const int socket = __mldr_create_rpc_socket();
            int pipe[2] = {-1, -1};
            if (socket < 0 || __mldr_create_process_lifetime_pipe(pipe) < 0)
                _exit(127);
            __mldr_close_rpc_socket(__dserver_main_thread_socket_fd);
            __mldr_close_process_lifetime_pipe(__dserver_process_lifetime_pipe_fd);
            __dserver_main_thread_socket_fd = socket;
            __dserver_process_lifetime_pipe_fd = pipe[1];
            int stack_marker;
            if (dserver_rpc_checkin(true, &stack_marker, pipe[0]) < 0)
                _exit(127);
            __mldr_close_process_lifetime_pipe(pipe[0]);
        }
        fork_child_pending = pid > 0;
        set_result(pid, fork_error);
        if (darwin_abi && pid >= 0) jit_ptr->set_reg(1, pid == 0);
        break;
    }
    case SYS_wait4:
    case 400: { // wait4_nocancel
        auto* status = guest_buffer(a[1], sizeof(int));
        auto* usage = guest_buffer(a[3], sizeof(struct rusage));
        if ((a[1] && !status) || (a[3] && !usage)) { set_error(EFAULT); break; }
        constexpr int darwin_continued = 0x10;
        if (a[2] & ~uint64_t{WNOHANG | WUNTRACED | darwin_continued}) {
            set_error(EINVAL);
            break;
        }
        const int options = (a[2] & (WNOHANG | WUNTRACED)) |
                            ((a[2] & darwin_continued) ? WCONTINUED : 0);
        int host_status = 0;
        struct rusage host_usage{};
        const pid_t result = wait4(static_cast<pid_t>(a[0]), &host_status, options,
                                   usage ? &host_usage : nullptr);
        if (result > 0 && status) {
            const bool continued = WIFCONTINUED(host_status);
            const bool stopped = WIFSTOPPED(host_status);
            const int signal = stopped ? WSTOPSIG(host_status) :
                WIFSIGNALED(host_status) ? WTERMSIG(host_status) : 0;
            if (signal) {
                const auto* guest = std::find(std::begin(guest_signals), std::end(guest_signals), signal);
                if (guest != std::end(guest_signals)) {
                    const int mapped = guest - std::begin(guest_signals);
                    host_status = stopped ? (host_status & ~0xff00) | (mapped << 8)
                                          : (host_status & ~0x7f) | mapped;
                }
            }
            if (continued)
                host_status = (19 << 8) | 0x7f; // Darwin reports a stop with SIGCONT.
            std::memcpy(status, &host_status, sizeof(host_status));
        }
        if (result > 0 && usage) std::memcpy(usage, &host_usage, sizeof(host_usage));
        set_result(result, result < 0 ? errno : 0);
        break;
    }
    case SYS_getpid: {
        set_result(getpid(), 0);
        break;
    }
    case SYS_getppid: {
        set_result(getppid(), 0);
        break;
    }
    case 201: { // ftruncate
        const int result = ftruncate(static_cast<int>(a[0]), static_cast<off_t>(a[1]));
        set_result(result, result < 0 ? errno : 0);
        break;
    }
    case 266: // shm_open
    case 267: // shm_unlink
    case 268: // sem_open
    case 270: { // sem_unlink
        std::string name;
        int error = 0;
        for (size_t i = 0; i <= NAME_MAX; ++i) {
            const auto* byte = host_pointer(a[0] + i);
            if (!byte) { error = EFAULT; break; }
            if (!*byte) break;
            if (i == NAME_MAX) { error = 63; break; } // Darwin ENAMETOOLONG
            name.push_back(*byte);
        }
        if (error) { set_error(error); break; }
        if (syscall_num == 267 || syscall_num == 270) {
            const int result = syscall_num == 267 ? shm_unlink(name.c_str()) : sem_unlink(name.c_str());
            set_result(result, result < 0 ? errno : 0);
            break;
        }
        int flags = a[1] & O_ACCMODE;
        if (a[1] & 0x0200) flags |= O_CREAT;
        if (a[1] & 0x0400) flags |= O_TRUNC;
        if (a[1] & 0x0800) flags |= O_EXCL;
        if (syscall_num == 268) {
            auto* semaphore = sem_open(name.c_str(), flags & (O_CREAT | O_EXCL),
                                       static_cast<mode_t>(a[2]), static_cast<unsigned>(a[3]));
            if (semaphore == SEM_FAILED) { set_error(errno); break; }
            std::shared_ptr<sem_t> reference(semaphore, sem_close);
            const uint64_t handle = reinterpret_cast<uintptr_t>(semaphore);
            std::lock_guard<std::mutex> lock(address_space_.mutex);
            auto entry = address_space_.semaphores.find(handle);
            if (entry == address_space_.semaphores.end())
                address_space_.semaphores.emplace(handle, GuestAddressSpace::NamedSemaphore{std::move(reference)});
            else
                ++entry->second.opens;
            set_result(handle, 0);
            break;
        }
        const int result = shm_open(name.c_str(), flags, static_cast<mode_t>(a[2]));
        set_result(result, result < 0 ? errno : 0);
        break;
    }
    case 269: // sem_close
    case 271: // sem_wait
    case 272: // sem_trywait
    case 273: { // sem_post
        std::shared_ptr<sem_t> semaphore;
        {
            std::lock_guard<std::mutex> lock(address_space_.mutex);
            auto entry = address_space_.semaphores.find(a[0]);
            if (entry == address_space_.semaphores.end()) { set_error(EINVAL); break; }
            semaphore = entry->second.semaphore;
            if (syscall_num == 269 && --entry->second.opens == 0)
                address_space_.semaphores.erase(entry);
        }
        int result = 0;
        if (syscall_num == 271) result = sem_wait(semaphore.get());
        if (syscall_num == 272) result = sem_trywait(semaphore.get());
        if (syscall_num == 273) result = sem_post(semaphore.get());
        set_result(result, result < 0 ? (errno == EAGAIN ? 35 : errno) : 0);
        break;
    }
    case SYS_lseek: {
        off_t r = lseek((int)a[0], (off_t)a[1], (int)a[2]);
        set_result((r < 0) ? (uint64_t)-1 : (uint64_t)r, (r < 0) ? (uint64_t)errno : 0);
        break;
    }
    case 345: // statfs64
    case 346: { // fstatfs64
        struct GuestStatFs {
            uint32_t block_size;
            int32_t io_size;
            uint64_t blocks, free_blocks, available_blocks, files, free_files;
            int32_t fsid[2];
            uint32_t owner, type, flags, subtype;
            char type_name[16];
            char mounted_on[1024];
            char mounted_from[1024];
            uint32_t extended_flags, reserved[7];
        };
        static_assert(sizeof(GuestStatFs) == 2168);
        auto* output = guest_buffer(a[1], sizeof(GuestStatFs));
        if (!output) {
            set_error(EFAULT);
            break;
        }
        struct statfs fs;
        int result;
        if (syscall_num == 345) {
            const auto path = guest_path(a[0]);
            if (!path) {
                set_error(EFAULT);
                break;
            }
            result = statfs(path->c_str(), &fs);
        } else {
            result = fstatfs(a[0], &fs);
        }
        if (result < 0) {
            set_error(errno);
            break;
        }
        GuestStatFs guest{};
        guest.block_size = fs.f_bsize;
        guest.io_size = fs.f_bsize;
        guest.blocks = fs.f_blocks;
        guest.free_blocks = fs.f_bfree;
        guest.available_blocks = fs.f_bavail;
        guest.files = fs.f_files;
        guest.free_files = fs.f_ffree;
        static_assert(sizeof(guest.fsid) == sizeof(fs.f_fsid));
        std::memcpy(guest.fsid, &fs.f_fsid, sizeof(guest.fsid));
        guest.type = fs.f_type;
        if (fs.f_flags & ST_RDONLY) guest.flags |= 0x1;
        if (fs.f_flags & ST_SYNCHRONOUS) guest.flags |= 0x2;
        if (fs.f_flags & ST_NOEXEC) guest.flags |= 0x4;
        if (fs.f_flags & ST_NOSUID) guest.flags |= 0x8;
        if (fs.f_flags & ST_NODEV) guest.flags |= 0x10;
        std::memcpy(output, &guest, sizeof(guest));
        set_result(0, 0);
        break;
    }
    case 344: { // getdirentries64
        struct __attribute__((packed)) GuestDirentHeader {
            uint64_t inode, next_offset;
            uint16_t length, name_length;
            uint8_t type;
        };
        auto* output = guest_buffer(a[1], a[2]);
        auto* position = a[3] ? guest_buffer(a[3], sizeof(uint64_t)) : nullptr;
        if ((a[2] && !output) || (a[3] && !position)) {
            set_error(EFAULT);
            break;
        }
        const int fd = a[0];
        const auto initial_offset = lseek(fd, 0, SEEK_CUR);
        if (initial_offset < 0) {
            set_error(errno);
            break;
        }
        alignas(struct dirent64) char input[4096];
        const auto bytes = getdents64(fd, input, sizeof(input));
        if (bytes < 0) {
            set_error(errno);
            break;
        }
        uint64_t next_offset = initial_offset;
        size_t written = 0;
        size_t offset = 0;
        while (offset < static_cast<size_t>(bytes)) {
            const auto* entry = reinterpret_cast<const struct dirent64*>(input + offset);
            const auto name_length = std::strlen(entry->d_name);
            const auto length = (sizeof(GuestDirentHeader) + name_length + 1 + 3) & ~size_t{3};
            if (length > a[2] - written)
                break;
            const GuestDirentHeader header{
                entry->d_ino, static_cast<uint64_t>(entry->d_off),
                static_cast<uint16_t>(length), static_cast<uint16_t>(name_length),
                entry->d_type,
            };
            auto* record = output + written;
            std::memset(record, 0, length);
            std::memcpy(record, &header, sizeof(header));
            std::memcpy(record + sizeof(header), entry->d_name, name_length);
            next_offset = entry->d_off;
            offset += entry->d_reclen;
            written += length;
        }
        if (offset < static_cast<size_t>(bytes)) {
            if (lseek(fd, next_offset, SEEK_SET) < 0) {
                set_error(errno);
                break;
            }
            if (!written) {
                set_error(EINVAL);
                break;
            }
        }
        if (position) {
            const uint64_t start = initial_offset;
            std::memcpy(position, &start, sizeof(start));
        }
        set_result(written, 0);
        break;
    }
    case SYS_mmap: {
        constexpr int darwin_map_fixed = 0x0010;
        constexpr int darwin_map_anon = 0x1000;
        const auto address = a[0];
        const auto size = a[1];
        const auto prot = static_cast<int>(a[2]);
        const auto flags = static_cast<int>(a[3]);
        const auto fd = static_cast<int>(a[4]);
        const auto offset = static_cast<off_t>(a[5]);
        int linux_flags = flags & 0x3; // MAP_SHARED and MAP_PRIVATE have the same values.
        if (flags & darwin_map_anon)
            linux_flags |= MAP_ANONYMOUS;
        if (flags & darwin_map_fixed) {
            if (!is_identity_mapping(address, size)) { set_error(22); break; }
            linux_flags |= MAP_FIXED;
        }
        void* result = mmap(reinterpret_cast<void*>(address), size, prot & 7,
                            linux_flags, fd, offset);
        if (result == MAP_FAILED) {
            set_error(errno);
            break;
        }
        if (linux_flags & MAP_FIXED)
            boxarm::Cpu::invalidate_all(address, page_round(size));
        else
            add_mapping(reinterpret_cast<uintptr_t>(result), page_round(size), static_cast<uint8_t*>(result));
        set_result(reinterpret_cast<uintptr_t>(result), 0);
        break;
    }
    case SYS_munmap: {
        const auto length = page_round(a[1]);
        if (!is_identity_mapping(a[0], length)) { set_error(22); break; }
        if (munmap(reinterpret_cast<void*>(a[0]), length) < 0) { set_error(errno); break; }
        remove_mapping(a[0], length);
        boxarm::Cpu::invalidate_all(a[0], length);
        set_result(0, 0);
        break;
    }
    case SYS_mprotect: {
        if (!is_identity_mapping(a[0], a[1])) { set_error(22); break; }
        int linux_prot = 0;
        if (a[2] & 0x1) linux_prot |= PROT_READ;
        if (a[2] & 0x2) linux_prot |= PROT_WRITE;
        if (a[2] & 0x4) linux_prot |= PROT_EXEC;
        int r = mprotect((void*)(uintptr_t)a[0], (size_t)a[1], linux_prot);
        if (r == 0)
            boxarm::Cpu::invalidate_all(a[0], page_round(a[1]));
        set_result((r < 0) ? (uint64_t)-1 : 0, (r < 0) ? (uint64_t)errno : 0);
        break;
    }
    case 406: // fcntl_nocancel
    case SYS_fcntl: {
        constexpr int darwin_f_check_lv = 98;
        if (a[1] == darwin_f_check_lv) {
            // Match the native Darling fcntl implementation.
            const int r = fcntl(static_cast<int>(a[0]), F_GETFD);
            set_result(0, r < 0 ? errno : 0);
            break;
        }
        int command = static_cast<int>(a[1]);
        long argument = static_cast<long>(a[2]);
        constexpr int darwin_append = 0x0008;
        constexpr int darwin_nonblock = 0x0004;
        if (darwin_abi && command == F_SETFL) {
            argument = (argument & O_ACCMODE) |
                ((argument & darwin_append) ? O_APPEND : 0) |
                ((argument & darwin_nonblock) ? O_NONBLOCK : 0);
        }
        int r = fcntl(static_cast<int>(a[0]), command, argument);
        if (r >= 0 && darwin_abi && command == F_GETFL) {
            r = (r & O_ACCMODE) |
                ((r & O_APPEND) ? darwin_append : 0) |
                ((r & O_NONBLOCK) ? darwin_nonblock : 0);
        }
        set_result((r < 0) ? (uint64_t)-1 : (uint64_t)r, (r < 0) ? (uint64_t)errno : 0);
        break;
    }
    case SYS_ioctl: {
        int r = ioctl((int)a[0], (unsigned long)a[1], (void*)(uintptr_t)a[2]);
        set_result((r < 0) ? (uint64_t)-1 : (uint64_t)r, (r < 0) ? (uint64_t)errno : 0);
        break;
    }
    case SYS_gettimeofday: {
        struct timeval tv;
        int r = gettimeofday(&tv, NULL);
        if (r == 0 && a[0] != 0) {
            uint8_t* host_tv = host_pointer(a[0]);
            if (host_tv) {
                memcpy(host_tv, &tv, sizeof(tv));
            }
        }
        set_result((r < 0) ? (uint64_t)-1 : 0, (r < 0) ? (uint64_t)errno : 0);
        break;
    }
    case SYS_nanosleep: {
        struct timespec req, rem;
        uint8_t* host_req = host_pointer(a[0]);
        if (host_req) {
            memcpy(&req, host_req, sizeof(req));
            int r = nanosleep(&req, &rem);
            if (r == -1 && a[1] != 0) {
                uint8_t* host_rem = host_pointer(a[1]);
                if (host_rem) memcpy(host_rem, &rem, sizeof(rem));
            }
            set_result((r < 0) ? (uint64_t)-1 : 0, (r < 0) ? (uint64_t)errno : 0);
        } else {
            set_error(14);
        }
        break;
    }
    case SYS_clock_gettime: {
        struct timespec ts;
        // Darwin clock IDs may differ from Linux; map CLOCK_REALTIME -> CLOCK_REALTIME
        clockid_t clk = (clockid_t)a[0];
        int r = clock_gettime(clk, &ts);
        if (r == 0 && a[1] != 0) {
            uint8_t* host_ts = host_pointer(a[1]);
            if (host_ts) memcpy(host_ts, &ts, sizeof(ts));
        }
        set_result((r < 0) ? (uint64_t)-1 : 0, (r < 0) ? (uint64_t)errno : 0);
        break;
    }
    case 54: { // Darwin ioctl
        constexpr uint64_t darwin_fionbio = 0x8004667e;
        constexpr uint64_t darwin_fionread = 0x4004667f;
        if (a[1] != darwin_fionbio && a[1] != darwin_fionread) {
            set_error(25); // ENOTTY
            break;
        }
        auto* value = guest_buffer(a[2], sizeof(int));
        if (!value) {
            set_error(EFAULT);
            break;
        }
        const unsigned long request = a[1] == darwin_fionread ? FIONREAD : FIONBIO;
        set_host_io_result(ioctl(a[0], request, value));
        break;
    }
    case 29: // recvfrom
    case 133: { // sendto
        if (a[4] || a[3]) {
            set_error(45); // ENOTSUP
            break;
        }
        auto* buffer = guest_buffer(a[1], a[2]);
        if (a[2] && !buffer) {
            set_error(EFAULT);
            break;
        }
        const auto result = syscall_num == 133 ? send(a[0], buffer, a[2], 0)
                                               : recv(a[0], buffer, a[2], 0);
        set_result(result, result < 0 ? (errno == EAGAIN ? 35 : errno) : 0);
        break;
    }
    case 135: { // socketpair
        auto* output = guest_buffer(a[3], 2 * sizeof(int));
        if (!output) {
            set_error(EFAULT);
            break;
        }
        if (a[0] != AF_UNIX) {
            set_error(47); // EAFNOSUPPORT
            break;
        }
        int pair[2];
        const int result = socketpair(AF_UNIX, a[1], a[2], pair);
        if (result == 0)
            std::memcpy(output, pair, sizeof(pair));
        set_result(result, result < 0 ? errno : 0);
        break;
    }
    case SYS_select:
    case 407: { // select_nocancel
        const auto count = static_cast<int32_t>(a[0]);
        if (count < 0 || count > 1024 * 1024) {
            set_error(EINVAL);
            break;
        }
        const size_t guest_bytes = ((count + 31) / 32) * sizeof(uint32_t);
        const size_t host_words = (guest_bytes + sizeof(unsigned long) - 1) / sizeof(unsigned long);
        std::vector<unsigned long> sets[3];
        uint8_t* guest_sets[3] = {};
        bool valid = true;
        for (unsigned index = 0; index < 3; ++index) {
            if (!a[index + 1] || !guest_bytes)
                continue;
            guest_sets[index] = guest_buffer(a[index + 1], guest_bytes);
            if (!guest_sets[index]) {
                valid = false;
                break;
            }
            sets[index].resize(host_words);
            std::memcpy(sets[index].data(), guest_sets[index], guest_bytes);
        }

        timeval timeout{};
        if (a[4]) {
            struct GuestTimeval {
                int64_t seconds;
                int32_t microseconds;
                int32_t padding;
            } value;
            const auto* input = guest_buffer(a[4], sizeof(value));
            if (input) {
                std::memcpy(&value, input, sizeof(value));
                timeout = {value.seconds, value.microseconds};
            } else {
                valid = false;
            }
        }
        if (!valid) {
            set_error(EFAULT);
            break;
        }
        const long result = syscall(__NR_select, count, sets[0].data(), sets[1].data(),
                                    sets[2].data(), a[4] ? &timeout : nullptr);
        if (result >= 0) {
            for (unsigned index = 0; index < 3; ++index) {
                if (guest_sets[index])
                    std::memcpy(guest_sets[index], sets[index].data(), guest_bytes);
            }
        }
        set_result(result, result < 0 ? errno : 0);
        break;
    }
    case SYS_getsockopt: {
        constexpr uint64_t darwin_sol_socket = 0xffff;
        constexpr uint64_t darwin_so_type = 0x1008;
        if (a[1] != darwin_sol_socket || a[2] != darwin_so_type) {
            set_error(42); // ENOPROTOOPT
            break;
        }
        auto* size = guest_buffer(a[4], sizeof(socklen_t));
        if (!size) {
            set_error(EFAULT);
            break;
        }
        socklen_t length;
        std::memcpy(&length, size, sizeof(length));
        auto* output = guest_buffer(a[3], std::min<size_t>(length, sizeof(int)));
        if (length && !output) {
            set_error(EFAULT);
            break;
        }
        const int result = getsockopt(a[0], SOL_SOCKET, SO_TYPE, output, &length);
        if (result == 0)
            std::memcpy(size, &length, sizeof(length));
        set_result(result, result < 0 ? errno : 0);
        break;
    }
    case SYS_socket: {
        int family = static_cast<int>(a[0]);
        if (darwin_abi && family == 30) family = AF_INET6;
        const int result = socket(family, static_cast<int>(a[1]), static_cast<int>(a[2]));
        set_result(result, result < 0 ? errno : 0);
        break;
    }
    case SYS_connect:
    case 409: // connect_nocancel
    case SYS_bind: {
        sockaddr_storage address{};
        if (a[2] < sizeof(sa_family_t) || a[2] > sizeof(address)) {
            set_error(EINVAL);
            break;
        }
        const auto* input = guest_buffer(a[1], a[2]);
        if (!input) { set_error(EFAULT); break; }
        std::memcpy(&address, input, a[2]);
        if (darwin_abi) address.ss_family = input[1] == 30 ? AF_INET6 : input[1];
        const auto* host = reinterpret_cast<const sockaddr*>(&address);
        const int result = syscall_num == SYS_bind
            ? bind(static_cast<int>(a[0]), host, static_cast<socklen_t>(a[2]))
            : connect(static_cast<int>(a[0]), host, static_cast<socklen_t>(a[2]));
        set_result(result, result < 0 ? errno : 0);
        break;
    }
    case SYS_listen: {
        const int result = listen(static_cast<int>(a[0]), static_cast<int>(a[1]));
        set_result(result, result < 0 ? errno : 0);
        break;
    }
    case SYS_accept:
    case 31: // getpeername
    case 32: { // getsockname
        const bool accepting = syscall_num == SYS_accept;
        if (accepting && !a[1]) {
            const int result = accept(static_cast<int>(a[0]), nullptr, nullptr);
            set_result(result, result < 0 ? errno : 0);
            break;
        }
        auto* length = guest_buffer(a[2], sizeof(socklen_t));
        if (!length) { set_error(EFAULT); break; }
        socklen_t capacity;
        std::memcpy(&capacity, length, sizeof(capacity));
        auto* output = capacity ? guest_buffer(a[1], capacity) : nullptr;
        if (capacity && !output) { set_error(EFAULT); break; }
        sockaddr_storage address{};
        auto* host = reinterpret_cast<sockaddr*>(&address);
        socklen_t actual = sizeof(address);
        const int fd = static_cast<int>(a[0]);
        int result;
        if (accepting) result = accept(fd, host, &actual);
        else if (syscall_num == 31) result = getpeername(fd, host, &actual);
        else result = getsockname(fd, host, &actual);
        if (result >= 0) {
            auto* bytes = reinterpret_cast<uint8_t*>(&address);
            if (darwin_abi) {
                const auto family = address.ss_family;
                bytes[0] = static_cast<uint8_t>(actual);
                bytes[1] = family == AF_INET6 ? 30 : static_cast<uint8_t>(family);
            }
            if (output) std::memcpy(output, bytes, std::min({capacity, actual, static_cast<socklen_t>(sizeof(address))}));
            std::memcpy(length, &actual, sizeof(actual));
        }
        set_result(result, result < 0 ? errno : 0);
        break;
    }
    case SYS_stat:
    case SYS_fstat:
    case SYS_lstat:
    case DARWIN_SYS_stat64:
    case DARWIN_SYS_fstat64:
    case DARWIN_SYS_lstat64:
    case 470: { // fstatat64
        struct stat host_stat;
        int result;
        const bool relative = syscall_num == 470;
        if (relative) {
            const auto path = guest_path(a[1]);
            if (!path) { set_error(EFAULT); break; }
            constexpr uint32_t darwin_nofollow = 0x0020;
            if (a[3] & ~uint64_t{darwin_nofollow}) { set_error(EINVAL); break; }
            const auto fd = static_cast<int>(a[0]);
            result = fstatat(fd == -2 ? AT_FDCWD : fd, path->c_str(), &host_stat,
                             (a[3] & darwin_nofollow) ? AT_SYMLINK_NOFOLLOW : 0);
        } else if (syscall_num == SYS_fstat || syscall_num == DARWIN_SYS_fstat64) {
            result = fstat(static_cast<int>(a[0]), &host_stat);
        } else {
            const auto path = guest_path(a[0]);
            if (!path) { set_error(14); break; }
            result = syscall_num == SYS_lstat || syscall_num == DARWIN_SYS_lstat64
                ? lstat(path->c_str(), &host_stat) : stat(path->c_str(), &host_stat);
        }
        if (result < 0) { set_error(errno); break; }

        struct DarwinStat64 {
            int32_t device;
            uint16_t mode;
            uint16_t links;
            uint64_t inode;
            uint32_t uid;
            uint32_t gid;
            int32_t special_device;
            timespec access_time;
            timespec modification_time;
            timespec change_time;
            timespec birth_time;
            int64_t size;
            int64_t blocks;
            int32_t block_size;
            uint32_t flags;
            uint32_t generation;
            int32_t spare;
            int64_t reserved[2];
        } guest_stat{};
        static_assert(sizeof(DarwinStat64) == 144);
        guest_stat.device = host_stat.st_dev;
        guest_stat.mode = host_stat.st_mode;
        guest_stat.links = host_stat.st_nlink;
        guest_stat.inode = host_stat.st_ino;
        guest_stat.uid = host_stat.st_uid;
        guest_stat.gid = host_stat.st_gid;
        guest_stat.special_device = host_stat.st_rdev;
        guest_stat.access_time = host_stat.st_atim;
        guest_stat.modification_time = host_stat.st_mtim;
        guest_stat.change_time = host_stat.st_ctim;
        guest_stat.size = host_stat.st_size;
        guest_stat.blocks = host_stat.st_blocks;
        guest_stat.block_size = host_stat.st_blksize;

        auto* output = guest_buffer(a[relative ? 2 : 1], sizeof(guest_stat));
        if (!output) {
            set_error(14);
            break;
        }
        std::memcpy(output, &guest_stat, sizeof(guest_stat));
        set_result(0, 0);
        break;
    }
    case SYS_getcwd: {
        uint8_t* host_buf = host_pointer(a[0]);
        if (!host_buf) { set_error(14); break; }
        char* r = getcwd((char*)host_buf, (size_t)a[1]);
        set_result((r == NULL) ? (uint64_t)-1 : (uint64_t)0, (r == NULL) ? (uint64_t)errno : 0);
        break;
    }
    case SYS_chdir: {
        char* path = (char*)host_pointer(a[0]);
        if (!path) { set_error(14); break; }
        int r = chdir(path);
        set_result((r < 0) ? (uint64_t)-1 : 0, (r < 0) ? (uint64_t)errno : 0);
        break;
    }
    case 191: // pathconf
    case 192: { // fpathconf
        constexpr int names[] = {
            _PC_LINK_MAX, _PC_MAX_CANON, _PC_MAX_INPUT, _PC_NAME_MAX,
            _PC_PATH_MAX, _PC_PIPE_BUF, _PC_CHOWN_RESTRICTED, _PC_NO_TRUNC,
            _PC_VDISABLE,
        };
        if (!a[1] || a[1] > std::size(names)) { set_error(EINVAL); break; }
        const int name = names[a[1] - 1];
        const auto path = syscall_num == 191 ? guest_path(a[0]) : std::nullopt;
        if (syscall_num == 191 && !path) { set_error(EFAULT); break; }
        errno = 0;
        const long value = path ? pathconf(path->c_str(), name)
                                : fpathconf(static_cast<int>(a[0]), name);
        set_result(value, value == -1 ? errno : 0);
        break;
    }
    case 475: { // mkdirat
        const int fd = static_cast<int>(a[0]);
        const auto path = guest_path(a[1]);
        if (!path) { set_error(EFAULT); break; }
        const int result = mkdirat(fd == -2 ? AT_FDCWD : fd, path->c_str(),
                                   static_cast<mode_t>(a[2]));
        set_result(result, result < 0 ? errno : 0);
        break;
    }
    case SYS_mkdir: {
        const auto path = guest_path(a[0]);
        if (!path) { set_error(EFAULT); break; }
        const int result = mkdir(path->c_str(), static_cast<mode_t>(a[1]));
        set_result(result, result < 0 ? errno : 0);
        break;
    }
    case 128: { // Darwin rename
        const auto from = guest_path(a[0]);
        const auto to = guest_path(a[1]);
        if (!from || !to) { set_error(EFAULT); break; }
        const int result = rename(from->c_str(), to->c_str());
        set_result(result, result < 0 ? errno : 0);
        break;
    }
    case SYS_unlink: {
        const auto path = guest_path(a[0]);
        if (!path) { set_error(EFAULT); break; }
        int r = unlink(path->c_str());
        set_result((r < 0) ? (uint64_t)-1 : 0, (r < 0) ? (uint64_t)errno : 0);
        break;
    }
    case SYS_rmdir: {
        const auto path = guest_path(a[0]);
        if (!path) { set_error(EFAULT); break; }
        int r = rmdir(path->c_str());
        set_result((r < 0) ? (uint64_t)-1 : 0, (r < 0) ? (uint64_t)(darwin_abi && errno == ENOTEMPTY ? 66 : errno) : 0);
        break;
    }
    case 58: { // Darwin readlink
        const auto path = guest_path(a[0]);
        const auto size = static_cast<uint32_t>(a[2]);
        auto* buffer = guest_buffer(a[1], size);
        if (!size || !path || !buffer) {
            set_error(size ? EFAULT : EINVAL);
            break;
        }
        const auto result = readlink(path->c_str(), reinterpret_cast<char*>(buffer), size);
        set_result(result, result < 0 ? errno : 0);
        break;
    }
    case SYS_readlink: {
        char* path = (char*)host_pointer(a[0]);
        uint8_t* host_buf = host_pointer(a[1]);
        if (!path || !host_buf) { set_error(14); break; }
        ssize_t r = readlink(path, (char*)host_buf, (size_t)a[2]);
        set_result((r < 0) ? (uint64_t)-1 : (uint64_t)r, (r < 0) ? (uint64_t)errno : 0);
        break;
    }
    case SYS_symlink: {
        char* link = (char*)host_pointer(a[0]);
        char* target = (char*)host_pointer(a[1]);
        if (!link || !target) { set_error(14); break; }
        int r = symlink(link, target);
        set_result((r < 0) ? (uint64_t)-1 : 0, (r < 0) ? (uint64_t)errno : 0);
        break;
    }
    case SYS_link: {
        char* src = (char*)host_pointer(a[0]);
        char* dst = (char*)host_pointer(a[1]);
        if (!src || !dst) { set_error(14); break; }
        int r = link(src, dst);
        set_result((r < 0) ? (uint64_t)-1 : 0, (r < 0) ? (uint64_t)errno : 0);
        break;
    }
    case SYS_dup: {
        int r = dup((int)a[0]);
        set_result((r < 0) ? (uint64_t)-1 : (uint64_t)r, (r < 0) ? (uint64_t)errno : 0);
        break;
    }
    case SYS_pipe: {
        int fds[2];
        auto* host_fds = darwin_abi ? nullptr : guest_buffer(a[0], sizeof(fds));
        if (!darwin_abi && !host_fds) { set_error(EFAULT); break; }
        if (pipe(fds) < 0) { set_error(errno); break; }
        if (darwin_abi) {
            // Darwin's libc pipe stub copies the two return registers into fildes.
            set_result(fds[0], 0);
            jit_ptr->set_reg(1, fds[1]);
        } else {
            std::memcpy(host_fds, fds, sizeof(fds));
            set_result(0, 0);
        }
        break;
    }
    case SYS_getegid:
    case SYS_getgid:
    case SYS_geteuid:
    case SYS_getuid:
    case 286: { // gettid, the Darwin per-thread credential query
        const bool thread_credentials = syscall_num == 286;
        auto* uid_output = thread_credentials ? guest_buffer(a[0], sizeof(int32_t)) : nullptr;
        auto* gid_output = thread_credentials ? guest_buffer(a[1], sizeof(int32_t)) : nullptr;
        if (thread_credentials && ((a[0] && !uid_output) || (a[1] && !gid_output))) {
            set_error(EFAULT);
            break;
        }
        int32_t uid, gid;
        if (dserver_rpc_uidgid(-1, -1, &uid, &gid) < 0) {
            set_error(EIO);
            break;
        }
        if (uid_output)
            std::memcpy(uid_output, &uid, sizeof(uid));
        if (gid_output)
            std::memcpy(gid_output, &gid, sizeof(gid));
        const bool query_gid = syscall_num == SYS_getgid || syscall_num == SYS_getegid;
        set_result(thread_credentials ? 0 : static_cast<uint32_t>(query_gid ? gid : uid), 0);
        break;
    }
    case 336: { // proc_info
        constexpr uint64_t set_control = 5;
        constexpr uint64_t set_thread_name = 2;
        if (a[0] != set_control || a[2] != set_thread_name) { set_error(78); break; }
        if (a[1] != static_cast<uint64_t>(getpid())) { set_error(EPERM); break; }
        const auto length = a[5];
        if (length > 63) { set_error(63); break; }
        const auto* name = guest_buffer(a[4], length);
        if (length && !name) { set_error(EFAULT); break; }
        char host_name[16]{};
        if (length) std::memcpy(host_name, name, std::min<uint64_t>(length, sizeof(host_name) - 1));
        const int result = pthread_setname_np(pthread_self(), host_name);
        set_result(0, result);
        break;
    }
    case SYS_sigaction: {
        const auto* input = guest_buffer(a[1], sizeof(arm64_signals::GuestSigactionIn));
        auto* output = guest_buffer(a[2], sizeof(arm64_signals::GuestSigaction));
        if ((a[1] && !input) || (a[2] && !output)) { set_error(EFAULT); break; }
        arm64_signals::GuestSigactionIn action;
        arm64_signals::GuestSigaction previous;
        if (input) std::memcpy(&action, input, sizeof(action));
        const int error = arm64_signals::sigaction(static_cast<unsigned>(a[0]), input ? &action : nullptr,
                                                   output ? &previous : nullptr);
        if (error) { set_error(guest_signal_error(error)); break; }
        if (output) std::memcpy(output, &previous, sizeof(previous));
        set_result(0, 0);
        break;
    }
    case 53: { // sigaltstack
        const auto* input = guest_buffer(a[0], sizeof(arm64_signals::GuestStack));
        auto* output = guest_buffer(a[1], sizeof(arm64_signals::GuestStack));
        if ((a[0] && !input) || (a[1] && !output)) { set_error(EFAULT); break; }
        arm64_signals::GuestStack stack, previous;
        if (input) std::memcpy(&stack, input, sizeof(stack));
        const int error = arm64_signals::sigaltstack(*jit_ptr, input ? &stack : nullptr,
                                                     output ? &previous : nullptr);
        if (error) { set_error(guest_signal_error(error)); break; }
        if (output) std::memcpy(output, &previous, sizeof(previous));
        set_result(0, 0);
        break;
    }
    case 184: { // sigreturn: on success every register comes from the ucontext
        const int error = arm64_signals::sigreturn(*jit_ptr, a[0], a[1], guest_memory());
        if (error) set_error(guest_signal_error(error));
        else if (!a[0]) set_result(0, 0);
        break;
    }
    case 328: { // __pthread_kill
        const auto signal = static_cast<unsigned>(a[1]);
        if (signal >= std::size(guest_signals) || (signal && !guest_signals[signal])) {
            set_error(EINVAL);
            break;
        }
        const auto port = static_cast<uint32_t>(a[0]);
        uint32_t self_port = 0;
        const uint64_t tsd = jit_ptr->tpidrro_el0() & ~7ULL;
        if (tsd && address_space_.thread_port_offset) {
            const auto* port_slot = guest_buffer(tsd + address_space_.thread_port_offset, sizeof(self_port));
            if (port_slot) std::memcpy(&self_port, port_slot, sizeof(self_port));
        }
        if (port && port == self_port) {
            // The server runs outside the guest PID namespace. Deliver a self
            // signal locally so SA_SIGINFO sees the guest process as sender.
            const int error = pthread_kill(pthread_self(), guest_signals[signal]);
            set_result(0, error ? boxarm::darwin::errno_from_linux(error) : 0);
            break;
        }
        const int result = dserver_rpc_pthread_kill(port, guest_signals[signal]);
        set_result(0, result < 0 ? boxarm::darwin::errno_from_linux(-result) : 0);
        break;
    }
    case 52: { // sigpending
        auto* output = guest_buffer(a[0], sizeof(uint32_t));
        if (!a[0]) { set_result(0, 0); break; }
        if (!output) { set_error(EFAULT); break; }
        sigset_t pending;
        const int result = sigpending(&pending);
        if (result == 0) {
            // Also signals caught but not yet delivered to the guest.
            const uint32_t mask = host_to_guest_signal_mask(pending) | arm64_signals::pending();
            std::memcpy(output, &mask, sizeof(mask));
        }
        set_host_io_result(result);
        break;
    }
    case 111: // sigsuspend
    case 410: { // sigsuspend_nocancel
        sigset_t original;
        const int error = pthread_sigmask(SIG_SETMASK, nullptr, &original);
        if (error) {
            set_error(boxarm::darwin::errno_from_linux(error));
            break;
        }
        const auto guest_mask = static_cast<uint32_t>(a[0]);
        sigset_t mask = original;
        apply_guest_signal_mask(mask, guest_mask, true);
        // Unless one is already caught and waiting, sleep until a handler
        // runs. Either way the handler runs under the suspend mask and its
        // sigreturn restores the original one.
        if (!(arm64_signals::pending() & ~guest_mask))
            sigsuspend(&mask);
        pthread_sigmask(SIG_SETMASK, &mask, nullptr);
        arm64_signals::suspended(*jit_ptr, original);
        set_error(EINTR);
        break;
    }
    case SYS_setitimer:
    case SYS_getitimer: {
        struct GuestTimeval {
            int64_t seconds;
            int32_t microseconds;
            int32_t padding;
        };
        struct GuestTimer {
            GuestTimeval interval;
            GuestTimeval value;
        };
        const bool setting = syscall_num == SYS_setitimer;
        const auto output_address = a[setting ? 2 : 1];
        auto* output = guest_buffer(output_address, sizeof(GuestTimer));
        if ((!setting || output_address) && !output) { set_error(EFAULT); break; }
        itimerval next{};
        if (setting && a[1]) {
            const auto* input = guest_buffer(a[1], sizeof(GuestTimer));
            if (!input) { set_error(EFAULT); break; }
            GuestTimer timer;
            std::memcpy(&timer, input, sizeof(timer));
            next.it_interval = {timer.interval.seconds, timer.interval.microseconds};
            next.it_value = {timer.value.seconds, timer.value.microseconds};
        }
        itimerval previous{};
        const auto which = static_cast<int>(a[0]);
        const int result = setting && a[1] ? setitimer(which, &next, output ? &previous : nullptr)
                                           : getitimer(which, &previous);
        if (result == 0 && output) {
            const GuestTimer timer{
                {previous.it_interval.tv_sec, static_cast<int32_t>(previous.it_interval.tv_usec), 0},
                {previous.it_value.tv_sec, static_cast<int32_t>(previous.it_value.tv_usec), 0},
            };
            std::memcpy(output, &timer, sizeof(timer));
        }
        set_host_io_result(result);
        break;
    }
    case SYS_sigprocmask:
    case 329: { // __pthread_sigmask
        const auto* input = guest_buffer(a[1], sizeof(uint32_t));
        auto* output = guest_buffer(a[2], sizeof(uint32_t));
        if ((a[1] && !input) || (a[2] && !output)) { set_error(EFAULT); break; }
        const auto how = a[0];
        if (input && (how < 1 || how > 3)) { set_error(EINVAL); break; }
        constexpr int modes[] = {SIG_BLOCK, SIG_UNBLOCK, SIG_SETMASK};
        sigset_t before;
        int result = pthread_sigmask(SIG_SETMASK, nullptr, &before);
        if (result == 0 && input) {
            uint32_t mask;
            std::memcpy(&mask, input, sizeof(mask));
            sigset_t next;
            if (how == 3)
                next = before; // Keep host-only signals as they were.
            else
                sigemptyset(&next);
            apply_guest_signal_mask(next, mask, how == 3);
            result = pthread_sigmask(modes[how - 1], &next, nullptr);
        }
        if (result == 0 && output) {
            const uint32_t mask = host_to_guest_signal_mask(before);
            std::memcpy(output, &mask, sizeof(mask));
        }
        if (result == 0 && input)
            arm64_signals::mask_changed(*jit_ptr);
        set_result(0, result);
        break;
    }
    case SYS_kill: {
        int signal = static_cast<int>(a[1]);
        if (darwin_abi && signal != 0) {
            if (signal < 0 || static_cast<unsigned>(signal) >= std::size(guest_signals) ||
                !guest_signals[signal]) { set_error(EINVAL); break; }
            signal = guest_signals[signal];
        }
        int r = kill(static_cast<pid_t>(a[0]), signal);
        set_result((r < 0) ? (uint64_t)-1 : 0, (r < 0) ? (uint64_t)errno : 0);
        break;
    }
    case SYS_access: {
        const auto path = guest_path(a[0]);
        if (!path) { set_error(14); break; }
        int r = access(path->c_str(), (int)a[1]);
        set_result((r < 0) ? (uint64_t)-1 : 0, (r < 0) ? (uint64_t)errno : 0);
        break;
    }
    case SYS_getrlimit:
    case SYS_setrlimit: {
        constexpr uint64_t darwin_infinity = INT64_MAX;
        constexpr int resources[] = {
            RLIMIT_CPU, RLIMIT_FSIZE, RLIMIT_DATA, RLIMIT_STACK, RLIMIT_CORE,
            RLIMIT_AS, RLIMIT_MEMLOCK, RLIMIT_NPROC, RLIMIT_NOFILE,
        };
        const auto resource = a[0] & ~uint64_t{0x1000}; // _RLIMIT_POSIX_FLAG
        if (resource >= sizeof(resources) / sizeof(resources[0])) {
            set_error(EINVAL);
            break;
        }
        uint64_t guest_limits[2];
        auto* output = guest_buffer(a[1], sizeof(guest_limits));
        if (!output) {
            set_error(EFAULT);
            break;
        }
        int result;
        if (syscall_num == SYS_getrlimit) {
            struct rlimit limits;
            result = getrlimit(resources[resource], &limits);
            if (!result) {
                guest_limits[0] = limits.rlim_cur == RLIM_INFINITY ? darwin_infinity : limits.rlim_cur;
                guest_limits[1] = limits.rlim_max == RLIM_INFINITY ? darwin_infinity : limits.rlim_max;
                std::memcpy(output, guest_limits, sizeof(guest_limits));
            }
        } else {
            std::memcpy(guest_limits, output, sizeof(guest_limits));
            const struct rlimit limits{
                guest_limits[0] == darwin_infinity ? RLIM_INFINITY : guest_limits[0],
                guest_limits[1] == darwin_infinity ? RLIM_INFINITY : guest_limits[1],
            };
            result = setrlimit(resources[resource], &limits);
        }
        set_result(0, result < 0 ? errno : 0);
        break;
    }
    case 274: { // sysctlbyname
        const auto length = static_cast<size_t>(a[1]);
        const auto* name = guest_buffer(a[0], length);
        if (!name) { set_error(EFAULT); break; }
        std::string_view key(reinterpret_cast<const char*>(name), length);
        if (key.back() == '\0') key.remove_suffix(1);
        report_sysctl_key(key);
        break;
    }
    case SYS_sysctl: {
        if (a[1] != 2) { set_error(ENOENT); break; }
        uint32_t mib[2];
        const auto* name = guest_buffer(a[0], sizeof(mib));
        if (!name) { set_error(EFAULT); break; }
        std::memcpy(mib, name, sizeof(mib));
        std::string_view key;
        if (mib[0] == 1) {
            switch (mib[1]) {
            case 1: key = "kern.ostype"; break;
            case 2: key = "kern.osrelease"; break;
            case 4: key = "kern.version"; break;
            case 10: key = "kern.hostname"; break;
            }
        } else if (mib[0] == 6) {
            switch (mib[1]) {
            case 1: key = "hw.machine"; break;
            case 3: key = "hw.ncpu"; break;
            case 7: key = "hw.pagesize"; break;
            case 12: key = "hw.machine_arch"; break;
            case 25: key = "hw.availcpu"; break;
            }
        }
        report_sysctl_key(key);
        break;
    }
    case 489: // mremap_encrypted
        if (a[2] != 0)
            set_error(45); // ENOTSUP: no guest decryption provider
        else if ((a[0] & 4095) || a[0] + a[1] < a[0])
            set_error(22);
        else
            set_result(0, 0); // LC_ENCRYPTION_INFO declares unencrypted contents.
        break;
    case DARWIN_SYS_getentropy: {
        const auto size = static_cast<size_t>(a[1]);
        if (size > 256) { set_error(5); break; } // EIO
        uint8_t* buffer = host_pointer(a[0]);
        if (size && (!buffer || !host_pointer(a[0] + size - 1))) { set_error(14); break; }
        if (size && getentropy(buffer, size) != 0) { set_error(errno); break; }
        set_result(0, 0);
        break;
    }
    case DARWIN_SYS_thread_selfid: {
        pid_t tid = gettid();
        set_result((uint64_t)tid, 0);
        break;
    }
    case SYS_psynch_mutexwait:
    case SYS_psynch_mutexdrop: {
        const auto mutex = reinterpret_cast<uintptr_t>(host_pointer(a[0]));
        if (!mutex) {
            set_error(EFAULT);
            break;
        }
        uint32_t value = 0;
        const int status = syscall_num == SYS_psynch_mutexwait
            ? dserver_rpc_psynch_mutexwait(mutex, a[1], a[2], a[3], a[4], &value)
            : dserver_rpc_psynch_mutexdrop(mutex, a[1], a[2], a[3], a[4], &value);
        if (status < 0) {
            set_error(status == -EINTR ? 4 : EIO);
        } else {
            set_result(value, status);
        }
        break;
    }
    case 303: // psynch_cvbroad
    case 304: // psynch_cvsignal
    case 305: // psynch_cvwait
    case 312: { // psynch_cvclrprepost
        const auto cv = reinterpret_cast<uintptr_t>(host_pointer(a[0]));
        const unsigned mutex_arg = syscall_num == 305 ? 3 : 4;
        const auto mutex = syscall_num == 312 ? 0 :
            reinterpret_cast<uintptr_t>(host_pointer(a[mutex_arg]));
        if (!cv || (syscall_num != 312 && a[mutex_arg] && !mutex)) {
            set_error(EFAULT);
            break;
        }
        uint32_t value = 0;
        int status;
        switch (syscall_num) {
        case 303:
            status = dserver_rpc_psynch_cvbroad(cv, a[1], a[2], a[3], mutex, a[5], a[6], &value);
            break;
        case 304:
            status = dserver_rpc_psynch_cvsignal(cv, a[1], a[2], a[3], mutex, a[5], a[6], a[7], &value);
            break;
        case 305:
            status = dserver_rpc_psynch_cvwait(cv, a[1], a[2], mutex, a[4], a[5], a[6], a[7], &value);
            break;
        default:
            status = dserver_rpc_psynch_cvclrprepost(cv, a[1], a[2], a[3], a[4], a[5], a[6], &value);
            break;
        }
        if (status < 0) {
            set_error(status == -EINTR ? 4 : EIO);
        } else {
            set_result(value, status);
        }
        break;
    }
    case SYS_psynch_rw_rdlock:
    case SYS_psynch_rw_wrlock:
    case SYS_psynch_rw_unlock: {
        const auto lock = reinterpret_cast<uintptr_t>(host_pointer(a[0]));
        if (!lock) { set_error(EFAULT); break; }
        auto operation = dserver_rpc_psynch_rw_unlock;
        if (syscall_num == SYS_psynch_rw_rdlock) operation = dserver_rpc_psynch_rw_rdlock;
        if (syscall_num == SYS_psynch_rw_wrlock) operation = dserver_rpc_psynch_rw_wrlock;
        uint32_t value = 0;
        const int status = operation(lock, a[1], a[2], a[3], a[4], &value);
        if (status < 0)
            set_error(status == -EINTR ? 4 : EIO);
        else
            set_result(value, status);
        break;
    }
    case 515: // ulock_wait
    case 516: { // ulock_wake
        constexpr uint32_t no_errno = 0x01000000;
        constexpr uint32_t wake_all = 0x00000100;
        constexpr uint32_t wake_thread = 0x00000200;
        const auto operation = static_cast<uint32_t>(a[0]);
        const auto opcode = operation & 0xff;
        auto* address = guest_buffer(a[1], sizeof(uint32_t));
        int error = 0;
        uint64_t result = 0;
        if (opcode != 1 && opcode != 2) {
            error = EINVAL;
        } else if (!address) {
            error = EFAULT;
        } else if (syscall_num == 515) {
            const auto timeout = static_cast<uint32_t>(a[3]);
            const timespec interval{timeout / 1000000, (timeout % 1000000) * 1000};
            const long status = syscall(__NR_futex, address, FUTEX_WAIT_PRIVATE,
                                        static_cast<uint32_t>(a[2]), timeout ? &interval : nullptr);
            if (status == 0 || errno == EAGAIN) {
                result = 1;
            } else {
                error = errno == ETIMEDOUT ? 60 : errno;
            }
        } else {
            // Match Darling's native fallback for a wake directed at a specific thread.
            const int count = operation & (wake_all | wake_thread) ? std::numeric_limits<int>::max() : 1;
            if (syscall(__NR_futex, address, FUTEX_WAKE_PRIVATE, count) < 0)
                error = errno;
        }
        if (error && (operation & no_errno))
            set_result(static_cast<uint64_t>(-error), 0);
        else
            set_result(result, error);
        break;
    }
    case 331: { // __disable_threadsignal
        if (!a[0]) { set_error(45); break; } // ENOTSUP
        // libpthread uses this before tearing down thread-local state.
        dserver_rpc_pthread_canceled(2);
        sigset_t mask;
        sigemptyset(&mask);
        apply_guest_signal_mask(mask, UINT32_MAX, false);
        const int error = pthread_sigmask(SIG_BLOCK, &mask, nullptr);
        set_result(0, boxarm::darwin::errno_from_linux(error));
        break;
    }
    case 332: { // pthread_markcancel
        const int result = dserver_rpc_pthread_markcancel(static_cast<uint32_t>(a[0]));
        set_result(result, result < 0 ? -result : 0);
        break;
    }
    case 333: { // pthread_canceled
        const int result = dserver_rpc_pthread_canceled(static_cast<int32_t>(a[0]));
        set_result(result, result < 0 ? -result : 0);
        break;
    }
    case 334: // __semwait_signal
    case 423: { // __semwait_signal_nocancel
        const auto wait_name = static_cast<uint32_t>(a[0]);
        const auto signal_name = static_cast<uint32_t>(a[1]);
        int result;
        if (a[2]) {
            auto seconds = static_cast<int64_t>(a[4]);
            auto nanoseconds = static_cast<int32_t>(a[5]);
            constexpr int nanoseconds_per_second = 1000000000;
            if (seconds < 0 || nanoseconds < 0 || nanoseconds >= nanoseconds_per_second) {
                set_error(EINVAL);
                break;
            }
            if (!a[3]) {
                timespec now;
                if (clock_gettime(CLOCK_REALTIME, &now) != 0) {
                    set_error(errno);
                    break;
                }
                seconds -= now.tv_sec;
                nanoseconds -= now.tv_nsec;
                if (nanoseconds < 0) {
                    nanoseconds += nanoseconds_per_second;
                    --seconds;
                }
                if (seconds < 0) {
                    seconds = 0;
                    nanoseconds = 0;
                }
            }
            const auto timeout_seconds = static_cast<uint32_t>(std::min<int64_t>(seconds, UINT32_MAX));
            result = signal_name
                ? dserver_rpc_semaphore_timedwait_signal(wait_name, signal_name, timeout_seconds, nanoseconds)
                : dserver_rpc_semaphore_timedwait(wait_name, timeout_seconds, nanoseconds);
        } else {
            result = signal_name
                ? dserver_rpc_semaphore_wait_signal(wait_name, signal_name)
                : dserver_rpc_semaphore_wait(wait_name);
        }
        constexpr int kern_aborted = 14;
        constexpr int kern_operation_timed_out = 49;
        constexpr int darwin_etimedout = 60;
        if (result == 0)
            set_result(0, 0);
        else if (result == kern_aborted || result == -EINTR)
            set_error(EINTR);
        else if (result == kern_operation_timed_out)
            set_error(darwin_etimedout);
        else
            set_error(EINVAL);
        break;
    }
    case SYS_writev:
    case SYS_readv:
    case 411: // readv_nocancel
    case 412: { // writev_nocancel
        struct GuestIovec {
            uint64_t base;
            uint64_t size;
        };
        constexpr unsigned max_vectors = 1024;
        const auto count = static_cast<uint32_t>(a[2]);
        if (count > max_vectors) {
            set_error(EINVAL);
            break;
        }
        const auto* input = guest_buffer(a[1], count * sizeof(GuestIovec));
        if (count && !input) {
            set_error(EFAULT);
            break;
        }
        // Most VLC filesystem reads have one iovec. Keep short lists on the
        // stack without reserving space for IOV_MAX on every call.
        std::array<struct iovec, 8> small_vectors;
        std::vector<struct iovec> large_vectors;
        if (count > small_vectors.size())
            large_vectors.resize(count);
        auto* vectors = large_vectors.empty() ? small_vectors.data() : large_vectors.data();
        unsigned index = 0;
        for (; index < count; ++index) {
            GuestIovec entry;
            std::memcpy(&entry, input + index * sizeof(entry), sizeof(entry));
            auto* buffer = guest_buffer(entry.base, entry.size);
            if (entry.size && !buffer)
                break;
            vectors[index] = {buffer, static_cast<size_t>(entry.size)};
        }
        if (index != count) {
            set_error(EFAULT);
            break;
        }
        const bool writing = syscall_num == SYS_writev || syscall_num == 412;
        const auto result = writing ? writev(a[0], vectors, count) : readv(a[0], vectors, count);
        set_result(result, result < 0 ? errno : 0);
        break;
    }
    case SYS_madvise: {
        int r = madvise((void*)(uintptr_t)a[0], (size_t)a[1], (int)a[2]);
        set_result((r < 0) ? (uint64_t)-1 : 0, (r < 0) ? (uint64_t)errno : 0);
        break;
    }
    case SYS_maxpermit:
    default: {
        const auto number = static_cast<unsigned>(syscall_num);
        const auto index = number / 64;
        const uint64_t bit = uint64_t{1} << (number % 64);
        auto& reported = address_space_.reported_syscalls;
        const bool first = index >= reported.size() ||
            !(__atomic_fetch_or(&reported[index], bit, __ATOMIC_RELAXED) & bit);
        if (first) {
            fprintf(stderr, "arm64 JIT: unhandled Unix syscall %d (x16=0x%llx)\n"
                    "  args: x0=0x%llx x1=0x%llx x2=0x%llx x3=0x%llx x4=0x%llx x5=0x%llx x6=0x%llx\n",
                    syscall_num, static_cast<unsigned long long>(jit_ptr->reg(16)),
                    (unsigned long long)a[0], (unsigned long long)a[1], (unsigned long long)a[2],
                    (unsigned long long)a[3], (unsigned long long)a[4], (unsigned long long)a[5],
                    (unsigned long long)a[6]);
        }
        set_error(78); // ENOSYS
        break;
    }
    }
}
