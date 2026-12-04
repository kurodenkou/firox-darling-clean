/* libboxarm-cpu through its C interface alone (cpu/boxarm-cpu.h), with
 * hand-assembled guest code: SVCs, back-to-back instructions Dynarmic does
 * not decode (LSE atomics, XPACI/XPACD), nested guest calls, registers and a
 * cross-thread interrupt. */
#include "cpu/boxarm-cpu.h"

#include <inttypes.h>
#include <pthread.h>
#include <sched.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>
#include <time.h>

static int checks, failures;
#define CHECK(cond)                                                         \
    do {                                                                    \
        checks++;                                                           \
        if (!(cond)) {                                                      \
            failures++;                                                     \
            fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
        }                                                                   \
    } while (0)

static const uint32_t code[] = {
    0xd2800500, /*  0: mov x0, #40            */
    0x91000800, /*  4: add x0, x0, #2         */
    0xd4000021, /*  8: svc #1                 */
    0xf8210062, /*  c: ldadd x1, x2, [x3]     \                                */
    0xc8e6fc67, /* 10: casal x6, x7, [x3]      | one Dynarmic fallback run      */
    0xdac143e4, /* 14: xpaci x4                |                                */
    0xdac147e8, /* 18: xpacd x8               /                                 */
    0xd4000041, /* 1c: svc #2   (nested call)  */
    0xd4000001, /* 20: svc #0   (halt)         */
    /* nested function */
    0x8b010000, /* 24: add x0, x0, x1         */
    0xd65f03c0, /* 28: ret                    */
    /* return stub */
    0xd4000061, /* 2c: svc #3                 */
    /* spin loop for the interrupt test */
    0x14000000, /* 30: b .                    */
};
enum { kHaltedAt = 0x24, kNested = 0x24, kReturn = 0x2c, kSpin = 0x30 };

static uint8_t* base;
static boxarm_cpu* inner;
static uint64_t svc1_x0, nested_result, inner_sp;

static void svc(boxarm_cpu* cpu, uint32_t imm, void* context) {
    CHECK(context == (void*)&checks);
    switch (imm) {
    case 0: boxarm_cpu_halt(cpu); break;
    case 1: svc1_x0 = boxarm_cpu_get_reg(cpu, 0); break;
    case 2: {
        const uint64_t args[2] = {30, 12};
        boxarm_cpu_prepare_guest_call(inner, cpu, (uint64_t)(base + kNested), (uint64_t)(base + kReturn), args, 2);
        inner_sp = boxarm_cpu_get_sp(inner);
        boxarm_cpu_run(inner);
        nested_result = boxarm_cpu_get_reg(inner, 0);
        break;
    }
    case 3: boxarm_cpu_halt(cpu); break;  /* the nested call returned */
    }
}

static void test_basic(void) {
    boxarm_cpu* cpu = boxarm_cpu_create(0);
    inner = boxarm_cpu_create(0);
    CHECK(cpu && inner);
    boxarm_cpu_set_svc_handler(cpu, svc, &checks);
    boxarm_cpu_set_svc_handler(inner, svc, &checks);

    static uint64_t cell = 100;
    static uint64_t stack[512] __attribute__((aligned(16)));
    boxarm_cpu_set_reg(cpu, 1, 5);
    boxarm_cpu_set_reg(cpu, 3, (uint64_t)&cell);
    boxarm_cpu_set_reg(cpu, 4, 0x1234);
    boxarm_cpu_set_reg(cpu, 6, 105); /* what casal expects to find */
    boxarm_cpu_set_reg(cpu, 7, 777);
    boxarm_cpu_set_reg(cpu, 8, 0x5678);
    boxarm_cpu_set_sp(cpu, (uint64_t)(stack + 512));
    boxarm_cpu_set_tpidr(cpu, 0xabc);
    boxarm_cpu_set_pc(cpu, (uint64_t)base);
    boxarm_cpu_run(cpu);

    CHECK(svc1_x0 == 42);
    CHECK(boxarm_cpu_get_reg(cpu, 2) == 100); /* ldadd: old value */
    CHECK(boxarm_cpu_get_reg(cpu, 6) == 105); /* casal: value it found */
    CHECK(cell == 777);                       /* 100 + 5, then swapped */
    CHECK(boxarm_cpu_get_reg(cpu, 4) == 0x1234 && boxarm_cpu_get_reg(cpu, 8) == 0x5678);
    CHECK(nested_result == 42);
    CHECK(inner_sp < (uint64_t)(stack + 512) - 128 && (inner_sp & 15) == 0);
    CHECK(boxarm_cpu_get_pc(cpu) == (uint64_t)(base + kHaltedAt)); /* past the halting svc */

    uint64_t v[2] = {1, 2}, out[2];
    boxarm_cpu_set_vec(cpu, 31, v);
    boxarm_cpu_get_vec(cpu, 31, out);
    CHECK(out[0] == 1 && out[1] == 2);
    boxarm_cpu_set_fpsr(cpu, 0x08000000); /* QC */
    CHECK(boxarm_cpu_get_fpsr(cpu) == 0x08000000);
    boxarm_cpu_set_fpcr(cpu, 0x00c00000); /* RMode = round toward zero */
    CHECK(boxarm_cpu_get_fpcr(cpu) == 0x00c00000);

    boxarm_cpu_destroy(inner);
    boxarm_cpu_destroy(cpu);
    printf("basic ok\n");
}

/* A guest thread spinning in `b .` is stopped from another thread with
 * boxarm_cpu_interrupt(); the hook halts it. */
static boxarm_cpu* volatile spinner;
static volatile int hooks;

static void on_interrupt(boxarm_cpu* cpu, void* context) {
    CHECK(context == (void*)&hooks);
    hooks++;
    CHECK(boxarm_cpu_get_pc(cpu) == (uint64_t)(base + kSpin));
    boxarm_cpu_halt(cpu);
}

static void* spin_thread(void* arg) {
    (void)arg;
    boxarm_cpu* cpu = boxarm_cpu_create(0);
    boxarm_cpu_set_svc_handler(cpu, svc, &checks);
    boxarm_cpu_set_interrupt_hook(cpu, on_interrupt, (void*)&hooks);
    boxarm_cpu_set_pc(cpu, (uint64_t)(base + kSpin));
    spinner = cpu;
    boxarm_cpu_run(cpu);
    return NULL;
}

static void test_interrupt(void) {
    pthread_t t;
    pthread_create(&t, NULL, spin_thread, NULL);
    while (!spinner) sched_yield();
    const struct timespec ts = {0, 10 * 1000 * 1000};
    /* Repeat: an interrupt that lands before run() starts can be lost. */
    while (!hooks) {
        boxarm_cpu_interrupt(spinner);
        nanosleep(&ts, NULL);
    }
    pthread_join(t, NULL);
    CHECK(hooks == 1);
    boxarm_cpu_invalidate_all((uint64_t)base, sizeof code);
    boxarm_cpu_destroy(spinner);
    printf("interrupt ok\n");
}

int main(void) {
    base = mmap(NULL, 4096, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (base == MAP_FAILED) return 2;
    memcpy(base, code, sizeof code);
    test_basic();
    test_interrupt();
    printf("%d checks, %d failed\n", checks, failures);
    return failures != 0;
}
