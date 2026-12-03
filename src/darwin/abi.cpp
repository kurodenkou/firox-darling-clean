#include "darwin/abi.h"

#include <fcntl.h>
#include <locale.h>
#include <signal.h>
#include <sys/stat.h>
#include <termios.h>
#include <time.h>
#include <unistd.h>

#include <cerrno>
#include <cstring>
#include <iterator>

#include "log.h"

namespace boxarm::darwin {

namespace {

struct Pair {
    int linux_value, darwin_value;
};

// Linux errno values 1-34 equal Darwin's, except EAGAIN (11 vs 35).
constexpr Pair kErrno[] = {
    {EAGAIN, 35},          {EDEADLK, 11},       {ENAMETOOLONG, 63},  {ENOLCK, 77},        {ENOSYS, 78},
    {ENOTEMPTY, 66},       {ELOOP, 62},         {EOPNOTSUPP, 102},   {EINPROGRESS, 36},   {EALREADY, 37},
    {ENOTSOCK, 38},        {EDESTADDRREQ, 39},  {EMSGSIZE, 40},      {EPROTOTYPE, 41},    {ENOPROTOOPT, 42},
    {EPROTONOSUPPORT, 43}, {EAFNOSUPPORT, 47},  {EADDRINUSE, 48},    {EADDRNOTAVAIL, 49}, {ENETDOWN, 50},
    {ENETUNREACH, 51},     {ECONNABORTED, 53},  {ECONNRESET, 54},    {ENOBUFS, 55},       {EISCONN, 56},
    {ENOTCONN, 57},        {ETIMEDOUT, 60},     {ECONNREFUSED, 61},  {EHOSTUNREACH, 65},  {EOVERFLOW, 84},
    {EILSEQ, 92},          {ECANCELED, 89},     {EDQUOT, 69},        {ESTALE, 70},        {EIDRM, 90},
    {ENOMSG, 91},          {EPFNOSUPPORT, 46},  {ESHUTDOWN, 58},     {ETOOMANYREFS, 59},  {EHOSTDOWN, 64},
    {EUSERS, 68},          {EREMOTE, 71},       {ENOLINK, 97},       {EPROTO, 100},       {EBADMSG, 94},
    {ENODATA, 96},         {ENOSR, 98},         {ENOSTR, 99},        {ETIME, 101},        {EMULTIHOP, 95},
    {ENOTRECOVERABLE, 104}, {EOWNERDEAD, 105},
};

// Darwin ENOTSUP (45) has no separate Linux value; it maps to EOPNOTSUPP.
constexpr int kDarwinENOTSUP = 45;

struct FlagPair {
    int darwin_value, linux_value;
};
constexpr FlagPair kOpenFlags[] = {
    {0x4, O_NONBLOCK},     {0x8, O_APPEND},      {0x80, O_SYNC},    {0x100, O_NOFOLLOW}, {0x200, O_CREAT},
    {0x400, O_TRUNC},      {0x800, O_EXCL},      {0x20000, O_NOCTTY}, {0x100000, O_DIRECTORY},
    {0x1000000, O_CLOEXEC},
};

constexpr Pair kSignals[] = {
    // linux, darwin
    {SIGURG, 16},  {SIGSTOP, 17}, {SIGTSTP, 18}, {SIGCONT, 19},   {SIGCHLD, 20},   {SIGTTIN, 21},
    {SIGTTOU, 22}, {SIGIO, 23},   {SIGXCPU, 24}, {SIGXFSZ, 25},   {SIGVTALRM, 26}, {SIGPROF, 27},
    {SIGWINCH, 28}, {SIGUSR1, 30}, {SIGUSR2, 31}, {SIGBUS, 10},   {SIGSYS, 12},
};

}  // namespace

int errno_from_linux(int e) {
    if (e == 0) return 0;
    if (e >= 1 && e <= 34 && e != EAGAIN) return e;
    for (auto [l, d] : kErrno)
        if (l == e) return d;
    BOXARM_DEBUG("no Darwin errno for Linux errno %d", e);
    return 5;  // EIO
}

int errno_to_linux(int e) {
    if (e == 0) return 0;
    if (e == kDarwinENOTSUP) return EOPNOTSUPP;
    for (auto [l, d] : kErrno)
        if (d == e) return l;
    if (e >= 1 && e <= 34) return e == 11 ? EDEADLK : e;
    return EIO;
}

int open_flags_to_linux(int f) {
    int out = f & O_ACCMODE;
    for (auto [d, l] : kOpenFlags)
        if (f & d) out |= l;
    return out;
}

int open_flags_from_linux(int f) {
    int out = f & O_ACCMODE;
    for (auto [d, l] : kOpenFlags)
        if ((f & l) == l) out |= d;
    return out;
}

int at_fd_to_linux(int64_t fd) { return static_cast<int>(fd) == kAtFdcwd ? AT_FDCWD : static_cast<int>(fd); }

int at_flags_to_linux(int f) {
    int out = 0;
    if (f & 0x10) out |= AT_EACCESS;
    if (f & 0x20) out |= AT_SYMLINK_NOFOLLOW;
    if (f & 0x40) out |= AT_SYMLINK_FOLLOW;
    if (f & 0x80) out |= AT_REMOVEDIR;
    return out;
}

int signal_to_linux(int s) {
    for (auto [l, d] : kSignals)
        if (d == s) return l;
    if (s == 7 || s == 29 || s < 0 || s > 31) return -1;  // SIGEMT, SIGINFO: no Linux twin
    return s;  // 0-6, 8, 9, 11, 13-15 match
}

int signal_from_linux(int s) {
    for (auto [l, d] : kSignals)
        if (l == s) return d;
    if (s == SIGSTKFLT || s == SIGPWR || s < 0 || s > 31) return -1;
    return s;
}

int clock_to_linux(int c) {
    switch (c) {
    case 0: return CLOCK_REALTIME;
    case 4: return CLOCK_MONOTONIC_RAW;
    case 5: return CLOCK_MONOTONIC_RAW;  // _APPROX
    case 6: return CLOCK_MONOTONIC;
    case 8: return CLOCK_MONOTONIC;      // UPTIME_RAW (excludes sleep on Darwin)
    case 9: return CLOCK_MONOTONIC;      // UPTIME_RAW_APPROX
    case 12: return CLOCK_PROCESS_CPUTIME_ID;
    case 16: return CLOCK_THREAD_CPUTIME_ID;
    default: return -1;
    }
}

int sysconf_to_linux(int n) {
    switch (n) {
    case 1: return _SC_ARG_MAX;
    case 2: return _SC_CHILD_MAX;
    case 3: return _SC_CLK_TCK;
    case 4: return _SC_NGROUPS_MAX;
    case 5: return _SC_OPEN_MAX;
    case 15: return _SC_LINE_MAX;
    case 29: return _SC_PAGESIZE;
    case 57: return _SC_NPROCESSORS_CONF;
    case 58: return _SC_NPROCESSORS_ONLN;
    case 71: return _SC_GETPW_R_SIZE_MAX;
    case 72: return _SC_HOST_NAME_MAX;
    case 200: return _SC_PHYS_PAGES;
    default: return -1;
    }
}

int locale_category_to_linux(int c) {
    switch (c) {
    case 0: return LC_ALL;
    case 1: return LC_COLLATE;
    case 2: return LC_CTYPE;
    case 3: return LC_MONETARY;
    case 4: return LC_NUMERIC;
    case 5: return LC_TIME;
    case 6: return LC_MESSAGES;
    default: return -1;
    }
}

void stat_from_linux(const struct ::stat& in, Stat& out) {
    std::memset(&out, 0, sizeof(out));
    out.st_dev = static_cast<int32_t>(in.st_dev);
    out.st_mode = static_cast<uint16_t>(in.st_mode);  // S_IF* and permission bits match
    out.st_nlink = static_cast<uint16_t>(in.st_nlink);
    out.st_ino = in.st_ino;
    out.st_uid = in.st_uid;
    out.st_gid = in.st_gid;
    out.st_rdev = static_cast<int32_t>(in.st_rdev);
    out.st_atime_sec = in.st_atim.tv_sec, out.st_atime_nsec = in.st_atim.tv_nsec;
    out.st_mtime_sec = in.st_mtim.tv_sec, out.st_mtime_nsec = in.st_mtim.tv_nsec;
    out.st_ctime_sec = in.st_ctim.tv_sec, out.st_ctime_nsec = in.st_ctim.tv_nsec;
    // Linux's struct stat has no birth time; ctime is the closest stand-in.
    out.st_birthtime_sec = in.st_ctim.tv_sec, out.st_birthtime_nsec = in.st_ctim.tv_nsec;
    out.st_size = in.st_size;
    out.st_blocks = in.st_blocks;
    out.st_blksize = static_cast<int32_t>(in.st_blksize);
}

}  // namespace boxarm::darwin

