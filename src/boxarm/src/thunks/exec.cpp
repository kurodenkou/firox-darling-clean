// exec of arm64 Mach-O programs: the kernel cannot run them, so they are
// re-launched through boxarm itself (/proc/self/exe), with the same loader
// options. #! scripts whose interpreter is a Mach-O get the same treatment.
#include <fcntl.h>
#include <unistd.h>

#include <cerrno>
#include <climits>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "darwin/abi.h"
#include "log.h"
#include "thunks/thunks.h"

extern char** environ;

namespace boxarm {

namespace {

std::vector<std::string> g_launcher;  // boxarm options to pass on

bool is_macho(const char* path) {
    int fd = ::open(path, O_RDONLY | O_CLOEXEC);
    if (fd < 0) return false;
    uint32_t magic = 0;
    const bool ok = ::read(fd, &magic, 4) == 4;
    ::close(fd);
    return ok && (magic == 0xfeedfacf || magic == 0xbebafeca || magic == 0xbfbafeca);
}

// "#!interp [arg]" -> interp, arg (empty if none). False if not a script.
bool read_shebang(const char* path, std::string& interp, std::string& arg) {
    int fd = ::open(path, O_RDONLY | O_CLOEXEC);
    if (fd < 0) return false;
    char buf[256];
    const ssize_t n = ::read(fd, buf, sizeof(buf) - 1);
    ::close(fd);
    if (n < 3 || buf[0] != '#' || buf[1] != '!') return false;
    buf[n] = 0;
    char* p = buf + 2;
    char* nl = std::strchr(p, '\n');
    if (!nl) return false;
    *nl = 0;
    while (*p == ' ' || *p == '\t') p++;
    char* e = p;
    while (*e && *e != ' ' && *e != '\t') e++;
    interp.assign(p, e);
    while (*e == ' ' || *e == '\t') e++;
    arg = e;
    while (!arg.empty() && (arg.back() == ' ' || arg.back() == '\t' || arg.back() == '\r')) arg.pop_back();
    return !interp.empty();
}

int launch(const std::string& program, const std::string& argv0, const std::vector<std::string>& rest,
           char* const* envp) {
    std::vector<std::string> args{"boxarm"};
    args.insert(args.end(), g_launcher.begin(), g_launcher.end());
    args.push_back("--argv0");
    args.push_back(argv0);
    args.push_back("--");
    args.push_back(program);
    args.insert(args.end(), rest.begin(), rest.end());
    std::vector<char*> av;
    for (auto& a : args) av.push_back(a.data());
    av.push_back(nullptr);
    ::execve("/proc/self/exe", av.data(), envp);
    return -1;
}

// execve() as the guest means it.
int guest_execve(const char* path, char* const* argv, char* const* envp) {
    if (!envp) envp = environ;
    std::vector<std::string> rest;
    for (char* const* a = argv && argv[0] ? argv + 1 : argv; a && *a; a++) rest.emplace_back(*a);
    const std::string argv0 = argv && argv[0] ? argv[0] : path;
    if (is_macho(path)) return launch(path, argv0, rest, envp);
    std::string interp, sarg;
    if (read_shebang(path, interp, sarg) && is_macho(interp.c_str())) {
        std::vector<std::string> r;
        if (!sarg.empty()) r.push_back(sarg);
        r.push_back(path);
        r.insert(r.end(), rest.begin(), rest.end());
        return launch(interp, interp, r, envp);
    }
    return ::execve(path, argv, envp);
}

int guest_execvp(const char* file, char* const* argv, char* const* envp) {
    if (std::strchr(file, '/')) return guest_execve(file, argv, envp);
    const char* path = getenv("PATH");
    std::string p = path ? path : "/usr/bin:/bin";
    int saved = ENOENT;
    size_t pos = 0;
    while (pos <= p.size()) {
        const size_t colon = std::min(p.find(':', pos), p.size());
        std::string dir = p.substr(pos, colon - pos);
        pos = colon + 1;
        if (dir.empty()) dir = ".";
        const std::string cand = dir + "/" + file;
        guest_execve(cand.c_str(), argv, envp);
        if (errno != ENOENT && errno != ENOTDIR) saved = errno;
    }
    errno = saved;
    return -1;
}

uint64_t sext32(int v) { return static_cast<uint64_t>(static_cast<int64_t>(v)); }

void h_execve(CallCtx& c) {
    c.ret(sext32(guest_execve(reinterpret_cast<const char*>(c.arg(0)), reinterpret_cast<char* const*>(c.arg(1)),
                              reinterpret_cast<char* const*>(c.arg(2)))));
}
void h_execv(CallCtx& c) {
    c.ret(sext32(guest_execve(reinterpret_cast<const char*>(c.arg(0)), reinterpret_cast<char* const*>(c.arg(1)),
                              nullptr)));
}
void h_execvp(CallCtx& c) {
    c.ret(sext32(guest_execvp(reinterpret_cast<const char*>(c.arg(0)), reinterpret_cast<char* const*>(c.arg(1)),
                              nullptr)));
}

void add(ThunkManager& m, const char* name, ThunkHandler h) {
    ThunkDef d;
    d.name = name;
    d.handler = h;
    m.add(std::move(d));
}

}  // namespace

void set_exec_launcher(std::vector<std::string> options) { g_launcher = std::move(options); }

void register_exec(ThunkManager& m) {
    add(m, "execve", h_execve);
    add(m, "execv", h_execv);
    add(m, "execvp", h_execvp);
}

}  // namespace boxarm
