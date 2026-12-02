#!/usr/bin/env python3
"""Ask an X11 window to close, the way a window manager's close button does: a WM_DELETE_WINDOW
client message. The app decides what happens (Label asks about unsaved work first), unlike killing
it. Used by the end-to-end tests on Linux, where WSLg's window manager has no client list for
wmctrl. Standard library only (ctypes and libX11).

Usage: x11-close.py <window id>
       x11-close.py --prepare

--prepare creates the window-manager atoms (WM_PROTOCOLS, WM_DELETE_WINDOW...) on an X server that
has no window manager (Xvfb). JUCE only looks these up if they already exist when the app starts,
so without them it ignores every close request. Run it once on a server started with -noreset
(else the server forgets its atoms whenever its last client leaves, e.g. between test suites).
"""
import ctypes
import ctypes.util
import sys


class XClientMessageEvent(ctypes.Structure):
    _fields_ = [
        ("type", ctypes.c_int),
        ("serial", ctypes.c_ulong),
        ("send_event", ctypes.c_int),
        ("display", ctypes.c_void_p),
        ("window", ctypes.c_ulong),
        ("message_type", ctypes.c_ulong),
        ("format", ctypes.c_int),
        ("data", ctypes.c_long * 5),
    ]


class XEvent(ctypes.Union):
    _fields_ = [("xclient", XClientMessageEvent), ("pad", ctypes.c_long * 24)]


# Looked up by JUCE (juce_XWindowSystem_linux.cpp) only if they exist.
WM_ATOMS = [b"WM_PROTOCOLS", b"WM_DELETE_WINDOW", b"WM_TAKE_FOCUS", b"_NET_WM_PING", b"WM_STATE", b"WM_CHANGE_STATE"]


def main() -> int:
    prepare = sys.argv[1:] == ["--prepare"]
    window = 0 if prepare else int(sys.argv[1], 0)
    x11 = ctypes.CDLL(ctypes.util.find_library("X11") or "libX11.so.6")
    x11.XOpenDisplay.restype = ctypes.c_void_p
    x11.XOpenDisplay.argtypes = [ctypes.c_char_p]
    x11.XInternAtom.restype = ctypes.c_ulong
    x11.XInternAtom.argtypes = [ctypes.c_void_p, ctypes.c_char_p, ctypes.c_int]
    x11.XSendEvent.argtypes = [ctypes.c_void_p, ctypes.c_ulong, ctypes.c_int, ctypes.c_long, ctypes.POINTER(XEvent)]
    x11.XFlush.argtypes = [ctypes.c_void_p]
    x11.XCloseDisplay.argtypes = [ctypes.c_void_p]

    display = x11.XOpenDisplay(None)
    if not display:
        print("Can't open the X display (is DISPLAY set?).", file=sys.stderr)
        return 1

    if prepare:
        for name in WM_ATOMS:
            x11.XInternAtom(display, name, 0)
        x11.XFlush(display)
        x11.XCloseDisplay(display)
        return 0

    event = XEvent()
    event.xclient.type = 33  # ClientMessage
    event.xclient.window = window
    event.xclient.message_type = x11.XInternAtom(display, b"WM_PROTOCOLS", 0)
    event.xclient.format = 32
    event.xclient.data[0] = x11.XInternAtom(display, b"WM_DELETE_WINDOW", 0)
    event.xclient.data[1] = 0  # CurrentTime
    sent = x11.XSendEvent(display, window, 0, 0, ctypes.byref(event))
    x11.XFlush(display)
    x11.XCloseDisplay(display)
    return 0 if sent else 1


if __name__ == "__main__":
    sys.exit(main())
