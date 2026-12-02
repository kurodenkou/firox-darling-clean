/*
 This file is part of Darling.
 Copyright (C) 2026 Darling Developers
 Licensed under GPLv3.

 Full arm64 → x86_64 JIT for Darling using Dynarmic.

 This file implements:
 1. Dynarmic callback class (memory access, SVC interception)
 2. macOS Darwin syscall emulation for arm64 guest binaries
 3. Mach IPC via darlingserver RPC over a Unix domain socket
 4. Memory management (vm_map et al) via host mmap

 Darwin arm64 uses SVC #0x80 with the signed call number in x16
 and arguments starting in x0. BSD calls return error status in carry.
*/

#include "arm64-jit.h"
#include "arm64-kqueue.h"
#include "arm64-libm.h"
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
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <unordered_map>

#include <dynarmic/interface/A64/a64.h>
#include <dynarmic/interface/A64/config.h>
#include <dynarmic/interface/exclusive_monitor.h>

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
#define SYS_socket       98
#define SYS_connect      99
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
#define SYS_unlink       137
#define SYS_rmdir        138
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
#define SYS_psynch_rw_rdlock  321
#define SYS_psynch_rw_unlock  322
#define SYS___pthread_kill  327
#define SYS___pthread_sigmask 308
#define SYS___disable_threadsignal 328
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

// ----- BSD errno to Linux errno mapping -----
static inline int bsd_errno_to_linux(int bsd_err) {
    // Simple translation table for common errnos
    switch (bsd_err) {
        case 0: return 0;
        case 1:  return EPERM;
        case 2:  return ENOENT;
        case 3:  return ESRCH;
        case 4:  return EINTR;
        case 5:  return EIO;
        case 6:  return ENXIO;
        case 7:  return E2BIG;
        case 8:  return ENOEXEC;
        case 9:  return EBADF;
        case 10: return ECHILD;
        case 11: return EAGAIN;
        case 12: return ENOMEM;
        case 13: return EACCES;
        case 14: return EFAULT;
        case 15: return ENOTBLK;
        case 16: return EBUSY;
        case 17: return EEXIST;
        case 18: return EXDEV;
        case 19: return ENODEV;
        case 20: return ENOTDIR;
        case 21: return EISDIR;
        case 22: return EINVAL;
        case 23: return ENFILE;
        case 24: return EMFILE;
        case 25: return ENOTTY;
        case 26: return ETXTBSY;
        case 27: return EFBIG;
        case 28: return ENOSPC;
        case 29: return ESPIPE;
        case 30: return EROFS;
        case 31: return EMLINK;
        case 32: return EPIPE;
        case 33: return EDOM;
        case 34: return ERANGE;
        case 35: return EDEADLK;
        case 36: return ENAMETOOLONG;
        case 37: return ENOLCK;
        case 38: return ENOSYS;
        case 39: return ENOTEMPTY;
        case 40: return ELOOP;
        case 41: return EWOULDBLOCK;
        case 42: return ENOMSG;
        case 43: return EIDRM;
        case 44: return ECHRNG;
        case 45: return EL2NSYNC;
        case 46: return EL3HLT;
        case 47: return EL3RST;
        case 48: return ELNRNG;
        case 49: return EUNATCH;
        case 50: return ENOCSI;
        case 51: return EL2HLT;
        case 52: return EBADE;
        case 53: return EBADR;
        case 54: return EXFULL;
        case 55: return ENOANO;
        case 56: return EBADRQC;
        case 57: return EBADSLT;
        case 59: return EBFONT;
        case 60: return ENOSTR;
        case 61: return ENODATA;
        case 62: return ETIME;
        case 63: return ENOSR;
        case 64: return ENONET;
        case 65: return ENOPKG;
        case 66: return EREMOTE;
        case 67: return ENOLINK;
        case 68: return EADV;
        case 69: return ESRMNT;
        case 70: return ECOMM;
        case 71: return EPROTO;
        case 72: return EMULTIHOP;
        case 73: return EDOTDOT;
        case 74: return EBADMSG;
        case 75: return EOVERFLOW;
        case 76: return ENOTUNIQ;
        case 77: return EBADFD;
        case 78: return EREMCHG;
        case 79: return ELIBACC;
        case 80: return ELIBBAD;
        case 81: return ELIBSCN;
        case 82: return ELIBMAX;
        case 83: return ELIBEXEC;
        case 84: return EILSEQ;
        case 85: return ERESTART;
        case 86: return ESTRPIPE;
        case 87: return EUSERS;
        case 88: return ENOTSOCK;
        case 89: return EDESTADDRREQ;
        case 90: return EMSGSIZE;
        case 91: return EPROTOTYPE;
        case 92: return ENOPROTOOPT;
        case 93: return EPROTONOSUPPORT;
        case 94: return ESOCKTNOSUPPORT;
        case 95: return EOPNOTSUPP;
        case 96: return EPFNOSUPPORT;
        case 97: return EAFNOSUPPORT;
        case 98: return EADDRINUSE;
        case 99: return EADDRNOTAVAIL;
        case 100: return ENETDOWN;
        case 101: return ENETUNREACH;
        case 102: return ENETRESET;
        case 103: return ECONNABORTED;
        case 104: return ECONNRESET;
        case 105: return ENOBUFS;
        case 106: return EISCONN;
        case 107: return ENOTCONN;
        case 108: return ESHUTDOWN;
        case 109: return ETOOMANYREFS;
        case 110: return ETIMEDOUT;
        case 111: return ECONNREFUSED;
        case 112: return EHOSTDOWN;
        case 113: return EHOSTUNREACH;
        case 114: return EALREADY;
        case 115: return EINPROGRESS;
        case 116: return ESTALE;
        case 117: return EUCLEAN;
        case 118: return ENOTNAM;
        case 119: return ENAVAIL;
        case 120: return EISNAM;
        case 121: return EREMOTEIO;
        case 122: return EDQUOT;
        case 123: return ENOMEDIUM;
        case 124: return EMEDIUMTYPE;
        case 125: return ENOTSUP;
        default:  return bsd_err;  // pass through for unknown
    }
}

// ============================================================================
// Mapping tracking
// ============================================================================
struct Mapping {
    uint64_t guest_start;
    uint64_t guest_end;       // exclusive
    uint8_t* host_ptr;
};

extern "C" int __mldr_create_rpc_socket(void);
extern "C" void __mldr_close_rpc_socket(int);
extern "C" thread_local int __mldr_worker_rpc_socket_fd;

struct GuestAddressSpace : std::enable_shared_from_this<GuestAddressSpace> {
    static constexpr size_t processor_count = 256;
    Dynarmic::ExclusiveMonitor monitor{processor_count};
    std::bitset<processor_count> workers;
    uint64_t thread_entry = 0;
    uint64_t dispatch_offset = 0;
    uint32_t tsd_offset = 0;
    uint32_t thread_port_offset = 0;
    std::vector<Mapping> mappings;
    std::atomic<uint64_t> mapping_generation{0};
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

class Arm64JitCallbacks;
static thread_local Arm64JitCallbacks* active_guest_syscall;

class Arm64JitCallbacks final : public Dynarmic::A64::UserCallbacks {
    using VAddr = Dynarmic::A64::VAddr;
    using Vector = Dynarmic::A64::Vector;
public:
    explicit Arm64JitCallbacks(GuestAddressSpace& address_space)
        : address_space_(address_space) {}

    Dynarmic::A64::Jit* jit_ptr = nullptr;
    arm64_jit_context* context = nullptr;
    std::string root_path;
    uint64_t tpidrro_el0 = 0;
    uint64_t tpidr_el0 = 0;

    void add_mapping(uint64_t guest_start, uint64_t size, uint8_t* host_ptr) {
        std::lock_guard<std::mutex> lk(address_space_.mutex);
        address_space_.mappings.push_back({guest_start, guest_start + size, host_ptr});
    }

    uint8_t* host_pointer(uint64_t vaddr) const {
        const auto page = vaddr & ~uint64_t{4095};
        auto& cached = cached_pages_[(page >> 12) % cached_pages_.size()];
        const auto generation = address_space_.mapping_generation.load(std::memory_order_acquire);
        if (cache_generation_ == generation && cached.host && cached.address == page)
            return cached.host + (vaddr - page);
        return resolve_host_pointer(vaddr);
    }

    // Keep the common cache hit small enough to inline in memory callbacks.
    [[gnu::noinline]] uint8_t* resolve_host_pointer(uint64_t vaddr) const {
        const auto page = vaddr & ~uint64_t{4095};
        auto& cached = cached_pages_[(page >> 12) % cached_pages_.size()];
        std::lock_guard<std::mutex> lock(address_space_.mutex);
        const auto current_generation = address_space_.mapping_generation.load(std::memory_order_relaxed);
        if (cache_generation_ != current_generation) {
            cached_pages_.fill({});
            cache_generation_ = current_generation;
        }

        bool whole_page = true;
        for (const auto& m : address_space_.mappings) {
            if (vaddr >= m.guest_start && vaddr < m.guest_end) {
                // Cache only when the entire page resolves to this first matching mapping.
                if (whole_page && m.guest_start <= page && m.guest_end - page >= 4096)
                    cached = {page, m.host_ptr + (page - m.guest_start)};
                return m.host_ptr + (vaddr - m.guest_start);
            }
            if (m.guest_end > page && (m.guest_start <= page || m.guest_start - page < 4096))
                whole_page = false;
        }
        return nullptr;
    }

    // ----- Dynarmic callbacks ------------------------------------------------

    std::optional<std::uint32_t> MemoryReadCode(Dynarmic::A64::VAddr vaddr) override {
        auto* p = host_pointer(vaddr);
        if (!p) return std::nullopt;
        uint32_t insn;
        std::memcpy(&insn, p, sizeof(insn));
        return insn;
    }
    std::uint8_t  MemoryRead8(VAddr vaddr)  override { return *checked_ptr(vaddr); }
    std::uint16_t MemoryRead16(VAddr vaddr) override { uint16_t v; std::memcpy(&v, checked_ptr(vaddr), 2); return v; }
    std::uint32_t MemoryRead32(VAddr vaddr) override { uint32_t v; std::memcpy(&v, checked_ptr(vaddr), 4); return v; }
    std::uint64_t MemoryRead64(VAddr vaddr) override { uint64_t v; std::memcpy(&v, checked_ptr(vaddr), 8); return v; }
    Vector MemoryRead128(VAddr vaddr) override {
        Vector v;
        std::memcpy(&v, checked_ptr(vaddr), 16);
        return v;
    }

    void MemoryWrite8(VAddr vaddr, std::uint8_t  v) override { *checked_ptr(vaddr) = v; }
    void MemoryWrite16(VAddr vaddr, std::uint16_t v) override { std::memcpy(checked_ptr(vaddr), &v, 2); }
    void MemoryWrite32(VAddr vaddr, std::uint32_t v) override { std::memcpy(checked_ptr(vaddr), &v, 4); }
    void MemoryWrite64(VAddr vaddr, std::uint64_t v) override { std::memcpy(checked_ptr(vaddr), &v, 8); }
    void MemoryWrite128(VAddr vaddr, Vector value) override { std::memcpy(checked_ptr(vaddr), &value, 16); }

    bool MemoryWriteExclusive8(VAddr vaddr, std::uint8_t value, std::uint8_t expected) override {
        auto* p = checked_ptr(vaddr);
        return __sync_bool_compare_and_swap((uint8_t*)p, expected, value);
    }
    bool MemoryWriteExclusive16(VAddr vaddr, std::uint16_t value, std::uint16_t expected) override {
        auto* p = (uint16_t*)checked_ptr(vaddr);
        return __sync_bool_compare_and_swap(p, expected, value);
    }
    bool MemoryWriteExclusive32(VAddr vaddr, std::uint32_t value, std::uint32_t expected) override {
        auto* p = (uint32_t*)checked_ptr(vaddr);
        return __sync_bool_compare_and_swap(p, expected, value);
    }
    bool MemoryWriteExclusive64(VAddr vaddr, std::uint64_t value, std::uint64_t expected) override {
        auto* p = (uint64_t*)checked_ptr(vaddr);
        return __sync_bool_compare_and_swap(p, expected, value);
    }
    bool MemoryWriteExclusive128(VAddr vaddr, Vector value, Vector expected) override {
#if defined(__x86_64__)
        auto* address = guest_buffer(vaddr, sizeof(Vector));
        if (!address || (vaddr & (sizeof(Vector) - 1)))
            return false;
        const auto previous = (static_cast<__uint128_t>(expected[1]) << 64) | expected[0];
        const auto desired = (static_cast<__uint128_t>(value[1]) << 64) | value[0];
        return compare_exchange_pair(address, previous, desired) == previous;
#else
        return false;
#endif
    }

    bool IsReadOnlyMemory(VAddr) override { return false; }
    void InterpreterFallback(VAddr pc, size_t num_instructions) override {
        const auto instruction = MemoryReadCode(pc);
        // Dynarmic delegates ARMv8.1 LSE compare-and-swap to the runtime.
        if (num_instructions == 1 && instruction &&
            (emulate_lse_atomic(*instruction) || emulate_casp(*instruction) ||
             emulate_rcpc_access(*instruction))) {
            jit_ptr->SetPC(pc + sizeof(uint32_t));
            return;
        }
        // Guest pointers are unsigned. XPACI and XPACD leave them unchanged.
        if (num_instructions == 1 && instruction &&
            (*instruction & 0xffffffc0U) == 0xdac143c0U) {
            jit_ptr->SetPC(pc + sizeof(uint32_t));
            return;
        }
        fprintf(stderr, "arm64 JIT: unsupported instruction at PC 0x%lx (word 0x%08x)\n",
                static_cast<unsigned long>(pc), instruction.value_or(0));
        dump_guest_stack();
        _exit(1);
    }

    void CallSVC(std::uint32_t svc_imm) override {
        if (!jit_ptr) {
            fprintf(stderr, "arm64 JIT: SVC #%u with no jit_ptr\n", svc_imm);
            _exit(1);
        }

        struct RestoreContext {
            Arm64JitCallbacks* previous;
            ~RestoreContext() { active_guest_syscall = previous; }
        } restore{active_guest_syscall};
        active_guest_syscall = this;

        switch (svc_imm) {
        case 0x80:
            if (static_cast<uint32_t>(jit_ptr->GetRegister(16)) == 0x80000000u)
                handle_platform_syscall();
            else if (static_cast<int32_t>(jit_ptr->GetRegister(16)) < 0)
                handle_mach_trap();
            else
                handle_unix_syscall(true);
            break;
        case 0x81:
            handle_unix_syscall(false);
            break;
        case 0x82:
            jit_ptr->SetRegister(0, handle_kqueue_call());
            break;
        case 0x83:
            jit_ptr->SetRegister(0, dserver_rpc_fork_wait_for_child());
            break;
        case 0x84:
            handle_libm_call();
            break;
#ifdef MLDR_ARM64_X11
        case 0x85:
            handle_x11_display_call();
            break;
        case 0x86:
            handle_egl_call();
            break;
        case 0x88:
            handle_font_call();
            break;
        case 0x89:
            jit_ptr->SetRegister(0, decode_tiff());
            break;
        case 0x8a:
            handle_gl_call();
            break;
#endif
        case 0x87:
            if (jit_ptr->GetRegister(0))
                address_space_.dyld_lock.lock();
            else
                address_space_.dyld_lock.unlock();
            break;
        default:
            fprintf(stderr, "arm64 JIT: unknown SVC immediate #%u\n", svc_imm);
            jit_ptr->SetRegister(0, (uint64_t)-1);
            break;
        }
    }

    void ExceptionRaised(VAddr pc, Dynarmic::A64::Exception exception) override {
        fprintf(stderr, "arm64 JIT: exception %d at PC 0x%lx\n",
                static_cast<int>(exception), (unsigned long)pc);
        dump_guest_stack();
        halt_reason_ = Dynarmic::HaltReason::UserDefined2;
        jit_ptr->HaltExecution(halt_reason_);
    }

    void AddTicks(std::uint64_t ticks) override {
        if (ticks > ticks_left_) { ticks_left_ = 0; return; }
        ticks_left_ -= ticks;
    }
    std::uint64_t GetTicksRemaining() override { return ticks_left_; }
    std::uint64_t GetCNTPCT() override {
        timespec now{};
        clock_gettime(CLOCK_MONOTONIC, &now);
        return uint64_t{1000000000} * now.tv_sec + now.tv_nsec;
    }

    // ----- Host-side helpers --------------------------------------------------

    void sample_guest() {
        fprintf(stderr, "arm64 JIT: sample PC 0x%lx\n",
                static_cast<unsigned long>(jit_ptr->GetPC()));
        dump_guest_stack();
    }

    void set_entry(uint64_t pc, uint64_t sp) { entry_pc_ = pc; entry_sp_ = sp; }
    uint64_t entry_pc() const { return entry_pc_; }
    uint64_t entry_sp() const { return entry_sp_; }
    void set_ticks_left(uint64_t n) { ticks_left_ = n; }
    Dynarmic::HaltReason halt_reason() const { return halt_reason_; }
    void clear_halt() { halt_reason_ = static_cast<Dynarmic::HaltReason>(0); }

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
                if (replacing)
                    remove_mapping(address, page_round(request.length));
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
                if (result == 0)
                    remove_mapping(request.address, length);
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
    // Each guest thread owns its callbacks. Mapping removals invalidate all thread caches.
    struct CachedPage {
        uint64_t address = 0;
        uint8_t* host = nullptr;
    };
    mutable std::array<CachedPage, 256> cached_pages_{};
    mutable uint64_t cache_generation_ = 0;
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

