import ctypes as c
import subprocess
import sys
import time

window = int(sys.argv[1], 16)
props = subprocess.check_output(["xprop", "-id", hex(window), "WM_NAME", "WM_CLASS"], text=True)
assert 'darling-sublime-signal-check.txt' in props and '"sublime_text"' in props

x = c.CDLL("libX11.so.6")
x.XOpenDisplay.argtypes = [c.c_char_p]
x.XOpenDisplay.restype = c.c_void_p
x.XDefaultRootWindow.argtypes = [c.c_void_p]
x.XDefaultRootWindow.restype = c.c_ulong
x.XStringToKeysym.argtypes = [c.c_char_p]
x.XStringToKeysym.restype = c.c_ulong
x.XKeysymToKeycode.argtypes = [c.c_void_p, c.c_ulong]
x.XKeysymToKeycode.restype = c.c_ubyte
x.XSendEvent.argtypes = [c.c_void_p, c.c_ulong, c.c_int, c.c_long, c.c_void_p]
x.XFlush.argtypes = [c.c_void_p]

class KeyEvent(c.Structure):
    _fields_ = [
        ("type", c.c_int), ("serial", c.c_ulong), ("synthetic", c.c_int),
        ("display", c.c_void_p), ("window", c.c_ulong), ("root", c.c_ulong),
        ("child", c.c_ulong), ("time", c.c_ulong), ("x", c.c_int), ("y", c.c_int),
        ("xroot", c.c_int), ("yroot", c.c_int), ("state", c.c_uint),
        ("keycode", c.c_uint), ("same_screen", c.c_int),
    ]

class Event(c.Union):
    _fields_ = [("key", KeyEvent), ("padding", c.c_long * 24)]

display = x.XOpenDisplay(None)
assert display
root = x.XDefaultRootWindow(display)

xt = c.CDLL("libXtst.so.6")
xt.XTestFakeMotionEvent.argtypes = [c.c_void_p, c.c_int, c.c_int, c.c_int, c.c_ulong]
xt.XTestFakeButtonEvent.argtypes = [c.c_void_p, c.c_uint, c.c_int, c.c_ulong]
x.XTranslateCoordinates.argtypes = [c.c_void_p,c.c_ulong,c.c_ulong,c.c_int,c.c_int,
                                    c.POINTER(c.c_int),c.POINTER(c.c_int),c.POINTER(c.c_ulong)]
xx, yy, child = c.c_int(), c.c_int(), c.c_ulong()
assert x.XTranslateCoordinates(display,window,root,32,12,c.byref(xx),c.byref(yy),c.byref(child))
xt.XTestFakeMotionEvent(display,-1,xx,yy,0)
xt.XTestFakeButtonEvent(display,1,1,0)
xt.XTestFakeButtonEvent(display,1,0,100)
x.XFlush(display)
