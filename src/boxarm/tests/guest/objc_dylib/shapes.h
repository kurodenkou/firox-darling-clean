// libshapes.dylib: an Objective-C class other images subclass and extend.
#include <objc/NSObject.h>

@interface Shape : NSObject {
@public
    int sides;  // more ivars are private to the dylib (in its @implementation)
}
+ (instancetype)shapeWithSides:(int)n;
- (int)sides;
- (const char *)describe;  // "<kindName> with <n> sides"
- (const char *)kindName;  // overridden by subclasses
- (int)secretsIntact;
@end

@interface NSObject (ShapesLib)
- (int)fromDylib;
@end

void shapes_log(const char *what);
const char *shapes_log_text(void);
SEL shapes_sides_selector(void);
