// Grand Central Dispatch with real blocks: global/serial/concurrent queues,
// barriers, sync with __block results, groups and notify, apply, once,
// semaphores (with timeouts), dispatch_after, target queues, queue-specific
// data, timer/data/read/proc/signal sources, _f variants, block copies with
// captured blocks, and finally dispatch_main() serving the main queue.
#include <Block.h>
#include <dispatch/dispatch.h>
#include <signal.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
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

static dispatch_time_t in_ms(long ms) { return dispatch_time(DISPATCH_TIME_NOW, ms * (long)NSEC_PER_MSEC); }

static void test_queues(void) {
    dispatch_queue_t global = dispatch_get_global_queue(QOS_CLASS_DEFAULT, 0);
    dispatch_group_t g = dispatch_group_create();
    __block atomic_int hits = 0;
    for (int i = 0; i < 1000; i++)
        dispatch_group_async(g, global, ^{ atomic_fetch_add(&hits, 1); });
    CHECK(dispatch_group_wait(g, DISPATCH_TIME_FOREVER) == 0);
    CHECK(atomic_load(&hits) == 1000);

    // Serial: FIFO, one at a time.
    dispatch_queue_t serial = dispatch_queue_create("test.serial", DISPATCH_QUEUE_SERIAL);
    int *order = calloc(500, sizeof(int));
    __block int n = 0;
    __block atomic_int inside = 0, overlap = 0;
    for (int i = 0; i < 500; i++)
        dispatch_async(serial, ^{
            if (atomic_fetch_add(&inside, 1) != 0) atomic_fetch_add(&overlap, 1);
            order[n++] = i;
            atomic_fetch_sub(&inside, 1);
        });
    __block int seen = -1;
    dispatch_sync(serial, ^{ seen = n; });
    CHECK(seen == 500);
    int in_order = 1;
    for (int i = 0; i < 500; i++) in_order &= order[i] == i;
    CHECK(in_order);
    CHECK(atomic_load(&overlap) == 0);
    free(order);
    CHECK(strcmp(dispatch_queue_get_label(serial), "test.serial") == 0);

    // Concurrent with barriers: writers never overlap anything.
    dispatch_queue_t conc = dispatch_queue_create("test.concurrent", DISPATCH_QUEUE_CONCURRENT);
    __block atomic_int readers = 0, max_readers = 0, bad = 0;
    __block int value = 0;
    for (int i = 0; i < 200; i++) {
        if (i % 20 == 0) {
            dispatch_barrier_async(conc, ^{
                if (atomic_load(&readers) != 0) atomic_fetch_add(&bad, 1);
                value++;
            });
        } else {
            dispatch_async(conc, ^{
                int r = atomic_fetch_add(&readers, 1) + 1;
                int m = atomic_load(&max_readers);
                while (r > m && !atomic_compare_exchange_weak(&max_readers, &m, r)) {
                }
                usleep(200);
                atomic_fetch_sub(&readers, 1);
            });
        }
    }
    dispatch_barrier_sync(conc, ^{});
    CHECK(value == 10);
    CHECK(atomic_load(&bad) == 0);
    CHECK(atomic_load(&max_readers) > 1);  // readers did run in parallel
    puts("queues ok");
}

static void add_one(void *ctx) { atomic_fetch_add((atomic_int *)ctx, 1); }
static void apply_square(void *ctx, size_t i) { atomic_fetch_add((atomic_long *)ctx, (long)(i * i)); }
static void once_init(void *ctx) { atomic_fetch_add((atomic_int *)ctx, 1); }

