// Objective-C without ARC: classes, subclassing the native NSObject,
// categories, protocols, +load/+initialize, reference counting, forwarding,
// runtime-created classes, swizzling, block IMPs, associated objects,
// @synchronized, and objc_msgSend with every kind of signature.
#include <objc/NSObject.h>
#include <objc/runtime.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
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

// The constant string class (@"...") as Foundation would declare it.
@interface NSString : NSObject
- (const char *)UTF8String;
- (NSUInteger)length;
- (unsigned short)characterAtIndex:(NSUInteger)i;
- (BOOL)isEqualToString:(NSString *)other;
@end

static char g_log[256];
static void logs(const char *s) {
    strcat(g_log, s);
    strcat(g_log, " ");
}

// --- classes, subclassing, super --------------------------------------------------------

typedef struct {
    double x, y;
} Point2;
typedef struct {
    long a, b, c, d;
} Big;

static int g_deallocs;

@protocol Shape <NSObject>
- (double)area;
@optional
- (const char *)label;
@end

@protocol Named
- (const char *)name;
@end

@interface Base : NSObject <Shape> {
@public
    int base_ivar;
}
+ (int)kind;
- (int)value;
- (double)scale:(double)f by:(float)g;
- (Point2)pointWith:(double)x :(double)y;
- (Big)bigWith:(long)a;
- (long)sum10:(long)a :(long)b :(long)c :(long)d :(long)e :(long)f :(long)g :(long)h :(long)i :(long)j;
@end

@implementation Base
+ (void)load { logs("load:Base"); }
+ (void)initialize {
    if (self == [Base class]) logs("init:Base");
    else logs("init:Base-for-sub");
}
+ (int)kind { return 1; }
- (instancetype)init {
    if ((self = [super init])) base_ivar = 7;
    return self;
}
- (int)value { return base_ivar; }
- (double)area { return 2.5; }
- (double)scale:(double)f by:(float)g { return f * g; }
- (Point2)pointWith:(double)x :(double)y { return (Point2){x, y}; }
- (Big)bigWith:(long)a { return (Big){a, a + 1, a + 2, a + 3}; }
- (long)sum10:(long)a :(long)b :(long)c :(long)d :(long)e :(long)f :(long)g :(long)h :(long)i :(long)j {
    return a + b + c + d + e + f + g + h + i + j;
}
- (void)dealloc {
    g_deallocs++;
    [super dealloc];
}
@end

@interface Derived : Base <Named> {
    int extra;
}
@end

@implementation Derived
+ (void)load { logs("load:Derived"); }
+ (int)kind { return [super kind] + 10; }
- (instancetype)init {
    if ((self = [super init])) extra = 5;
    return self;
}
- (int)value { return [super value] * 100 + extra; }
- (const char *)name { return "derived"; }
@end

@interface Base (Extras)
- (int)extraMethod;
@end
@implementation Base (Extras)
+ (void)load { logs("load:Base(Extras)"); }
- (int)extraMethod { return 42; }
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wobjc-protocol-method-implementation"
- (double)area { return 3.5; }  // the category replaces the class's own method
#pragma clang diagnostic pop
@end

@interface NSObject (Everyone)
- (int)everyone;
@end
@implementation NSObject (Everyone)
- (int)everyone { return 99; }
@end

static void test_classes(void) {
    CHECK(strcmp(g_log, "load:Base load:Derived load:Base(Extras) ") == 0);
    g_log[0] = 0;
    Derived *d = [[Derived alloc] init];
    CHECK(strcmp(g_log, "init:Base init:Base-for-sub ") == 0);  // inherited +initialize runs for the subclass too
    CHECK([d value] == 705);
    CHECK([Derived kind] == 11 && [Base kind] == 1);
    CHECK([d extraMethod] == 42 && [d area] == 3.5);
    CHECK([d everyone] == 99 && [[NSObject new] everyone] == 99 && [Derived everyone] == 99);
    CHECK([d isKindOfClass:[Base class]] && [d isKindOfClass:[NSObject class]] && ![d isMemberOfClass:[Base class]]);
    CHECK([d class] == [Derived class] && [d superclass] == [Base class] && [Derived superclass] == [Base class]);
    CHECK([Derived isSubclassOfClass:[NSObject class]] && ![Base isSubclassOfClass:[Derived class]]);
    CHECK([d respondsToSelector:@selector(name)] && ![d respondsToSelector:@selector(nope)]);
    CHECK([Derived instancesRespondToSelector:@selector(extraMethod)] && [Derived respondsToSelector:@selector(kind)]);
    CHECK(strcmp(class_getName([d class]), "Derived") == 0 && strcmp(object_getClassName(d), "Derived") == 0);
    CHECK(class_getSuperclass([Base class]) == [NSObject class] && class_getSuperclass([NSObject class]) == Nil);
    CHECK(class_isMetaClass(object_getClass([Base class])) && !class_isMetaClass([Base class]));
    CHECK(object_getClass(object_getClass([NSObject class])) == object_getClass([NSObject class]));  // root metaclass
    CHECK(objc_getClass("Derived") == [Derived class] && objc_getClass("NoSuchClass") == Nil);
    CHECK(class_getInstanceSize([Derived class]) == 16);  // isa + base_ivar + extra
    CHECK([d performSelector:@selector(extraMethod)] == (id)42);
    [d release];
    CHECK(g_deallocs == 1);
    printf("classes ok\n");
}

