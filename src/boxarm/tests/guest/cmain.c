// Exercises the LC_MAIN calling convention (argc/argv/envp in x0-x2, return
// from main -> exit), the stack, recursion, and pointer data that needs
// chained-fixup rebasing.
#include "darwin.h"

static int fib(int n) { return n < 2 ? n : fib(n - 1) + fib(n - 2); }

static int cmp_asc(int a, int b) { return a - b; }
static int cmp_desc(int a, int b) { return b - a; }

// Function pointers and string pointers in __DATA: both need rebases. They
// are mutable globals so the compiler cannot fold them away.
int (*comparators[])(int, int) = {cmp_desc, cmp_asc};
const char* labels[] = {"descending", "sorted"};

static void sort(int* v, int n, int (*cmp)(int, int)) {
    for (int i = 1; i < n; i++)
        for (int j = i; j > 0 && cmp(v[j - 1], v[j]) > 0; j--) {
            int t = v[j];
            v[j] = v[j - 1];
            v[j - 1] = t;
        }
}

int main(int argc, char** argv, char** envp) {
    put("argc=");
    put_long(argc);
    put("\n");
    for (int i = 0; i < argc; i++) {
        put("argv[");
        put_long(i);
        put("]=");
        put(argv[i]);
        put("\n");
    }

    put("fib(20)=");
    put_long(fib(20));
    put("\n");

    int v[] = {13, 2, 21, 1, 8, 5, 3};
    const int which = argc > 1 ? 1 : 0;
    sort(v, 7, comparators[which]);
    put(labels[which]);
    put(":");
    for (int i = 0; i < 7; i++) {
        put(" ");
        put_long(v[i]);
    }
    put("\n");

    for (char** e = envp; *e; e++)
        if (str_eq_prefix(*e, "BOXARM_TEST=")) {
            put("env ");
            put(*e);
            put("\n");
        }

    return 42;
}
