// libSystem calls whose Darwin structs or constants differ from glibc's, so
// boxARM must translate them: regex, fnmatch, tsearch, nl_langinfo, passwd,
// wait status, select, getaddrinfo, imaxdiv, confstr/pathconf, and the
// FILE fields that Darwin's inline stdio macros read.
#include <errno.h>
#include <fnmatch.h>
#include <inttypes.h>
#include <langinfo.h>
#include <netdb.h>
#include <netinet/in.h>
#include <pwd.h>
#include <regex.h>
#include <search.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/time.h>
#include <sys/wait.h>
#include <unistd.h>
#include <wchar.h>
#include <wctype.h>

static int checks, failures;
#define CHECK(cond)                                                    \
    do {                                                               \
        checks++;                                                      \
        if (!(cond)) {                                                 \
            failures++;                                                \
            fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
        }                                                              \
    } while (0)

static void test_regex(void) {
    regex_t re;
    regmatch_t m[3];
    CHECK(regcomp(&re, "^([a-z]+)-([0-9]+)$", REG_EXTENDED) == 0);
    CHECK(re.re_nsub == 2);
    CHECK(regexec(&re, "abc-123", 3, m, 0) == 0);
    CHECK(m[0].rm_so == 0 && m[0].rm_eo == 7);
    CHECK(m[1].rm_so == 0 && m[1].rm_eo == 3);
    CHECK(m[2].rm_so == 4 && m[2].rm_eo == 7);
    CHECK(regexec(&re, "ABC-123", 0, NULL, 0) == REG_NOMATCH);
    regfree(&re);
    CHECK(regcomp(&re, "hello", REG_ICASE | REG_NOSUB) == 0);
    CHECK(regexec(&re, "say HeLLo", 0, NULL, 0) == 0);
    regfree(&re);
    CHECK(regcomp(&re, "line$", REG_NEWLINE) == 0);  // REG_NEWLINE is 8 on Darwin, 4 on glibc
    CHECK(regexec(&re, "a line\nmore", 0, NULL, 0) == 0);
    regfree(&re);
    char buf[64];
    int rc = regcomp(&re, "(unbalanced", REG_EXTENDED);
    CHECK(rc == REG_EPAREN);
    CHECK(regerror(rc, &re, buf, sizeof buf) > 1 && buf[0]);
    printf("regex ok\n");
}

static void test_fnmatch(void) {
    CHECK(fnmatch("*.c", "main.c", 0) == 0);
    CHECK(fnmatch("*.c", "main.h", 0) == FNM_NOMATCH);
    CHECK(fnmatch("*", "dir/file", 0) == 0);
    CHECK(fnmatch("*", "dir/file", FNM_PATHNAME) == FNM_NOMATCH);  // 2 on Darwin, 1 on glibc
    CHECK(fnmatch("a\\*", "a*", 0) == 0);
    CHECK(fnmatch("a\\*", "a\\xyz", 0) == FNM_NOMATCH);       // \* is a literal star...
    CHECK(fnmatch("a\\*", "a\\xyz", FNM_NOESCAPE) == 0);      // ...unless escapes are off
    CHECK(fnmatch("*", ".hidden", FNM_PERIOD) == FNM_NOMATCH);
    CHECK(fnmatch("ABC", "abc", FNM_CASEFOLD) == 0);
    printf("fnmatch ok\n");
}

static int cmp_int(const void *a, const void *b) { return *(const int *)a - *(const int *)b; }
static int walked;
static void walker(const void *node, VISIT v, int level) {
    (void)node, (void)level;
    if (v == leaf || v == postorder) walked++;
}

static void test_tsearch(void) {
    static int keys[] = {50, 20, 80, 10, 30};
    void *root = NULL;
    for (int i = 0; i < 5; i++) CHECK(tsearch(&keys[i], &root, cmp_int) != NULL);
    int k = 30;
    void *n = tfind(&k, &root, cmp_int);
    CHECK(n && **(int **)n == 30);
    k = 31;
    CHECK(tfind(&k, &root, cmp_int) == NULL);
    twalk(root, walker);
    CHECK(walked == 5);
    k = 20;
    CHECK(tdelete(&k, &root, cmp_int) != NULL);
    CHECK(tfind(&k, &root, cmp_int) == NULL);
    printf("tsearch ok\n");
}

