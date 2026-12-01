import ctypes as c
import subprocess
import sys
import time

window = int(sys.argv[1], 16)
props = subprocess.check_output(["xprop", "-id", hex(window), "WM_NAME", "WM_CLASS"], text=True)
assert 'darling-sublime-typing-check.txt' in props and '"sublime_text"' in props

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

def key(name, modifiers=0):
    code = x.XKeysymToKeycode(display, x.XStringToKeysym(name.encode()))
    assert code
    for event_type, mask in ((2, 1), (3, 2)):
        event = Event()
        event.key = KeyEvent(event_type, 0, 1, display, window, root,
                             0, 0, 60, 65, 60, 65, modifiers, code, 1)
        assert x.XSendEvent(display, window, 0, mask, c.byref(event))
        x.XFlush(display)
        time.sleep(0.008)

for ch in "thequickbrownfoxjumpsoverthelazydog" * 20: key(ch)
key("s", 1 << 6)
