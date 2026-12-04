#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace boxarm::macho {

struct MappedSegment {
    std::string name;
    uint64_t start;  // page-aligned host == guest address
    uint64_t size;   // page-aligned
    int prot;        // host PROT_* the segment was left with
    bool executable; // guest-executable (VM_PROT_EXECUTE)
};

// One exported symbol of an emulated image, from its export trie.
struct Export {
    uint64_t flags = 0;
    uint64_t value = 0;      // offset from the mach header (or absolute)
    int reexport_ordinal = 0;  // flags & EXPORT_SYMBOL_FLAGS_REEXPORT
    std::string reexport_name; // empty: same name
};

struct Section {
    std::string segment, name;  // e.g. "__DATA", "__objc_classlist"
    uint64_t addr, size;        // guest address (slid)
};

struct LoadedImage {
    std::string path;          // file it was loaded from
    std::string install_name;  // LC_ID_DYLIB (dylibs)
    bool is_executable = false;
    uint64_t mach_header = 0;  // guest address of the mapped mach_header_64
    int64_t slide = 0;         // actual - preferred address
    uint64_t entry = 0;        // guest PC to start at (executables)
    bool entry_is_main = false;  // LC_MAIN (call main) vs LC_UNIXTHREAD (raw start)
    uint64_t stack_size = 0;   // from LC_MAIN, 0 = default
    std::string dylinker;      // LC_LOAD_DYLINKER path, if any
    std::vector<std::string> dylibs;  // dependencies, in ordinal order
    std::vector<bool> reexported;     // per dependency: LC_REEXPORT_DYLIB
    std::vector<std::string> rpaths;  // LC_RPATH, unexpanded
    std::vector<MappedSegment> segments;
    std::vector<Section> sections;
    std::vector<uint64_t> initializers;  // guest addresses, in order
    // Thread-local variables: each thread gets a copy of [tlv_template,
    // +tlv_size), the first tlv_init_size bytes initialized from it and the
    // rest zeroed. tlv_descriptors are the S_THREAD_LOCAL_VARIABLES
    // sections ({thunk, key, offset} records), as (address, size).
    uint64_t tlv_template = 0, tlv_init_size = 0, tlv_size = 0;
    std::vector<std::pair<uint64_t, uint64_t>> tlv_descriptors;
    std::unordered_map<std::string, Export> exports;
};

struct BindRequest {
    std::string symbol;   // Mach-O spelling, e.g. "_printf"
    std::string library;  // install name of the dylib it is bound from
    bool weak;            // weak import: 0 is an acceptable answer
};

// Returns the guest address to bind to, or 0 if the symbol is unknown.
using SymbolResolver = std::function<uint64_t(const BindRequest&)>;

struct LoaderOptions {
    // Imports from libraries for which this returns true are bound through
    // `native` (thunks) instead of loading an arm64 dylib.
    std::function<bool(const std::string& install_name)> is_native;
    SymbolResolver native;
    std::string homebrew_prefix;            // replaces @@HOMEBREW_PREFIX@@
    std::vector<std::string> library_path;  // searched by file name
};

// The main executable (images[0]) and every arm64 dylib it pulled in.
struct Program {
    std::vector<std::unique_ptr<LoadedImage>> images;
    std::vector<const LoadedImage*> init_order;  // dependencies before dependents
    const LoadedImage& main() const { return *images.front(); }
};

// Loads an arm64 MH_EXECUTE (thin, or the arm64 slice of a universal binary)
// at its preferred address, loads the arm64 dylibs it links (slid), and binds
// every import, two-level, to those dylibs' exports or to `opts.native`.
// Exits via fatal() on anything it cannot run.
Program load_program(const std::string& path, const LoaderOptions& opts);

// Single-image convenience used by tests of the binder: every import goes to
// `resolve`.
inline Program load_executable(const std::string& path, const SymbolResolver& resolve) {
    LoaderOptions o;
    o.is_native = [](const std::string&) { return true; };
    o.native = resolve;
    return load_program(path, o);
}

}  // namespace boxarm::macho
