#include <stdio.h>
typedef unsigned long NSUInteger;
typedef signed char BOOL;
@interface NSObject
+ (id)alloc;
- (id)mutableCopy;
- (void)release;
@end
@interface NSArray : NSObject
+ (id)arrayWithObjects:(const id [])objects count:(NSUInteger)count;
- (NSUInteger)count;
@end
@interface NSParagraphStyle : NSObject
+ (id)defaultParagraphStyle;
- (NSArray *)tabStops;
@end
@interface NSMutableParagraphStyle : NSParagraphStyle
- (void)setTabStops:(NSArray *)tabs;
@end
@interface NSMenu : NSObject
- (id)initWithTitle:(id)title;
- (BOOL)allowsContextMenuPlugIns;
- (void)setAllowsContextMenuPlugIns:(BOOL)flag;
@end

static void checkParagraphStyle(void *context)
{
    @autoreleasepool {
        NSParagraphStyle *original = [NSParagraphStyle defaultParagraphStyle];
        NSMutableParagraphStyle *copy = [original mutableCopy];
        NSUInteger originalCount = [[original tabStops] count];
        [copy setTabStops:@[]];
        NSMenu *menu = [[NSMenu alloc] initWithTitle:@"Test"];
        BOOL defaultAllowsPlugins = [menu allowsContextMenuPlugIns];
        [menu setAllowsContextMenuPlugIns:0];
        fprintf(stderr, "menu compatibility: mutable tab stops=%s, source preserved=%s, menu setting=%s\n",
                [[copy tabStops] count] == 0 ? "pass" : "fail",
                [[original tabStops] count] == originalCount ? "pass" : "fail",
                defaultAllowsPlugins && ![menu allowsContextMenuPlugIns] ? "pass" : "fail");
        [menu release];
        [copy release];
    }
}
extern char _dispatch_main_q;
extern void dispatch_async_f(void *, void *, void (*)(void *));
__attribute__((constructor)) static void scheduleCheck(void)
{
    dispatch_async_f(&_dispatch_main_q, 0, checkParagraphStyle);
}