static void test_apply_once_f(void) {
    __block atomic_long sum = 0;
    dispatch_apply(1000, DISPATCH_APPLY_AUTO, ^(size_t i) { atomic_fetch_add(&sum, (long)i); });
    CHECK(atomic_load(&sum) == 999L * 1000 / 2);

    static atomic_long squares;
    dispatch_apply_f(100, dispatch_get_global_queue(0, 0), &squares, apply_square);
    CHECK(atomic_load(&squares) == 328350);

    static dispatch_once_t once;
    static atomic_int once_runs;
    dispatch_apply(64, DISPATCH_APPLY_AUTO, ^(size_t i) {
        (void)i;
        dispatch_once_f(&once, &once_runs, once_init);
    });
    CHECK(atomic_load(&once_runs) == 1);
    dispatch_once_f(&once, &once_runs, once_init);
    CHECK(atomic_load(&once_runs) == 1);
    static dispatch_once_t once2;
    __block int b_runs = 0;
    for (int i = 0; i < 3; i++) dispatch_once(&once2, ^{ b_runs++; });
    CHECK(b_runs == 1);

    static atomic_int f_hits;
    dispatch_queue_t q = dispatch_queue_create("test.f", NULL);
    dispatch_group_t g = dispatch_group_create();
    for (int i = 0; i < 10; i++) dispatch_async_f(q, &f_hits, add_one);
    dispatch_group_async_f(g, q, &f_hits, add_one);
    dispatch_sync_f(q, &f_hits, add_one);
    dispatch_group_wait(g, DISPATCH_TIME_FOREVER);
    CHECK(atomic_load(&f_hits) == 12);
    dispatch_release(g);
    dispatch_release(q);
    puts("apply/once/_f ok");
}

static void test_sync_prims(void) {
    dispatch_semaphore_t sem = dispatch_semaphore_create(0);
    CHECK(dispatch_semaphore_wait(sem, in_ms(30)) != 0);  // times out
    dispatch_async(dispatch_get_global_queue(0, 0), ^{
        usleep(10000);
        dispatch_semaphore_signal(sem);
    });
    CHECK(dispatch_semaphore_wait(sem, DISPATCH_TIME_FOREVER) == 0);
    CHECK(dispatch_semaphore_create(-1) == NULL);

    // dispatch_after: not before its time.
    __block long fired_at = 0;
    dispatch_semaphore_t done = dispatch_semaphore_create(0);
    struct timespec t0, t1;
    clock_gettime(CLOCK_MONOTONIC, &t0);
    dispatch_after(in_ms(60), dispatch_get_global_queue(0, 0), ^{
        struct timespec t;
        clock_gettime(CLOCK_MONOTONIC, &t);
        fired_at = (t.tv_sec - t0.tv_sec) * 1000 + (t.tv_nsec - t0.tv_nsec) / 1000000;
        dispatch_semaphore_signal(done);
    });
    dispatch_semaphore_wait(done, DISPATCH_TIME_FOREVER);
    clock_gettime(CLOCK_MONOTONIC, &t1);
    CHECK(fired_at >= 55 && fired_at < 1000);

    // Wall-clock timeout in the past: no wait.
    CHECK(dispatch_semaphore_wait(sem, dispatch_walltime(NULL, -1)) != 0);

    // Group notify runs once everything left.
    dispatch_group_t g = dispatch_group_create();
    dispatch_queue_t q = dispatch_queue_create("test.notify", NULL);
    __block atomic_int work = 0;
    __block int notified_with = -1;
    for (int i = 0; i < 20; i++) {
        dispatch_group_enter(g);
        dispatch_async(dispatch_get_global_queue(0, 0), ^{
            usleep(1000);
            atomic_fetch_add(&work, 1);
            dispatch_group_leave(g);
        });
    }
    dispatch_group_notify(g, q, ^{
        notified_with = atomic_load(&work);
        dispatch_semaphore_signal(done);
    });
    dispatch_semaphore_wait(done, DISPATCH_TIME_FOREVER);
    CHECK(notified_with == 20);
    CHECK(dispatch_group_wait(g, DISPATCH_TIME_NOW) == 0);
    puts("semaphore/after/group ok");
}

static int key_a, key_b;

