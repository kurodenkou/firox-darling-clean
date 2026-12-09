#include <stdlib.h>
#include <stdio.h>  // for fprintf(stderr, "unimplemented")

#include <pthread.h>

#include <OpenGL/OpenGL.h>
#include <OpenGL/CGLInternal.h>
#include <CoreFoundation/CFDictionary.h>
#include <pthread.h>

// Try to get the right (generic) type definitions.
// In particular, we really want EGLNativeDisplayType to be void *,
// not int as it is if __APPLE__ is defined.
#undef APPLE
#undef __APPLE__

#define __unix__
#define EGL_NO_X11

#include <EGL/egl.h>

#define APPLE
#define __APPLE__

static EGLDisplay display;

static EGLConfig config;
static int num_config;
static unsigned int display_platform;

static EGLint const attribute_list[] = {
    EGL_RENDERABLE_TYPE, EGL_OPENGL_BIT,
    EGL_RED_SIZE, 1,
    EGL_GREEN_SIZE, 1,
    EGL_BLUE_SIZE, 1,
    EGL_NONE
};

struct _CGLDisplay
{
    EGLDisplay display;
    EGLConfig config;
    int num_config;
};

static CFMutableDictionaryRef g_displays;
static pthread_mutex_t g_displaysMutex = PTHREAD_MUTEX_INITIALIZER;
static pthread_mutex_t binding_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t binding_changed = PTHREAD_COND_INITIALIZER;

struct _CGLContextObj {
    CGLPixelFormatObj pixel_format;
    GLuint retain_count;
    pthread_mutex_t lock;
    EGLContext egl_context;
    EGLSurface egl_surface;
    bool attached_binding;
    // EGL has no function for getting the current swap interval,
    // so we need to save the last set value. The default is 1.
    int swap_interval;
};

struct _CGLPixelFormatObj {
    GLuint retain_count;
    CGLPixelFormatAttribute *attributes;
};

static inline int attribute_has_argument(CGLPixelFormatAttribute attr) {
    switch (attr) {
    case kCGLPFAAuxBuffers:
    case kCGLPFAColorSize:
    case kCGLPFAAlphaSize:
    case kCGLPFADepthSize:
    case kCGLPFAStencilSize:
    case kCGLPFAAccumSize:
    case kCGLPFARendererID:
    case kCGLPFADisplayMask:
    case kCGLPFASampleBuffers:
    case kCGLPFASamples:
    case kCGLPFAOpenGLProfile:
        return 1;
    default:
        return 0;
   }
}

__attribute__((constructor))
static void _CGLInitialize(void)
{
    g_displays = CFDictionaryCreateMutable(NULL, 0, NULL, NULL);
}

static int attributes_count(const CGLPixelFormatAttribute *attrs) {
    int result;
    for (result = 0; attrs[result] != 0; result++) {
        if (attribute_has_argument(attrs[result])) {
            result++;
        }
    }
    return result;
}

static CGLError registerNativeDisplay(void *native_display, unsigned int platform) {
    // NSDisplay opens an X11 connection per thread. The CGL contexts and
    // drawables created here must all stay on the same EGL display.
    pthread_mutex_lock(&g_displaysMutex);
    CGLError result = kCGLNoError;
    if (display == EGL_NO_DISPLAY) {
        const EGLDisplay candidate = platform
            ? eglGetPlatformDisplay(platform, native_display, NULL)
            : eglGetDisplay(native_display);
        const EGLint wayland_attributes[] = {
            EGL_SURFACE_TYPE, EGL_WINDOW_BIT,
            EGL_RENDERABLE_TYPE, EGL_OPENGL_BIT,
            EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8,
            EGL_ALPHA_SIZE, 8, EGL_NONE,
        };
        const EGLint *attributes = platform ? wayland_attributes : attribute_list;
        if (candidate == EGL_NO_DISPLAY || !eglInitialize(candidate, NULL, NULL)) {
            result = kCGLBadConnection;
        } else if (!eglChooseConfig(candidate, attributes, &config, 1, &num_config) || !num_config) {
            result = kCGLBadPixelFormat;
        } else {
            display = candidate;
            display_platform = platform;
        }
    } else if (display_platform != platform) {
        result = kCGLBadConnection;
    }
    pthread_mutex_unlock(&g_displaysMutex);
    if (result == kCGLNoError && !eglBindAPI(EGL_OPENGL_API))
        return kCGLBadState;
    return result;
}

