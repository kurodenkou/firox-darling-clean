// Objective-C with ARC: what the compiler's retain/release, weak, autorelease
// and property calls need from the runtime, plus blocks that capture
// objects and objects shared between threads.
#include <dispatch/dispatch.h>
#include <objc/NSObject.h>
#include <objc/runtime.h>
#include <stdatomic.h>
#include <stdio.h>
#include <string.h>

static int checks, failures;
#define CHECK(cond)                                                         \
    do {                                                                    \
        checks++;                                                           \
        if (!(cond)) {                                                      \
            failures++;                                                     \
            fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
        }                                                                   \
    } while (0)

static atomic_int g_deallocs;
static char g_order[128];

@interface Tracked : NSObject
@property (nonatomic) int tag;
+ (instancetype)trackedWithTag:(int)tag;  // returns an autoreleased object
@end

@implementation Tracked
+ (instancetype)trackedWithTag:(int)tag {
    Tracked *t = [[self alloc] init];
    t.tag = tag;
    return t;
}
- (void)dealloc {
    atomic_fetch_add(&g_deallocs, 1);
    if (self.tag) {
        char buf[8];
        snprintf(buf, sizeof buf, "%d ", self.tag);
        strcat(g_order, buf);
    }
}
@end

@interface Copyable : Tracked
@property (nonatomic) int copies;
@end
@implementation Copyable
- (id)copyWithZone:(NSZone *)zone {
    Copyable *c = [[Copyable alloc] init];
    c.tag = self.tag;
    c.copies = self.copies + 1;
    return c;
}
@end

@interface Holder : NSObject
@property (nonatomic, strong) Tracked *strongRef;
@property (nonatomic, weak) Tracked *weakRef;
@property (nonatomic, copy) Copyable *copied;
@property (atomic, strong) Tracked *atomicRef;
@property (atomic, copy) Copyable *atomicCopied;
@end
@implementation Holder
@end

// Subclass whose -dealloc logs before NSObject's runs (ARC calls super's for us).
@interface Child : Tracked
@property (nonatomic, strong) Tracked *owned;
@end
@implementation Child
- (void)dealloc { strcat(g_order, "child "); }
@end

static int deallocs(void) { return atomic_load(&g_deallocs); }

static __weak Tracked *g_w1;
static __weak Tracked *g_w2;
__attribute__((noinline)) static void make_weak_pair(void) {
    Tracked *shared = [Tracked new];
    g_w1 = shared;
    g_w2 = g_w1;
}

static void test_strong_and_weak(void) {
    int base = deallocs();
    {
        Tracked *t = [[Tracked alloc] init];
        (void)t;
    }
    CHECK(deallocs() == base + 1);

    __weak Tracked *weak = nil;
    {
        Tracked *t = [Tracked new];
        weak = t;
        CHECK(weak == t);
        Tracked *again = weak;  // objc_loadWeakRetained
        CHECK(again == t);
    }
    CHECK(weak == nil && deallocs() == base + 2);

    // The optimizer may keep temporaries alive to the end of a function, so
    // the last strong reference goes away in a callee.
    make_weak_pair();
    CHECK(g_w1 == nil && g_w2 == nil);
    printf("strong/weak ok\n");
}

static Tracked *make_returned(int tag) { return [Tracked trackedWithTag:tag]; }

static void test_autorelease(void) {
    int base = deallocs();
    @autoreleasepool {
        for (int i = 0; i < 5; i++) {
            Tracked *t __attribute__((unused)) = [Tracked trackedWithTag:0];
        }
        // Whether each object waits for the pool depends on the return-value
        // handoff; either way all of them are gone when it drains.
    }
    CHECK(deallocs() == base + 5);

    // With the handoff (callee's objc_autoreleaseReturnValue meets the
    // caller's objc_retainAutoreleasedReturnValue) no pool is involved.
    base = deallocs();
    {
        Tracked *t = make_returned(0);
        CHECK(t.tag == 0);
    }
    CHECK(deallocs() == base + 1);
    printf("autorelease ok\n");
}

