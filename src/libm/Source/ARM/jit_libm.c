#include <math.h>
#include <stdint.h>

#include "arm64-libm.h"

#define DEFINE_UNARY(name, type) \
    type name(type x) \
    { \
        register type result __asm__("v0") = x; \
        register uintptr_t operation __asm__("x16") = ARM64_LIBM_##name; \
        __asm__ volatile("svc #0x84" : "+w"(result) : "r"(operation) : "cc", "memory"); \
        return result; \
    }

#define DEFINE_BINARY(name, type) \
    type name(type x, type y) \
    { \
        register type result __asm__("v0") = x; \
        register type second __asm__("v1") = y; \
        register uintptr_t operation __asm__("x16") = ARM64_LIBM_##name; \
        __asm__ volatile("svc #0x84" : "+w"(result) : "w"(second), "r"(operation) : "cc", "memory"); \
        return result; \
    }

#define DEFINE_SCALE(name, type) \
    type name(type x, int exponent) \
    { \
        register type result __asm__("v0") = x; \
        register int power __asm__("w0") = exponent; \
        register uintptr_t operation __asm__("x16") = ARM64_LIBM_##name; \
        __asm__ volatile("svc #0x84" : "+w"(result) : "r"(power), "r"(operation) : "cc", "memory"); \
        return result; \
    }

#define DEFINE_SPLIT_EXPONENT(name, type) \
    type name(type x, int *exponent) \
    { \
        register type result __asm__("v0") = x; \
        register int power __asm__("w0"); \
        register uintptr_t operation __asm__("x16") = ARM64_LIBM_##name; \
        __asm__ volatile("svc #0x84" : "+w"(result), "=r"(power) : "r"(operation) : "cc", "memory"); \
        *exponent = power; \
        return result; \
    }

ARM64_LIBM_UNARY(DEFINE_UNARY)
ARM64_LIBM_BINARY(DEFINE_BINARY)
ARM64_LIBM_SCALE(DEFINE_SCALE)
ARM64_LIBM_SPLIT_EXPONENT(DEFINE_SPLIT_EXPONENT)

float modff(float x, float *integer)
{
    register float result __asm__("v0") = x;
    register float whole __asm__("v1");
    register uintptr_t operation __asm__("x16") = ARM64_LIBM_modff;
    __asm__ volatile("svc #0x84" : "+w"(result), "=w"(whole) : "r"(operation) : "cc", "memory");
    *integer = whole;
    return result;
}

long double ldexpl(long double x, int exponent)
{
    return ldexp(x, exponent);
}

double fabs(double x)
{
    return __builtin_fabs(x);
}