CGLError CGLRegisterNativeDisplay(void *native_display) {
    return registerNativeDisplay(native_display, 0);
}

CGLError CGLRegisterNativeDisplayForPlatform(void *native_display, unsigned int platform) {
    if (!native_display || !platform)
        return kCGLBadConnection;
    return registerNativeDisplay(native_display, platform);
}

static struct _CGLDisplay* getCGLDisplay(CGSConnectionID cid)
{
    struct _CGLDisplay* rv;

    pthread_mutex_lock(&g_displaysMutex);
    rv = (struct _CGLDisplay*) CFDictionaryGetValue(g_displays, (const void*)(unsigned long) cid);
    pthread_mutex_unlock(&g_displaysMutex);

    if (!rv)
    {
        EGLDisplay disp = eglGetDisplay(_CGSNativeDisplay(cid));
        if (disp == EGL_NO_DISPLAY)
            return NULL;

        rv = (struct _CGLDisplay*) malloc(sizeof(*rv));
        rv->display = disp;

        eglInitialize(rv->display, NULL, NULL);
        eglChooseConfig(rv->display, attribute_list, &rv->config, 1, &rv->num_config);

        eglBindAPI(EGL_OPENGL_API);

        pthread_mutex_lock(&g_displaysMutex);
        CFDictionaryAddValue(g_displays, (const void*)(unsigned long) cid, rv);
        pthread_mutex_unlock(&g_displaysMutex);
    }

    return rv;
}

CGLError CGLSetSurface(CGLContextObj gl, CGSConnectionID cid, CGSWindowID wid, CGSSurfaceID sid)
{
    struct _CGLDisplay* disp = getCGLDisplay(cid);
    if (!disp)
        return kCGLBadConnection;

    EGLNativeWindowType window;
    if (sid)
        window = (EGLNativeWindowType) _CGSNativeWindowForSurfaceID(cid, wid, sid);
    else
        window = (EGLNativeWindowType) _CGSNativeWindowForID(cid, wid);

    if (!window)
        return kCGLBadWindow;

    gl->egl_surface = eglCreateWindowSurface(disp->display, disp->config, window, NULL);
    if (gl->egl_surface == EGL_NO_SURFACE)
        return kCGLBadState;
    return kCGLNoError;
}

CGLWindowRef CGLGetWindow(void *native_window) {

    EGLNativeWindowType window = (EGLNativeWindowType) native_window;
    EGLSurface surface = eglCreateWindowSurface(display, config, window, NULL);

    if (surface == EGL_NO_SURFACE) {
        return NULL;
    }

    return (CGLWindowRef) surface;
}

CGL_EXPORT void CGLDestroyWindow(CGLWindowRef window) {
    eglDestroySurface(display, (EGLSurface) window);
}

static pthread_key_t current_context_key;

static void make_key() {
    pthread_key_create(&current_context_key, NULL);
}

static pthread_key_t get_current_context_key() {
    static pthread_once_t key_once = PTHREAD_ONCE_INIT;
    pthread_once(&key_once, make_key);
    return current_context_key;
}

CGLContextObj CGLGetCurrentContext(void) {
    pthread_key_t key = get_current_context_key();
    return pthread_getspecific(key);
}

static CGLError cgl_error_for_binding(EGLint error) {
    if (getenv("DARLING_CGL_DEBUG"))
        fprintf(stderr, "CGLSetCurrentContext: eglMakeCurrent failed (EGL error %#x)\n", error);

    switch (error) {
    case EGL_BAD_CONTEXT:
        return kCGLBadContext;
    case EGL_BAD_SURFACE:
    case EGL_BAD_CURRENT_SURFACE:
        return kCGLBadDrawable;
    case EGL_BAD_DISPLAY:
        return kCGLBadDisplay;
    case EGL_BAD_MATCH:
        return kCGLBadMatch;
    default:
        return kCGLBadState;
    }
}

