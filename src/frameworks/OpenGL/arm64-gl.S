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
GL_BRIDGE glDepthMask, 35
GL_BRIDGE glDrawElements, 36
GL_BRIDGE glFinish, 37
GL_BRIDGE glGetIntegerv, 38
GL_BRIDGE glGetString, 39
GL_BRIDGE glGetTexLevelParameteriv, 40
GL_BRIDGE glTexParameterf, 41
GL_BRIDGE glTexSubImage2D, 42
GL_BRIDGE glActiveTexture, 43
GL_BRIDGE glAttachShader, 44
GL_BRIDGE glBindBuffer, 45
GL_BRIDGE glCompileShader, 46
GL_BRIDGE glDeleteProgram, 47
GL_BRIDGE glDeleteShader, 48
GL_BRIDGE glEnableVertexAttribArray, 49
GL_BRIDGE glLinkProgram, 50
GL_BRIDGE glUseProgram, 51
GL_BRIDGE glUniform1f, 52
GL_BRIDGE glUniform1i, 53
GL_BRIDGE glUniform2f, 54
GL_BRIDGE glUniform3f, 55
GL_BRIDGE glUniform4f, 56
GL_BRIDGE glCreateShader, 57
GL_BRIDGE glCreateProgram, 58
GL_BRIDGE glGetAttribLocation, 59
GL_BRIDGE glGetUniformLocation, 60
GL_BRIDGE glGetProgramiv, 61
GL_BRIDGE glGetShaderiv, 62
GL_BRIDGE glGetFramebufferAttachmentParameteriv, 63
GL_BRIDGE glGetProgramInfoLog, 64
GL_BRIDGE glGetShaderInfoLog, 65
GL_BRIDGE glGenBuffers, 66
GL_BRIDGE glDeleteBuffers, 67
GL_BRIDGE glBufferData, 68
GL_BRIDGE glBufferSubData, 69
GL_BRIDGE glVertexAttribPointer, 70
GL_BRIDGE glUniform4fv, 71
GL_BRIDGE glUniformMatrix2fv, 72
GL_BRIDGE glUniformMatrix3fv, 73
GL_BRIDGE glUniformMatrix4fv, 74
GL_BRIDGE glShaderSource, 75
GL_BRIDGE glBindFramebuffer, 76
GL_BRIDGE glBindRenderbuffer, 77
GL_BRIDGE glBindVertexArray, 78
GL_BRIDGE glBlendEquation, 79
GL_BRIDGE glBlitFramebuffer, 80
GL_BRIDGE glClearStencil, 81
GL_BRIDGE glDeleteFramebuffers, 82
GL_BRIDGE glDeleteRenderbuffers, 83
GL_BRIDGE glDrawArraysInstanced, 84
GL_BRIDGE glFramebufferRenderbuffer, 85
GL_BRIDGE glGenFramebuffers, 86
GL_BRIDGE glGenRenderbuffers, 87
GL_BRIDGE glGenVertexArrays, 88
GL_BRIDGE glRenderbufferStorage, 89
GL_BRIDGE glScissor, 90
GL_BRIDGE glStencilFunc, 91
GL_BRIDGE glStencilOp, 92
GL_BRIDGE glTexBuffer, 93
GL_BRIDGE glTexStorage2D, 94
GL_BRIDGE glUniform1ui, 95
GL_BRIDGE glDeleteVertexArrays, 96