static void test_targets_specific(void) {
    dispatch_queue_t root = dispatch_queue_create("test.root", NULL);
    dispatch_queue_t a = dispatch_queue_create_with_target("test.a", NULL, root);
    dispatch_queue_t b = dispatch_queue_create("test.b", DISPATCH_QUEUE_CONCURRENT);
    dispatch_set_target_queue(b, root);
    __block atomic_int inside = 0, overlap = 0, ran = 0;
    dispatch_group_t g = dispatch_group_create();
    for (int i = 0; i < 100; i++) {
        dispatch_group_async(g, i & 1 ? a : b, ^{
            if (atomic_fetch_add(&inside, 1) != 0) atomic_fetch_add(&overlap, 1);
            usleep(100);
            atomic_fetch_sub(&inside, 1);
            atomic_fetch_add(&ran, 1);
        });
    }
    dispatch_group_wait(g, DISPATCH_TIME_FOREVER);
    CHECK(atomic_load(&ran) == 100);
    CHECK(atomic_load(&overlap) == 0);  // everything funnels through the serial root

    dispatch_queue_set_specific(root, &key_a, (void *)0x1234, NULL);
    dispatch_queue_set_specific(a, &key_b, (void *)0x5678, NULL);
    __block void *got_a = NULL, *got_b = NULL;
    dispatch_sync(a, ^{
        got_a = dispatch_get_specific(&key_a);  // inherited from the target
        got_b = dispatch_get_specific(&key_b);
        dispatch_assert_queue(a);
        dispatch_assert_queue_not(b);
    });
    CHECK(got_a == (void *)0x1234 && got_b == (void *)0x5678);
    CHECK(dispatch_queue_get_specific(a, &key_a) == NULL &&
          dispatch_queue_get_specific(root, &key_a) == (void *)0x1234);
    CHECK(dispatch_get_specific(&key_a) == NULL);

    // Inactive queues hold work until activated.
    dispatch_queue_t idle = dispatch_queue_create("test.inactive",
                                                  dispatch_queue_attr_make_initially_inactive(NULL));
    __block atomic_int idle_ran = 0;
    dispatch_async(idle, ^{ atomic_store(&idle_ran, 1); });
    usleep(20000);
    CHECK(atomic_load(&idle_ran) == 0);
    dispatch_activate(idle);
    dispatch_sync(idle, ^{});
    CHECK(atomic_load(&idle_ran) == 1);

    // Suspend/resume.
    dispatch_suspend(a);
    __block atomic_int susp_ran = 0;
    dispatch_async(a, ^{ atomic_store(&susp_ran, 1); });
    usleep(20000);
    CHECK(atomic_load(&susp_ran) == 0);
    dispatch_resume(a);
    dispatch_sync(a, ^{});
    CHECK(atomic_load(&susp_ran) == 1);
    puts("targets/specific/suspend ok");
}

typedef int (^IntBlock)(int);

static void test_blocks(void) {
    // A heap copy capturing another block and a __block variable.
    __block int total = 0;
    int base = 100;
    IntBlock add = ^(int x) { return base + x; };
    dispatch_block_t job = ^{ total += add(5); };
    dispatch_block_t heap = Block_copy(job);
    dispatch_queue_t q = dispatch_queue_create("test.blocks", NULL);
    for (int i = 0; i < 4; i++) dispatch_async(q, heap);
    dispatch_sync(q, ^{});
    CHECK(total == 420);
    Block_release(heap);

    // Blocks outliving the frame that made them.
    __block atomic_int sum = 0;
    dispatch_group_t g = dispatch_group_create();
    for (int i = 1; i <= 10; i++) {
        int k = i * i;
        dispatch_group_async(g, dispatch_get_global_queue(0, 0), ^{ atomic_fetch_add(&sum, k); });
    }
    dispatch_group_wait(g, DISPATCH_TIME_FOREVER);
    CHECK(atomic_load(&sum) == 385);
    puts("blocks ok");
}

