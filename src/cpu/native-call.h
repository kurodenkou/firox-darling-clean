#pragma once

#include <cstdint>

namespace boxarm {

class Cpu;

// Native argument lists for x86_64 SysV: integer class and SSE class.
struct NativeArgs {
    static constexpr int kMaxInt = 16, kMaxFp = 8;
    uint64_t ints[kMaxInt] = {};
    uint64_t fps[kMaxFp] = {};  // raw bits; floats in the low 32
    int nint = 0, nfp = 0;

    void add_int(uint64_t v);
    void add_fp(uint64_t bits);
};

uint64_t call_native_int(void* fn, const NativeArgs& a);
uint64_t call_native_fp(void* fn, const NativeArgs& a);  // returns xmm0 bits

// Invoke a fixed-signature leaf function with scalar and identity-mapped
// pointer arguments. Returns false for an unsupported signature.
bool call_native_leaf(Cpu& cpu, void* fn, const char* sig);

}  // namespace boxarm
