#include "macho/loader.h"

#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cerrno>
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

class Binder {
public:
    Binder(const SymbolResolver& resolve, const std::vector<std::string>& dylibs, const std::string& path)
        : resolve_(resolve), dylibs_(dylibs), path_(path) {}

    // Returns the address to store (before addend). Unresolved strong symbols
    // are collected and reported together by finish().
    uint64_t resolve(const std::string& symbol, int ordinal, bool weak) {
        BindRequest req{symbol, library_name(ordinal), weak};
        const uint64_t addr = resolve_(req);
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
    std::string library_name(int ordinal) const {
        if (ordinal >= 1 && size_t(ordinal) <= dylibs_.size()) return dylibs_[ordinal - 1];
        switch (ordinal) {
        case 0: return "<self>";
        case -1: return "<main executable>";
        case -2: return "<flat lookup>";
        case -3: return "<weak lookup>";
        default: return "<ordinal " + std::to_string(ordinal) + ">";
        }
    }

    const SymbolResolver& resolve_;
    const std::vector<std::string>& dylibs_;
    std::string path_;
    std::vector<std::string> missing_;
    size_t binds_ = 0;
};

// Applies chained fixups (rebases and binds) in place, for an image loaded at
// its preferred address.
void apply_chained_fixups(const uint8_t* image, uint64_t image_size, const linkedit_data_command& cmd,
                          uint64_t base, Binder& binder, const std::string& path) {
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
                      Binder& binder, const std::string& path) {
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
        std::memcpy(reinterpret_cast<void*>(sc.vmaddr + offset), &value, 8);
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

}  // namespace

LoadedImage load_executable(const std::string& path, const SymbolResolver& resolve) {
    const FileView file = map_file(path);
    const auto [slice_off, slice_size] = select_arm64_slice(file, path);
    const uint8_t* image = file.data + slice_off;

    mach_header_64 mh;
    std::memcpy(&mh, image, sizeof(mh));
    if (mh.magic != MH_MAGIC_64) fatal("%s: bad Mach-O magic in slice", path.c_str());
    if (mh.cputype != CPU_TYPE_ARM64)
        fatal("%s: is %s, not arm64", path.c_str(), cpu_name(mh.cputype));
    if ((static_cast<uint32_t>(mh.cpusubtype) & ~CPU_SUBTYPE_MASK) == CPU_SUBTYPE_ARM64E)
        fatal("%s: arm64e (PAC) binaries are not supported yet", path.c_str());
    if (mh.filetype != MH_EXECUTE) fatal("%s: not an executable (filetype %u)", path.c_str(), mh.filetype);
    if (sizeof(mh) + uint64_t(mh.sizeofcmds) > slice_size) fatal("%s: load commands truncated", path.c_str());

    LoadedImage out;
    out.path = path;

    std::vector<segment_command_64> segs;
    const linkedit_data_command* chained = nullptr;
    linkedit_data_command chained_copy{};
    dyld_info_command dyld_info{};
    bool has_dyld_info = false;
    uint64_t main_off = 0;
    bool have_main = false, have_thread = false;
    uint64_t thread_pc = 0;

    const uint8_t* cp = image + sizeof(mh);
    const uint8_t* cend = cp + mh.sizeofcmds;
    for (uint32_t i = 0; i < mh.ncmds; i++) {
        load_command lc;
        if (cp + sizeof(lc) > cend) fatal("%s: load command %u truncated", path.c_str(), i);
        std::memcpy(&lc, cp, sizeof(lc));
        if (lc.cmdsize < sizeof(lc) || cp + lc.cmdsize > cend) fatal("%s: bad cmdsize in command %u", path.c_str(), i);

        switch (lc.cmd) {
        case LC_SEGMENT_64: {
            segment_command_64 sc;
            std::memcpy(&sc, cp, sizeof(sc));
            segs.push_back(sc);
            break;
        }
        case LC_MAIN: {
            entry_point_command ep;
            std::memcpy(&ep, cp, sizeof(ep));
            main_off = ep.entryoff;
            out.stack_size = ep.stacksize;
            have_main = true;
            break;
        }
        case LC_UNIXTHREAD: {
            uint32_t flavor, count;
            std::memcpy(&flavor, cp + 8, 4);
            std::memcpy(&count, cp + 12, 4);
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
            if (name_off < lc.cmdsize)
                out.dylinker.assign(reinterpret_cast<const char*>(cp + name_off),
                                    strnlen(reinterpret_cast<const char*>(cp + name_off), lc.cmdsize - name_off));
            break;
        }
        case LC_LOAD_DYLIB:
        case LC_LOAD_WEAK_DYLIB:
        case LC_REEXPORT_DYLIB: {
            dylib_command dc;
            std::memcpy(&dc, cp, sizeof(dc));
            if (dc.name_offset < lc.cmdsize)
                out.dylibs.emplace_back(reinterpret_cast<const char*>(cp + dc.name_offset),
                                        strnlen(reinterpret_cast<const char*>(cp + dc.name_offset),
                                                lc.cmdsize - dc.name_offset));
            break;
        }
        case LC_DYLD_CHAINED_FIXUPS:
            std::memcpy(&chained_copy, cp, sizeof(chained_copy));
            chained = &chained_copy;
            break;
        case LC_DYLD_INFO_ONLY:
            if (lc.cmdsize < sizeof(dyld_info)) fatal("%s: short LC_DYLD_INFO_ONLY", path.c_str());
            std::memcpy(&dyld_info, cp, sizeof(dyld_info));
            has_dyld_info = true;
            break;
        default:
            break;
        }
        cp += lc.cmdsize;
    }

    for (const auto& d : out.dylibs) BOXARM_INFO("links %s", d.c_str());

    // Map segments read-write first, so fixups can be applied, then restrict.
    std::vector<DeferredProtect> protects;
    uint64_t text_vmaddr = 0;
    bool have_text = false;
    for (const auto& sc : segs) {
        std::string name(sc.segname, strnlen(sc.segname, sizeof(sc.segname)));
        if (sc.vmsize == 0) continue;
        if (sc.vmaddr == 0 && sc.initprot == 0) {
            BOXARM_DEBUG("segment %s: left unmapped (page zero, %#lx bytes)", name.c_str(), sc.vmsize);
            continue;
        }
        if (sc.fileoff + sc.filesize > slice_size) fatal("%s: segment %s outside file", path.c_str(), name.c_str());
        if (sc.filesize > sc.vmsize) fatal("%s: segment %s filesize > vmsize", path.c_str(), name.c_str());

        const uint64_t start = page_down(sc.vmaddr);
        const uint64_t end = page_up(sc.vmaddr + sc.vmsize);
        void* p = ::mmap(reinterpret_cast<void*>(start), end - start, PROT_READ | PROT_WRITE,
                         MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0);
        if (p == MAP_FAILED || reinterpret_cast<uint64_t>(p) != start)
            fatal("%s: cannot map segment %s at %#lx: %s", path.c_str(), name.c_str(), start,
                  p == MAP_FAILED ? std::strerror(errno) : "kernel chose another address");
        std::memcpy(reinterpret_cast<void*>(sc.vmaddr), image + sc.fileoff, sc.filesize);

        // The guest never executes natively, so host pages never need PROT_EXEC.
        int prot = 0;
        if (sc.initprot & VM_PROT_READ) prot |= PROT_READ;
        if (sc.initprot & VM_PROT_WRITE) prot |= PROT_WRITE;
        if (sc.initprot & VM_PROT_EXECUTE) prot |= PROT_READ;  // instruction fetch reads memory
        protects.push_back({start, end - start, prot});
        out.segments.push_back({name, start, end - start, prot, (sc.initprot & VM_PROT_EXECUTE) != 0});
        BOXARM_INFO("segment %-12s %#014lx-%#014lx %c%c%c", name.c_str(), start, end,
                    (sc.initprot & VM_PROT_READ) ? 'r' : '-', (sc.initprot & VM_PROT_WRITE) ? 'w' : '-',
                    (sc.initprot & VM_PROT_EXECUTE) ? 'x' : '-');

        if (sc.fileoff == 0 && sc.filesize != 0) {
            text_vmaddr = sc.vmaddr;
            have_text = true;
        }
    }
    if (!have_text) fatal("%s: no segment maps the Mach-O header", path.c_str());
    out.mach_header = text_vmaddr;

    Binder binder(resolve, out.dylibs, path);
    if (chained) {
        apply_chained_fixups(image, slice_size, *chained, text_vmaddr, binder, path);
    } else if (has_dyld_info) {
        // Rebases encode unslid addresses and we load at the preferred base, so
        // they need no work. Weak binds only coalesce across images: skipped.
        auto run = [&](uint32_t off, uint32_t size) {
            if (!size) return;
            if (uint64_t(off) + size > slice_size) fatal("%s: bind info out of range", path.c_str());
            run_bind_opcodes(image + off, image + off + size, segs, binder, path);
        };
        run(dyld_info.bind_off, dyld_info.bind_size);
        run(dyld_info.lazy_bind_off, dyld_info.lazy_bind_size);
    }
    binder.finish();
    if (binder.binds()) BOXARM_INFO("bound %zu import reference(s)", binder.binds());

    for (const auto& dp : protects) {
        if (::mprotect(reinterpret_cast<void*>(dp.start), dp.size, dp.prot) != 0)
            fatal("mprotect(%#lx) failed: %s", dp.start, std::strerror(errno));
    }

    if (have_main) {
        out.entry = text_vmaddr + main_off;
        out.entry_is_main = true;
    } else if (have_thread) {
        out.entry = thread_pc;
    } else {
        fatal("%s: no LC_MAIN or LC_UNIXTHREAD", path.c_str());
    }
    BOXARM_INFO("entry %#lx (%s)", out.entry, out.entry_is_main ? "LC_MAIN" : "LC_UNIXTHREAD");

    ::munmap(const_cast<uint8_t*>(file.data), file.size);
    return out;
}

}  // namespace boxarm::macho
