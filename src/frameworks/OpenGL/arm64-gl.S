// Route the fixed-function OpenGL calls used by Cocotron to the host.
.text
.macro GL_BRIDGE symbol, operation
.globl _\symbol
.p2align 2
_\symbol:
    mov x16, #\operation
    svc #0x8a
    ret
.endmacro

GL_BRIDGE glAlphaFunc, 0
GL_BRIDGE glBindTexture, 1
GL_BRIDGE glBlendFunc, 2
GL_BRIDGE glClear, 3
GL_BRIDGE glClearColor, 4
GL_BRIDGE glColor4f, 5
GL_BRIDGE glCopyTexImage2D, 6
GL_BRIDGE glDepthFunc, 7
GL_BRIDGE glDisable, 8
GL_BRIDGE glDrawArrays, 9
GL_BRIDGE glDrawBuffer, 10
GL_BRIDGE glEnable, 11
GL_BRIDGE glEnableClientState, 12
GL_BRIDGE glFlush, 13
GL_BRIDGE glLoadIdentity, 14
GL_BRIDGE glMatrixMode, 15
GL_BRIDGE glOrtho, 16
GL_BRIDGE glPixelStorei, 17
GL_BRIDGE glPopMatrix, 18
GL_BRIDGE glPushMatrix, 19
GL_BRIDGE glReadBuffer, 20
GL_BRIDGE glRotatef, 21
GL_BRIDGE glScalef, 22
GL_BRIDGE glShadeModel, 23
GL_BRIDGE glTexEnvf, 24
GL_BRIDGE glTexParameteri, 25
GL_BRIDGE glTranslatef, 26
GL_BRIDGE glViewport, 27
GL_BRIDGE glGenTextures, 28
GL_BRIDGE glDeleteTextures, 29
GL_BRIDGE glIsTexture, 30
GL_BRIDGE glGetError, 31
GL_BRIDGE glVertexPointer, 32
GL_BRIDGE glTexCoordPointer, 33
GL_BRIDGE glTexImage2D, 34
