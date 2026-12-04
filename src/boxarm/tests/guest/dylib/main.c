#include <stdio.h>

extern int greet_counter;
extern const char *greet_word;
extern int (*greet_fn)(int);
int greet_add(int);
void greet(const char *);

int main(void) {
    greet("main");
    printf("counter=%d add=%d word=%s fn=%d\n", greet_counter, greet_add(1), greet_word, greet_fn(21));
    greet_counter = 100;
    printf("after store: add=%d\n", greet_add(1));
    return 0;
}
