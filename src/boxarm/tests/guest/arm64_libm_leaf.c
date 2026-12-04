#include <math.h>
#include <stdio.h>

int main(void) {
    volatile double zero = 0.0;
    int exponent = 0;
    double fraction = frexp(8.0, &exponent);
    double cosine = cos(zero);
    int result = (fraction != 0.5 || exponent != 4 ||
                  cosine != 1.0);
    printf("libm leaf: %.2f %d %.2f\n", fraction, exponent, cosine);
    fflush(stdout);
    register int status __asm__("w0") = result;
    register unsigned operation __asm__("x16") = 1;
    __asm__ volatile("svc #0x80" : : "r"(status), "r"(operation) : "memory");
    __builtin_unreachable();
}
