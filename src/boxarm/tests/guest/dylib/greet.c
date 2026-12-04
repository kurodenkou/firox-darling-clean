// An arm64 dylib loaded by boxARM (slid, rebased, initialized).
#include <stdio.h>

int greet_counter = 10;
const char *greet_word = "dylib";  // a pointer in __DATA: rebased by the slide
static int initialized;

__attribute__((constructor)) static void greet_init(void) {
    greet_counter += 5;
    initialized = 1;
}

int greet_add(int a) { return a + greet_counter; }

void greet(const char *who) { printf("hello %s from the %s (initialized=%d)\n", who, greet_word, initialized); }

static int twice(int x) { return 2 * x; }
int (*greet_fn)(int) = twice;  // a function pointer in __DATA
