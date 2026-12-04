// Guest threads: create/join, mutexes, condition variables, once, keys with
// destructors, __thread variables, ARMv8.1 atomics and exclusive pairs under
// contention, pthread_exit (also from inside a callback), attributes,
// os_unfair_lock, and the main thread leaving with pthread_exit while
// another thread finishes the process.
#include <errno.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static atomic_int checks, failures;
#define CHECK(cond)                                                         \
    do {                                                                    \
        checks++;                                                           \
        if (!(cond)) {                                                      \
            failures++;                                                     \
            fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
        }                                                                   \
    } while (0)

#define NTHREADS 8
#define ITERS 20000

// --- counters ----------------------------------------------------------------

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static long locked_counter;
static atomic_long lse_counter;    // ldadd
static atomic_long cas_counter;    // cas loop
static long excl_counter;          // ldxr/stxr loop
static unsigned __int128 pair_counter;  // casp

static void excl_add(long *p, long v) {
    long tmp;
    int fail;
    __asm__ volatile("1: ldaxr %0, [%2]\n"
                     "   add %0, %0, %3\n"
                     "   stlxr %w1, %0, [%2]\n"
                     "   cbnz %w1, 1b\n"
                     : "=&r"(tmp), "=&r"(fail)
                     : "r"(p), "r"(v)
                     : "memory");
}

static void pair_add(unsigned __int128 *p) {
    unsigned __int128 old = __atomic_load_n(p, __ATOMIC_RELAXED), nv;
    do {
        nv = old + ((unsigned __int128)1 << 64 | 1);
    } while (!__atomic_compare_exchange_n(p, &old, nv, 1, __ATOMIC_SEQ_CST, __ATOMIC_RELAXED));
}

static void *counter_thread(void *arg) {
    for (int i = 0; i < ITERS; i++) {
        pthread_mutex_lock(&lock);
        locked_counter++;
        pthread_mutex_unlock(&lock);
        atomic_fetch_add(&lse_counter, 1);
        long old = atomic_load(&cas_counter);
        while (!atomic_compare_exchange_weak(&cas_counter, &old, old + 1)) {
        }
        excl_add(&excl_counter, 1);
        if ((i & 15) == 0) pair_add(&pair_counter);
    }
    return (void *)((long)arg * 2);
}

static void test_counters(void) {
    pthread_t t[NTHREADS];
    for (long i = 0; i < NTHREADS; i++) CHECK(pthread_create(&t[i], NULL, counter_thread, (void *)i) == 0);
    for (long i = 0; i < NTHREADS; i++) {
        void *r = NULL;
        CHECK(pthread_join(t[i], &r) == 0);
        CHECK((long)r == i * 2);
    }
    const long want = (long)NTHREADS * ITERS;
    CHECK(locked_counter == want);
    CHECK(atomic_load(&lse_counter) == want);
    CHECK(atomic_load(&cas_counter) == want);
    CHECK(excl_counter == want);
    const unsigned long pairs = (unsigned long)NTHREADS * (ITERS / 16);
    CHECK((unsigned long)pair_counter == pairs && (unsigned long)(pair_counter >> 64) == pairs);
    if (locked_counter != want || atomic_load(&lse_counter) != want || excl_counter != want)
        fprintf(stderr, "counters: %ld %ld %ld %ld (want %ld)\n", locked_counter, (long)lse_counter,
                (long)cas_counter, excl_counter, want);
    puts("create/join/atomics ok");
}

// --- condition variables: a bounded queue ------------------------------------------

#define QCAP 4
static pthread_mutex_t qlock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t not_empty = PTHREAD_COND_INITIALIZER, not_full = PTHREAD_COND_INITIALIZER;
static int queue[QCAP], qhead, qcount;

static void *producer(void *arg) {
    (void)arg;
    for (int i = 1; i <= 1000; i++) {
        pthread_mutex_lock(&qlock);
        while (qcount == QCAP) pthread_cond_wait(&not_full, &qlock);
        queue[(qhead + qcount++) % QCAP] = i;
        pthread_cond_signal(&not_empty);
        pthread_mutex_unlock(&qlock);
    }
    return NULL;
}

static void *consumer(void *arg) {
    long sum = 0;
    for (int i = 0; i < 500; i++) {
        pthread_mutex_lock(&qlock);
        while (qcount == 0) pthread_cond_wait(&not_empty, &qlock);
        sum += queue[qhead];
        qhead = (qhead + 1) % QCAP;
        qcount--;
        pthread_cond_signal(&not_full);
        pthread_mutex_unlock(&qlock);
    }
    *(long *)arg = sum;
    return NULL;
}

