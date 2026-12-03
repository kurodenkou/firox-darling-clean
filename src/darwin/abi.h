// Darwin <-> Linux value translation shared by the syscall layer and the
// libSystem thunks. Darwin values are taken from Apple's open-source xnu and
// Libc headers.
#pragma once

#include <cstdint>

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

}  // namespace boxarm::darwin

struct stat;
namespace boxarm::darwin {
void stat_from_linux(const struct ::stat& in, Stat& out);
}
