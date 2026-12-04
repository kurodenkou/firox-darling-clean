#include <stdint.h>
#include <stdio.h>

static volatile uint32_t state[65536];

int main(void) {
    uint32_t checksum = 0;
    for (unsigned pass = 0; pass < 1024; ++pass) {
        for (unsigned i = 0; i < sizeof(state) / sizeof(*state); ++i) {
            uint32_t value = state[i] * 1664525u + i + 1013904223u;
            state[i] = value;
            checksum ^= value + (checksum << 3);
        }
    }
    printf("%08x\n", checksum);
    fflush(stdout);
    // Measure guest execution through the kernel exit path. This also runs
    // on the callback-based Darling baseline with partial signal support.
    register unsigned status __asm__("x0") = 0;
    register unsigned operation __asm__("x16") = 1;
    __asm__ volatile("svc #0x80" : : "r"(status), "r"(operation) : "memory");
    __builtin_unreachable();
}
