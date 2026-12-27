#define _POSIX_C_SOURCE 200809L
#include <X11/Xatom.h>
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/extensions/XTest.h>
#include <X11/keysym.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

enum { W = 480, H = 320, tries = 150, paper_y = 76, docked_h = 244, full_h = 298 };
static Display *d;
static Window root;
static Atom workarea;
static pid_t wm;

static void check(int ok, const char *what) {
    if (!ok) {
        fprintf(stderr, "FAIL: %s\n", what);
        exit(1);
    }
}

static void cleanup(void) {
    if (wm > 0) {
        kill(wm, SIGKILL);
        waitpid(wm, NULL, 0);
    }
}

static void tick(void) { nanosleep(&(struct timespec){0, 20000000}, NULL); }

static void start(void) {
    XWindowAttributes a;
    check(XGetWindowAttributes(d, root, &a) && !(a.all_event_masks & SubstructureRedirectMask),
          "display already managed");
    wm = fork();
    check(wm >= 0, "fork");
    if (!wm) {
        close(ConnectionNumber(d));
        execl("./ematewm", "./ematewm", (char *)NULL);
        perror("execl");
        _exit(127);
    }
}

static void stop(void) {
    check(kill(wm, SIGTERM) == 0, "stop manager");
    for (int i = 0; i < tries; ++i) {
        int status;
        if (waitpid(wm, &status, WNOHANG) == wm) {
            wm = 0;
            check(WIFEXITED(status) && WEXITSTATUS(status) == 0, "manager exited cleanly");
            return;
        }
        tick();
    }
    check(0, "manager shutdown timed out");
}

static void screenshot(const char *file) {
    XImage *im = XGetImage(d, root, 0, 0, W, H, AllPlanes, ZPixmap);
    check(im && im->red_mask == 0xff0000 && im->green_mask == 0xff00 && im->blue_mask == 0xff,
          "expected 24-bit Xvfb RGB");
    FILE *out = fopen(file, "wb");
    check(out != NULL, file);
    fprintf(out, "P6\n%d %d\n255\n", W, H);
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x) {
            unsigned long p = XGetPixel(im, x, y);
            fputc(p >> 16, out);
            fputc((p >> 8) & 255, out);
            fputc(p & 255, out);
        }
    XDestroyImage(im);
    check(fclose(out) == 0, file);
}

static void alt(KeySym sym) {
    KeyCode mod = XKeysymToKeycode(d, XK_Alt_L), key = XKeysymToKeycode(d, sym);
    check(mod && key, "key mapping");
    XTestFakeKeyEvent(d, mod, True, 0);
    XTestFakeKeyEvent(d, key, True, 0);
    XTestFakeKeyEvent(d, key, False, 0);
    XTestFakeKeyEvent(d, mod, False, 0);
    XFlush(d);
}

static void click(int x, int y) {
    XTestFakeMotionEvent(d, DefaultScreen(d), x, y, 0);
    XTestFakeButtonEvent(d, Button1, True, 0);
    XTestFakeButtonEvent(d, Button1, False, 0);
    XFlush(d);
}

static void expect_dock(int top) {
    // Check actual screen contents, including stacking, instead of just the work area.
    for (int i = 0; i < tries; i++) {
        tick();
        Window child;
        int x, y;
        XWindowAttributes a;
        if (!XTranslateCoordinates(d, root, root, 27, top + 20, &x, &y, &child) || !child ||
            !XGetWindowAttributes(d, child, &a) || !a.override_redirect || a.width != W ||
            a.height != 54 || a.y != top)
            continue;
        XImage *im = XGetImage(d, root, 0, top + 4, 50, 46, AllPlanes, ZPixmap);
        check(im != NULL, "capture launcher");
        int ink = 0, white = 0;
        for (int j = 0; j < 46; j++)
            for (int k = 0; k < 50; k++) {
                unsigned long pixel = XGetPixel(im, k, j);
                ink += pixel == 0;
                white += pixel == 0xffffff;
            }
        XDestroyImage(im);
        if (ink > 60 && white > 1000)
            return;
    }
    check(0, "dock and terminal icon visible");
}
static void expect_workarea(int height) {
    for (int i = 0; i < tries; ++i) {
        Atom type;
        int fmt;
        unsigned long n, after;
        unsigned char *data = NULL;
        int result = XGetWindowProperty(d, root, workarea, 0, 4, False, XA_CARDINAL, &type, &fmt,
                                        &n, &after, &data);
        unsigned long *v = (unsigned long *)data;
        int ok = result == Success && type == XA_CARDINAL && fmt == 32 && n == 4 && v[0] == 0 &&
                 v[1] == (height == full_h ? 22 : paper_y) && v[2] == W &&
                 v[3] == (unsigned long)height;
        XFree(data);
        tick();
        if (ok)
            return;
    }
    fprintf(stderr, "FAIL: expected _NET_WORKAREA 0 top 480 %d\n", height);
    exit(1);
}

