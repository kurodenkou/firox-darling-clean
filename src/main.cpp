// boxarm — run arm64 macOS executables on x86_64 Linux.
//
//   boxarm [options] <program> [args...]
//
// Runs arm64 Mach-O executables. Imports from libSystem are bound to thunks
// that call native x86_64 code; raw `svc #0x80` traps go to the syscall layer.

#include <dirent.h>

#include <climits>
#include <cstdlib>
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "darwin/process.h"
#include "darwin/syscalls.h"
#include "log.h"
#include "macho/loader.h"
#include "thunks/thunks.h"

extern char** environ;

namespace {

void usage(FILE* out) {
    std::fputs(
        "usage: boxarm [options] <arm64-macho> [args...]\n"
        "\n"
        "options:\n"
        "  -v, --verbose   more logging (repeatable)\n"
        "  -s, --strace    log every guest syscall, Mach trap and thunk call\n"
        "  -L <dir>        search <dir> for arm64 dylibs by file name (repeatable)\n"
        "  --homebrew-prefix <dir>\n"
        "                  Homebrew prefix that @@HOMEBREW_PREFIX@@ in bottle\n"
        "                  install names stands for (default: guessed from a\n"
        "                  .../Cellar/... program path, else $BOXARM_HOMEBREW_PREFIX)\n"
        "  --print-libsystem-tbd\n"
        "                  print a libSystem.tbd stub listing every export boxARM\n"
        "                  implements (to link test programs against)\n"
        "  --print-libobjc-tbd\n"
        "                  the same for libobjc.A.dylib (the Objective-C runtime)\n"
        "  --argv0 <name>  run the program with argv[0] set to <name>\n"
        "  -h, --help      show this help\n"
        "\n"
        "environment:\n"
        "  BOXARM_LOG=0..3     log level (default 1)\n"
        "  BOXARM_STRACE=1     same as --strace\n"
        "  BOXARM_LIBRARY_PATH=dir:dir  same as -L for each dir\n",
        out);
}

void print_tbd(bool objc) {
    boxarm::ThunkManager m;
    if (objc)
        boxarm::register_objc(m);
    else
        boxarm::register_libsystem(m);
    std::puts("--- !tapi-tbd");
    std::puts("tbd-version:     4");
    std::puts("targets:         [ arm64-macos ]");
    std::puts(objc ? "install-name:    '/usr/lib/libobjc.A.dylib'" : "install-name:    '/usr/lib/libSystem.B.dylib'");
    std::puts(objc ? "current-version: 228" : "current-version: 1351");
    std::puts("exports:");
    std::puts("  - targets:     [ arm64-macos ]");
    std::fputs("    symbols:     [ ", stdout);
    bool first = true;
    for (const auto& n : m.exported_names()) {
        if (objc && n == "___CFConstantStringClassReference") continue;
        std::printf("%s'%s'", first ? "" : ",\n                   ", n.c_str());
        first = false;
    }
    std::puts(" ]");
    std::puts("...");
}

// Libraries whose imports bind to boxARM's native thunks rather than to
// arm64 code.
bool is_native_library(const std::string& name) {
    static const char* const kNative[] = {
        "/usr/lib/libSystem.",
        "/usr/lib/system/",
        "/usr/lib/libiconv.",
        "/usr/lib/libcharset.",
        "/usr/lib/libz.",
        "/usr/lib/libc++",
        "/usr/lib/libobjc.",
        "/usr/lib/libresolv.",
        "/System/Library/Frameworks/CoreFoundation.framework/",
        "/System/Library/Frameworks/CoreServices.framework/",
        "/System/Library/Frameworks/Foundation.framework/",
    };
    for (const char* n : kNative)
        if (name.compare(0, std::strlen(n), n) == 0) return true;
    return false;
}

// <prefix>/Cellar/<formula>/<version>/... -> <prefix>
std::string guess_homebrew_prefix(const std::string& program) {
    char real[PATH_MAX];
    if (!::realpath(program.c_str(), real)) return "";
    const std::string r = real;
    const auto pos = r.rfind("/Cellar/");
    return pos == std::string::npos ? "" : r.substr(0, pos);
}

}  // namespace

