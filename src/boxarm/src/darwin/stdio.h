// Darwin FILE facades.
//
// Darwin's <stdio.h> inlines getc_unlocked/putc_unlocked (and so bash's and
// readline's hot paths), reading _p/_r/_w/_lbfsize straight out of the FILE.
// The guest therefore never sees a glibc FILE*: it gets a Darwin-layout
// struct __sFILE whose read and write counts are kept at zero, so every
// inline access falls through to __srget/__swbuf, which forward to the host
// FILE* kept in _cookie. _flags (EOF/error) and _file are refreshed after
// each call, for feof_unlocked() & co.
#pragma once

#include <cstddef>
#include <cstdint>
#include <cstdio>

namespace boxarm::darwin {

struct Sbuf {
    uint8_t* base;
    int32_t size;
};

struct DarwinFile {  // struct __sFILE, 152 bytes
    uint8_t* p;
    int32_t r;
    int32_t w;
    int16_t flags;
    int16_t file;
    Sbuf bf;
    int32_t lbfsize;
    FILE* cookie;  // the host FILE
    uint64_t close, read, seek, write;
    Sbuf ub;
    uint64_t extra;  // kFacadeMagic
    int32_t ur;
    uint8_t ubuf[3];
    uint8_t nbuf[1];
    Sbuf lb;
    int32_t blksize;
    int64_t offset;
};
static_assert(sizeof(DarwinFile) == 152, "struct __sFILE layout");
static_assert(offsetof(DarwinFile, lbfsize) == 40 && offsetof(DarwinFile, cookie) == 48, "struct __sFILE layout");
static_assert(offsetof(DarwinFile, extra) == 104 && offsetof(DarwinFile, offset) == 144, "struct __sFILE layout");

constexpr int16_t kSEof = 0x20, kSErr = 0x40;

// Guest FILE* -> host FILE* (nullptr stays nullptr).
FILE* host_file(uint64_t guest);
// Host FILE* -> guest FILE*, creating a facade the first time.
uint64_t guest_file(FILE* host);
// The facade's host stream was closed: release it.
void forget_file(uint64_t guest);
// Refresh _flags/_file and zero the counts after an operation.
void sync_file(uint64_t guest);

// The three standard streams, laid out as Darwin's __sF[3].
DarwinFile* std_files();

}  // namespace boxarm::darwin
