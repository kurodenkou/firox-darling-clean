// Broad self-check of the libSystem thunks, built against the mini SDK the
// way a macOS program is built: Darwin headers, _FORTIFY_SOURCE, stack
// protector, linked against libSystem.B.dylib.
//
// Each section prints "<name> ok" or the failing checks; the test compares
// stdout exactly.
#include <assert.h>
#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <getopt.h>
#include <mach/mach_time.h>
#include <math.h>
#include <pthread.h>
#include <setjmp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <sys/sysctl.h>
#include <sys/time.h>
#include <sys/utsname.h>
#include <time.h>
#include <unistd.h>

static int section_failures, total_checks, total_failures;

#define CHECK(cond)                                                                 \
    do {                                                                            \
        total_checks++;                                                             \
        if (!(cond)) {                                                              \
            section_failures++;                                                     \
            total_failures++;                                                       \
            printf("  FAILED line %d: %s\n", __LINE__, #cond);                      \
        }                                                                           \
    } while (0)

#define CHECK_STR(got, want)                                                        \
    do {                                                                            \
        total_checks++;                                                             \
        if (strcmp((got), (want)) != 0) {                                           \
            section_failures++;                                                     \
            total_failures++;                                                       \
            printf("  FAILED line %d: got \"%s\", want \"%s\"\n", __LINE__, (got), (want)); \
        }                                                                           \
    } while (0)

static void begin(void) { section_failures = 0; }
static void end(const char *name) {
    if (!section_failures) printf("%s ok\n", name);
}

// Values the optimiser cannot fold.
static volatile double v_two = 2.0, v_ten = 10.0, v_zero = 0.0;
static volatile int v_int = 7;

static void test_strings(void) {
    begin();
    char buf[64];
    CHECK(strlen("boxARM") == 6);
    CHECK(strcmp("abc", "abd") < 0);
    CHECK(strncmp("abcdef", "abcxyz", 3) == 0);
    CHECK(strcasecmp("HeLLo", "hello") == 0);
    CHECK(strchr("hello", 'l') - "hello" == 2);
    CHECK(strrchr("hello", 'l') - "hello" == 3);
    CHECK(strstr("find the needle", "needle") != 0);
    CHECK(strnstr("needle in hay", "hay", 5) == 0);
    CHECK(strnstr("needle in hay", "in", 13) != 0);

    strcpy(buf, "foo");  // fortified: __strcpy_chk
    strcat(buf, "bar");  // __strcat_chk
    CHECK_STR(buf, "foobar");
    CHECK(strlcpy(buf, "truncate me", 5) == 11);
    CHECK_STR(buf, "trun");
    strlcat(buf, "cated", sizeof(buf));
    CHECK_STR(buf, "truncated");

    char *dup = strdup("a,b,,c");
    char *save = 0, *tok;
    int n = 0;
    for (tok = strtok_r(dup, ",", &save); tok; tok = strtok_r(0, ",", &save)) n++;
    CHECK(n == 3);
    free(dup);

    memset(buf, 'x', 8);  // __memset_chk
    buf[8] = 0;
    CHECK_STR(buf, "xxxxxxxx");
    unsigned char pat[4] = {1, 2, 3, 4}, out[10];
    memset_pattern4(out, pat, sizeof(out));
    CHECK(out[0] == 1 && out[3] == 4 && out[4] == 1 && out[9] == 2);
    end("strings");
}

static int fmt_va(char *out, size_t n, const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    int r = vsnprintf(out, n, fmt, ap);  // va_list path: __vsnprintf_chk
    va_end(ap);
    return r;
}

static void test_printf(void) {
    begin();
    char buf[256];
    // 11 integer-class and 4 double arguments: overflows x86 integer registers.
    snprintf(buf, sizeof(buf), "%d %d %d %d %d %d %d %d %d %s %c|%.1f %.2f %e %g", 1, 2, 3, 4, 5, 6, 7, 8, 9, "ten",
             'K', 1.5, v_two * 1.25, 12345.0, 0.5);
    CHECK_STR(buf, "1 2 3 4 5 6 7 8 9 ten K|1.5 2.50 1.234500e+04 0.5");
    snprintf(buf, sizeof(buf), "%ld %lld %lu %x %X %o %%", -1L, 1LL << 40, 4000000000UL, 255, 0xabc, 8);
    CHECK_STR(buf, "-1 1099511627776 4000000000 ff ABC 10 %");
    snprintf(buf, sizeof(buf), "[%*d] [%-*s] [%.*f]", 5, 42, 4, "ab", 2, 3.14159);
    CHECK_STR(buf, "[   42] [ab  ] [3.14]");
    snprintf(buf, sizeof(buf), "%2$s %1$s", "world", "hello");
    CHECK_STR(buf, "hello world");
    long double ld = 2.5L;  // Apple arm64: long double is double
    snprintf(buf, sizeof(buf), "%Lf", ld);
    CHECK_STR(buf, "2.500000");
    sprintf(buf, "%s-%d", "chk", 99);  // __sprintf_chk
    CHECK_STR(buf, "chk-99");
    fmt_va(buf, sizeof(buf), "%s %d %.3f %c", "va", -5, 0.125, 'z');
    CHECK_STR(buf, "va -5 0.125 z");
    char *heap = 0;
    CHECK(asprintf(&heap, "%05d", 42) == 5);
    CHECK_STR(heap, "00042");
    free(heap);

    int i = 0;
    double d = 0;
    long double ld2 = 0;
    char word[16];
    CHECK(sscanf("42 3.5 hello 9.25", "%d %lf %15s %Lf", &i, &d, word, &ld2) == 4);
    CHECK(i == 42 && d == 3.5 && ld2 == 9.25);
    CHECK_STR(word, "hello");
    end("printf");
}

static void test_conversions(void) {
    begin();
    char *endp;
    CHECK(strtol("  -123xyz", &endp, 10) == -123 && *endp == 'x');
    CHECK(strtoul("ff", 0, 16) == 255);
    CHECK(strtoll("9223372036854775807", 0, 10) == 9223372036854775807LL);
    errno = 0;
    strtol("99999999999999999999", 0, 10);
    CHECK(errno == ERANGE);
    CHECK(strtod("2.5e3", 0) == 2500.0);
    CHECK(strtof("0.25", 0) == 0.25f);
    CHECK(strtold("1.5", 0) == 1.5L);
    CHECK(atoi("77") == 77);
    div_t q = div(17, 5);
    CHECK(q.quot == 3 && q.rem == 2);
    end("conversions");
}

static void test_memory(void) {
    begin();
    int *p = malloc(100 * sizeof(int));
    for (int i = 0; i < 100; i++) p[i] = i;
    p = realloc(p, 1000 * sizeof(int));
    CHECK(p[99] == 99);
    free(p);
    char *z = calloc(64, 1);
    int all_zero = 1;
    for (int i = 0; i < 64; i++) all_zero &= z[i] == 0;
    CHECK(all_zero);
    z = reallocf(z, 128);
    CHECK(z != 0);
    free(z);
    end("memory");
}

static int cmp_int(const void *a, const void *b) { return *(const int *)a - *(const int *)b; }

static void test_callbacks(void) {
    begin();
    int v[] = {42, 7, 19, 3, 88, 1, 56, 23};
    qsort(v, 8, sizeof(int), cmp_int);  // native qsort calling a guest comparator
    CHECK(v[0] == 1 && v[1] == 3 && v[7] == 88);
    int key = 56;
    int *hit = bsearch(&key, v, 8, sizeof(int), cmp_int);
    CHECK(hit && *hit == 56);
    key = 5;
    CHECK(bsearch(&key, v, 8, sizeof(int), cmp_int) == 0);
    end("callbacks");
}

static void test_ctype(void) {
    begin();
    // Inline Darwin ctype: reads _DefaultRuneLocale directly.
    CHECK(isalpha('a') && isalpha('Z') && !isalpha('1'));
    CHECK(isdigit('7') && !isdigit('x'));
    CHECK(isspace(' ') && isspace('\t') && !isspace('_'));
    CHECK(isupper('Q') && islower('q') && ispunct('!'));
    CHECK(isxdigit('f') && !isxdigit('g'));
    CHECK(toupper('m') == 'M' && tolower('M') == 'm' && toupper('5') == '5');
    CHECK(!isalpha(200));  // non-ASCII: goes through __maskrune
    end("ctype");
}

static void test_errno(void) {
    begin();
    errno = 0;
    CHECK(open("/nonexistent/boxarm", O_RDONLY) == -1 && errno == ENOENT);

    char longname[400];
    memset(longname, 'n', sizeof(longname) - 1);
    longname[0] = '/';
    longname[sizeof(longname) - 1] = 0;
    errno = 0;
    CHECK(open(longname, O_RDONLY) == -1);
    CHECK(errno == ENAMETOOLONG);  // 63 on Darwin, 36 on Linux

    char dir[] = "/tmp/boxarm-errno-XXXXXX";
    CHECK(mkdtemp(dir) != 0);
    char file[64];
    snprintf(file, sizeof(file), "%s/f", dir);
    int fd = open(file, O_CREAT | O_EXCL | O_WRONLY, 0644);
    CHECK(fd >= 0);
    close(fd);
    errno = 0;
    CHECK(open(file, O_CREAT | O_EXCL | O_WRONLY, 0644) == -1 && errno == EEXIST);
    errno = 0;
    CHECK(rmdir(dir) == -1 && errno == ENOTEMPTY);  // 66 on Darwin, 39 on Linux
    unlink(file);
    CHECK(rmdir(dir) == 0);
    CHECK(strcmp(strerror(ENOENT), "No such file or directory") == 0);
    end("errno");
}

static void test_files(void) {
    begin();
    char dir[] = "/tmp/boxarm-files-XXXXXX";
    CHECK(mkdtemp(dir) != 0);
    char path[128];
    snprintf(path, sizeof(path), "%s/data.txt", dir);

    FILE *f = fopen(path, "w");
    CHECK(f != 0);
    fprintf(f, "line one\nline %d\n", 2);
    fclose(f);

    struct stat st;
    CHECK(stat(path, &st) == 0);
    CHECK(st.st_size == 16 && S_ISREG(st.st_mode));
    CHECK(st.st_nlink == 1 && st.st_mtime > 1600000000);
    CHECK(stat(dir, &st) == 0 && S_ISDIR(st.st_mode));

    f = fopen(path, "r");
    char line[64];
    CHECK(fgets(line, sizeof(line), f) && strcmp(line, "line one\n") == 0);
    char *gl = 0;
    size_t cap = 0;
    CHECK(getline(&gl, &cap, f) == 7 && strcmp(gl, "line 2\n") == 0);
    CHECK(getline(&gl, &cap, f) == -1 && feof(f));
    free(gl);
    fclose(f);

    int fd = open(path, O_RDWR | O_APPEND);
    CHECK(fd >= 0);
    CHECK((fcntl(fd, F_GETFL) & O_APPEND) != 0);  // flags translated both ways
    CHECK(write(fd, "x", 1) == 1);
    struct stat fst;
    CHECK(fstat(fd, &fst) == 0 && fst.st_size == 17);
    close(fd);

    DIR *d = opendir(dir);
    CHECK(d != 0);
    int found = 0;
    struct dirent *e;
    while ((e = readdir(d)) != 0)
        if (strcmp(e->d_name, "data.txt") == 0 && e->d_type == DT_REG && e->d_namlen == 8) found = 1;
    closedir(d);
    CHECK(found);

    unlink(path);
    rmdir(dir);
    CHECK(access(dir, F_OK) == -1);
    end("files");
}

static void test_time(void) {
    begin();
    CHECK(time(0) > 1600000000);
    time_t t = 86400 * 365;  // 1971-01-01 00:00:00 UTC
    struct tm tm;
    gmtime_r(&t, &tm);
    CHECK(tm.tm_year == 71 && tm.tm_mon == 0 && tm.tm_mday == 1);
    char buf[64];
    strftime(buf, sizeof(buf), "%Y-%m-%d %H:%M", &tm);
    CHECK_STR(buf, "1971-01-01 00:00");
    CHECK(timegm(&tm) == t);

    struct timespec a, b;
    CHECK(clock_gettime(CLOCK_MONOTONIC, &a) == 0);
    struct timespec nap = {0, 2000000};
    nanosleep(&nap, 0);
    CHECK(clock_gettime(CLOCK_MONOTONIC, &b) == 0);
    CHECK((b.tv_sec - a.tv_sec) * 1000000000L + (b.tv_nsec - a.tv_nsec) >= 2000000);
    CHECK(clock_gettime_nsec_np(CLOCK_UPTIME_RAW) > 0);

    struct timeval tv;
    CHECK(gettimeofday(&tv, 0) == 0 && tv.tv_sec > 1600000000 && tv.tv_usec < 1000000);

    mach_timebase_info_data_t tb;
    uint64_t frequency;
    __asm__("mrs %0, cntfrq_el0" : "=r"(frequency));
    CHECK(mach_timebase_info(&tb) == 0 && tb.denom != 0 &&
          frequency * tb.numer == 1000000000ULL * tb.denom);
    uint64_t m0 = mach_absolute_time();
    nanosleep(&nap, 0);
    uint64_t m1 = mach_absolute_time();
    CHECK((m1 - m0) * tb.numer / tb.denom >= 2000000);
    end("time");
}

static void test_math(void) {
    begin();
    CHECK(sqrt(v_two) > 1.41421 && sqrt(v_two) < 1.41422);
    CHECK(pow(v_two, v_ten) == 1024.0);
    CHECK(sin(v_zero) == 0.0 && cos(v_zero) == 1.0);
    CHECK(floor(-v_two * 1.25) == -3.0);
    CHECK(floorf((float)v_two * 1.75f) == 3.0f);
    CHECK(sqrtf((float)v_two * 8.0f) == 4.0f);
    CHECK(lround(v_two * 1.25) == 3);
    CHECK(fma(v_two, v_ten, 1.0) == 21.0);
    int e;
    CHECK(frexp(v_ten, &e) == 0.625 && e == 4);
    CHECK(ldexp(v_two, v_int) == 256.0);
    CHECK(isnan(log(-v_two)));
    end("math");
}

static jmp_buf jb;
static void jump_back(int v) { longjmp(jb, v); }

static void test_setjmp(void) {
    begin();
    volatile int steps = 0;
    int r = setjmp(jb);
    steps++;
    if (r == 0) jump_back(v_int);
    CHECK(r == 7 && steps == 2);
    end("setjmp");
}

static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
static pthread_once_t once = PTHREAD_ONCE_INIT;
static int once_count;
static void once_fn(void) { once_count++; }

static void test_pthread(void) {
    begin();
    CHECK(pthread_mutex_lock(&mu) == 0);
    CHECK(pthread_mutex_trylock(&mu) == EBUSY);
    CHECK(pthread_mutex_unlock(&mu) == 0);
    CHECK(pthread_mutex_trylock(&mu) == 0);
    CHECK(pthread_mutex_unlock(&mu) == 0);

    pthread_mutexattr_t attr;
    pthread_mutex_t rec;
    pthread_mutexattr_init(&attr);
    pthread_mutexattr_settype(&attr, PTHREAD_MUTEX_RECURSIVE);
    CHECK(pthread_mutex_init(&rec, &attr) == 0);
    CHECK(pthread_mutex_lock(&rec) == 0 && pthread_mutex_lock(&rec) == 0);
    CHECK(pthread_mutex_unlock(&rec) == 0 && pthread_mutex_unlock(&rec) == 0);
    pthread_mutex_destroy(&rec);

    pthread_once(&once, once_fn);
    pthread_once(&once, once_fn);
    CHECK(once_count == 1);
    end("pthread");
}

static void test_getopt(void) {
    begin();
    char *argv[] = {"prog", "-a", "-b", "value", "-c", "rest", 0};
    int argc = 6, a = 0, c = 0, bad = 0;
    const char *b = 0;
    int ch;
    optind = 1;
    while ((ch = getopt(argc, argv, "ab:c")) != -1) {
        switch (ch) {
        case 'a': a = 1; break;
        case 'b': b = optarg; break;
        case 'c': c = 1; break;
        default: bad = 1;
        }
    }
    CHECK(a && c && !bad && b && strcmp(b, "value") == 0);
    CHECK(optind == 5 && strcmp(argv[optind], "rest") == 0);

    static struct option longopts[] = {{"name", required_argument, 0, 'n'}, {"flag", no_argument, 0, 'f'}, {0, 0, 0, 0}};
    char *argv2[] = {"prog", "--name=box", "--flag", 0};
    const char *name = 0;
    int flag = 0;
    optreset = 1;
    optind = 1;
    while ((ch = getopt_long(3, argv2, "n:f", longopts, 0)) != -1) {
        if (ch == 'n') name = optarg;
        if (ch == 'f') flag = 1;
    }
    CHECK(name && strcmp(name, "box") == 0 && flag);
    end("getopt");
}

static void test_system(void) {
    begin();
    CHECK(sysconf(_SC_PAGESIZE) > 0);
    CHECK(sysconf(_SC_NPROCESSORS_ONLN) >= 1);
    struct utsname u;
    CHECK(uname(&u) == 0 && strcmp(u.sysname, "Darwin") == 0 && strcmp(u.machine, "arm64") == 0);
    int ncpu = 0;
    size_t len = sizeof(ncpu);
    CHECK(sysctlbyname("hw.ncpu", &ncpu, &len, 0, 0) == 0 && ncpu >= 1);
    // Numeric MIBs, as BSD tools such as uname(1) use them.
    char sbuf[256];
    int mib[2] = {CTL_KERN, KERN_OSTYPE};
    len = sizeof(sbuf);
    CHECK(sysctl(mib, 2, sbuf, &len, 0, 0) == 0 && strcmp(sbuf, "Darwin") == 0 && len == 7);
    mib[0] = CTL_HW, mib[1] = HW_MACHINE;
    len = sizeof(sbuf);
    CHECK(sysctl(mib, 2, sbuf, &len, 0, 0) == 0 && strcmp(sbuf, "arm64") == 0);
    mib[0] = CTL_KERN, mib[1] = KERN_VERSION;
    len = 0;
    CHECK(sysctl(mib, 2, 0, &len, 0, 0) == 0 && len > 20);  // size query
    mib[0] = CTL_KERN, mib[1] = 9999;
    errno = 0;
    CHECK(sysctl(mib, 2, sbuf, &len, 0, 0) == -1 && errno == ENOENT);
    const char *env = getenv("BOXARM_TEST");
    CHECK(env && strcmp(env, "yes") == 0);
    CHECK(getpid() > 0);
    CHECK(strcmp(getprogname(), "libc_suite") == 0 || strstr(getprogname(), "libc_suite") != 0);
    assert(v_int == 7);
    end("system");
}

static void at_exit_handler(void) { printf("atexit handler ran (%d checks, %d failed)\n", total_checks, total_failures); }

int main(void) {
    atexit(at_exit_handler);
    test_strings();
    test_printf();
    test_conversions();
    test_memory();
    test_callbacks();
    test_ctype();
    test_errno();
    test_files();
    test_time();
    test_math();
    test_setjmp();
    test_pthread();
    test_getopt();
    test_system();
    return total_failures ? 1 : 0;
}
