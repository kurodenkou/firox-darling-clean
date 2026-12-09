// Route CGL's display initialization to the host EGL library.
.text
.macro EGL_BRIDGE name, operation
.globl _\name
.p2align 2
_\name:
    mov x16, #\operation
    svc #0x86
    ret
.endmacro

EGL_BRIDGE eglGetDisplay, 0
EGL_BRIDGE eglInitialize, 1
EGL_BRIDGE eglChooseConfig, 2
EGL_BRIDGE eglBindAPI, 3
EGL_BRIDGE eglCreateWindowSurface, 4
EGL_BRIDGE eglDestroySurface, 5
EGL_BRIDGE eglCreateContext, 6
EGL_BRIDGE eglDestroyContext, 7
EGL_BRIDGE eglMakeCurrent, 8
EGL_BRIDGE eglSwapBuffers, 9
EGL_BRIDGE eglSwapInterval, 10
EGL_BRIDGE eglGetError, 11
