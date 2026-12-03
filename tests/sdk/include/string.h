#pragma once
#include <_boxarm_sdk.h>
__BOXARM_BEGIN
size_t strlen(const char *);
size_t strnlen(const char *, size_t);
int strcmp(const char *, const char *);
int strncmp(const char *, const char *, size_t);
char *strcpy(char *, const char *);
char *strncpy(char *, const char *, size_t);
char *strcat(char *, const char *);
char *strncat(char *, const char *, size_t);
char *stpcpy(char *, const char *);
char *strchr(const char *, int);
char *strrchr(const char *, int);
char *strstr(const char *, const char *);
char *strnstr(const char *, const char *, size_t);
char *strdup(const char *);
char *strtok_r(char *, const char *, char **);
char *strsep(char **, const char *);
size_t strspn(const char *, const char *);
size_t strcspn(const char *, const char *);
size_t strlcpy(char *, const char *, size_t);
size_t strlcat(char *, const char *, size_t);
char *strerror(int);
int strerror_r(int, char *, size_t);
void *memcpy(void *, const void *, size_t);
void *memmove(void *, const void *, size_t);
void *memset(void *, int, size_t);
int memcmp(const void *, const void *, size_t);
void *memchr(const void *, int, size_t);
void memset_pattern4(void *, const void *, size_t);
#ifdef __BOXARM_FORTIFY
#define memcpy(d, s, n) __builtin___memcpy_chk(d, s, n, __boxarm_obsz0(d))
#define memmove(d, s, n) __builtin___memmove_chk(d, s, n, __boxarm_obsz0(d))
#define memset(d, c, n) __builtin___memset_chk(d, c, n, __boxarm_obsz0(d))
#define strcpy(d, s) __builtin___strcpy_chk(d, s, __boxarm_obsz(d))
#define stpcpy(d, s) __builtin___stpcpy_chk(d, s, __boxarm_obsz(d))
#define strcat(d, s) __builtin___strcat_chk(d, s, __boxarm_obsz(d))
#define strncpy(d, s, n) __builtin___strncpy_chk(d, s, n, __boxarm_obsz(d))
#define strncat(d, s, n) __builtin___strncat_chk(d, s, n, __boxarm_obsz(d))
#endif
__BOXARM_END
