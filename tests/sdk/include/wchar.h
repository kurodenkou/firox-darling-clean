#pragma once
#include <_boxarm_sdk.h>
__BOXARM_BEGIN
typedef union {
    char __mbstate8[128];
    long long _mbstateL;
} mbstate_t;
size_t wcslen(const wchar_t *);
int wcscmp(const wchar_t *, const wchar_t *);
wchar_t *wcschr(const wchar_t *, wchar_t);
wchar_t *wmemset(wchar_t *, wchar_t, size_t);
size_t mbrtowc(wchar_t *, const char *, size_t, mbstate_t *);
size_t wcrtomb(char *, wchar_t, mbstate_t *);
int wcwidth(wchar_t);
int swprintf(wchar_t *, size_t, const wchar_t *, ...);
__BOXARM_END