    void handle_x11_display_call() {
        static void* library = dlopen("libX11.so.6", RTLD_NOW | RTLD_LOCAL);
        static void* randr = dlopen("libXrandr.so.2", RTLD_NOW | RTLD_LOCAL);
        const auto reg = [&](unsigned index) { return jit_ptr->GetRegister(index); };
        const uint64_t argument = reg(0);
        Display* display = nullptr;
        {
            std::lock_guard<std::mutex> lock(address_space_.mutex);
            if (address_space_.x11_displays.count(argument))
                display = reinterpret_cast<Display*>(argument);
        }
        switch (jit_ptr->GetRegister(16)) {
        case 0: {
            static auto open_display = library
                ? reinterpret_cast<decltype(&XOpenDisplay)>(dlsym(library, "XOpenDisplay")) : nullptr;
            auto* name = reinterpret_cast<const char*>(host_pointer(argument));
            Display* display = open_display && (!argument || name) ? open_display(name) : nullptr;
            if (display) {
                add_mapping(reinterpret_cast<uintptr_t>(display), sizeof(*display),
                            reinterpret_cast<uint8_t*>(display));
                const auto screens = reinterpret_cast<uintptr_t>(display->screens);
                const auto screen_bytes = sizeof(Screen) * display->nscreens;
                add_mapping(screens, screen_bytes, reinterpret_cast<uint8_t*>(screens));
                std::lock_guard<std::mutex> lock(address_space_.mutex);
                address_space_.x11_displays.emplace(reinterpret_cast<uintptr_t>(display),
                                                    std::make_pair(screens, screen_bytes));
            }
            jit_ptr->SetRegister(0, reinterpret_cast<uintptr_t>(display));
            break;
        }
        case 1: {
            static auto close_display = library
                ? reinterpret_cast<decltype(&XCloseDisplay)>(dlsym(library, "XCloseDisplay")) : nullptr;
            std::pair<uint64_t, size_t> screens;
            {
                std::lock_guard<std::mutex> lock(address_space_.mutex);
                auto entry = address_space_.x11_displays.find(argument);
                if (entry == address_space_.x11_displays.end() || !close_display) {
                    jit_ptr->SetRegister(0, 0);
                    break;
                }
                screens = entry->second;
                address_space_.x11_displays.erase(entry);
            }
            remove_mapping(screens.first, screens.second);
            remove_mapping(argument, sizeof(Display));
            jit_ptr->SetRegister(0, close_display(reinterpret_cast<Display*>(argument)));
            break;
        }
        case 2: {
            static auto set_error_handler = library
                ? reinterpret_cast<decltype(&XSetErrorHandler)>(dlsym(library, "XSetErrorHandler")) : nullptr;
            if (set_error_handler) {
                set_error_handler([](Display*, XErrorEvent* event) {
                    fprintf(stderr, "X11 error %u for request %u:%u\n",
                            event->error_code, event->request_code, event->minor_code);
                    return 0;
                });
            }
            break;
        }
        case 3: {
            static auto set_repeat = library ? reinterpret_cast<decltype(&XkbSetDetectableAutoRepeat)>(
                dlsym(library, "XkbSetDetectableAutoRepeat")) : nullptr;
            const auto output = jit_ptr->GetRegister(2);
            auto* supported = reinterpret_cast<Bool*>(guest_buffer(output, sizeof(Bool)));
            Bool result = False;
            if (set_repeat && (!output || supported)) {
                std::lock_guard<std::mutex> lock(address_space_.mutex);
                if (address_space_.x11_displays.count(argument)) {
                    result = set_repeat(reinterpret_cast<Display*>(argument),
                                        static_cast<Bool>(jit_ptr->GetRegister(1)), supported);
                }
            }
            jit_ptr->SetRegister(0, result);
            break;
        }
        case 4: {
            static auto version = library ? reinterpret_cast<decltype(&XkbLibraryVersion)>(
                dlsym(library, "XkbLibraryVersion")) : nullptr;
            auto* major = reinterpret_cast<int*>(guest_buffer(argument, sizeof(int)));
            auto* minor = reinterpret_cast<int*>(guest_buffer(jit_ptr->GetRegister(1), sizeof(int)));
            jit_ptr->SetRegister(0, version && major && minor && version(major, minor));
            break;
        }
        case 5: {
            static auto query = library ? reinterpret_cast<decltype(&XkbQueryExtension)>(
                dlsym(library, "XkbQueryExtension")) : nullptr;
            int* outputs[5] = {};
            bool valid = query != nullptr;
            for (unsigned index = 0; index < 5; ++index) {
                const auto address = jit_ptr->GetRegister(index + 1);
                outputs[index] = reinterpret_cast<int*>(guest_buffer(address, sizeof(int)));
                valid &= !address || outputs[index];
            }
            Bool result = False;
            if (valid) {
                std::lock_guard<std::mutex> lock(address_space_.mutex);
                if (address_space_.x11_displays.count(argument)) {
                    result = query(reinterpret_cast<Display*>(argument),
                                   outputs[0], outputs[1], outputs[2], outputs[3], outputs[4]);
                }
            }
            jit_ptr->SetRegister(0, result);
            break;
        }
        case 6: {
            static auto set_locale = library ? reinterpret_cast<decltype(&XSetLocaleModifiers)>(
                dlsym(library, "XSetLocaleModifiers")) : nullptr;
            const auto* name = reinterpret_cast<const char*>(host_pointer(argument));
            if (set_locale && name)
                set_locale(name);
            break;
        }
        case 7: {
            static auto open_im = library ? reinterpret_cast<decltype(&XOpenIM)>(
                dlsym(library, "XOpenIM")) : nullptr;
            XIM input = nullptr;
            if (open_im && !(jit_ptr->GetRegister(1) | jit_ptr->GetRegister(2) | jit_ptr->GetRegister(3))) {
                std::lock_guard<std::mutex> lock(address_space_.mutex);
                if (address_space_.x11_displays.count(argument)) {
                    input = open_im(reinterpret_cast<Display*>(argument), nullptr, nullptr, nullptr);
                    if (input)
                        address_space_.x11_input_methods.emplace(reinterpret_cast<uintptr_t>(input), argument);
                }
            }
            jit_ptr->SetRegister(0, reinterpret_cast<uintptr_t>(input));
            break;
        }
        case 8: {
            static auto close_im = library ? reinterpret_cast<decltype(&XCloseIM)>(
                dlsym(library, "XCloseIM")) : nullptr;
            Status result = 0;
            if (close_im) {
                std::lock_guard<std::mutex> lock(address_space_.mutex);
                if (address_space_.x11_input_methods.erase(argument))
                    result = close_im(reinterpret_cast<XIM>(argument));
            }
            jit_ptr->SetRegister(0, result);
            break;
        }
        case 9: {
            static auto query = randr ? reinterpret_cast<decltype(&XRRQueryExtension)>(
                dlsym(randr, "XRRQueryExtension")) : nullptr;
            auto* event = reinterpret_cast<int*>(guest_buffer(jit_ptr->GetRegister(1), sizeof(int)));
            auto* error = reinterpret_cast<int*>(guest_buffer(jit_ptr->GetRegister(2), sizeof(int)));
            Bool result = False;
            if (query && event && error) {
                std::lock_guard<std::mutex> lock(address_space_.mutex);
                if (address_space_.x11_displays.count(argument))
                    result = query(reinterpret_cast<Display*>(argument), event, error);
            }
            jit_ptr->SetRegister(0, result);
            break;
        }
        case 10: {
            static auto select_input = randr ? reinterpret_cast<decltype(&XRRSelectInput)>(
                dlsym(randr, "XRRSelectInput")) : nullptr;
            if (select_input) {
                std::lock_guard<std::mutex> lock(address_space_.mutex);
                if (address_space_.x11_displays.count(argument)) {
                    select_input(reinterpret_cast<Display*>(argument), jit_ptr->GetRegister(1),
                                 static_cast<int>(jit_ptr->GetRegister(2)));
                }
            }
            break;
        }
        case 11: {
            static auto get = randr ? reinterpret_cast<decltype(&XRRGetScreenResources)>(
                dlsym(randr, "XRRGetScreenResources")) : nullptr;
            auto* value = get && display ? get(display, reg(1)) : nullptr;
            if (value) {
                map_x11_result(value);
                map_x11_result(value->outputs, value->noutput);
                map_x11_result(value->crtcs, value->ncrtc);
                map_x11_result(value->modes, value->nmode);
                for (int index = 0; index < value->nmode; ++index)
                    map_x11_result(value->modes[index].name, value->modes[index].nameLength + 1);
            }
            jit_ptr->SetRegister(0, reinterpret_cast<uintptr_t>(value));
            break;
        }
        case 12: {
            static auto release = randr ? reinterpret_cast<decltype(&XRRFreeScreenResources)>(
                dlsym(randr, "XRRFreeScreenResources")) : nullptr;
            auto* value = reinterpret_cast<XRRScreenResources*>(host_pointer(argument));
            if (release && value) {
                for (int index = 0; index < value->nmode; ++index)
                    unmap_x11_result(value->modes[index].name, value->modes[index].nameLength + 1);
                unmap_x11_result(value->outputs, value->noutput);
                unmap_x11_result(value->crtcs, value->ncrtc);
                unmap_x11_result(value->modes, value->nmode);
                unmap_x11_result(value);
                release(value);
            }
            break;
        }
        case 13: {
            static auto get = randr ? reinterpret_cast<decltype(&XRRGetOutputInfo)>(
                dlsym(randr, "XRRGetOutputInfo")) : nullptr;
            auto* resources = reinterpret_cast<XRRScreenResources*>(host_pointer(reg(1)));
            auto* value = get && display && resources ? get(display, resources, reg(2)) : nullptr;
            if (value) {
                map_x11_result(value);
                map_x11_result(value->name, value->nameLen + 1);
                map_x11_result(value->modes, value->nmode);
                map_x11_result(value->crtcs, value->ncrtc);
                map_x11_result(value->clones, value->nclone);
            }
            jit_ptr->SetRegister(0, reinterpret_cast<uintptr_t>(value));
            break;
        }
        case 14: {
            static auto release = randr ? reinterpret_cast<decltype(&XRRFreeOutputInfo)>(
                dlsym(randr, "XRRFreeOutputInfo")) : nullptr;
            auto* value = reinterpret_cast<XRROutputInfo*>(host_pointer(argument));
            if (release && value) {
                unmap_x11_result(value->name, value->nameLen + 1);
                unmap_x11_result(value->modes, value->nmode);
                unmap_x11_result(value->crtcs, value->ncrtc);
                unmap_x11_result(value->clones, value->nclone);
                unmap_x11_result(value);
                release(value);
            }
            break;
        }
        case 15: {
            static auto get = randr ? reinterpret_cast<decltype(&XRRGetCrtcInfo)>(
                dlsym(randr, "XRRGetCrtcInfo")) : nullptr;
            auto* resources = reinterpret_cast<XRRScreenResources*>(host_pointer(reg(1)));
            auto* value = get && display && resources ? get(display, resources, reg(2)) : nullptr;
            if (value) {
                map_x11_result(value);
                map_x11_result(value->outputs, value->noutput);
                map_x11_result(value->possible, value->npossible);
            }
            jit_ptr->SetRegister(0, reinterpret_cast<uintptr_t>(value));
            break;
        }
        case 16: {
            static auto release = randr ? reinterpret_cast<decltype(&XRRFreeCrtcInfo)>(
                dlsym(randr, "XRRFreeCrtcInfo")) : nullptr;
            auto* value = reinterpret_cast<XRRCrtcInfo*>(host_pointer(argument));
            if (release && value) {
                unmap_x11_result(value->outputs, value->noutput);
                unmap_x11_result(value->possible, value->npossible);
                unmap_x11_result(value);
                release(value);
            }
            break;
        }
        case 17: {
            static auto intern = library ? reinterpret_cast<decltype(&XInternAtom)>(
                dlsym(library, "XInternAtom")) : nullptr;
            const auto* name = reinterpret_cast<const char*>(host_pointer(reg(1)));
            jit_ptr->SetRegister(0, intern && display && name ? intern(display, name, reg(2)) : None);
            break;
        }
        case 18: {
            static auto property = randr ? reinterpret_cast<decltype(&XRRGetOutputProperty)>(
                dlsym(randr, "XRRGetOutputProperty")) : nullptr;
            uint64_t stack[5];
            const auto* arguments = guest_buffer(jit_ptr->GetSP(), sizeof(stack));
            int status = BadValue;
            if (property && display && arguments) {
                std::memcpy(stack, arguments, sizeof(stack));
                auto* type = reinterpret_cast<Atom*>(guest_buffer(stack[0], sizeof(Atom)));
                auto* format = reinterpret_cast<int*>(guest_buffer(stack[1], sizeof(int)));
                auto* items = reinterpret_cast<unsigned long*>(guest_buffer(stack[2], sizeof(unsigned long)));
                auto* bytes_after = reinterpret_cast<unsigned long*>(guest_buffer(stack[3], sizeof(unsigned long)));
                auto* output = reinterpret_cast<unsigned char**>(guest_buffer(stack[4], sizeof(unsigned char*)));
                if (type && format && items && bytes_after && output) {
                    status = property(display, reg(1), reg(2), reg(3), reg(4), reg(5), reg(6),
                                      reg(7), type, format, items, bytes_after, output);
                    if (status == Success && *output) {
                        const size_t stride = *format == 32 ? sizeof(long) : *format == 16 ? 2 : 1;
                        const size_t size = *items * stride + 1;
                        map_x11_result(*output, size);
                        std::lock_guard<std::mutex> lock(address_space_.mutex);
                        address_space_.x11_free_buffers.emplace(reinterpret_cast<uintptr_t>(*output), size);
                    }
                }
            }
            jit_ptr->SetRegister(0, status);
            break;
        }
        case 19: {
            static auto release = library ? reinterpret_cast<decltype(&XFree)>(dlsym(library, "XFree")) : nullptr;
            size_t bytes = 0;
            {
                std::lock_guard<std::mutex> lock(address_space_.mutex);
                const auto entry = address_space_.x11_free_buffers.find(argument);
                if (entry != address_space_.x11_free_buffers.end()) {
                    bytes = entry->second;
                    address_space_.x11_free_buffers.erase(entry);
                }
            }
            if (bytes && release) {
                remove_mapping(argument, bytes);
                jit_ptr->SetRegister(0, release(reinterpret_cast<void*>(argument)));
            } else {
                jit_ptr->SetRegister(0, 0);
            }
            break;
        }
#define X11_SYMBOL(symbol) \
        static const auto function = library ? reinterpret_cast<decltype(&symbol)>(dlsym(library, #symbol)) : nullptr
        case 20: {
            static void* gl = dlopen("libGL.so.1", RTLD_NOW | RTLD_LOCAL);
            static const auto choose = gl ? reinterpret_cast<decltype(&glXChooseVisual)>(
                dlsym(gl, "glXChooseVisual")) : nullptr;
            std::vector<int> attributes;
            for (unsigned index = 0; index < 128; ++index) {
                const auto* entry = guest_buffer(reg(2) + index * sizeof(int), sizeof(int));
                if (!entry)
                    break;
                int value;
                std::memcpy(&value, entry, sizeof(value));
                attributes.push_back(value);
                if (value == None)
                    break;
            }
            auto* visual = choose && display && !attributes.empty() && attributes.back() == None
                ? choose(display, reg(1), attributes.data()) : nullptr;
            if (visual) {
                map_x11_result(visual);
                std::lock_guard<std::mutex> lock(address_space_.mutex);
                address_space_.x11_free_buffers.emplace(reinterpret_cast<uintptr_t>(visual), sizeof(*visual));
            }
            jit_ptr->SetRegister(0, reinterpret_cast<uintptr_t>(visual));
            break;
        }
        case 21: {
            X11_SYMBOL(XCreateColormap);
            auto* visual = reinterpret_cast<Visual*>(reg(2));
            jit_ptr->SetRegister(0, function && display ? function(display, reg(1), visual, reg(3)) : None);
            break;
        }
        case 22: {
            X11_SYMBOL(XCreateWindow);
            uint64_t stack[4];
            const auto* args = guest_buffer(jit_ptr->GetSP(), sizeof(stack));
            Window result = None;
            if (function && display && args) {
                std::memcpy(stack, args, sizeof(stack));
                auto* attrs = reinterpret_cast<XSetWindowAttributes*>(guest_buffer(stack[3], sizeof(XSetWindowAttributes)));
                if (attrs || !stack[2]) {
                    result = function(display, reg(1), reg(2), reg(3), reg(4), reg(5), reg(6), reg(7),
                                      stack[0], reinterpret_cast<Visual*>(stack[1]), stack[2], attrs);
                }
            }
            jit_ptr->SetRegister(0, result);
            break;
        }
        case 23: {
            X11_SYMBOL(XSelectInput);
            jit_ptr->SetRegister(0, function && display ? function(display, reg(1), reg(2)) : 0);
            break;
        }
        case 24: {
            X11_SYMBOL(XSetWMProtocols);
            const auto count = static_cast<int32_t>(reg(3));
            auto* atoms = count > 0 ? reinterpret_cast<Atom*>(guest_buffer(reg(2), count * sizeof(Atom))) : nullptr;
            jit_ptr->SetRegister(0, function && display && atoms ? function(display, reg(1), atoms, count) : 0);
            break;
        }
        case 25: {
            X11_SYMBOL(XSetClassHint);
            const auto* guest = guest_buffer(reg(2), sizeof(XClassHint));
            int result = 0;
            if (function && display && guest) {
                XClassHint hint;
                std::memcpy(&hint, guest, sizeof(hint));
                hint.res_name = reinterpret_cast<char*>(host_pointer(reinterpret_cast<uintptr_t>(hint.res_name)));
                hint.res_class = reinterpret_cast<char*>(host_pointer(reinterpret_cast<uintptr_t>(hint.res_class)));
                result = function(display, reg(1), &hint);
            }
            jit_ptr->SetRegister(0, result);
            break;
        }
        case 26: {
            X11_SYMBOL(XSetWindowBackgroundPixmap);
            jit_ptr->SetRegister(0, function && display ? function(display, reg(1), reg(2)) : 0);
            break;
        }
        case 27: {
            X11_SYMBOL(XChangeProperty);
            const auto format = static_cast<int32_t>(reg(4));
            const auto count = static_cast<int32_t>(reg(7));
            const size_t item_size = format == 32 ? sizeof(long) : format == 16 ? 2 : format == 8 ? 1 : 0;
            const auto* data = count > 0 && item_size ? guest_buffer(reg(6), count * item_size) : nullptr;
            jit_ptr->SetRegister(0, function && display && item_size && (data || count == 0)
                ? function(display, reg(1), reg(2), reg(3), format, reg(5), data, count) : 0);
            break;
        }
        case 28: {
            X11_SYMBOL(XSetTransientForHint);
            jit_ptr->SetRegister(0, function && display ? function(display, reg(1), reg(2)) : 0);
            break;
        }
        case 29: {
            X11_SYMBOL(XAllocSizeHints);
            auto* hints = function ? function() : nullptr;
            if (hints) {
                map_x11_result(hints);
                std::lock_guard<std::mutex> lock(address_space_.mutex);
                address_space_.x11_free_buffers.emplace(reinterpret_cast<uintptr_t>(hints), sizeof(*hints));
            }
            jit_ptr->SetRegister(0, reinterpret_cast<uintptr_t>(hints));
            break;
        }
        case 30: {
            X11_SYMBOL(XSetWMSizeHints);
            auto* hints = reinterpret_cast<XSizeHints*>(guest_buffer(reg(2), sizeof(XSizeHints)));
            if (function && display && hints)
                function(display, reg(1), hints, reg(3));
            break;
        }
        case 31: {
            X11_SYMBOL(XMapWindow);
            jit_ptr->SetRegister(0, function && display ? function(display, reg(1)) : 0);
            break;
        }
        case 32: {
            X11_SYMBOL(XDestroyWindow);
            jit_ptr->SetRegister(0, function && display ? function(display, reg(1)) : 0);
            break;
        }
        case 33: {
            X11_SYMBOL(XFlush);
            jit_ptr->SetRegister(0, function && display ? function(display) : 0);
            break;
        }
        case 34: {
            X11_SYMBOL(XCreateIC);
            // The backend supplies input style, client window, and focus window.
            uint64_t stack[7];
            const auto* args = guest_buffer(jit_ptr->GetSP(), sizeof(stack));
            XIC context = nullptr;
            if (function && args) {
                std::memcpy(stack, args, sizeof(stack));
                std::lock_guard<std::mutex> lock(address_space_.mutex);
                if (address_space_.x11_input_methods.count(argument) && !stack[6]) {
                    context = function(reinterpret_cast<XIM>(argument),
                        XNInputStyle, stack[1], XNClientWindow, stack[3], XNFocusWindow, stack[5], nullptr);
                    if (context)
                        address_space_.x11_input_contexts.emplace(reinterpret_cast<uintptr_t>(context), argument);
                }
            }
            jit_ptr->SetRegister(0, reinterpret_cast<uintptr_t>(context));
            break;
        }
        case 35: {
            X11_SYMBOL(XDestroyIC);
            if (function) {
                std::lock_guard<std::mutex> lock(address_space_.mutex);
                if (address_space_.x11_input_contexts.erase(argument))
                    function(reinterpret_cast<XIC>(argument));
            }
            break;
        }
        case 36: {
            static void* cursor_library = dlopen("libXcursor.so.1", RTLD_NOW | RTLD_LOCAL);
            static const auto load = cursor_library ? reinterpret_cast<decltype(&XcursorLibraryLoadCursor)>(
                dlsym(cursor_library, "XcursorLibraryLoadCursor")) : nullptr;
            const auto* name = reinterpret_cast<const char*>(host_pointer(reg(1)));
            jit_ptr->SetRegister(0, load && display && name ? load(display, name) : None);
            break;
        }
        case 37: {
            X11_SYMBOL(XCreateBitmapFromData);
            const auto width = static_cast<uint32_t>(reg(3));
            const auto height = static_cast<uint32_t>(reg(4));
            const size_t bytes = ((static_cast<size_t>(width) + 7) / 8) * height;
            const auto* data = reinterpret_cast<const char*>(guest_buffer(reg(2), bytes));
            jit_ptr->SetRegister(0, function && display && data
                ? function(display, reg(1), data, width, height) : None);
            break;
        }
        case 38: {
            X11_SYMBOL(XCreatePixmapCursor);
            auto* foreground = reinterpret_cast<XColor*>(guest_buffer(reg(3), sizeof(XColor)));
            auto* background = reinterpret_cast<XColor*>(guest_buffer(reg(4), sizeof(XColor)));
            jit_ptr->SetRegister(0, function && display && foreground && background
                ? function(display, reg(1), reg(2), foreground, background, reg(5), reg(6)) : None);
            break;
        }
        case 39: {
            X11_SYMBOL(XFreeCursor);
            jit_ptr->SetRegister(0, function && display ? function(display, reg(1)) : 0);
            break;
        }
        case 40: {
            X11_SYMBOL(XDefineCursor);
            jit_ptr->SetRegister(0, function && display ? function(display, reg(1), reg(2)) : 0);
            break;
        }
        case 41: {
            X11_SYMBOL(XStoreName);
            const auto* name = reinterpret_cast<const char*>(host_pointer(reg(2)));
            jit_ptr->SetRegister(0, function && display && name ? function(display, reg(1), name) : 0);
            break;
        }
        case 42: {
            X11_SYMBOL(XMoveResizeWindow);
            jit_ptr->SetRegister(0, function && display
                ? function(display, reg(1), reg(2), reg(3), reg(4), reg(5)) : 0);
            break;
        }
        case 43: {
            X11_SYMBOL(XPending);
            jit_ptr->SetRegister(0, function && display ? function(display) : 0);
            break;
        }
        case 44: {
            X11_SYMBOL(XNextEvent);
            auto* event = reinterpret_cast<XEvent*>(guest_buffer(reg(1), sizeof(XEvent)));
            const int result = function && display && event ? function(display, event) : 0;
            if (getenv("DARLING_ARM64_SAMPLE") && event &&
                (event->type == ButtonPress || event->type == ButtonRelease ||
                 event->type == KeyPress || event->type == KeyRelease)) {
                fprintf(stderr, "arm64 JIT: X11 input type=%d window=%#lx\n",
                        event->type, event->xany.window);
            }
            jit_ptr->SetRegister(0, result);
            break;
        }
        case 45: {
            X11_SYMBOL(XFilterEvent);
            auto* event = reinterpret_cast<XEvent*>(guest_buffer(argument, sizeof(XEvent)));
            jit_ptr->SetRegister(0, function && event ? function(event, reg(1)) : False);
            break;
        }
        case 46: {
            X11_SYMBOL(XSync);
            jit_ptr->SetRegister(0, function && display ? function(display, reg(1)) : 0);
            break;
        }
        case 47: {
            X11_SYMBOL(XGetWindowProperty);
            uint64_t stack[4];
            const auto* arguments = guest_buffer(jit_ptr->GetSP(), sizeof(stack));
            int status = BadValue;
            if (function && display && arguments) {
                std::memcpy(stack, arguments, sizeof(stack));
                auto* type = reinterpret_cast<Atom*>(guest_buffer(reg(7), sizeof(Atom)));
                auto* format = reinterpret_cast<int*>(guest_buffer(stack[0], sizeof(int)));
                auto* items = reinterpret_cast<unsigned long*>(guest_buffer(stack[1], sizeof(unsigned long)));
                auto* bytes_after = reinterpret_cast<unsigned long*>(guest_buffer(stack[2], sizeof(unsigned long)));
                auto* output = reinterpret_cast<unsigned char**>(guest_buffer(stack[3], sizeof(unsigned char*)));
                if (type && format && items && bytes_after && output) {
                    status = function(display, reg(1), reg(2), reg(3), reg(4), reg(5), reg(6),
                                      type, format, items, bytes_after, output);
                    if (status == Success && *output) {
                        const size_t stride = *format == 32 ? sizeof(long) : *format == 16 ? 2 : 1;
                        const size_t size = *items * stride + 1;
                        map_x11_result(*output, size);
                        std::lock_guard<std::mutex> lock(address_space_.mutex);
                        address_space_.x11_free_buffers.emplace(reinterpret_cast<uintptr_t>(*output), size);
                    }
                }
            }
            jit_ptr->SetRegister(0, status);
            break;
        }
        case 48: {
            X11_SYMBOL(XRaiseWindow);
            jit_ptr->SetRegister(0, function && display ? function(display, reg(1)) : 0);
            break;
        }
        case 49: {
            X11_SYMBOL(XLowerWindow);
            jit_ptr->SetRegister(0, function && display ? function(display, reg(1)) : 0);
            break;
        }
        case 50: {
            X11_SYMBOL(XUnmapWindow);
            jit_ptr->SetRegister(0, function && display ? function(display, reg(1)) : 0);
            break;
        }
        case 51: {
            X11_SYMBOL(XIconifyWindow);
            jit_ptr->SetRegister(0, function && display ? function(display, reg(1), reg(2)) : 0);
            break;
        }
        case 52: {
            X11_SYMBOL(XRestackWindows);
            const auto count = static_cast<int32_t>(reg(2));
            auto* windows = count > 0 ? reinterpret_cast<Window*>(guest_buffer(reg(1), count * sizeof(Window))) : nullptr;
            jit_ptr->SetRegister(0, function && display && windows ? function(display, windows, count) : 0);
            break;
        }
        case 53: {
            X11_SYMBOL(XCreateSimpleWindow);
            uint64_t background;
            const auto* source = guest_buffer(jit_ptr->GetSP(), sizeof(background));
            Window result = None;
            if (function && display && source) {
                std::memcpy(&background, source, sizeof(background));
                result = function(display, reg(1), reg(2), reg(3), reg(4), reg(5), reg(6), reg(7), background);
            }
            jit_ptr->SetRegister(0, result);
            break;
        }
        case 54: {
            X11_SYMBOL(XSendEvent);
            auto* event = reinterpret_cast<XEvent*>(guest_buffer(reg(4), sizeof(XEvent)));
            jit_ptr->SetRegister(0, function && display && event
                ? function(display, reg(1), reg(2), reg(3), event) : 0);
            break;
        }
        case 55: {
            X11_SYMBOL(XSetInputFocus);
            jit_ptr->SetRegister(0, function && display ? function(display, reg(1), reg(2), reg(3)) : 0);
            break;
        }
        case 56: {
            X11_SYMBOL(XGetInputFocus);
            auto* focus = reinterpret_cast<Window*>(guest_buffer(reg(1), sizeof(Window)));
            auto* revert = reinterpret_cast<int*>(guest_buffer(reg(2), sizeof(int)));
            jit_ptr->SetRegister(0, function && display && focus && revert ? function(display, focus, revert) : 0);
            break;
        }
        case 57: {
            X11_SYMBOL(XFreeColormap);
            jit_ptr->SetRegister(0, function && display ? function(display, reg(1)) : 0);
            break;
        }
        case 58: {
            X11_SYMBOL(XFreePixmap);
            jit_ptr->SetRegister(0, function && display ? function(display, reg(1)) : 0);
            break;
        }
        case 59: {
            X11_SYMBOL(XGetGeometry);
            uint64_t depth;
            const auto* argument = guest_buffer(jit_ptr->GetSP(), sizeof(depth));
            Status status = 0;
            if (function && display && argument) {
                std::memcpy(&depth, argument, sizeof(depth));
                auto* root = reinterpret_cast<Window*>(guest_buffer(reg(2), sizeof(Window)));
                auto* x = reinterpret_cast<int*>(guest_buffer(reg(3), sizeof(int)));
                auto* y = reinterpret_cast<int*>(guest_buffer(reg(4), sizeof(int)));
                auto* width = reinterpret_cast<unsigned*>(guest_buffer(reg(5), sizeof(unsigned)));
                auto* height = reinterpret_cast<unsigned*>(guest_buffer(reg(6), sizeof(unsigned)));
                auto* border = reinterpret_cast<unsigned*>(guest_buffer(reg(7), sizeof(unsigned)));
                auto* actualDepth = reinterpret_cast<unsigned*>(guest_buffer(depth, sizeof(unsigned)));
                if (root && x && y && width && height && border && actualDepth)
                    status = function(display, reg(1), root, x, y, width, height, border, actualDepth);
            }
            jit_ptr->SetRegister(0, status);
            break;
        }
        case 60: {
            X11_SYMBOL(XQueryTree);
            auto* root = reinterpret_cast<Window*>(guest_buffer(reg(2), sizeof(Window)));
            auto* parent = reinterpret_cast<Window*>(guest_buffer(reg(3), sizeof(Window)));
            auto* children = reinterpret_cast<Window**>(guest_buffer(reg(4), sizeof(Window*)));
            auto* count = reinterpret_cast<unsigned*>(guest_buffer(reg(5), sizeof(unsigned)));
            Status status = 0;
            if (function && display && root && parent && children && count) {
                status = function(display, reg(1), root, parent, children, count);
                if (status && *children) {
                    const size_t size = *count * sizeof(Window);
                    map_x11_result(*children, *count);
                    std::lock_guard<std::mutex> lock(address_space_.mutex);
                    address_space_.x11_free_buffers.emplace(reinterpret_cast<uintptr_t>(*children), size);
                }
            }
            jit_ptr->SetRegister(0, status);
            break;
        }
        case 61:
        case 62: {
            using SetFocus = decltype(&XSetICFocus);
            static auto focus = library ? reinterpret_cast<SetFocus>(dlsym(library, "XSetICFocus")) : nullptr;
            static auto unfocus = library ? reinterpret_cast<SetFocus>(dlsym(library, "XUnsetICFocus")) : nullptr;
            const auto function = reg(16) == 61 ? focus : unfocus;
            std::lock_guard<std::mutex> lock(address_space_.mutex);
            if (function && address_space_.x11_input_contexts.count(argument))
                function(reinterpret_cast<XIC>(argument));
            break;
        }
        case 63: {
            X11_SYMBOL(XQueryPointer);
            uint64_t mask_address;
            const auto* stack = guest_buffer(jit_ptr->GetSP(), sizeof(mask_address));
            Bool result = False;
            if (function && display && stack) {
                std::memcpy(&mask_address, stack, sizeof(mask_address));
                auto* root = reinterpret_cast<Window*>(guest_buffer(reg(2), sizeof(Window)));
                auto* child = reinterpret_cast<Window*>(guest_buffer(reg(3), sizeof(Window)));
                auto* root_x = reinterpret_cast<int*>(guest_buffer(reg(4), sizeof(int)));
                auto* root_y = reinterpret_cast<int*>(guest_buffer(reg(5), sizeof(int)));
                auto* window_x = reinterpret_cast<int*>(guest_buffer(reg(6), sizeof(int)));
                auto* window_y = reinterpret_cast<int*>(guest_buffer(reg(7), sizeof(int)));
                auto* mask = reinterpret_cast<unsigned*>(guest_buffer(mask_address, sizeof(unsigned)));
                if (root && child && root_x && root_y && window_x && window_y && mask)
                    result = function(display, reg(1), root, child, root_x, root_y, window_x, window_y, mask);
            }
            jit_ptr->SetRegister(0, result);
            break;
        }
        case 64: {
            X11_SYMBOL(XLookupString);
            auto* event = reinterpret_cast<XKeyEvent*>(guest_buffer(argument, sizeof(XKeyEvent)));
            const auto count = static_cast<int32_t>(reg(2));
            auto* buffer = count > 0 ? reinterpret_cast<char*>(guest_buffer(reg(1), count)) : nullptr;
            auto* symbol = reinterpret_cast<KeySym*>(guest_buffer(reg(3), sizeof(KeySym)));
            auto* compose = reinterpret_cast<XComposeStatus*>(guest_buffer(reg(4), sizeof(XComposeStatus)));
            jit_ptr->SetRegister(0, function && event && buffer && (!reg(3) || symbol) && (!reg(4) || compose)
                ? function(event, buffer, count, symbol, compose) : 0);
            break;
        }
        case 65: {
            X11_SYMBOL(Xutf8LookupString);
            auto* event = reinterpret_cast<XKeyPressedEvent*>(guest_buffer(reg(1), sizeof(XKeyPressedEvent)));
            const auto count = static_cast<int32_t>(reg(3));
            auto* buffer = count > 0 ? reinterpret_cast<char*>(guest_buffer(reg(2), count)) : nullptr;
            auto* symbol = reinterpret_cast<KeySym*>(guest_buffer(reg(4), sizeof(KeySym)));
            auto* status = reinterpret_cast<Status*>(guest_buffer(reg(5), sizeof(Status)));
            Status actualStatus;
            int result = 0;
            if (function && event && buffer && (!reg(4) || symbol) && (!reg(5) || status)) {
                std::lock_guard<std::mutex> lock(address_space_.mutex);
                if (address_space_.x11_input_contexts.count(argument))
                    result = function(reinterpret_cast<XIC>(argument), event, buffer, count, symbol,
                                      status ? status : &actualStatus);
            }
            jit_ptr->SetRegister(0, result);
            break;
        }
        case 66: {
            X11_SYMBOL(XkbKeycodeToKeysym);
            jit_ptr->SetRegister(0, function && display ? function(display, reg(1), reg(2), reg(3)) : NoSymbol);
            break;
        }
        case 67: {
            X11_SYMBOL(XkbGetState);
            auto* state = reinterpret_cast<XkbStateRec*>(guest_buffer(reg(2), sizeof(XkbStateRec)));
            jit_ptr->SetRegister(0, function && display && state
                ? function(display, reg(1), state) : BadValue);
            break;
        }
#undef X11_SYMBOL
        default:
            jit_ptr->SetRegister(0, 0);
            break;
        }
    }

    void handle_egl_call() {
        static void* library = dlopen("libEGL.so.1", RTLD_NOW | RTLD_LOCAL);
        uint64_t result = 0;
        const auto display = reinterpret_cast<EGLDisplay>(jit_ptr->GetRegister(0));
        switch (jit_ptr->GetRegister(16)) {
        case 0: {
            static auto get_display = library
                ? reinterpret_cast<decltype(&eglGetDisplay)>(dlsym(library, "eglGetDisplay")) : nullptr;
            if (get_display)
                result = reinterpret_cast<uintptr_t>(get_display(
                    reinterpret_cast<EGLNativeDisplayType>(jit_ptr->GetRegister(0))));
            break;
        }
        case 1: {
            static auto initialize = library
                ? reinterpret_cast<decltype(&eglInitialize)>(dlsym(library, "eglInitialize")) : nullptr;
            if (initialize) {
                const auto major = jit_ptr->GetRegister(1);
                const auto minor = jit_ptr->GetRegister(2);
                auto* host_major = reinterpret_cast<EGLint*>(guest_buffer(major, sizeof(EGLint)));
                auto* host_minor = reinterpret_cast<EGLint*>(guest_buffer(minor, sizeof(EGLint)));
                if ((!major || host_major) && (!minor || host_minor))
                    result = initialize(display, host_major, host_minor);
            }
            break;
        }
        case 2: {
            static auto choose_config = library
                ? reinterpret_cast<decltype(&eglChooseConfig)>(dlsym(library, "eglChooseConfig")) : nullptr;
            const auto attributes = jit_ptr->GetRegister(1);
            const auto count = static_cast<EGLint>(jit_ptr->GetRegister(3));
            auto* configs = count > 0 ? reinterpret_cast<EGLConfig*>(
                guest_buffer(jit_ptr->GetRegister(2), static_cast<size_t>(count) * sizeof(EGLConfig))) : nullptr;
            auto* matched = reinterpret_cast<EGLint*>(guest_buffer(jit_ptr->GetRegister(4), sizeof(EGLint)));
            std::vector<EGLint> list;
            if (attributes) {
                for (size_t offset = 0; offset < 256; ++offset) {
                    const auto* entry = guest_buffer(attributes + offset * sizeof(EGLint), sizeof(EGLint));
                    if (!entry)
                        break;
                    EGLint value;
                    std::memcpy(&value, entry, sizeof(value));
                    list.push_back(value);
                    if (offset % 2 == 0 && value == EGL_NONE)
                        break;
                }
            }
            if (choose_config && matched && count >= 0 && (!count || configs) &&
                (!attributes || (list.size() % 2 && list.back() == EGL_NONE))) {
                result = choose_config(display, attributes ? list.data() : nullptr, configs, count, matched);
            }
            break;
        }
        case 3: {
            static auto bind_api = library
                ? reinterpret_cast<decltype(&eglBindAPI)>(dlsym(library, "eglBindAPI")) : nullptr;
            if (bind_api)
                result = bind_api(static_cast<EGLenum>(jit_ptr->GetRegister(0)));
            break;
        }
        case 4: {
            static auto create = library ? reinterpret_cast<decltype(&eglCreateWindowSurface)>(
                dlsym(library, "eglCreateWindowSurface")) : nullptr;
            if (create && !jit_ptr->GetRegister(3)) {
                result = reinterpret_cast<uintptr_t>(create(display,
                    reinterpret_cast<EGLConfig>(jit_ptr->GetRegister(1)), jit_ptr->GetRegister(2), nullptr));
            }
            break;
        }
        case 5: {
            static auto destroy = library ? reinterpret_cast<decltype(&eglDestroySurface)>(
                dlsym(library, "eglDestroySurface")) : nullptr;
            if (destroy)
                result = destroy(display, reinterpret_cast<EGLSurface>(jit_ptr->GetRegister(1)));
            break;
        }
        case 6: {
            static auto create = library ? reinterpret_cast<decltype(&eglCreateContext)>(
                dlsym(library, "eglCreateContext")) : nullptr;
            if (create && !jit_ptr->GetRegister(3)) {
                result = reinterpret_cast<uintptr_t>(create(display,
                    reinterpret_cast<EGLConfig>(jit_ptr->GetRegister(1)),
                    reinterpret_cast<EGLContext>(jit_ptr->GetRegister(2)), nullptr));
            }
            break;
        }
        case 7: {
            static auto destroy = library ? reinterpret_cast<decltype(&eglDestroyContext)>(
                dlsym(library, "eglDestroyContext")) : nullptr;
            if (destroy)
                result = destroy(display, reinterpret_cast<EGLContext>(jit_ptr->GetRegister(1)));
            break;
        }
        case 8: {
            static auto make_current = library ? reinterpret_cast<decltype(&eglMakeCurrent)>(
                dlsym(library, "eglMakeCurrent")) : nullptr;
            if (make_current) {
                result = make_current(display, reinterpret_cast<EGLSurface>(jit_ptr->GetRegister(1)),
                    reinterpret_cast<EGLSurface>(jit_ptr->GetRegister(2)),
                    reinterpret_cast<EGLContext>(jit_ptr->GetRegister(3)));
            }
            break;
        }
        case 9: {
            static auto swap = library ? reinterpret_cast<decltype(&eglSwapBuffers)>(
                dlsym(library, "eglSwapBuffers")) : nullptr;
            if (swap)
                result = swap(display, reinterpret_cast<EGLSurface>(jit_ptr->GetRegister(1)));
            break;
        }
        case 10: {
            static auto interval = library ? reinterpret_cast<decltype(&eglSwapInterval)>(
                dlsym(library, "eglSwapInterval")) : nullptr;
            if (interval)
                result = interval(display, static_cast<EGLint>(jit_ptr->GetRegister(1)));
            break;
        }
        }
        jit_ptr->SetRegister(0, result);
    }

    template<class T>
    T* font_output(unsigned reg) const {
        return reinterpret_cast<T*>(guest_buffer(jit_ptr->GetRegister(reg), sizeof(T)));
    }

    void map_font_string(const char* string) {
        if (string)
            add_mapping(reinterpret_cast<uintptr_t>(string), std::strlen(string) + 1,
                        reinterpret_cast<uint8_t*>(const_cast<char*>(string)));
    }

    void map_font_face(FT_Face face) {
        add_mapping(reinterpret_cast<uintptr_t>(face), sizeof(*face), reinterpret_cast<uint8_t*>(face));
        if (face->glyph)
            add_mapping(reinterpret_cast<uintptr_t>(face->glyph), sizeof(*face->glyph),
                        reinterpret_cast<uint8_t*>(face->glyph));
        map_font_string(face->family_name);
        map_font_string(face->style_name);
        if (face->num_charmaps > 0) {
            add_mapping(reinterpret_cast<uintptr_t>(face->charmaps),
                        face->num_charmaps * sizeof(FT_CharMap), reinterpret_cast<uint8_t*>(face->charmaps));
            for (int index = 0; index < face->num_charmaps; ++index) {
                const auto item = face->charmaps[index];
                add_mapping(reinterpret_cast<uintptr_t>(item), sizeof(*item), reinterpret_cast<uint8_t*>(item));
            }
        }
    }

    void forget_font_bitmap(FT_GlyphSlot slot) {
        std::pair<uint64_t, size_t> bitmap;
        {
            std::lock_guard<std::mutex> lock(address_space_.mutex);
            const auto entry = address_space_.font_bitmaps.find(slot);
            if (entry == address_space_.font_bitmaps.end())
                return;
            bitmap = entry->second;
            address_space_.font_bitmaps.erase(entry);
        }
        remove_mapping(bitmap.first, bitmap.second);
    }

    void forget_font_pattern_strings(FcPattern* pattern) {
        std::vector<std::unique_ptr<std::string>> strings;
        {
            std::lock_guard<std::mutex> lock(address_space_.mutex);
            const auto entry = address_space_.font_pattern_strings.find(pattern);
            if (entry == address_space_.font_pattern_strings.end())
                return;
            strings = std::move(entry->second);
            address_space_.font_pattern_strings.erase(entry);
        }
        for (const auto& value : strings)
            remove_mapping(reinterpret_cast<uintptr_t>(value->data()), value->size() + 1);
    }

    void handle_font_call() {
        static void* fontconfig = dlopen("libfontconfig.so.1", RTLD_NOW | RTLD_LOCAL);
        static void* freetype = dlopen("libfreetype.so.6", RTLD_NOW | RTLD_LOCAL);
        const auto reg = [&](unsigned index) { return jit_ptr->GetRegister(index); };
        const auto string = [&](unsigned index) { return reinterpret_cast<const char*>(host_pointer(reg(index))); };
        const auto chars = [&](unsigned index) { return reinterpret_cast<const FcChar8*>(string(index)); };
        const auto operation = reg(16);
        auto* config = reinterpret_cast<FcConfig*>(reg(0));
        auto* pattern = reinterpret_cast<FcPattern*>(reg(0));
        uint64_t result = 0;
#define FONT_SYMBOL(lib, symbol) \
        static const auto function = lib ? reinterpret_cast<decltype(&symbol)>(dlsym(lib, #symbol)) : nullptr
        switch (operation) {
        case 0: {
            FONT_SYMBOL(fontconfig, FcInitLoadConfigAndFonts);
            if (function)
                result = reinterpret_cast<uintptr_t>(function());
            break;
        }
        case 1: {
            FONT_SYMBOL(fontconfig, FcNameParse);
            if (function && chars(0))
                result = reinterpret_cast<uintptr_t>(function(chars(0)));
            break;
        }
        case 2: {
            FONT_SYMBOL(fontconfig, FcConfigSubstitute);
            if (function && reg(1))
                result = function(config, reinterpret_cast<FcPattern*>(reg(1)), static_cast<FcMatchKind>(reg(2)));
            break;
        }
        case 3: {
            FONT_SYMBOL(fontconfig, FcDefaultSubstitute);
            if (function && pattern)
                function(pattern);
            break;
        }
        case 4: {
            FONT_SYMBOL(fontconfig, FcFontMatch);
            auto* match = font_output<FcResult>(2);
            if (function && reg(1) && match)
                result = reinterpret_cast<uintptr_t>(function(config, reinterpret_cast<FcPattern*>(reg(1)), match));
            break;
        }
        case 5: {
            FONT_SYMBOL(fontconfig, FcPatternDestroy);
            if (function && pattern) {
                forget_font_pattern_strings(pattern);
                function(pattern);
            }
            break;
        }
        case 6: {
            FONT_SYMBOL(fontconfig, FcPatternGetString);
            auto* output = font_output<FcChar8*>(3);
            result = FcResultNoMatch;
            if (function && pattern && string(1) && output) {
                FcChar8* value = nullptr;
                result = function(pattern, string(1), reg(2), &value);
                if (result == FcResultMatch) {
                    auto copy = std::make_unique<std::string>(reinterpret_cast<const char*>(value));
                    if (std::strcmp(string(1), FC_FILE) == 0 && !copy->empty() && copy->front() == '/')
                        copy->insert(0, "/Volumes/SystemRoot");
                    *output = reinterpret_cast<FcChar8*>(copy->data());
                    map_font_string(copy->data());
                    std::lock_guard<std::mutex> lock(address_space_.mutex);
                    address_space_.font_pattern_strings[pattern].push_back(std::move(copy));
                }
            }
            break;
        }
        case 7: {
            FONT_SYMBOL(fontconfig, FcPatternGetInteger);
            auto* output = font_output<int>(3);
            result = function && pattern && string(1) && output
                ? function(pattern, string(1), reg(2), output) : FcResultNoMatch;
            break;
        }
        case 8: {
            FONT_SYMBOL(fontconfig, FcPatternCreate);
            if (function)
                result = reinterpret_cast<uintptr_t>(function());
            break;
        }
        case 9: {
            FONT_SYMBOL(fontconfig, FcPatternAddString);
            if (function && pattern && string(1) && chars(2))
                result = function(pattern, string(1), chars(2));
            break;
        }
        case 10: {
            FONT_SYMBOL(fontconfig, FcPatternAddInteger);
            if (function && pattern && string(1))
                result = function(pattern, string(1), reg(2));
            break;
        }
        case 11:
        case 12: {
            using AddFont = decltype(&FcConfigAppFontAddDir);
            static const auto directory = fontconfig ? reinterpret_cast<AddFont>(dlsym(fontconfig, "FcConfigAppFontAddDir")) : nullptr;
            static const auto file = fontconfig ? reinterpret_cast<AddFont>(dlsym(fontconfig, "FcConfigAppFontAddFile")) : nullptr;
            const auto function = operation == 11 ? directory : file;
            if (function && chars(1)) {
                const auto path = guest_path(reg(1));
                if (path)
                    result = function(config, reinterpret_cast<const FcChar8*>(path->c_str()));
            }
            break;
        }
        case 13: {
            FONT_SYMBOL(freetype, FT_Init_FreeType);
            auto* output = font_output<FT_Library>(0);
            result = function && output ? function(output) : 6;
            break;
        }
        case 14: {
            FONT_SYMBOL(freetype, FT_New_Face);
            const auto path = guest_path(reg(1));
            auto* output = font_output<FT_Face>(3);
            result = function && path && output
                ? function(reinterpret_cast<FT_Library>(reg(0)), path->c_str(), reg(2), output) : 6;
            if (result == 0)
                map_font_face(*output);
            break;
        }
        case 15: {
            FONT_SYMBOL(freetype, FT_Select_Charmap);
            auto* face = reinterpret_cast<FT_Face>(reg(0));
            result = function && face ? function(face, static_cast<FT_Encoding>(reg(1))) : 6;
            break;
        }
        case 16: {
            FONT_SYMBOL(freetype, FT_Done_Face);
            auto* face = reinterpret_cast<FT_Face>(reg(0));
            if (!function || !face) {
                result = 6;
                break;
            }
            if (face->glyph) {
                forget_font_bitmap(face->glyph);
                remove_mapping(reinterpret_cast<uintptr_t>(face->glyph), sizeof(*face->glyph));
            }
            for (int index = 0; index < face->num_charmaps; ++index)
                remove_mapping(reinterpret_cast<uintptr_t>(face->charmaps[index]), sizeof(FT_CharMapRec));
            remove_mapping(reinterpret_cast<uintptr_t>(face->charmaps), face->num_charmaps * sizeof(FT_CharMap));
            if (face->family_name)
                remove_mapping(reinterpret_cast<uintptr_t>(face->family_name), std::strlen(face->family_name) + 1);
            if (face->style_name)
                remove_mapping(reinterpret_cast<uintptr_t>(face->style_name), std::strlen(face->style_name) + 1);
            remove_mapping(reg(0), sizeof(*face));
            result = function(face);
            break;
        }
        case 17: {
            FONT_SYMBOL(freetype, FT_Set_Char_Size);
            result = function && reg(0) ? function(reinterpret_cast<FT_Face>(reg(0)), reg(1), reg(2), reg(3), reg(4)) : 6;
            break;
        }
        case 18: {
            FONT_SYMBOL(freetype, FT_Load_Glyph);
            auto* face = reinterpret_cast<FT_Face>(reg(0));
            result = 6;
            if (function && face) {
                forget_font_bitmap(face->glyph);
                result = function(face, reg(1), reg(2));
            }
            break;
        }
        case 19: {
            FONT_SYMBOL(freetype, FT_Get_Char_Index);
            if (function && reg(0))
                result = function(reinterpret_cast<FT_Face>(reg(0)), reg(1));
            break;
        }
        case 20: {
            FONT_SYMBOL(freetype, FT_Get_Name_Index);
            if (function && reg(0) && string(1))
                result = function(reinterpret_cast<FT_Face>(reg(0)), string(1));
            break;
        }
        case 21: {
            FONT_SYMBOL(freetype, FT_Get_Glyph_Name);
            auto* output = guest_buffer(reg(2), reg(3));
            result = function && reg(0) && output
                ? function(reinterpret_cast<FT_Face>(reg(0)), reg(1), output, reg(3)) : 6;
            break;
        }
        case 22: {
            FONT_SYMBOL(freetype, FT_Render_Glyph);
            auto* slot = reinterpret_cast<FT_GlyphSlot>(reg(0));
            result = 6;
            if (function && slot) {
                forget_font_bitmap(slot);
                result = function(slot, static_cast<FT_Render_Mode>(reg(1)));
                const auto& bitmap = slot->bitmap;
                if (result == 0 && bitmap.buffer && bitmap.rows && bitmap.pitch) {
                    const int64_t pitch = bitmap.pitch;
                    auto* base = pitch < 0 ? bitmap.buffer + pitch * (bitmap.rows - 1) : bitmap.buffer;
                    const size_t bytes = (pitch < 0 ? -pitch : pitch) * bitmap.rows;
                    add_mapping(reinterpret_cast<uintptr_t>(base), bytes, base);
                    std::lock_guard<std::mutex> lock(address_space_.mutex);
                    address_space_.font_bitmaps[slot] = {reinterpret_cast<uintptr_t>(base), bytes};
                }
            }
            break;
        }
        case 23: {
            FONT_SYMBOL(freetype, FT_Load_Sfnt_Table);
            auto* length = font_output<FT_ULong>(4);
            auto* output = length ? guest_buffer(reg(3), *length) : nullptr;
            result = function && reg(0) && length && (!reg(3) || output)
                ? function(reinterpret_cast<FT_Face>(reg(0)), reg(1), reg(2), output, length) : 6;
            break;
        }
        case 24: {
            FONT_SYMBOL(freetype, FT_New_Memory_Face);
            auto* output = font_output<FT_Face>(4);
            const auto* data = guest_buffer(reg(1), reg(2));
            result = function && reg(0) && data && output
                ? function(reinterpret_cast<FT_Library>(reg(0)), data, reg(2), reg(3), output) : 6;
            if (result == 0)
                map_font_face(*output);
            break;
        }
        case 25: {
            FONT_SYMBOL(freetype, FT_Set_Pixel_Sizes);
            result = function && reg(0) ? function(reinterpret_cast<FT_Face>(reg(0)), reg(1), reg(2)) : 6;
            break;
        }
        case 26: {
            static const auto create = fontconfig ? reinterpret_cast<decltype(&FcObjectSetCreate)>(
                dlsym(fontconfig, "FcObjectSetCreate")) : nullptr;
            static const auto add = fontconfig ? reinterpret_cast<decltype(&FcObjectSetAdd)>(
                dlsym(fontconfig, "FcObjectSetAdd")) : nullptr;
            static const auto destroy = fontconfig ? reinterpret_cast<decltype(&FcObjectSetDestroy)>(
                dlsym(fontconfig, "FcObjectSetDestroy")) : nullptr;
            if (!create || !add || !destroy)
                break;
            auto* object_set = create();
            if (!object_set)
                break;
            uint64_t argument = reg(0);
            uint64_t next = jit_ptr->GetSP();
            // Darwin ARM64 passes the unnamed arguments starting at SP.
            for (unsigned index = 0; index < 256; ++index) {
                if (!argument) {
                    result = reinterpret_cast<uintptr_t>(object_set);
                    break;
                }
                const auto* property = reinterpret_cast<const char*>(host_pointer(argument));
                const auto* slot = guest_buffer(next, sizeof(argument));
                if (!property || !slot || !add(object_set, property))
                    break;
                std::memcpy(&argument, slot, sizeof(argument));
                next += sizeof(argument);
            }
            if (!result)
                destroy(object_set);
            break;
        }
        case 27: {
            FONT_SYMBOL(fontconfig, FcObjectSetDestroy);
            if (function && reg(0))
                function(reinterpret_cast<FcObjectSet*>(reg(0)));
            break;
        }
        case 28: {
            FONT_SYMBOL(fontconfig, FcFontList);
            if (function && reg(1) && reg(2)) {
                auto* set = function(config, reinterpret_cast<FcPattern*>(reg(1)),
                                     reinterpret_cast<FcObjectSet*>(reg(2)));
                if (set) {
                    result = reinterpret_cast<uintptr_t>(set);
                    add_mapping(result, sizeof(*set), reinterpret_cast<uint8_t*>(set));
                    if (set->nfont > 0) {
                        add_mapping(reinterpret_cast<uintptr_t>(set->fonts), set->nfont * sizeof(FcPattern*),
                                    reinterpret_cast<uint8_t*>(set->fonts));
                    }
                }
            }
            break;
        }
        case 29: {
            FONT_SYMBOL(fontconfig, FcFontSetDestroy);
            auto* set = reinterpret_cast<FcFontSet*>(reg(0));
            if (function && set) {
                for (int index = 0; index < set->nfont; ++index)
                    forget_font_pattern_strings(set->fonts[index]);
                if (set->nfont > 0)
                    remove_mapping(reinterpret_cast<uintptr_t>(set->fonts), set->nfont * sizeof(FcPattern*));
                remove_mapping(reg(0), sizeof(*set));
                function(set);
            }
            break;
        }
        case 30: {
            FONT_SYMBOL(fontconfig, FcNameUnparse);
            if (function && pattern) {
                auto* name = function(pattern);
                map_font_string(reinterpret_cast<const char*>(name));
                result = reinterpret_cast<uintptr_t>(name);
            }
            break;
        }
        case 31: {
            FONT_SYMBOL(fontconfig, FcStrFree);
            auto* value = reinterpret_cast<FcChar8*>(reg(0));
            if (function && value) {
                remove_mapping(reg(0), std::strlen(reinterpret_cast<const char*>(value)) + 1);
                function(value);
            }
            break;
        }
        }
#undef FONT_SYMBOL
        jit_ptr->SetRegister(0, result);
    }

    bool decode_tiff() {
        static void* library = dlopen("libtiff.so.6", RTLD_NOW | RTLD_LOCAL);
        if (!library)
            return false;
        static const auto open = reinterpret_cast<decltype(&TIFFClientOpen)>(dlsym(library, "TIFFClientOpen"));
        static const auto close = reinterpret_cast<decltype(&TIFFClose)>(dlsym(library, "TIFFClose"));
        static const auto set_directory = reinterpret_cast<decltype(&TIFFSetDirectory)>(dlsym(library, "TIFFSetDirectory"));
        static const auto get_field = reinterpret_cast<decltype(&TIFFGetField)>(dlsym(library, "TIFFGetField"));
        static const auto read_image = reinterpret_cast<decltype(&TIFFReadRGBAImageOriented)>(
            dlsym(library, "TIFFReadRGBAImageOriented"));
        if (!open || !close || !set_directory || !get_field || !read_image)
            return false;

        const auto length = jit_ptr->GetRegister(1);
        const auto width = static_cast<uint32_t>(jit_ptr->GetRegister(4));
        const auto height = static_cast<uint32_t>(jit_ptr->GetRegister(5));
        const size_t pixels = static_cast<uint64_t>(width) * height;
        if (!pixels || pixels > std::numeric_limits<size_t>::max() / sizeof(uint32_t))
            return false;
        const auto* input = guest_buffer(jit_ptr->GetRegister(0), length);
        auto* output = reinterpret_cast<uint32_t*>(guest_buffer(jit_ptr->GetRegister(3), pixels * sizeof(uint32_t)));
        if (!input || !output)
            return false;

        struct Memory {
            const uint8_t* bytes;
            uint64_t length;
            uint64_t offset;
        } memory{input, length, 0};
        const auto read = [](thandle_t handle, void* buffer, tmsize_t count) -> tmsize_t {
            auto& data = *static_cast<Memory*>(handle);
            if (count < 0)
                return -1;
            const auto available = std::min<uint64_t>(count, data.length - data.offset);
            std::memcpy(buffer, data.bytes + data.offset, available);
            data.offset += available;
            return available;
        };
        const auto seek = [](thandle_t handle, toff_t offset, int whence) -> toff_t {
            auto& data = *static_cast<Memory*>(handle);
            const auto delta = static_cast<int64_t>(offset);
            const auto base = whence == SEEK_SET ? 0 : whence == SEEK_CUR ? data.offset : data.length;
            if (whence != SEEK_SET && whence != SEEK_CUR && whence != SEEK_END)
                return static_cast<toff_t>(-1);
            const auto position = static_cast<__int128_t>(base) + delta;
            if (position < 0 || position > data.length)
                return static_cast<toff_t>(-1);
            data.offset = static_cast<uint64_t>(position);
            return data.offset;
        };
        TIFF* image = open("Onyx2D", "r", &memory, read,
                           [](thandle_t, void*, tmsize_t) -> tmsize_t { return -1; },
                           seek, [](thandle_t) -> int { return 0; },
                           [](thandle_t handle) -> toff_t { return static_cast<Memory*>(handle)->length; },
                           [](thandle_t, void**, toff_t*) -> int { return 0; },
                           [](thandle_t, void*, toff_t) {});
        if (!image)
            return false;
        uint32_t actual_width = 0;
        uint32_t actual_height = 0;
        const bool decoded = set_directory(image, jit_ptr->GetRegister(2)) &&
            get_field(image, TIFFTAG_IMAGEWIDTH, &actual_width) &&
            get_field(image, TIFFTAG_IMAGELENGTH, &actual_height) &&
            width == actual_width && height == actual_height &&
            read_image(image, width, height, output, ORIENTATION_TOPLEFT, 1);
        close(image);
        return decoded;
    }

    std::optional<std::string> gl_guest_string(uint64_t address) const {
        std::string result;
        constexpr size_t max_string_bytes = 1024 * 1024;
        while (result.size() < max_string_bytes && address) {
            const auto* character = host_pointer(address++);
            if (!character)
                break;
            if (!*character)
                return result;
            result.push_back(static_cast<char>(*character));
        }
        return std::nullopt;
    }

    void handle_gl_call() {
        static void* library = dlopen("libGL.so.1", RTLD_NOW | RTLD_LOCAL);
        const auto reg = [&](unsigned index) { return jit_ptr->GetRegister(index); };
#define GL_SYMBOL(symbol) \
        static const auto function = library ? reinterpret_cast<decltype(&symbol)>(dlsym(library, #symbol)) : nullptr
#define GL_VOID(operation, symbol, arguments) \
        case operation: { \
            GL_SYMBOL(symbol); \
            if (function) \
                function arguments; \
            break; \
        }
        const auto buffer_binding = [&](GLenum parameter) {
            GL_SYMBOL(glGetIntegerv);
            GLint binding = 0;
            if (function)
                function(parameter, &binding);
            return binding;
        };
        switch (reg(16)) {
        GL_VOID(0, glAlphaFunc, (reg(0), read_float_register<float>(0)))
        GL_VOID(1, glBindTexture, (reg(0), reg(1)))
        GL_VOID(2, glBlendFunc, (reg(0), reg(1)))
        GL_VOID(3, glClear, (reg(0)))
        GL_VOID(4, glClearColor, (read_float_register<float>(0), read_float_register<float>(1), read_float_register<float>(2), read_float_register<float>(3)))
        GL_VOID(5, glColor4f, (read_float_register<float>(0), read_float_register<float>(1), read_float_register<float>(2), read_float_register<float>(3)))
        GL_VOID(6, glCopyTexImage2D, (reg(0), reg(1), reg(2), reg(3), reg(4), reg(5), reg(6), reg(7)))
        GL_VOID(7, glDepthFunc, (reg(0)))
        GL_VOID(8, glDisable, (reg(0)))
        GL_VOID(9, glDrawArrays, (reg(0), reg(1), reg(2)))
        GL_VOID(10, glDrawBuffer, (reg(0)))
        GL_VOID(11, glEnable, (reg(0)))
        GL_VOID(12, glEnableClientState, (reg(0)))
        GL_VOID(13, glFlush, ())
        GL_VOID(14, glLoadIdentity, ())
        GL_VOID(15, glMatrixMode, (reg(0)))
        GL_VOID(16, glOrtho, (read_float_register<double>(0), read_float_register<double>(1), read_float_register<double>(2), read_float_register<double>(3), read_float_register<double>(4), read_float_register<double>(5)))
        GL_VOID(17, glPixelStorei, (reg(0), reg(1)))
        GL_VOID(18, glPopMatrix, ())
        GL_VOID(19, glPushMatrix, ())
        GL_VOID(20, glReadBuffer, (reg(0)))
        GL_VOID(21, glRotatef, (read_float_register<float>(0), read_float_register<float>(1), read_float_register<float>(2), read_float_register<float>(3)))
        GL_VOID(22, glScalef, (read_float_register<float>(0), read_float_register<float>(1), read_float_register<float>(2)))
        GL_VOID(23, glShadeModel, (reg(0)))
        GL_VOID(24, glTexEnvf, (reg(0), reg(1), read_float_register<float>(0)))
        GL_VOID(25, glTexParameteri, (reg(0), reg(1), reg(2)))
        GL_VOID(26, glTranslatef, (read_float_register<float>(0), read_float_register<float>(1), read_float_register<float>(2)))
        GL_VOID(27, glViewport, (reg(0), reg(1), reg(2), reg(3)))
        case 28:
        case 29: {
            const auto count = static_cast<GLsizei>(reg(0));
            auto* names = count > 0 ? reinterpret_cast<GLuint*>(guest_buffer(reg(1), count * sizeof(GLuint))) : nullptr;
            if (!names)
                break;
            if (reg(16) == 28) {
                GL_SYMBOL(glGenTextures);
                if (function)
                    function(count, names);
            } else {
                GL_SYMBOL(glDeleteTextures);
                if (function)
                    function(count, names);
            }
            break;
        }
        case 30: {
            GL_SYMBOL(glIsTexture);
            jit_ptr->SetRegister(0, function ? function(reg(0)) : GL_FALSE);
            break;
        }
        case 31: {
            GL_SYMBOL(glGetError);
            jit_ptr->SetRegister(0, function ? function() : GL_INVALID_OPERATION);
            break;
        }
        case 32:
        case 33: {
            auto* pointer = host_pointer(reg(3));
            if (reg(3) && !pointer)
                break;
            if (reg(16) == 32) {
                GL_SYMBOL(glVertexPointer);
                if (function)
                    function(reg(0), reg(1), reg(2), pointer);
            } else {
                GL_SYMBOL(glTexCoordPointer);
                if (function)
                    function(reg(0), reg(1), reg(2), pointer);
            }
            break;
        }
        case 34: {
            GL_SYMBOL(glTexImage2D);
            const auto width = static_cast<GLsizei>(reg(3));
            const auto height = static_cast<GLsizei>(reg(4));
            const auto format = static_cast<GLenum>(reg(6));
            const auto type = static_cast<GLenum>(reg(7));
            uint64_t pixels = 0;
            const auto* source = guest_buffer(jit_ptr->GetSP(), sizeof(pixels));
            if (!function || !source || width < 0 || height < 0)
                break;
            std::memcpy(&pixels, source, sizeof(pixels));
            const uint64_t bytes = static_cast<uint64_t>(width) * height * 4;
            const bool rgba32 = (format == GL_BGRA || format == GL_RGBA) &&
                (type == GL_UNSIGNED_INT_8_8_8_8_REV || type == GL_UNSIGNED_BYTE);
            const auto* data = rgba32 ? guest_buffer(pixels, bytes) : nullptr;
            if (!pixels || data)
                function(reg(0), reg(1), reg(2), width, height, reg(5), format, type, data);
            break;
        }
        GL_VOID(35, glDepthMask, (reg(0)))
        case 36: {
            GL_SYMBOL(glDrawElements);
            const auto count = static_cast<GLsizei>(reg(1));
            const auto type = static_cast<GLenum>(reg(2));
            if (function && buffer_binding(GL_ELEMENT_ARRAY_BUFFER_BINDING)) {
                function(reg(0), count, type, reinterpret_cast<const void*>(reg(3)));
                break;
            }
            const unsigned stride = type == GL_UNSIGNED_BYTE ? 1 :
                type == GL_UNSIGNED_SHORT ? 2 : type == GL_UNSIGNED_INT ? 4 : 0;
            const auto* indices = count > 0 && stride ? guest_buffer(reg(3),
                static_cast<uint64_t>(count) * stride) : nullptr;
            if (function && (indices || count == 0))
                function(reg(0), count, type, indices);
            break;
        }
        GL_VOID(37, glFinish, ())
        case 38: {
            GL_SYMBOL(glGetIntegerv);
            const auto parameter = static_cast<GLenum>(reg(0));
            switch (parameter) {
            case GL_MAX_TEXTURE_SIZE:
            case GL_MAX_RECTANGLE_TEXTURE_SIZE:
            case GL_MAX_TEXTURE_UNITS:
            case GL_MAX_TEXTURE_IMAGE_UNITS:
            case GL_MAX_COMBINED_TEXTURE_IMAGE_UNITS:
            case GL_MAX_VERTEX_ATTRIBS:
            case GL_UNPACK_ALIGNMENT:
            case GL_UNPACK_ROW_LENGTH:
            case GL_ACTIVE_TEXTURE:
            case GL_DRAW_BUFFER:
            case GL_READ_BUFFER: {
                GLint value = 0;
                auto* output = guest_buffer(reg(1), sizeof(value));
                if (function && output) {
                    function(parameter, &value);
                    std::memcpy(output, &value, sizeof(value));
                }
                break;
            }
            }
            break;
        }
        case 39: {
            GL_SYMBOL(glGetString);
            const auto* string = function ? function(reg(0)) : nullptr;
            uint64_t address = 0;
            if (string) {
                std::lock_guard<std::mutex> lock(address_space_.mutex);
                const auto [entry, inserted] = address_space_.gl_strings.emplace(
                    reinterpret_cast<const char*>(string));
                address = reinterpret_cast<uint64_t>(entry->c_str());
                if (inserted)
                    address_space_.mappings.push_back({address, address + entry->size() + 1,
                        const_cast<uint8_t*>(reinterpret_cast<const uint8_t*>(entry->c_str()))});
            }
            jit_ptr->SetRegister(0, address);
            break;
        }
        case 40: {
            GL_SYMBOL(glGetTexLevelParameteriv);
            GLint value = 0;
            auto* output = guest_buffer(reg(3), sizeof(value));
            if (function && output) {
                function(reg(0), reg(1), reg(2), &value);
                std::memcpy(output, &value, sizeof(value));
            }
            break;
        }
        GL_VOID(41, glTexParameterf, (reg(0), reg(1), read_float_register<float>(0)))
        case 42: {
            GL_SYMBOL(glTexSubImage2D);
            static const auto query = library
                ? reinterpret_cast<decltype(&glGetIntegerv)>(dlsym(library, "glGetIntegerv")) : nullptr;
            const auto width = static_cast<GLsizei>(reg(4));
            const auto height = static_cast<GLsizei>(reg(5));
            const auto format = static_cast<GLenum>(reg(6));
            const auto type = static_cast<GLenum>(reg(7));
            const auto* stack = guest_buffer(jit_ptr->GetSP(), sizeof(uint64_t));
            if (!function || !query || !stack || width <= 0 || height <= 0)
                break;
            uint64_t pixels;
            std::memcpy(&pixels, stack, sizeof(pixels));
            if (buffer_binding(GL_PIXEL_UNPACK_BUFFER_BINDING)) {
                function(reg(0), reg(1), reg(2), reg(3), width, height, format, type,
                    reinterpret_cast<const void*>(pixels));
                break;
            }
            unsigned pixel_size;
            switch (format) {
            case GL_RED: case GL_LUMINANCE: case GL_ALPHA: pixel_size = 1; break;
            case GL_RG: case GL_LUMINANCE_ALPHA: pixel_size = 2; break;
            case GL_RGB: case GL_BGR: pixel_size = 3; break;
            case GL_RGBA: case GL_BGRA: pixel_size = 4; break;
            default: pixel_size = 0; break;
            }
            if (!pixel_size || (type != GL_UNSIGNED_BYTE &&
                !(type == GL_UNSIGNED_INT_8_8_8_8_REV && pixel_size == 4)))
                break;
            GLint row_length = 0, alignment = 4, skip_rows = 0, skip_pixels = 0;
            query(GL_UNPACK_ROW_LENGTH, &row_length);
            query(GL_UNPACK_ALIGNMENT, &alignment);
            query(GL_UNPACK_SKIP_ROWS, &skip_rows);
            query(GL_UNPACK_SKIP_PIXELS, &skip_pixels);
            if (row_length < 0 || (alignment != 1 && alignment != 2 && alignment != 4 && alignment != 8) ||
                skip_rows || skip_pixels)
                break;
            const uint64_t row_bytes = static_cast<uint64_t>(row_length ? row_length : width) * pixel_size;
            const uint64_t stride = (row_bytes + alignment - 1) & ~uint64_t(alignment - 1);
            const auto* data = guest_buffer(pixels, stride * (height - 1) +
                static_cast<uint64_t>(width) * pixel_size);
            if (data)
                function(reg(0), reg(1), reg(2), reg(3), width, height, format, type, data);
            break;
        }
        GL_VOID(43, glActiveTexture, (reg(0)))
        GL_VOID(44, glAttachShader, (reg(0), reg(1)))
        GL_VOID(45, glBindBuffer, (reg(0), reg(1)))
        GL_VOID(46, glCompileShader, (reg(0)))
        GL_VOID(47, glDeleteProgram, (reg(0)))
        GL_VOID(48, glDeleteShader, (reg(0)))
        GL_VOID(49, glEnableVertexAttribArray, (reg(0)))
        GL_VOID(50, glLinkProgram, (reg(0)))
        GL_VOID(51, glUseProgram, (reg(0)))
        GL_VOID(52, glUniform1f, (reg(0), read_float_register<float>(0)))
        GL_VOID(53, glUniform1i, (reg(0), reg(1)))
        GL_VOID(54, glUniform2f, (reg(0), read_float_register<float>(0), read_float_register<float>(1)))
        GL_VOID(55, glUniform3f, (reg(0), read_float_register<float>(0), read_float_register<float>(1), read_float_register<float>(2)))
        GL_VOID(56, glUniform4f, (reg(0), read_float_register<float>(0), read_float_register<float>(1), read_float_register<float>(2), read_float_register<float>(3)))
        case 57: {
            GL_SYMBOL(glCreateShader);
            jit_ptr->SetRegister(0, function ? function(reg(0)) : 0);
            break;
        }
        case 58: {
            GL_SYMBOL(glCreateProgram);
            jit_ptr->SetRegister(0, function ? function() : 0);
            break;
        }
        case 59: {
            GL_SYMBOL(glGetAttribLocation);
            auto name = gl_guest_string(reg(1));
            const GLint result = function && name ? function(reg(0), name->c_str()) : -1;
            jit_ptr->SetRegister(0, static_cast<uint32_t>(result));
            break;
        }
        case 60: {
            GL_SYMBOL(glGetUniformLocation);
            auto name = gl_guest_string(reg(1));
            const GLint result = function && name ? function(reg(0), name->c_str()) : -1;
            jit_ptr->SetRegister(0, static_cast<uint32_t>(result));
            break;
        }
        case 61: {
            GL_SYMBOL(glGetProgramiv);
            GLint value = 0;
            auto* output = guest_buffer(reg(2), sizeof(value));
            if (function && output) {
                function(reg(0), reg(1), &value);
                std::memcpy(output, &value, sizeof(value));
            }
            break;
        }
        case 62: {
            GL_SYMBOL(glGetShaderiv);
            GLint value = 0;
            auto* output = guest_buffer(reg(2), sizeof(value));
            if (function && output) {
                function(reg(0), reg(1), &value);
                std::memcpy(output, &value, sizeof(value));
            }
            break;
        }
        case 63: {
            GL_SYMBOL(glGetFramebufferAttachmentParameteriv);
            GLint value = 0;
            auto* output = guest_buffer(reg(3), sizeof(value));
            if (function && output) {
                function(reg(0), reg(1), reg(2), &value);
                std::memcpy(output, &value, sizeof(value));
            }
            break;
        }
        case 64: {
            GL_SYMBOL(glGetProgramInfoLog);
            const auto size = static_cast<GLsizei>(reg(1));
            auto* length = reinterpret_cast<GLsizei*>(guest_buffer(reg(2), sizeof(GLsizei)));
            auto* log = size > 0 ? reinterpret_cast<GLchar*>(guest_buffer(reg(3), size)) : nullptr;
            if (function && (!reg(2) || length) && (log || size == 0))
                function(reg(0), size, length, log);
            break;
        }
        case 65: {
            GL_SYMBOL(glGetShaderInfoLog);
            const auto size = static_cast<GLsizei>(reg(1));
            auto* length = reinterpret_cast<GLsizei*>(guest_buffer(reg(2), sizeof(GLsizei)));
            auto* log = size > 0 ? reinterpret_cast<GLchar*>(guest_buffer(reg(3), size)) : nullptr;
            if (function && (!reg(2) || length) && (log || size == 0))
                function(reg(0), size, length, log);
            break;
        }
        case 66: {
            GL_SYMBOL(glGenBuffers);
            const auto count = static_cast<GLsizei>(reg(0));
            auto* buffers = count > 0 ? reinterpret_cast<GLuint*>(guest_buffer(reg(1),
                static_cast<size_t>(count) * sizeof(GLuint))) : nullptr;
            if (function && (buffers || count == 0))
                function(count, buffers);
            break;
        }
        case 67: {
            GL_SYMBOL(glDeleteBuffers);
            const auto count = static_cast<GLsizei>(reg(0));
            auto* buffers = count > 0 ? reinterpret_cast<GLuint*>(guest_buffer(reg(1),
                static_cast<size_t>(count) * sizeof(GLuint))) : nullptr;
            if (function && (buffers || count == 0))
                function(count, buffers);
            break;
        }
        case 68: {
            GL_SYMBOL(glBufferData);
            const auto size = static_cast<GLsizeiptr>(reg(1));
            const auto* data = size > 0 ? guest_buffer(reg(2), size) : nullptr;
            if (function && size >= 0 && (!reg(2) || data))
                function(reg(0), size, data, reg(3));
            break;
        }
        case 69: {
            GL_SYMBOL(glBufferSubData);
            const auto size = static_cast<GLsizeiptr>(reg(2));
            const auto* data = size > 0 ? guest_buffer(reg(3), size) : nullptr;
            if (function && size >= 0 && (size == 0 || data))
                function(reg(0), reg(1), size, data);
            break;
        }
        case 70: {
            GL_SYMBOL(glVertexAttribPointer);
            static const auto query = library
                ? reinterpret_cast<decltype(&glGetIntegerv)>(dlsym(library, "glGetIntegerv")) : nullptr;
            GLint buffer = 0;
            if (query)
                query(GL_ARRAY_BUFFER_BINDING, &buffer);
            const auto* pointer = buffer ? reinterpret_cast<const void*>(reg(5)) : host_pointer(reg(5));
            if (function && (pointer || !reg(5)))
                function(reg(0), reg(1), reg(2), reg(3), reg(4), pointer);
            break;
        }
        case 71: {
            GL_SYMBOL(glUniform4fv);
            const auto count = static_cast<GLsizei>(reg(1));
            const auto* values = count > 0 ? reinterpret_cast<const GLfloat*>(guest_buffer(
                reg(2), static_cast<size_t>(count) * 4 * sizeof(GLfloat))) : nullptr;
            if (function && (values || count == 0))
                function(reg(0), count, values);
            break;
        }
        case 72: {
            GL_SYMBOL(glUniformMatrix2fv);
            const auto count = static_cast<GLsizei>(reg(1));
            const auto* values = count > 0 ? reinterpret_cast<const GLfloat*>(guest_buffer(
                reg(3), static_cast<size_t>(count) * 4 * sizeof(GLfloat))) : nullptr;
            if (function && (values || count == 0))
                function(reg(0), count, reg(2), values);
            break;
        }
        case 73: {
            GL_SYMBOL(glUniformMatrix3fv);
            const auto count = static_cast<GLsizei>(reg(1));
            const auto* values = count > 0 ? reinterpret_cast<const GLfloat*>(guest_buffer(
                reg(3), static_cast<size_t>(count) * 9 * sizeof(GLfloat))) : nullptr;
            if (function && (values || count == 0))
                function(reg(0), count, reg(2), values);
            break;
        }
        case 74: {
            GL_SYMBOL(glUniformMatrix4fv);
            const auto count = static_cast<GLsizei>(reg(1));
            const auto* values = count > 0 ? reinterpret_cast<const GLfloat*>(guest_buffer(
                reg(3), static_cast<size_t>(count) * 16 * sizeof(GLfloat))) : nullptr;
            if (function && (values || count == 0))
                function(reg(0), count, reg(2), values);
            break;
        }
        case 75: {
            GL_SYMBOL(glShaderSource);
            const auto count = static_cast<GLsizei>(reg(1));
            if (!function || count <= 0 || count > 1024)
                break;
            const auto* guest_sources = guest_buffer(reg(2), count * sizeof(uint64_t));
            const auto* guest_lengths = guest_buffer(reg(3), count * sizeof(GLint));
            if (!guest_sources || (reg(3) && !guest_lengths))
                break;
            std::vector<std::string> storage;
            storage.reserve(count);
            std::vector<const GLchar*> strings;
            strings.reserve(count);
            std::vector<GLint> lengths;
            lengths.reserve(count);
            for (GLsizei i = 0; i < count; ++i) {
                uint64_t address;
                GLint length = -1;
                std::memcpy(&address, guest_sources + i * sizeof(address), sizeof(address));
                if (guest_lengths)
                    std::memcpy(&length, guest_lengths + i * sizeof(length), sizeof(length));
                if (length > 0) {
                    const auto* source = guest_buffer(address, length);
                    if (!source)
                        break;
                    storage.emplace_back(reinterpret_cast<const char*>(source), length);
                } else if (length == 0) {
                    storage.emplace_back();
                } else {
                    auto source = gl_guest_string(address);
                    if (!source)
                        break;
                    storage.push_back(std::move(*source));
                }
                strings.push_back(storage.back().c_str());
                lengths.push_back(length);
            }
            if (strings.size() == static_cast<size_t>(count))
                function(reg(0), count, strings.data(), lengths.data());
            break;
        }
        }
#undef GL_VOID
#undef GL_SYMBOL
    }

#endif

    void dump_guest_stack() {
        fprintf(stderr, "arm64 JIT: guest LR 0x%lx\n",
                static_cast<unsigned long>(jit_ptr->GetRegister(30)));
        uint64_t frame = jit_ptr->GetRegister(29);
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
        const auto value = jit_ptr->GetVector(index);
        T result;
        std::memcpy(&result, value.data(), sizeof(result));
        return result;
    }

    template <typename T>
    void write_float_register(unsigned index, T result) {
        Vector value{};
        std::memcpy(value.data(), &result, sizeof(result));
        jit_ptr->SetVector(index, value);
    }

    void handle_libm_call();
    int create_guest_thread(const uint64_t* args);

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
                if (mapping.guest_start <= start && start < mapping.guest_end &&
                    reinterpret_cast<uintptr_t>(mapping.host_ptr) == mapping.guest_start) {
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
        // Splitting a mapping can change lookup precedence even outside the removed range.
        address_space_.mapping_generation.fetch_add(1, std::memory_order_release);
        for (size_t i = 0; i < address_space_.mappings.size();) {
            const auto mapping = address_space_.mappings[i];
            if (mapping.guest_end <= start || mapping.guest_start >= end) {
                ++i;
                continue;
            }
            address_space_.mappings.erase(address_space_.mappings.begin() + i);
            if (mapping.guest_start < start)
                address_space_.mappings.push_back({mapping.guest_start, start, mapping.host_ptr});
            if (mapping.guest_end > end)
                address_space_.mappings.push_back({end, mapping.guest_end, mapping.host_ptr + (end - mapping.guest_start)});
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

    template <typename T>
    static uint64_t atomic_update(uint8_t* target, uint64_t value, uint64_t desired, unsigned op) {
        auto* pointer = reinterpret_cast<T*>(target);
        T old = static_cast<T>(value);
        switch (op) {
        case 0: return __atomic_fetch_add(pointer, old, __ATOMIC_SEQ_CST);
        case 1: return __atomic_fetch_and(pointer, static_cast<T>(~old), __ATOMIC_SEQ_CST);
        case 2: return __atomic_fetch_xor(pointer, old, __ATOMIC_SEQ_CST);
        case 3: return __atomic_fetch_or(pointer, old, __ATOMIC_SEQ_CST);
        case 8: return __atomic_exchange_n(pointer, old, __ATOMIC_SEQ_CST);
        default:
            __atomic_compare_exchange_n(pointer, &old, static_cast<T>(desired),
                                        false, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST);
            return old;
        }
    }

    bool emulate_lse_atomic(uint32_t instruction) {
        const bool cas = (instruction & 0x3fa07c00u) == 0x08a07c00u;
        const unsigned op = cas ? 16 : (instruction >> 12) & 15;
        if (!cas && ((instruction & 0x3f200c00u) != 0x38200000u || (op > 3 && op != 8)))
            return false;

        const unsigned width = 1u << (instruction >> 30);
        const unsigned address_reg = (instruction >> 5) & 31;
        const unsigned source_reg = (instruction >> 16) & 31;
        const unsigned target_reg = instruction & 31;
        const uint64_t address = address_reg == 31 ? jit_ptr->GetSP() : jit_ptr->GetRegister(address_reg);
        auto* target = host_pointer(address);
        if (!target || (address & (width - 1)) ||
            host_pointer(address + width - 1) != target + width - 1)
            return false;

        const uint64_t value = source_reg == 31 ? 0 : jit_ptr->GetRegister(source_reg);
        const uint64_t desired = cas && target_reg != 31 ? jit_ptr->GetRegister(target_reg) : 0;
        uint64_t old;
        switch (width) {
        case 1: old = atomic_update<uint8_t>(target, value, desired, op); break;
        case 2: old = atomic_update<uint16_t>(target, value, desired, op); break;
        case 4: old = atomic_update<uint32_t>(target, value, desired, op); break;
        default: old = atomic_update<uint64_t>(target, value, desired, op); break;
        }
        const unsigned result_reg = cas ? source_reg : target_reg;
        if (result_reg != 31)
            jit_ptr->SetRegister(result_reg, old);
        return true;
    }

#if defined(__x86_64__)
    __attribute__((target("cx16")))
    static __uint128_t compare_exchange_pair(uint8_t *address, __uint128_t expected,
                                            __uint128_t desired) {
        return __sync_val_compare_and_swap(reinterpret_cast<__uint128_t*>(address),
                                           expected, desired);
    }
#endif

    bool emulate_casp(uint32_t instruction) {
        if ((instruction & 0xbfa07c00u) != 0x08207c00u)
            return false;
        const unsigned source = (instruction >> 16) & 31;
        const unsigned base = (instruction >> 5) & 31;
        const unsigned target = instruction & 31;
        if ((source | target) & 1)
            return false;

        const bool wide = instruction & (1u << 30);
        const unsigned width = wide ? 16 : 8;
        const uint64_t address = base == 31 ? jit_ptr->GetSP() : jit_ptr->GetRegister(base);
        auto* buffer = guest_buffer(address, width);
        if (!buffer || (address & (width - 1)))
            return false;

        const uint64_t source_hi = source == 30 ? 0 : jit_ptr->GetRegister(source + 1);
        const uint64_t target_hi = target == 30 ? 0 : jit_ptr->GetRegister(target + 1);
        uint64_t observed_low, observed_high;
        if (wide) {
#if defined(__x86_64__)
            const auto expected = (static_cast<__uint128_t>(source_hi) << 64) |
                                  jit_ptr->GetRegister(source);
            const auto desired = (static_cast<__uint128_t>(target_hi) << 64) |
                                 jit_ptr->GetRegister(target);
            const auto observed = compare_exchange_pair(buffer, expected, desired);
            observed_low = static_cast<uint64_t>(observed);
            observed_high = static_cast<uint64_t>(observed >> 64);
#else
            return false;
#endif
        } else {
            const auto expected = (source_hi << 32) | static_cast<uint32_t>(jit_ptr->GetRegister(source));
            const auto desired = (target_hi << 32) | static_cast<uint32_t>(jit_ptr->GetRegister(target));
            const auto observed = __sync_val_compare_and_swap(reinterpret_cast<uint64_t*>(buffer),
                                                              expected, desired);
            observed_low = static_cast<uint32_t>(observed);
            observed_high = observed >> 32;
        }
        jit_ptr->SetRegister(source, observed_low);
        if (source != 30)
            jit_ptr->SetRegister(source + 1, observed_high);
        return true;
    }

    bool emulate_rcpc_access(uint32_t instruction) {
        const bool unscaled = (instruction & 0x3f200c00u) == 0x19000000u;
        // LDAPR and the unscaled acquire/release instructions.
        if (!unscaled && (instruction & 0x3ffffc00u) != 0x38bfc000u)
            return false;
        const unsigned width = 1u << (instruction >> 30);
        const unsigned operation = unscaled ? (instruction >> 22) & 3 : 1;
        if ((operation == 2 && width == 8) || (operation == 3 && width > 2))
            return false;
        const unsigned base = (instruction >> 5) & 31;
        const unsigned target = instruction & 31;
        uint64_t address = base == 31 ? jit_ptr->GetSP() : jit_ptr->GetRegister(base);
        if (unscaled) {
            const int offset = (instruction >> 12) & 0x1ff;
            address += (offset ^ 0x100) - 0x100;
        }
        auto* buffer = guest_buffer(address, width);
        if (!buffer || (address & (width - 1))) {
            fprintf(stderr, "arm64 JIT: invalid acquire/release address 0x%lx (width %u)\n",
                    static_cast<unsigned long>(address), width);
            return false;
        }

        if (operation == 0) {
            const uint64_t value = target == 31 ? 0 : jit_ptr->GetRegister(target);
            switch (width) {
            case 1: __atomic_store_n(buffer, static_cast<uint8_t>(value), __ATOMIC_RELEASE); break;
            case 2: __atomic_store_n(reinterpret_cast<uint16_t*>(buffer), static_cast<uint16_t>(value), __ATOMIC_RELEASE); break;
            case 4: __atomic_store_n(reinterpret_cast<uint32_t*>(buffer), static_cast<uint32_t>(value), __ATOMIC_RELEASE); break;
            default: __atomic_store_n(reinterpret_cast<uint64_t*>(buffer), value, __ATOMIC_RELEASE); break;
            }
            return true;
        }

        uint64_t result;
        switch (width) {
        case 1: result = __atomic_load_n(buffer, __ATOMIC_ACQUIRE); break;
        case 2: result = __atomic_load_n(reinterpret_cast<uint16_t*>(buffer), __ATOMIC_ACQUIRE); break;
        case 4: result = __atomic_load_n(reinterpret_cast<uint32_t*>(buffer), __ATOMIC_ACQUIRE); break;
        default: result = __atomic_load_n(reinterpret_cast<uint64_t*>(buffer), __ATOMIC_ACQUIRE); break;
        }
        if (operation >= 2) {
            const uint64_t sign_bit = uint64_t{1} << (width * 8 - 1);
            result = (result ^ sign_bit) - sign_bit;
            if (operation == 3)
                result = static_cast<uint32_t>(result);
        }
        if (target != 31)
            jit_ptr->SetRegister(target, result);
        return true;
    }

    uint8_t* checked_ptr(uint64_t vaddr) {
        auto* p = host_pointer(vaddr);
        if (!p) {
            // Try to allocate the page on demand
            p = handle_page_fault(vaddr);
        }
        return p;
    }

    [[noreturn]] void report_fault(const char* kind, uint64_t vaddr) {
        fprintf(stderr, "arm64 JIT: %s at unmapped 0x%lx\n", kind, (unsigned long)vaddr);
        std::abort();
    }

    uint8_t* handle_page_fault(uint64_t vaddr);
    void handle_platform_syscall() {
        switch (jit_ptr->GetRegister(3)) {
        case 2: // thread_set_cthread_self
            tpidrro_el0 = jit_ptr->GetRegister(0);
            break;
        case 3: // thread_get_cthread_self
            jit_ptr->SetRegister(0, tpidrro_el0);
            break;
        default:
            fprintf(stderr, "arm64 JIT: unsupported platform syscall %lu\n",
                    static_cast<unsigned long>(jit_ptr->GetRegister(3)));
            break;
        }
    }
    long handle_kqueue_call();

    uint8_t* guest_buffer(uint64_t address, size_t size) const {
        auto* buffer = host_pointer(address);
        if (!buffer || !size || address + size < address ||
            host_pointer(address + size - 1) != buffer + size - 1)
            return nullptr;
        return buffer;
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

    	    // Dummy config for placeholder JIT construction
    	    static Dynarmic::A64::UserConfig dummy_config() {
    	        Dynarmic::A64::UserConfig cfg;
    	        return cfg;
    	    }

    GuestAddressSpace& address_space_;
    uint64_t ticks_left_ = ~0ULL;
    Dynarmic::HaltReason halt_reason_ = static_cast<Dynarmic::HaltReason>(0);
    uint64_t entry_pc_ = 0;
    uint64_t entry_sp_ = 0;
};

// ============================================================================
// arm64_jit_context
// ============================================================================
struct arm64_jit_context {
    std::shared_ptr<GuestAddressSpace> address_space = std::make_shared<GuestAddressSpace>();
    Arm64JitCallbacks callbacks{*address_space};
    std::unique_ptr<Dynarmic::A64::Jit> jit;
    uint8_t commpage[4096]{};

};

// ============================================================================
// Implementation
// ============================================================================

// Remap a data page from file if it's backed by one of the loaded segments.
extern "C" int mldr_arm64_s2c_reply(const dserver_s2c_call_t* call, size_t size,
                                     int fd, const dserver_s2c_replyhdr_t* header, void* reply) {
    return active_guest_syscall
        ? active_guest_syscall->s2c_reply(*call, size, fd, *header, reply) : -ENOSYS;
}

uint8_t* Arm64JitCallbacks::handle_page_fault(uint64_t vaddr) {
    std::lock_guard<std::mutex> lock(address_space_.mutex);
    // Another guest thread may have mapped this page after the failed lookup.
    for (const auto& m : address_space_.mappings) {
        if (vaddr >= m.guest_start && vaddr < m.guest_end) {
            return m.host_ptr + (vaddr - m.guest_start);
        }
    }

    // For anonymous page faults (stack growth, heap), allocate on demand.
    // Align to page boundary.
    uint64_t page_start = vaddr & ~(uint64_t)(4096 - 1);
    uint64_t page_end = page_start + 4096;

    // Check if the page is below the stack - typical stack growth
    // We'll allocate new pages as the stack grows.
    uint8_t* host = (uint8_t*)mmap(NULL, 4096, PROT_READ | PROT_WRITE,
                                    MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (host == MAP_FAILED) {
        report_fault("page fault (OOM)", vaddr);
    }

    address_space_.mappings.push_back({page_start, page_end, host});
    return host + (vaddr - page_start);
}

// The guest kqueue implementation uses Linux event and timer descriptors.
// Return negative Darwin errno for POSIX failures and RPC status for dserver calls.
long Arm64JitCallbacks::handle_kqueue_call() {
    const auto op = jit_ptr->GetRegister(16);
    uint64_t args[5];
    for (unsigned i = 0; i < 5; ++i)
        args[i] = jit_ptr->GetRegister(i);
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
        result = inotify_init();
        break;
    case ARM64_KQ_INOTIFY_ADD_WATCH: {
        const auto path = guest_path(args[1]);
        if (!path)
            return -14;
        result = inotify_add_watch(fd, path->c_str(), args[2]);
        break;
    }
    case ARM64_KQ_SIGNALFD: {
        // Darwin's sigset_t is a 32-bit mask with the BSD signal numbering.
        static constexpr int signals[] = {
            0, SIGHUP, SIGINT, SIGQUIT, SIGILL, SIGTRAP, SIGABRT, 0, SIGFPE,
            SIGKILL, SIGBUS, SIGSEGV, SIGSYS, SIGPIPE, SIGALRM, SIGTERM, SIGURG,
            SIGSTOP, SIGTSTP, SIGCONT, SIGCHLD, SIGTTIN, SIGTTOU, SIGIO,
            SIGXCPU, SIGXFSZ, SIGVTALRM, SIGPROF, SIGWINCH, 0, SIGUSR1, SIGUSR2,
        };
        auto* buffer = guest_buffer(args[1], sizeof(uint32_t));
        if (!buffer)
            return -14;
        uint32_t mask;
        std::memcpy(&mask, buffer, sizeof(mask));
        sigset_t linux_mask;
        sigemptyset(&linux_mask);
        for (unsigned i = 1; i < sizeof(signals) / sizeof(*signals); ++i) {
            if (signals[i] && (mask & (1u << (i - 1))))
                sigaddset(&linux_mask, signals[i]);
        }
        int flags = 0;
        if (args[2] & 0x4) flags |= SFD_NONBLOCK;
        if (args[2] & 0x01000000) flags |= SFD_CLOEXEC;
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
        result = close(fd);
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

void Arm64JitCallbacks::handle_libm_call() {
    fenv_t host_env;
    feholdexcept(&host_env);
    const int saved_errno = errno;
    constexpr int rounding_modes[] = {FE_TONEAREST, FE_UPWARD, FE_DOWNWARD, FE_TOWARDZERO};
    fesetround(rounding_modes[(jit_ptr->GetFpcr() >> 22) & 3]);
    switch (jit_ptr->GetRegister(16)) {
#define LIBM_UNARY(name, type) \
    case ARM64_LIBM_##name: \
        write_float_register(0, ::name(read_float_register<type>(0))); \
        break;
    ARM64_LIBM_UNARY(LIBM_UNARY)
#undef LIBM_UNARY
#define LIBM_BINARY(name, type) \
    case ARM64_LIBM_##name: \
        write_float_register(0, ::name(read_float_register<type>(0), read_float_register<type>(1))); \
        break;
    ARM64_LIBM_BINARY(LIBM_BINARY)
#undef LIBM_BINARY
#define LIBM_SCALE(name, type) \
    case ARM64_LIBM_##name: \
        write_float_register(0, ::name(read_float_register<type>(0), static_cast<int32_t>(jit_ptr->GetRegister(0)))); \
        break;
    ARM64_LIBM_SCALE(LIBM_SCALE)
#undef LIBM_SCALE
#define LIBM_SPLIT_EXPONENT(name, type) \
    case ARM64_LIBM_##name: { \
        int exponent; \
        write_float_register(0, ::name(read_float_register<type>(0), &exponent)); \
        jit_ptr->SetRegister(0, static_cast<uint32_t>(exponent)); \
        break; \
    }
    ARM64_LIBM_SPLIT_EXPONENT(LIBM_SPLIT_EXPONENT)
#undef LIBM_SPLIT_EXPONENT
    case ARM64_LIBM_modff: {
        float integral;
        write_float_register(0, ::modff(read_float_register<float>(0), &integral));
        write_float_register(1, integral);
        break;
    }
    default:
        fprintf(stderr, "arm64 JIT: unknown libm operation %llu\n",
                static_cast<unsigned long long>(jit_ptr->GetRegister(16)));
        _exit(1);
    }
    const auto exceptions = fetestexcept(FE_ALL_EXCEPT);
    uint32_t fpsr = jit_ptr->GetFpsr();
    if (exceptions & FE_INVALID) fpsr |= 0x01;
    if (exceptions & FE_DIVBYZERO) fpsr |= 0x02;
    if (exceptions & FE_OVERFLOW) fpsr |= 0x04;
    if (exceptions & FE_UNDERFLOW) fpsr |= 0x08;
    if (exceptions & FE_INEXACT) fpsr |= 0x10;
    jit_ptr->SetFpsr(fpsr);
    fesetenv(&host_env);
    errno = saved_errno;
}

// ---------------------------------------------------------------------------
// Mach trap dispatch
// ---------------------------------------------------------------------------
void Arm64JitCallbacks::handle_mach_trap() {
    const int32_t trap_num = static_cast<int32_t>(jit_ptr->GetRegister(16));

    switch (trap_num) {
    case MACH_TRAP_PORT_ALLOCATE: {
        auto* name = reinterpret_cast<uint32_t*>(
                guest_buffer(jit_ptr->GetRegister(2), sizeof(uint32_t)));
        const int result = name ? dserver_rpc_mach_port_allocate(
                jit_ptr->GetRegister(0), jit_ptr->GetRegister(1), name) : 4;
        jit_ptr->SetRegister(0, static_cast<uint32_t>(result));
        break;
    }
    case MACH_TRAP_PORT_DEALLOCATE:
        jit_ptr->SetRegister(0, dserver_rpc_mach_port_deallocate(
                jit_ptr->GetRegister(0), jit_ptr->GetRegister(1)));
        break;
    case MACH_TRAP_PORT_INSERT_RIGHT:
        jit_ptr->SetRegister(0, static_cast<uint32_t>(dserver_rpc_mach_port_insert_right(
                jit_ptr->GetRegister(0), jit_ptr->GetRegister(1),
                jit_ptr->GetRegister(2), jit_ptr->GetRegister(3))));
        break;
    case MACH_TRAP_PORT_MOD_REFS:
        jit_ptr->SetRegister(0, dserver_rpc_mach_port_mod_refs(
                jit_ptr->GetRegister(0), jit_ptr->GetRegister(1),
                jit_ptr->GetRegister(2), jit_ptr->GetRegister(3)));
        break;
    case -20: // mach_port_move_member
        jit_ptr->SetRegister(0, dserver_rpc_mach_port_move_member(
                jit_ptr->GetRegister(0), jit_ptr->GetRegister(1), jit_ptr->GetRegister(2)));
        break;
    case -22: // mach_port_insert_member
        jit_ptr->SetRegister(0, dserver_rpc_mach_port_insert_member(
                jit_ptr->GetRegister(0), jit_ptr->GetRegister(1), jit_ptr->GetRegister(2)));
        break;
    case -23: // mach_port_extract_member
        jit_ptr->SetRegister(0, dserver_rpc_mach_port_extract_member(
                jit_ptr->GetRegister(0), jit_ptr->GetRegister(1), jit_ptr->GetRegister(2)));
        break;
    case -24: { // mach_port_construct
        constexpr size_t options_size = 24;
        void* options = guest_buffer(jit_ptr->GetRegister(1), options_size);
        auto* name = reinterpret_cast<uint32_t*>(
                guest_buffer(jit_ptr->GetRegister(3), sizeof(uint32_t)));
        const int result = options && name ? dserver_rpc_mach_port_construct(
                jit_ptr->GetRegister(0), options, jit_ptr->GetRegister(2), name) : 4;
        jit_ptr->SetRegister(0, static_cast<uint32_t>(result));
        break;
    }
    case -25: // mach_port_destruct
        jit_ptr->SetRegister(0, dserver_rpc_mach_port_destruct(
                jit_ptr->GetRegister(0), jit_ptr->GetRegister(1),
                jit_ptr->GetRegister(2), jit_ptr->GetRegister(3)));
        break;
    case -59: // swtch_pri
    case -60: // swtch
        sched_yield();
        jit_ptr->SetRegister(0, 0);
        break;
    case -91: { // mk_timer_create
        uint32_t name = 0;
        const int status = dserver_rpc_mk_timer_create(&name);
        jit_ptr->SetRegister(0, status == 0 ? name : 0);
        break;
    }
    case -92: // mk_timer_destroy
        jit_ptr->SetRegister(0, dserver_rpc_mk_timer_destroy(jit_ptr->GetRegister(0)));
        break;
    case -93: // mk_timer_arm
        jit_ptr->SetRegister(0, dserver_rpc_mk_timer_arm(
                jit_ptr->GetRegister(0), jit_ptr->GetRegister(1)));
        break;
    case -94: { // mk_timer_cancel
        const uint64_t address = jit_ptr->GetRegister(1);
        auto* result_time = reinterpret_cast<uint64_t*>(guest_buffer(address, sizeof(uint64_t)));
        const int status = address && !result_time ? 4 :
            dserver_rpc_mk_timer_cancel(jit_ptr->GetRegister(0), result_time);
        jit_ptr->SetRegister(0, static_cast<uint32_t>(status));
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
        auto* output = guest_buffer(jit_ptr->GetRegister(0), sizeof(timebase));
        if (output)
            std::memcpy(output, timebase, sizeof(timebase));
        jit_ptr->SetRegister(0, output ? 0 : 4); // KERN_INVALID_ARGUMENT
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
        const auto wait_name = jit_ptr->GetRegister(0);
        const int result = trap_num == -38
            ? dserver_rpc_semaphore_timedwait(wait_name, jit_ptr->GetRegister(1), jit_ptr->GetRegister(2))
            : dserver_rpc_semaphore_timedwait_signal(wait_name, jit_ptr->GetRegister(1),
                jit_ptr->GetRegister(2), jit_ptr->GetRegister(3));
        jit_ptr->SetRegister(0, result == -EINTR ? 14 : result < 0 ? 5 : result);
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
        jit_ptr->SetRegister(0, 46); // KERN_NOT_SUPPORTED
        jit_ptr->SetRegister(1, 0);
        break;
    }
}

// ---------------------------------------------------------------------------
// Unix syscall dispatch
// ---------------------------------------------------------------------------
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
            child.tpidrro_el0 = self + space->tsd_offset;
            const int fd = __mldr_create_rpc_socket();
            __mldr_worker_rpc_socket_fd = fd;
            int stack_marker;
            const bool checked_in = fd >= 0 && dserver_rpc_checkin(false, &stack_marker, -1) == 0;
            uint32_t port = 0;
            if (!checked_in || dserver_rpc_thread_self_trap(&port) < 0 || !port ||
                dserver_rpc_set_thread_handles(self, child.tpidrro_el0 + space->dispatch_offset) < 0) {
                started.set_value(EAGAIN);
            } else {
                std::memcpy(port_slot, &port, sizeof(port));
                Dynarmic::A64::UserConfig config;
                config.callbacks = &child;
                config.processor_id = processor;
                config.global_monitor = &space->monitor;
                config.tpidrro_el0 = &child.tpidrro_el0;
                config.tpidr_el0 = &child.tpidr_el0;
                config.enable_cycle_counting = false;
                config.cntfrq_el0 = 1000000000;
                config.wall_clock_cntpct = true;
                config.code_cache_size = 32ULL * 1024 * 1024;
                Dynarmic::A64::Jit jit(config);
                child.jit_ptr = &jit;
                jit.SetPC(space->thread_entry);
                jit.SetSP(stack);
                jit.SetRegister(0, self);
                jit.SetRegister(1, port);
                jit.SetRegister(2, function);
                jit.SetRegister(3, argument);
                jit.SetRegister(4, stack);
                jit.SetRegister(5, flags | tsd_base_set);
                started.set_value(0);
                if (jit.Run() != Dynarmic::HaltReason::UserDefined1)
                    _exit(1);
            }
            if (checked_in)
                dserver_rpc_checkout(-1, false);
            if (fd >= 0)
                __mldr_close_rpc_socket(fd);
            space->monitor.ClearProcessor(processor);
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

void Arm64JitCallbacks::handle_unix_syscall(bool darwin_abi) {
    const unsigned first_arg = darwin_abi && jit_ptr->GetRegister(16) == 0 ? 1 : 0;
    const int32_t syscall_num = static_cast<int32_t>(jit_ptr->GetRegister(first_arg ? 0 : 16));
    uint64_t a[8];
    for (unsigned i = 0; i < 8; ++i)
        a[i] = jit_ptr->GetRegister(i + first_arg);

    auto set_result = [&](uint64_t ret, uint64_t err) {
        if (darwin_abi) {
            constexpr uint32_t carry = 1u << 29;
            jit_ptr->SetPstate((jit_ptr->GetPstate() & ~carry) | (err ? carry : 0));
            jit_ptr->SetRegister(0, err ? err : ret);
        } else {
            jit_ptr->SetRegister(0, ret);
            jit_ptr->SetRegister(1, err);
        }
    };
    auto set_error = [&](int bsd_err) {
        set_result(static_cast<uint64_t>(-1), bsd_err);
    };

    auto report_cpu_count = [&] {
        if (a[4]) { set_error(EPERM); return; }
        auto* length_ptr = guest_buffer(a[3], sizeof(uint64_t));
        if (!length_ptr) { set_error(EFAULT); return; }
        uint64_t available;
        std::memcpy(&available, length_ptr, sizeof(available));
        constexpr uint64_t required = sizeof(int32_t);
        std::memcpy(length_ptr, &required, sizeof(required));
        if (a[2]) {
            if (available < required) { set_error(ENOMEM); return; }
            auto* output = guest_buffer(a[2], required);
            if (!output) { set_error(EFAULT); return; }
            cpu_set_t mask;
            const int32_t count = sched_getaffinity(0, sizeof(mask), &mask) == 0
                ? std::max(1, CPU_COUNT(&mask)) : 1;
            std::memcpy(output, &count, required);
        }
        set_result(0, 0);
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
        set_result(a[3], error);
        break;
    }
    case 361: { // bsdthread_terminate
        if (__mldr_worker_rpc_socket_fd < 0) {
            set_error(EINVAL);
            break;
        }
        const auto length = page_round(a[1]);
        if (length && is_identity_mapping(a[0], length) &&
            munmap(reinterpret_cast<void*>(a[0]), length) == 0)
            remove_mapping(a[0], length);
        if (a[3])
            dserver_rpc_semaphore_signal(a[3]);
        jit_ptr->HaltExecution(Dynarmic::HaltReason::UserDefined1);
        break;
    }
    case 366: { // bsdthread_register
        // Read the common prefix of the versioned, packed registration data.
        constexpr size_t dispatch_offset = 8;
        constexpr size_t tsd_offset = 24;
        constexpr size_t port_offset = 32;
        const auto* registration = guest_buffer(a[3], port_offset + sizeof(uint32_t));
        const auto* self_slot = guest_buffer(tpidrro_el0 & ~7ULL, sizeof(uint64_t));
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
        set_result((r < 0) ? (uint64_t)-1 : (uint64_t)r, (r < 0) ? (uint64_t)errno : 0);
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
        set_result(n, n < 0 ? errno : 0);
        break;
    }
    case 397: // write_nocancel
    case SYS_write: {
        uint8_t* buf = host_pointer(a[1]);
        if (!buf) { set_error(14); break; } // EFAULT
        ssize_t r = write((int)a[0], buf, (size_t)a[2]);
        set_result((r < 0) ? (uint64_t)-1 : (uint64_t)r, (r < 0) ? (uint64_t)errno : 0);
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
        set_result((fd < 0) ? (uint64_t)-1 : (uint64_t)fd, (fd < 0) ? (uint64_t)errno : 0);
        break;
    }
    case 399: // close_nocancel
    case SYS_close: {
        int r = close((int)a[0]);
        set_result((r < 0) ? (uint64_t)-1 : 0, (r < 0) ? (uint64_t)errno : 0);
        break;
    }
    case SYS_fork: {
        pid_t pid = fork();
        set_result((pid < 0) ? (uint64_t)-1 : (uint64_t)pid, (pid < 0) ? (uint64_t)errno : 0);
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
        if (!(linux_flags & MAP_FIXED))
            add_mapping(reinterpret_cast<uintptr_t>(result), page_round(size), static_cast<uint8_t*>(result));
        set_result(reinterpret_cast<uintptr_t>(result), 0);
        break;
    }
    case SYS_munmap: {
        const auto length = page_round(a[1]);
        if (!is_identity_mapping(a[0], length)) { set_error(22); break; }
        if (munmap(reinterpret_cast<void*>(a[0]), length) < 0) { set_error(errno); break; }
        remove_mapping(a[0], length);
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
        int r = fcntl((int)a[0], (int)a[1], (long)a[2]);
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
        if (a[1] != darwin_fionbio) {
            set_error(25); // ENOTTY
            break;
        }
        auto* value = guest_buffer(a[2], sizeof(int));
        if (!value) {
            set_error(EFAULT);
            break;
        }
        const int result = ioctl(a[0], FIONBIO, value);
        set_result(result, result < 0 ? errno : 0);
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
        int r = socket((int)a[0], (int)a[1], (int)a[2]);
        set_result((r < 0) ? (uint64_t)-1 : (uint64_t)r, (r < 0) ? (uint64_t)errno : 0);
        break;
    }
    case SYS_connect: {
        uint8_t* host_sa = host_pointer(a[1]);
        if (!host_sa) { set_error(14); break; }
        // Darwin passes addr and addrlen; sockaddr is same as Linux
        int r = connect((int)a[0], (struct sockaddr*)host_sa, (socklen_t)a[2]);
        set_result((r < 0) ? (uint64_t)-1 : 0, (r < 0) ? (uint64_t)errno : 0);
        break;
    }
    case SYS_bind: {
        uint8_t* host_sa = host_pointer(a[1]);
        if (!host_sa) { set_error(14); break; }
        int r = bind((int)a[0], (struct sockaddr*)host_sa, (socklen_t)a[2]);
        set_result((r < 0) ? (uint64_t)-1 : 0, (r < 0) ? (uint64_t)errno : 0);
        break;
    }
    case SYS_listen: {
        int r = listen((int)a[0], (int)a[1]);
        set_result((r < 0) ? (uint64_t)-1 : 0, (r < 0) ? (uint64_t)errno : 0);
        break;
    }
    case SYS_accept: {
        uint8_t* host_sa = host_pointer(a[1]);
        socklen_t addrlen = (socklen_t)a[2];
        int r = accept((int)a[0], (struct sockaddr*)host_sa, &addrlen);
        if (r >= 0 && a[2] != 0) {
            uint8_t* host_addrlen = host_pointer(a[2]);
            if (host_addrlen) memcpy(host_addrlen, &addrlen, sizeof(addrlen));
        }
        set_result((r < 0) ? (uint64_t)-1 : (uint64_t)r, (r < 0) ? (uint64_t)errno : 0);
        break;
    }
    case SYS_stat:
    case SYS_fstat:
    case SYS_lstat:
    case DARWIN_SYS_stat64:
    case DARWIN_SYS_fstat64:
    case DARWIN_SYS_lstat64: {
        struct stat host_stat;
        int result;
        if (syscall_num == SYS_fstat || syscall_num == DARWIN_SYS_fstat64) {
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

        auto* output = host_pointer(a[1]);
        if (!output || host_pointer(a[1] + sizeof(guest_stat) - 1) != output + sizeof(guest_stat) - 1) {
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
        char* path = (char*)host_pointer(a[0]);
        if (!path) { set_error(14); break; }
        int r = unlink(path);
        set_result((r < 0) ? (uint64_t)-1 : 0, (r < 0) ? (uint64_t)errno : 0);
        break;
    }
    case SYS_rmdir: {
        char* path = (char*)host_pointer(a[0]);
        if (!path) { set_error(14); break; }
        int r = rmdir(path);
        set_result((r < 0) ? (uint64_t)-1 : 0, (r < 0) ? (uint64_t)errno : 0);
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
            jit_ptr->SetRegister(1, fds[1]);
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
    case SYS_kill: {
        int r = kill((pid_t)a[0], (int)a[1]);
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
        const auto* name = length <= 32 ? guest_buffer(a[0], length) : nullptr;
        if (!name || !length) { set_error(length > 32 ? ENOENT : EFAULT); break; }
        const std::string_view key(reinterpret_cast<const char*>(name), length);
        if (key != "hw.ncpu" && key != "hw.activecpu" && key != "hw.logicalcpu" && key != "hw.availcpu") {
            set_error(ENOENT);
            break;
        }
        report_cpu_count();
        break;
    }
    case SYS_sysctl: {
        // sysctl(name, namelen, oldp, oldlenp, newp, newlen)
        // name[0..1] often MIB; we just return ENOSYS for most
        // Return host info for common queries
        uint32_t* name = (uint32_t*)host_pointer(a[0]);
        uint32_t namelen = (uint32_t)a[1];
        
        if (namelen == 2 && name && name[0] == 6 && (name[1] == 3 || name[1] == 25)) {
            // CTL_HW | HW_NCPU or HW_AVAILCPU
            report_cpu_count();
        } else if (namelen == 2 && name && name[0] == 6 && name[1] == 1) {
            // CTL_HW | HW_MACHINE
            static const char* machine = "arm64";
            size_t sz = strlen(machine) + 1;
            uint8_t* host_old = host_pointer(a[2]);
            uint64_t* oldlenp = (uint64_t*)host_pointer(a[3]);
            if (host_old && oldlenp && *oldlenp >= sz) {
                memcpy(host_old, machine, sz);
                *oldlenp = sz;
            }
            set_result(0, 0);
        } else if (namelen == 0) {
            // Allow with no args
            set_result(0, 0);
        } else {
            // Unknown sysctl, pretend success
            set_result(0, 0);
        }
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
            set_result(status ? static_cast<uint32_t>(status) : value, 0);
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
            set_result(status ? static_cast<uint32_t>(status) : value, 0);
        }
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
                    syscall_num, static_cast<unsigned long long>(jit_ptr->GetRegister(16)),
                    (unsigned long long)a[0], (unsigned long long)a[1], (unsigned long long)a[2],
                    (unsigned long long)a[3], (unsigned long long)a[4], (unsigned long long)a[5],
                    (unsigned long long)a[6]);
        }
        set_error(78); // ENOSYS
        break;
    }
    }
}

// ============================================================================
// Mach trap implementations
// ============================================================================

// mach_msg trap - the core of all Mach IPC
// In Darwin arm64: mach_msg(msg, option, send_size, rcv_size, rcv_name, timeout, notify)
void Arm64JitCallbacks::mach_msg_trap() {
    const bool overwrite = static_cast<int32_t>(jit_ptr->GetRegister(16)) == MACH_TRAP_MSG_OVERWRITE;
    auto* msg = host_pointer(jit_ptr->GetRegister(0));
    auto* receive_msg = overwrite ? host_pointer(jit_ptr->GetRegister(7)) : msg;
    const int32_t option = jit_ptr->GetRegister(1);
    int result;
    do {
        result = dserver_rpc_mach_msg_overwrite(msg, option, jit_ptr->GetRegister(2),
                jit_ptr->GetRegister(3), jit_ptr->GetRegister(4), jit_ptr->GetRegister(5),
                jit_ptr->GetRegister(6), receive_msg);
    } while (result == -EINTR && !(option & (0x40 | 0x400)));
    if (result == -EINTR)
        result = (option & 0x1) && (option & 0x40) ? 0x10000007 : 0x10004005;
    else if (result < 0) {
        fprintf(stderr, "arm64 JIT: mach_msg RPC failed: %d\n", result);
        result = 0x10000003; // MACH_SEND_INVALID_DEST
    }
    jit_ptr->SetRegister(0, static_cast<uint32_t>(result));
}

void Arm64JitCallbacks::mach_reply_port() {
    uint32_t port = 0;
    dserver_rpc_mach_reply_port(&port);
    jit_ptr->SetRegister(0, port);
}

void Arm64JitCallbacks::mach_thread_self() {
    uint32_t port = 0;
    dserver_rpc_thread_self_trap(&port);
    jit_ptr->SetRegister(0, port);
}

void Arm64JitCallbacks::mach_task_self() {
    uint32_t port = 0;
    dserver_rpc_task_self_trap(&port);
    jit_ptr->SetRegister(0, port);
}

void Arm64JitCallbacks::mach_host_self() {
    uint32_t port = 0;
    dserver_rpc_host_self_trap(&port);
    jit_ptr->SetRegister(0, port);
}

void Arm64JitCallbacks::vm_deallocate_trap() {
    uint64_t a[7];
    for (int i = 0; i < 7; i++)
        a[i] = jit_ptr->GetRegister(i);

    // vm_deallocate(task, addr, size)
    uint64_t addr = a[1];
    uint64_t size = a[2];

    const auto start = addr & ~uint64_t{4095};
    if (size > UINT64_MAX - (addr - start) - 4095) {
        jit_ptr->SetRegister(0, 4); // KERN_INVALID_ARGUMENT
        return;
    }
    const auto length = page_round(size + (addr - start));
    if (length && (!is_identity_mapping(start, length) ||
                   munmap(reinterpret_cast<void*>(start), length) != 0)) {
        jit_ptr->SetRegister(0, 4); // KERN_INVALID_ARGUMENT
        return;
    }
    if (length)
        remove_mapping(start, length);
    jit_ptr->SetRegister(0, 0); // KERN_SUCCESS
    jit_ptr->SetRegister(1, 0);
}

void Arm64JitCallbacks::vm_protect_trap() {
    uint64_t a[7];
    for (int i = 0; i < 7; i++)
        a[i] = jit_ptr->GetRegister(i);

    // vm_protect(task, addr, size, set_max, new_protection)
    uint64_t addr = a[1];
    uint64_t size = a[2];
    int prot = (int)a[4];

    int linux_prot = 0;
    if (prot & 0x1) linux_prot |= PROT_READ;
    if (prot & 0x2) linux_prot |= PROT_WRITE;
    if (prot & 0x4) linux_prot |= PROT_EXEC;

    mprotect((void*)(uintptr_t)addr, size, linux_prot);
    jit_ptr->SetRegister(0, 0); // KERN_SUCCESS
    jit_ptr->SetRegister(1, 0);
}

void Arm64JitCallbacks::vm_map_trap() {
    auto* output = guest_buffer(jit_ptr->GetRegister(1), sizeof(uint64_t));
    const auto size = jit_ptr->GetRegister(2);
    const bool allocate = static_cast<int32_t>(jit_ptr->GetRegister(16)) == MACH_TRAP_VM_ALLOCATE;
    const auto mask = allocate ? 0 : jit_ptr->GetRegister(3);
    const auto flags = jit_ptr->GetRegister(allocate ? 3 : 4);
    const auto protection = allocate ? PROT_READ | PROT_WRITE : jit_ptr->GetRegister(5) & 7;
    const auto alignment = mask + 1;
    if (!output || !size || size > UINT64_MAX - 4095 || !alignment || (mask & alignment)) {
        jit_ptr->SetRegister(0, 4); // KERN_INVALID_ARGUMENT
        return;
    }

    uint64_t hint;
    std::memcpy(&hint, output, sizeof(hint));
    const auto length = page_round(size);
    const bool anywhere = (flags & 1) != 0; // VM_FLAGS_ANYWHERE
    const auto padding = anywhere && alignment > 4096 ? alignment - 4096 : 0;
    if (length > UINT64_MAX - padding || (!anywhere && (hint & (mask | 4095)))) {
        jit_ptr->SetRegister(0, 4); // KERN_INVALID_ARGUMENT
        return;
    }
    int map_flags = MAP_ANONYMOUS | MAP_PRIVATE;
    if (!anywhere)
        map_flags |= MAP_FIXED_NOREPLACE;

    const auto mapped_length = length + padding;
    void* mapping = mmap(reinterpret_cast<void*>(hint), mapped_length, protection,
                         map_flags, -1, 0);
    if (mapping == MAP_FAILED) {
        jit_ptr->SetRegister(0, 3); // KERN_NO_SPACE
        return;
    }
    const auto base = reinterpret_cast<uintptr_t>(mapping);
    if (!anywhere && base != hint) {
        munmap(mapping, mapped_length);
        jit_ptr->SetRegister(0, 3); // KERN_NO_SPACE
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
    jit_ptr->SetRegister(0, 0);
}

void Arm64JitCallbacks::mach_absolute_time_trap() {
    jit_ptr->SetRegister(0, GetCNTPCT());
    jit_ptr->SetRegister(1, 0);
}

void Arm64JitCallbacks::thread_switch_trap() {
    // thread_switch(thread, option, time)
    sched_yield();
    jit_ptr->SetRegister(0, 0);
    jit_ptr->SetRegister(1, 0);
}

void Arm64JitCallbacks::task_get_special_port_trap() {
    uint64_t a[7];
    for (int i = 0; i < 7; i++)
        a[i] = jit_ptr->GetRegister(i);

    // task_get_special_port(task, which, *port)
    // which=1 -> TASK_KERNEL_PORT, which=2->TASK_HOST_PORT
    uint32_t which = (uint32_t)a[1];
    uint32_t port = 99; // dummy port
    
    uint8_t* port_ptr = host_pointer(a[2]);
    if (port_ptr) {
        uint32_t p = port;
        memcpy(port_ptr, &p, sizeof(p));
    }
    
    jit_ptr->SetRegister(0, 0); // KERN_SUCCESS
    jit_ptr->SetRegister(1, 0);
}

void Arm64JitCallbacks::task_set_special_port_trap() {
    jit_ptr->SetRegister(0, 0);
    jit_ptr->SetRegister(1, 0);
}

void Arm64JitCallbacks::pid_for_task_trap() {
    uint64_t a[7];
    for (int i = 0; i < 7; i++)
        a[i] = jit_ptr->GetRegister(i);

    uint32_t pid = (uint32_t)getpid();
    uint8_t* pid_ptr = host_pointer(a[1]);
    if (pid_ptr) {
        memcpy(pid_ptr, &pid, sizeof(pid));
    }
    
    jit_ptr->SetRegister(0, 0);
    jit_ptr->SetRegister(1, 0);
}

void Arm64JitCallbacks::task_name_for_pid_trap() {
    uint64_t a[7];
    for (int i = 0; i < 7; i++)
        a[i] = jit_ptr->GetRegister(i);

    // Use a dummy port
    uint32_t* port_out = (uint32_t*)host_pointer(a[2]);
    if (port_out) *port_out = 42;
    
    jit_ptr->SetRegister(0, 0);
    jit_ptr->SetRegister(1, 0);
}

void Arm64JitCallbacks::semaphore_signal_trap() {
    const int result = dserver_rpc_semaphore_signal(jit_ptr->GetRegister(0));
    jit_ptr->SetRegister(0, result < 0 ? 5 : result);
}

void Arm64JitCallbacks::semaphore_wait_trap() {
    const int result = dserver_rpc_semaphore_wait(jit_ptr->GetRegister(0));
    jit_ptr->SetRegister(0, result == -EINTR ? 14 : result < 0 ? 5 : result);
}

void Arm64JitCallbacks::semaphore_signal_all_trap() {
    const int result = dserver_rpc_semaphore_signal_all(jit_ptr->GetRegister(0));
    jit_ptr->SetRegister(0, result < 0 ? 5 : result);
}

void Arm64JitCallbacks::semaphore_wait_signal_trap() {
    const int result = dserver_rpc_semaphore_wait_signal(jit_ptr->GetRegister(0), jit_ptr->GetRegister(1));
    jit_ptr->SetRegister(0, result == -EINTR ? 14 : result < 0 ? 5 : result);
}

void Arm64JitCallbacks::bootstrap_register_trap() {
    jit_ptr->SetRegister(0, 0); // KERN_SUCCESS
    jit_ptr->SetRegister(1, 0);
}

// ============================================================================
// arm64_jit_create / run / destroy
// ============================================================================

struct arm64_jit_context* arm64_jit_create(const struct arm64_load_info* info) {
    if (!info || !info->mapped_header) {
        fprintf(stderr, "arm64_jit_create: no load info\n");
        return nullptr;
    }

    auto ctx = std::unique_ptr<struct arm64_jit_context>(new struct arm64_jit_context());
    fprintf(stderr, "arm64_jit_create: ctx allocated\n");

    // Register segments
    for (int i = 0; i < info->nsegments; i++) {
        const auto& seg = info->segments[i];
        if (seg.vmsize == 0) continue;
        ctx->callbacks.add_mapping(seg.vmaddr + info->slide, seg.vmsize,
            reinterpret_cast<uint8_t*>(seg.host_base));
    }

    // XNU ARM64 commpage fields used during libsyscall startup.
    constexpr uint64_t commpage_address = 0x0000000fffffc000ULL;
    ctx->commpage[0x01e] = 3;  // layout version
    ctx->commpage[0x022] = 1;  // configured CPUs
    ctx->commpage[0x025] = 12; // guest VM page shift
    ctx->commpage[0x034] = 1;  // active CPUs
    ctx->commpage[0x035] = 1;  // physical CPUs
    ctx->commpage[0x036] = 1;  // logical CPUs
    ctx->commpage[0x037] = 12; // kernel VM page shift
    ctx->callbacks.add_mapping(commpage_address, sizeof(ctx->commpage), ctx->commpage);

    // Register stack
    if (info->stack_host_addr && info->stack_alloc_size > 0) {
        ctx->callbacks.add_mapping(reinterpret_cast<uintptr_t>(info->stack_host_addr),
                                   info->stack_alloc_size,
                                   info->stack_host_addr);
    }

    for (char** strings : {info->argv, info->envp}) {
        for (char** item = strings; item && *item; ++item) {
            auto* host = reinterpret_cast<uint8_t*>(*item);
            ctx->callbacks.add_mapping(reinterpret_cast<uintptr_t>(host), std::strlen(*item) + 1, host);
        }
    }

    Dynarmic::A64::UserConfig config;
    config.callbacks = &ctx->callbacks;
    config.global_monitor = &ctx->address_space->monitor;
    ctx->callbacks.root_path = info->root_path ? info->root_path : "";
    config.unsafe_optimizations = true;
    config.code_cache_size = 256ULL * 1024 * 1024;
    config.tpidrro_el0 = &ctx->callbacks.tpidrro_el0;
    config.tpidr_el0 = &ctx->callbacks.tpidr_el0;
    config.enable_cycle_counting = false;
    config.cntfrq_el0 = 1000000000;
    config.wall_clock_cntpct = true;

    ctx->callbacks.set_entry(info->entry_point, info->stack_top);
    ctx->callbacks.context = ctx.get();

    fprintf(stderr, "arm64_jit_create: about to create Jit\n");
    ctx->jit.reset(new Dynarmic::A64::Jit(std::move(config)));
    ctx->callbacks.jit_ptr = ctx->jit.get();
    fprintf(stderr, "arm64_jit_create: Jit created\n");

    return ctx.release();
}

bool arm64_jit_run(struct arm64_jit_context* ctx) {
    if (!ctx) return false;
    ctx->callbacks.set_ticks_left(~0ULL);
    ctx->callbacks.clear_halt();
    ctx->jit->SetPC(ctx->callbacks.entry_pc());
    ctx->jit->SetSP(ctx->callbacks.entry_sp());

    // Set up x14 (TLS base, common in arm64e), x18 (platform register)
    // and other startup registers per ARM64 calling convention
    // x0 = argc, x1 = argv, x2 = envp, x3 = apple (not used for direct entry)
    
    fprintf(stderr, "arm64 JIT: launching with PC=0x%lx SP=0x%lx\n",
    		        (unsigned long)ctx->callbacks.entry_pc(),
    		        (unsigned long)ctx->callbacks.entry_sp());
    	fprintf(stderr, "arm64 JIT: about to call ctx->jit.Run()\n");
    if (getenv("DARLING_ARM64_SAMPLE")) {
        constexpr auto sample = Dynarmic::HaltReason::UserDefined3;
        std::mutex mutex;
        std::condition_variable wake;
        bool finished = false;
        std::thread sampler([&] {
            std::unique_lock lock(mutex);
            for (unsigned index = 0; index < 90; ++index) {
                if (wake.wait_for(lock, std::chrono::milliseconds(3007), [&] { return finished; }))
                    break;
                ctx->jit->HaltExecution(sample);
            }
        });
        while (ctx->jit->Run() == sample)
            ctx->callbacks.sample_guest();
        {
            std::lock_guard lock(mutex);
            finished = true;
        }
        wake.notify_one();
        sampler.join();
    } else {
        ctx->jit->Run();
    }
    	fprintf(stderr, "arm64 JIT: Run() returned\n");

    fprintf(stderr, "arm64 JIT: execution finished (halt_reason=%d)\n",
            static_cast<int>(ctx->callbacks.halt_reason()));
    return ctx->callbacks.halt_reason() == static_cast<Dynarmic::HaltReason>(0);
}

void arm64_jit_destroy(struct arm64_jit_context* ctx) { delete ctx; }

bool arm64_jit_register_hostcall_page(struct arm64_jit_context*,
                                       uint64_t, uint64_t) { return false; }