static XWindowAttributes settings(int visible) {
    XWindowAttributes a = {0};
    for (int i = 0; i < tries; ++i) {
        tick();
        Window r, parent, *kids = NULL;
        unsigned int n;
        int found = 0;
        check(XQueryTree(d, root, &r, &parent, &kids, &n), "query popup");
        for (unsigned j = 0; j < n; ++j) {
            if (XGetWindowAttributes(d, kids[j], &a) && a.override_redirect &&
                a.map_state == IsViewable && a.width == 284 && a.height == 320) {
                found = 1;
                break;
            }
        }
        XFree(kids);
        if (found == visible)
            return a;
    }
    check(0, visible ? "show Settings" : "dismiss Settings");
    return a;
}

enum Mode { Docked, Minimized, Fullscreen, Floating };
static void expect_mode(Window win, enum Mode mode, const char *what) {
    for (int i = 0; i < tries; ++i) {
        tick();
        XWindowAttributes a;
        Window focus, child;
        int revert, x, y;
        check(XGetWindowAttributes(d, win, &a), "client attributes");
        XGetInputFocus(d, &focus, &revert);
        if (mode == Minimized) {
            if (a.map_state != IsViewable && focus != win)
                return;
            continue;
        }
        if (focus != win || a.map_state != IsViewable ||
            !XTranslateCoordinates(d, win, root, 0, 0, &x, &y, &child))
            continue;
        if (mode == Fullscreen && x == 0 && y == 0 && a.width == W && a.height == H)
            return;
        if (mode == Docked && x == 0 && y == paper_y && a.width == W && a.height == docked_h)
            return;
        if (mode == Floating && x >= 0 && y >= paper_y && x + a.width <= W &&
            y + a.height <= paper_y + docked_h && a.width < W && a.height < docked_h)
            return;
    }
    check(0, what);
}

static XWindowAttributes geometry(Window win) {
    XWindowAttributes a;
    Window child;
    check(XGetWindowAttributes(d, win, &a) &&
              XTranslateCoordinates(d, win, root, 0, 0, &a.x, &a.y, &child),
          "floating geometry");
    return a;
}

static void send_alt_drag(Window win, unsigned int button) {
    XWindowAttributes before = geometry(win);
    int x = before.x + before.width * 3 / 4;
    int y = before.y + before.height * 3 / 4;
    KeyCode mod = XKeysymToKeycode(d, XK_Alt_L);
    XTestFakeMotionEvent(d, DefaultScreen(d), x, y, 0);
    XTestFakeKeyEvent(d, mod, True, 0);
    XTestFakeButtonEvent(d, button, True, 0);
    XFlush(d);
    tick();
    XTestFakeMotionEvent(d, DefaultScreen(d), x + 16, y + 10, 0);
    XTestFakeButtonEvent(d, button, False, 0);
    XTestFakeKeyEvent(d, mod, False, 0);
    XFlush(d);
}
static void alt_drag(Window win, unsigned int button) {
    XWindowAttributes before = geometry(win);
    send_alt_drag(win, button);
    for (int i = 0; i < tries; ++i) {
        tick();
        XWindowAttributes after = geometry(win);
        if (button == Button1 && after.x > before.x && after.y > before.y &&
            after.width == before.width && after.height == before.height)
            return;
        if (button == Button3 && after.width > before.width && after.height > before.height)
            return;
    }
    check(0, button == Button1 ? "Alt+left drag moves window" : "Alt+right drag resizes window");
}

