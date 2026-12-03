#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace boxarm::macho {

struct MappedSegment {
    std::string name;
    uint64_t start;  // page-aligned host == guest address
    uint64_t size;   // page-aligned
    int prot;        // host PROT_* the segment was left with
    bool executable; // guest-executable (VM_PROT_EXECUTE)
};

struct LoadedImage {
    std::string path;
    uint64_t mach_header = 0;  // guest address of the mapped mach_header_64
    uint64_t entry = 0;        // guest PC to start at
    bool entry_is_main = false;  // LC_MAIN (call main) vs LC_UNIXTHREAD (raw start)
    uint64_t stack_size = 0;   // from LC_MAIN, 0 = default
    std::string dylinker;      // LC_LOAD_DYLINKER path, if any
    std::vector<std::string> dylibs;
    std::vector<MappedSegment> segments;
};

struct BindRequest {
    std::string symbol;   // Mach-O spelling, e.g. "_printf"
    std::string library;  // install name of the dylib it is bound from
    bool weak;            // weak import: 0 is an acceptable answer
};

// Returns the guest address to bind to, or 0 if the symbol is unknown.
using SymbolResolver = std::function<uint64_t(const BindRequest&)>;

// Loads an arm64 MH_EXECUTE (thin, or the arm64 slice of a universal binary)
// into the current process at its preferred addresses, binding every import
// through `resolve`. Exits via fatal() on anything it cannot run.
LoadedImage load_executable(const std::string& path, const SymbolResolver& resolve);

}  // namespace boxarm::macho
