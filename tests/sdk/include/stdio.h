#pragma once
#include <_boxarm_sdk.h>
__BOXARM_BEGIN
/* struct __sFILE as in Darwin's <_stdio.h>: the _unlocked macros below read
 * it directly, exactly as programs built with Apple's SDK do. */
struct __sbuf {
    unsigned char *_base;
    int _size;
};
typedef struct __sFILE {
    unsigned char *_p;
    int _r;
    int _w;
    short _flags;
    short _file;
    struct __sbuf _bf;
    int _lbfsize;
    void *_cookie;
    int (*_close)(void *);
    int (*_read)(void *, char *, int);
    off_t (*_seek)(void *, off_t, int);
    int (*_write)(void *, const char *, int);
    struct __sbuf _ub;
    struct __sFILEX *_extra;
    int _ur;
    unsigned char _ubuf[3];
    unsigned char _nbuf[1];
    struct __sbuf _lb;
    int _blksize;
    off_t _offset;
} FILE;
int __srget(FILE *);
int __swbuf(int, FILE *);
#define __sgetc(p) (--(p)->_r < 0 ? __srget(p) : (int)(*(p)->_p++))
static inline __attribute__((always_inline)) int __sputc(int _c, FILE *_p) {
    if (--_p->_w >= 0 || (_p->_w >= _p->_lbfsize && (char)_c != '\n'))
        return (*_p->_p++ = _c);
    else
        return (__swbuf(_c, _p));
}
#define __SEOF 0x0020
#define __SERR 0x0040
#define getc_unlocked(fp) __sgetc(fp)
#define putc_unlocked(x, fp) __sputc(x, fp)
#define getchar_unlocked() getc_unlocked(stdin)
#define putchar_unlocked(x) putc_unlocked(x, stdout)
#define feof_unlocked(p) (((p)->_flags & __SEOF) != 0)
#define ferror_unlocked(p) (((p)->_flags & __SERR) != 0)
#define fileno_unlocked(p) ((p)->_file)
extern FILE *__stdinp, *__stdoutp, *__stderrp;
#define stdin __stdinp
#define stdout __stdoutp
#define stderr __stderrp
#define EOF (-1)
#define BUFSIZ 1024
#define SEEK_SET 0
#define SEEK_CUR 1
#define SEEK_END 2
#define _IOFBF 0
#define _IOLBF 1
#define _IONBF 2
FILE *fopen(const char *, const char *) __asm("_fopen$DARWIN_EXTSN");
int fpurge(FILE *);
FILE *popen(const char *, const char *);
int pclose(FILE *);
FILE *fdopen(int, const char *);
int fclose(FILE *);
int fflush(FILE *);
size_t fread(void *, size_t, size_t, FILE *);
size_t fwrite(const void *, size_t, size_t, FILE *);
char *fgets(char *, int, FILE *);
int fputs(const char *, FILE *);
int puts(const char *);
int fputc(int, FILE *);
int putc(int, FILE *);
int putchar(int);
int fgetc(FILE *);
int getc(FILE *);
int getchar(void);
int ungetc(int, FILE *);
int fseek(FILE *, long, int);
long ftell(FILE *);
void rewind(FILE *);
int feof(FILE *);
int ferror(FILE *);
int fileno(FILE *);
int setvbuf(FILE *, char *, int, size_t);
ssize_t getline(char **, size_t *, FILE *);
void perror(const char *);
int remove(const char *);
int rename(const char *, const char *);
int printf(const char *, ...);
int fprintf(FILE *, const char *, ...);
int sprintf(char *, const char *, ...);
int snprintf(char *, size_t, const char *, ...);
int asprintf(char **, const char *, ...);
int vprintf(const char *, va_list);
int vfprintf(FILE *, const char *, va_list);
int vsprintf(char *, const char *, va_list);
int vsnprintf(char *, size_t, const char *, va_list);
int scanf(const char *, ...);
int fscanf(FILE *, const char *, ...);
int sscanf(const char *, const char *, ...);
int vsscanf(const char *, const char *, va_list);
#ifdef __BOXARM_FORTIFY
#define sprintf(str, ...) __builtin___sprintf_chk(str, 0, __boxarm_obsz(str), __VA_ARGS__)
#define snprintf(str, len, ...) __builtin___snprintf_chk(str, len, 0, __boxarm_obsz(str), __VA_ARGS__)
#define vsprintf(str, fmt, ap) __builtin___vsprintf_chk(str, 0, __boxarm_obsz(str), fmt, ap)
#define vsnprintf(str, len, fmt, ap) __builtin___vsnprintf_chk(str, len, 0, __boxarm_obsz(str), fmt, ap)
#endif
__BOXARM_END
