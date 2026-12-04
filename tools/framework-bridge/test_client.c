/* GPL-3.0-or-later: portable transport regression, no Darling required. */
#include "client.h"
#include <assert.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <signal.h>
#include <stdlib.h>
static void send_reply(int fd, uint32_t status, uint64_t value) {
    struct fb_reply r = {FB_MAGIC,status,value};
    assert(!fb_transfer(fd,&r,sizeof r,1));
}
static struct fb_request receive(int fd) {
    struct fb_request q;
    assert(!fb_transfer(fd,&q,sizeof q,0));
    assert(q.magic == FB_MAGIC && !q.length);
    return q;
}
static int callback(struct fb_client *c,uint64_t arg,uint64_t *out,void *ctx) {
    (void)ctx;
    struct fb_reply r;
    assert(arg == 9);
    assert(!fb_call(c,FB_LENGTH,1,NULL,0,&r));
    assert(r.status == FB_OK && r.value == 9);
    *out = 26;
    return 0;
}
int main(void) {
    int fd[2], status;
    signal(SIGPIPE,SIG_IGN);
    assert(!socketpair(AF_UNIX,SOCK_STREAM,0,fd));
    pid_t pid=fork();
    assert(pid>=0);
    if (!pid) {
        close(fd[0]);
        assert(receive(fd[1]).operation == FB_INVOKE_CALLBACK);
        send_reply(fd[1],FB_CALLBACK_EVENT,9);
        assert(receive(fd[1]).operation == FB_LENGTH);
        send_reply(fd[1],FB_OK,9);
        struct fb_request q=receive(fd[1]);
        assert(q.operation == FB_CALLBACK_RETURN && q.handle == 26 && !q.reserved);
        send_reply(fd[1],FB_OK,26);
        assert(receive(fd[1]).operation == FB_INVOKE_CALLBACK);
        send_reply(fd[1],FB_CALLBACK_EVENT,9);
        q=receive(fd[1]);
        assert(q.operation == FB_CALLBACK_RETURN && q.reserved == 1);
        send_reply(fd[1],FB_BAD_CALLBACK,0);
        close(fd[1]); _exit(0);
    }
    close(fd[1]);
    struct fb_client c={.input=fd[0],.output=fd[0],.callback=callback};
    struct fb_reply r;
    assert(!fb_call(&c,FB_INVOKE_CALLBACK,1,NULL,0,&r));
    assert(r.status==FB_OK && r.value==26 && !c.depth);
    c.callback=NULL;
    assert(!fb_call(&c,FB_INVOKE_CALLBACK,1,NULL,0,&r));
    assert(r.status==FB_BAD_CALLBACK && !c.depth);
    assert(waitpid(pid,&status,0)==pid && WIFEXITED(status) && !WEXITSTATUS(status));
    assert(fb_call(&c,FB_LENGTH,1,NULL,0,&r)==-1 && c.failed && !c.depth);
    close(fd[0]);
    return 0;
}
