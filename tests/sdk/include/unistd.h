#pragma once
#include <_boxarm_sdk.h>
__BOXARM_BEGIN
#define STDIN_FILENO 0
#define STDOUT_FILENO 1
#define STDERR_FILENO 2
#define F_OK 0
#define X_OK 1
#define W_OK 2
#define R_OK 4
#define _SC_PAGESIZE 29
#define _SC_NPROCESSORS_ONLN 58
ssize_t read(int, void *, size_t);
ssize_t write(int, const void *, size_t);
int close(int);
off_t lseek(int, off_t, int);
int unlink(const char *);
int rmdir(const char *);
int access(const char *, int);
char *getcwd(char *, size_t);
int chdir(const char *);
pid_t getpid(void);
int isatty(int);
int dup(int);
int dup2(int, int);
int pipe(int[2]);
unsigned int sleep(unsigned int);
int usleep(useconds_t);
long sysconf(int);
int gethostname(char *, size_t);
extern char *optarg;
extern int optind, opterr, optopt, optreset;
int getopt(int, char *const[], const char *);
#define _CS_PATH 1
#define _PC_NAME_MAX 4
#define _PC_PATH_MAX 5
pid_t fork(void);
int execv(const char *, char *const[]);
int execve(const char *, char *const[], char *const[]);
__attribute__((noreturn)) void _exit(int);
int pause(void);
uid_t getuid(void);
pid_t getppid(void);
size_t confstr(int, char *, size_t);
long pathconf(const char *, int);
unsigned int alarm(unsigned int);
__BOXARM_END
