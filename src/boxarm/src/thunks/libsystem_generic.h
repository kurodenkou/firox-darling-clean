#pragma once

#ifdef __cplusplus
extern "C" {
#endif

struct boxarm_generic_thunk {
    const char* name;  /* C name */
    const char* sig;   /* see thunks.h */
    void* native;
};

extern const struct boxarm_generic_thunk boxarm_generic_thunks[];
extern const unsigned long boxarm_generic_thunks_count;

#ifdef __cplusplus
}
#endif