static void test_locale_and_ids(void) {
    CHECK(strcmp(nl_langinfo(CODESET), "US-ASCII") == 0);
    CHECK(strcmp(nl_langinfo(DAY_1), "Sunday") == 0);
    CHECK(strcmp(nl_langinfo(MON_1), "January") == 0);
    CHECK(strcmp(nl_langinfo(RADIXCHAR), ".") == 0);
    struct passwd *pw = getpwuid(getuid());
    CHECK(pw != NULL);
    if (pw) {
        CHECK(pw->pw_uid == getuid());
        CHECK(pw->pw_name && pw->pw_name[0]);
        CHECK(pw->pw_dir && pw->pw_dir[0] == '/');
        CHECK(pw->pw_shell != NULL);
        CHECK(pw->pw_class != NULL);
    }
    char path[256];
    CHECK(confstr(_CS_PATH, path, sizeof path) > 1 && strstr(path, "/bin"));
    CHECK(pathconf("/", _PC_NAME_MAX) >= 255);
    CHECK(wcslen(L"wide") == 4 && wcscmp(L"a", L"b") < 0 && *wcschr(L"xyz", L'y') == L'y');
    wchar_t wbuf[32];
    CHECK(swprintf(wbuf, 32, L"%d-%ls-%s", 42, L"wide", "narrow") == 14 && wcscmp(wbuf, L"42-wide-narrow") == 0);
    CHECK(swprintf(wbuf, 4, L"%s", "too long") == -1);
    imaxdiv_t d = imaxdiv(-17, 5);
    CHECK(d.quot == -3 && d.rem == -2);
    printf("locale/ids ok\n");
}

static void test_wctype(void) {
    wctype_t alpha = wctype("alpha"), digit = wctype("digit");
    CHECK(alpha != 0 && digit != 0 && alpha != digit);
    CHECK(iswctype(L'a', alpha) && !iswctype(L'1', alpha));
    CHECK(iswctype(L'7', digit) && !iswctype(L'x', digit));
    CHECK(wctype("no-such-class") == 0 && !iswctype(L'a', 0));
    wctrans_t up = wctrans("toupper"), lo = wctrans("tolower");
    CHECK(up != 0 && lo != 0 && up != lo);
    CHECK(towctrans(L'a', up) == L'A' && towctrans(L'Q', lo) == L'q');
    CHECK(wctrans("rot13") == 0 && towctrans(L'a', 0) == L'a');
    printf("wctype ok\n");
}

static void test_wait(char *binary) {
    extern char **environ;
    pid_t p = fork();
    if (p == 0) _exit(3);
    int st = 0;
    CHECK(waitpid(p, &st, 0) == p);
    CHECK(WIFEXITED(st) && WEXITSTATUS(st) == 3);
    p = fork();
    if (p == 0) {
        for (;;) pause();
    }
    CHECK(kill(p, SIGUSR1) == 0);  // 30 on Darwin, 10 on Linux
    CHECK(waitpid(p, &st, 0) == p);
    CHECK(WIFSIGNALED(st) && WTERMSIG(st) == SIGUSR1);
    CHECK(waitpid(-1, &st, WNOHANG) == -1 && errno == ECHILD);
    p = fork();
    if (p == 0) {
        char *args[] = {binary, "--exec-child", NULL};
        execve(binary, args, environ);
        _exit(127);
    }
    CHECK(p > 0 && waitpid(p, &st, 0) == p);
    CHECK(WIFEXITED(st) && WEXITSTATUS(st) == 42);
    printf("wait ok\n");
}

