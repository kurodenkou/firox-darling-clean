// Darwin <-> Linux value translation shared by the syscall layer and the
// libSystem thunks. Darwin values are taken from Apple's open-source xnu and
// Libc headers.
#pragma once

#include <cstdint>

#include "darwin/errno.h"

namespace boxarm::darwin {

// errno
int errno_from_linux(int linux_errno);
int errno_to_linux(int darwin_errno);

// open(2) flags
int open_flags_to_linux(int darwin_flags);
int open_flags_from_linux(int linux_flags);

// *at() helpers
constexpr int kAtFdcwd = -2;
int at_fd_to_linux(int64_t fd);
int at_flags_to_linux(int darwin_flags);

// signals (1-15 match, the rest differ)
int signal_to_linux(int darwin_sig);
int signal_from_linux(int linux_sig);
}  // namespace boxarm::darwin
#include <signal.h>
namespace boxarm::darwin {
// Darwin sigset_t is a 32-bit mask (bit n-1 = signal n)
sigset_t sigset_to_linux(uint32_t darwin_set);
uint32_t sigset_from_linux(const sigset_t& s);

// clock_gettime() clock ids; returns -1 if unknown
int clock_to_linux(int darwin_clock);

// sysconf() names; returns -1 if unknown
int sysconf_to_linux(int darwin_name);

// setlocale() categories; returns -1 if unknown
int locale_category_to_linux(int darwin_category);

// fcntl() commands that differ
constexpr int kFDupfdCloexec = 67;

// ioctl requests we translate
constexpr unsigned long kTiocgwinsz = 0x40087468;
constexpr unsigned long kTiocgeta = 0x40487413;

// struct stat (arm64, 64-bit inodes) — 144 bytes
struct Stat {
    int32_t st_dev;
    uint16_t st_mode;
    uint16_t st_nlink;
    uint64_t st_ino;
    uint32_t st_uid;
    uint32_t st_gid;
    int32_t st_rdev;
    int32_t pad0;
    int64_t st_atime_sec, st_atime_nsec;
    int64_t st_mtime_sec, st_mtime_nsec;
    int64_t st_ctime_sec, st_ctime_nsec;
    int64_t st_birthtime_sec, st_birthtime_nsec;
    int64_t st_size;
    int64_t st_blocks;
    int32_t st_blksize;
    uint32_t st_flags;
    uint32_t st_gen;
    int32_t st_lspare;
    int64_t st_qspare[2];
};
static_assert(sizeof(Stat) == 144);

// struct dirent (64-bit inodes)
struct Dirent {
    uint64_t d_ino;
    uint64_t d_seekoff;
    uint16_t d_reclen;
    uint16_t d_namlen;
    uint8_t d_type;
    char d_name[1024];
};
static_assert(sizeof(Dirent) == 1048);

// struct termios — 72 bytes (tcflag_t and speed_t are unsigned long)
constexpr int kNccs = 20;
struct Termios {
    uint64_t c_iflag, c_oflag, c_cflag, c_lflag;
    uint8_t c_cc[kNccs];
    uint8_t pad[4];
    uint64_t c_ispeed, c_ospeed;
};
static_assert(sizeof(Termios) == 72);
constexpr unsigned long kTiocseta = 0x80487414, kTiocsetaw = 0x80487415, kTiocsetaf = 0x80487416;

}  // namespace boxarm::darwin

struct stat;
struct termios;
namespace boxarm::darwin {
void termios_from_linux(const struct ::termios& in, Termios& out);
// `out` should hold the current host settings: bits Darwin cannot express
// (Linux baud bits, VSWTC) are kept.
void termios_to_linux(const Termios& in, struct ::termios& out);

void stat_from_linux(const struct ::stat& in, Stat& out);
}
