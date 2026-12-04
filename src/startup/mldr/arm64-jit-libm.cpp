/*
 This file is part of Darling.
 Copyright (C) 2026 Darling Developers
 Licensed under GPLv3.
*/

#include "arm64-jit-internal.h"
#include "arm64-libm.h"
#include "cpu/native-call.h"
#include "thunks/libsystem_generic.h"

void Arm64JitCallbacks::handle_libm_call(bool generated) {
    fenv_t host_env;
    feholdexcept(&host_env);
    const int saved_errno = errno;
    constexpr int rounding_modes[] = {FE_TONEAREST, FE_UPWARD, FE_DOWNWARD, FE_TOWARDZERO};
    fesetround(rounding_modes[(jit_ptr->fpcr() >> 22) & 3]);
    const auto operation = jit_ptr->reg(16);
    if (generated) {
        if (operation >= boxarm_generic_thunks_count) {
            fprintf(stderr, "arm64 JIT: unknown generated libm operation %llu\n",
                    static_cast<unsigned long long>(operation));
            _exit(1);
        }
        const auto& thunk = boxarm_generic_thunks[operation];
        if (!boxarm::call_native_leaf(*jit_ptr, thunk.native, thunk.sig)) {
            fprintf(stderr, "arm64 JIT: invalid signature for %s\n", thunk.name);
            _exit(1);
        }
    } else {
        switch (jit_ptr->reg(16)) {
#define LIBM_UNARY(name, type) \
        case ARM64_LIBM_##name: \
            write_float_register(0, ::name(read_float_register<type>(0))); \
            break;
        ARM64_LIBM_UNARY(LIBM_UNARY)
#undef LIBM_UNARY
#define LIBM_BINARY(name, type) \
        case ARM64_LIBM_##name: \
            write_float_register(0, ::name(read_float_register<type>(0), read_float_register<type>(1))); \
            break;
        ARM64_LIBM_BINARY(LIBM_BINARY)
#undef LIBM_BINARY
#define LIBM_SCALE(name, type) \
        case ARM64_LIBM_##name: \
            write_float_register(0, ::name(read_float_register<type>(0), static_cast<int32_t>(jit_ptr->reg(0)))); \
            break;
        ARM64_LIBM_SCALE(LIBM_SCALE)
#undef LIBM_SCALE
#define LIBM_SPLIT_EXPONENT(name, type) \
        case ARM64_LIBM_##name: { \
            int exponent; \
            write_float_register(0, ::name(read_float_register<type>(0), &exponent)); \
            jit_ptr->set_reg(0, static_cast<uint32_t>(exponent)); \
            break; \
        }
        ARM64_LIBM_SPLIT_EXPONENT(LIBM_SPLIT_EXPONENT)
#undef LIBM_SPLIT_EXPONENT
        case ARM64_LIBM_modff: {
            float integral;
            write_float_register(0, ::modff(read_float_register<float>(0), &integral));
            write_float_register(1, integral);
            break;
        }
        default:
            fprintf(stderr, "arm64 JIT: unknown libm operation %llu\n",
                    static_cast<unsigned long long>(jit_ptr->reg(16)));
            _exit(1);
        }
    }
    const auto exceptions = fetestexcept(FE_ALL_EXCEPT);
    uint32_t fpsr = jit_ptr->fpsr();
    if (exceptions & FE_INVALID) fpsr |= 0x01;
    if (exceptions & FE_DIVBYZERO) fpsr |= 0x02;
    if (exceptions & FE_OVERFLOW) fpsr |= 0x04;
    if (exceptions & FE_UNDERFLOW) fpsr |= 0x08;
    if (exceptions & FE_INEXACT) fpsr |= 0x10;
    jit_ptr->set_fpsr(fpsr);
    fesetenv(&host_env);
    errno = saved_errno;
}