// --- objc_msgSend with floats, structs, stack arguments, nil ----------------------------------

static void test_signatures(void) {
    Base *b = [Base new];
    CHECK([b scale:1.5 by:4.0f] == 6.0);
    Point2 p = [b pointWith:1.25 :-2.5];
    CHECK(p.x == 1.25 && p.y == -2.5);
    Big big = [b bigWith:10];  // returned through x8, which objc_msgSend must not touch
    CHECK(big.a == 10 && big.d == 13);
    CHECK([b sum10:1 :2 :3 :4 :5 :6 :7 :8 :9 :10] == 55);  // two on the stack
    Base *none = nil;
    CHECK([none value] == 0 && [none scale:2.0 by:2.0f] == 0.0);
    Point2 q = [none pointWith:3 :4];
    CHECK(q.x == 0 && q.y == 0);
    double (*fn)(id, SEL, double, float) = (double (*)(id, SEL, double, float))objc_msgSend;
    CHECK(fn(b, @selector(scale:by:), 3.0, 0.5f) == 1.5);
    struct objc_super sup = {b, [NSObject class]};
    CHECK(((Class(*)(struct objc_super *, SEL))objc_msgSendSuper)(&sup, @selector(class)) == [Base class]);
    [b release];
    printf("signatures ok\n");
}

// --- protocols ---------------------------------------------------------------------------

static void test_protocols(void) {
    CHECK([Base conformsToProtocol:@protocol(Shape)] && [Derived conformsToProtocol:@protocol(Shape)]);
    CHECK([Derived conformsToProtocol:@protocol(Named)] && ![Base conformsToProtocol:@protocol(Named)]);
    CHECK([Base conformsToProtocol:@protocol(NSObject)]);  // Shape inherits NSObject
    Derived *d = [Derived new];
    CHECK([d conformsToProtocol:@protocol(Named)]);
    CHECK(objc_getProtocol("Shape") == @protocol(Shape) && objc_getProtocol("Nope") == nil);
    CHECK(strcmp(protocol_getName(@protocol(Named)), "Named") == 0);
    CHECK(protocol_conformsToProtocol(@protocol(Shape), @protocol(NSObject)));
    CHECK(class_conformsToProtocol([Base class], @protocol(Shape)));
    unsigned n = 0;
    Protocol *__unsafe_unretained *list = class_copyProtocolList([Base class], &n);
    CHECK(n == 1 && list[0] == @protocol(Shape));
    free(list);
    [d release];
    printf("protocols ok\n");
}

// --- reference counting, autorelease ---------------------------------------------------------

static int g_counted_deallocs;
@interface Counted : NSObject
@end
@implementation Counted
- (void)dealloc {
    g_counted_deallocs++;
    [super dealloc];
}
@end

static void test_refcount(void) {
    Counted *c = [[Counted alloc] init];
    CHECK([c retainCount] == 1);
    CHECK([c retain] == c && [c retainCount] == 2);
    objc_retain(c);
    CHECK([c retainCount] == 3);
    objc_release(c);
    [c release];
    CHECK([c retainCount] == 1 && g_counted_deallocs == 0);
    [c release];
    CHECK(g_counted_deallocs == 1);

    void *pool = objc_autoreleasePoolPush();
    for (int i = 0; i < 10; i++) [[[Counted alloc] init] autorelease];
    void *inner = objc_autoreleasePoolPush();
    [[[Counted alloc] init] autorelease];
    objc_autoreleasePoolPop(inner);
    CHECK(g_counted_deallocs == 2);
    objc_autoreleasePoolPop(pool);
    CHECK(g_counted_deallocs == 12);
    @autoreleasepool {
        [[Counted new] autorelease];
    }
    CHECK(g_counted_deallocs == 13);
    CHECK([[Counted class] retain] == [Counted class] && [@"constant" retainCount] > 1000);
    printf("refcount ok\n");
}