static void test_cond(void) {
    pthread_t p, c1, c2;
    long s1 = 0, s2 = 0;
    pthread_create(&c1, NULL, consumer, &s1);
    pthread_create(&c2, NULL, consumer, &s2);
    pthread_create(&p, NULL, producer, NULL);
    pthread_join(p, NULL);
    pthread_join(c1, NULL);
    pthread_join(c2, NULL);
    CHECK(s1 + s2 == 1000 * 1001 / 2);

    pthread_cond_t cv;
    pthread_mutex_t m;
    CHECK(pthread_cond_init(&cv, NULL) == 0);
    CHECK(pthread_mutex_init(&m, NULL) == 0);
    pthread_mutex_lock(&m);
    struct timespec rel = {0, 20 * 1000 * 1000};
    CHECK(pthread_cond_timedwait_relative_np(&cv, &m, &rel) == ETIMEDOUT);
    struct timespec abs = {time(NULL) - 1, 0};
    CHECK(pthread_cond_timedwait(&cv, &m, &abs) == ETIMEDOUT);
    pthread_mutex_unlock(&m);
    CHECK(pthread_cond_destroy(&cv) == 0);
    CHECK(pthread_mutex_destroy(&m) == 0);
    puts("cond ok");
}

// --- once, recursive and errorcheck mutexes -------------------------------------------

static pthread_once_t once = PTHREAD_ONCE_INIT;
static atomic_int once_runs;
static void once_init(void) {
    usleep(20000);  // let the others pile up behind it
    atomic_fetch_add(&once_runs, 1);
}
static void *once_thread(void *arg) {
    (void)arg;
    pthread_once(&once, once_init);
    return (void *)(long)atomic_load(&once_runs);
}

static void test_once_mutex(void) {
    pthread_t t[NTHREADS];
    for (int i = 0; i < NTHREADS; i++) pthread_create(&t[i], NULL, once_thread, NULL);
    for (int i = 0; i < NTHREADS; i++) {
        void *r;
        pthread_join(t[i], &r);
        CHECK((long)r == 1);  // nobody returned before the initializer finished
    }
    CHECK(atomic_load(&once_runs) == 1);

    pthread_mutex_t rm = PTHREAD_RECURSIVE_MUTEX_INITIALIZER;
    CHECK(pthread_mutex_lock(&rm) == 0);
    CHECK(pthread_mutex_lock(&rm) == 0);
    CHECK(pthread_mutex_unlock(&rm) == 0);
    CHECK(pthread_mutex_unlock(&rm) == 0);

    pthread_mutexattr_t a;
    pthread_mutex_t em;
    pthread_mutexattr_init(&a);
    pthread_mutexattr_settype(&a, PTHREAD_MUTEX_ERRORCHECK);
    pthread_mutex_init(&em, &a);
    CHECK(pthread_mutex_lock(&em) == 0);
    CHECK(pthread_mutex_lock(&em) == EDEADLK);
    CHECK(pthread_mutex_trylock(&em) == EBUSY);
    CHECK(pthread_mutex_unlock(&em) == 0);
    puts("once/mutex types ok");
}

// --- keys and thread-local variables -------------------------------------------------

static pthread_key_t key;
static atomic_int dtor_calls;
static atomic_long dtor_sum;
static void key_dtor(void *v) {
    atomic_fetch_add(&dtor_calls, 1);
    atomic_fetch_add(&dtor_sum, (long)v);
}

static __thread int tls_value = 42;
static __thread char tls_buf[64];   // zero-filled
static _Thread_local long tls_big[256];

static void *tls_thread(void *arg) {
    long id = (long)arg;
    int ok = tls_value == 42 && tls_buf[0] == 0 && tls_big[255] == 0;
    tls_value = (int)id * 100;
    snprintf(tls_buf, sizeof tls_buf, "thread %ld", id);
    tls_big[255] = id;
    pthread_setspecific(key, (void *)(id + 1));
    usleep(5000);  // overlap with the others
    ok = ok && tls_value == (int)id * 100 && tls_big[255] == id && pthread_getspecific(key) == (void *)(id + 1);
    char want[64];
    snprintf(want, sizeof want, "thread %ld", id);
    ok = ok && strcmp(tls_buf, want) == 0;
    return (void *)(long)ok;
}

static void test_tls_keys(void) {
    CHECK(pthread_key_create(&key, key_dtor) == 0);
    pthread_t t[NTHREADS];
    for (long i = 0; i < NTHREADS; i++) pthread_create(&t[i], NULL, tls_thread, (void *)i);
    for (int i = 0; i < NTHREADS; i++) {
        void *r;
        pthread_join(t[i], &r);
        CHECK(r == (void *)1);
    }
    CHECK(tls_value == 42);  // the main thread's copy is untouched
    CHECK(atomic_load(&dtor_calls) == NTHREADS);
    CHECK(atomic_load(&dtor_sum) == NTHREADS * (NTHREADS + 1) / 2);
    CHECK(pthread_getspecific(key) == NULL);
    puts("tls/keys ok");
}

// --- pthread_exit, detach ---------------------------------------------------------------

static int exit_cmp(const void *a, const void *b) {
    (void)a;
    (void)b;
    pthread_exit((void *)7);  // leaves through qsort, a native frame
}

static void *exit_from_callback(void *arg) {
    (void)arg;
    int v[4] = {4, 3, 2, 1};
    qsort(v, 4, sizeof v[0], exit_cmp);
    return (void *)1;  // not reached
}

