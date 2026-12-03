#pragma once
#include <_boxarm_sdk.h>
__BOXARM_BEGIN
/* Darwin's ctype is inline and reads the rune table directly. */
typedef struct {
    char __magic[8];
    char __encoding[32];
    void *__sgetrune;
    void *__sputrune;
    int __invalid_rune;
    unsigned int __runetype[256];
    int __maplower[256];
    int __mapupper[256];
} _RuneLocale;
extern _RuneLocale _DefaultRuneLocale;
int __maskrune(int, unsigned long);
int ___tolower(int);
int ___toupper(int);
#define _CTYPE_A 0x100L
#define _CTYPE_C 0x200L
#define _CTYPE_D 0x400L
#define _CTYPE_G 0x800L
#define _CTYPE_L 0x1000L
#define _CTYPE_P 0x2000L
#define _CTYPE_S 0x4000L
#define _CTYPE_U 0x8000L
#define _CTYPE_X 0x10000L
#define _CTYPE_B 0x20000L
#define _CTYPE_R 0x40000L
static inline int isascii(int c) { return (c & ~0x7f) == 0; }
static inline int __istype(int c, unsigned long f) {
    return isascii(c) ? !!(_DefaultRuneLocale.__runetype[c] & f) : !!__maskrune(c, f);
}
static inline int __isctype(int c, unsigned long f) {
    return (c < 0 || c >= 256) ? 0 : !!(_DefaultRuneLocale.__runetype[c] & f);
}
static inline int __toupper(int c) { return (c < 0 || c >= 256) ? ___toupper(c) : _DefaultRuneLocale.__mapupper[c]; }
static inline int __tolower(int c) { return (c < 0 || c >= 256) ? ___tolower(c) : _DefaultRuneLocale.__maplower[c]; }
static inline int isalnum(int c) { return __istype(c, _CTYPE_A | _CTYPE_D); }
static inline int isalpha(int c) { return __istype(c, _CTYPE_A); }
static inline int isdigit(int c) { return __isctype(c, _CTYPE_D); }
static inline int isspace(int c) { return __istype(c, _CTYPE_S); }
static inline int isupper(int c) { return __istype(c, _CTYPE_U); }
static inline int islower(int c) { return __istype(c, _CTYPE_L); }
static inline int ispunct(int c) { return __istype(c, _CTYPE_P); }
static inline int isxdigit(int c) { return __isctype(c, _CTYPE_X); }
static inline int toupper(int c) { return __toupper(c); }
static inline int tolower(int c) { return __tolower(c); }
__BOXARM_END
