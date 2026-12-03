// Calls into libSystem, so the image has binds. Milestone 1 must refuse it
// with a clear message instead of jumping through an unbound stub.
int puts(const char*);
int main(void) { return puts("should not run"); }
