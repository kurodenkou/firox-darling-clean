// libSystem functions whose Darwin structs, flags or constants differ from
// glibc's: termios, regex, locale_t, nl_langinfo, passwd, sockets and
// addrinfo, timeval-taking calls, wait status, rwlocks, tsearch, plus the
// CoreFoundation corner libintl touches. Darwin values are from Apple's
// open-source xnu and Libc headers.
#include <dlfcn.h>
#include <fnmatch.h>
#include <inttypes.h>
#include <langinfo.h>
#include <locale.h>
#include <netdb.h>
#include <netinet/in.h>
#include <pthread.h>
#include <wctype.h>
#include <pwd.h>
#include <regex.h>
#include <search.h>
#include <signal.h>
#include <sys/mman.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <termios.h>
#include <unistd.h>

#include <cerrno>
#include <cstdio>
#include <cwchar>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>
#include <algorithm>

#include "cpu/cpu.h"
#include "darwin/abi.h"
#include "log.h"
#include "thunks/thunks.h"

namespace boxarm {

namespace {

namespace dw = darwin;

template <typename T = void>
T* gp(uint64_t v) {
    return reinterpret_cast<T*>(v);
}
uint64_t hp(const void* p) { return reinterpret_cast<uint64_t>(p); }
uint64_t sext32(int v) { return static_cast<uint64_t>(static_cast<int64_t>(v)); }
void fail(CallCtx& c, int linux_errno, uint64_t ret = static_cast<uint64_t>(-1)) {
    errno = linux_errno;
    c.ret(ret);
}

void add(ThunkManager& m, const char* name, ThunkHandler h) {
    ThunkDef d;
    d.name = name;
    d.handler = h;
    m.add(std::move(d));
}

// ---------------------------------------------------------------------------
// termios
// ---------------------------------------------------------------------------

void h_tcgetattr(CallCtx& c) {
    struct termios t;
    if (::tcgetattr(int(c.arg(0)), &t) != 0) return c.ret(static_cast<uint64_t>(-1));
    dw::termios_from_linux(t, *gp<dw::Termios>(c.arg(1)));
    c.ret(0);
}

void h_tcsetattr(CallCtx& c) {
    const int fd = int(c.arg(0));
    const int act = int(c.arg(1)) & ~0x10;  // TCSASOFT
    struct termios t;
    if (::tcgetattr(fd, &t) != 0) return c.ret(static_cast<uint64_t>(-1));
    dw::termios_to_linux(*gp<const dw::Termios>(c.arg(2)), t);
    if (act < 0 || act > 2) return fail(c, EINVAL);
    c.ret(sext32(::tcsetattr(fd, act, &t)));  // TCSANOW/DRAIN/FLUSH = 0/1/2 on both
}

void h_tcflush(CallCtx& c) {
    int q;
    switch (int(c.arg(1))) {
    case 1: q = TCIFLUSH; break;
    case 2: q = TCOFLUSH; break;
    case 3: q = TCIOFLUSH; break;
    default: return fail(c, EINVAL);
    }
    c.ret(sext32(::tcflush(int(c.arg(0)), q)));
}

void h_tcflow(CallCtx& c) {  // TCOOFF 1, TCOON 2, TCIOFF 3, TCION 4 (Linux 0..3)
    const int a = int(c.arg(1));
    if (a < 1 || a > 4) return fail(c, EINVAL);
    c.ret(sext32(::tcflow(int(c.arg(0)), a - 1)));
}

void h_cfgetospeed(CallCtx& c) { c.ret(gp<dw::Termios>(c.arg(0))->c_ospeed); }
void h_cfgetispeed(CallCtx& c) { c.ret(gp<dw::Termios>(c.arg(0))->c_ispeed); }
void h_cfsetospeed(CallCtx& c) {
    gp<dw::Termios>(c.arg(0))->c_ospeed = c.arg(1);
    c.ret(0);
}
void h_cfsetispeed(CallCtx& c) {
    gp<dw::Termios>(c.arg(0))->c_ispeed = c.arg(1);
    c.ret(0);
}
void h_cfsetspeed(CallCtx& c) {
    auto* t = gp<dw::Termios>(c.arg(0));
    t->c_ispeed = t->c_ospeed = c.arg(1);
    c.ret(0);
}
void h_cfmakeraw(CallCtx& c) {
    auto* t = gp<dw::Termios>(c.arg(0));
    struct termios l {};
    dw::termios_to_linux(*t, l);
    ::cfmakeraw(&l);
    dw::termios_from_linux(l, *t);
}

// ---------------------------------------------------------------------------
// regex: Darwin regex_t is 32 bytes {re_magic, re_nsub, re_endp, re_g}; the
// host regex_t lives on the heap, pointed to by re_g. regmatch_t offsets are
// 64-bit on Darwin, int on glibc.
// ---------------------------------------------------------------------------

struct DarwinRegex {
    int32_t re_magic;
    int32_t pad;
    uint64_t re_nsub;
    uint64_t re_endp;
    regex_t* re_g;
};
constexpr int32_t kRegexMagic = 0xf265;

void h_regcomp(CallCtx& c) {
    auto* r = gp<DarwinRegex>(c.arg(0));
    const int df = int(c.arg(2));
    int f = 0;
    if (df & 0x1) f |= REG_EXTENDED;
    if (df & 0x2) f |= REG_ICASE;
    if (df & 0x4) f |= REG_NOSUB;
    if (df & 0x8) f |= REG_NEWLINE;
    if (df & 0x10) BOXARM_WARN("regcomp: REG_NOSPEC not supported");
    auto* host = new regex_t;
    const int rc = ::regcomp(host, gp<const char>(c.arg(1)), f);
    if (rc != 0) {
        delete host;
        return c.ret(sext32(rc));  // error codes match (POSIX order)
    }
    r->re_magic = kRegexMagic;
    r->re_nsub = host->re_nsub;
    r->re_endp = 0;
    r->re_g = host;
    c.ret(0);
}

void h_regexec(CallCtx& c) {
    auto* r = gp<DarwinRegex>(c.arg(0));
    if (r->re_magic != kRegexMagic || !r->re_g) return c.ret(2);  // REG_BADPAT
    const size_t n = c.arg(2);
    auto* dm = gp<int64_t>(c.arg(3));  // regmatch_t[n] {rm_so, rm_eo}
    const int df = int(c.arg(4));
    int f = df & (REG_NOTBOL | REG_NOTEOL);  // 1, 2 on both
    std::vector<regmatch_t> m(n ? n : 1);
    if (df & 0x4) {  // REG_STARTEND
        f |= REG_STARTEND;
        m[0].rm_so = static_cast<regoff_t>(dm[0]);
        m[0].rm_eo = static_cast<regoff_t>(dm[1]);
    }
    const int rc = ::regexec(r->re_g, gp<const char>(c.arg(1)), n, n ? m.data() : nullptr, f);
    if (rc == 0 && dm)
        for (size_t i = 0; i < n; i++) {
            dm[2 * i] = m[i].rm_so;
            dm[2 * i + 1] = m[i].rm_eo;
        }
    c.ret(sext32(rc));
}

void h_regerror(CallCtx& c) {
    auto* r = gp<DarwinRegex>(c.arg(1));
    const regex_t* host = (r && r->re_magic == kRegexMagic) ? r->re_g : nullptr;
    c.ret(::regerror(int(c.arg(0)), host, gp<char>(c.arg(2)), c.arg(3)));
}

void h_regfree(CallCtx& c) {
    auto* r = gp<DarwinRegex>(c.arg(0));
    if (r->re_magic != kRegexMagic || !r->re_g) return;
    ::regfree(r->re_g);
    delete r->re_g;
    r->re_g = nullptr;
    r->re_magic = 0;
}

// ---------------------------------------------------------------------------
// fnmatch: FNM_NOESCAPE and FNM_PATHNAME are swapped
// ---------------------------------------------------------------------------

void h_fnmatch(CallCtx& c) {
    const int df = int(c.arg(2));
    int f = 0;
    if (df & 0x01) f |= FNM_NOESCAPE;
    if (df & 0x02) f |= FNM_PATHNAME;
    if (df & 0x04) f |= FNM_PERIOD;
    if (df & 0x08) f |= FNM_LEADING_DIR;
    if (df & 0x10) f |= FNM_CASEFOLD;
    c.ret(sext32(::fnmatch(gp<const char>(c.arg(0)), gp<const char>(c.arg(1)), f)));
}

// ---------------------------------------------------------------------------
// locale_t
// ---------------------------------------------------------------------------

int locale_mask_to_linux(int dm) {
    int m = 0;
    if (dm & 0x01) m |= LC_COLLATE_MASK;
    if (dm & 0x02) m |= LC_CTYPE_MASK;
    if (dm & 0x04) m |= LC_MESSAGES_MASK;
    if (dm & 0x08) m |= LC_MONETARY_MASK;
    if (dm & 0x10) m |= LC_NUMERIC_MASK;
    if (dm & 0x20) m |= LC_TIME_MASK;
    return m;
}

void h_newlocale(CallCtx& c) {
    const char* name = gp<const char>(c.arg(1));
    c.ret(hp(::newlocale(locale_mask_to_linux(int(c.arg(0))), name ? name : "C", gp<__locale_struct>(c.arg(2)))));
}
void h_uselocale(CallCtx& c) { c.ret(hp(::uselocale(gp<__locale_struct>(c.arg(0))))); }
void h_freelocale(CallCtx& c) {
    if (c.arg(0) && c.arg(0) != static_cast<uint64_t>(-1)) ::freelocale(gp<__locale_struct>(c.arg(0)));
}
void h_duplocale(CallCtx& c) { c.ret(hp(::duplocale(gp<__locale_struct>(c.arg(0))))); }

void h_querylocale(CallCtx& c) {  // querylocale(mask, loc): name of the lowest category in mask
    const int dm = int(c.arg(0));
    static const int kCats[] = {LC_COLLATE, LC_CTYPE, LC_MESSAGES, LC_MONETARY, LC_NUMERIC, LC_TIME};
    int cat = LC_CTYPE;
    for (int i = 0; i < 6; i++)
        if (dm & (1 << i)) {
            cat = kCats[i];
            break;
        }
    locale_t loc = gp<__locale_struct>(c.arg(1));
    if (!loc) return c.ret(hp("C"));
    if (loc == LC_GLOBAL_LOCALE) return c.ret(hp(::setlocale(cat, nullptr)));
    c.ret(hp(::nl_langinfo_l(_NL_ITEM(cat, 0xffff) /* _NL_LOCALE_NAME */, loc)));
}

void h_mb_cur_max(CallCtx& c) { c.ret(sext32(static_cast<int>(MB_CUR_MAX))); }
void h_mb_cur_max_l(CallCtx& c) {
    locale_t loc = gp<__locale_struct>(c.arg(0));
    if (!loc || loc == LC_GLOBAL_LOCALE) return c.ret(sext32(static_cast<int>(MB_CUR_MAX)));
    locale_t old = ::uselocale(loc);
    const int r = static_cast<int>(MB_CUR_MAX);
    ::uselocale(old);
    c.ret(sext32(r));
}

nl_item langinfo_to_linux(int d) {
    if (d >= 7 && d <= 13) return DAY_1 + (d - 7);
    if (d >= 14 && d <= 20) return ABDAY_1 + (d - 14);
    if (d >= 21 && d <= 32) return MON_1 + (d - 21);
    if (d >= 33 && d <= 44) return ABMON_1 + (d - 33);
    switch (d) {
    case 0: return CODESET;
    case 1: return D_T_FMT;
    case 2: return D_FMT;
    case 3: return T_FMT;
    case 4: return T_FMT_AMPM;
    case 5: return AM_STR;
    case 6: return PM_STR;
    case 45: return ERA;
    case 46: return ERA_D_FMT;
    case 47: return ERA_D_T_FMT;
    case 48: return ERA_T_FMT;
    case 49: return ALT_DIGITS;
    case 50: return RADIXCHAR;
    case 51: return THOUSEP;
    case 52: return YESEXPR;
    case 53: return NOEXPR;
    case 56: return CRNCYSTR;
    default: return -1;
    }
}

const char* darwin_langinfo(int item, locale_t loc) {
    if (item == 57) return "md";  // D_MD_ORDER
    if (item == 54) return "yes";
    if (item == 55) return "no";
    const nl_item n = langinfo_to_linux(item);
    if (n == -1) return "";
    const char* r = loc ? ::nl_langinfo_l(n, loc) : ::nl_langinfo(n);
    // glibc says "ANSI_X3.4-1968" for the C locale; Darwin says "US-ASCII".
    if (item == 0 && r && !std::strcmp(r, "ANSI_X3.4-1968")) return "US-ASCII";
    return r;
}

void h_nl_langinfo(CallCtx& c) { c.ret(hp(darwin_langinfo(int(c.arg(0)), nullptr))); }
void h_nl_langinfo_l(CallCtx& c) {
    locale_t loc = gp<__locale_struct>(c.arg(1));
    if (loc == LC_GLOBAL_LOCALE) loc = nullptr;
    c.ret(hp(darwin_langinfo(int(c.arg(0)), loc)));
}

// ---------------------------------------------------------------------------
// confstr / pathconf
// ---------------------------------------------------------------------------

void h_confstr(CallCtx& c) {
    int name;
    switch (int(c.arg(0))) {
    case 1: name = _CS_PATH; break;
    case 65537: {  // _CS_DARWIN_USER_DIR
        const char* v = "/tmp/";
        if (c.arg(1) && c.arg(2)) {
            std::strncpy(gp<char>(c.arg(1)), v, c.arg(2));
            gp<char>(c.arg(1))[c.arg(2) - 1] = 0;
        }
        return c.ret(std::strlen(v) + 1);
    }
    case 65538:  // _CS_DARWIN_USER_TEMP_DIR
    case 65539: {  // _CS_DARWIN_USER_CACHE_DIR
        const char* t = getenv("TMPDIR");
        std::string v = t && *t ? t : "/tmp";
        if (v.back() != '/') v += '/';
        if (c.arg(1) && c.arg(2)) {
            std::strncpy(gp<char>(c.arg(1)), v.c_str(), c.arg(2));
            gp<char>(c.arg(1))[c.arg(2) - 1] = 0;
        }
        return c.ret(v.size() + 1);
    }
    default: return fail(c, EINVAL, 0);
    }
    c.ret(::confstr(name, gp<char>(c.arg(1)), c.arg(2)));
}

int pathconf_to_linux(int d) {
    if (d >= 1 && d <= 9) return d - 1;  // LINK_MAX .. VDISABLE
    switch (d) {
    case 25: return _PC_ASYNC_IO;  // not quite; harmless
    case 18: return _PC_FILESIZEBITS;
    default: return -1;
    }
}

void h_pathconf(CallCtx& c) {
    const int n = pathconf_to_linux(int(c.arg(1)));
    if (n < 0) return fail(c, EINVAL);
    c.ret(static_cast<uint64_t>(::pathconf(gp<const char>(c.arg(0)), n)));
}
void h_fpathconf(CallCtx& c) {
    const int n = pathconf_to_linux(int(c.arg(1)));
    if (n < 0) return fail(c, EINVAL);
    c.ret(static_cast<uint64_t>(::fpathconf(int(c.arg(0)), n)));
}

// ---------------------------------------------------------------------------
// dlopen & co: there is no arm64 dyld to load plugins with yet
// ---------------------------------------------------------------------------

thread_local std::string t_dlerror;
thread_local bool t_dlerror_set = false;

void h_dlopen(CallCtx& c) {
    const char* path = gp<const char>(c.arg(0));
    t_dlerror = std::string("dlopen(") + (path ? path : "NULL") + "): boxARM cannot load code at run time yet";
    t_dlerror_set = true;
    c.ret(0);
}
void h_dlsym(CallCtx& c) {
    t_dlerror = std::string("dlsym(") + (c.arg(1) ? gp<const char>(c.arg(1)) : "NULL") + "): symbol not found";
    t_dlerror_set = true;
    c.ret(0);
}
void h_dlerror(CallCtx& c) {
    if (!t_dlerror_set) return c.ret(0);
    t_dlerror_set = false;
    c.ret(hp(t_dlerror.c_str()));
}
void h_dlclose(CallCtx& c) { c.ret(0); }

// ---------------------------------------------------------------------------
// struct passwd (Darwin adds pw_change, pw_class, pw_expire)
// ---------------------------------------------------------------------------

struct DarwinPasswd {
    uint64_t pw_name, pw_passwd;
    uint32_t pw_uid, pw_gid;
    int64_t pw_change;
    uint64_t pw_class, pw_gecos, pw_dir, pw_shell;
    int64_t pw_expire;
};
static_assert(sizeof(DarwinPasswd) == 72);

thread_local DarwinPasswd t_pw;
const char kEmpty[] = "";

void fill_passwd(const struct passwd* p, DarwinPasswd& d) {
    d.pw_name = hp(p->pw_name);
    d.pw_passwd = hp(p->pw_passwd);
    d.pw_uid = p->pw_uid;
    d.pw_gid = p->pw_gid;
    d.pw_change = 0;
    d.pw_class = hp(kEmpty);
    d.pw_gecos = hp(p->pw_gecos);
    d.pw_dir = hp(p->pw_dir);
    d.pw_shell = hp(p->pw_shell);
    d.pw_expire = 0;
}

void ret_passwd(CallCtx& c, const struct passwd* p) {
    if (!p) return c.ret(0);
    fill_passwd(p, t_pw);
    c.ret(hp(&t_pw));
}

void h_getpwuid(CallCtx& c) { ret_passwd(c, ::getpwuid(uid_t(c.arg(0)))); }
void h_getpwnam(CallCtx& c) { ret_passwd(c, ::getpwnam(gp<const char>(c.arg(0)))); }
void h_getpwent(CallCtx& c) { ret_passwd(c, ::getpwent()); }
void h_setpwent(CallCtx&) { ::setpwent(); }
void h_endpwent(CallCtx&) { ::endpwent(); }

// getpw*_r(key, pwd, buf, buflen, result): the host struct goes in the front
// of the caller's buffer, strings after it.
void pw_r(CallCtx& c, bool by_uid) {
    auto* out = gp<DarwinPasswd>(c.arg(1));
    char* buf = gp<char>(c.arg(2));
    size_t len = c.arg(3);
    auto* result = gp<uint64_t>(c.arg(4));
    *result = 0;
    if (len < sizeof(struct passwd) + 16) return c.ret(dw::errno_from_linux(ERANGE));
    auto* host = reinterpret_cast<struct passwd*>(buf);
    struct passwd* r = nullptr;
    const int rc = by_uid ? ::getpwuid_r(uid_t(c.arg(0)), host, buf + sizeof(*host), len - sizeof(*host), &r)
                          : ::getpwnam_r(gp<const char>(c.arg(0)), host, buf + sizeof(*host), len - sizeof(*host), &r);
    if (rc != 0) return c.ret(dw::errno_from_linux(rc));
    if (r) {
        fill_passwd(r, *out);
        *result = hp(out);
    }
    c.ret(0);
}
void h_getpwuid_r(CallCtx& c) { pw_r(c, true); }
void h_getpwnam_r(CallCtx& c) { pw_r(c, false); }

// ---------------------------------------------------------------------------
// imaxdiv: a 16-byte struct, returned in x0/x1
// ---------------------------------------------------------------------------

void h_imaxdiv(CallCtx& c) {
    const auto n = static_cast<int64_t>(c.arg(0)), d = static_cast<int64_t>(c.arg(1));
    if (d == 0) {
        c.ret(0);
        return;
    }
    c.cpu.set_reg(1, static_cast<uint64_t>(n % d));
    c.ret(static_cast<uint64_t>(n / d));
}

// ---------------------------------------------------------------------------
// timeval (Darwin: long tv_sec; int tv_usec; 4 bytes padding)
// ---------------------------------------------------------------------------

struct DarwinTimeval {
    int64_t tv_sec;
    int32_t tv_usec;
    int32_t pad;
};

timeval tv_in(const DarwinTimeval& d) { return {d.tv_sec, d.tv_usec}; }
DarwinTimeval tv_out(const timeval& t) { return {t.tv_sec, static_cast<int32_t>(t.tv_usec), 0}; }

void h_setitimer(CallCtx& c) {
    const auto* in = gp<const DarwinTimeval>(c.arg(1));
    auto* old = gp<DarwinTimeval>(c.arg(2));
    itimerval nv{}, ov{};
    if (in) nv = {tv_in(in[0]), tv_in(in[1])};
    const int r = ::setitimer(__itimer_which(c.arg(0)), in ? &nv : nullptr, &ov);
    if (r == 0 && old) old[0] = tv_out(ov.it_interval), old[1] = tv_out(ov.it_value);
    c.ret(sext32(r));
}

void h_getitimer(CallCtx& c) {
    itimerval v{};
    const int r = ::getitimer(__itimer_which(c.arg(0)), &v);
    auto* out = gp<DarwinTimeval>(c.arg(1));
    if (r == 0) out[0] = tv_out(v.it_interval), out[1] = tv_out(v.it_value);
    c.ret(sext32(r));
}

// fd_set: 1024 bits on both, same bit order.
void h_select(CallCtx& c) {
    auto* dtv = gp<DarwinTimeval>(c.arg(4));
    timeval tv{};
    if (dtv) tv = tv_in(*dtv);
    const int r = ::select(int(c.arg(0)), gp<fd_set>(c.arg(1)), gp<fd_set>(c.arg(2)), gp<fd_set>(c.arg(3)),
                           dtv ? &tv : nullptr);
    if (dtv) *dtv = tv_out(tv);
    c.ret(sext32(r));
}

void h_pselect(CallCtx& c) {
    const auto* ts = gp<const timespec>(c.arg(4));  // same layout
    const auto* mask = gp<const uint32_t>(c.arg(5));
    sigset_t s;
    if (mask) s = dw::sigset_to_linux(*mask);
    c.ret(sext32(::pselect(int(c.arg(0)), gp<fd_set>(c.arg(1)), gp<fd_set>(c.arg(2)), gp<fd_set>(c.arg(3)), ts,
                           mask ? &s : nullptr)));
}

// ---------------------------------------------------------------------------
// wait status: same encoding, but signal numbers differ; WCONTINUED 0x10
// ---------------------------------------------------------------------------

int wait_options_to_linux(int d) {
    int o = 0;
    if (d & 0x1) o |= WNOHANG;
    if (d & 0x2) o |= WUNTRACED;
    if (d & 0x4) o |= WEXITED;
    if (d & 0x8) o |= WSTOPPED;
    if (d & 0x10) o |= WCONTINUED;
    if (d & 0x20) o |= WNOWAIT;
    return o;
}

int wait_status_from_linux(int s) {
    if (WIFEXITED(s)) return s & 0xff00;
    if (WIFSIGNALED(s)) return dw::signal_from_linux(WTERMSIG(s)) | (s & 0x80 /* core */);
    if (WIFSTOPPED(s)) return (dw::signal_from_linux(WSTOPSIG(s)) << 8) | 0x7f;
    if (WIFCONTINUED(s)) return (19 << 8) | 0x7f;  // Darwin: SIGCONT stop-style
    return s;
}

void h_waitpid(CallCtx& c) {
    int st = 0;
    const pid_t r = ::waitpid(pid_t(c.arg(0)), &st, wait_options_to_linux(int(c.arg(2))));
    if (r > 0)
        if (auto* out = gp<int>(c.arg(1))) *out = wait_status_from_linux(st);
    c.ret(sext32(r));
}

void h_wait(CallCtx& c) {
    int st = 0;
    const pid_t r = ::wait(&st);
    if (r > 0)
        if (auto* out = gp<int>(c.arg(0))) *out = wait_status_from_linux(st);
    c.ret(sext32(r));
}

void h_wait3(CallCtx& c) {  // wait3(status, options, rusage)
    int st = 0;
    const pid_t r = ::wait4(-1, &st, wait_options_to_linux(int(c.arg(1))), gp<struct rusage>(c.arg(2)));
    if (r > 0)
        if (auto* out = gp<int>(c.arg(0))) *out = wait_status_from_linux(st);
    c.ret(sext32(r));
}

void h_wait4(CallCtx& c) {
    int st = 0;
    const pid_t r = ::wait4(pid_t(c.arg(0)), &st, wait_options_to_linux(int(c.arg(2))), gp<struct rusage>(c.arg(3)));
    if (r > 0)
        if (auto* out = gp<int>(c.arg(1))) *out = wait_status_from_linux(st);
    c.ret(sext32(r));
}

void h_killpg(CallCtx& c) { c.ret(sext32(::killpg(pid_t(c.arg(0)), dw::signal_to_linux(int(c.arg(1)))))); }

// ---------------------------------------------------------------------------
// sockets: Darwin sockaddrs start with {uint8 len, uint8 family}
// ---------------------------------------------------------------------------

constexpr int kDAfUnix = 1, kDAfInet = 2, kDAfInet6 = 30;

int af_to_linux(int d) {
    switch (d) {
    case 0: return AF_UNSPEC;
    case kDAfUnix: return AF_UNIX;
    case kDAfInet: return AF_INET;
    case kDAfInet6: return AF_INET6;
    default: return -1;
    }
}
int af_from_linux(int l) {
    switch (l) {
    case AF_UNSPEC: return 0;
    case AF_UNIX: return kDAfUnix;
    case AF_INET: return kDAfInet;
    case AF_INET6: return kDAfInet6;
    default: return 255;
    }
}

// Darwin sockaddr -> Linux; returns length or -1.
socklen_t sockaddr_in_(const uint8_t* d, socklen_t dlen, sockaddr_storage& out) {
    if (!d || dlen < 2) return 0;
    std::memset(&out, 0, sizeof(out));
    const int fam = af_to_linux(d[1]);
    if (fam < 0) return static_cast<socklen_t>(-1);
    const socklen_t n = std::min<socklen_t>(dlen, sizeof(out));
    std::memcpy(&out, d, n);
    reinterpret_cast<sockaddr*>(&out)->sa_family = static_cast<sa_family_t>(fam);
    if (fam == AF_UNIX) return n;  // sun_path follows the 2-byte header on both
    if (fam == AF_INET) return sizeof(sockaddr_in);
    return sizeof(sockaddr_in6);
}

// Linux sockaddr -> Darwin buffer of *dlen bytes; updates *dlen.
void sockaddr_out(const sockaddr_storage& in, socklen_t inlen, uint8_t* d, uint32_t* dlen) {
    if (!d || !dlen) return;
    uint8_t tmp[sizeof(sockaddr_storage)];
    std::memcpy(tmp, &in, sizeof(tmp));
    const int fam = reinterpret_cast<const sockaddr*>(&in)->sa_family;
    tmp[0] = static_cast<uint8_t>(std::min<socklen_t>(inlen, 255));
    tmp[1] = static_cast<uint8_t>(af_from_linux(fam));
    std::memcpy(d, tmp, std::min<socklen_t>(*dlen, inlen));
    *dlen = inlen;
}

int socktype_to_linux(int t) { return t & 0xf; }  // SOCK_STREAM 1, DGRAM 2, RAW 3 on both

void h_socket(CallCtx& c) {
    const int fam = af_to_linux(int(c.arg(0)));
    if (fam < 0) return fail(c, EAFNOSUPPORT);
    c.ret(sext32(::socket(fam, socktype_to_linux(int(c.arg(1))), int(c.arg(2)))));
}

void h_connect(CallCtx& c) {
    sockaddr_storage ss;
    const socklen_t n = sockaddr_in_(gp<const uint8_t>(c.arg(1)), socklen_t(c.arg(2)), ss);
    if (n == static_cast<socklen_t>(-1)) return fail(c, EAFNOSUPPORT);
    c.ret(sext32(::connect(int(c.arg(0)), reinterpret_cast<sockaddr*>(&ss), n)));
}

void h_bind(CallCtx& c) {
    sockaddr_storage ss;
    const socklen_t n = sockaddr_in_(gp<const uint8_t>(c.arg(1)), socklen_t(c.arg(2)), ss);
    if (n == static_cast<socklen_t>(-1)) return fail(c, EAFNOSUPPORT);
    c.ret(sext32(::bind(int(c.arg(0)), reinterpret_cast<sockaddr*>(&ss), n)));
}

template <int (*F)(int, sockaddr*, socklen_t*)>
void h_getname(CallCtx& c) {
    sockaddr_storage ss{};
    socklen_t n = sizeof(ss);
    const int r = F(int(c.arg(0)), reinterpret_cast<sockaddr*>(&ss), &n);
    if (r == 0) sockaddr_out(ss, n, gp<uint8_t>(c.arg(1)), gp<uint32_t>(c.arg(2)));
    c.ret(sext32(r));
}

void h_accept(CallCtx& c) {
    sockaddr_storage ss{};
    socklen_t n = sizeof(ss);
    const int r = ::accept(int(c.arg(0)), reinterpret_cast<sockaddr*>(&ss), &n);
    if (r >= 0) sockaddr_out(ss, n, gp<uint8_t>(c.arg(1)), gp<uint32_t>(c.arg(2)));
    c.ret(sext32(r));
}

// Darwin struct addrinfo: canonname before addr (glibc has them swapped).
struct DarwinAddrinfo {
    int32_t ai_flags, ai_family, ai_socktype, ai_protocol;
    uint32_t ai_addrlen;
    uint32_t pad;
    uint64_t ai_canonname;
    uint64_t ai_addr;
    uint64_t ai_next;
};

int eai_from_linux(int e) {
    switch (e) {
    case 0: return 0;
    case EAI_AGAIN: return 2;
    case EAI_BADFLAGS: return 3;
    case EAI_FAIL: return 4;
    case EAI_FAMILY: return 5;
    case EAI_MEMORY: return 6;
    case EAI_NODATA: return 7;
    case EAI_NONAME: return 8;
    case EAI_SERVICE: return 9;
    case EAI_SOCKTYPE: return 10;
    case EAI_SYSTEM: return 11;
    default: return 4;
    }
}
int eai_to_linux(int d) {
    static const int t[] = {0, EAI_ADDRFAMILY, EAI_AGAIN, EAI_BADFLAGS, EAI_FAIL, EAI_FAMILY,
                            EAI_MEMORY, EAI_NODATA, EAI_NONAME, EAI_SERVICE, EAI_SOCKTYPE, EAI_SYSTEM};
    return d >= 0 && d < 12 ? t[d] : EAI_FAIL;
}

int ai_flags_to_linux(int d) {
    int f = 0;
    if (d & 0x1) f |= AI_PASSIVE;
    if (d & 0x2) f |= AI_CANONNAME;
    if (d & 0x4) f |= AI_NUMERICHOST;
    if (d & 0x400) f |= AI_ADDRCONFIG;
    if (d & 0x800) f |= AI_V4MAPPED;
    if (d & 0x1000) f |= AI_NUMERICSERV;
    return f;
}

void h_getaddrinfo(CallCtx& c) {
    addrinfo hints{}, *hp_ = nullptr;
    if (const auto* dh = gp<const DarwinAddrinfo>(c.arg(2))) {
        hints.ai_flags = ai_flags_to_linux(dh->ai_flags);
        const int fam = af_to_linux(dh->ai_family);
        if (fam < 0) return c.ret(5);  // EAI_FAMILY
        hints.ai_family = fam;
        hints.ai_socktype = dh->ai_socktype;
        hints.ai_protocol = dh->ai_protocol;
        hp_ = &hints;
    }
    addrinfo* res = nullptr;
    const int r = ::getaddrinfo(gp<const char>(c.arg(0)), gp<const char>(c.arg(1)), hp_, &res);
    if (r != 0) return c.ret(sext32(eai_from_linux(r)));
    // Build a Darwin list: each node and its sockaddr in one malloc block.
    uint64_t head = 0, *link = &head;
    for (addrinfo* a = res; a; a = a->ai_next) {
        const size_t sz = sizeof(DarwinAddrinfo) + sizeof(sockaddr_storage);
        auto* n = static_cast<DarwinAddrinfo*>(std::calloc(1, sz));
        n->ai_flags = 0;
        n->ai_family = af_from_linux(a->ai_family);
        n->ai_socktype = a->ai_socktype;
        n->ai_protocol = a->ai_protocol;
        auto* sa = reinterpret_cast<uint8_t*>(n + 1);
        sockaddr_storage ss{};
        std::memcpy(&ss, a->ai_addr, std::min<size_t>(a->ai_addrlen, sizeof(ss)));
        uint32_t len = sizeof(sockaddr_storage);
        sockaddr_out(ss, a->ai_addrlen, sa, &len);
        n->ai_addrlen = a->ai_addrlen;
        n->ai_addr = hp(sa);
        n->ai_canonname = a->ai_canonname ? hp(::strdup(a->ai_canonname)) : 0;
        *link = hp(n);
        link = &n->ai_next;
    }
    ::freeaddrinfo(res);
    *gp<uint64_t>(c.arg(3)) = head;
    c.ret(0);
}

void h_freeaddrinfo(CallCtx& c) {
    for (uint64_t p = c.arg(0); p;) {
        auto* n = gp<DarwinAddrinfo>(p);
        p = n->ai_next;
        std::free(gp(n->ai_canonname));
        std::free(n);
    }
}

void h_gai_strerror(CallCtx& c) { c.ret(hp(::gai_strerror(eai_to_linux(int(c.arg(0)))))); }

// ---------------------------------------------------------------------------
// mmap
// ---------------------------------------------------------------------------

void h_mmap(CallCtx& c) {
    const int df = int(c.arg(3));
    int f = 0;
    if (df & 0x1) f |= MAP_SHARED;
    if (df & 0x2) f |= MAP_PRIVATE;
    if (df & 0x10) f |= MAP_FIXED;
    if (df & 0x40) f |= MAP_NORESERVE;
    if (df & 0x1000) f |= MAP_ANONYMOUS;
    const int prot = int(c.arg(2)) & (PROT_READ | PROT_WRITE);  // guest code never runs natively
    const int fd = (df & 0x1000) ? -1 : int(c.arg(4));
    void* p = ::mmap(gp(c.arg(0)), c.arg(1), prot, f, fd, static_cast<off_t>(c.arg(5)));
    c.ret(hp(p));
}
void h_munmap(CallCtx& c) { c.ret(sext32(::munmap(gp(c.arg(0)), c.arg(1)))); }
void h_mprotect(CallCtx& c) {
    c.ret(sext32(::mprotect(gp(c.arg(0)), c.arg(1), int(c.arg(2)) & (PROT_READ | PROT_WRITE))));
}

// ---------------------------------------------------------------------------
// pthread_rwlock: Darwin's is {long sig; char opaque[192]}; glibc's (56
// bytes) lives in the opaque part. The static initializer zero-fills it,
// which is glibc's initializer too.
// ---------------------------------------------------------------------------

pthread_rwlock_t* rwl(uint64_t a) { return gp<pthread_rwlock_t>(a + 8); }

void h_rwlock_init(CallCtx& c) {
    *gp<int64_t>(c.arg(0)) = 0x2DA8B3B4;  // _PTHREAD_RWLOCK_SIG
    c.ret(dw::errno_from_linux(::pthread_rwlock_init(rwl(c.arg(0)), nullptr)));
}
void h_rwlock_destroy(CallCtx& c) { c.ret(dw::errno_from_linux(::pthread_rwlock_destroy(rwl(c.arg(0))))); }
void h_rwlock_rdlock(CallCtx& c) { c.ret(dw::errno_from_linux(::pthread_rwlock_rdlock(rwl(c.arg(0))))); }
void h_rwlock_wrlock(CallCtx& c) { c.ret(dw::errno_from_linux(::pthread_rwlock_wrlock(rwl(c.arg(0))))); }
void h_rwlock_tryrdlock(CallCtx& c) { c.ret(dw::errno_from_linux(::pthread_rwlock_tryrdlock(rwl(c.arg(0))))); }
void h_rwlock_trywrlock(CallCtx& c) { c.ret(dw::errno_from_linux(::pthread_rwlock_trywrlock(rwl(c.arg(0))))); }
void h_rwlock_unlock(CallCtx& c) { c.ret(dw::errno_from_linux(::pthread_rwlock_unlock(rwl(c.arg(0))))); }

// ---------------------------------------------------------------------------
// tsearch & co (guest comparators). A node's first word is its key on both.
// ---------------------------------------------------------------------------

thread_local uint64_t t_tcmp = 0, t_twalk = 0;

int tcmp(const void* a, const void* b) { return static_cast<int>(call_guest(t_tcmp, {hp(a), hp(b)})); }
void twalk_cb(const void* node, VISIT v, int level) {
    call_guest(t_twalk, {hp(node), static_cast<uint64_t>(v), static_cast<uint64_t>(level)});
}

template <void* (*F)(const void*, void**, __compar_fn_t)>
void h_tree(CallCtx& c) {
    const uint64_t saved = t_tcmp;
    t_tcmp = c.arg(2);
    void* r = F(gp(c.arg(0)), gp<void*>(c.arg(1)), tcmp);
    t_tcmp = saved;
    c.ret(hp(r));
}
void* tfind_(const void* k, void** r, __compar_fn_t f) { return ::tfind(k, r, f); }
void* tsearch_(const void* k, void** r, __compar_fn_t f) { return ::tsearch(k, r, f); }
void* tdelete_(const void* k, void** r, __compar_fn_t f) { return ::tdelete(k, r, f); }

void h_twalk(CallCtx& c) {
    const uint64_t saved = t_twalk;
    t_twalk = c.arg(1);
    ::twalk(gp(c.arg(0)), twalk_cb);
    t_twalk = saved;
}

// ---------------------------------------------------------------------------
// swprintf: the wide format is narrowed (ASCII formats only), formatted by
// the printf marshaller (wchar_t is 32-bit on both sides, so %ls/%lc pass
// through), and widened back.
// ---------------------------------------------------------------------------

void swprintf_common(CallCtx& c, const uint64_t* slots) {
    auto* out = gp<wchar_t>(c.arg(0));
    const size_t n = c.arg(1);
    const auto* wfmt = gp<const wchar_t>(c.arg(2));
    std::string fmt;
    for (const wchar_t* p = wfmt; *p; p++) {
        if (*p > 0x7f) return fail(c, EILSEQ);
        fmt += static_cast<char>(*p);
    }
    std::vector<char> buf(4096);
    NativeArgs na;
    na.add_int(hp(buf.data()));
    na.add_int(buf.size());
    na.add_int(0);
    std::string storage;
    na.ints[2] = hp(marshal_printf(fmt.c_str(), slots, na, storage));
    const int len = static_cast<int>(call_native_int(reinterpret_cast<void*>(&::snprintf), na));
    if (len < 0 || static_cast<size_t>(len) >= buf.size()) return fail(c, EOVERFLOW);
    const size_t wn = ::mbstowcs(nullptr, buf.data(), 0);
    if (wn == static_cast<size_t>(-1)) return fail(c, EILSEQ);
    if (wn >= n) {
        if (n) out[0] = 0;
        return fail(c, EOVERFLOW);
    }
    ::mbstowcs(out, buf.data(), n);
    c.ret(wn);
}

void h_swprintf(CallCtx& c) { swprintf_common(c, c.stack()); }
void h_vswprintf(CallCtx& c) { swprintf_common(c, gp<const uint64_t>(c.arg(3))); }

// ---------------------------------------------------------------------------
// CoreFoundation: just enough for libintl's language lookup to conclude
// "no preferences" (it checks every result for NULL).
// ---------------------------------------------------------------------------

void h_ret0(CallCtx& c) { c.ret(0); }
void h_cf_string_type(CallCtx& c) { c.ret(7); }
void h_cf_array_type(CallCtx& c) { c.ret(19); }
void h_cf_void(CallCtx&) {}

// wctype_t is a 32-bit integer and wctrans_t an int on Darwin; glibc hands
// out table pointers for both. The guest gets small indexes instead.
constexpr const char* kWctypeNames[] = {"", "alnum", "alpha", "blank", "cntrl", "digit", "graph",
                                        "lower", "print", "punct", "space", "upper", "xdigit"};
void h_wctype(CallCtx& c) {
    const char* name = gp<const char>(c.arg(0));
    for (uint32_t i = 1; i < std::size(kWctypeNames); i++)
        if (name && std::strcmp(name, kWctypeNames[i]) == 0) return c.ret(i);
    c.ret(0);
}
void h_iswctype(CallCtx& c) {
    const uint32_t i = uint32_t(c.arg(1));
    if (i == 0 || i >= std::size(kWctypeNames)) return c.ret(0);
    c.ret(::iswctype(wint_t(c.arg(0)), ::wctype(kWctypeNames[i])) ? 1 : 0);
}
void h_wctrans(CallCtx& c) {
    const char* name = gp<const char>(c.arg(0));
    c.ret(name && !std::strcmp(name, "tolower") ? 1 : name && !std::strcmp(name, "toupper") ? 2 : 0);
}
void h_towctrans(CallCtx& c) {
    const wint_t wc = wint_t(c.arg(0));
    switch (int(c.arg(1))) {
    case 1: return c.ret(::towlower(wc));
    case 2: return c.ret(::towupper(wc));
    default: errno = EINVAL; return c.ret(wc);
    }
}

}  // namespace

void register_libsystem_posix(ThunkManager& m) {
    add(m, "wctype", h_wctype);
    add(m, "iswctype", h_iswctype);
    add(m, "wctrans", h_wctrans);
    add(m, "towctrans", h_towctrans);
    add(m, "tcgetattr", h_tcgetattr);
    add(m, "tcsetattr", h_tcsetattr);
    add(m, "tcflush", h_tcflush);
    add(m, "tcflow", h_tcflow);
    add(m, "cfgetospeed", h_cfgetospeed);
    add(m, "cfgetispeed", h_cfgetispeed);
    add(m, "cfsetospeed", h_cfsetospeed);
    add(m, "cfsetispeed", h_cfsetispeed);
    add(m, "cfsetspeed", h_cfsetspeed);
    add(m, "cfmakeraw", h_cfmakeraw);

    add(m, "regcomp", h_regcomp);
    add(m, "regexec", h_regexec);
    add(m, "regerror", h_regerror);
    add(m, "regfree", h_regfree);
    add(m, "fnmatch", h_fnmatch);

    add(m, "newlocale", h_newlocale);
    add(m, "uselocale", h_uselocale);
    add(m, "freelocale", h_freelocale);
    add(m, "duplocale", h_duplocale);
    add(m, "querylocale", h_querylocale);
    add(m, "___mb_cur_max", h_mb_cur_max);
    add(m, "___mb_cur_max_l", h_mb_cur_max_l);
    add(m, "nl_langinfo", h_nl_langinfo);
    add(m, "nl_langinfo_l", h_nl_langinfo_l);

    add(m, "confstr", h_confstr);
    add(m, "pathconf", h_pathconf);
    add(m, "fpathconf", h_fpathconf);

    add(m, "dlopen", h_dlopen);
    add(m, "dlsym", h_dlsym);
    add(m, "dlerror", h_dlerror);
    add(m, "dlclose", h_dlclose);

    add(m, "getpwuid", h_getpwuid);
    add(m, "getpwnam", h_getpwnam);
    add(m, "getpwent", h_getpwent);
    add(m, "setpwent", h_setpwent);
    add(m, "endpwent", h_endpwent);
    add(m, "getpwuid_r", h_getpwuid_r);
    add(m, "getpwnam_r", h_getpwnam_r);

    add(m, "imaxdiv", h_imaxdiv);

    add(m, "setitimer", h_setitimer);
    add(m, "getitimer", h_getitimer);
    add(m, "select", h_select);
    add(m, "select$DARWIN_EXTSN", h_select);
    add(m, "select$1050", h_select);
    add(m, "pselect", h_pselect);
    add(m, "pselect$DARWIN_EXTSN", h_pselect);

    add(m, "waitpid", h_waitpid);
    add(m, "wait", h_wait);
    add(m, "wait3", h_wait3);
    add(m, "wait4", h_wait4);
    add(m, "killpg", h_killpg);

    add(m, "socket", h_socket);
    add(m, "connect", h_connect);
    add(m, "bind", h_bind);
    add(m, "accept", h_accept);
    add(m, "getpeername", h_getname<::getpeername>);
    add(m, "getsockname", h_getname<::getsockname>);
    add(m, "getaddrinfo", h_getaddrinfo);
    add(m, "freeaddrinfo", h_freeaddrinfo);
    add(m, "gai_strerror", h_gai_strerror);

    add(m, "mmap", h_mmap);
    add(m, "munmap", h_munmap);
    add(m, "mprotect", h_mprotect);

    add(m, "pthread_rwlock_init", h_rwlock_init);
    add(m, "pthread_rwlock_destroy", h_rwlock_destroy);
    add(m, "pthread_rwlock_rdlock", h_rwlock_rdlock);
    add(m, "pthread_rwlock_wrlock", h_rwlock_wrlock);
    add(m, "pthread_rwlock_tryrdlock", h_rwlock_tryrdlock);
    add(m, "pthread_rwlock_trywrlock", h_rwlock_trywrlock);
    add(m, "pthread_rwlock_unlock", h_rwlock_unlock);

    add(m, "tsearch", h_tree<tsearch_>);
    add(m, "tfind", h_tree<tfind_>);
    add(m, "tdelete", h_tree<tdelete_>);
    add(m, "twalk", h_twalk);

    add(m, "swprintf", h_swprintf);
    add(m, "vswprintf", h_vswprintf);

    // CoreFoundation (libintl)
    add(m, "CFPreferencesCopyAppValue", h_ret0);
    add(m, "CFLocaleCopyPreferredLanguages", h_ret0);
    add(m, "CFLocaleCopyCurrent", h_ret0);
    add(m, "CFArrayGetCount", h_ret0);
    add(m, "CFArrayGetValueAtIndex", h_ret0);
    add(m, "CFGetTypeID", h_ret0);
    add(m, "CFStringGetTypeID", h_cf_string_type);
    add(m, "CFArrayGetTypeID", h_cf_array_type);
    add(m, "CFStringGetCString", h_ret0);
    add(m, "CFRelease", h_cf_void);
    m.add_data({"__CFConstantStringClassReference", 64, nullptr});
    m.add_data({"kCFPreferencesCurrentApplication", 8, nullptr});
}

}  // namespace boxarm
