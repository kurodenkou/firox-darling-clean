#pragma once
#include <objc/objc.h>
__BOXARM_BEGIN
struct objc_super {
    __unsafe_unretained id receiver;
    __unsafe_unretained Class super_class;
};
/* Declared without a prototype: cast to the method's type before calling. */
void objc_msgSend(void);
void objc_msgSendSuper(void);
void _objc_msgForward(void);
__BOXARM_END
