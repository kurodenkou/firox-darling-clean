/*
 This file is part of Darling.
 Copyright (C) 2026 Darling Developers
 Licensed under GPLv3.
*/

#pragma once

#include "arm64-jit.h"
#include <array>
#include <atomic>
#include <darlingserver/rpc.h>
#include <darlingserver/rpc-supplement.h>

#include <cfenv>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cassert>
#include <vector>
#include <map>
#include <mutex>
#include <memory>
#include <bitset>
#include <future>
#include <thread>
#include <chrono>
#include <condition_variable>
#include <limits>
#include <limits.h>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <unordered_map>

#include "cpu/cpu.h"

#include <unistd.h>
#include <sys/mman.h>
#include <sys/epoll.h>
#include <sys/eventfd.h>
#include <sys/inotify.h>
#include <sys/signalfd.h>
#include <sys/timerfd.h>
#include <fcntl.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <sys/vfs.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <poll.h>
#include <errno.h>
#include <time.h>
#include <sched.h>
#include <semaphore.h>
#include <sys/ioctl.h>
#include <dirent.h>
#include <signal.h>
#include <sys/uio.h>
#include <sys/wait.h>
#include <sys/time.h>
#include <sys/resource.h>
#include <asm/unistd.h>
#include <linux/futex.h>
#ifdef MLDR_ARM64_X11
#include <dlfcn.h>
#include <EGL/egl.h>
#define GL_GLEXT_PROTOTYPES 1
#include <GL/glx.h>
#include <fontconfig/fontconfig.h>
#include <tiffio.h>
#include <ft2build.h>
#include FT_FREETYPE_H
#include FT_TRUETYPE_TABLES_H
#include <X11/Xlibint.h>
#include <X11/XKBlib.h>
#include <X11/Xcursor/Xcursor.h>
#include <X11/extensions/Xrandr.h>
#undef min
#undef max
#endif

// ============================================================================
// Mapping tracking
// ============================================================================
// Darwin sigset_t uses the BSD signal numbering and is 32 bits wide.
inline constexpr int guest_signals[] = {
    0, SIGHUP, SIGINT, SIGQUIT, SIGILL, SIGTRAP, SIGABRT, 0, SIGFPE,
    SIGKILL, SIGBUS, SIGSEGV, SIGSYS, SIGPIPE, SIGALRM, SIGTERM, SIGURG,
    SIGSTOP, SIGTSTP, SIGCONT, SIGCHLD, SIGTTIN, SIGTTOU, SIGIO,
    SIGXCPU, SIGXFSZ, SIGVTALRM, SIGPROF, SIGWINCH, 0, SIGUSR1, SIGUSR2,
};

inline void apply_guest_signal_mask(sigset_t& host, uint32_t guest, bool replace) {
    for (unsigned i = 1; i < std::size(guest_signals); ++i) {
        const int signal = guest_signals[i];
        if (!signal) continue;
        if (guest & (uint32_t{1} << (i - 1)))
            sigaddset(&host, signal);
        else if (replace)
            sigdelset(&host, signal);
    }
}

inline uint32_t host_to_guest_signal_mask(const sigset_t& host) {
    uint32_t guest = 0;
    for (unsigned i = 1; i < std::size(guest_signals); ++i)
        if (guest_signals[i] && sigismember(&host, guest_signals[i]) == 1)
            guest |= uint32_t{1} << (i - 1);
    return guest;
}

struct Mapping {
    uint64_t guest_start;
    uint64_t guest_end;       // exclusive
};

extern "C" sockaddr_un __dserver_socket_address_data;
extern "C" int __dserver_main_thread_socket_fd;
extern "C" int __dserver_process_lifetime_pipe_fd;
extern "C" int __mldr_create_process_lifetime_pipe(int* fds);
extern "C" void __mldr_close_process_lifetime_pipe(int fd);
extern "C" int __mldr_create_rpc_socket(void);
extern "C" void __mldr_close_rpc_socket(int);
extern "C" thread_local int __mldr_worker_rpc_socket_fd;

struct GuestAddressSpace : std::enable_shared_from_this<GuestAddressSpace> {
    static constexpr size_t processor_count = 256;
    std::array<uint8_t, 4096> commpage{};
    void* identity_commpage = MAP_FAILED;

