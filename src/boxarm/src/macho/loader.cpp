#include "macho/loader.h"

#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

#include <climits>
#include <cerrno>
#include <algorithm>
#include <tuple>
#include <cstring>

#include "log.h"
#include "macho/macho.h"

namespace boxarm::macho {

namespace {

constexpr uint64_t kHostPage = 4096;

uint64_t page_down(uint64_t v) { return v & ~(kHostPage - 1); }
uint64_t page_up(uint64_t v) { return (v + kHostPage - 1) & ~(kHostPage - 1); }

uint32_t be32(uint32_t v) { return __builtin_bswap32(v); }
uint64_t be64(uint64_t v) { return __builtin_bswap64(v); }

const char* cpu_name(int32_t type) {
    switch (type) {
    case CPU_TYPE_ARM64: return "arm64";
    case CPU_TYPE_X86_64: return "x86_64";
    default: return "unknown";
    }
}

struct FileView {
    const uint8_t* data = nullptr;
    size_t size = 0;
};

FileView map_file(const std::string& path) {
    int fd = ::open(path.c_str(), O_RDONLY | O_CLOEXEC);
    if (fd < 0) fatal("cannot open %s: %s", path.c_str(), std::strerror(errno));
    struct stat st {};
    if (::fstat(fd, &st) != 0) fatal("cannot stat %s: %s", path.c_str(), std::strerror(errno));
    if (st.st_size < static_cast<off_t>(sizeof(mach_header_64)))
        fatal("%s: too small to be a Mach-O file", path.c_str());
    void* p = ::mmap(nullptr, st.st_size, PROT_READ, MAP_PRIVATE, fd, 0);
    ::close(fd);
    if (p == MAP_FAILED) fatal("cannot map %s: %s", path.c_str(), std::strerror(errno));
    return {static_cast<const uint8_t*>(p), static_cast<size_t>(st.st_size)};
}

// Returns the [offset, size) of the arm64 thin image inside the file.
std::pair<uint64_t, uint64_t> select_arm64_slice(const FileView& f, const std::string& path) {
    uint32_t magic;
    std::memcpy(&magic, f.data, 4);
    if (magic == MH_MAGIC_64) return {0, f.size};

    const uint32_t bemagic = be32(magic);
    if (bemagic != FAT_MAGIC && bemagic != FAT_MAGIC_64)
        fatal("%s: not a 64-bit Mach-O or universal binary (magic 0x%08x)", path.c_str(), magic);

    const bool is64 = bemagic == FAT_MAGIC_64;
    fat_header fh;
    std::memcpy(&fh, f.data, sizeof(fh));
    const uint32_t n = be32(fh.nfat_arch);
    const size_t entry_size = is64 ? sizeof(fat_arch_64) : sizeof(fat_arch);
    if (sizeof(fat_header) + uint64_t(n) * entry_size > f.size) fatal("%s: truncated fat header", path.c_str());

    int best = -1;
    uint64_t best_off = 0, best_size = 0;
    bool saw_arm64e = false;
    for (uint32_t i = 0; i < n; i++) {
        const uint8_t* e = f.data + sizeof(fat_header) + i * entry_size;
        int32_t type, subtype;
        uint64_t off, size;
        if (is64) {
            fat_arch_64 a;
            std::memcpy(&a, e, sizeof(a));
            type = be32(a.cputype), subtype = be32(a.cpusubtype), off = be64(a.offset), size = be64(a.size);
        } else {
            fat_arch a;
            std::memcpy(&a, e, sizeof(a));
            type = be32(a.cputype), subtype = be32(a.cpusubtype), off = be32(a.offset), size = be32(a.size);
        }
        BOXARM_DEBUG("fat slice %u: %s subtype %d at 0x%lx (+0x%lx)", i, cpu_name(type),
                     subtype & ~CPU_SUBTYPE_MASK, off, size);
        if (type != CPU_TYPE_ARM64) continue;
        const uint32_t sub = static_cast<uint32_t>(subtype) & ~CPU_SUBTYPE_MASK;
        if (sub == CPU_SUBTYPE_ARM64E) {
            saw_arm64e = true;
            continue;  // prefer plain arm64; arm64e needs PAC support
        }
        best = static_cast<int>(i), best_off = off, best_size = size;
    }
    if (best < 0) {
        if (saw_arm64e) fatal("%s: only an arm64e slice is present; arm64e (PAC) is not supported yet", path.c_str());
        fatal("%s: universal binary has no arm64 slice", path.c_str());
    }
    if (best_off + best_size > f.size) fatal("%s: arm64 slice lies outside the file", path.c_str());
    BOXARM_INFO("using arm64 slice at file offset 0x%lx", best_off);
    return {best_off, best_size};
}

struct DeferredProtect {
    uint64_t start, size;
    int prot;
};

// Resolves one image's imports by (symbol, library ordinal). Unresolved
// strong symbols are collected and reported together by finish().
class Binder {
public:
    using Lookup = std::function<uint64_t(const std::string& symbol, int ordinal, bool weak)>;

    Binder(Lookup lookup, const std::string& path) : lookup_(std::move(lookup)), path_(path) {}

    uint64_t resolve(const std::string& symbol, int ordinal, bool weak) {
        const uint64_t addr = lookup_(symbol, ordinal, weak);
        if (addr == 0 && !weak) {
            bool seen = false;
            for (const auto& m : missing_) seen |= m == symbol;
            if (!seen) missing_.push_back(symbol);
        }
        binds_++;
        return addr;
    }

    void finish() const {
        if (missing_.empty()) return;
        BOXARM_ERROR("%s: %zu unresolved symbol(s):", path_.c_str(), missing_.size());
        for (size_t i = 0; i < missing_.size() && i < 32; i++) BOXARM_ERROR("  %s", missing_[i].c_str());
        if (missing_.size() > 32) BOXARM_ERROR("  ...");
        fatal("cannot run %s", path_.c_str());
    }

