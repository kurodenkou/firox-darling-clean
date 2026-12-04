#pragma once
#include <_boxarm_sdk.h>
#include <sys/socket.h>
__BOXARM_BEGIN
struct addrinfo {
    int ai_flags;
    int ai_family;
    int ai_socktype;
    int ai_protocol;
    socklen_t ai_addrlen;
    char *ai_canonname;
    struct sockaddr *ai_addr;
    struct addrinfo *ai_next;
};
#define AI_NUMERICHOST 0x00000004
#define AI_NUMERICSERV 0x00001000
#define EAI_NONAME 8
int getaddrinfo(const char *, const char *, const struct addrinfo *, struct addrinfo **);
void freeaddrinfo(struct addrinfo *);
const char *gai_strerror(int);
__BOXARM_END