    ~GuestAddressSpace() {
        if (identity_commpage != MAP_FAILED)
            munmap(identity_commpage, commpage.size());
    }
    std::bitset<processor_count> workers;
    uint64_t thread_entry = 0;
    uint64_t dispatch_offset = 0;
    uint32_t tsd_offset = 0;
    uint32_t thread_port_offset = 0;
    struct NamedSemaphore {
        std::shared_ptr<sem_t> semaphore;
        size_t opens = 1;
    };
    std::unordered_map<uint64_t, NamedSemaphore> semaphores;
    std::vector<Mapping> mappings;
    std::array<uint64_t, 16> reported_syscalls{};
#ifdef MLDR_ARM64_X11
    std::unordered_map<uint64_t, std::pair<uint64_t, size_t>> x11_displays;
    std::unordered_map<uint64_t, uint64_t> x11_input_methods;
    std::unordered_map<uint64_t, size_t> x11_free_buffers;
    std::unordered_map<uint64_t, uint64_t> x11_input_contexts;
    std::unordered_map<FcPattern*, std::vector<std::unique_ptr<std::string>>> font_pattern_strings;
    std::unordered_map<FT_GlyphSlot, std::pair<uint64_t, size_t>> font_bitmaps;
    std::set<std::string> gl_strings;
#endif
    mutable std::mutex mutex;
    std::recursive_mutex dyld_lock;
};

// ============================================================================
// Forward declarations
// ============================================================================
struct arm64_jit_context;

// ============================================================================
// Arm64JitCallbacks
// ============================================================================

class Arm64JitCallbacks {
public:
    explicit Arm64JitCallbacks(GuestAddressSpace& address_space)
        : address_space_(address_space) {}

    boxarm::Cpu* jit_ptr = nullptr;
    std::string root_path;
    bool thread_exited = false;
    bool fork_child_pending = false;

    void add_mapping(uint64_t guest_start, uint64_t size, uint8_t* host_ptr) {
        if (!size || guest_start != reinterpret_cast<uintptr_t>(host_ptr) ||
            guest_start + size < guest_start)
            return;
        std::lock_guard<std::mutex> lock(address_space_.mutex);
        address_space_.mappings.push_back({guest_start, guest_start + size});
    }

    uint8_t* host_pointer(uint64_t address) const {
        return is_identity_mapping(address, 1) ? reinterpret_cast<uint8_t*>(address) : nullptr;
    }

    void attach_cpu(boxarm::Cpu& cpu) {
        jit_ptr = &cpu;
        cpu.set_fault_hook([this] { dump_guest_stack(); });
        cpu.set_code_reader([this](uint64_t address) -> std::optional<uint32_t> {
            const auto* code = guest_buffer(address, sizeof(uint32_t));
            if (!code) return std::nullopt;
            uint32_t instruction;
            std::memcpy(&instruction, code, sizeof(instruction));
            return instruction;
        });
    }

    void CallSVC(std::uint32_t svc_imm);

    static uint64_t counter() {
        timespec now{};
        clock_gettime(CLOCK_MONOTONIC, &now);
        return uint64_t{1000000000} * now.tv_sec + now.tv_nsec;
    }

    // ----- Host-side helpers --------------------------------------------------

    void sample_guest() {
        fprintf(stderr, "arm64 JIT: sample PC 0x%lx\n",
                static_cast<unsigned long>(jit_ptr->pc()));
        dump_guest_stack();
    }

