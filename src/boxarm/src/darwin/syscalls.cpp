// Darwin trap dispatch and the stand-alone Linux backend.
//
// Darwin arm64 convention: `svc #0x80`, number in x16, args in x0..x7.
//   x16 > 0  BSD syscall; on error carry is set and x0 = errno
//   x16 < 0  Mach trap; returns kern_return_t in x0, flags untouched
//   x16 == 0 indirect syscall(2): real number in x0, args shifted by one

#include "darwin/syscalls.h"

#include <fcntl.h>
#include <signal.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/random.h>
#include <sys/syscall.h>
#include <sys/time.h>
#include <termios.h>
#include <time.h>
#include <unistd.h>

#include <cerrno>
#include <cinttypes>
#include <cstring>

#include "cpu/cpu.h"
#include "darwin/abi.h"
#include "darwin/process.h"
#include "log.h"

namespace boxarm {

namespace {

constexpr int kDarwinENOSYS = 78;

namespace dw {
constexpr int D_MAP_SHARED = 0x1, D_MAP_PRIVATE = 0x2, D_MAP_FIXED = 0x10, D_MAP_NORESERVE = 0x40,
              D_MAP_ANON = 0x1000;
}  // namespace dw

int map_flags_to_linux(int f) {
    int out = 0;
    if (f & dw::D_MAP_SHARED) out |= MAP_SHARED;
    if (f & dw::D_MAP_PRIVATE) out |= MAP_PRIVATE;
    if (f & dw::D_MAP_FIXED) out |= MAP_FIXED;
    if (f & dw::D_MAP_NORESERVE) out |= MAP_NORESERVE;
    if (f & dw::D_MAP_ANON) out |= MAP_ANONYMOUS;
    // MAP_JIT (0x800): guest code never runs natively, nothing to do.
    return out;
}

// The guest never executes host pages; PROT_EXEC on the host would only
// widen the attack surface.
int prot_to_linux(int p) { return p & (PROT_READ | PROT_WRITE); }

BsdResult from_linux(long r) {
    if (r < 0) return BsdResult::err(darwin_errno(errno));
    return BsdResult::ok(static_cast<uint64_t>(r));
}

const char* gstr(uint64_t p) { return reinterpret_cast<const char*>(p); }

// --- Mach --------------------------------------------------------------------

constexpr uint64_t KERN_SUCCESS = 0, KERN_NO_SPACE = 3, KERN_INVALID_ARGUMENT = 4, KERN_FAILURE = 5;
constexpr uint64_t MACH_SEND_INVALID_DEST = 0x10000003;
constexpr uint32_t kTaskSelfPort = 0x103, kHostSelfPort = 0x203, kThreadSelfPort = 0x303;
uint32_t g_next_reply_port = 0x1003;

}  // namespace

int darwin_errno(int linux_errno) { return darwin::errno_from_linux(linux_errno); }

void dispatch_svc(Process& proc, SyscallBackend& backend, Cpu& cpu, uint32_t imm) {
    if (imm != 0x80) {
        BOXARM_ERROR("svc #%#x at %#" PRIx64 " is not a Darwin trap", imm, cpu.pc() - 4);
        cpu.dump_state();
        fatal("bad svc");
    }

    int64_t number = static_cast<int64_t>(cpu.reg(16));
    uint64_t args[8];
    for (int i = 0; i < 8; i++) args[i] = cpu.reg(i);

    if (number < 0) {
        const uint64_t kr = backend.mach_trap(proc, cpu, static_cast<int>(number), args);
        strace("mach_trap(%" PRId64 ", %#" PRIx64 ", %#" PRIx64 ", %#" PRIx64 ") = %#" PRIx64, number, args[0],
               args[1], args[2], kr);
        cpu.set_reg(0, kr);
        return;
    }

    if (number == 0) {  // syscall(number, ...)
        number = static_cast<int64_t>(args[0]);
        for (int i = 0; i < 7; i++) args[i] = args[i + 1];
        args[7] = 0;
    }

    const BsdResult r = backend.bsd(proc, cpu, static_cast<int>(number), args);
    strace("bsd(%" PRId64 ", %#" PRIx64 ", %#" PRIx64 ", %#" PRIx64 ") = %s%#" PRIx64, number, args[0], args[1],
           args[2], r.error ? "errno " : "", r.x0);
    cpu.set_reg(0, r.x0);
    if (r.set_x1) cpu.set_reg(1, r.x1);
    cpu.set_carry(r.error);
}

BsdResult LinuxBackend::bsd(Process& proc, Cpu& cpu, int number, const uint64_t* a) {
    switch (number) {
    case 1:  // exit
        proc.request_exit(static_cast<int>(a[0]), cpu);
        return BsdResult::ok(0);

    case 3:    // read
    case 396:  // read_nocancel
        return from_linux(::read(int(a[0]), reinterpret_cast<void*>(a[1]), a[2]));

    case 4:    // write
    case 397:  // write_nocancel
        return from_linux(::write(int(a[0]), reinterpret_cast<const void*>(a[1]), a[2]));

    case 5:    // open
    case 398:  // open_nocancel
        return from_linux(::open(gstr(a[0]), darwin::open_flags_to_linux(int(a[1])), mode_t(a[2])));

    case 463:  // openat
        return from_linux(::openat(darwin::at_fd_to_linux(int64_t(a[0])), gstr(a[1]), darwin::open_flags_to_linux(int(a[2])), mode_t(a[3])));

    case 6:    // close
    case 399:  // close_nocancel
        return from_linux(::close(int(a[0])));

    case 20: return BsdResult::ok(::getpid());
    case 39: return BsdResult::ok(::getppid());
    case 24: return BsdResult::ok(::getuid());
    case 25: return BsdResult::ok(::geteuid());
    case 47: return BsdResult::ok(::getgid());
    case 43: return BsdResult::ok(::getegid());
    case 327: return BsdResult::ok(0);  // issetugid

    case 10:  // unlink
        return from_linux(::unlink(gstr(a[0])));

    case 33:  // access
        return from_linux(::access(gstr(a[0]), int(a[1])));

    case 37:  // kill
        return from_linux(::kill(pid_t(a[0]), darwin::signal_to_linux(int(a[1]))));

    case 54: {  // ioctl
        const int fd = int(a[0]);
        switch (a[1]) {
        case darwin::kTiocgwinsz: return from_linux(::ioctl(fd, TIOCGWINSZ, reinterpret_cast<void*>(a[2])));
        case darwin::kTiocgeta: {
            struct termios t;
            if (::tcgetattr(fd, &t) != 0) return BsdResult::err(darwin_errno(errno));
            darwin::termios_from_linux(t, *reinterpret_cast<darwin::Termios*>(a[2]));
            return BsdResult::ok(0);
        }
        case darwin::kTiocseta:
        case darwin::kTiocsetaw:
        case darwin::kTiocsetaf: {
            struct termios t;
            if (::tcgetattr(fd, &t) != 0) return BsdResult::err(darwin_errno(errno));
            darwin::termios_to_linux(*reinterpret_cast<const darwin::Termios*>(a[2]), t);
            const int act = a[1] == darwin::kTiocseta ? TCSANOW : a[1] == darwin::kTiocsetaw ? TCSADRAIN : TCSAFLUSH;
            return from_linux(::tcsetattr(fd, act, &t));
        }
        default:
            BOXARM_WARN("ioctl(%d, %#" PRIx64 ") not translated", fd, a[1]);
            return BsdResult::err(25);  // ENOTTY
        }
    }

    case 92: {  // fcntl
        const int fd = int(a[0]), cmd = int(a[1]);
        switch (cmd) {
        case F_DUPFD:
        case F_GETFD:
        case F_SETFD: return from_linux(::fcntl(fd, cmd, int(a[2])));
        case F_GETFL: {
            const int r = ::fcntl(fd, F_GETFL);
            return r < 0 ? BsdResult::err(darwin_errno(errno)) : BsdResult::ok(darwin::open_flags_from_linux(r));
        }
        case F_SETFL: return from_linux(::fcntl(fd, F_SETFL, darwin::open_flags_to_linux(int(a[2]))));
        case darwin::kFDupfdCloexec: return from_linux(::fcntl(fd, F_DUPFD_CLOEXEC, int(a[2])));
        default:
            BOXARM_WARN("fcntl cmd %d not translated", cmd);
            return BsdResult::err(22);  // EINVAL
        }
    }

    case 116: {  // gettimeofday(tv, tz, mach_absolute_time*)
        timeval tv;
        ::gettimeofday(&tv, nullptr);
        if (a[0]) {
            // Darwin arm64: { int64 tv_sec; int32 tv_usec; pad }
            const int64_t sec = tv.tv_sec;
            const int32_t usec = static_cast<int32_t>(tv.tv_usec);
            std::memcpy(reinterpret_cast<void*>(a[0]), &sec, 8);
            std::memcpy(reinterpret_cast<void*>(a[0] + 8), &usec, 4);
        }
        return BsdResult::ok(0);
    }

    case 197: {  // mmap(addr, len, prot, flags, fd, pos)
        const int dflags = int(a[3]);
        const int lflags = map_flags_to_linux(dflags);
        const int fd = (dflags & dw::D_MAP_ANON) ? -1 : int(a[4]);
        void* r = ::mmap(reinterpret_cast<void*>(a[0]), a[1], prot_to_linux(int(a[2])), lflags, fd, off_t(a[5]));
        if (r == MAP_FAILED) return BsdResult::err(darwin_errno(errno));
        if (dflags & dw::D_MAP_FIXED) proc.invalidate(a[0], a[1]);
        return BsdResult::ok(reinterpret_cast<uint64_t>(r));
    }

    case 73:  // munmap
        proc.invalidate(a[0], a[1]);
        return from_linux(::munmap(reinterpret_cast<void*>(a[0]), a[1]));

    case 74:  // mprotect
        proc.invalidate(a[0], a[1]);
        return from_linux(::mprotect(reinterpret_cast<void*>(a[0]), a[1], prot_to_linux(int(a[2]))));

    case 199:  // lseek
        return from_linux(::lseek(int(a[0]), off_t(a[1]), int(a[2])));

    case 500:  // getentropy
        if (a[1] > 256) return BsdResult::err(5);
        return from_linux(::getrandom(reinterpret_cast<void*>(a[0]), a[1], 0) < 0 ? -1 : 0);

    case 521:  // abort_with_payload
        BOXARM_ERROR("guest called abort_with_payload");
        proc.request_exit(128 + SIGABRT, cpu);
        return BsdResult::ok(0);

    default:
        BOXARM_WARN("unimplemented BSD syscall %d (x0=%#" PRIx64 ")", number, a[0]);
        return BsdResult::err(kDarwinENOSYS);
    }
}

uint64_t LinuxBackend::mach_trap(Process&, Cpu&, int number, const uint64_t* a) {
    switch (number) {
    case -26: return g_next_reply_port += 0x100;  // mach_reply_port
    case -27: return kThreadSelfPort;              // thread_self_trap
    case -28: return kTaskSelfPort;                // task_self_trap
    case -29: return kHostSelfPort;                // host_self_trap

    case -10: {  // _kernelrpc_mach_vm_allocate_trap(task, *addr, size, flags)
        constexpr int VM_FLAGS_ANYWHERE = 1;
        auto* addr = reinterpret_cast<uint64_t*>(a[1]);
        if (!addr) return KERN_INVALID_ARGUMENT;
        int flags = MAP_PRIVATE | MAP_ANONYMOUS;
        void* hint = nullptr;
        if (!(a[3] & VM_FLAGS_ANYWHERE)) {
            flags |= MAP_FIXED_NOREPLACE;
            hint = reinterpret_cast<void*>(*addr);
        }
        void* r = ::mmap(hint, a[2], PROT_READ | PROT_WRITE, flags, -1, 0);
        if (r == MAP_FAILED) return KERN_NO_SPACE;
        *addr = reinterpret_cast<uint64_t>(r);
        return KERN_SUCCESS;
    }
    case -12:  // _kernelrpc_mach_vm_deallocate_trap(task, addr, size)
        return ::munmap(reinterpret_cast<void*>(a[1]), a[2]) == 0 ? KERN_SUCCESS : KERN_INVALID_ARGUMENT;

    case -18:  // _kernelrpc_mach_port_deallocate_trap
        return KERN_SUCCESS;

    case -31:  // mach_msg_trap
    case -32:  // mach_msg_overwrite_trap
        BOXARM_WARN("mach_msg needs the Darling backend; failing with MACH_SEND_INVALID_DEST");
        return MACH_SEND_INVALID_DEST;

    case -89: {  // mach_timebase_info_trap: 24 MHz counter -> ns
        auto* info = reinterpret_cast<uint32_t*>(a[0]);
        if (!info) return KERN_INVALID_ARGUMENT;
        info[0] = 125;
        info[1] = 3;
        return KERN_SUCCESS;
    }

    default:
        BOXARM_WARN("unimplemented Mach trap %d", number);
        return KERN_FAILURE;
    }
}

}  // namespace boxarm
