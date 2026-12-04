#include <pthread.h>
#include <stdio.h>

extern int pthread_cancel(pthread_t thread);

static pthread_mutex_t mutex = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t ready = PTHREAD_COND_INITIALIZER;
static pthread_cond_t work = PTHREAD_COND_INITIALIZER;
static int waiting;

static void *worker(void *argument)
{
    (void)argument;
    pthread_mutex_lock(&mutex);
    waiting = 1;
    pthread_cond_signal(&ready);
    for (;;)
        pthread_cond_wait(&work, &mutex);
}

int main(void)
{
    pthread_t thread;
    if (pthread_create(&thread, NULL, worker, NULL))
        return 1;

    pthread_mutex_lock(&mutex);
    while (!waiting)
        pthread_cond_wait(&ready, &mutex);
    pthread_mutex_unlock(&mutex);

    void *result = NULL;
    if (pthread_cancel(thread) || pthread_join(thread, &result))
        return 2;
    if (result != (void *)1)  // Darwin PTHREAD_CANCELED
        return 3;

    puts("canceled blocked thread");
    return 0;
}