static CGLError set_current_context(CGLContextObj context, bool attaching, EGLSurface window) {
    CGLContextObj previous = CGLGetCurrentContext();
    pthread_mutex_lock(&binding_lock);

    // A layer draw binds the context before rendering and restores the previous
    // binding when done. A client may set the same context current before
    // taking its CGL lock. Wait for the draw to finish in that case.
    // The draw itself must never wait for a client that still needs its lock.
    while (!attaching && context && context != previous && context->attached_binding)
        pthread_cond_wait(&binding_changed, &binding_lock);

    EGLSurface surface = EGL_NO_SURFACE;
    if (context)
        surface = attaching ? window : context->egl_surface;
    EGLContext egl_context = context ? context->egl_context : EGL_NO_CONTEXT;
    if (!eglMakeCurrent(display, surface, surface, egl_context)) {
        EGLint error = eglGetError();
        pthread_mutex_unlock(&binding_lock);
        return cgl_error_for_binding(error);
    }

    if (context && attaching) {
        context->egl_surface = window;
        context->attached_binding = true;
    }
    if (previous && previous != context && previous->attached_binding) {
        previous->attached_binding = false;
        pthread_cond_broadcast(&binding_changed);
    }
    if (display_platform && context && surface != EGL_NO_SURFACE)
        eglSwapInterval(display, context->swap_interval);
    pthread_setspecific(get_current_context_key(), context);
    pthread_mutex_unlock(&binding_lock);
    return kCGLNoError;
}

CGLError CGLSetCurrentContext(CGLContextObj context) {
    return set_current_context(context, false, EGL_NO_SURFACE);
}

CGLWindowRef CGLContextGetWindow(CGLContextObj context) {
    pthread_mutex_lock(&binding_lock);
    CGLWindowRef window = context ? (CGLWindowRef)context->egl_surface : NULL;
    pthread_mutex_unlock(&binding_lock);
    return window;
}

CGLError CGLContextMakeCurrentAndAttachToWindow(CGLContextObj context, CGLWindowRef window) {
    if (!context)
        return kCGLBadContext;
    return set_current_context(context, true, (EGLSurface)window);
}

CGLError CGLChoosePixelFormat(
    const CGLPixelFormatAttribute *attrs,
    CGLPixelFormatObj *result,
    GLint *number_of_screens
) {
    CGLPixelFormatObj format = malloc(sizeof(struct _CGLPixelFormatObj));
    int count = attributes_count(attrs);

    format->retain_count = 1;
    if (!format)
        return kCGLBadAlloc;
    format->attributes = malloc(sizeof(CGLPixelFormatAttribute) * (count + 1));
    if (!format->attributes) {
        free(format);
        return kCGLBadAlloc;
    }
    for (int i = 0; i <= count; i++) {
        format->attributes[i] = attrs[i];
    }

    *result = format;
    *number_of_screens = 1;

    return kCGLNoError;
}

CGLError CGLDescribePixelFormat(
    CGLPixelFormatObj format,
    GLint sreen_num,
    CGLPixelFormatAttribute attr,
    GLint *value
) {
    for (int i = 0; format->attributes[i] != 0; i++) {
        int has_arg = attribute_has_argument(format->attributes[i]);

        if (format->attributes[i] == attr) {
            if (has_arg) {
                *value = format->attributes[i + 1];
            } else {
                *value = 1;
            }
            return kCGLNoError;
        }

        if (has_arg) {
            i++;
        }
    }

    *value = 0;
    return kCGLNoError;
}

CGLPixelFormatObj CGLRetainPixelFormat(CGLPixelFormatObj format) {
    if (format == NULL) {
        return NULL;
    }

    format->retain_count++;
    return format;
}

void CGLReleasePixelFormat(CGLPixelFormatObj format) {
    if (format == NULL) {
        return;
    }

    format->retain_count--;

    if (format->retain_count == 0) {
        free(format->attributes);
        free(format);
    }
}

