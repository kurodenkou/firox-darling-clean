// Subclasses and extends a class from an arm64 dylib that boxARM loaded,
// slid and rebased: superclass pointers, categories and selectors cross
// images, and the subclass's ivars slide past the dylib's private ones.
#include <objc/runtime.h>
#include <stdio.h>

#include "shapes.h"

@interface Square : Shape {
    long mine;  // offset 16 as compiled: on top of the dylib's secret1 unless slid
}
- (void)setMine:(long)v;
- (long)mine;
@end

@implementation Square
+ (void)load { shapes_log("load:Square"); }
- (const char *)kindName { return "square"; }
- (void)setMine:(long)v { mine = v; }
- (long)mine { return mine; }
@end

@interface Shape (FromMain)
- (int)doubled;
@end
@implementation Shape (FromMain)
- (int)doubled { return [self sides] * 2; }
@end

__attribute__((constructor)) static void main_ctor(void) { shapes_log("ctor:main"); }

int main(void) {
    printf("order: %s\n", shapes_log_text());
    void *pool = objc_autoreleasePoolPush();
    Square *s = [Square shapeWithSides:4];
    [s setMine:-1];
    printf("%s, doubled %d, fromDylib %d, mine %ld, secrets %d\n", [s describe], [s doubled], [s fromDylib], [s mine],
           [s secretsIntact]);
    printf("superclass %s, instance size %zu, same selector %d\n", class_getName([s superclass]),
           class_getInstanceSize([Square class]), @selector(sides) == shapes_sides_selector());
    objc_autoreleasePoolPop(pool);
    return 0;
}