// ---------------------------------------------------------------------------
// termios (xnu bsd/sys/termios.h vs Linux asm-generic/termbits.h)
// ---------------------------------------------------------------------------


namespace boxarm::darwin {

namespace {

struct TermFlag {
    uint64_t darwin;
    tcflag_t linux_;
};

const TermFlag kIflag[] = {{0x1, IGNBRK},  {0x2, BRKINT},  {0x4, IGNPAR}, {0x8, PARMRK},    {0x10, INPCK},
                           {0x20, ISTRIP}, {0x40, INLCR},  {0x80, IGNCR}, {0x100, ICRNL},   {0x200, IXON},
                           {0x400, IXOFF}, {0x800, IXANY}, {0x2000, IMAXBEL}, {0x4000, IUTF8}};
const TermFlag kOflag[] = {{0x1, OPOST}, {0x2, ONLCR}, {0x4, TAB3}, {0x10, OCRNL}, {0x20, ONOCR}, {0x40, ONLRET}};
const TermFlag kCflag[] = {{0x400, CSTOPB}, {0x800, CREAD},  {0x1000, PARENB},
                           {0x2000, PARODD}, {0x4000, HUPCL}, {0x8000, CLOCAL}, {0x30000, CRTSCTS}};
const TermFlag kLflag[] = {{0x1, ECHOKE},     {0x2, ECHOE},       {0x4, ECHOK},       {0x8, ECHO},
                           {0x10, ECHONL},    {0x20, ECHOPRT},    {0x40, ECHOCTL},    {0x80, ISIG},
                           {0x100, ICANON},   {0x400, IEXTEN},    {0x800, EXTPROC},   {0x400000, TOSTOP},
                           {0x800000, FLUSHO}, {0x20000000, PENDIN}, {0x80000000ull, NOFLSH}};

// Darwin c_cc index -> Linux c_cc index
const int kCc[][2] = {{0, VEOF},     {1, VEOL},   {2, VEOL2},  {3, VERASE}, {4, VWERASE}, {5, VKILL},
                      {6, VREPRINT}, {8, VINTR},  {9, VQUIT},  {10, VSUSP}, {12, VSTART}, {13, VSTOP},
                      {14, VLNEXT},  {15, VDISCARD}, {16, VMIN}, {17, VTIME}};

const struct {
    uint64_t darwin;
    speed_t linux_;
} kSpeeds[] = {{0, B0},         {50, B50},       {75, B75},       {110, B110},     {134, B134},
               {150, B150},     {200, B200},     {300, B300},     {600, B600},     {1200, B1200},
               {1800, B1800},   {2400, B2400},   {4800, B4800},   {9600, B9600},   {19200, B19200},
               {38400, B38400}, {57600, B57600}, {115200, B115200}, {230400, B230400}};

uint64_t flags_from(tcflag_t v, const TermFlag* t, size_t n) {
    uint64_t out = 0;
    for (size_t i = 0; i < n; i++)
        if ((v & t[i].linux_) == t[i].linux_) out |= t[i].darwin;
    return out;
}

tcflag_t flags_to(uint64_t v, const TermFlag* t, size_t n) {
    tcflag_t out = 0;
    for (size_t i = 0; i < n; i++)
        if ((v & t[i].darwin) == t[i].darwin) out |= t[i].linux_;
    return out;
}

uint64_t speed_from(speed_t s) {
    for (const auto& p : kSpeeds)
        if (p.linux_ == s) return p.darwin;
    return 38400;
}

speed_t speed_to(uint64_t s) {
    for (const auto& p : kSpeeds)
        if (p.darwin == s) return p.linux_;
    return B38400;
}

}  // namespace

void termios_from_linux(const struct ::termios& in, Termios& out) {
    std::memset(&out, 0, sizeof(out));
    out.c_iflag = flags_from(in.c_iflag, kIflag, std::size(kIflag));
    out.c_oflag = flags_from(in.c_oflag, kOflag, std::size(kOflag));
    out.c_cflag = flags_from(in.c_cflag, kCflag, std::size(kCflag));
    switch (in.c_cflag & CSIZE) {
    case CS5: break;
    case CS6: out.c_cflag |= 0x100; break;
    case CS7: out.c_cflag |= 0x200; break;
    default: out.c_cflag |= 0x300; break;
    }
    out.c_lflag = flags_from(in.c_lflag, kLflag, std::size(kLflag));
    std::memset(out.c_cc, 0xff, sizeof(out.c_cc));  // _POSIX_VDISABLE
    for (const auto& m : kCc) {
        const uint8_t v = in.c_cc[m[1]];
        out.c_cc[m[0]] = (v == 0 && m[0] != 16 && m[0] != 17) ? 0xff : v;
    }
    out.c_ispeed = speed_from(cfgetispeed(&in));
    out.c_ospeed = speed_from(cfgetospeed(&in));
}

void termios_to_linux(const Termios& in, struct ::termios& out) {
    out.c_iflag = flags_to(in.c_iflag, kIflag, std::size(kIflag));
    out.c_oflag = flags_to(in.c_oflag, kOflag, std::size(kOflag));
    tcflag_t cflag = flags_to(in.c_cflag, kCflag, std::size(kCflag));
    switch (in.c_cflag & 0x300) {
    case 0x000: cflag |= CS5; break;
    case 0x100: cflag |= CS6; break;
    case 0x200: cflag |= CS7; break;
    default: cflag |= CS8; break;
    }
    out.c_cflag = cflag | (out.c_cflag & CBAUD);
    out.c_lflag = flags_to(in.c_lflag, kLflag, std::size(kLflag));
    for (const auto& m : kCc) {
        const uint8_t v = in.c_cc[m[0]];
        out.c_cc[m[1]] = (v == 0xff && m[0] != 16 && m[0] != 17) ? 0 : v;
    }
    cfsetispeed(&out, speed_to(in.c_ispeed));
    cfsetospeed(&out, speed_to(in.c_ospeed));
}

}  // namespace boxarm::darwin

namespace boxarm::darwin {

sigset_t sigset_to_linux(uint32_t d) {
    sigset_t s;
    sigemptyset(&s);
    for (int i = 1; i <= 32; i++)
        if (d & (1u << (i - 1))) {
            const int l = signal_to_linux(i);
            if (l > 0) sigaddset(&s, l);
        }
    return s;
}

uint32_t sigset_from_linux(const sigset_t& s) {
    uint32_t d = 0;
    for (int i = 1; i <= 32; i++) {
        const int l = signal_to_linux(i);
        if (l > 0 && sigismember(&s, l) == 1) d |= 1u << (i - 1);
    }
    return d;
}

}  // namespace boxarm::darwin