    void set_entry(uint64_t pc, uint64_t sp) { entry_pc_ = pc; entry_sp_ = sp; }
    uint64_t entry_pc() const { return entry_pc_; }
    uint64_t entry_sp() const { return entry_sp_; }
    int s2c_reply(const dserver_s2c_call_t& call, size_t size, int fd,
                  dserver_s2c_replyhdr_t header, void* reply) {
        switch (header.s2c_number) {
        case dserver_s2c_msgnum_mmap: {
            if (size < sizeof(call.mmap))
                return -EBADMSG;
            const auto& request = call.mmap;
            auto& response = *static_cast<dserver_s2c_reply_mmap_t*>(reply);
            response = {header, static_cast<uint64_t>(-1), EINVAL};
            if (!request.length || page_round(request.length) < request.length)
                return sizeof(response);
            if ((request.fd == 0 && fd < 0) || (request.fd != 0 && request.fd != -1))
                return sizeof(response);
            int flags = request.flags;
            const bool replacing = (flags & MAP_FIXED) &&
                is_identity_mapping(request.address, page_round(request.length));
            if ((flags & MAP_FIXED) && !replacing)
                flags = (flags & ~MAP_FIXED) | MAP_FIXED_NOREPLACE;
            void* result = mmap(reinterpret_cast<void*>(request.address), request.length,
                                request.protection, flags, request.fd == 0 ? fd : -1, request.offset);
            if (result == MAP_FAILED) {
                response.errno_result = errno;
            } else {
                const auto address = reinterpret_cast<uintptr_t>(result);
                if (replacing) {
                    remove_mapping(address, page_round(request.length));
                    boxarm::Cpu::invalidate_all(address, page_round(request.length));
                }
                add_mapping(address, page_round(request.length), static_cast<uint8_t*>(result));
                response = {header, address, 0};
            }
            return sizeof(response);
        }
        case dserver_s2c_msgnum_munmap: {
            if (size < sizeof(call.munmap))
                return -EBADMSG;
            const auto& request = call.munmap;
            const auto length = page_round(request.length);
            auto& response = *static_cast<dserver_s2c_reply_munmap_t*>(reply);
            response = {header, -1, EINVAL};
            if (length >= request.length && is_identity_mapping(request.address, length)) {
                const int result = munmap(reinterpret_cast<void*>(request.address), length);
                if (result == 0) {
                    remove_mapping(request.address, length);
                    boxarm::Cpu::invalidate_all(request.address, length);
                }
                response = {header, result, result < 0 ? errno : 0};
            }
            return sizeof(response);
        }
        case dserver_s2c_msgnum_mprotect: {
            if (size < sizeof(call.mprotect))
                return -EBADMSG;
            const auto& request = call.mprotect;
            auto& response = *static_cast<dserver_s2c_reply_mprotect_t*>(reply);
            response = {header, -1, EINVAL};
            if (is_identity_mapping(request.address, request.length)) {
                const int result = mprotect(reinterpret_cast<void*>(request.address), request.length, request.protection);
                if (result == 0)
                    boxarm::Cpu::invalidate_all(request.address, page_round(request.length));
                response = {header, result, result < 0 ? errno : 0};
            }
            return sizeof(response);
        }
        case dserver_s2c_msgnum_msync: {
            if (size < sizeof(call.msync))
                return -EBADMSG;
            const auto& request = call.msync;
            auto& response = *static_cast<dserver_s2c_reply_msync_t*>(reply);
            response = {header, -1, EINVAL};
            if (is_identity_mapping(request.address, request.size)) {
                const int result = msync(reinterpret_cast<void*>(request.address), request.size, request.sync_flags);
                response = {header, result, result < 0 ? errno : 0};
            }
            return sizeof(response);
        }
        default:
            return -ENOSYS;
        }
    }

private:
#ifdef MLDR_ARM64_X11
    template<class T>
    void map_x11_result(T* pointer, size_t count = 1) {
        if (pointer && count)
            add_mapping(reinterpret_cast<uintptr_t>(pointer), count * sizeof(T),
                        reinterpret_cast<uint8_t*>(pointer));
    }

    template<class T>
    void unmap_x11_result(T* pointer, size_t count = 1) {
        if (pointer && count)
            remove_mapping(reinterpret_cast<uintptr_t>(pointer), count * sizeof(T));
    }

    void handle_x11_display_call();
    void handle_egl_call();
    template<class T>
    T* font_output(unsigned reg) const;
    void map_font_string(const char* string);
    void map_font_face(FT_Face face);
    void forget_font_bitmap(FT_GlyphSlot slot);
    void forget_font_pattern_strings(FcPattern* pattern);
    void handle_font_call();
    bool decode_tiff();
    std::optional<std::string> gl_guest_string(uint64_t address) const;
    void handle_gl_call();
#endif

    void dump_guest_stack() {
        fprintf(stderr, "arm64 JIT: guest LR 0x%lx\n",
                static_cast<unsigned long>(jit_ptr->reg(30)));
        uint64_t frame = jit_ptr->reg(29);
        for (unsigned depth = 0; frame && depth < 24; ++depth) {
            uint64_t record[2];
            const auto* bytes = guest_buffer(frame, sizeof(record));
            if (!bytes || (frame & 15))
                break;
            std::memcpy(record, bytes, sizeof(record));
            fprintf(stderr, "arm64 JIT: guest frame %u return address 0x%lx\n", depth,
                    static_cast<unsigned long>(record[1]));
            if (record[0] <= frame)
                break;
            frame = record[0];
        }
    }