int main(int argc, char** argv) {
    boxarm::log_init();

    int i = 1;
    int verbose = 0;
    std::vector<std::string> library_path;
    std::string homebrew_prefix;
    const char* argv0 = nullptr;
    for (; i < argc && argv[i][0] == '-'; i++) {
        const char* a = argv[i];
        if (!std::strcmp(a, "--")) {
            i++;
            break;
        } else if (!std::strcmp(a, "-h") || !std::strcmp(a, "--help")) {
            usage(stdout);
            return 0;
        } else if (!std::strcmp(a, "-v") || !std::strcmp(a, "--verbose")) {
            verbose++;
        } else if (!std::strcmp(a, "--print-libsystem-tbd") || !std::strcmp(a, "--print-libobjc-tbd")) {
            print_tbd(!std::strcmp(a, "--print-libobjc-tbd"));
            return 0;
        } else if (!std::strcmp(a, "-L") && i + 1 < argc) {
            library_path.push_back(argv[++i]);
        } else if (!std::strncmp(a, "-L", 2) && a[2]) {
            library_path.push_back(a + 2);
        } else if (!std::strcmp(a, "--argv0") && i + 1 < argc) {
            argv0 = argv[++i];
        } else if (!std::strcmp(a, "--homebrew-prefix") && i + 1 < argc) {
            homebrew_prefix = argv[++i];
        } else if (!std::strcmp(a, "-s") || !std::strcmp(a, "--strace")) {
            setenv("BOXARM_STRACE", "1", 1);
        } else {
            std::fprintf(stderr, "boxarm: unknown option %s\n", a);
            usage(stderr);
            return 2;
        }
    }
    if (i >= argc) {
        usage(stderr);
        return 2;
    }
    if (verbose) setenv("BOXARM_LOG", std::to_string(1 + verbose).c_str(), 1);
    boxarm::log_init();

    // The boxarm options must not leak into the guest's environment.
    unsetenv("BOXARM_LOG");
    unsetenv("BOXARM_STRACE");

    std::vector<std::string> guest_argv(argv + i, argv + argc);

    auto thunks = std::make_unique<boxarm::ThunkManager>();
    boxarm::register_libsystem(*thunks);
    boxarm::register_objc(*thunks);
    if (const char* lp = getenv("BOXARM_LIBRARY_PATH")) {
        std::string all = lp;
        size_t pos = 0;
        while (pos <= all.size()) {
            const size_t colon = std::min(all.find(':', pos), all.size());
            if (colon > pos) library_path.push_back(all.substr(pos, colon - pos));
            pos = colon + 1;
        }
    }
    const std::vector<std::string> user_library_path = library_path;
    if (homebrew_prefix.empty()) homebrew_prefix = guess_homebrew_prefix(guest_argv[0]);
    if (homebrew_prefix.empty())
        if (const char* hp = getenv("BOXARM_HOMEBREW_PREFIX")) homebrew_prefix = hp;
    if (!homebrew_prefix.empty()) {
        BOXARM_INFO("Homebrew prefix %s", homebrew_prefix.c_str());
        library_path.push_back(homebrew_prefix + "/lib");
        // Keg-only formulae (ncurses, readline...) are only under opt/.
        if (DIR* d = opendir((homebrew_prefix + "/opt").c_str())) {
            std::vector<std::string> kegs;
            while (dirent* e = readdir(d))
                if (e->d_name[0] != '.') kegs.push_back(homebrew_prefix + "/opt/" + e->d_name + "/lib");
            closedir(d);
            std::sort(kegs.begin(), kegs.end());
            library_path.insert(library_path.end(), kegs.begin(), kegs.end());
        }
    }

    // ncurses in Homebrew bottles looks for terminfo under /opt/homebrew;
    // point it at the prefix and the host's databases (same file format).
    if (!getenv("TERMINFO") && !getenv("TERMINFO_DIRS")) {
        std::string dirs;
        if (!homebrew_prefix.empty()) dirs = homebrew_prefix + "/opt/ncurses/share/terminfo:";
        dirs += "/etc/terminfo:/lib/terminfo:/usr/share/terminfo";
        setenv("TERMINFO_DIRS", dirs.c_str(), 1);
    }

    boxarm::macho::LoaderOptions opts;
    opts.is_native = is_native_library;
    opts.native = [&](const boxarm::macho::BindRequest& req) { return thunks->resolve(req); };
    opts.homebrew_prefix = homebrew_prefix;
    opts.library_path = library_path;
    auto image = boxarm::macho::load_program(guest_argv[0], opts);

    // Children that exec arm64 programs come back through boxarm with the
    // same loader settings.
    std::vector<std::string> launcher;
    if (!homebrew_prefix.empty()) launcher.insert(launcher.end(), {"--homebrew-prefix", homebrew_prefix});
    for (const auto& d : user_library_path) launcher.insert(launcher.end(), {"-L", d});
    boxarm::set_exec_launcher(std::move(launcher));
    if (argv0) guest_argv[0] = argv0;
    if (!thunks->unimplemented().empty())
        BOXARM_INFO("%zu imported function(s) are not implemented and will trap if called",
                    thunks->unimplemented().size());

    boxarm::Process proc(std::move(image), std::move(thunks), std::make_unique<boxarm::LinuxBackend>());
    return proc.run(guest_argv, environ);
}
