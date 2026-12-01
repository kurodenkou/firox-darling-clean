#include <stdio.h>
#include <dlfcn.h>
#include <execinfo.h>
#include <objc/runtime.h>
extern void objc_exception_throw(id);
static void reportException(id exception)
{
    void *frames[36];
    int count = backtrace(frames, 36);
    for (int i = 1; i < count; ++i) {
        Dl_info info = {0};
        if (dladdr(frames[i], &info))
            fprintf(stderr, "exception-frame %d %s + 0x%lx %s\n", i,
                    info.dli_fname, (unsigned long)frames[i] - (unsigned long)info.dli_fbase,
                    info.dli_sname ? info.dli_sname : "");
    }
    objc_exception_throw(exception);
}
__attribute__((used, section("__DATA,__interpose")))
static const void *interposition[] = {reportException, objc_exception_throw};
