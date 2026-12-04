// The smallest real libSystem program: printf with mixed integer and
// floating-point arguments, puts, and returning from main.
#include <stdio.h>

int main(int argc, char **argv) {
    printf("Hello from %s! %d + %d = %d, pi ~ %.5f, e ~ %g\n", "arm64", 2, 3, 2 + 3, 3.14159265, 2.718281828);
    puts("puts works too");
    return argc - 1;
}
