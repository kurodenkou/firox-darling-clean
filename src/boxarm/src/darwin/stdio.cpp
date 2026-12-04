#include "darwin/stdio.h"

#include <cstring>
#include <mutex>
#include <unordered_map>

#include "log.h"

namespace boxarm::darwin {

namespace {

constexpr uint64_t kFacadeMagic = 0x626f7841524d4649ull;  // "IFMRAxob"

std::mutex g_mu;
std::unordered_map<FILE*, DarwinFile*> g_by_host;
DarwinFile g_std[3];
bool g_std_ready = false;

void init(DarwinFile* f, FILE* host) {
    std::memset(f, 0, sizeof(*f));
    f->cookie = host;
    f->extra = kFacadeMagic;
    f->file = static_cast<int16_t>(::fileno(host));
}

void ensure_std() {
    if (g_std_ready) return;
    g_std_ready = true;
    FILE* hosts[3] = {stdin, stdout, stderr};
    for (int i = 0; i < 3; i++) {
        init(&g_std[i], hosts[i]);
        g_by_host[hosts[i]] = &g_std[i];
    }
}

DarwinFile* facade(uint64_t guest) {
    auto* f = reinterpret_cast<DarwinFile*>(guest);
    return f && f->extra == kFacadeMagic ? f : nullptr;
}

}  // namespace

DarwinFile* std_files() {
    std::lock_guard<std::mutex> lk(g_mu);
    ensure_std();
    return g_std;
}

FILE* host_file(uint64_t guest) {
    if (!guest) return nullptr;
    if (DarwinFile* f = facade(guest)) return f->cookie;
    fatal("guest passed %#lx as a FILE*, which is not one boxARM handed out", guest);
}

uint64_t guest_file(FILE* host) {
    if (!host) return 0;
    std::lock_guard<std::mutex> lk(g_mu);
    ensure_std();
    auto& slot = g_by_host[host];
    if (!slot) {
        slot = new DarwinFile;
        init(slot, host);
    }
    return reinterpret_cast<uint64_t>(slot);
}

void forget_file(uint64_t guest) {
    DarwinFile* f = facade(guest);
    if (!f) return;
    std::lock_guard<std::mutex> lk(g_mu);
    g_by_host.erase(f->cookie);
    if (f >= g_std && f < g_std + 3) {
        f->cookie = nullptr;
        return;
    }
    f->extra = 0;
    delete f;
}

void sync_file(uint64_t guest) {
    DarwinFile* f = facade(guest);
    if (!f || !f->cookie) return;
    f->r = 0;
    f->w = 0;
    f->lbfsize = 0;
    f->p = f->nbuf;  // harmless target should anything write through _p
    int16_t fl = static_cast<int16_t>(f->flags & ~(kSEof | kSErr));
    if (::feof(f->cookie)) fl |= kSEof;
    if (::ferror(f->cookie)) fl |= kSErr;
    f->flags = fl;
    f->file = static_cast<int16_t>(::fileno(f->cookie));
}

}  // namespace boxarm::darwin
