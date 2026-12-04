#include "shapes.h"

#include <stdio.h>
#include <string.h>

static char g_log[256];
void shapes_log(const char *what) {
    strcat(g_log, what);
    strcat(g_log, " ");
}
const char *shapes_log_text(void) { return g_log; }
SEL shapes_sides_selector(void) { return @selector(sides); }

@implementation Shape {
    long secret1, secret2;  // the main program was compiled without these
}
+ (void)load { shapes_log("load:Shape"); }
+ (instancetype)shapeWithSides:(int)n {
    Shape *s = [[[self alloc] init] autorelease];
    s->sides = n;
    return s;
}
- (instancetype)init {
    if ((self = [super init])) secret1 = 111, secret2 = 222;
    return self;
}
- (int)sides { return sides; }
- (const char *)kindName { return "shape"; }
- (const char *)describe {
    static char buf[64];
    snprintf(buf, sizeof buf, "%s with %d sides", [self kindName], [self sides]);
    return buf;
}
- (int)secretsIntact { return secret1 == 111 && secret2 == 222; }
@end

@implementation NSObject (ShapesLib)
- (int)fromDylib { return 7; }
@end

__attribute__((constructor)) static void lib_ctor(void) { shapes_log("ctor:lib"); }
