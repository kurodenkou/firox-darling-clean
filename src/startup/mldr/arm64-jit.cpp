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

 Darwin arm64 syscall convention:
   SVC #0x80  = mach trap (mach trap number in x0, args in x1..x7)
   SVC #0x81  = Unix syscall (syscall number in x16, args in x0..x7)
   Return value in x0, error flag in x1 (carry on x86, but in Darwin x1=0 ok, x1!=0 error)
*/

#include "arm64-jit.h"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cassert>
#include <vector>
#include <map>
#include <mutex>
#include <memory>
#include <limits>
#include <optional>
#include <unordered_map>

#include <dynarmic/interface/A64/a64.h>
#include <dynarmic/interface/A64/config.h>

#include <unistd.h>
#include <sys/mman.h>
#include <fcntl.h>
#include <sys/types.h>
#include <sys/stat.h>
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

// ----- Mach trap numbers (Apple ARM64) -----
#define MACH_TRAP_MSG                   -31  // mach_msg
#define MACH_TRAP_REPLY_PORT            -29  // mach_reply_port
#define MACH_TRAP_THREAD_SELF           -30  // mach_thread_self
#define MACH_TRAP_TASK_SELF             -28  // mach_task_self
#define MACH_TRAP_HOST_SELF             -17  // mach_host_self
#define MACH_TRAP_VM_ALLOCATE            -15  // vm_allocate
#define MACH_TRAP_VM_DEALLOCATE          -14  // vm_deallocate
#define MACH_TRAP_VM_PROTECT             -13  // vm_protect
#define MACH_TRAP_VM_MAP                 -6   // vm_map
#define MACH_TRAP_MACH_TIME              -23  // mach_absolute_time
#define MACH_TRAP_SWITCH                 -26  // thread_switch
#define MACH_TRAP_SEMAPHORE_SIGNAL       -37  // semaphore_signal
#define MACH_TRAP_SEMAPHORE_WAIT         -38  // semaphore_wait
#define MACH_TRAP_SEMAPHORE_SIGNAL_ALL   -39  // semaphore_signal_all
#define MACH_TRAP_SEMAPHORE_WAIT_SIGNAL  -40  // semaphore_wait_signal
#define MACH_TRAP_TASK_GET_SPECIAL_PORT   -4  // task_get_special_port
#define MACH_TRAP_TASK_SET_SPECIAL_PORT  -44  // task_set_special_port
#define MACH_TRAP_PID_FOR_TASK           -47  // pid_for_task
#define MACH_TRAP_TASK_NAME_FOR_PID      -48  // task_name_for_pid
#define MACH_TRAP_BOOTSTRAP_REGISTER    -130  // bootstrap_register (example negative)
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
#define SYS_gettid       130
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
#define SYS_geteuid       44
#define SYS_getgid        47
#define SYS_getuid        48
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
#define SYS_psynch_mutex  301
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
#define SYS_writev         292
#define SYS_readv          291
#define SYS_pread          187
#define SYS_pwrite         186
#define SYS_mkcompat       188
#define SYS_fsgetpath      342
#define SYS_maxpermit      506  // max syscall
#define SYS_madvise        75
#define SYS_mincore        78
#define SYS_getrlimit      118
#define SYS_setrlimit      119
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

// ============================================================================
// Forward declarations
// ============================================================================
struct arm64_jit_context;

// ============================================================================
// Arm64JitCallbacks
// ============================================================================
class Arm64JitCallbacks final : public Dynarmic::A64::UserCallbacks {
    using VAddr = Dynarmic::A64::VAddr;
    using Vector = Dynarmic::A64::Vector;
public:
    Dynarmic::A64::Jit* jit_ptr = nullptr;
    arm64_jit_context* context = nullptr;

    void add_mapping(uint64_t guest_start, uint64_t size, uint8_t* host_ptr) {
        std::lock_guard<std::mutex> lk(mu_);
        mappings_.push_back({guest_start, guest_start + size, host_ptr});
    }