// --- forwarding, dynamic resolution ----------------------------------------------------------

static int dyn_imp(id self, SEL _cmd, int x) { return x * 3; }

@interface Target : NSObject
- (int)forwarded:(int)x;
@end
@implementation Target
- (int)forwarded:(int)x { return x + 1000; }
@end

@interface Dynamic : NSObject {
    Target *target;
}
@end
@interface Dynamic (Resolved)  // implemented at run time
- (int)tripled:(int)x;
- (int)forwarded:(int)x;
+ (int)classTripled:(int)x;
@end
@implementation Dynamic
+ (BOOL)resolveInstanceMethod:(SEL)sel {
    if (sel == @selector(tripled:)) return class_addMethod(self, sel, (IMP)dyn_imp, "i20@0:8i16");
    return [super resolveInstanceMethod:sel];
}
+ (BOOL)resolveClassMethod:(SEL)sel {
    if (sel == @selector(classTripled:)) return class_addMethod(object_getClass(self), sel, (IMP)dyn_imp, "i20@0:8i16");
    return NO;
}
- (id)forwardingTargetForSelector:(SEL)sel {
    if (sel == @selector(forwarded:)) {
        if (!target) target = [Target new];
        return target;
    }
    return nil;
}
- (void)dealloc {
    [target release];
    [super dealloc];
}
@end

static void test_forwarding(void) {
    Dynamic *d = [Dynamic new];
    CHECK([d respondsToSelector:@selector(forwarded:)] == NO);
    CHECK([d tripled:14] == 42);
    CHECK([d respondsToSelector:@selector(tripled:)]);
    CHECK([Dynamic classTripled:5] == 15);
    CHECK([d forwarded:1] == 1001);
    [d release];
    printf("forwarding ok\n");
}

// --- runtime-created classes, swizzling, block IMPs ------------------------------------------------

static int greet_imp(id self, SEL _cmd) {
    Ivar iv = class_getInstanceVariable(object_getClass(self), "count");
    return (int)(long)object_getIvar(self, iv);
}

@interface Swizzle : NSObject
- (int)a;
- (int)b;
@end
@implementation Swizzle
- (int)a { return 1; }
- (int)b { return 2; }
@end

static void test_runtime_classes(void) {
    Class dyn = objc_allocateClassPair([Base class], "Runtime", 0);
    CHECK(dyn != Nil && objc_allocateClassPair([Base class], "Base", 0) == Nil);
    CHECK(class_addIvar(dyn, "count", sizeof(long), 3, "q"));
    CHECK(class_addMethod(dyn, sel_registerName("greet"), (IMP)greet_imp, "i16@0:8"));
    objc_registerClassPair(dyn);
    CHECK(!class_addIvar(dyn, "late", 8, 3, "q"));
    CHECK(objc_getClass("Runtime") == dyn && class_getInstanceSize(dyn) == 24);
    id obj = [[dyn alloc] init];
    CHECK([obj value] == 7);  // inherited from Base, ivars laid out after it
    object_setIvar(obj, class_getInstanceVariable(dyn, "count"), (id)41);
    CHECK(((int (*)(id, SEL))objc_msgSend)(obj, sel_registerName("greet")) == 41);
    CHECK([obj isKindOfClass:[Base class]]);
    [obj release];

    Swizzle *s = [Swizzle new];
    Method ma = class_getInstanceMethod([Swizzle class], @selector(a));
    Method mb = class_getInstanceMethod([Swizzle class], @selector(b));
    CHECK(method_getName(ma) == @selector(a) && strcmp(method_getTypeEncoding(ma), "i16@0:8") == 0);
    method_exchangeImplementations(ma, mb);
    CHECK([s a] == 2 && [s b] == 1);
    IMP old = method_setImplementation(ma, (IMP)greet_imp);
    CHECK(old == method_getImplementation(mb) || old != NULL);
    method_setImplementation(ma, old);
    CHECK([s a] == 2);
    IMP prev = class_replaceMethod([Swizzle class], @selector(b), imp_implementationWithBlock(^int(id me) { return 77; }),
                                   "i16@0:8");
    CHECK(prev != NULL && [s b] == 77);

    __block int calls = 0;
    IMP bimp = imp_implementationWithBlock(^double(id me, double x, int y) {
        calls++;
        return me == s ? x * y : -1;
    });
    CHECK(class_addMethod([Swizzle class], sel_registerName("mul:by:"), bimp, "d28@0:8d16i24"));
    CHECK(((double (*)(id, SEL, double, int))objc_msgSend)(s, sel_registerName("mul:by:"), 2.5, 4) == 10.0 && calls == 1);
    CHECK(imp_getBlock(bimp) != nil);

    unsigned n = 0;
    Method *methods = class_copyMethodList([Swizzle class], &n);
    CHECK(n == 3 && methods != NULL);
    free(methods);
    Ivar *ivars = class_copyIvarList([Base class], &n);
    CHECK(n == 1 && strcmp(ivar_getName(ivars[0]), "base_ivar") == 0 && ivar_getOffset(ivars[0]) == 8);
    free(ivars);
    CHECK(class_getMethodImplementation([Swizzle class], @selector(a)) == method_getImplementation(ma));
    CHECK(class_getClassMethod([Base class], @selector(kind)) != NULL);

    object_setClass(s, [Target class]);  // isa swizzling
    CHECK([s isKindOfClass:[Target class]] && [(Target *)s forwarded:1] == 1001);
    object_setClass(s, [Swizzle class]);
    [s release];
    printf("runtime classes ok\n");
}

