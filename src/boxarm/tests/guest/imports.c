// Linked with -undefined dynamic_lookup (flat namespace, no LC_LOAD_DYLIB):
// the import must still bind to the libSystem thunk by name.
int puts(const char *);
int main(void) {
    puts("flat lookup ok");
    return 0;
}
