"""Saves what a window of a running process shows (PrintWindow, full content) as a PNG (diagnostics).

usage: winshot.py PROCESS_NAME WINDOW_CLASS OUT.png
"""
import ctypes
import ctypes.wintypes as wt
import sys

from PIL import Image

sys.path.insert(0, __file__.rsplit('\\', 1)[0].rsplit('/', 1)[0])
from memdump import pid_of  # noqa: E402

u32 = ctypes.WinDLL('user32')
g32 = ctypes.WinDLL('gdi32')
u32.GetDC.restype = ctypes.c_void_p
g32.CreateCompatibleDC.restype = ctypes.c_void_p
g32.CreateCompatibleBitmap.restype = ctypes.c_void_p
g32.CreateCompatibleDC.argtypes = [ctypes.c_void_p]
g32.CreateCompatibleBitmap.argtypes = [ctypes.c_void_p, ctypes.c_int, ctypes.c_int]
g32.SelectObject.argtypes = [ctypes.c_void_p, ctypes.c_void_p]
g32.GetBitmapBits.argtypes = [ctypes.c_void_p, ctypes.c_long, ctypes.c_void_p]
u32.PrintWindow.argtypes = [wt.HWND, ctypes.c_void_p, wt.UINT]
PW_RENDERFULLCONTENT = 2


def find(pid, cls):
    found = []
    WNDENUM = ctypes.WINFUNCTYPE(wt.BOOL, wt.HWND, wt.LPARAM)

    def check(h, _):
        p = wt.DWORD()
        u32.GetWindowThreadProcessId(h, ctypes.byref(p))
        name = ctypes.create_unicode_buffer(128)
        u32.GetClassNameW(h, name, 128)
        if p.value == pid and name.value == cls:
            found.append(h)
        return True
    cb = WNDENUM(check)
    u32.EnumWindows(cb, 0)
    for top in list(found) or []:
        pass
    tops = []
    u32.EnumWindows(WNDENUM(lambda h, _: tops.append(h) or True), 0)
    for t in tops:
        u32.EnumChildWindows(t, cb, 0)
    return found


def main():
    proc, cls, out = sys.argv[1:4]
    pid = pid_of(proc)
    hs = find(pid, cls) if pid else []
    if not hs:
        sys.exit('no %s window' % cls)
    h = hs[0]
    r = wt.RECT()
    u32.GetClientRect(h, ctypes.byref(r))
    w, ht = r.right, r.bottom
    sdc = u32.GetDC(None)
    dc = g32.CreateCompatibleDC(sdc)
    bmp = g32.CreateCompatibleBitmap(sdc, w, ht)
    g32.SelectObject(dc, bmp)
    ok = u32.PrintWindow(h, dc, PW_RENDERFULLCONTENT | 1)
    buf = ctypes.create_string_buffer(w * ht * 4)
    g32.GetBitmapBits(bmp, w * ht * 4, buf)
    Image.frombuffer('RGBX', (w, ht), buf.raw, 'raw', 'BGRX', 0, 1).convert('RGB').save(out)
    print('window %x %dx%d PrintWindow=%d -> %s' % (h, w, ht, ok, out))


if __name__ == '__main__':
    main()