// --- associated objects, strings, descriptions, blocks as objects ---------------------------------------

static char kKey;

static void test_objects(void) {
    int before = g_counted_deallocs;
    Counted *owner = [Counted new];
    Counted *value = [Counted new];
    objc_setAssociatedObject(owner, &kKey, value, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
    [value release];
    CHECK(objc_getAssociatedObject(owner, &kKey) == value && g_counted_deallocs == before);
    [owner release];
    CHECK(g_counted_deallocs == before + 2);  // the associated value went with its owner

    NSString *s = @"hello";
    CHECK(strcmp([s UTF8String], "hello") == 0 && [s length] == 5 && [s characterAtIndex:1] == 'e');
    CHECK([s isEqualToString:@"hello"] && ![s isEqualToString:@"world"] && [s isEqual:@"hello"]);
    NSString *u = @"héllo";  // UTF-16 constant
    CHECK([u length] == 5 && [u characterAtIndex:1] == 0xe9 && strcmp([u UTF8String], "h\xc3\xa9llo") == 0);
    CHECK(strcmp(object_getClassName(s), "__NSCFConstantString") == 0);
    @autoreleasepool {
        Base *b = [Base new];
        const char *desc = [(NSString *)[b description] UTF8String];
        CHECK(strncmp(desc, "<Base: 0x", 9) == 0);
        CHECK(strcmp([(NSString *)[Base description] UTF8String], "Base") == 0);
        [b release];
    }

    __block int hits = 0;
    int captured = 5;
    void (^blk)(void) = ^{ hits += captured; };
    id heap = [(id)blk copy];
    CHECK(heap != (id)blk && strcmp(object_getClassName(heap), "__NSMallocBlock__") == 0);
    CHECK(strcmp(object_getClassName((id)blk), "__NSStackBlock__") == 0);
    [heap retain];
    ((void (^)(void))heap)();
    [heap release];
    ((void (^)(void))heap)();
    [heap release];
    CHECK(hits == 10);
    CHECK(strcmp(object_getClassName((id)^{}), "__NSGlobalBlock__") == 0);
    CHECK([(id)^{} isKindOfClass:[NSObject class]]);
    printf("objects ok\n");
}

// --- @synchronized ---------------------------------------------------------------------------

static id g_lock_obj;
static long g_counter;

static void *worker(void *arg) {
    for (int i = 0; i < 2000; i++) {
        @synchronized(g_lock_obj) {
            @synchronized(g_lock_obj) {  // recursive
                g_counter++;
            }
        }
    }
    return arg;
}

static void test_synchronized(void) {
    g_lock_obj = [NSObject new];
    pthread_t t[4];
    for (int i = 0; i < 4; i++) pthread_create(&t[i], NULL, worker, NULL);
    for (int i = 0; i < 4; i++) pthread_join(t[i], NULL);
    CHECK(g_counter == 8000);
    CHECK(objc_sync_exit(g_lock_obj) == OBJC_SYNC_NOT_OWNING_THREAD_ERROR);
    [g_lock_obj release];
    printf("synchronized ok\n");
}

int main(void) {
    test_classes();
    test_signatures();
    test_protocols();
    test_refcount();
    test_forwarding();
    test_runtime_classes();
    test_objects();
    test_synchronized();
    printf("%d checks, %d failed\n", checks, failures);
    return failures != 0;
}