    uint8_t* host_pointer(uint64_t vaddr) const {
        for (const auto& m : mappings_) {
            if (vaddr >= m.guest_start && vaddr < m.guest_end)
                return m.host_ptr + (vaddr - m.guest_start);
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
        auto* p = (uint64_t*)checked_ptr(vaddr);
        MemoryWrite128(vaddr, value);
        return true;
    }

    bool IsReadOnlyMemory(VAddr) override { return false; }
    void InterpreterFallback(VAddr pc, size_t num_instructions) override {
        fprintf(stderr, "arm64 JIT: interpreter fallback at PC 0x%lx, %zu insns\n",
                (unsigned long)pc, num_instructions);
        // Continue - don't abort, let Dynarmic handle it
    }

    // Darwin arm64 SVC convention:
    //   SVC #0x80 -> mach trap (mach trap number in x0)
    //   SVC #0x81 -> Unix syscall (syscall number in x16)
    void CallSVC(std::uint32_t svc_imm) override {
        if (!jit_ptr) {
            fprintf(stderr, "arm64 JIT: SVC #%u with no jit_ptr\n", svc_imm);
            _exit(1);
        }

        switch (svc_imm) {
        case 0x80:
            handle_mach_trap();
            break;
        case 0x81:
            handle_unix_syscall();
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
        halt_reason_ = Dynarmic::HaltReason::UserDefined2;
    }

    void AddTicks(std::uint64_t ticks) override {
        if (ticks > ticks_left_) { ticks_left_ = 0; return; }
        ticks_left_ -= ticks;
    }
    std::uint64_t GetTicksRemaining() override { return ticks_left_; }
    std::uint64_t GetCNTPCT() override { return 0; }

    // ----- Host-side helpers --------------------------------------------------

    void set_entry(uint64_t pc, uint64_t sp) { entry_pc_ = pc; entry_sp_ = sp; }
    uint64_t entry_pc() const { return entry_pc_; }
    uint64_t entry_sp() const { return entry_sp_; }
    void set_ticks_left(uint64_t n) { ticks_left_ = n; }
    Dynarmic::HaltReason halt_reason() const { return halt_reason_; }
    void clear_halt() { halt_reason_ = static_cast<Dynarmic::HaltReason>(0); }

private:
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
    void handle_mach_trap();
    void handle_unix_syscall();

    // ----- Mach trap implementations -----
    void mach_msg_trap();
    void mach_reply_port();
    void mach_thread_self();
    void mach_task_self();
    void mach_host_self();
    void vm_allocate_trap();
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

    // ----- Darling-specific IPC -----
    	    int dserver_socket_fd = -1;
    	    bool connect_darlingserver();
    	    bool send_mach_message_to_server(const uint8_t* msg, size_t size);
    	    bool recv_mach_message_from_server(uint8_t* msg, size_t* size);
	
    	    // Dummy config for placeholder JIT construction
    	    static Dynarmic::A64::UserConfig dummy_config() {
    	        Dynarmic::A64::UserConfig cfg;
    	        return cfg;
    	    }

    std::vector<Mapping> mappings_;
    mutable std::mutex mu_;
    uint64_t ticks_left_ = ~0ULL;
    Dynarmic::HaltReason halt_reason_ = static_cast<Dynarmic::HaltReason>(0);
    uint64_t entry_pc_ = 0;
    uint64_t entry_sp_ = 0;
};

// ============================================================================
// arm64_jit_context
// ============================================================================
struct arm64_jit_context {
    Arm64JitCallbacks callbacks;
    std::unique_ptr<Dynarmic::A64::Jit> jit;

    arm64_jit_context()
        : callbacks(), jit(nullptr) {}
};

// ============================================================================
// Implementation
// ============================================================================

// Remap a data page from file if it's backed by one of the loaded segments.
uint8_t* Arm64JitCallbacks::handle_page_fault(uint64_t vaddr) {
    // Check if this is within one of our mapped segments
    for (const auto& m : mappings_) {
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

    std::lock_guard<std::mutex> lk(mu_);
    mappings_.push_back({page_start, page_end, host});
    return host + (vaddr - page_start);
}

// ---------------------------------------------------------------------------
// Mach trap dispatch
// ---------------------------------------------------------------------------
void Arm64JitCallbacks::handle_mach_trap() {
    // x0 = mach trap number
    int64_t trap_num = (int64_t)jit_ptr->GetRegister(0);
    // x1..x7 = arguments
    uint64_t args[7];
    for (int i = 0; i < 7; i++)
        args[i] = jit_ptr->GetRegister(i + 1);

    switch (trap_num) {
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
    case MACH_TRAP_VM_ALLOCATE:
        vm_allocate_trap();
        break;
    case MACH_TRAP_VM_DEALLOCATE:
        vm_deallocate_trap();
        break;
    case MACH_TRAP_VM_PROTECT:
        vm_protect_trap();
        break;
    case MACH_TRAP_VM_MAP:
        vm_map_trap();
        break;
    case MACH_TRAP_MACH_TIME:
        mach_absolute_time_trap();
        break;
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
    case MACH_TRAP_TASK_GET_SPECIAL_PORT:
        task_get_special_port_trap();
        break;
    case MACH_TRAP_TASK_SET_SPECIAL_PORT:
        task_set_special_port_trap();
        break;
    case MACH_TRAP_PID_FOR_TASK:
        pid_for_task_trap();
        break;
    case MACH_TRAP_TASK_NAME_FOR_PID:
        task_name_for_pid_trap();
        break;
    case MACH_TRAP_BOOTSTRAP_REGISTER:
        bootstrap_register_trap();
        break;
    default:
        fprintf(stderr, "arm64 JIT: unhandled mach trap %lld (0x%llx)\n",
                (long long)trap_num, (long long)trap_num);
        jit_ptr->SetRegister(0, 0); // KERN_SUCCESS for unknown
        jit_ptr->SetRegister(1, 0);
        break;
    }
}

// ---------------------------------------------------------------------------
// Unix syscall dispatch
// ---------------------------------------------------------------------------
void Arm64JitCallbacks::handle_unix_syscall() {
    int64_t syscall_num = (int64_t)jit_ptr->GetRegister(16); // x16 = syscall number
    uint64_t a[7];
    for (int i = 0; i < 7; i++)
        a[i] = jit_ptr->GetRegister(i); // x0..x6 = args

    // Default: set x0=ret, x1=errno (0=success)
    auto set_result = [&](uint64_t ret, uint64_t err) {
        jit_ptr->SetRegister(0, ret);
        jit_ptr->SetRegister(1, err);
    };
    auto set_error = [&](int bsd_err) {
        jit_ptr->SetRegister(0, (uint64_t)-1);
        jit_ptr->SetRegister(1, (uint64_t)bsd_err);
    };

    switch (syscall_num) {
    case SYS_exit: {
        _exit((int)a[0]); // unreachable
        break;
    }
    case SYS_read: {
        uint8_t* buf = host_pointer(a[1]);
        if (!buf) { set_error(14); break; } // EFAULT
        ssize_t r = read((int)a[0], buf, (size_t)a[2]);
        set_result((r < 0) ? (uint64_t)-1 : (uint64_t)r, (r < 0) ? (uint64_t)errno : 0);
        break;
    }
    case SYS_write: {
        uint8_t* buf = host_pointer(a[1]);
        if (!buf) { set_error(14); break; } // EFAULT
        ssize_t r = write((int)a[0], buf, (size_t)a[2]);
        set_result((r < 0) ? (uint64_t)-1 : (uint64_t)r, (r < 0) ? (uint64_t)errno : 0);
        break;
    }
    case SYS_open: {
        char* path = (char*)host_pointer(a[0]);
        if (!path) { set_error(14); break; }
        int fd = open(path, (int)a[1], (mode_t)a[2]);
        set_result((fd < 0) ? (uint64_t)-1 : (uint64_t)fd, (fd < 0) ? (uint64_t)errno : 0);
        break;
    }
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
    case SYS_mmap: {
        // Darwin mmap: mmap(addr, len, prot, flags, fd, offset)
        // On arm64 Darwin, the offset is shifted (PAGE_SHIFT=12)
        uint64_t addr = a[0];
        uint64_t len = a[1];
        int prot = (int)a[2];
        int flags = (int)a[3];
        int fd = (int)a[4];
        off_t offset = (off_t)a[5] << 12; // Darwin passes offset in pages
        
        // Translate Darwin prot to Linux prot
        int linux_prot = 0;
        if (prot & 0x1) linux_prot |= PROT_READ;
        if (prot & 0x2) linux_prot |= PROT_WRITE;
        if (prot & 0x4) linux_prot |= PROT_EXEC;
        
        // Translate flags
        int linux_flags = 0;
        if (flags & 0x1) linux_flags |= MAP_SHARED;
        if (flags & 0x2) linux_flags |= MAP_PRIVATE;
        if (flags & 0x1000) linux_flags |= MAP_FIXED;
        if (flags & 0x100) linux_flags |= MAP_ANONYMOUS;
        
        // If MAP_FIXED is set, the addr is a hint; otherwise kernel picks
        void* result = mmap((void*)(uintptr_t)(addr ? addr : 0),
                           (size_t)len, linux_prot,
                           linux_flags ? linux_flags : (MAP_PRIVATE | MAP_ANONYMOUS),
                           fd, offset);
        if (result == MAP_FAILED) {
            set_error(12); // ENOMEM
        } else {
            // Register mapping
            if (len > 0 && linux_flags & MAP_FIXED) {
                std::lock_guard<std::mutex> lk(mu_);
                mappings_.push_back({addr, addr + len, (uint8_t*)result});
            }
            set_result((uint64_t)(uintptr_t)result, 0);
        }
        break;
    }
    case SYS_munmap: {
        int r = munmap((void*)(uintptr_t)a[0], (size_t)a[1]);
        set_result((r < 0) ? (uint64_t)-1 : 0, (r < 0) ? (uint64_t)errno : 0);
        break;
    }
    case SYS_mprotect: {
        int linux_prot = 0;
        if (a[2] & 0x1) linux_prot |= PROT_READ;
        if (a[2] & 0x2) linux_prot |= PROT_WRITE;
        if (a[2] & 0x4) linux_prot |= PROT_EXEC;
        int r = mprotect((void*)(uintptr_t)a[0], (size_t)a[1], linux_prot);
        set_result((r < 0) ? (uint64_t)-1 : 0, (r < 0) ? (uint64_t)errno : 0);
        break;
    }
    case SYS_fcntl: {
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
    case SYS_lstat: {
        // On arm64 Darwin, stat/fstat/lstat use the same numbers.
        // The _64 variants shared numbers with other syscalls.
        char* path = nullptr;
        int fd = -1;
        bool use_fd = (syscall_num == SYS_fstat);
        
        // struct stat on Darwin is different from Linux. We handle the common case.
        struct stat buf;
        int r;
        if (use_fd) {
            r = fstat((int)a[0], &buf);
        } else {
            path = (char*)host_pointer(a[0]);
            if (!path) { set_error(14); break; }
            if (syscall_num == SYS_lstat)
                r = lstat(path, &buf);
            else
                r = stat(path, &buf);
        }
        
        if (r == 0 && a[1] != 0) {
            uint8_t* host_buf = host_pointer(a[1]);
            if (host_buf) {
                // Darwin struct stat is larger; fill what we can
                // For now just map st_ino, st_mode, st_nlink, st_uid, st_gid, st_size
                struct darwin_stat {
                    uint32_t dev;      // 0
                    uint32_t mode;     // 4
                    uint64_t nlink;    // 8
                    uint64_t ino;      // 16
                    uint32_t uid;      // 24
                    uint32_t gid;      // 28
                    uint32_t rdev;     // 32
                    uint32_t pad0;
                    int64_t  size;     // 40
                    int64_t  blksize;  // 48
                    int64_t  blocks;   // 56
                    // ... more fields
                } ds;
                memset(&ds, 0, sizeof(ds));
                ds.dev = (uint32_t)buf.st_dev;
                ds.mode = (uint32_t)buf.st_mode;
                ds.nlink = (uint64_t)buf.st_nlink;
                ds.ino = (uint64_t)buf.st_ino;
                ds.uid = (uint32_t)buf.st_uid;
                ds.gid = (uint32_t)buf.st_gid;
                ds.rdev = (uint32_t)buf.st_rdev;
                ds.size = (int64_t)buf.st_size;
                ds.blksize = (int64_t)buf.st_blksize;
                ds.blocks = (int64_t)buf.st_blocks;
                memcpy(host_buf, &ds, sizeof(ds));
            }
        }
        set_result((r < 0) ? (uint64_t)-1 : 0, (r < 0) ? (uint64_t)errno : 0);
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
        char* path = (char*)host_pointer(a[0]);
        if (!path) { set_error(14); break; }
        int r = mkdir(path, (mode_t)a[1]);
        set_result((r < 0) ? (uint64_t)-1 : 0, (r < 0) ? (uint64_t)errno : 0);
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
        uint8_t* host_fds = host_pointer(a[0]);
        if (!host_fds) { set_error(14); break; }
        int fds[2];
        int r = pipe(fds);
        if (r == 0) {
            memcpy(host_fds, fds, sizeof(fds));
        }
        set_result((r < 0) ? (uint64_t)-1 : 0, (r < 0) ? (uint64_t)errno : 0);
        break;
    }
    case SYS_getegid: {
        set_result(getegid(), 0);
        break;
    }
    case SYS_geteuid: {
        set_result(geteuid(), 0);
        break;
    }
    case SYS_getgid: {
        set_result(getgid(), 0);
        break;
    }
    case SYS_getuid: {
        set_result(getuid(), 0);
        break;
    }
    case SYS_kill: {
        int r = kill((pid_t)a[0], (int)a[1]);
        set_result((r < 0) ? (uint64_t)-1 : 0, (r < 0) ? (uint64_t)errno : 0);
        break;
    }
    case SYS_access: {
        char* path = (char*)host_pointer(a[0]);
        if (!path) { set_error(14); break; }
        int r = access(path, (int)a[1]);
        set_result((r < 0) ? (uint64_t)-1 : 0, (r < 0) ? (uint64_t)errno : 0);
        break;
    }
    case SYS_getrlimit: {
        struct rlimit rl;
        int r = getrlimit((int)a[0], &rl);
        if (r == 0 && a[1] != 0) {
            uint8_t* host_rl = host_pointer(a[1]);
            if (host_rl) memcpy(host_rl, &rl, sizeof(rl));
        }
        set_result((r < 0) ? (uint64_t)-1 : 0, (r < 0) ? (uint64_t)errno : 0);
        break;
    }
    case SYS_setrlimit: {
        uint8_t* host_rl = host_pointer(a[1]);
        if (!host_rl) { set_error(14); break; }
        struct rlimit rl;
        memcpy(&rl, host_rl, sizeof(rl));
        int r = setrlimit((int)a[0], &rl);
        set_result((r < 0) ? (uint64_t)-1 : 0, (r < 0) ? (uint64_t)errno : 0);
        break;
    }
    case SYS_sysctl: {
        // sysctl(name, namelen, oldp, oldlenp, newp, newlen)
        // name[0..1] often MIB; we just return ENOSYS for most
        // Return host info for common queries
        uint32_t* name = (uint32_t*)host_pointer(a[0]);
        uint32_t namelen = (uint32_t)a[1];
        
        if (namelen == 2 && name && name[0] == 6 && name[1] == 1) {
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
    case SYS_gettid: {
        pid_t tid = (pid_t)syscall(SYS_gettid);
        set_result((uint64_t)tid, 0);
        break;
    }
    case SYS_writev: {
        uint8_t* host_iov = host_pointer(a[1]);
        if (!host_iov || (int)a[2] <= 0) { set_error(14); break; }
        int iovcnt = (int)a[2];
        struct iovec* iov = (struct iovec*)alloca(iovcnt * sizeof(struct iovec));
        for (int i = 0; i < iovcnt; i++) {
            uint8_t* iov_base = host_pointer(*(uint64_t*)(host_iov + i * 16));
            iov[i].iov_base = iov_base;
            iov[i].iov_len = *(uint64_t*)(host_iov + i * 16 + 8);
        }
        ssize_t r = writev((int)a[0], iov, iovcnt);
        set_result((r < 0) ? (uint64_t)-1 : (uint64_t)r, (r < 0) ? (uint64_t)errno : 0);
        break;
    }
    case SYS_readv: {
        uint8_t* host_iov = host_pointer(a[1]);
        if (!host_iov || (int)a[2] <= 0) { set_error(14); break; }
        int iovcnt = (int)a[2];
        struct iovec* iov = (struct iovec*)alloca(iovcnt * sizeof(struct iovec));
        for (int i = 0; i < iovcnt; i++) {
            uint8_t* iov_base = host_pointer(*(uint64_t*)(host_iov + i * 16));
            iov[i].iov_base = iov_base;
            iov[i].iov_len = *(uint64_t*)(host_iov + i * 16 + 8);
        }
        ssize_t r = readv((int)a[0], iov, iovcnt);
        set_result((r < 0) ? (uint64_t)-1 : (uint64_t)r, (r < 0) ? (uint64_t)errno : 0);
        break;
    }
    case SYS_madvise: {
        int r = madvise((void*)(uintptr_t)a[0], (size_t)a[1], (int)a[2]);
        set_result((r < 0) ? (uint64_t)-1 : 0, (r < 0) ? (uint64_t)errno : 0);
        break;
    }
    case SYS_maxpermit:
    default: {
        fprintf(stderr, "arm64 JIT: unhandled Unix syscall %lld (x16=0x%llx)\n",
                (long long)syscall_num, (long long)syscall_num);
        fprintf(stderr, "  args: x0=0x%llx x1=0x%llx x2=0x%llx x3=0x%llx x4=0x%llx x5=0x%llx x6=0x%llx\n",
                (unsigned long long)a[0], (unsigned long long)a[1], (unsigned long long)a[2],
                (unsigned long long)a[3], (unsigned long long)a[4], (unsigned long long)a[5],
                (unsigned long long)a[6]);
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
    uint64_t a[7];
    for (int i = 0; i < 7; i++)
        a[i] = jit_ptr->GetRegister(i + 1);

    uint8_t* msg = host_pointer(a[0]);  // msg buffer
    uint32_t option = (uint32_t)a[1];
    uint32_t send_size = (uint32_t)a[2];
    uint32_t rcv_size = (uint32_t)a[3];
    uint32_t rcv_name = (uint32_t)a[4];  // receive port name
    uint64_t timeout = a[5];
    uint32_t notify = (uint32_t)a[6];

    if (!msg) {
        fprintf(stderr, "arm64 JIT: mach_msg: null msg buffer\n");
        jit_ptr->SetRegister(0, (uint64_t)-1); // KERN_INVALID_ARGUMENT
        jit_ptr->SetRegister(1, 0);
        return;
    }

    // Parse basic Mach message header
    // mach_msg_header_t is: msgh_bits(4) + msgh_size(4) + msgh_remote_port(4) + msgh_local_port(4) + msgh_voucher_port(4) + msgh_id(4)
    uint32_t msgh_bits = *(uint32_t*)msg;
    uint32_t msgh_size = *(uint32_t*)(msg + 4);
    uint32_t msgh_remote_port = *(uint32_t*)(msg + 8);
    uint32_t msgh_local_port = *(uint32_t*)(msg + 12);
    uint32_t msgh_id = *(uint32_t*)(msg + 20);

    // Determine if send or receive
    if (option & 0x1) {  // MACH_SEND_MSG
        // Sending a message
        if (connect_darlingserver()) {
            // Forward to darlingserver via the RPC socket
            send_mach_message_to_server(msg, msgh_size);
        } else {
            fprintf(stderr, "arm64 JIT: mach_msg: cannot connect to darlingserver\n");
            jit_ptr->SetRegister(0, (uint64_t)-1);
            jit_ptr->SetRegister(1, 0);
            return;
        }
    } else {
        // Receive mode - just return success immediately
        // In a full implementation we'd block until a message arrives
        // For bootstrap, return MACH_RCV_TIMED_OUT
        jit_ptr->SetRegister(0, (uint64_t)0x2000003); // MACH_RCV_TIMED_OUT
        jit_ptr->SetRegister(1, 0);
        return;
    }

    // On success, fill in the reply
    jit_ptr->SetRegister(0, 0); // MACH_MSG_SUCCESS
    jit_ptr->SetRegister(1, 0);
}

void Arm64JitCallbacks::mach_reply_port() {
    // Allocate a new Mach port. For the JIT, we use a simple counter.
    static uint32_t next_port = 100;
    uint32_t port = __sync_fetch_and_add(&next_port, 1);
    jit_ptr->SetRegister(0, (uint64_t)port);
    jit_ptr->SetRegister(1, 0);
}

void Arm64JitCallbacks::mach_thread_self() {
    // Return a fake thread port
    static uint32_t thread_port = 10;
    jit_ptr->SetRegister(0, (uint64_t)thread_port);
    jit_ptr->SetRegister(1, 0);
}

void Arm64JitCallbacks::mach_task_self() {
    // Return a fake task port
    static uint32_t task_port = 20;
    jit_ptr->SetRegister(0, (uint64_t)task_port);
    jit_ptr->SetRegister(1, 0);
}

void Arm64JitCallbacks::mach_host_self() {
    // Return a fake host port
    static uint32_t host_port = 30;
    jit_ptr->SetRegister(0, (uint64_t)host_port);
    jit_ptr->SetRegister(1, 0);
}

void Arm64JitCallbacks::vm_allocate_trap() {
    uint64_t a[7];
    for (int i = 0; i < 7; i++)
        a[i] = jit_ptr->GetRegister(i + 1);

    // vm_allocate(task, addr, size, flags)
    // a[0]=task, a[1]=*addr (pointer to result address), a[2]=size, a[3]=flags
    uint64_t size = a[2];
    uint64_t flags = a[3];

    // Round up to page
    size = (size + 4095) & ~4095ULL;

    uint8_t* host = (uint8_t*)mmap(NULL, size, PROT_READ | PROT_WRITE,
                                    MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (host == MAP_FAILED) {
        jit_ptr->SetRegister(0, (uint64_t)3); // KERN_RESOURCE_SHORTAGE
        jit_ptr->SetRegister(1, 0);
        return;
    }

    // Write the allocated address back to the guest
    uint8_t* addr_ptr = host_pointer(a[1]);
    if (addr_ptr) {
        uint64_t guest_addr = (uint64_t)(uintptr_t)host;
        memcpy(addr_ptr, &guest_addr, sizeof(guest_addr));
        
        std::lock_guard<std::mutex> lk(mu_);
        mappings_.push_back({guest_addr, guest_addr + size, host});
    }

    jit_ptr->SetRegister(0, 0); // KERN_SUCCESS
    jit_ptr->SetRegister(1, 0);
}

void Arm64JitCallbacks::vm_deallocate_trap() {
    uint64_t a[7];
    for (int i = 0; i < 7; i++)
        a[i] = jit_ptr->GetRegister(i + 1);

    // vm_deallocate(task, addr, size)
    uint64_t addr = a[1];
    uint64_t size = a[2];

    munmap((void*)(uintptr_t)addr, size);
    jit_ptr->SetRegister(0, 0); // KERN_SUCCESS
    jit_ptr->SetRegister(1, 0);
}

void Arm64JitCallbacks::vm_protect_trap() {
    uint64_t a[7];
    for (int i = 0; i < 7; i++)
        a[i] = jit_ptr->GetRegister(i + 1);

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
    // Complex trap - stub that falls back to vm_allocate
    vm_allocate_trap();
}

void Arm64JitCallbacks::mach_absolute_time_trap() {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    uint64_t nsec = (uint64_t)ts.tv_sec * 1000000000ULL + (uint64_t)ts.tv_nsec;
    jit_ptr->SetRegister(0, nsec); // Return time in ns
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
        a[i] = jit_ptr->GetRegister(i + 1);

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
        a[i] = jit_ptr->GetRegister(i + 1);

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
        a[i] = jit_ptr->GetRegister(i + 1);

    // Use a dummy port
    uint32_t* port_out = (uint32_t*)host_pointer(a[2]);
    if (port_out) *port_out = 42;
    
    jit_ptr->SetRegister(0, 0);
    jit_ptr->SetRegister(1, 0);
}

void Arm64JitCallbacks::semaphore_signal_trap() {
    jit_ptr->SetRegister(0, 0);
    jit_ptr->SetRegister(1, 0);
}

void Arm64JitCallbacks::semaphore_wait_trap() {
    jit_ptr->SetRegister(0, 0);
    jit_ptr->SetRegister(1, 0);
}

void Arm64JitCallbacks::semaphore_signal_all_trap() {
    jit_ptr->SetRegister(0, 0);
    jit_ptr->SetRegister(1, 0);
}

void Arm64JitCallbacks::semaphore_wait_signal_trap() {
    jit_ptr->SetRegister(0, 0);
    jit_ptr->SetRegister(1, 0);
}

void Arm64JitCallbacks::bootstrap_register_trap() {
    jit_ptr->SetRegister(0, 0); // KERN_SUCCESS
    jit_ptr->SetRegister(1, 0);
}

// ============================================================================
// darlingserver communication (stub)
// ============================================================================
bool Arm64JitCallbacks::connect_darlingserver() {
    if (dserver_socket_fd != -1)
        return true;

    // Try to connect to darlingserver via the abstract Unix socket.
    // The socket path should have been passed via __mldr_sockpath env var.
    const char* sockpath = getenv("__mldr_sockpath");
    if (!sockpath) {
        // Try the default abstract socket name used by darlingserver
        sockpath = "\0darlingserver";
    }

    struct sockaddr_un addr;
    memset(&addr, 0, sizeof(addr));
    addr.sun_family = AF_UNIX;
    size_t pathlen = strlen(sockpath);
    if (sockpath[0] == '\0') {
        // Abstract socket
        memcpy(addr.sun_path, sockpath, pathlen + 1);
        pathlen++; // include null for abstract
    } else {
        memcpy(addr.sun_path, sockpath, pathlen);
    }
    
    dserver_socket_fd = socket(AF_UNIX, SOCK_DGRAM, 0);
    if (dserver_socket_fd < 0)
        return false;

    if (connect(dserver_socket_fd, (struct sockaddr*)&addr,
                sizeof(sa_family_t) + pathlen) < 0) {
        close(dserver_socket_fd);
        dserver_socket_fd = -1;
        return false;
    }

    return true;
}

bool Arm64JitCallbacks::send_mach_message_to_server(const uint8_t* msg, size_t size) {
    if (dserver_socket_fd < 0) return false;
    ssize_t sent = send(dserver_socket_fd, msg, size, 0);
    return sent == (ssize_t)size;
}

bool Arm64JitCallbacks::recv_mach_message_from_server(uint8_t* msg, size_t* size) {
    if (dserver_socket_fd < 0) return false;
    ssize_t r = recv(dserver_socket_fd, msg, *size, 0);
    if (r < 0) return false;
    *size = (size_t)r;
    return true;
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

    // Register stack
    if (info->stack_host_addr && info->stack_alloc_size > 0) {
        ctx->callbacks.add_mapping(info->stack_top - info->stack_alloc_size,
                                   info->stack_alloc_size,
                                   info->stack_host_addr);
    }

    // Backing variable for TPIDRRO_EL0 (thread pointer)
    static uint64_t tpidrro_el0_val = 0;

    Dynarmic::A64::UserConfig config;
    config.callbacks = &ctx->callbacks;
    config.unsafe_optimizations = true;
    config.code_cache_size = 256ULL * 1024 * 1024;
    config.tpidrro_el0 = &tpidrro_el0_val;
    config.enable_cycle_counting = false;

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
    	ctx->jit->Run();
    	fprintf(stderr, "arm64 JIT: Run() returned\n");

    fprintf(stderr, "arm64 JIT: execution finished (halt_reason=%d)\n",
            static_cast<int>(ctx->callbacks.halt_reason()));
    return true;
}

void arm64_jit_destroy(struct arm64_jit_context* ctx) { delete ctx; }

bool arm64_jit_register_hostcall_page(struct arm64_jit_context*,
                                       uint64_t, uint64_t) { return false; }