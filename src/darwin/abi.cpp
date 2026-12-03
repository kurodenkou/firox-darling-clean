#include "darwin/abi.h"

#include <fcntl.h>
#include <locale.h>
#include <signal.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include <cerrno>
#include <cstring>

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
    return s;  // 1-9, 11, 13-15 match; 29 (SIGINFO) and 7 (SIGEMT) have no Linux twin
}

int signal_from_linux(int s) {
    for (auto [l, d] : kSignals)
        if (l == s) return d;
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
