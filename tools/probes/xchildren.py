import ctypes as c
import sys
x = c.CDLL("libX11.so.6")
x.XOpenDisplay.argtypes = [c.c_char_p]
x.XOpenDisplay.restype = c.c_void_p
d = x.XOpenDisplay(None)
x.XQueryTree.argtypes = [c.c_void_p, c.c_ulong, c.POINTER(c.c_ulong),
                         c.POINTER(c.c_ulong), c.POINTER(c.POINTER(c.c_ulong)), c.POINTER(c.c_uint)]
root, parent = c.c_ulong(), c.c_ulong()
children = c.POINTER(c.c_ulong)()
count = c.c_uint()
window = int(sys.argv[1], 16)
if x.XQueryTree(d, window, c.byref(root), c.byref(parent), c.byref(children), c.byref(count)):
    print(*(hex(children[i]) for i in range(count.value)))