static void test_properties(void) {
    int base = deallocs();
    Holder *h = [Holder new];
    @autoreleasepool {
        h.strongRef = [Tracked trackedWithTag:0];
        Tracked *w = [Tracked new];
        h.weakRef = w;
        CHECK(h.weakRef == w);
        w = nil;
    }
    CHECK(h.weakRef == nil && h.strongRef != nil && deallocs() == base + 1);

    Copyable *orig = [Copyable new];
    orig.tag = 9;
    h.copied = orig;
    CHECK(h.copied != orig && h.copied.copies == 1 && h.copied.tag == 9);
    h.atomicCopied = orig;
    CHECK(h.atomicCopied != orig && h.atomicCopied.copies == 1);
    h.atomicRef = orig;
    CHECK(h.atomicRef == orig);
    orig = nil;
    CHECK(h.atomicRef != nil);

    base = deallocs();
    h = nil;  // .cxx_destruct releases strongRef, copied, atomicRef(orig), atomicCopied
    CHECK(deallocs() == base + 4);
    printf("properties ok\n");
}

static void test_dealloc_order(void) {
    g_order[0] = 0;
    {
        Child *c = [Child new];
        c.tag = 1;
        c.owned = [Tracked new];
        c.owned.tag = 2;
    }
    // Child's -dealloc, then Tracked's (super), then .cxx_destruct frees `owned`.
    CHECK(strcmp(g_order, "child 1 2 ") == 0);
    printf("dealloc order ok\n");
}

static void test_blocks(void) {
    int base = deallocs();
    void (^saved)(void);
    __block int seen = 0;
    {
        Tracked *t = [Tracked new];
        t.tag = 0;
        saved = ^{ seen += t.tag + 1; };  // the heap copy keeps `t` alive
    }
    CHECK(deallocs() == base);
    saved();
    saved = nil;
    CHECK(seen == 1 && deallocs() == base + 1);

    __block Tracked *byref = [Tracked new];
    void (^setter)(void) = ^{ byref = nil; };
    setter();
    CHECK(byref == nil && deallocs() == base + 2);

    Tracked *obj = [Tracked new];
    __weak Tracked *weakObj = obj;
    int (^probe)(void) = ^{ return weakObj ? 1 : 0; };
    CHECK(probe() == 1);
    obj = nil;
    CHECK(probe() == 0);

    // Blocks as objects under ARC.
    id blockObj = ^{ return 1; };
    CHECK([blockObj isKindOfClass:[NSObject class]]);
    printf("blocks ok\n");
}

static void test_threads(void) {
    int base = deallocs();
    dispatch_queue_t q = dispatch_queue_create("arc", DISPATCH_QUEUE_CONCURRENT);
    dispatch_apply(64, q, ^(size_t i) {
        @autoreleasepool {
            for (int k = 0; k < 50; k++) {
                Tracked *t = [Tracked trackedWithTag:0];
                __weak Tracked *w = t;
                Tracked *again = w;
                (void)again;
            }
        }
    });
    CHECK(deallocs() == base + 64 * 50);

    // Weak loads racing the last release on another thread.
    base = deallocs();
    for (int round = 0; round < 50; round++) {
        Tracked *victim = [Tracked new];
        __weak Tracked *w = victim;
        dispatch_group_t g = dispatch_group_create();
        __block atomic_int alive = 0;
        for (int i = 0; i < 4; i++)
            dispatch_group_async(g, q, ^{
                for (int k = 0; k < 20; k++) {
                    Tracked *s = w;
                    if (s) atomic_fetch_add(&alive, 1);
                }
            });
        victim = nil;
        dispatch_group_wait(g, DISPATCH_TIME_FOREVER);
        CHECK(w == nil);
    }
    CHECK(deallocs() == base + 50);
    printf("threads ok\n");
}

int main(void) {
    test_strong_and_weak();
    test_autorelease();
    test_properties();
    test_dealloc_order();
    test_blocks();
    test_threads();
    printf("%d checks, %d failed\n", checks, failures);
    return failures != 0;
}
