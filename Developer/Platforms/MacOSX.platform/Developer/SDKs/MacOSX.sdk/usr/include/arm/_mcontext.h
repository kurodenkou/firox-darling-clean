#ifndef _ARM__MCONTEXT_H_
#define _ARM__MCONTEXT_H_
#include <sys/cdefs.h>
#ifndef _STRUCT_MCONTEXT
#if __DARWIN_UNIX03
#define _STRUCT_MCONTEXT struct __darwin_mcontext
_STRUCT_MCONTEXT { char __dummy; };
#else
#define _STRUCT_MCONTEXT struct mcontext
#endif
#endif
#endif
