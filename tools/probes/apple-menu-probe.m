#include <stdio.h>
#include <objc/runtime.h>
#include <objc/message.h>
#include <stdint.h>
@interface NSObject
@end
@interface NSMenuItem : NSObject
- (id)title;
- (id)submenu;
- (SEL)action;
- (id)target;
@end
@interface NSMenu : NSObject
- (long)numberOfItems;
- (NSMenuItem *)itemAtIndex:(long)index;
- (id)title;
@end
@interface NSString : NSObject
- (const char *)UTF8String;
@end
@interface NSApplication : NSObject
- (NSMenu *)mainMenu;
@end
static IMP mainOriginal, appleOriginal, addOriginal, submenuOriginal;
static NSMenu *root;
static void add(NSMenu *menu, SEL sel, NSMenuItem *item) {
    ((void (*)(id,SEL,id))addOriginal)(menu,sel,item);
    if (menu==root)
        fprintf(stderr,"root add %s submenu %p\n", [[item title] UTF8String], [item submenu]);
}
static void submenu(NSMenuItem *item, SEL sel, NSMenu *menu) {
    const char *title = [ [item title] UTF8String];
    const char *mt = [[menu title] UTF8String];
    if ((title && __builtin_strcmp(title,"Apple Menu")==0) ||
        (mt && __builtin_strcmp(mt,"Apple Menu")==0))
        fprintf(stderr,"set submenu item %s menu %p title %s count %ld\n",title,menu,mt,[menu numberOfItems]);
    ((void (*)(id,SEL,id))submenuOriginal)(item,sel,menu);
}
static void inspect(const char *kind, NSMenu *menu) {
    fprintf(stderr, "%s %p count=%ld title=%s\n", kind, menu, [menu numberOfItems], [[menu title] UTF8String]);
    for (long i=0; i<[menu numberOfItems] && i<16; ++i) {
        NSMenuItem *item=[menu itemAtIndex:i];
        NSMenu *submenu=[item submenu];
        fprintf(stderr, "  %s submenu=%p count=%ld\n", [[item title] UTF8String], submenu, [submenu numberOfItems]);
        if ([item action]) fprintf(stderr,"    action=%s target=%s\n",sel_getName([item action]),[item target] ? object_getClassName([item target]) : "responder chain");
    }
}
extern char _dispatch_main_q;
extern uint64_t dispatch_time(uint64_t, int64_t);
extern void dispatch_async_f(void *, void *, void (*)(void *));
static void invokeAbout(void *context) {
    NSMenuItem *item = [(NSMenu *)context itemAtIndex:0];
    fprintf(stderr,"invoking About Sublime Text\n");
    ((void (*)(id,SEL,id))objc_msgSend)([item target], [item action], item);
}
static NSMenu *savedAppleMenu;
static IMP sendOriginal;
static void sendEvent(NSApplication *app, SEL sel, id event) {
    ((void (*)(id,SEL,id))sendOriginal)(app,sel,event);
    long type = ((long (*)(id,SEL))objc_msgSend)(event,sel_registerName("type"));
    if (type==10 && savedAppleMenu) {
        NSMenu *menu=savedAppleMenu;
        savedAppleMenu=0;
        invokeAbout(menu);
    }
}
static void apple(NSApplication *app, SEL sel, NSMenu *menu) {
    inspect("apple",menu);
    savedAppleMenu=menu;
    inspect("current main",[app mainMenu]);
    ((void (*)(id,SEL,id))appleOriginal)(app,sel,menu);
}
static void mainMenu(NSApplication *app, SEL sel, NSMenu *menu) {
    inspect("new main", menu);
    root=menu;
    ((void (*)(id,SEL,id))mainOriginal)(app,sel,menu);
}
__attribute__((constructor)) static void install(void) {
    Class cls=objc_getClass("NSApplication");
    Method method=class_getInstanceMethod(cls,sel_registerName("setAppleMenu:"));
    appleOriginal=method_setImplementation(method,(IMP)apple);
    method=class_getInstanceMethod(cls,sel_registerName("sendEvent:"));
    sendOriginal=method_setImplementation(method,(IMP)sendEvent);
    method=class_getInstanceMethod(cls,sel_registerName("setMainMenu:"));
    mainOriginal=method_setImplementation(method,(IMP)mainMenu);
    method=class_getInstanceMethod(objc_getClass("NSMenu"),sel_registerName("addItem:"));
    addOriginal=method_setImplementation(method,(IMP)add);
    method=class_getInstanceMethod(objc_getClass("NSMenuItem"),sel_registerName("setSubmenu:"));
    submenuOriginal=method_setImplementation(method,(IMP)submenu);
}