    size_t binds() const { return binds_; }

private:
    Lookup lookup_;
    std::string path_;
    std::vector<std::string> missing_;
    size_t binds_ = 0;
};

// Applies chained fixups (rebases and binds) in place. `base` is where the
// mach header was mapped, `slide` how far that is from its preferred address.
void apply_chained_fixups(const uint8_t* image, uint64_t image_size, const linkedit_data_command& cmd,
                          uint64_t base, int64_t slide, Binder& binder, const std::string& path) {
    if (uint64_t(cmd.dataoff) + cmd.datasize > image_size) fatal("%s: chained fixups out of range", path.c_str());
    const uint8_t* blob = image + cmd.dataoff;
    const uint8_t* blob_end = blob + cmd.datasize;
    dyld_chained_fixups_header h;
    std::memcpy(&h, blob, sizeof(h));
    if (h.fixups_version != 0) fatal("%s: unknown chained fixups version %u", path.c_str(), h.fixups_version);
    if (h.symbols_format != 0) fatal("%s: compressed chained-fixup symbols not supported", path.c_str());

    // Resolve every import once, up front.
    struct Import {
        uint64_t value;  // resolved address + import addend
    };
    std::vector<Import> imports(h.imports_count);
    for (uint32_t i = 0; i < h.imports_count; i++) {
        int ordinal;
        bool weak;
        uint32_t name_off;
        int64_t addend = 0;
        switch (h.imports_format) {
        case 1:    // DYLD_CHAINED_IMPORT
        case 2: {  // DYLD_CHAINED_IMPORT_ADDEND
            const size_t stride = h.imports_format == 1 ? 4 : 8;
            uint32_t imp;
            std::memcpy(&imp, blob + h.imports_offset + i * stride, 4);
            ordinal = static_cast<int8_t>(imp & 0xff);
            weak = (imp >> 8) & 1;
            name_off = imp >> 9;
            if (h.imports_format == 2) {
                int32_t a;
                std::memcpy(&a, blob + h.imports_offset + i * stride + 4, 4);
                addend = a;
            }
            break;
        }
        case 3: {  // DYLD_CHAINED_IMPORT_ADDEND64
            uint64_t imp;
            std::memcpy(&imp, blob + h.imports_offset + i * 16, 8);
            ordinal = static_cast<int16_t>(imp & 0xffff);
            weak = (imp >> 16) & 1;
            name_off = static_cast<uint32_t>(imp >> 32);
            std::memcpy(&addend, blob + h.imports_offset + i * 16 + 8, 8);
            break;
        }
        default:
            fatal("%s: chained imports format %u not supported", path.c_str(), h.imports_format);
        }
        const uint8_t* name = blob + h.symbols_offset + name_off;
        if (name >= blob_end) fatal("%s: import name out of range", path.c_str());
        const std::string sym(reinterpret_cast<const char*>(name), strnlen(reinterpret_cast<const char*>(name), blob_end - name));
        const uint64_t addr = binder.resolve(sym, ordinal, weak);
        imports[i].value = addr ? addr + addend : 0;
    }

    const uint8_t* starts = blob + h.starts_offset;
    uint32_t seg_count;
    std::memcpy(&seg_count, starts, 4);
    for (uint32_t s = 0; s < seg_count; s++) {
        uint32_t seg_info_off;
        std::memcpy(&seg_info_off, starts + 4 + s * 4, 4);
        if (seg_info_off == 0) continue;
        const uint8_t* si = starts + seg_info_off;
        uint16_t page_size, pointer_format, page_count;
        uint64_t segment_offset;
        std::memcpy(&page_size, si + 4, 2);
        std::memcpy(&pointer_format, si + 6, 2);
        std::memcpy(&segment_offset, si + 8, 8);
        std::memcpy(&page_count, si + 20, 2);

        constexpr uint16_t DYLD_CHAINED_PTR_64 = 2;
        constexpr uint16_t DYLD_CHAINED_PTR_64_OFFSET = 6;
        if (pointer_format != DYLD_CHAINED_PTR_64 && pointer_format != DYLD_CHAINED_PTR_64_OFFSET)
            fatal("%s: chained pointer format %u not supported (arm64e?)", path.c_str(), pointer_format);

        for (uint16_t p = 0; p < page_count; p++) {
            uint16_t start;
            std::memcpy(&start, si + 22 + p * 2, 2);
            if (start == 0xffff) continue;  // DYLD_CHAINED_PTR_START_NONE
            uint64_t loc = base + segment_offset + uint64_t(p) * page_size + start;
            for (;;) {
                uint64_t raw;
                std::memcpy(&raw, reinterpret_cast<void*>(loc), 8);
                const uint64_t next = (raw >> 51) & 0xfff;
                uint64_t value;
                if (raw >> 63) {  // bind: ordinal:24 addend:8
                    const uint32_t ordinal = raw & 0xffffff;
                    const uint64_t addend = (raw >> 24) & 0xff;
                    if (ordinal >= imports.size()) fatal("%s: bind ordinal %u out of range", path.c_str(), ordinal);
                    value = imports[ordinal].value ? imports[ordinal].value + addend : 0;
                } else {  // rebase: target:36 high8:8
                    uint64_t target = raw & 0xfffffffffULL;
                    const uint64_t high8 = (raw >> 36) & 0xff;
                    if (pointer_format == DYLD_CHAINED_PTR_64_OFFSET) target += base;
                    else target += slide;
                    value = target | (high8 << 56);
                }
                std::memcpy(reinterpret_cast<void*>(loc), &value, 8);
                if (next == 0) break;
                loc += next * 4;
            }
        }
    }
}

uint64_t read_uleb(const uint8_t*& p, const uint8_t* end) {
    uint64_t v = 0;
    int shift = 0;
    while (p < end) {
        const uint8_t b = *p++;
        if (shift < 64) v |= uint64_t(b & 0x7f) << shift;
        shift += 7;
        if (!(b & 0x80)) break;
    }
    return v;
}

int64_t read_sleb(const uint8_t*& p, const uint8_t* end) {
    int64_t v = 0;
    int shift = 0;
    uint8_t b = 0;
    while (p < end) {
        b = *p++;
        if (shift < 64) v |= int64_t(b & 0x7f) << shift;
        shift += 7;
        if (!(b & 0x80)) break;
    }
    if (shift < 64 && (b & 0x40)) v |= -(int64_t(1) << shift);
    return v;
}

// Runs a classic (LC_DYLD_INFO) bind opcode stream: regular or lazy binds.
void run_bind_opcodes(const uint8_t* p, const uint8_t* end, const std::vector<segment_command_64>& segs,
                      int64_t slide, Binder& binder, const std::string& path) {
    int ordinal = 0;
    std::string symbol;
    bool weak = false;
    int64_t addend = 0;
    uint32_t seg_index = 0;
    uint64_t offset = 0;

    auto do_bind = [&]() {
        if (seg_index >= segs.size()) fatal("%s: bind segment %u out of range", path.c_str(), seg_index);
        const auto& sc = segs[seg_index];
        if (offset + 8 > sc.vmsize) fatal("%s: bind offset %#lx outside %s", path.c_str(), offset, sc.segname);
        const uint64_t addr = binder.resolve(symbol, ordinal, weak);
        const uint64_t value = addr ? addr + addend : 0;
        std::memcpy(reinterpret_cast<void*>(sc.vmaddr + slide + offset), &value, 8);
    };

    while (p < end) {
        const uint8_t op = *p & 0xf0, imm = *p & 0x0f;
        p++;
        switch (op) {
        case 0x00: break;  // DONE: also separates lazy-bind entries, so keep going
        case 0x10: ordinal = imm; break;                              // SET_DYLIB_ORDINAL_IMM
        case 0x20: ordinal = static_cast<int>(read_uleb(p, end)); break;  // SET_DYLIB_ORDINAL_ULEB
        case 0x30: ordinal = imm ? static_cast<int8_t>(0xf0 | imm) : 0; break;  // SET_DYLIB_SPECIAL_IMM
        case 0x40: {  // SET_SYMBOL_TRAILING_FLAGS_IMM
            const char* name = reinterpret_cast<const char*>(p);
            const size_t len = strnlen(name, end - p);
            symbol.assign(name, len);
            weak = imm & 1;  // BIND_SYMBOL_FLAGS_WEAK_IMPORT
            p += len + 1;
            break;
        }
        case 0x50:  // SET_TYPE_IMM
            if (imm != 1) fatal("%s: bind type %u not supported", path.c_str(), imm);
            break;
        case 0x60: addend = read_sleb(p, end); break;  // SET_ADDEND_SLEB
        case 0x70:                                       // SET_SEGMENT_AND_OFFSET_ULEB
            seg_index = imm;
            offset = read_uleb(p, end);
            break;
        case 0x80: offset += read_uleb(p, end); break;  // ADD_ADDR_ULEB
        case 0x90:                                      // DO_BIND
            do_bind();
            offset += 8;
            break;
        case 0xa0:  // DO_BIND_ADD_ADDR_ULEB
            do_bind();
            offset += 8 + read_uleb(p, end);
            break;
        case 0xb0:  // DO_BIND_ADD_ADDR_IMM_SCALED
            do_bind();
            offset += 8 + uint64_t(imm) * 8;
            break;
        case 0xc0: {  // DO_BIND_ULEB_TIMES_SKIPPING_ULEB
            const uint64_t count = read_uleb(p, end);
            const uint64_t skip = read_uleb(p, end);
            for (uint64_t i = 0; i < count; i++) {
                do_bind();
                offset += 8 + skip;
            }
            break;
        }
        default:
            fatal("%s: bind opcode %#x not supported", path.c_str(), op);
        }
    }
}

// Runs a classic (LC_DYLD_INFO) rebase opcode stream: adds `slide` to every
// pointer it names.
void run_rebase_opcodes(const uint8_t* p, const uint8_t* end, const std::vector<segment_command_64>& segs,
                        int64_t slide, const std::string& path) {
    uint32_t seg_index = 0;
    uint64_t offset = 0;
    auto rebase = [&]() {
        if (seg_index >= segs.size()) fatal("%s: rebase segment %u out of range", path.c_str(), seg_index);
        const auto& sc = segs[seg_index];
        if (offset + 8 > sc.vmsize) fatal("%s: rebase offset %#lx outside %s", path.c_str(), offset, sc.segname);
        auto* loc = reinterpret_cast<uint64_t*>(sc.vmaddr + slide + offset);
        uint64_t v;
        std::memcpy(&v, loc, 8);
        v += slide;
        std::memcpy(loc, &v, 8);
        offset += 8;
    };
    while (p < end) {
        const uint8_t op = *p & 0xf0, imm = *p & 0x0f;
        p++;
        switch (op) {
        case 0x00: return;  // DONE
        case 0x10:          // SET_TYPE_IMM
            if (imm != 1) fatal("%s: rebase type %u not supported", path.c_str(), imm);
            break;
        case 0x20:  // SET_SEGMENT_AND_OFFSET_ULEB
            seg_index = imm;
            offset = read_uleb(p, end);
            break;
        case 0x30: offset += read_uleb(p, end); break;  // ADD_ADDR_ULEB
        case 0x40: offset += uint64_t(imm) * 8; break;  // ADD_ADDR_IMM_SCALED
        case 0x50:                                       // DO_REBASE_IMM_TIMES
            for (int i = 0; i < imm; i++) rebase();
            break;
        case 0x60: {  // DO_REBASE_ULEB_TIMES
            const uint64_t n = read_uleb(p, end);
            for (uint64_t i = 0; i < n; i++) rebase();
            break;
        }
        case 0x70:  // DO_REBASE_ADD_ADDR_ULEB
            rebase();
            offset += read_uleb(p, end);
            break;
        case 0x80: {  // DO_REBASE_ULEB_TIMES_SKIPPING_ULEB
            const uint64_t n = read_uleb(p, end);
            const uint64_t skip = read_uleb(p, end);
            for (uint64_t i = 0; i < n; i++) {
                rebase();
                offset += skip;
            }
            break;
        }
        default:
            fatal("%s: rebase opcode %#x not supported", path.c_str(), op);
        }
    }
}

// Walks an export trie into `out`.
void parse_export_trie(const uint8_t* trie, size_t size, std::unordered_map<std::string, Export>& out,
                       const std::string& path) {
    const uint8_t* end = trie + size;
    struct Pending {
        uint64_t node;
        std::string prefix;
    };
    std::vector<Pending> stack{{0, ""}};
    size_t visited = 0;
    while (!stack.empty()) {
        Pending cur = std::move(stack.back());
        stack.pop_back();
        if (cur.node >= size) fatal("%s: export trie node out of range", path.c_str());
        if (++visited > 1000000) fatal("%s: export trie too large or cyclic", path.c_str());
        const uint8_t* p = trie + cur.node;
        const uint64_t term_size = read_uleb(p, end);
        const uint8_t* children = p + term_size;
        if (term_size) {
            Export e;
            e.flags = read_uleb(p, end);
            if (e.flags & EXPORT_SYMBOL_FLAGS_REEXPORT) {
                e.reexport_ordinal = static_cast<int>(read_uleb(p, end));
                const char* n = reinterpret_cast<const char*>(p);
                e.reexport_name.assign(n, strnlen(n, end - p));
            } else {
                e.value = read_uleb(p, end);
                if (e.flags & EXPORT_SYMBOL_FLAGS_STUB_AND_RESOLVER) read_uleb(p, end);  // resolver
            }
            out.emplace(cur.prefix, std::move(e));
        }
        if (children >= end) continue;
        p = children;
        const uint8_t nchildren = *p++;
        for (uint8_t i = 0; i < nchildren && p < end; i++) {
            const char* edge = reinterpret_cast<const char*>(p);
            const size_t len = strnlen(edge, end - p);
            p += len + 1;
            const uint64_t child = read_uleb(p, end);
            stack.push_back({child, cur.prefix + std::string(edge, len)});
        }
    }
}

// An image that has been mapped but not yet bound.
struct Pending {
    LoadedImage* img;
    FileView file;
    const uint8_t* image;  // start of the arm64 slice
    uint64_t slice_size;
    std::vector<segment_command_64> segs;
    std::vector<section_64> init_sections;
    std::vector<section_64> tlv_sections;  // thread-local regular/zerofill/variables
    std::vector<section_64> all_sections;
    linkedit_data_command chained{};
    bool has_chained = false;
    dyld_info_command dyld_info{};
    bool has_dyld_info = false;
    std::vector<DeferredProtect> protects;
    // Resolved dependencies, by ordinal - 1: an emulated image or nullptr
    // (native thunks).
    std::vector<LoadedImage*> deps;
};

bool file_exists(const std::string& p) {
    struct stat st {};
    return ::stat(p.c_str(), &st) == 0 && S_ISREG(st.st_mode);
}

std::string dirname_of(const std::string& p) {
    const auto slash = p.rfind('/');
    return slash == std::string::npos ? "." : p.substr(0, slash);
}

std::string basename_of(const std::string& p) {
    const auto slash = p.rfind('/');
    return slash == std::string::npos ? p : p.substr(slash + 1);
}

std::string replace_prefix(const std::string& s, const std::string& prefix, const std::string& with) {
    return s.compare(0, prefix.size(), prefix) == 0 ? with + s.substr(prefix.size()) : s;
}

// macOS system libraries that ship in other packages under other names.
const char* const kAliases[][3] = {
    {"libncurses.5.4.dylib", "libncursesw.6.dylib", "libncurses.6.dylib"},
    {"libncurses.dylib", "libncursesw.6.dylib", "libncurses.6.dylib"},
    {"libedit.3.dylib", "libedit.0.dylib", nullptr},
};

class Linker {
public:
    explicit Linker(const LoaderOptions& opts) : opts_(opts) {}