    template <typename T>
    T read_float_register(unsigned index) {
        const auto value = jit_ptr->vec(index);
        T result;
        std::memcpy(&result, value.data(), sizeof(result));
        return result;
    }

    template <typename T>
    void write_float_register(unsigned index, T result) {
        std::array<uint64_t, 2> value{};
        std::memcpy(value.data(), &result, sizeof(result));
        jit_ptr->set_vec(index, value);
    }

    void handle_libm_call(bool generated);
    int create_guest_thread(const uint64_t* args);
    int launch_guest_process(const uint64_t* args, bool replace);

    static uint64_t page_round(uint64_t size) {
        return (size + 4095) & ~uint64_t{4095};
    }

    bool is_identity_mapping(uint64_t start, uint64_t size) const {
        if (!size || start + size < start)
            return false;
        const auto end = start + size;
        std::lock_guard<std::mutex> lock(address_space_.mutex);
        while (start < end) {
            const auto current = start;
            for (const auto& mapping : address_space_.mappings) {
                if (mapping.guest_start <= start && start < mapping.guest_end) {
                    start = mapping.guest_end;
                    break;
                }
            }
            if (start == current)
                return false;
        }
        return true;
    }

    void remove_mapping(uint64_t start, uint64_t size) {
        const auto end = start + size;
        std::lock_guard<std::mutex> lock(address_space_.mutex);
        // Preserve the parts that remain mapped.
        for (size_t i = 0; i < address_space_.mappings.size();) {
            const auto mapping = address_space_.mappings[i];
            if (mapping.guest_end <= start || mapping.guest_start >= end) {
                ++i;
                continue;
            }
            address_space_.mappings.erase(address_space_.mappings.begin() + i);
            if (mapping.guest_start < start)
                address_space_.mappings.push_back({mapping.guest_start, start});
            if (mapping.guest_end > end)
                address_space_.mappings.push_back({end, mapping.guest_end});
        }
    }

    std::optional<std::string> guest_path(uint64_t address) const {
        const auto* path = reinterpret_cast<const char*>(host_pointer(address));
        if (!path)
            return std::nullopt;
        constexpr std::string_view system_root = "/Volumes/SystemRoot";
        const std::string_view guest(path);
        if (guest == system_root)
            return std::string("/");
        if (guest.compare(0, system_root.size() + 1, "/Volumes/SystemRoot/") == 0)
            return std::string(guest.substr(system_root.size()));
        return path[0] == '/' ? root_path + path : std::string(path);
    }

    void handle_platform_syscall() {
        switch (jit_ptr->reg(3)) {
        case 2: // thread_set_cthread_self
            jit_ptr->tpidrro_el0() = jit_ptr->reg(0);
            break;
        case 3: // thread_get_cthread_self
            jit_ptr->set_reg(0, jit_ptr->tpidrro_el0());
            break;
        default:
            fprintf(stderr, "arm64 JIT: unsupported platform syscall %lu\n",
                    static_cast<unsigned long>(jit_ptr->reg(3)));
            break;
        }
    }
    long handle_kqueue_call();

    uint8_t* guest_buffer(uint64_t address, size_t size) const {
        return is_identity_mapping(address, size) ? reinterpret_cast<uint8_t*>(address) : nullptr;
    }

    void handle_mach_trap();
    void handle_unix_syscall(bool darwin_abi);

    // ----- Mach trap implementations -----
    void mach_msg_trap();
    void mach_reply_port();
    void mach_thread_self();
    void mach_task_self();
    void mach_host_self();
    void vm_deallocate_trap();
    void vm_protect_trap();
    void vm_map_trap();
    void mach_absolute_time_trap();
    void thread_switch_trap();
    void task_get_special_port_trap();
    void task_set_special_port_trap();
    void pid_for_task_trap();
    void task_name_for_pid_trap();
    void semaphore_signal_trap();
    void semaphore_wait_trap();
    void semaphore_signal_all_trap();
    void semaphore_wait_signal_trap();
    void bootstrap_register_trap();

    GuestAddressSpace& address_space_;
    uint64_t entry_pc_ = 0;
    uint64_t entry_sp_ = 0;
};