static void deep(int n) {
    if (n == 0) pthread_exit((void *)99);
    deep(n - 1);
}
static void *exit_deep(void *arg) {
    (void)arg;
    deep(10);
    return NULL;
}

static atomic_int detached_done;
static void *detached(void *arg) {
    (void)arg;
    atomic_store(&detached_done, 1);
    return NULL;
}

static void test_exit_detach(void) {
    pthread_t t;
    void *r = NULL;
    pthread_create(&t, NULL, exit_deep, NULL);
    pthread_join(t, &r);
    CHECK(r == (void *)99);
    pthread_create(&t, NULL, exit_from_callback, NULL);
    pthread_join(t, &r);
    CHECK(r == (void *)7);

    pthread_attr_t a;
    pthread_attr_init(&a);
    pthread_attr_setdetachstate(&a, PTHREAD_CREATE_DETACHED);
    CHECK(pthread_create(&t, &a, detached, NULL) == 0);
    pthread_attr_destroy(&a);
    for (int i = 0; i < 1000 && !atomic_load(&detached_done); i++) usleep(1000);
    CHECK(atomic_load(&detached_done) == 1);

    pthread_create(&t, NULL, detached, NULL);
    CHECK(pthread_detach(t) == 0);
    puts("exit/detach ok");
}

// --- attributes, identity ------------------------------------------------------------------

static char own_stack[256 * 1024] __attribute__((aligned(16384)));

static void *ident_thread(void *arg) {
    pthread_setname_np("worker");
    char name[32] = "";
    pthread_getname_np(pthread_self(), name, sizeof name);
    unsigned long long tid = 0;
    pthread_threadid_np(NULL, &tid);
    int local;
    const char *sp = (const char *)&local;
    int on_own = sp > own_stack && sp < own_stack + sizeof own_stack;
    int ok = strcmp(name, "worker") == 0 && tid != 0 && !pthread_main_np() &&
             pthread_equal(pthread_self(), *(pthread_t *)arg) && on_own == (arg == (void *)&own_stack[0] ? 0 : on_own);
    return (void *)(long)(ok | on_own << 1);
}

static void test_attrs(void) {
    CHECK(pthread_main_np() == 1);
    CHECK(pthread_equal(pthread_self(), pthread_self()));
    pthread_attr_t a;
    size_t ss = 0;
    pthread_attr_init(&a);
    pthread_attr_getstacksize(&a, &ss);
    CHECK(ss == 512 * 1024);
    CHECK(pthread_attr_setstacksize(&a, 1 << 20) == 0);
    pthread_t t;
    static pthread_t shared;
    pthread_create(&shared, &a, ident_thread, &shared);
    void *r;
    pthread_join(shared, &r);
    CHECK(((long)r & 1) == 1);
    CHECK(pthread_attr_setstack(&a, own_stack, sizeof own_stack) == 0);
    pthread_create(&shared, &a, ident_thread, &shared);
    pthread_join(shared, &r);
    CHECK((long)r == 3);  // ran on own_stack
    pthread_attr_destroy(&a);
    (void)t;
    CHECK(pthread_get_stacksize_np(pthread_self()) > 0);
    puts("attr/identity ok");
}

// --- os_unfair_lock ---------------------------------------------------------------------------

typedef struct { unsigned _os_unfair_lock_opaque; } os_unfair_lock;
void os_unfair_lock_lock(os_unfair_lock *);
void os_unfair_lock_unlock(os_unfair_lock *);
static os_unfair_lock ulock;
static long ulock_counter;
static void *ulock_thread(void *arg) {
    (void)arg;
    for (int i = 0; i < ITERS; i++) {
        os_unfair_lock_lock(&ulock);
        ulock_counter++;
        os_unfair_lock_unlock(&ulock);
    }
    return NULL;
}
static void test_unfair(void) {
    pthread_t t[4];
    for (int i = 0; i < 4; i++) pthread_create(&t[i], NULL, ulock_thread, NULL);
    for (int i = 0; i < 4; i++) pthread_join(t[i], NULL);
    CHECK(ulock_counter == 4L * ITERS);
    puts("os_unfair_lock ok");
}

// --- the main thread leaves first ----------------------------------------------------------------

static void *last_thread(void *arg) {
    pthread_join((pthread_t)arg, NULL);  // not allowed for the main thread
    usleep(20000);
    printf("%d checks, %d failed\n", atomic_load(&checks), atomic_load(&failures));
    fflush(stdout);
    if (atomic_load(&failures)) exit(1);
    return NULL;  // last thread out: the process exits 0
}

int main(void) {
    setvbuf(stdout, NULL, _IONBF, 0);
    test_counters();
    test_cond();
    test_once_mutex();
    test_tls_keys();
    test_exit_detach();
    test_attrs();
    test_unfair();
    pthread_t t;
    pthread_create(&t, NULL, last_thread, pthread_self());
    pthread_exit(NULL);
}