    Program run(const std::string& path) {
        Pending& main = map_image(path, /*executable=*/true);
        main_ = main.img;
        executable_dir_ = dirname_of(path);
        // Breadth-first: map every dependency before binding anything, so
        // export lookups see all images.
        for (size_t i = 0; i < pending_.size(); i++) resolve_deps(*pending_[i]);
        for (auto& p : pending_) bind(*p);
        for (auto& p : pending_) finish(*p);

        Program prog;
        std::vector<LoadedImage*> order;
        std::unordered_map<LoadedImage*, int> state;
        for (auto& p : pending_) visit_init(p->img, state, order);
        for (auto& p : pending_) prog.images.emplace_back(p->img);
        for (auto* img : order) prog.init_order.push_back(img);
        return prog;
    }

private:
    Pending* pending_for(LoadedImage* img) {
        for (auto& p : pending_)
            if (p->img == img) return p.get();
        return nullptr;
    }

    void visit_init(LoadedImage* img, std::unordered_map<LoadedImage*, int>& state, std::vector<LoadedImage*>& order) {
        if (state[img]) return;  // done, or in progress (cycle: break it here)
        state[img] = 1;
        for (auto* d : pending_for(img)->deps)
            if (d) visit_init(d, state, order);
        order.push_back(img);
        state[img] = 2;
    }