int main(void) {
    d = XOpenDisplay(NULL);
    check(d && DisplayWidth(d, DefaultScreen(d)) == W && DisplayHeight(d, DefaultScreen(d)) == H,
          "use check.sh to start Xvfb");
    root = DefaultRootWindow(d);
    int event, error, major, minor;
    check(XTestQueryExtension(d, &event, &error, &major, &minor), "XTEST extension");
    workarea = XInternAtom(d, "_NET_WORKAREA", False);
    atexit(cleanup);
    start();
    expect_workarea(docked_h);
    expect_dock(22);
    screenshot("desktop.ppm");
    XSetWindowBackground(d, root, 0x334455);
    XClearWindow(d, root);
    expect_dock(22);
    XSetWindowBackground(d,root,0xbbbbbb);
    XClearWindow(d,root);
    puts("Independent dock survived root background replacement");
    click(448, 47);
    XWindowAttributes prefs = settings(1);
    screenshot("settings.ppm");
    click(prefs.x + 25, prefs.y + 46);
    expect_workarea(full_h);
    alt(XK_Escape);
    settings(0);
    stop();
    XDeleteProperty(d, root, workarea);
    start();
    expect_workarea(full_h);
    click(440, 10);
    expect_workarea(docked_h);
    expect_dock(22);
    click(448, 47);
    prefs = settings(1);
    click(prefs.x + 25, prefs.y + 68);
    expect_dock(H - 54);
    prefs = settings(1);
    click(prefs.x + 25, prefs.y + 68);
    expect_dock(22);
    alt(XK_Escape);
    settings(0);
    puts("Dock, Settings, work area and preference persistence passed");

    Window win = XCreateSimpleWindow(d, root, 8, 5, 230, 100, 1, 0, 0xffffff);
    XStoreName(d, win, "Untitled Paper");
    XMapWindow(d, win);
    expect_mode(win, Floating, "default floating window");
    alt(XK_space);
    expect_mode(win, Docked, "client fits work area");
    expect_dock(22);
    alt(XK_m);
    expect_mode(win, Minimized, "minimize");
    alt(XK_Tab);
    expect_mode(win, Docked, "restore");
    alt(XK_f);
    expect_mode(win, Fullscreen, "enter fullscreen");
    XSelectInput(d, win, ButtonPressMask | ButtonReleaseMask);
    send_alt_drag(win, Button1);
    XEvent press;
    for (int i = 0; i < tries; ++i) {
        tick();
        if (XCheckTypedWindowEvent(d, win, ButtonPress, &press)) {
            check(press.xbutton.state & Mod1Mask, "Alt modifier preserved");
            break;
        }
        check(i < tries - 1, "fullscreen Alt drag replay");
    }
    puts("Fullscreen Alt drag replay passed");
    alt(XK_f);
    expect_mode(win, Docked, "leave fullscreen");
    expect_dock(22);
    alt(XK_space);
    expect_mode(win, Floating, "float");
    alt_drag(win, Button1);
    alt_drag(win, Button3);
    expect_mode(win, Floating, "resized window stays within work area");
    screenshot("floating.ppm");
    XWindowAttributes before = geometry(win);
    int tx = before.x + 15, ty = before.y - 10;
    XTestFakeMotionEvent(d, DefaultScreen(d), tx, ty, 0);
    XTestFakeButtonEvent(d, Button1, True, 0);
    XTestFakeMotionEvent(d, DefaultScreen(d), tx - 10, ty - 8, 0);
    XTestFakeButtonEvent(d, Button1, False, 0);
    XFlush(d);
    for (int i = 0; i < tries; i++) {
        tick();
        if (geometry(win).x == before.x - 10)
            break;
        check(i < tries - 1, "drag title bar");
    }
    XSelectInput(d, win, ButtonPressMask | ButtonReleaseMask);
    click(200, 200);
    XEvent e;
    for (int i = 0; i < tries; i++) {
        tick();
        if (XCheckTypedWindowEvent(d, win, ButtonPress, &e))
            break;
        check(i < tries - 1, "click replay to application");
    }
    puts("Title drag and application click passed");
    XWindowAttributes moved = geometry(win);
    click(moved.x + moved.width - 40, moved.y - 10);
    expect_mode(win, Docked, "maximize");
    puts("Minimize, restore, fullscreen, float, move, resize and maximize passed");

    Window second = XCreateSimpleWindow(d, root, 8, 5, 220, 120, 1, 0, 0xcccccc);
    XStoreName(d, second, "Calendar");
    XMapWindow(d, second);
    expect_mode(second, Floating, "second floating client");
    alt(XK_space);
    expect_mode(second, Docked, "second client focused");
    click(360, 47);
    expect_mode(win, Docked, "second dock task focuses older window");
    click(360, 47);
    expect_mode(win, Minimized, "active dock task minimizes");
    expect_mode(second, Docked, "minimize reveals other client");
    click(360, 47);
    expect_mode(win, Docked, "inactive dock task restores");
    click(250, 47);
    expect_mode(second, Docked, "first dock task focuses newer window");
    puts("Dock task switching, minimize and restore passed");
    alt(XK_2);
    expect_mode(second, Minimized, "other desk hides client");
    expect_mode(win, Minimized, "other desk hides both");
    click(210, 7);
    expect_mode(second, Docked, "pager restores focus");
    KeyCode shift = XKeysymToKeycode(d, XK_Shift_L);
    XTestFakeKeyEvent(d, shift, True, 0);
    alt(XK_3);
    XTestFakeKeyEvent(d, shift, False, 0);
    XFlush(d);
    expect_mode(win, Minimized, "move only one client");
    expect_mode(second, Docked, "moved client focused");
    alt(XK_1);
    expect_mode(win, Docked, "first workspace still has original client");
    expect_mode(second, Minimized, "moved client on third workspace");
    puts("Workspace switch, move and focus passed");
    stop();
    XCloseDisplay(d);
    return 0;
}