static void test_sources(void) {
    dispatch_queue_t q = dispatch_queue_create("test.sources", NULL);
    dispatch_semaphore_t done = dispatch_semaphore_create(0);

    // Timer: fires repeatedly, then cancel runs the cancel handler.
    dispatch_source_t timer = dispatch_source_create(DISPATCH_SOURCE_TYPE_TIMER, 0, 0, q);
    __block int ticks = 0;
    dispatch_source_set_timer(timer, in_ms(10), 10 * NSEC_PER_MSEC, 0);
    dispatch_source_set_event_handler(timer, ^{
        ticks += (int)dispatch_source_get_data(timer);
        if (ticks >= 5) dispatch_source_cancel(timer);
    });
    dispatch_source_set_cancel_handler(timer, ^{ dispatch_semaphore_signal(done); });
    dispatch_resume(timer);
    CHECK(dispatch_semaphore_wait(done, in_ms(5000)) == 0);
    CHECK(ticks >= 5);
    CHECK(dispatch_source_testcancel(timer));

    // DATA_ADD coalesces merges.
    dispatch_source_t adder = dispatch_source_create(DISPATCH_SOURCE_TYPE_DATA_ADD, 0, 0, q);
    __block unsigned long merged = 0;
    dispatch_source_set_event_handler(adder, ^{
        merged += dispatch_source_get_data(adder);
        if (merged == 5050) dispatch_semaphore_signal(done);
    });
    dispatch_resume(adder);
    for (int i = 1; i <= 100; i++) dispatch_source_merge_data(adder, i);
    CHECK(dispatch_semaphore_wait(done, in_ms(5000)) == 0);
    CHECK(merged == 5050);
    dispatch_source_cancel(adder);

    // READ on a pipe.
    int fds[2];
    pipe(fds);
    const int rfd = fds[0];
    dispatch_source_t reader = dispatch_source_create(DISPATCH_SOURCE_TYPE_READ, rfd, 0, q);
    static char got[32];
    __block unsigned long estimated = 0;
    dispatch_source_set_event_handler(reader, ^{
        estimated = dispatch_source_get_data(reader);
        long r = read(rfd, got, sizeof got - 1);
        if (r > 0) got[r] = 0;
        dispatch_source_cancel(reader);
        dispatch_semaphore_signal(done);
    });
    dispatch_resume(reader);
    write(fds[1], "ping", 4);
    CHECK(dispatch_semaphore_wait(done, in_ms(5000)) == 0);
    CHECK(strcmp(got, "ping") == 0 && estimated == 4);
    close(fds[0]);
    close(fds[1]);

    // PROC exit.
    pid_t child = fork();
    if (child == 0) {
        usleep(20000);
        _exit(3);
    }
    if (child < 0) {
        CHECK(child >= 0);
    } else {
        dispatch_source_t proc = dispatch_source_create(DISPATCH_SOURCE_TYPE_PROC, child, DISPATCH_PROC_EXIT, q);
        __block unsigned long proc_data = 0;
        dispatch_source_set_event_handler(proc, ^{
            proc_data = dispatch_source_get_data(proc);
            dispatch_source_cancel(proc);
            dispatch_semaphore_signal(done);
        });
        dispatch_resume(proc);
        CHECK(dispatch_semaphore_wait(done, in_ms(5000)) == 0);
        CHECK(proc_data == DISPATCH_PROC_EXIT);
        int status = 0;
        waitpid(child, &status, 0);
        CHECK(WIFEXITED(status) && WEXITSTATUS(status) == 3);
    }

    // SIGNAL with the signal ignored, the usual pattern.
    signal(SIGUSR1, SIG_IGN);
    dispatch_source_t sig = dispatch_source_create(DISPATCH_SOURCE_TYPE_SIGNAL, SIGUSR1, 0, q);
    __block unsigned long sig_count = 0;
    dispatch_source_set_event_handler(sig, ^{
        sig_count += dispatch_source_get_data(sig);
        dispatch_semaphore_signal(done);
    });
    dispatch_resume(sig);
    kill(getpid(), SIGUSR1);
    CHECK(dispatch_semaphore_wait(done, in_ms(5000)) == 0);
    CHECK(sig_count >= 1);
    dispatch_source_cancel(sig);
    puts("sources ok");
}

int main(void) {
    setvbuf(stdout, NULL, _IONBF, 0);
    test_queues();
    test_apply_once_f();
    test_sync_prims();
    test_targets_specific();
    test_blocks();
    test_sources();

    // The main queue runs once main() hands the thread to dispatch_main().
    __block int on_main = 0;
    dispatch_async(dispatch_get_global_queue(0, 0), ^{
        dispatch_sync(dispatch_get_main_queue(), ^{ on_main = 1; });  // waits for the main thread
        dispatch_async(dispatch_get_main_queue(), ^{
            CHECK(on_main == 1);
            CHECK(strcmp(dispatch_queue_get_label(DISPATCH_CURRENT_QUEUE_LABEL), "com.apple.main-thread") == 0);
            printf("main queue ok\n%d checks, %d failed\n", atomic_load(&checks), atomic_load(&failures));
            exit(atomic_load(&failures) ? 1 : 0);
        });
    });
    dispatch_main();
}