CGLError CGLDestroyPixelFormat(CGLPixelFormatObj pixelFormat) {
    CGLReleasePixelFormat(pixelFormat);
    return kCGLNoError;
}

GLuint CGLGetPixelFormatRetainCount(CGLPixelFormatObj pixelFormat) {
    return pixelFormat->retain_count;
}

CGLError CGLCreateContext(CGLPixelFormatObj pixelFormat, CGLContextObj share, CGLContextObj *resultp) {
    if (!resultp)
        return kCGLBadAddress;
    *resultp = NULL;

    GLint profile = 0;
    if (pixelFormat)
        CGLDescribePixelFormat(pixelFormat, 0, kCGLPFAOpenGLProfile, &profile);

    EGLint core_attributes[] = {
        EGL_CONTEXT_MAJOR_VERSION, 0,
        EGL_CONTEXT_MINOR_VERSION, 0,
        EGL_CONTEXT_OPENGL_PROFILE_MASK, EGL_CONTEXT_OPENGL_CORE_PROFILE_BIT,
        EGL_NONE
    };
    const EGLint *attributes_list = NULL;
    switch (profile) {
    case 0:
    case kCGLOGLPVersion_Legacy:
        break;
    case kCGLOGLPVersion_3_2_Core:
    case kCGLOGLPVersion_4_1_Core:
        core_attributes[1] = profile == kCGLOGLPVersion_3_2_Core ? 3 : 4;
        core_attributes[3] = profile == kCGLOGLPVersion_3_2_Core ? 2 : 1;
        attributes_list = core_attributes;
        break;
    default:
        return kCGLBadPixelFormat;
    }

    // EGL's client API binding is per-thread. VLC creates its playback
    // context on a different thread from the display registration.
    if (!eglBindAPI(EGL_OPENGL_API)) {
        return kCGLBadContext;
    }

    EGLContext egl_share = EGL_NO_CONTEXT;
    if (share != NULL) {
        egl_share = share->egl_context;
    }
    EGLContext egl_context = eglCreateContext(display, config, egl_share, attributes_list);

    if (egl_context == EGL_NO_CONTEXT) {
        return kCGLBadContext;
    }

    CGLContextObj context = malloc(sizeof(struct _CGLContextObj));
    if (!context) {
        eglDestroyContext(display, egl_context);
        return kCGLBadAlloc;
    }

    // AppKit can redraw a view on the thread that already owns its context.
    pthread_mutexattr_t attributes;
    int error = pthread_mutexattr_init(&attributes);
    if (!error) {
        error = pthread_mutexattr_settype(&attributes, PTHREAD_MUTEX_RECURSIVE);
        if (!error)
            error = pthread_mutex_init(&context->lock, &attributes);
        pthread_mutexattr_destroy(&attributes);
    }
    if (error) {
        free(context);
        eglDestroyContext(display, egl_context);
        return kCGLBadAlloc;
    }

    context->retain_count = 1;
    context->pixel_format = CGLRetainPixelFormat(pixelFormat);
    context->egl_context = egl_context;
    context->egl_surface = EGL_NO_SURFACE;
    context->attached_binding = false;
    context->swap_interval = display_platform ? 0 : 1;

    *resultp = context;

    return kCGLNoError;
}

CGLPixelFormatObj CGLGetPixelFormat(CGLContextObj context) {
    return context ? context->pixel_format : NULL;
}

CGLContextObj CGLRetainContext(CGLContextObj context) {
    if (context == NULL) {
        return NULL;
    }

    context->retain_count++;
    return context;
}

void CGLReleaseContext(CGLContextObj context) {
    if (context == NULL) {
        return;
    }

    context->retain_count--;

    if (context->retain_count != 0) {
        return;
    }

    if (CGLGetCurrentContext() == context) {
        CGLSetCurrentContext(NULL);
    }

    pthread_mutex_destroy(&(context->lock));

    eglDestroyContext(display, context->egl_context);
    CGLReleasePixelFormat(context->pixel_format);

    free(context);
}

GLuint CGLGetContextRetainCount(CGLContextObj context) {
    if (context == NULL) {
        return 0;
    }

    return context->retain_count;
}

