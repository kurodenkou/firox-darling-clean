// Tiny freestanding "libSystem" for Milestone 1 guest tests: raw Darwin
// traps via `svc #0x80`, no imports, so the images stay static.
#pragma once

typedef unsigned long size_t;
typedef long ssize_t;

struct sysret {
    long value;
    int error;  // carry flag: value holds a Darwin errno
};

static inline struct sysret bsd6(long n, long a0, long a1, long a2, long a3, long a4, long a5) {
    register long x0 __asm__("x0") = a0;
    register long x1 __asm__("x1") = a1;
    register long x2 __asm__("x2") = a2;
    register long x3 __asm__("x3") = a3;
    register long x4 __asm__("x4") = a4;
    register long x5 __asm__("x5") = a5;
    register long x16 __asm__("x16") = n;
    long carry;
    __asm__ volatile("svc #0x80\n\tcset %[c], cs"
                     : "+r"(x0), "+r"(x1), [c] "=&r"(carry)
                     : "r"(x2), "r"(x3), "r"(x4), "r"(x5), "r"(x16)
                     : "memory", "cc");
    struct sysret r = {x0, (int)carry};
    return r;
}

static inline long mach_trap4(long n, long a0, long a1, long a2, long a3) {
    register long x0 __asm__("x0") = a0;
    register long x1 __asm__("x1") = a1;
    register long x2 __asm__("x2") = a2;
    register long x3 __asm__("x3") = a3;
    register long x16 __asm__("x16") = n;
    __asm__ volatile("svc #0x80" : "+r"(x0), "+r"(x1) : "r"(x2), "r"(x3), "r"(x16) : "memory", "cc");
    return x0;
}

#define SYS_exit 1
#define SYS_read 3
#define SYS_write 4
#define SYS_open 5
#define SYS_close 6
#define SYS_unlink 10
#define SYS_getpid 20
#define SYS_munmap 73
#define SYS_mmap 197
#define SYS_lseek 199

#define O_RDONLY 0x0
#define O_RDWR 0x2
#define O_CREAT 0x200
#define O_TRUNC 0x400
#define PROT_READ 1
#define PROT_WRITE 2
#define MAP_PRIVATE 2
#define MAP_ANON 0x1000
#define ENOENT 2

// The compiler may emit calls to these even in freestanding mode.
void* memset(void* d, int c, size_t n) {
    unsigned char* p = (unsigned char*)d;
    while (n--) *p++ = (unsigned char)c;
    return d;
}
void* memcpy(void* d, const void* s, size_t n) {
    unsigned char* p = (unsigned char*)d;
    const unsigned char* q = (const unsigned char*)s;
    while (n--) *p++ = *q++;
    return d;
}

static __attribute__((noreturn)) void sys_exit(int code) {
    bsd6(SYS_exit, code, 0, 0, 0, 0, 0);
    __builtin_unreachable();
}

static size_t str_len(const char* s) {
    size_t n = 0;
    while (s[n]) n++;
    return n;
}

static int str_eq_prefix(const char* s, const char* prefix) {
    while (*prefix)
        if (*s++ != *prefix++) return 0;
    return 1;
}

static void put(const char* s) { bsd6(SYS_write, 1, (long)s, (long)str_len(s), 0, 0, 0); }

static void put_long(long v) {
    char buf[24];
    int i = sizeof(buf);
    buf[--i] = 0;
    int neg = v < 0;
    unsigned long u = neg ? -(unsigned long)v : (unsigned long)v;
    do {
        buf[--i] = (char)('0' + u % 10);
        u /= 10;
    } while (u);
    if (neg) buf[--i] = '-';
    put(buf + i);
}
