// Checks syscall argument/return plumbing, the carry-flag error convention
// and a Mach trap.
#include "darwin.h"

static int failures;

static void check(int ok, const char* what) {
    put(what);
    put(ok ? " ok\n" : " FAILED\n");
    if (!ok) failures++;
}

int main(void) {
    struct sysret r = bsd6(SYS_getpid, 0, 0, 0, 0, 0, 0);
    check(!r.error && r.value > 0, "getpid");

    r = bsd6(SYS_mmap, 0, 65536, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);
    int ok = !r.error && r.value != -1;
    if (ok) {
        volatile unsigned char* p = (volatile unsigned char*)r.value;
        p[0] = 0xab;
        p[65535] = 0xcd;
        ok = p[0] == 0xab && p[65535] == 0xcd && p[4096] == 0;
        ok = ok && !bsd6(SYS_munmap, r.value, 65536, 0, 0, 0, 0).error;
    }
    check(ok, "mmap");

    // Unique-ish file name from the pid.
    char path[64] = "/tmp/boxarm-test-";
    long pid = bsd6(SYS_getpid, 0, 0, 0, 0, 0, 0).value;
    int n = 17;
    char digits[20];
    int d = 0;
    do {
        digits[d++] = (char)('0' + pid % 10);
        pid /= 10;
    } while (pid);
    while (d) path[n++] = digits[--d];
    path[n] = 0;

    r = bsd6(SYS_open, (long)path, O_RDWR | O_CREAT | O_TRUNC, 0600, 0, 0, 0);
    ok = !r.error;
    long fd = r.value;
    if (ok) {
        ok = bsd6(SYS_write, fd, (long)"boxarm", 6, 0, 0, 0).value == 6;
        r = bsd6(SYS_lseek, fd, 0, 0 /* SEEK_SET */, 0, 0, 0);
        int seek_ok = !r.error && r.value == 0;
        char buf[8] = {0};
        r = bsd6(SYS_read, fd, (long)buf, sizeof(buf), 0, 0, 0);
        ok = ok && !r.error && r.value == 6 && buf[0] == 'b' && buf[5] == 'm';
        bsd6(SYS_close, fd, 0, 0, 0, 0, 0);
        bsd6(SYS_unlink, (long)path, 0, 0, 0, 0, 0);
        check(ok, "file");

        r = bsd6(SYS_open, (long)path, O_RDONLY, 0, 0, 0, 0);
        check(r.error && r.value == ENOENT, "ENOENT");
        check(seek_ok, "lseek");
    } else {
        check(0, "file");
    }

    unsigned int timebase[2] = {0, 0};
    long kr = mach_trap4(-89, (long)timebase, 0, 0, 0);
    put("timebase ");
    put_long(timebase[0]);
    put("/");
    put_long(timebase[1]);
    put("\n");
    if (kr != 0) failures++;

    put(failures ? "some FAILED\n" : "all ok\n");
    return failures;
}
