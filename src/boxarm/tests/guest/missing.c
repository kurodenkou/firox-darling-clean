// Imports a function boxARM does not implement. Loading must succeed and the
// program must run until it actually calls it, then stop with a clear error.
int puts(const char *);
int fflush(void *);
int boxarm_no_such_function(void);
int main(void) {
    puts("before the missing call");
    return boxarm_no_such_function();
}
