/* libSystem functions whose native glibc twin has the same ABI-level meaning,
 * so the generic signature-driven marshaller can call it directly.
 *
 * Signature letters are documented in thunks.h. Anything needing value or
 * struct translation lives in libsystem.cpp instead.
 *
 * Kept in C so that taking the address of a libc function is unambiguous
 * (glibc's C++ headers overload strchr & co.). This table is the seed for the
 * header-driven generator planned for Milestone 3.
 */
#define _GNU_SOURCE
#include <ctype.h>
#include <dirent.h>
#include <err.h>
#include <grp.h>
#include <iconv.h>
#include <inttypes.h>
#include <fcntl.h>
#include <libgen.h>
#include <locale.h>
#include <malloc.h>
#include <math.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <termios.h>
#include <sys/time.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#include <netdb.h>
#include <wchar.h>
#include <wctype.h>

#include "thunks/libsystem_generic.h"

#define T(name, sig) {#name, sig, (void*)(name)}
#define TN(name, sig, native) {#name, sig, (void*)(native)}
#define TS(str, sig, native) {str, sig, (void*)(native)}

const struct boxarm_generic_thunk boxarm_generic_thunks[] = {
    /* string.h / strings.h */
    T(strlen, "L:p"), T(strnlen, "L:pL"), T(strcmp, "i:pp"), T(strncmp, "i:ppL"), T(strcasecmp, "i:pp"),
    T(strncasecmp, "i:ppL"), T(strcpy, "p:pp"), T(strncpy, "p:ppL"), T(strcat, "p:pp"), T(strncat, "p:ppL"),
    T(strchr, "p:pi"), T(strrchr, "p:pi"), T(strstr, "p:pp"), T(strcasestr, "p:pp"), T(strdup, "p:p"),
    T(strndup, "p:pL"), T(strtok, "p:pp"), T(strtok_r, "p:ppp"), T(strsep, "p:pp"), T(strspn, "L:pp"),
    T(strcspn, "L:pp"), T(strpbrk, "p:pp"), T(strcoll, "i:pp"), T(strxfrm, "L:ppL"), T(memcpy, "p:ppL"),
    T(memmove, "p:ppL"), T(memset, "p:piL"), T(memcmp, "i:ppL"), T(memchr, "p:piL"), T(memmem, "p:pLpL"),
    T(bzero, "v:pL"), TN(__bzero, "v:pL", bzero), T(bcmp, "i:ppL"), T(bcopy, "v:ppL"), T(stpcpy, "p:pp"),
    T(stpncpy, "p:ppL"), T(strlcpy, "L:ppL"), T(strlcat, "L:ppL"), T(index, "p:pi"), T(rindex, "p:pi"),
    T(ffs, "i:i"), T(ffsl, "i:l"),

    /* stdlib.h */
    T(malloc, "p:L"), T(calloc, "p:LL"), T(realloc, "p:pL"), T(free, "v:p"), T(valloc, "p:L"),
    T(aligned_alloc, "p:LL"), T(posix_memalign, "i:pLL"), TN(malloc_size, "L:p", malloc_usable_size),
    T(atoi, "i:p"), T(atol, "l:p"), T(atoll, "l:p"), T(atof, "d:p"), T(strtol, "l:ppi"), T(strtoul, "L:ppi"),
    T(strtoll, "l:ppi"), T(strtoull, "L:ppi"), T(strtoq, "l:ppi"), T(strtouq, "L:ppi"), T(strtod, "d:pp"),
    T(strtof, "f:pp"), TN(strtold, "d:pp", strtod), /* Apple arm64 long double == double */
    T(strtoimax, "l:ppi"), T(strtoumax, "L:ppi"), T(abs, "i:i"), T(labs, "l:l"), T(llabs, "l:l"),
    T(div, "l:ii"), /* div_t is 8 bytes: x0 on arm64, rax on x86_64 */
    T(getenv, "p:p"), T(setenv, "i:ppi"), T(unsetenv, "i:p"), T(putenv, "i:p"), T(rand, "i:"),
    T(srand, "v:u"), T(rand_r, "i:p"), T(random, "l:"), T(srandom, "v:u"), T(drand48, "d:"),
    T(erand48, "d:p"), T(lrand48, "l:"), T(mrand48, "l:"), T(srand48, "v:l"), T(system, "i:p"),
    T(mkstemp, "i:p"), T(mkdtemp, "p:p"), T(mktemp, "p:p"), T(realpath, "p:pp"), T(arc4random, "u:"),
    T(arc4random_uniform, "u:u"), T(arc4random_buf, "v:pL"), T(getentropy, "i:pL"), T(abort, "v:"), T(_exit, "v:i"),
    TN(_Exit, "v:i", _exit), T(getsubopt, "i:ppp"),

    /* stdio.h */
    T(fopen, "F:pp"), TS("fopen$DARWIN_EXTSN", "F:pp", fopen), T(fdopen, "F:ip"), T(freopen, "F:ppF"), T(fflush, "i:F"),
    T(fread, "L:pLLF"), T(fwrite, "L:pLLF"), T(fgets, "p:piF"), T(fputs, "i:pF"), T(puts, "i:p"),
    T(fputc, "i:iF"), T(putc, "i:iF"), T(putchar, "i:i"), T(fgetc, "i:F"), T(getc, "i:F"), T(getchar, "i:"),
    T(ungetc, "i:iF"), T(putc_unlocked, "i:iF"), T(getc_unlocked, "i:F"), T(putchar_unlocked, "i:i"),
    T(getchar_unlocked, "i:"), T(flockfile, "v:F"), T(funlockfile, "v:F"), T(fseek, "i:Fli"), T(ftell, "l:F"),
    T(fseeko, "i:Fli"), T(ftello, "l:F"), T(rewind, "v:F"), T(feof, "i:F"), T(ferror, "i:F"),
    T(clearerr, "v:F"), T(fileno, "i:F"), T(setvbuf, "i:FpiL"), T(setbuf, "v:Fp"), T(setbuffer, "v:Fpi"),
    T(getline, "l:ppF"), T(getdelim, "l:ppiF"), T(perror, "v:p"), T(remove, "i:p"),
    T(rename, "i:pp"), T(tmpfile, "F:"), T(popen, "F:pp"), T(fmemopen, "F:pLp"),
    T(open_memstream, "F:pp"), T(printf, "i:pV"), T(fprintf, "i:FpV"), T(sprintf, "i:ppV"),
    T(snprintf, "i:pLpV"), T(dprintf, "i:ipV"), T(asprintf, "i:ppV"), TN(vprintf, "i:pA", printf),
    TN(vfprintf, "i:FpA", fprintf), TN(vsprintf, "i:ppA", sprintf), TN(vsnprintf, "i:pLpA", snprintf),
    TN(vasprintf, "i:ppA", asprintf), TN(vdprintf, "i:ipA", dprintf), T(scanf, "i:pW"), T(fscanf, "i:FpW"),
    T(sscanf, "i:ppW"), TN(vscanf, "i:pB", scanf), TN(vfscanf, "i:FpB", fscanf), TN(vsscanf, "i:ppB", sscanf),

    /* err.h */
    T(err, "v:ipV"), T(errx, "v:ipV"), T(warn, "v:pV"), T(warnx, "v:pV"), TN(verr, "v:ipA", err),
    TN(verrx, "v:ipA", errx), TN(vwarn, "v:pA", warn), TN(vwarnx, "v:pA", warnx),

    /* ctype.h (functions; Darwin's inline versions use _DefaultRuneLocale) */
    T(isalnum, "i:i"), T(isalpha, "i:i"), T(isblank, "i:i"), T(iscntrl, "i:i"), T(isdigit, "i:i"),
    T(isgraph, "i:i"), T(islower, "i:i"), T(isprint, "i:i"), T(ispunct, "i:i"), T(isspace, "i:i"),
    T(isupper, "i:i"), T(isxdigit, "i:i"), T(isascii, "i:i"), T(toascii, "i:i"), T(tolower, "i:i"),
    T(toupper, "i:i"), TN(__tolower, "i:i", tolower), TN(__toupper, "i:i", toupper), TN(___tolower, "i:i", tolower), TN(___toupper, "i:i", toupper),

    /* math.h */
    T(sin, "d:d"), T(cos, "d:d"), T(tan, "d:d"), T(asin, "d:d"), T(acos, "d:d"), T(atan, "d:d"),
    T(atan2, "d:dd"), T(sinh, "d:d"), T(cosh, "d:d"), T(tanh, "d:d"), T(asinh, "d:d"), T(acosh, "d:d"),
    T(atanh, "d:d"), T(exp, "d:d"), T(exp2, "d:d"), T(expm1, "d:d"), T(log, "d:d"), T(log2, "d:d"),
    T(log10, "d:d"), T(log1p, "d:d"), T(pow, "d:dd"), T(sqrt, "d:d"), T(cbrt, "d:d"), T(hypot, "d:dd"),
    T(fabs, "d:d"), T(floor, "d:d"), T(ceil, "d:d"), T(round, "d:d"), T(trunc, "d:d"), T(rint, "d:d"),
    T(nearbyint, "d:d"), T(fmod, "d:dd"), T(remainder, "d:dd"), T(fmin, "d:dd"), T(fmax, "d:dd"),
    T(fdim, "d:dd"), T(fma, "d:ddd"), T(copysign, "d:dd"), T(nextafter, "d:dd"), T(ldexp, "d:di"),
    T(frexp, "d:dp"), T(modf, "d:dp"), T(scalbn, "d:di"), T(logb, "d:d"), T(ilogb, "i:d"), T(erf, "d:d"),
    T(erfc, "d:d"), T(tgamma, "d:d"), T(lgamma, "d:d"), T(lround, "l:d"), T(llround, "l:d"), T(lrint, "l:d"),
    T(nan, "d:p"), T(sinf, "f:f"), T(cosf, "f:f"), T(tanf, "f:f"), T(atan2f, "f:ff"), T(expf, "f:f"),
    T(logf, "f:f"), T(log2f, "f:f"), T(log10f, "f:f"), T(powf, "f:ff"), T(sqrtf, "f:f"), T(fabsf, "f:f"),
    T(floorf, "f:f"), T(ceilf, "f:f"), T(roundf, "f:f"), T(truncf, "f:f"), T(fmodf, "f:ff"),
    T(fminf, "f:ff"), T(fmaxf, "f:ff"), T(hypotf, "f:ff"), T(lroundf, "l:f"),

    /* time.h / sys/time.h */
    T(time, "l:p"), T(clock, "L:"), T(difftime, "d:ll"), T(mktime, "l:p"), T(timegm, "l:p"),
    T(localtime, "p:p"), T(localtime_r, "p:pp"), T(gmtime, "p:p"), T(gmtime_r, "p:pp"),
    T(strftime, "L:pLpp"), T(strptime, "p:ppp"), T(ctime, "p:p"), T(ctime_r, "p:pp"), T(asctime, "p:p"),
    T(asctime_r, "p:pp"), T(tzset, "v:"), T(gettimeofday, "i:pp"), T(nanosleep, "i:pp"), T(sleep, "u:u"),
    T(usleep, "i:u"),

    /* unistd.h and friends */
    T(read, "l:ipL"), T(write, "l:ipL"), T(pread, "l:ipLl"), T(pwrite, "l:ipLl"), T(close, "i:i"),
    T(lseek, "l:ili"), T(access, "i:pi"), T(unlink, "i:p"), T(rmdir, "i:p"), T(mkdir, "i:pu"),
    T(chdir, "i:p"), T(fchdir, "i:i"), T(getcwd, "p:pL"), T(getpid, "i:"), T(getppid, "i:"),
    T(getuid, "u:"), T(geteuid, "u:"), T(getgid, "u:"), T(getegid, "u:"), T(getpgrp, "i:"),
    T(setsid, "i:"), T(isatty, "i:i"), T(dup, "i:i"), T(dup2, "i:ii"), T(pipe, "i:p"), T(link, "i:pp"),
    T(symlink, "i:pp"), T(readlink, "l:ppL"), T(chmod, "i:pu"), T(fchmod, "i:iu"), T(chown, "i:puu"),
    T(fchown, "i:iuu"), T(lchown, "i:puu"), T(umask, "u:u"), T(truncate, "i:pl"), T(ftruncate, "i:il"),
    T(fsync, "i:i"), T(getpagesize, "i:"), T(gethostname, "i:pL"), T(getlogin, "p:"), T(ttyname, "p:i"),
    T(alarm, "u:u"), T(pause, "i:"), T(fork, "i:"), T(execv, "i:pp"), T(execvp, "i:pp"),
    T(execve, "i:ppp"), T(basename, "p:p"), T(dirname, "p:p"),
    T(opendir, "p:p"), T(fdopendir, "p:i"), T(closedir, "i:p"), T(rewinddir, "v:p"), T(dirfd, "i:p"),

    /* locale.h */
    T(localeconv, "p:"),

    /* more unistd.h: ids, groups, terminals */
    T(setuid, "i:u"), T(setgid, "i:u"), T(seteuid, "i:u"), T(setegid, "i:u"), T(setpgid, "i:ii"),
    T(getpgid, "i:i"), T(getsid, "i:i"), T(getgroups, "i:ip"), T(getdtablesize, "i:"),
    T(tcgetpgrp, "i:i"), T(tcsetpgrp, "i:ii"), T(tcdrain, "i:i"), T(tcsendbreak, "i:ii"),
    T(ttyname_r, "i:ipL"), T(ctermid, "p:p"), T(getlogin_r, "i:pL"), T(fpathconf, "l:ii"),

    /* grp.h: struct group has the same layout on both */
    T(getgrent, "p:"), T(setgrent, "v:"), T(endgrent, "v:"), T(getgrgid, "p:u"), T(getgrnam, "p:p"),

    /* netdb.h: struct servent / protoent have the same layout */
    T(getservent, "p:"), T(setservent, "v:i"), T(endservent, "v:"), T(getservbyname, "p:pp"),
    T(getservbyport, "p:ip"), T(getprotobyname, "p:p"),

    /* sys/resource.h: struct rusage is layout-compatible for reading */
    T(getrusage, "i:ip"),

    /* math (Apple arm64 long double == double) */
    TN(frexpl, "d:dp", frexp), TN(ldexpl, "d:di", ldexp), TN(fabsl, "d:d", fabs), TN(modfl, "d:dp", modf),

    /* wchar.h / wctype.h: wchar_t is 32-bit on both; Darwin's 128-byte
       mbstate_t has room for glibc's 8 */
    T(btowc, "u:i"), T(wctob, "i:u"), T(mblen, "i:pL"), T(mbrlen, "L:pLp"), T(mbrtowc, "L:ppLp"),
    T(mbsinit, "i:p"), T(mbsnrtowcs, "L:ppLLp"), T(mbsrtowcs, "L:ppLp"), T(mbstowcs, "L:ppL"),
    T(mbtowc, "i:ppL"), T(wcrtomb, "L:pup"), T(wcschr, "p:pu"), T(wcsrchr, "p:pu"), T(wcscmp, "i:pp"),
    T(wcscoll, "i:pp"), T(wcsdup, "p:p"), T(wcslen, "L:p"), T(wcsncmp, "i:ppL"), T(wcscpy, "p:pp"),
    T(wcsncpy, "p:ppL"), T(wcscat, "p:pp"), T(wcsnrtombs, "L:ppLLp"), T(wcsrtombs, "L:ppLp"),
    T(wcstombs, "L:ppL"), T(wcswidth, "i:pL"), T(wctomb, "i:pu"), T(wcwidth, "i:u"), T(wmemchr, "p:puL"),
    T(wmemcpy, "p:ppL"), T(wmemmove, "p:ppL"), T(wmemset, "p:puL"), T(wmemcmp, "i:ppL"),
    T(wcstol, "l:ppi"), T(wcstoul, "L:ppi"), T(towlower, "u:u"), T(towupper, "u:u"),
    T(iswalnum, "i:u"), T(iswalpha, "i:u"), T(iswblank, "i:u"), T(iswcntrl, "i:u"), T(iswdigit, "i:u"),
    T(iswgraph, "i:u"), T(iswlower, "i:u"), T(iswprint, "i:u"), T(iswpunct, "i:u"), T(iswspace, "i:u"),
    T(iswupper, "i:u"), T(iswxdigit, "i:u"), T(wctype, "L:p"), T(iswctype, "i:uL"), T(wctrans, "L:p"),
    T(towctrans, "u:uL"),

    /* libiconv (bound by name from /usr/lib/libiconv.2.dylib) */
    T(iconv_open, "p:pp"), T(iconv, "L:ppppp"), T(iconv_close, "i:p"),
    TN(libiconv_open, "p:pp", iconv_open), TN(libiconv, "L:ppppp", iconv), TN(libiconv_close, "i:p", iconv_close),

    /* pthread.h (single-threaded subset) */
    T(pthread_self, "p:"), T(pthread_equal, "i:pp"),
};

const unsigned long boxarm_generic_thunks_count = sizeof(boxarm_generic_thunks) / sizeof(boxarm_generic_thunks[0]);
