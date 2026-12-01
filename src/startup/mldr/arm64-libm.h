#ifndef DARLING_ARM64_LIBM_H
#define DARLING_ARM64_LIBM_H

#define ARM64_LIBM_UNARY(M) \
    M(acosf, float) M(atan, double) M(atanf, float) M(cbrt, double) \
    M(cbrtf, float) M(cos, double) M(cosf, float) M(cosh, double) \
    M(exp, double) M(exp2, double) M(exp2f, float) M(expf, float) \
    M(expm1, double) M(log, double) M(log10f, float) M(log2, double) \
    M(log2f, float) M(logf, float) M(sin, double) M(sinf, float) \
    M(sinh, double) M(tan, double) M(tanf, float) M(tanh, double)

#define ARM64_LIBM_BINARY(M) \
    M(atan2, double) M(atan2f, float) M(fmodf, float) M(hypot, double) \
    M(hypotf, float) M(pow, double) M(powf, float)

#define ARM64_LIBM_SCALE(M) M(ldexp, double) M(ldexpf, float) M(scalbn, double)
#define ARM64_LIBM_SPLIT_EXPONENT(M) M(frexp, double) M(frexpf, float)

enum arm64_libm_operation {
#define ARM64_LIBM_ENUM(name, type) ARM64_LIBM_##name,
    ARM64_LIBM_UNARY(ARM64_LIBM_ENUM)
    ARM64_LIBM_BINARY(ARM64_LIBM_ENUM)
    ARM64_LIBM_SCALE(ARM64_LIBM_ENUM)
    ARM64_LIBM_SPLIT_EXPONENT(ARM64_LIBM_ENUM)
    ARM64_LIBM_modff,
#undef ARM64_LIBM_ENUM
};

#endif
