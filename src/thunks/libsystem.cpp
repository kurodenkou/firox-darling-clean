// libSystem exports that need more than the generic marshaller: Darwin <->
// Linux value and struct translation, guest callbacks, guest-register work
// (setjmp/longjmp), and data symbols.

#include <dirent.h>
#include <fcntl.h>
#include <getopt.h>
#include <locale.h>
#include <pthread.h>
#include <signal.h>
#include <stdio_ext.h>
#include <sys/ioctl.h>
#include <termios.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/utsname.h>
#include <time.h>
#include <unistd.h>

#include <cerrno>
#include <cinttypes>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <unordered_map>
#include <vector>

#include "cpu/cpu.h"
#include "darwin/abi.h"
#include "darwin/process.h"
#include "darwin/stdio.h"
#include "log.h"
#include "thunks/libsystem_generic.h"
#include "thunks/thunks.h"

extern "C" char* program_invocation_name;
extern "C" char* program_invocation_short_name;

namespace boxarm {

namespace {

namespace dw = darwin;

template <typename T = void>
T* gp(uint64_t v) {
    return reinterpret_cast<T*>(v);
}

uint64_t hp(const void* p) { return reinterpret_cast<uint64_t>(p); }

// Fail like a libc call: set host errno (synced to the guest by invoke()).
void fail(CallCtx& c, int linux_errno, uint64_t ret = static_cast<uint64_t>(-1)) {
    errno = linux_errno;
    c.ret(ret);
}

uint64_t sext32(int v) { return static_cast<uint64_t>(static_cast<int64_t>(v)); }

// ---------------------------------------------------------------------------
// Process state
// ---------------------------------------------------------------------------

struct ProcessCells {
    int argc = 0;
    uint64_t argv = 0, envp = 0, progname = 0;
};
ProcessCells g_cells;
std::vector<std::pair<uint64_t, uint64_t>> g_atexit;  // (fn, arg); arg used by __cxa_atexit
bool g_atexit_has_arg_flag = false;

void run_atexit_handlers() {
    while (!g_atexit.empty()) {
        auto [fn, arg] = g_atexit.back();
        g_atexit.pop_back();
        call_guest(fn, {arg});
    }
}

[[noreturn]] void guest_exit(int status) {
    run_atexit_handlers();
    std::fflush(nullptr);
    std::exit(status);
}

// ---------------------------------------------------------------------------
// errno, strings
// ---------------------------------------------------------------------------

void h_error(CallCtx& c) { c.ret(hp(darwin_errno_location())); }

void h_strerror(CallCtx& c) { c.ret(hp(::strerror(dw::errno_to_linux(int(c.arg(0)))))); }

void h_strerror_r(CallCtx& c) {  // XSI: int strerror_r(int, char*, size_t)
    const char* msg = ::strerror(dw::errno_to_linux(int(c.arg(0))));
    char* buf = gp<char>(c.arg(1));
    const size_t len = c.arg(2), n = std::strlen(msg);
    if (len == 0) return c.ret(34);  // ERANGE
    std::memcpy(buf, msg, std::min(n, len - 1));
    buf[std::min(n, len - 1)] = 0;
    c.ret(n < len ? 0 : 34);
}

void h_strsignal(CallCtx& c) { c.ret(hp(::strsignal(dw::signal_to_linux(int(c.arg(0)))))); }

void h_strnstr(CallCtx& c) {
    const char* s = gp<const char>(c.arg(0));
    const char* find = gp<const char>(c.arg(1));
    const size_t slen = c.arg(2), flen = std::strlen(find);
    if (flen == 0) return c.ret(hp(s));
    for (size_t i = 0; i + flen <= slen && s[i]; i++)
        if (std::strncmp(s + i, find, flen) == 0) return c.ret(hp(s + i));
    c.ret(0);
}

template <size_t N>
void h_memset_pattern(CallCtx& c) {
    auto* d = gp<uint8_t>(c.arg(0));
    const auto* pat = gp<const uint8_t>(c.arg(1));
    const size_t len = c.arg(2);
    for (size_t i = 0; i < len; i++) d[i] = pat[i % N];
}

void h_reallocf(CallCtx& c) {  // like realloc, but frees the block on failure
    const uint64_t old = c.arg(0);
    void* r = std::realloc(gp(old), c.arg(1));
    if (!r && c.arg(1)) std::free(gp(old));
    c.ret(hp(r));
}

void h_getprogname(CallCtx& c) {
    const char* p = gp<const char>(g_cells.progname);
    if (!p) return c.ret(hp("?"));
    const char* slash = std::strrchr(p, '/');
    c.ret(hp(slash ? slash + 1 : p));
}

void h_setprogname(CallCtx& c) { g_cells.progname = c.arg(0); }

// Fortify (_FORTIFY_SOURCE) entry points: check, then do the real work.
[[noreturn]] void chk_fail(const char* fn) {
    BOXARM_ERROR("%s: buffer overflow detected", fn);
    std::abort();
}

void h_memcpy_chk(CallCtx& c) {
    if (c.arg(2) > c.arg(3)) chk_fail("__memcpy_chk");
    c.ret(hp(std::memcpy(gp(c.arg(0)), gp(c.arg(1)), c.arg(2))));
}
void h_memmove_chk(CallCtx& c) {
    if (c.arg(2) > c.arg(3)) chk_fail("__memmove_chk");
    c.ret(hp(std::memmove(gp(c.arg(0)), gp(c.arg(1)), c.arg(2))));
}
void h_memset_chk(CallCtx& c) {
    if (c.arg(2) > c.arg(3)) chk_fail("__memset_chk");
    c.ret(hp(std::memset(gp(c.arg(0)), int(c.arg(1)), c.arg(2))));
}
void h_strcpy_chk(CallCtx& c) {
    if (std::strlen(gp<char>(c.arg(1))) + 1 > c.arg(2)) chk_fail("__strcpy_chk");
    c.ret(hp(std::strcpy(gp<char>(c.arg(0)), gp<char>(c.arg(1)))));
}
void h_stpcpy_chk(CallCtx& c) {
    if (std::strlen(gp<char>(c.arg(1))) + 1 > c.arg(2)) chk_fail("__stpcpy_chk");
    c.ret(hp(::stpcpy(gp<char>(c.arg(0)), gp<char>(c.arg(1)))));
}
void h_strcat_chk(CallCtx& c) {
    char* d = gp<char>(c.arg(0));
    if (std::strlen(d) + std::strlen(gp<char>(c.arg(1))) + 1 > c.arg(2)) chk_fail("__strcat_chk");
    c.ret(hp(std::strcat(d, gp<char>(c.arg(1)))));
}
void h_strncpy_chk(CallCtx& c) {
    if (c.arg(2) > c.arg(3)) chk_fail("__strncpy_chk");
    c.ret(hp(std::strncpy(gp<char>(c.arg(0)), gp<char>(c.arg(1)), c.arg(2))));
}
void h_strncat_chk(CallCtx& c) {
    char* d = gp<char>(c.arg(0));
    const size_t add = ::strnlen(gp<char>(c.arg(1)), c.arg(2));
    if (std::strlen(d) + add + 1 > c.arg(3)) chk_fail("__strncat_chk");
    c.ret(hp(std::strncat(d, gp<char>(c.arg(1)), c.arg(2))));
}
void h_strlcpy_chk(CallCtx& c) {
    if (c.arg(2) > c.arg(3)) chk_fail("__strlcpy_chk");
    c.ret(::strlcpy(gp<char>(c.arg(0)), gp<char>(c.arg(1)), c.arg(2)));
}
void h_strlcat_chk(CallCtx& c) {
    if (c.arg(2) > c.arg(3)) chk_fail("__strlcat_chk");
    c.ret(::strlcat(gp<char>(c.arg(0)), gp<char>(c.arg(1)), c.arg(2)));
}

// __sprintf_chk(buf, flag, dstlen, fmt, ...) / __snprintf_chk(buf, maxlen, flag, dstlen, fmt, ...)
// and the va_list forms. `va` = the va_list argument, or 0 for varargs.
void sprintf_chk_common(CallCtx& c, bool has_maxlen, bool is_va) {
    const int fmt_arg = has_maxlen ? 4 : 3;
    const uint64_t dstlen = c.arg(fmt_arg - 1);
    const uint64_t maxlen = has_maxlen ? c.arg(1) : dstlen;
    if (has_maxlen && maxlen > dstlen) chk_fail("__snprintf_chk");
    NativeArgs na;
    std::string storage;
    na.add_int(c.arg(0));
    na.add_int(maxlen);
    na.add_int(0);  // format, patched below
    const uint64_t* slots = is_va ? gp<const uint64_t>(c.arg(fmt_arg + 1)) : c.stack();
    const char* fmt = marshal_printf(gp<const char>(c.arg(fmt_arg)), slots, na, storage);
    na.ints[2] = hp(fmt);
    const int n = static_cast<int>(call_native_int(reinterpret_cast<void*>(&std::snprintf), na));
    if (!has_maxlen && n >= 0 && uint64_t(n) >= dstlen) chk_fail("__sprintf_chk");
    c.ret(sext32(n));
}
void h_sprintf_chk(CallCtx& c) { sprintf_chk_common(c, false, false); }
void h_snprintf_chk(CallCtx& c) { sprintf_chk_common(c, true, false); }
void h_vsprintf_chk(CallCtx& c) { sprintf_chk_common(c, false, true); }
void h_vsnprintf_chk(CallCtx& c) { sprintf_chk_common(c, true, true); }

// ---------------------------------------------------------------------------
// callbacks: qsort, bsearch, atexit, exit
// ---------------------------------------------------------------------------

thread_local uint64_t t_guest_cmp = 0;

int native_cmp_trampoline(const void* a, const void* b) {
    return static_cast<int>(call_guest(t_guest_cmp, {hp(a), hp(b)}));
}

void h_qsort(CallCtx& c) {
    const uint64_t saved = t_guest_cmp;
    t_guest_cmp = c.arg(3);
    std::qsort(gp(c.arg(0)), c.arg(1), c.arg(2), native_cmp_trampoline);
    t_guest_cmp = saved;
}

void h_bsearch(CallCtx& c) {
    const uint64_t saved = t_guest_cmp;
    t_guest_cmp = c.arg(4);
    void* r = std::bsearch(gp(c.arg(0)), gp(c.arg(1)), c.arg(2), c.arg(3), native_cmp_trampoline);
    t_guest_cmp = saved;
    c.ret(hp(r));
}

void h_atexit(CallCtx& c) {
    g_atexit.push_back({c.arg(0), 0});
    c.ret(0);
}

void h_cxa_atexit(CallCtx& c) {  // __cxa_atexit(fn, arg, dso)
    g_atexit.push_back({c.arg(0), c.arg(1)});
    g_atexit_has_arg_flag = true;
    c.ret(0);
}

void h_exit(CallCtx& c) { guest_exit(int(c.arg(0))); }

// ---------------------------------------------------------------------------
// files
// ---------------------------------------------------------------------------

void h_open(CallCtx& c) {  // open(path, flags, ...)  mode is variadic: on the stack
    const int flags = int(c.arg(1));
    const mode_t mode = (flags & 0x200 /* O_CREAT */) ? mode_t(c.stack()[0]) : 0;
    c.ret(sext32(::open(gp<char>(c.arg(0)), dw::open_flags_to_linux(flags), mode)));
}

void h_openat(CallCtx& c) {  // openat(fd, path, flags, ...)
    const int flags = int(c.arg(2));
    const mode_t mode = (flags & 0x200) ? mode_t(c.stack()[0]) : 0;
    c.ret(sext32(::openat(dw::at_fd_to_linux(int64_t(c.arg(0))), gp<char>(c.arg(1)),
                          dw::open_flags_to_linux(flags), mode)));
}

void h_creat(CallCtx& c) {
    c.ret(sext32(::open(gp<char>(c.arg(0)), O_CREAT | O_WRONLY | O_TRUNC, mode_t(c.arg(1)))));
}

void h_fcntl(CallCtx& c) {  // fcntl(fd, cmd, ...)
    const int fd = int(c.arg(0)), cmd = int(c.arg(1));
    const uint64_t arg = c.stack()[0];
    switch (cmd) {
    case 0: return c.ret(sext32(::fcntl(fd, F_DUPFD, int(arg))));
    case 1: return c.ret(sext32(::fcntl(fd, F_GETFD)));
    case 2: return c.ret(sext32(::fcntl(fd, F_SETFD, int(arg))));
    case 3: {
        const int r = ::fcntl(fd, F_GETFL);
        return c.ret(r < 0 ? sext32(r) : sext32(dw::open_flags_from_linux(r)));
    }
    case 4: return c.ret(sext32(::fcntl(fd, F_SETFL, dw::open_flags_to_linux(int(arg)))));
    case dw::kFDupfdCloexec: return c.ret(sext32(::fcntl(fd, F_DUPFD_CLOEXEC, int(arg))));
    case 48: return c.ret(0);                       // F_NOCACHE: advisory
    case 51: return c.ret(sext32(::fsync(fd)));     // F_FULLFSYNC
    default:
        BOXARM_WARN("fcntl command %d not translated", cmd);
        return fail(c, EINVAL);
    }
}

void h_ioctl(CallCtx& c) {  // ioctl(fd, request, ...)
    const int fd = int(c.arg(0));
    const unsigned long req = c.arg(1);
    void* arg = gp(c.stack()[0]);
    switch (req) {
    case dw::kTiocgwinsz: return c.ret(sext32(::ioctl(fd, TIOCGWINSZ, arg)));
    case 0x4004667f: return c.ret(sext32(::ioctl(fd, FIONREAD, arg)));  // FIONREAD
    case 0x8004667e: return c.ret(sext32(::ioctl(fd, FIONBIO, arg)));   // FIONBIO
    case 0x80087467: return c.ret(sext32(::ioctl(fd, TIOCSWINSZ, arg)));  // TIOCSWINSZ
    case 0x40047477: return c.ret(sext32(::ioctl(fd, TIOCGPGRP, arg)));   // TIOCGPGRP
    case 0x80047476: return c.ret(sext32(::ioctl(fd, TIOCSPGRP, arg)));   // TIOCSPGRP
    case 0x20007461: return c.ret(sext32(::ioctl(fd, TIOCSCTTY, 0)));     // TIOCSCTTY
    case 0x20007471: return c.ret(sext32(::ioctl(fd, TIOCNOTTY, 0)));     // TIOCNOTTY
    case 0x2000746e: return c.ret(sext32(::tcflow(fd, TCOON)));           // TIOCSTART
    case 0x2000746f: return c.ret(sext32(::tcflow(fd, TCOOFF)));          // TIOCSTOP
    case 0x40047403: return c.ret(sext32(::ioctl(fd, TIOCOUTQ, arg)));    // TIOCOUTQ
    case 0x80047462: return c.ret(sext32(::ioctl(fd, TIOCSTI, arg)));     // TIOCSTI
    case dw::kTiocgeta: {
        struct termios t;
        if (::tcgetattr(fd, &t) != 0) return c.ret(static_cast<uint64_t>(-1));
        dw::termios_from_linux(t, *static_cast<dw::Termios*>(arg));
        return c.ret(0);
    }
    case dw::kTiocseta:
    case dw::kTiocsetaw:
    case dw::kTiocsetaf: {
        struct termios t;
        if (::tcgetattr(fd, &t) != 0) return c.ret(static_cast<uint64_t>(-1));
        dw::termios_to_linux(*static_cast<const dw::Termios*>(arg), t);
        const int act = req == dw::kTiocseta ? TCSANOW : req == dw::kTiocsetaw ? TCSADRAIN : TCSAFLUSH;
        return c.ret(sext32(::tcsetattr(fd, act, &t)));
    }
    default:
        BOXARM_WARN("ioctl request %#lx not translated", req);
        return fail(c, ENOTTY);
    }
}

void stat_out(CallCtx& c, int r, const struct stat& st, uint64_t out) {
    if (r == 0) dw::stat_from_linux(st, *gp<dw::Stat>(out));
    c.ret(sext32(r));
}

void h_stat(CallCtx& c) {
    struct stat st;
    stat_out(c, ::stat(gp<char>(c.arg(0)), &st), st, c.arg(1));
}
void h_lstat(CallCtx& c) {
    struct stat st;
    stat_out(c, ::lstat(gp<char>(c.arg(0)), &st), st, c.arg(1));
}
void h_fstat(CallCtx& c) {
    struct stat st;
    stat_out(c, ::fstat(int(c.arg(0)), &st), st, c.arg(1));
}
void h_fstatat(CallCtx& c) {
    struct stat st;
    stat_out(c, ::fstatat(dw::at_fd_to_linux(int64_t(c.arg(0))), gp<char>(c.arg(1)), &st,
                          dw::at_flags_to_linux(int(c.arg(3)))),
             st, c.arg(2));
}

void h_unlinkat(CallCtx& c) {
    c.ret(sext32(::unlinkat(dw::at_fd_to_linux(int64_t(c.arg(0))), gp<char>(c.arg(1)),
                            dw::at_flags_to_linux(int(c.arg(2))))));
}
void h_mkdirat(CallCtx& c) {
    c.ret(sext32(::mkdirat(dw::at_fd_to_linux(int64_t(c.arg(0))), gp<char>(c.arg(1)), mode_t(c.arg(2)))));
}
void h_faccessat(CallCtx& c) {
    c.ret(sext32(::faccessat(dw::at_fd_to_linux(int64_t(c.arg(0))), gp<char>(c.arg(1)), int(c.arg(2)),
                             dw::at_flags_to_linux(int(c.arg(3))))));
}

// readdir returns a Darwin dirent kept per DIR*.
std::unordered_map<DIR*, std::unique_ptr<dw::Dirent>> g_dirents;

void h_readdir(CallCtx& c) {
    DIR* d = gp<DIR>(c.arg(0));
    struct dirent* e = ::readdir(d);
    if (!e) return c.ret(0);
    auto& slot = g_dirents[d];
    if (!slot) slot = std::make_unique<dw::Dirent>();
    dw::Dirent& out = *slot;
    std::memset(&out, 0, offsetof(dw::Dirent, d_name));
    out.d_ino = e->d_ino;
    out.d_seekoff = static_cast<uint64_t>(e->d_off);
    out.d_type = e->d_type;  // DT_* values match
    const size_t n = ::strnlen(e->d_name, sizeof(e->d_name));
    std::memcpy(out.d_name, e->d_name, n);
    out.d_name[n] = 0;
    out.d_namlen = static_cast<uint16_t>(n);
    out.d_reclen = static_cast<uint16_t>((offsetof(dw::Dirent, d_name) + n + 1 + 7) & ~size_t(7));
    c.ret(hp(&out));
}

void h_closedir(CallCtx& c) {
    DIR* d = gp<DIR>(c.arg(0));
    g_dirents.erase(d);
    c.ret(sext32(::closedir(d)));
}

// ---------------------------------------------------------------------------
// time
// ---------------------------------------------------------------------------

void h_clock_gettime(CallCtx& c) {
    const int clk = dw::clock_to_linux(int(c.arg(0)));
    if (clk < 0) return fail(c, EINVAL);
    c.ret(sext32(::clock_gettime(clk, gp<timespec>(c.arg(1)))));
}

void h_clock_getres(CallCtx& c) {
    const int clk = dw::clock_to_linux(int(c.arg(0)));
    if (clk < 0) return fail(c, EINVAL);
    c.ret(sext32(::clock_getres(clk, gp<timespec>(c.arg(1)))));
}

void h_clock_gettime_nsec_np(CallCtx& c) {
    const int clk = dw::clock_to_linux(int(c.arg(0)));
    timespec ts;
    if (clk < 0 || ::clock_gettime(clk, &ts) != 0) return fail(c, EINVAL, 0);
    c.ret(uint64_t(ts.tv_sec) * 1'000'000'000ull + uint64_t(ts.tv_nsec));
}

// Mach absolute time ticks at 24 MHz on Apple Silicon: ns * 3 / 125.
uint64_t ns_now(clockid_t clk) {
    timespec ts;
    ::clock_gettime(clk, &ts);
    return uint64_t(ts.tv_sec) * 1'000'000'000ull + uint64_t(ts.tv_nsec);
}
void h_mach_absolute_time(CallCtx& c) { c.ret(ns_now(CLOCK_MONOTONIC) / 125 * 3); }
void h_mach_continuous_time(CallCtx& c) { c.ret(ns_now(CLOCK_BOOTTIME) / 125 * 3); }
void h_mach_timebase_info(CallCtx& c) {
    auto* info = gp<uint32_t>(c.arg(0));
    info[0] = 125;
    info[1] = 3;
    c.ret(0);
}
void h_mach_thread_self(CallCtx& c) { c.ret(0x303); }
void h_kern_success(CallCtx& c) { c.ret(0); }

// ---------------------------------------------------------------------------
// system information, locale, signals, limits
// ---------------------------------------------------------------------------

void h_sysconf(CallCtx& c) {
    const int n = dw::sysconf_to_linux(int(c.arg(0)));
    if (n < 0) {
        BOXARM_WARN("sysconf(%d) not translated", int(c.arg(0)));
        return fail(c, EINVAL);
    }
    c.ret(static_cast<uint64_t>(::sysconf(n)));
}

void h_setlocale(CallCtx& c) {
    const int cat = dw::locale_category_to_linux(int(c.arg(0)));
    if (cat < 0) return c.ret(0);
    c.ret(hp(::setlocale(cat, gp<char>(c.arg(1)))));
}

// What the guest is told about the "kernel": Darwin (it is a macOS program),
// with the real host name and the Linux host kernel visible in the version.
constexpr const char* kDarwinRelease = "24.0.0";
std::string darwin_version_string() {
    struct utsname host;
    ::uname(&host);
    return std::string("Darwin Kernel Version ") + kDarwinRelease + ": boxARM on " + host.sysname + " " +
           host.release + "; root:xnu/RELEASE_ARM64_BOXARM";
}

void h_uname(CallCtx& c) {
    struct DarwinUtsname {
        char sysname[256], nodename[256], release[256], version[256], machine[256];
    };
    auto* u = gp<DarwinUtsname>(c.arg(0));
    std::memset(u, 0, sizeof(*u));
    std::strcpy(u->sysname, "Darwin");
    ::gethostname(u->nodename, sizeof(u->nodename) - 1);
    std::strcpy(u->release, kDarwinRelease);
    std::snprintf(u->version, sizeof(u->version), "%s", darwin_version_string().c_str());
    std::strcpy(u->machine, "arm64");
    c.ret(0);
}

// Writes `val` (`size` bytes) to a sysctl out-buffer pair.
int sysctl_out(uint64_t oldp, uint64_t oldlenp, const void* val, size_t size) {
    auto* len = gp<size_t>(oldlenp);
    if (!len) return 0;
    if (!oldp) {
        *len = size;
        return 0;
    }
    if (*len < size) {
        errno = ENOMEM;
        return -1;
    }
    std::memcpy(gp(oldp), val, size);
    *len = size;
    return 0;
}

int sysctl_int_or_quad(uint64_t oldp, uint64_t oldlenp, int64_t v) {
    auto* len = gp<size_t>(oldlenp);
    if (len && oldp && *len == 4) {
        const int32_t i = static_cast<int32_t>(v);
        return sysctl_out(oldp, oldlenp, &i, 4);
    }
    return sysctl_out(oldp, oldlenp, &v, 8);
}

int sysctl_named(const char* name, uint64_t oldp, uint64_t oldlenp) {
    const long ncpu = ::sysconf(_SC_NPROCESSORS_ONLN);
    if (!std::strcmp(name, "hw.ncpu") || !std::strcmp(name, "hw.activecpu") ||
        !std::strcmp(name, "hw.logicalcpu") || !std::strcmp(name, "hw.physicalcpu") ||
        !std::strcmp(name, "hw.logicalcpu_max") || !std::strcmp(name, "hw.physicalcpu_max"))
        return sysctl_int_or_quad(oldp, oldlenp, ncpu);
    if (!std::strcmp(name, "hw.memsize")) {
        const int64_t mem = int64_t(::sysconf(_SC_PHYS_PAGES)) * ::sysconf(_SC_PAGESIZE);
        return sysctl_out(oldp, oldlenp, &mem, 8);
    }
    if (!std::strcmp(name, "hw.pagesize")) return sysctl_int_or_quad(oldp, oldlenp, 16384);
    auto str = [&](const char* s) { return sysctl_out(oldp, oldlenp, s, std::strlen(s) + 1); };
    if (!std::strcmp(name, "kern.ostype")) return str("Darwin");
    if (!std::strcmp(name, "kern.osrelease")) return str(kDarwinRelease);
    if (!std::strcmp(name, "kern.version")) return str(darwin_version_string().c_str());
    if (!std::strcmp(name, "hw.machine")) return str("arm64");
    if (!std::strcmp(name, "kern.hostname")) {
        char h[256] = {};
        ::gethostname(h, sizeof(h) - 1);
        return str(h);
    }
    BOXARM_INFO("sysctl %s not provided", name);
    errno = ENOENT;
    return -1;
}

void h_sysctlbyname(CallCtx& c) {  // (name, oldp, oldlenp, newp, newlen)
    if (c.arg(3)) return fail(c, EPERM);
    c.ret(sext32(sysctl_named(gp<char>(c.arg(0)), c.arg(1), c.arg(2))));
}

// Numeric MIBs (xnu sys/sysctl.h) mapped to the names sysctl_named() serves.
const char* sysctl_mib_name(int top, int second) {
    if (top == 1) {  // CTL_KERN
        switch (second) {
        case 1: return "kern.ostype";
        case 2: return "kern.osrelease";
        case 4: return "kern.version";
        case 10: return "kern.hostname";
        }
    } else if (top == 6) {  // CTL_HW
        switch (second) {
        case 1: return "hw.machine";
        case 3: return "hw.ncpu";
        case 7: return "hw.pagesize";
        case 24: return "hw.memsize";
        case 25: return "hw.logicalcpu_max";  // HW_AVAILCPU
        }
    }
    return nullptr;
}

void h_sysctl(CallCtx& c) {  // (int* name, u_int namelen, oldp, oldlenp, newp, newlen)
    const int* mib = gp<int>(c.arg(0));
    if (c.arg(4)) return fail(c, EPERM);
    const char* name = c.arg(1) == 2 ? sysctl_mib_name(mib[0], mib[1]) : nullptr;
    if (!name) {
        BOXARM_INFO("sysctl MIB {%d, %d} not provided", mib[0], c.arg(1) > 1 ? mib[1] : -1);
        return fail(c, ENOENT);
    }
    c.ret(sext32(sysctl_named(name, c.arg(2), c.arg(3))));
}

int rlimit_to_linux(int r) {
    static const int map[] = {RLIMIT_CPU, RLIMIT_FSIZE, RLIMIT_DATA, RLIMIT_STACK, RLIMIT_CORE,
                              RLIMIT_AS,  RLIMIT_MEMLOCK, RLIMIT_NPROC, RLIMIT_NOFILE};
    return (r >= 0 && r < 9) ? map[r] : -1;
}
constexpr uint64_t kDarwinRlimInfinity = 0x7fffffffffffffffull;

void h_getrlimit(CallCtx& c) {
    const int r = rlimit_to_linux(int(c.arg(0)));
    if (r < 0) return fail(c, EINVAL);
    struct rlimit rl;
    if (::getrlimit(r, &rl) != 0) return c.ret(sext32(-1));
    auto* out = gp<uint64_t>(c.arg(1));
    out[0] = rl.rlim_cur == RLIM_INFINITY ? kDarwinRlimInfinity : rl.rlim_cur;
    out[1] = rl.rlim_max == RLIM_INFINITY ? kDarwinRlimInfinity : rl.rlim_max;
    c.ret(0);
}

void h_setrlimit(CallCtx& c) {
    const int r = rlimit_to_linux(int(c.arg(0)));
    if (r < 0) return fail(c, EINVAL);
    const auto* in = gp<const uint64_t>(c.arg(1));
    struct rlimit rl;
    rl.rlim_cur = in[0] >= kDarwinRlimInfinity ? RLIM_INFINITY : in[0];
    rl.rlim_max = in[1] >= kDarwinRlimInfinity ? RLIM_INFINITY : in[1];
    c.ret(sext32(::setrlimit(r, &rl)));
}

void h_raise(CallCtx& c) { c.ret(sext32(::raise(dw::signal_to_linux(int(c.arg(0)))))); }
void h_kill(CallCtx& c) { c.ret(sext32(::kill(pid_t(c.arg(0)), dw::signal_to_linux(int(c.arg(1)))))); }

void h_sigemptyset(CallCtx& c) {
    *gp<uint32_t>(c.arg(0)) = 0;
    c.ret(0);
}
void h_sigfillset(CallCtx& c) {
    *gp<uint32_t>(c.arg(0)) = 0xffffffffu;
    c.ret(0);
}
void h_sigaddset(CallCtx& c) {
    const int s = int(c.arg(1));
    if (s < 1 || s > 32) return fail(c, EINVAL);
    *gp<uint32_t>(c.arg(0)) |= 1u << (s - 1);
    c.ret(0);
}
void h_sigdelset(CallCtx& c) {
    const int s = int(c.arg(1));
    if (s < 1 || s > 32) return fail(c, EINVAL);
    *gp<uint32_t>(c.arg(0)) &= ~(1u << (s - 1));
    c.ret(0);
}
void h_sigismember(CallCtx& c) {
    const int s = int(c.arg(1));
    if (s < 1 || s > 32) return fail(c, EINVAL);
    c.ret((*gp<uint32_t>(c.arg(0)) >> (s - 1)) & 1);
}

// ---------------------------------------------------------------------------
// getopt: Darwin's globals are guest-visible data cells, synced around calls
// ---------------------------------------------------------------------------

struct GetoptCells {
    uint64_t* optarg = nullptr;
    int *optind = nullptr, *opterr = nullptr, *optopt = nullptr, *optreset = nullptr;
};
GetoptCells g_getopt;

void getopt_before() {
    if (g_getopt.optreset && *g_getopt.optreset) {
        *g_getopt.optreset = 0;
        ::optind = 0;  // glibc: full reset
    } else if (g_getopt.optind) {
        ::optind = *g_getopt.optind;
    }
    if (g_getopt.opterr) ::opterr = *g_getopt.opterr;
}

void getopt_after() {
    if (g_getopt.optarg) *g_getopt.optarg = hp(::optarg);
    if (g_getopt.optind) *g_getopt.optind = ::optind;
    if (g_getopt.optopt) *g_getopt.optopt = ::optopt;
}

// Darwin's getopt does not permute argv; ask glibc for the same with '+'.
std::string posix_optstring(const char* opts) { return std::string("+") + (opts ? opts : ""); }

void h_getopt(CallCtx& c) {
    const std::string opts = posix_optstring(gp<char>(c.arg(2)));
    getopt_before();
    const int r = ::getopt(int(c.arg(0)), gp<char* const>(c.arg(1)), opts.c_str());
    getopt_after();
    c.ret(sext32(r));
}

void h_getopt_long(CallCtx& c) {  // struct option has the same layout on both
    const std::string opts = posix_optstring(gp<char>(c.arg(2)));
    getopt_before();
    const int r = ::getopt_long(int(c.arg(0)), gp<char* const>(c.arg(1)), opts.c_str(),
                                gp<const struct option>(c.arg(3)), gp<int>(c.arg(4)));
    getopt_after();
    c.ret(sext32(r));
}

// ---------------------------------------------------------------------------
// pthread (single-threaded subset)
// ---------------------------------------------------------------------------

// Darwin pthread_mutex_t: { long sig; char opaque[56]; }. glibc's 40-byte
// mutex lives inside `opaque`. Static initializers carry their own sig.
constexpr uint64_t kMutexReady = 0x58544d4258414f42ull;  // "BOXABMTX"
constexpr uint64_t kAttrReady = 0x52544142584f42ull;

struct DarwinMutex {
    uint64_t sig;
    pthread_mutex_t m;
    uint8_t pad[56 - sizeof(pthread_mutex_t)];
};
static_assert(sizeof(DarwinMutex) == 64);

int darwin_mutex_type_to_linux(int t) {
    switch (t) {
    case 1: return PTHREAD_MUTEX_ERRORCHECK;
    case 2: return PTHREAD_MUTEX_RECURSIVE;
    default: return PTHREAD_MUTEX_NORMAL;
    }
}

void mutex_init_type(DarwinMutex* m, int linux_type) {
    pthread_mutexattr_t a;
    pthread_mutexattr_init(&a);
    pthread_mutexattr_settype(&a, linux_type);
    pthread_mutex_init(&m->m, &a);
    pthread_mutexattr_destroy(&a);
    m->sig = kMutexReady;
}

DarwinMutex* mutex_ready(uint64_t addr) {
    auto* m = gp<DarwinMutex>(addr);
    if (m->sig == kMutexReady) return m;
    switch (m->sig) {
    case 0x32AAABA1: mutex_init_type(m, PTHREAD_MUTEX_ERRORCHECK); break;  // ERRORCHECK initializer
    case 0x32AAABA2: mutex_init_type(m, PTHREAD_MUTEX_RECURSIVE); break;   // RECURSIVE initializer
    default: mutex_init_type(m, PTHREAD_MUTEX_NORMAL); break;              // 0x32AAABA7 and others
    }
    return m;
}

void h_mutexattr_init(CallCtx& c) {
    auto* a = gp<uint64_t>(c.arg(0));
    a[0] = kAttrReady;
    a[1] = 0;
    c.ret(0);
}
void h_mutexattr_settype(CallCtx& c) {
    gp<uint64_t>(c.arg(0))[1] = c.arg(1) & 0xffffffff;
    c.ret(0);
}
void h_mutexattr_gettype(CallCtx& c) {
    *gp<int>(c.arg(1)) = int(gp<uint64_t>(c.arg(0))[1]);
    c.ret(0);
}
void h_mutex_init(CallCtx& c) {
    const auto* attr = gp<const uint64_t>(c.arg(1));
    const int type = (attr && attr[0] == kAttrReady) ? darwin_mutex_type_to_linux(int(attr[1])) : PTHREAD_MUTEX_NORMAL;
    mutex_init_type(gp<DarwinMutex>(c.arg(0)), type);
    c.ret(0);
}
void h_mutex_lock(CallCtx& c) { c.ret(dw::errno_from_linux(pthread_mutex_lock(&mutex_ready(c.arg(0))->m))); }
void h_mutex_trylock(CallCtx& c) { c.ret(dw::errno_from_linux(pthread_mutex_trylock(&mutex_ready(c.arg(0))->m))); }
void h_mutex_unlock(CallCtx& c) { c.ret(dw::errno_from_linux(pthread_mutex_unlock(&mutex_ready(c.arg(0))->m))); }
void h_mutex_destroy(CallCtx& c) {
    DarwinMutex* m = mutex_ready(c.arg(0));
    const int r = pthread_mutex_destroy(&m->m);
    m->sig = 0;
    c.ret(dw::errno_from_linux(r));
}

// pthread_once_t: { long sig; char opaque[8]; }
void h_pthread_once(CallCtx& c) {
    auto* once = gp<uint64_t>(c.arg(0));
    if (once[1] != 1) {
        once[1] = 1;
        call_guest(c.arg(1), {});
    }
    c.ret(0);
}

void h_pthread_create(CallCtx& c) {
    BOXARM_WARN("pthread_create: guest threads are not supported yet");
    c.ret(35);  // EAGAIN (Darwin)
}

void h_pthread_key_create(CallCtx& c) {  // Darwin pthread_key_t is unsigned long
    if (c.arg(1)) BOXARM_INFO("pthread_key_create: destructors are not run");
    pthread_key_t k;
    const int r = pthread_key_create(&k, nullptr);
    if (r == 0) *gp<uint64_t>(c.arg(0)) = k;
    c.ret(dw::errno_from_linux(r));
}
void h_pthread_getspecific(CallCtx& c) { c.ret(hp(pthread_getspecific(pthread_key_t(c.arg(0))))); }
void h_pthread_setspecific(CallCtx& c) {
    c.ret(dw::errno_from_linux(pthread_setspecific(pthread_key_t(c.arg(0)), gp(c.arg(1)))));
}

// ---------------------------------------------------------------------------
// guest-register work
// ---------------------------------------------------------------------------

// jmp_buf (ours; Darwin reserves 192 bytes): x19-x28, x29, x30, sp, d8-d15
// Darwin jmp_buf (192 bytes): we use slots 0-20 for x19-x30, sp, d8-d15;
// slot 21 holds the saved signal mask, slot 22 whether it was saved.
void setjmp_common(CallCtx& c, bool save_mask) {
    auto* b = gp<uint64_t>(c.arg(0));
    for (int i = 0; i < 12; i++) b[i] = c.cpu.reg(19 + i);
    b[12] = c.cpu.sp();
    for (int i = 0; i < 8; i++) b[13 + i] = c.cpu.vec(8 + i)[0];
    b[22] = save_mask;
    if (save_mask) {
        sigset_t cur;
        pthread_sigmask(SIG_SETMASK, nullptr, &cur);
        b[21] = dw::sigset_from_linux(cur);
    }
    c.ret(0);
}
void h_setjmp(CallCtx& c) { setjmp_common(c, true); }
void h__setjmp(CallCtx& c) { setjmp_common(c, false); }
void h_sigsetjmp(CallCtx& c) { setjmp_common(c, c.arg(1) != 0); }

void h_longjmp(CallCtx& c) {
    const auto* b = gp<const uint64_t>(c.arg(0));
    const int val = int(c.arg(1));
    GuestThread& t = current_thread();
    if (t.depth > 0 && b[12] >= t.entry_sp) {
        // The target frame belongs to an outer Cpu (e.g. leaving a signal
        // handler): stop this one and let call_guest's caller unwind.
        t.unwind.active = true;
        std::memcpy(t.unwind.buf, b, sizeof(t.unwind.buf));
        t.unwind.val = val;
        c.cpu.halt();
        return;
    }
    apply_longjmp(c.cpu, b, val);
}

void h_chkstk_darwin(CallCtx&) {}  // stack probing: our stacks are fully mapped

[[noreturn]] void h_stack_chk_fail(CallCtx& c) {
    BOXARM_ERROR("stack smashing detected (return address %#" PRIx64 ")", c.cpu.reg(30));
    std::abort();
}

void h_assert_rtn(CallCtx& c) {  // __assert_rtn(func, file, line, expr)
    const char* func = gp<const char>(c.arg(0));
    const char* file = gp<const char>(c.arg(1));
    const char* expr = gp<const char>(c.arg(3));
    std::fflush(stdout);
    if (func)
        std::fprintf(stderr, "Assertion failed: (%s), function %s, file %s, line %d.\n", expr, func, file, int(c.arg(2)));
    else
        std::fprintf(stderr, "Assertion failed: (%s), file %s, line %d.\n", expr, file, int(c.arg(2)));
    std::abort();
}

void h_dyld_stub_binder(CallCtx&) { fatal("dyld_stub_binder called: lazy binding should already be resolved"); }

void h_maskrune(CallCtx& c);
void h_runetype(CallCtx& c);

void h_check_fd_set_overflow(CallCtx& c) { c.ret(1); }

// NSGet*: pointers to process cells
void h_NSGetArgc(CallCtx& c) { c.ret(hp(&g_cells.argc)); }
void h_NSGetArgv(CallCtx& c) { c.ret(hp(&g_cells.argv)); }
void h_NSGetEnviron(CallCtx& c) { c.ret(hp(&g_cells.envp)); }
void h_NSGetProgname(CallCtx& c) { c.ret(hp(&g_cells.progname)); }

// ---------------------------------------------------------------------------
// ctype: Darwin's inline ctype reads _DefaultRuneLocale directly
// ---------------------------------------------------------------------------

constexpr uint32_t A = 0x100, C = 0x200, D = 0x400, G = 0x800, L = 0x1000, P = 0x2000, S = 0x4000, U = 0x8000,
                   X = 0x10000, B = 0x20000, R = 0x40000, SW1 = 0x40000000;

uint32_t c_locale_runetype(int ch) {
    if (ch < 0 || ch > 127) return 0;
    uint32_t t = 0;
    if (std::iscntrl(ch)) t |= C;
    if (ch == ' ' || ch == '\t') t |= B;
    if (std::isspace(ch)) t |= S;
    if (std::isprint(ch)) t |= R | SW1;
    if (std::isgraph(ch)) t |= G;
    if (std::ispunct(ch)) t |= P;
    if (std::isupper(ch)) t |= U | A;
    if (std::islower(ch)) t |= L | A;
    if (std::isdigit(ch)) t |= D | X | uint32_t(ch - '0');
    if (ch >= 'a' && ch <= 'f') t |= X | uint32_t(ch - 'a' + 10);
    if (ch >= 'A' && ch <= 'F') t |= X | uint32_t(ch - 'A' + 10);
    return t;
}

void h_maskrune(CallCtx& c) { c.ret(c_locale_runetype(int(c.arg(0))) & uint32_t(c.arg(1))); }
void h_runetype(CallCtx& c) { c.ret(c_locale_runetype(int(c.arg(0)))); }

// _RuneLocale offsets (Libc runetype.h): __runetype @60, __maplower @1084, __mapupper @2108
void init_rune_locale(void* cell) {
    auto* base = static_cast<uint8_t*>(cell);
    std::memcpy(base, "RuneMagA", 8);
    std::memcpy(base + 8, "NONE", 5);
    auto* runetype = reinterpret_cast<uint32_t*>(base + 60);
    auto* maplower = reinterpret_cast<int32_t*>(base + 1084);
    auto* mapupper = reinterpret_cast<int32_t*>(base + 2108);
    for (int i = 0; i < 256; i++) {
        runetype[i] = c_locale_runetype(i);
        maplower[i] = (i >= 'A' && i <= 'Z') ? i + 32 : i;
        mapupper[i] = (i >= 'a' && i <= 'z') ? i - 32 : i;
    }
}

// ---------------------------------------------------------------------------
// registration
// ---------------------------------------------------------------------------

void add(ThunkManager& m, const char* name, ThunkHandler h, const char* sig = "", bool raw = false) {
    ThunkDef d;
    d.raw_name = raw;
    d.name = name;
    d.sig = sig;
    d.handler = h;
    m.add(std::move(d));
}

// --- stdio facades (darwin/stdio.h) -------------------------------------------

void h_fclose(CallCtx& c) {
    FILE* f = darwin::host_file(c.arg(0));
    const int r = f ? std::fclose(f) : (errno = EBADF, EOF);
    darwin::forget_file(c.arg(0));
    c.ret(static_cast<uint64_t>(static_cast<int64_t>(r)));
}
void h_pclose(CallCtx& c) {
    FILE* f = darwin::host_file(c.arg(0));
    const int r = f ? ::pclose(f) : (errno = EBADF, -1);
    darwin::forget_file(c.arg(0));
    // pclose returns a wait status; the encoding matches Darwin's.
    c.ret(static_cast<uint64_t>(static_cast<int64_t>(r)));
}
// Inline putc_unlocked/getc_unlocked land here because _w/_r stay 0.
void h_swbuf(CallCtx& c) {
    const int r = std::fputc(static_cast<int>(c.arg(0)), darwin::host_file(c.arg(1)));
    darwin::sync_file(c.arg(1));
    c.ret(static_cast<uint64_t>(static_cast<int64_t>(r)));
}
void h_srget(CallCtx& c) {
    const int r = std::fgetc(darwin::host_file(c.arg(0)));
    darwin::sync_file(c.arg(0));
    c.ret(static_cast<uint64_t>(static_cast<int64_t>(r)));
}
void h_fpurge(CallCtx& c) {
    if (FILE* f = darwin::host_file(c.arg(0))) ::__fpurge(f);
    darwin::sync_file(c.arg(0));
    c.ret(0);
}

void add_data(ThunkManager& m, const char* name, size_t size, void (*init)(void*)) {
    m.add_data({name, size, init});
}

}  // namespace

void apply_longjmp(Cpu& cpu, const uint64_t* b, int val) {
    for (int i = 0; i < 12; i++) cpu.set_reg(19 + i, b[i]);  // includes x30: the stub's `ret` goes there
    cpu.set_sp(b[12]);
    for (int i = 0; i < 8; i++) cpu.set_vec(8 + i, {b[13 + i], 0});
    if (b[22] == 1) {
        const sigset_t m = dw::sigset_to_linux(static_cast<uint32_t>(b[21]));
        pthread_sigmask(SIG_SETMASK, &m, nullptr);
    }
    cpu.set_reg(0, static_cast<uint32_t>(val ? val : 1));
    cpu.set_pc(b[11]);  // x30: resume where setjmp returned
}

bool finish_unwind(Cpu& cpu) {
    GuestThread& t = current_thread();
    if (!t.unwind.active) return false;
    if (t.depth > 0 && t.unwind.buf[12] >= t.entry_sp) {
        cpu.halt();  // further out still
        return true;
    }
    t.unwind.active = false;
    apply_longjmp(cpu, t.unwind.buf, t.unwind.val);
    return false;
}

void register_libsystem(ThunkManager& m) {
    for (unsigned long i = 0; i < boxarm_generic_thunks_count; i++) {
        const auto& g = boxarm_generic_thunks[i];
        ThunkDef d;
        d.name = g.name;
        d.sig = g.sig;
        d.native = g.native;
        m.add(std::move(d));
    }

    // errno & strings
    add(m, "__error", h_error);
    add(m, "strerror", h_strerror);
    add(m, "strerror_r", h_strerror_r);
    add(m, "strsignal", h_strsignal);
    add(m, "strnstr", h_strnstr);
    add(m, "memset_pattern4", h_memset_pattern<4>);
    add(m, "memset_pattern8", h_memset_pattern<8>);
    add(m, "memset_pattern16", h_memset_pattern<16>);
    add(m, "reallocf", h_reallocf);
    add(m, "getprogname", h_getprogname);
    add(m, "setprogname", h_setprogname);

    // fortify
    add(m, "__memcpy_chk", h_memcpy_chk);
    add(m, "__memmove_chk", h_memmove_chk);
    add(m, "__memset_chk", h_memset_chk);
    add(m, "__strcpy_chk", h_strcpy_chk);
    add(m, "__stpcpy_chk", h_stpcpy_chk);
    add(m, "__strcat_chk", h_strcat_chk);
    add(m, "__strncpy_chk", h_strncpy_chk);
    add(m, "__strncat_chk", h_strncat_chk);
    add(m, "__strlcpy_chk", h_strlcpy_chk);
    add(m, "__strlcat_chk", h_strlcat_chk);
    add(m, "__sprintf_chk", h_sprintf_chk);
    add(m, "__snprintf_chk", h_snprintf_chk);
    add(m, "__vsprintf_chk", h_vsprintf_chk);
    add(m, "__vsnprintf_chk", h_vsnprintf_chk);

    // callbacks & exit
    add(m, "qsort", h_qsort);
    add(m, "bsearch", h_bsearch);
    add(m, "atexit", h_atexit);
    add(m, "__cxa_atexit", h_cxa_atexit);
    add(m, "exit", h_exit);

    // files
    add(m, "open", h_open);
    add(m, "openat", h_openat);
    add(m, "creat", h_creat);
    add(m, "fcntl", h_fcntl);
    add(m, "ioctl", h_ioctl);
    add(m, "stat", h_stat);
    add(m, "lstat", h_lstat);
    add(m, "fstat", h_fstat);
    add(m, "fstatat", h_fstatat);
    add(m, "unlinkat", h_unlinkat);
    add(m, "mkdirat", h_mkdirat);
    add(m, "faccessat", h_faccessat);
    add(m, "readdir", h_readdir);
    add(m, "closedir", h_closedir);

    // time & Mach
    add(m, "clock_gettime", h_clock_gettime);
    add(m, "clock_getres", h_clock_getres);
    add(m, "clock_gettime_nsec_np", h_clock_gettime_nsec_np);
    add(m, "mach_absolute_time", h_mach_absolute_time);
    add(m, "mach_continuous_time", h_mach_continuous_time);
    add(m, "mach_timebase_info", h_mach_timebase_info);
    add(m, "mach_thread_self", h_mach_thread_self);
    add(m, "mach_port_deallocate", h_kern_success);

    // system
    add(m, "sysconf", h_sysconf);
    add(m, "setlocale", h_setlocale);
    add(m, "uname", h_uname);
    add(m, "sysctlbyname", h_sysctlbyname);
    add(m, "sysctl", h_sysctl);
    add(m, "getrlimit", h_getrlimit);
    add(m, "setrlimit", h_setrlimit);
    add(m, "raise", h_raise);
    add(m, "kill", h_kill);
    add(m, "sigemptyset", h_sigemptyset);
    add(m, "sigfillset", h_sigfillset);
    add(m, "sigaddset", h_sigaddset);
    add(m, "sigdelset", h_sigdelset);
    add(m, "sigismember", h_sigismember);
    add(m, "getopt", h_getopt);
    add(m, "getopt_long", h_getopt_long);
    add(m, "__darwin_check_fd_set_overflow", h_check_fd_set_overflow);
    add(m, "_NSGetArgc", h_NSGetArgc);
    add(m, "_NSGetArgv", h_NSGetArgv);
    add(m, "_NSGetEnviron", h_NSGetEnviron);
    add(m, "_NSGetProgname", h_NSGetProgname);

    // pthread
    add(m, "pthread_mutexattr_init", h_mutexattr_init);
    add(m, "pthread_mutexattr_destroy", h_kern_success);
    add(m, "pthread_mutexattr_settype", h_mutexattr_settype);
    add(m, "pthread_mutexattr_gettype", h_mutexattr_gettype);
    add(m, "pthread_mutex_init", h_mutex_init);
    add(m, "pthread_mutex_lock", h_mutex_lock);
    add(m, "pthread_mutex_trylock", h_mutex_trylock);
    add(m, "pthread_mutex_unlock", h_mutex_unlock);
    add(m, "pthread_mutex_destroy", h_mutex_destroy);
    add(m, "pthread_once", h_pthread_once);
    add(m, "pthread_create", h_pthread_create);
    add(m, "pthread_key_create", h_pthread_key_create);
    add(m, "pthread_getspecific", h_pthread_getspecific);
    add(m, "pthread_setspecific", h_pthread_setspecific);

    // guest registers / runtime
    add(m, "setjmp", h_setjmp);
    add(m, "_setjmp", h__setjmp);
    add(m, "sigsetjmp", h_sigsetjmp);
    add(m, "longjmp", h_longjmp);
    add(m, "_longjmp", h_longjmp);
    add(m, "siglongjmp", h_longjmp);
    add(m, "__chkstk_darwin", h_chkstk_darwin);
    add(m, "__stack_chk_fail", h_stack_chk_fail);
    add(m, "__assert_rtn", h_assert_rtn);
    add(m, "dyld_stub_binder", h_dyld_stub_binder, "", /*raw=*/true);

    // stdio facades
    add(m, "fclose", h_fclose);
    add(m, "pclose", h_pclose);
    add(m, "__swbuf", h_swbuf);
    add(m, "__srget", h_srget);
    add(m, "fpurge", h_fpurge);

    // ctype
    add(m, "__maskrune", h_maskrune);
    add(m, "__runetype", h_runetype);

    // data
    add_data(m, "__stdinp", 8, [](void* p) { *static_cast<darwin::DarwinFile**>(p) = &darwin::std_files()[0]; });
    add_data(m, "__stdoutp", 8, [](void* p) { *static_cast<darwin::DarwinFile**>(p) = &darwin::std_files()[1]; });
    add_data(m, "__stderrp", 8, [](void* p) { *static_cast<darwin::DarwinFile**>(p) = &darwin::std_files()[2]; });
    add_data(m, "__stack_chk_guard", 8, [](void* p) {
        uint64_t v = 0;
        if (::getentropy(&v, sizeof(v)) != 0) v = 0x00f1e2d3c4b5a697ull;
        v &= ~uint64_t(0xff);  // a zero byte stops string-based overwrites
        *static_cast<uint64_t*>(p) = v;
    });
    add_data(m, "_DefaultRuneLocale", 4096, init_rune_locale);
    add_data(m, "__mb_cur_max", 4, [](void* p) { *static_cast<int*>(p) = 1; });
    add_data(m, "mach_task_self_", 4, [](void* p) { *static_cast<uint32_t*>(p) = 0x103; });
    add_data(m, "optarg", 8, nullptr);
    add_data(m, "optind", 4, [](void* p) { *static_cast<int*>(p) = 1; });
    add_data(m, "opterr", 4, [](void* p) { *static_cast<int*>(p) = 1; });
    add_data(m, "optopt", 4, nullptr);
    add_data(m, "optreset", 4, nullptr);
    add_data(m, "environ", 8, nullptr);

    register_libsystem_posix(m);
    register_exec(m);
    register_signals(m);
}

void libsystem_process_started(Process& proc) {
    g_cells.argc = proc.guest_argc;
    g_cells.argv = proc.guest_argv;
    g_cells.envp = proc.guest_envp;
    g_cells.progname = proc.guest_progname;

    ThunkManager& m = proc.thunks();
    if (auto* env = static_cast<uint64_t*>(m.data_cell("environ"))) *env = proc.guest_envp;
    g_getopt.optarg = static_cast<uint64_t*>(m.data_cell("optarg"));
    g_getopt.optind = static_cast<int*>(m.data_cell("optind"));
    g_getopt.opterr = static_cast<int*>(m.data_cell("opterr"));
    g_getopt.optopt = static_cast<int*>(m.data_cell("optopt"));
    g_getopt.optreset = static_cast<int*>(m.data_cell("optreset"));

    // glibc's err()/warn()/getopt() messages use the program name.
    if (const char* p = reinterpret_cast<const char*>(proc.guest_progname)) {
        program_invocation_name = const_cast<char*>(p);
        const char* slash = std::strrchr(p, '/');
        program_invocation_short_name = const_cast<char*>(slash ? slash + 1 : p);
    }
}

void libsystem_main_returned(Process& proc, Cpu& cpu, int status) {
    run_atexit_handlers();
    proc.request_exit(status, cpu);
}

}  // namespace boxarm
