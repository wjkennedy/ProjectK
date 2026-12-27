#ifndef EMATE_APP_H
#define EMATE_APP_H
#include <X11/Xlib.h>
#include <X11/Xatom.h>
#include <X11/Xutil.h>
#include <X11/keysym.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <stdbool.h>
#include <string.h>
#include <time.h>
#include <poll.h>
#include <signal.h>
#include <errno.h>
#include <unistd.h>
#include <limits.h>
#include <fcntl.h>

static Display *d;
static Window root, win;
static Atom wm_delete;
static int W, H;
#include "../draw.h"
#include "../icons.h"

static inline void app_init(const char *title, int width, int height) {
    d = XOpenDisplay(NULL);
    if (!d) {
        fprintf(stderr, "%s: cannot open DISPLAY\n", title);
        exit(1);
    }
    root = DefaultRootWindow(d);
    initpaint();
    XSetGraphicsExposures(d, gc, False);
    W = width;
    H = height;
    win = XCreateSimpleWindow(d, root, 0, 0, W, H, 0, gray[0], gray[15]);
    XClassHint hint = {(char *)title, "ProjectK"};
    XSetClassHint(d, win, &hint);
    XStoreName(d, win, title);
    wm_delete = XInternAtom(d, "WM_DELETE_WINDOW", False);
    XSetWMProtocols(d, win, &wm_delete, 1);
    unsigned long pid = getpid();
    XChangeProperty(d, win, XInternAtom(d, "_NET_WM_PID", False), XA_CARDINAL, 32, PropModeReplace,
                    (unsigned char *)&pid, 1);
    XSelectInput(d, win,
                 ExposureMask | KeyPressMask | ButtonPressMask | ButtonReleaseMask |
                     PointerMotionMask | StructureNotifyMask | FocusChangeMask);
    canvas = XCreatePixmap(d, root, W, H, DefaultDepth(d, DefaultScreen(d)));
    XMapWindow(d, win);
    XFlush(d);
    signal(SIGCHLD, SIG_IGN);
}
static inline int app_event(XEvent *e) {
    if (e->type == ConfigureNotify && e->xconfigure.window == win &&
        (W != e->xconfigure.width || H != e->xconfigure.height)) {
        W = e->xconfigure.width;
        H = e->xconfigure.height;
        XFreePixmap(d, canvas);
        canvas = XCreatePixmap(d, root, W, H, DefaultDepth(d, DefaultScreen(d)));
    }
    return e->type == ClientMessage &&
           e->xclient.message_type == XInternAtom(d, "WM_PROTOCOLS", False) &&
           (Atom)e->xclient.data.l[0] == wm_delete;
}
static inline void app_begin(void) { read_tint(); rect(0, 0, W, H, 15); }
static inline void app_present(void) {
    XCopyArea(d, canvas, win, gc, 0, 0, W, H, 0, 0);
    XFlush(d);
}
static inline void app_button(int x, int y, int width, const char *text, int selected) {
    if (!selected) {
        button(x, y, width, text);
        return;
    }
    box(x, y, width, 18, 0);
    label(x + (width - textwidth(text)) / 2, y + 3, x + width - 2, text, 1, 15);
}
#include "../launch.h"
static inline void app_launch(const char *program, const char *arg, const char *cwd) {
    spawn_program(program, arg, cwd, ConnectionNumber(d));
}
#endif
