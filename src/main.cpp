// boxarm — run arm64 macOS executables on x86_64 Linux.
//
//   boxarm [options] <program> [args...]
//
// Runs arm64 Mach-O executables. Imports from libSystem are bound to thunks
// that call native x86_64 code; raw `svc #0x80` traps go to the syscall layer.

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
        "  --print-libsystem-tbd\n"
        "                  print a libSystem.tbd stub listing every export boxARM\n"
        "                  implements (to link test programs against)\n"
        "  -h, --help      show this help\n"
        "\n"
        "environment:\n"
        "  BOXARM_LOG=0..3     log level (default 1)\n"
        "  BOXARM_STRACE=1     same as --strace\n",
        out);
}

void print_tbd() {
    boxarm::ThunkManager m;
    boxarm::register_libsystem(m);
    std::puts("--- !tapi-tbd");
    std::puts("tbd-version:     4");
    std::puts("targets:         [ arm64-macos ]");
    std::puts("install-name:    '/usr/lib/libSystem.B.dylib'");
    std::puts("current-version: 1351");
    std::puts("exports:");
    std::puts("  - targets:     [ arm64-macos ]");
    std::fputs("    symbols:     [ ", stdout);
    bool first = true;
    for (const auto& n : m.exported_names()) {
        std::printf("%s'%s'", first ? "" : ",\n                   ", n.c_str());
        first = false;
    }
    std::puts(" ]");
    std::puts("...");
}

}  // namespace

int main(int argc, char** argv) {
    boxarm::log_init();

    int i = 1;
    int verbose = 0;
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
        } else if (!std::strcmp(a, "--print-libsystem-tbd")) {
            print_tbd();
            return 0;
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
    auto image = boxarm::macho::load_executable(
        guest_argv[0], [&](const boxarm::macho::BindRequest& req) { return thunks->resolve(req); });
    if (!thunks->unimplemented().empty())
        BOXARM_WARN("%zu imported function(s) are not implemented and will trap if called (-v lists them)",
                    thunks->unimplemented().size());

    boxarm::Process proc(std::move(image), std::move(thunks), std::make_unique<boxarm::LinuxBackend>());
    return proc.run(guest_argv, environ);
}