static void test_select_and_net(void) {
    struct timeval t0, t1, tv = {0, 20000};
    gettimeofday(&t0, NULL);
    CHECK(select(0, NULL, NULL, NULL, &tv) == 0);
    gettimeofday(&t1, NULL);
    long us = (t1.tv_sec - t0.tv_sec) * 1000000L + (t1.tv_usec - t0.tv_usec);
    CHECK(us >= 15000 && us < 2000000);
    int fds[2];
    CHECK(pipe(fds) == 0);
    CHECK(write(fds[1], "x", 1) == 1);
    fd_set r;
    FD_ZERO(&r);
    FD_SET(fds[0], &r);
    struct timeval z = {1, 0};
    CHECK(select(fds[0] + 1, &r, NULL, NULL, &z) == 1 && FD_ISSET(fds[0], &r));
    close(fds[0]);
    close(fds[1]);

    struct addrinfo hints, *res = NULL;
    memset(&hints, 0, sizeof hints);
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    hints.ai_flags = AI_NUMERICHOST | AI_NUMERICSERV;
    CHECK(getaddrinfo("127.0.0.1", "8080", &hints, &res) == 0);
    if (res) {
        CHECK(res->ai_family == AF_INET && res->ai_addrlen == sizeof(struct sockaddr_in));
        const struct sockaddr_in *sin = (const struct sockaddr_in *)res->ai_addr;
        CHECK(sin->sin_len == sizeof(struct sockaddr_in) && sin->sin_family == AF_INET);
        CHECK(ntohs(sin->sin_port) == 8080 && sin->sin_addr.s_addr == htonl(0x7f000001));
        int s = socket(AF_INET, SOCK_STREAM, 0);
        CHECK(s >= 0);
        struct sockaddr_in any = {sizeof any, AF_INET, 0, {htonl(0x7f000001)}, {0}};
        CHECK(bind(s, (const struct sockaddr *)&any, sizeof any) == 0);
        struct sockaddr_in got;
        socklen_t len = sizeof got;
        CHECK(getsockname(s, (struct sockaddr *)&got, &len) == 0);
        CHECK(got.sin_family == AF_INET && got.sin_len == sizeof got && ntohs(got.sin_port) != 0);
        close(s);
        freeaddrinfo(res);
    }
    CHECK(getaddrinfo("not a host", NULL, &hints, &res) == EAI_NONAME);
    CHECK(strlen(gai_strerror(EAI_NONAME)) > 0);
    printf("select/net ok\n");
}

static void test_stdio_macros(const char *tmp) {
    FILE *f = fopen(tmp, "w+");
    CHECK(f != NULL);
    if (!f) return;
    for (const char *p = "inline stdio\n"; *p; p++) putc_unlocked(*p, f);
    CHECK(fileno_unlocked(f) == fileno(f));
    rewind(f);
    char got[32];
    int n = 0, c;
    while ((c = getc_unlocked(f)) != EOF && n < 31) got[n++] = (char)c;
    got[n] = 0;
    CHECK(strcmp(got, "inline stdio\n") == 0);
    CHECK(feof_unlocked(f) && !ferror_unlocked(f));
    CHECK(fclose(f) == 0);
    unlink(tmp);
    for (const char *p = "putchar_unlocked ok\n"; *p; p++) putchar_unlocked(*p);
    FILE *pp = popen("echo from-popen", "r");
    CHECK(pp != NULL);
    if (pp) {
        char line[64] = {0};
        CHECK(fgets(line, sizeof line, pp) && strcmp(line, "from-popen\n") == 0);
        CHECK(pclose(pp) == 0);
    }
    printf("stdio macros ok\n");
}

int main(int argc, char **argv) {
    if (argc == 2 && strcmp(argv[1], "--exec-child") == 0) return 42;
    test_regex();
    test_fnmatch();
    test_tsearch();
    test_locale_and_ids();
    test_wctype();
    test_wait(argv[0]);
    test_select_and_net();
    test_stdio_macros(argc > 1 ? argv[1] : "/tmp/boxarm_posix_suite.tmp");
    printf("%d checks, %d failed\n", checks, failures);
    return failures != 0;
}