    // ------------------------------------------------------------ mapping

    Pending& map_image(const std::string& path, bool executable) {
        auto pend = std::make_unique<Pending>();
        auto* img = new LoadedImage;
        pend->img = img;
        img->path = path;
        img->is_executable = executable;
        pend->file = map_file(path);
        const auto [slice_off, slice_size] = select_arm64_slice(pend->file, path);
        pend->image = pend->file.data + slice_off;
        pend->slice_size = slice_size;
        const uint8_t* image = pend->image;

        mach_header_64 mh;
        std::memcpy(&mh, image, sizeof(mh));
        if (mh.magic != MH_MAGIC_64) fatal("%s: bad Mach-O magic in slice", path.c_str());
        if (mh.cputype != CPU_TYPE_ARM64)
            fatal("%s: is %s, not arm64", path.c_str(), cpu_name(mh.cputype));
        if ((static_cast<uint32_t>(mh.cpusubtype) & ~CPU_SUBTYPE_MASK) == CPU_SUBTYPE_ARM64E)
            fatal("%s: arm64e (PAC) binaries are not supported yet", path.c_str());
        if (executable && mh.filetype != MH_EXECUTE)
            fatal("%s: not an executable (filetype %u)", path.c_str(), mh.filetype);
        if (!executable && mh.filetype != MH_DYLIB && mh.filetype != MH_BUNDLE)
            fatal("%s: not a dylib (filetype %u)", path.c_str(), mh.filetype);
        if (sizeof(mh) + uint64_t(mh.sizeofcmds) > slice_size) fatal("%s: load commands truncated", path.c_str());

        uint64_t main_off = 0;
        bool have_main = false, have_thread = false;
        uint64_t thread_pc = 0;
        const linkedit_data_command* exports_trie = nullptr;
        linkedit_data_command exports_copy{};

        auto cstr_at = [&](const uint8_t* cmd, uint32_t off, uint32_t cmdsize) {
            if (off >= cmdsize) return std::string();
            return std::string(reinterpret_cast<const char*>(cmd + off),
                               strnlen(reinterpret_cast<const char*>(cmd + off), cmdsize - off));
        };

        const uint8_t* cp = image + sizeof(mh);
        const uint8_t* cend = cp + mh.sizeofcmds;
        for (uint32_t i = 0; i < mh.ncmds; i++) {
            load_command lc;
            if (cp + sizeof(lc) > cend) fatal("%s: load command %u truncated", path.c_str(), i);
            std::memcpy(&lc, cp, sizeof(lc));
            if (lc.cmdsize < sizeof(lc) || cp + lc.cmdsize > cend)
                fatal("%s: bad cmdsize in command %u", path.c_str(), i);

            switch (lc.cmd) {
            case LC_SEGMENT_64: {
                segment_command_64 sc;
                std::memcpy(&sc, cp, sizeof(sc));
                pend->segs.push_back(sc);
                for (uint32_t s = 0; s < sc.nsects; s++) {
                    const uint8_t* sp = cp + sizeof(sc) + s * sizeof(section_64);
                    if (sp + sizeof(section_64) > cp + lc.cmdsize) fatal("%s: sections truncated", path.c_str());
                    section_64 sec;
                    std::memcpy(&sec, sp, sizeof(sec));
                    const uint32_t type = sec.flags & SECTION_TYPE;
                    pend->all_sections.push_back(sec);
                    if (type == S_MOD_INIT_FUNC_POINTERS || type == S_INIT_FUNC_OFFSETS)
                        pend->init_sections.push_back(sec);
                    if (type == S_THREAD_LOCAL_REGULAR || type == S_THREAD_LOCAL_ZEROFILL ||
                        type == S_THREAD_LOCAL_VARIABLES)
                        pend->tlv_sections.push_back(sec);
                }
                break;
            }
            case LC_MAIN: {
                entry_point_command ep;
                std::memcpy(&ep, cp, sizeof(ep));
                main_off = ep.entryoff;
                img->stack_size = ep.stacksize;
                have_main = true;
                break;
            }
            case LC_UNIXTHREAD: {
                uint32_t flavor;
                std::memcpy(&flavor, cp + 8, 4);
                if (flavor != ARM_THREAD_STATE64 || 16 + sizeof(arm_thread_state64) > lc.cmdsize)
                    fatal("%s: LC_UNIXTHREAD flavor %u not supported", path.c_str(), flavor);
                arm_thread_state64 ts;
                std::memcpy(&ts, cp + 16, sizeof(ts));
                thread_pc = ts.pc;
                have_thread = true;
                break;
            }
            case LC_LOAD_DYLINKER: {
                uint32_t name_off;
                std::memcpy(&name_off, cp + 8, 4);
                img->dylinker = cstr_at(cp, name_off, lc.cmdsize);
                break;
            }
            case LC_ID_DYLIB: {
                dylib_command dc;
                std::memcpy(&dc, cp, sizeof(dc));
                img->install_name = cstr_at(cp, dc.name_offset, lc.cmdsize);
                break;
            }
            case LC_LOAD_DYLIB:
            case LC_LOAD_WEAK_DYLIB:
            case LC_REEXPORT_DYLIB:
            case LC_LAZY_LOAD_DYLIB:
            case LC_LOAD_UPWARD_DYLIB: {
                dylib_command dc;
                std::memcpy(&dc, cp, sizeof(dc));
                img->dylibs.push_back(cstr_at(cp, dc.name_offset, lc.cmdsize));
                img->reexported.push_back(lc.cmd == LC_REEXPORT_DYLIB);
                pend_weak_.emplace_back(img, img->dylibs.size() - 1, lc.cmd == LC_LOAD_WEAK_DYLIB);
                break;
            }
            case LC_RPATH: {
                uint32_t off;
                std::memcpy(&off, cp + 8, 4);
                img->rpaths.push_back(cstr_at(cp, off, lc.cmdsize));
                break;
            }
            case LC_DYLD_CHAINED_FIXUPS:
                std::memcpy(&pend->chained, cp, sizeof(pend->chained));
                pend->has_chained = true;
                break;
            case LC_DYLD_EXPORTS_TRIE:
                std::memcpy(&exports_copy, cp, sizeof(exports_copy));
                exports_trie = &exports_copy;
                break;
            case LC_DYLD_INFO:
            case LC_DYLD_INFO_ONLY:
                if (lc.cmdsize < sizeof(dyld_info_command)) fatal("%s: short LC_DYLD_INFO", path.c_str());
                std::memcpy(&pend->dyld_info, cp, sizeof(pend->dyld_info));
                pend->has_dyld_info = true;
                break;
            default:
                break;
            }
            cp += lc.cmdsize;
        }

        for (const auto& d : img->dylibs) BOXARM_DEBUG("%s links %s", basename_of(path).c_str(), d.c_str());

        // Where it goes: executables at their preferred address (identity),
        // dylibs wherever the kernel finds room for the whole span.
        uint64_t lo = UINT64_MAX, hi = 0;
        for (const auto& sc : pend->segs) {
            if (sc.vmsize == 0 || (sc.vmaddr == 0 && sc.initprot == 0 && executable)) continue;
            lo = std::min(lo, page_down(sc.vmaddr));
            hi = std::max(hi, page_up(sc.vmaddr + sc.vmsize));
        }
        if (lo >= hi) fatal("%s: no segments to map", path.c_str());
        int64_t slide = 0;
        if (!executable) {
            void* r = ::mmap(nullptr, hi - lo, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
            if (r == MAP_FAILED) fatal("%s: cannot reserve %#lx bytes: %s", path.c_str(), hi - lo, std::strerror(errno));
            slide = static_cast<int64_t>(reinterpret_cast<uint64_t>(r) - lo);
        }
        img->slide = slide;

        // Map segments read-write first, so fixups can be applied, then restrict.
        uint64_t text_vmaddr = 0;
        bool have_text = false;
        for (const auto& sc : pend->segs) {
            std::string name(sc.segname, strnlen(sc.segname, sizeof(sc.segname)));
            if (sc.vmsize == 0) continue;
            if (executable && sc.vmaddr == 0 && sc.initprot == 0) {
                BOXARM_DEBUG("segment %s: left unmapped (page zero, %#lx bytes)", name.c_str(), sc.vmsize);
                continue;
            }
            if (sc.fileoff + sc.filesize > slice_size) fatal("%s: segment %s outside file", path.c_str(), name.c_str());
            if (sc.filesize > sc.vmsize) fatal("%s: segment %s filesize > vmsize", path.c_str(), name.c_str());

            const uint64_t start = page_down(sc.vmaddr + slide);
            const uint64_t end = page_up(sc.vmaddr + slide + sc.vmsize);
            const int flags = MAP_PRIVATE | MAP_ANONYMOUS | (executable ? MAP_FIXED_NOREPLACE : MAP_FIXED);
            void* p = ::mmap(reinterpret_cast<void*>(start), end - start, PROT_READ | PROT_WRITE, flags, -1, 0);
            if (p == MAP_FAILED || reinterpret_cast<uint64_t>(p) != start)
                fatal("%s: cannot map segment %s at %#lx: %s", path.c_str(), name.c_str(), start,
                      p == MAP_FAILED ? std::strerror(errno) : "kernel chose another address");
            std::memcpy(reinterpret_cast<void*>(sc.vmaddr + slide), image + sc.fileoff, sc.filesize);

            // The guest never executes natively, so host pages never need PROT_EXEC.
            int prot = 0;
            if (sc.initprot & VM_PROT_READ) prot |= PROT_READ;
            if (sc.initprot & VM_PROT_WRITE) prot |= PROT_WRITE;
            if (sc.initprot & VM_PROT_EXECUTE) prot |= PROT_READ;  // instruction fetch reads memory
            pend->protects.push_back({start, end - start, prot});
            img->segments.push_back({name, start, end - start, prot, (sc.initprot & VM_PROT_EXECUTE) != 0});
            BOXARM_INFO("%s: segment %-12s %#014lx-%#014lx %c%c%c", basename_of(path).c_str(), name.c_str(), start,
                        end, (sc.initprot & VM_PROT_READ) ? 'r' : '-', (sc.initprot & VM_PROT_WRITE) ? 'w' : '-',
                        (sc.initprot & VM_PROT_EXECUTE) ? 'x' : '-');

            if (sc.fileoff == 0 && sc.filesize != 0) {
                text_vmaddr = sc.vmaddr;
                have_text = true;
            }
        }
        if (!have_text) fatal("%s: no segment maps the Mach-O header", path.c_str());
        img->mach_header = text_vmaddr + slide;

        // Exports, for other images to bind against.
        if (exports_trie && exports_trie->datasize) {
            if (uint64_t(exports_trie->dataoff) + exports_trie->datasize > slice_size)
                fatal("%s: export trie out of range", path.c_str());
            parse_export_trie(image + exports_trie->dataoff, exports_trie->datasize, img->exports, path);
        } else if (pend->has_dyld_info && pend->dyld_info.export_size) {
            if (uint64_t(pend->dyld_info.export_off) + pend->dyld_info.export_size > slice_size)
                fatal("%s: export trie out of range", path.c_str());
            parse_export_trie(image + pend->dyld_info.export_off, pend->dyld_info.export_size, img->exports, path);
        }
        BOXARM_DEBUG("%s: %zu export(s)", basename_of(path).c_str(), img->exports.size());

        if (executable) {
            if (have_main) {
                img->entry = img->mach_header + main_off;
                img->entry_is_main = true;
            } else if (have_thread) {
                img->entry = thread_pc + slide;
            } else {
                fatal("%s: no LC_MAIN or LC_UNIXTHREAD", path.c_str());
            }
            BOXARM_INFO("entry %#lx (%s)", img->entry, img->entry_is_main ? "LC_MAIN" : "LC_UNIXTHREAD");
        }

        pending_.push_back(std::move(pend));
        return *pending_.back();
    }

    // ------------------------------------------------------------ search

    // Expands @-prefixes. Returns candidate paths, in order.
    std::vector<std::string> expand(const std::string& name, const Pending& from) {
        std::string n = name;
        if (!opts_.homebrew_prefix.empty()) {
            n = replace_prefix(n, "@@HOMEBREW_PREFIX@@", opts_.homebrew_prefix);
            n = replace_prefix(n, "@@HOMEBREW_CELLAR@@", opts_.homebrew_prefix + "/Cellar");
        }
        n = replace_prefix(n, "@executable_path", executable_dir_);
        n = replace_prefix(n, "@loader_path", dirname_of(from.img->path));
        if (n.compare(0, 7, "@rpath/") != 0) return {n};
        std::vector<std::string> out;
        // Run-path search: the loading image's rpaths, then the executable's.
        std::vector<std::pair<const LoadedImage*, std::string>> rps;
        for (const auto& r : from.img->rpaths) rps.emplace_back(from.img, r);
        if (main_ && main_ != from.img)
            for (const auto& r : main_->rpaths) rps.emplace_back(main_, r);
        for (const auto& [owner, r] : rps) {
            std::string dir = r;
            if (!opts_.homebrew_prefix.empty()) dir = replace_prefix(dir, "@@HOMEBREW_PREFIX@@", opts_.homebrew_prefix);
            dir = replace_prefix(dir, "@executable_path", executable_dir_);
            dir = replace_prefix(dir, "@loader_path", dirname_of(owner->path));
            out.push_back(dir + n.substr(6));
        }
        return out;
    }

    static bool is_macho_file(const std::string& p) {
        if (!file_exists(p)) return false;
        int fd = ::open(p.c_str(), O_RDONLY | O_CLOEXEC);
        if (fd < 0) return false;
        uint32_t magic = 0;
        const bool ok = ::read(fd, &magic, 4) == 4;
        ::close(fd);
        return ok && (magic == MH_MAGIC_64 || be32(magic) == FAT_MAGIC || be32(magic) == FAT_MAGIC_64);
    }

    // Returns the file to load for install name `name`, "" for native.
    std::string locate(const std::string& name, const Pending& from, bool& found) {
        found = true;
        if (opts_.is_native && opts_.is_native(name)) return "";
        for (const auto& cand : expand(name, from))
            if (is_macho_file(cand)) return cand;
        // By file name along the library path, then known aliases.
        std::vector<std::string> names{basename_of(name)};
        for (const auto& a : kAliases)
            if (names[0] == a[0])
                for (int k = 1; k < 3; k++)
                    if (a[k]) names.push_back(a[k]);
        for (const auto& n : names)
            for (const auto& dir : opts_.library_path)
                if (is_macho_file(dir + "/" + n)) return dir + "/" + n;
        // A system library nobody provides as arm64 code: thunks, with traps
        // for whatever they lack.
        if (name.compare(0, 9, "/usr/lib/") == 0 || name.compare(0, 8, "/System/") == 0) return "";
        found = false;
        return "";
    }

    void resolve_deps(Pending& p) {
        LoadedImage* img = p.img;
        p.deps.assign(img->dylibs.size(), nullptr);
        for (size_t i = 0; i < img->dylibs.size(); i++) {
            const std::string& name = img->dylibs[i];
            if (auto it = by_name_.find(name); it != by_name_.end()) {
                p.deps[i] = it->second;
                continue;
            }
            bool found;
            const std::string file = locate(name, p, found);
            if (!found) {
                bool weak = false;
                for (const auto& [owner, idx, w] : pend_weak_)
                    if (owner == img && idx == i) weak = w;
                if (weak) {
                    BOXARM_INFO("weak library %s not found", name.c_str());
                    continue;
                }
                fatal("%s: library not found: %s (use -L <dir> or --homebrew-prefix)", img->path.c_str(),
                      name.c_str());
            }
            if (file.empty()) {
                BOXARM_DEBUG("%s -> native", name.c_str());
                continue;
            }
            char real[PATH_MAX];
            const std::string key = ::realpath(file.c_str(), real) ? real : file;
            LoadedImage* dep;
            if (auto it = by_file_.find(key); it != by_file_.end()) {
                dep = it->second;
            } else {
                BOXARM_INFO("loading %s for %s", file.c_str(), name.c_str());
                dep = map_image(file, false).img;
                by_file_[key] = dep;
                if (!dep->install_name.empty()) by_name_.emplace(dep->install_name, dep);
            }
            by_name_.emplace(name, dep);
            p.deps[i] = dep;
        }
    }

    // ------------------------------------------------------------ binding

    // Looks `symbol` up in an emulated image (and what it re-exports).
    uint64_t lookup_in(LoadedImage* img, const std::string& symbol, bool weak, int depth = 0) {
        if (depth > 16) return 0;
        Pending* p = pending_for(img);
        if (auto it = img->exports.find(symbol); it != img->exports.end()) {
            const Export& e = it->second;
            if (e.flags & EXPORT_SYMBOL_FLAGS_REEXPORT) {
                const std::string& target = e.reexport_name.empty() ? symbol : e.reexport_name;
                return lookup_dep(*p, e.reexport_ordinal, target, weak, depth + 1);
            }
            if ((e.flags & EXPORT_SYMBOL_FLAGS_KIND_MASK) == EXPORT_SYMBOL_FLAGS_KIND_ABSOLUTE) return e.value;
            if ((e.flags & EXPORT_SYMBOL_FLAGS_KIND_MASK) == EXPORT_SYMBOL_FLAGS_KIND_THREAD_LOCAL)
                BOXARM_WARN("%s: thread-local export %s is not supported", img->path.c_str(), symbol.c_str());
            return img->mach_header + e.value;
        }
        for (size_t i = 0; i < img->dylibs.size(); i++) {
            if (!img->reexported[i]) continue;
            if (uint64_t a = lookup_dep(*p, static_cast<int>(i + 1), symbol, true, depth + 1)) return a;
        }
        return 0;
    }

    uint64_t lookup_dep(Pending& p, int ordinal, const std::string& symbol, bool weak, int depth) {
        if (ordinal < 1 || size_t(ordinal) > p.deps.size()) return 0;
        if (LoadedImage* d = p.deps[ordinal - 1]) return lookup_in(d, symbol, weak, depth);
        return opts_.native({symbol, p.img->dylibs[ordinal - 1], weak});
    }

    uint64_t lookup_flat(const std::string& symbol, bool weak) {
        for (auto& q : pending_)
            if (uint64_t a = lookup_in(q->img, symbol, true)) return a;
        return opts_.native({symbol, "<flat lookup>", weak});
    }

    uint64_t lookup(Pending& p, const std::string& symbol, int ordinal, bool weak) {
        if (ordinal >= 1) {
            if (size_t(ordinal) > p.deps.size()) fatal("%s: library ordinal %d out of range", p.img->path.c_str(), ordinal);
            if (!p.deps[ordinal - 1] && !opts_.native) return 0;
            return lookup_dep(p, ordinal, symbol, weak, 0);
        }
        switch (ordinal) {
        case 0: return lookup_in(p.img, symbol, weak);   // BIND_SPECIAL_DYLIB_SELF
        case -1: return lookup_in(main_, symbol, weak);  // BIND_SPECIAL_DYLIB_MAIN_EXECUTABLE
        case -2: return lookup_flat(symbol, weak);       // BIND_SPECIAL_DYLIB_FLAT_LOOKUP
        case -3: return lookup_flat(symbol, true);       // BIND_SPECIAL_DYLIB_WEAK_LOOKUP
        default: fatal("%s: special library ordinal %d not supported", p.img->path.c_str(), ordinal);
        }
    }

    void bind(Pending& p) {
        LoadedImage* img = p.img;
        Binder binder([&](const std::string& s, int ord, bool weak) { return lookup(p, s, ord, weak); }, img->path);
        if (p.has_chained) {
            apply_chained_fixups(p.image, p.slice_size, p.chained, img->mach_header, img->slide, binder, img->path);
        } else if (p.has_dyld_info) {
            auto range = [&](uint32_t off, uint32_t size) -> std::pair<const uint8_t*, const uint8_t*> {
                if (uint64_t(off) + size > p.slice_size) fatal("%s: dyld info out of range", img->path.c_str());
                return {p.image + off, p.image + off + size};
            };
            if (img->slide && p.dyld_info.rebase_size) {
                auto [b, e] = range(p.dyld_info.rebase_off, p.dyld_info.rebase_size);
                run_rebase_opcodes(b, e, p.segs, img->slide, img->path);
            }
            // Weak binds only coalesce definitions across images: skipped.
            for (auto [off, size] : {std::pair{p.dyld_info.bind_off, p.dyld_info.bind_size},
                                     std::pair{p.dyld_info.lazy_bind_off, p.dyld_info.lazy_bind_size}}) {
                if (!size) continue;
                auto [b, e] = range(off, size);
                run_bind_opcodes(b, e, p.segs, img->slide, binder, img->path);
            }
        } else if (img->slide) {
            fatal("%s: no fixup information, cannot slide it", img->path.c_str());
        }
        binder.finish();
        if (binder.binds())
            BOXARM_INFO("%s: bound %zu import reference(s)", basename_of(img->path).c_str(), binder.binds());
    }

    void finish(Pending& p) {
        LoadedImage* img = p.img;
        // Initializers, read after fixups (pointer sections were rebased).
        for (const auto& sec : p.init_sections) {
            const uint64_t addr = sec.addr + img->slide;
            if ((sec.flags & SECTION_TYPE) == S_MOD_INIT_FUNC_POINTERS) {
                for (uint64_t o = 0; o + 8 <= sec.size; o += 8) {
                    uint64_t fn;
                    std::memcpy(&fn, reinterpret_cast<void*>(addr + o), 8);
                    if (fn) img->initializers.push_back(fn);
                }
            } else {
                for (uint64_t o = 0; o + 4 <= sec.size; o += 4) {
                    uint32_t off;
                    std::memcpy(&off, reinterpret_cast<void*>(addr + o), 4);
                    img->initializers.push_back(img->mach_header + off);
                }
            }
        }
        // Thread-local template: from the first thread-local data section to
        // the end of the last; zerofill sections follow the initialized ones.
        uint64_t lo = UINT64_MAX, hi = 0, init_hi = 0;
        for (const auto& sec : p.tlv_sections) {
            const uint32_t type = sec.flags & SECTION_TYPE;
            const uint64_t addr = sec.addr + img->slide;
            if (type == S_THREAD_LOCAL_VARIABLES) {
                img->tlv_descriptors.emplace_back(addr, sec.size);
                continue;
            }
            lo = std::min(lo, addr);
            hi = std::max(hi, addr + sec.size);
            if (type == S_THREAD_LOCAL_REGULAR) init_hi = std::max(init_hi, addr + sec.size);
        }
        if (hi > lo) {
            img->tlv_template = lo;
            img->tlv_size = hi - lo;
            img->tlv_init_size = init_hi > lo ? init_hi - lo : 0;
        }
        for (const auto& sec : p.all_sections) {
            auto fixed = [](const char* s, size_t n) { return std::string(s, strnlen(s, n)); };
            img->sections.push_back({fixed(sec.segname, sizeof(sec.segname)), fixed(sec.sectname, sizeof(sec.sectname)),
                                     sec.addr + img->slide, sec.size});
        }
        for (const auto& dp : p.protects)
            if (::mprotect(reinterpret_cast<void*>(dp.start), dp.size, dp.prot) != 0)
                fatal("mprotect(%#lx) failed: %s", dp.start, std::strerror(errno));
        ::munmap(const_cast<uint8_t*>(p.file.data), p.file.size);
        p.file = {};
    }

    const LoaderOptions& opts_;
    std::vector<std::unique_ptr<Pending>> pending_;
    LoadedImage* main_ = nullptr;
    std::string executable_dir_;
    std::unordered_map<std::string, LoadedImage*> by_name_, by_file_;
    std::vector<std::tuple<LoadedImage*, size_t, bool>> pend_weak_;
};

}  // namespace

Program load_program(const std::string& path, const LoaderOptions& opts) {
    Linker linker(opts);
    return linker.run(path);
}

}  // namespace boxarm::macho
