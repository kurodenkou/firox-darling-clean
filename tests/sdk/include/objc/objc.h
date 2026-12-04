#pragma once
#include <_boxarm_sdk.h>
#ifndef __OBJC__
#define __unsafe_unretained /* ownership qualifiers are Objective-C only */
#endif
__BOXARM_BEGIN
typedef struct objc_class *Class;
struct objc_object {
    Class isa;
};
typedef struct objc_object *id;
typedef struct objc_selector *SEL;
typedef void (*IMP)(void); /* OBJC_OLD_DISPATCH_PROTOTYPES=0: cast before calling */
typedef _Bool BOOL;        /* arm64: bool */
#if __has_feature(objc_bool)
#define YES __objc_yes
#define NO __objc_no
#else
#define YES ((BOOL)1)
#define NO ((BOOL)0)
#endif
#ifndef nil
#define nil ((void *)0)
#endif
#ifndef Nil
#define Nil ((void *)0)
#endif
#if __has_feature(objc_arc)
#define OBJC_ARC_UNAVAILABLE __attribute__((unavailable("not available in automatic reference counting mode")))
#else
#define OBJC_ARC_UNAVAILABLE
#endif
#define OBJC_ROOT_CLASS __attribute__((objc_root_class))
const char *sel_getName(SEL sel);
SEL sel_registerName(const char *str);
SEL sel_getUid(const char *str);
BOOL sel_isEqual(SEL lhs, SEL rhs);
const char *object_getClassName(id obj);
id objc_retain(id obj);
void objc_release(id obj);
id objc_autorelease(id obj);
__BOXARM_END