CGLError CGLDestroyContext(CGLContextObj context) {
    CGLReleaseContext(context);

    return kCGLNoError;
}

CGLError CGLLockContext(CGLContextObj context) {
    if (!context)
        return kCGLBadContext;
    return pthread_mutex_lock(&context->lock) == 0 ? kCGLNoError : kCGLBadState;
}

CGLError CGLUnlockContext(CGLContextObj context) {
    if (!context)
        return kCGLBadContext;
    return pthread_mutex_unlock(&context->lock) == 0 ? kCGLNoError : kCGLBadState;
}

CGLError CGLFlushDrawable(CGLContextObj context) {
    if (!context)
        return kCGLBadContext;
    if (context->egl_surface == EGL_NO_SURFACE)
        return kCGLBadDrawable;
    return eglSwapBuffers(display, context->egl_surface) ? kCGLNoError : kCGLBadState;
}

CGLError CGLSetParameter(CGLContextObj context, CGLContextParameter parameter, const GLint *value) {
    if (!value)
        return kCGLBadAddress;

    if (parameter == kCGLCPSwapInterval)
    {
        GLint v = *value;
        EGLBoolean success = eglSwapInterval(display, v);
        if (success)
            context->swap_interval = v;
        return success ? kCGLNoError : kCGLBadValue;
    }
    fprintf(stderr, "CGLSetParameter unimplemented for parameter %d\n", parameter);
    return kCGLNoError;
}

CGLError CGLGetParameter(CGLContextObj context, CGLContextParameter parameter, GLint *value) {
    if (!value)
        return kCGLBadAddress;

    if (parameter == kCGLCPSwapInterval)
    {
        *value = context->swap_interval;
        return kCGLNoError;
    }
    fprintf(stderr, "CGLGetParameter unimplemented for parameter %d\n", parameter);
    return kCGLNoError;
}

CGLError CGLDescribeRenderer(CGLRendererInfoObj rend, GLint rend_num, CGLRendererProperty prop, GLint *value) {
    return kCGLNoError;
}

CGLError CGLQueryRendererInfo(GLuint display_mask, CGLRendererInfoObj *rend, GLint *nrend) {
    return kCGLNoError;
}

CGLError CGLDestroyRendererInfo(CGLRendererInfoObj rend) {
    return kCGLNoError;
}

const char *CGLErrorString(CGLError error) {
    static const char *const messages[] = {
        [kCGLBadAttribute - kCGLBadAttribute] = "invalid pixel format attribute",
        [kCGLBadProperty - kCGLBadAttribute] = "invalid renderer property",
        [kCGLBadPixelFormat - kCGLBadAttribute] = "invalid pixel format",
        [kCGLBadRendererInfo - kCGLBadAttribute] = "invalid renderer information",
        [kCGLBadContext - kCGLBadAttribute] = "invalid context",
        [kCGLBadDrawable - kCGLBadAttribute] = "invalid drawable",
        [kCGLBadDisplay - kCGLBadAttribute] = "invalid display",
        [kCGLBadState - kCGLBadAttribute] = "invalid state",
        [kCGLBadValue - kCGLBadAttribute] = "invalid value",
        [kCGLBadMatch - kCGLBadAttribute] = "invalid parameter combination",
        [kCGLBadEnumeration - kCGLBadAttribute] = "invalid enumeration",
        [kCGLBadOffScreen - kCGLBadAttribute] = "invalid offscreen drawable",
        [kCGLBadFullScreen - kCGLBadAttribute] = "invalid fullscreen drawable",
        [kCGLBadWindow - kCGLBadAttribute] = "invalid window",
        [kCGLBadAddress - kCGLBadAttribute] = "invalid address",
        [kCGLBadCodeModule - kCGLBadAttribute] = "invalid code module",
        [kCGLBadAlloc - kCGLBadAttribute] = "allocation failed",
        [kCGLBadConnection - kCGLBadAttribute] = "invalid connection",
    };

    if (error == kCGLNoError)
        return "no error";
    if (error >= kCGLBadAttribute && error <= kCGLBadConnection)
        return messages[error - kCGLBadAttribute];
    return "unknown CGL error";
}
