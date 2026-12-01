#include <CoreGraphics/CoreGraphics.h>
#include <stdio.h>
extern FILE *probe_fopen(const char *, const char *) __asm("_fopen");
extern size_t probe_fwrite(const void *, size_t, size_t, FILE *) __asm("_fwrite");
extern int probe_fclose(FILE *) __asm("_fclose");

static void dumpPixels(CGImageRef image, const char *kind, int index)
{
    if (!image || CGImageGetWidth(image) != 800 || CGImageGetHeight(image) != 600)
        return;
    CFDataRef data = CGDataProviderCopyData(CGImageGetDataProvider(image));
    if (!data)
        return;
    char path[140];
    snprintf(path, sizeof(path), "/Volumes/SystemRoot/tmp/sublime-%s-%d.bgra", kind, index);
    FILE *file = probe_fopen(path, "wb");
    if (file) {
        probe_fwrite(CFDataGetBytePtr(data), 1, CFDataGetLength(data), file);
        probe_fclose(file);
    }
    fprintf(stderr, "dump %s flags %lx stride %zu\n", path,
            (unsigned long)CGImageGetBitmapInfo(image), CGImageGetBytesPerRow(image));
    CFRelease(data);
}

static void inspectDraw(CGContextRef context, CGRect rect, CGImageRef image)
{
    static int remaining = 12;
    if (remaining-- > 0) {
        fprintf(stderr, "draw image %p %zux%zu context %p %zux%zu rect %g,%g %gx%g\n",
                image, image ? CGImageGetWidth(image) : 0, image ? CGImageGetHeight(image) : 0,
                context, context ? CGBitmapContextGetWidth(context) : 0,
                context ? CGBitmapContextGetHeight(context) : 0,
                rect.origin.x, rect.origin.y, rect.size.width, rect.size.height);
        dumpPixels(image, "draw", remaining);
        if (image) {
            CFDataRef data = CGDataProviderCopyData(CGImageGetDataProvider(image));
            if (data) {
                const UInt8 *p = CFDataGetBytePtr(data);
                CFIndex size = CFDataGetLength(data);
                if (size >= 4)
                    fprintf(stderr, "image %ld bytes starts %02x%02x%02x%02x\n", size, p[0], p[1], p[2], p[3]);
                CFRelease(data);
            }
        }
    }
    CGContextDrawImage(context, rect, image);
}

__attribute__((used, section("__DATA,__interpose")))
static const void *interposition[] = {inspectDraw, CGContextDrawImage};

#include <objc/runtime.h>
static IMP previousSetContents;
static IMP previousRender;
static IMP previousSetLayer;
static IMP previousSetWantsLayer;
static void inspectSetContents(id object, SEL sel, id contents)
{
    static int remaining = 10;
    if (remaining-- > 0) {
        dumpPixels((CGImageRef)contents, "layer", remaining);
        fprintf(stderr, "layer %s %p contents %p\n", object_getClassName(object), object, contents);
    }
    ((void (*)(id, SEL, id))previousSetContents)(object, sel, contents);
}
static void inspectRender(id object, SEL sel)
{
    static int remaining = 10;
    if (remaining-- > 0)
        fprintf(stderr, "renderer %s %p\n", object_getClassName(object), object);
    ((void (*)(id, SEL))previousRender)(object, sel);
}
static void inspectSetLayer(id object, SEL sel, id layer)
{
    fprintf(stderr, "view %s setLayer %p\n", object_getClassName(object), layer);
    ((void (*)(id, SEL, id))previousSetLayer)(object, sel, layer);
}
static void inspectSetWantsLayer(id object, SEL sel, BOOL enabled)
{
    fprintf(stderr, "view %s wantsLayer %d\n", object_getClassName(object), enabled);
    ((void (*)(id, SEL, BOOL))previousSetWantsLayer)(object, sel, enabled);
}
static IMP replace(const char *className, const char *selector, IMP next)
{
    Method method = class_getInstanceMethod(objc_getClass(className), sel_registerName(selector));
    return method ? method_setImplementation(method, next) : 0;
}
__attribute__((constructor)) static void installDrawProbe(void)
{
    previousSetContents = replace("CALayer", "setContents:", (IMP)inspectSetContents);
    previousRender = replace("CALayerContext", "render", (IMP)inspectRender);
    previousSetLayer = replace("NSView", "setLayer:", (IMP)inspectSetLayer);
    previousSetWantsLayer = replace("NSView", "setWantsLayer:", (IMP)inspectSetWantsLayer);
}
