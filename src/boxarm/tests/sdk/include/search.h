#pragma once
#include <_boxarm_sdk.h>
__BOXARM_BEGIN
typedef enum { preorder, postorder, endorder, leaf } VISIT;
void *tsearch(const void *, void **, int (*)(const void *, const void *));
void *tfind(const void *, void *const *, int (*)(const void *, const void *));
void *tdelete(const void *, void **, int (*)(const void *, const void *));
void twalk(const void *, void (*)(const void *, VISIT, int));
__BOXARM_END
