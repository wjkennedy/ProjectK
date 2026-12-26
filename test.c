#define _POSIX_C_SOURCE 200809L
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

enum { W = 480, H = 320, tries = 150 };
static Display *d;
static Window root;
static Atom protocols, delete_window;
static pid_t wm;

static void cleanup(void) {
    if (wm > 0) {
        kill(wm, SIGKILL);
        waitpid(wm, NULL, 0);
    }
}

static void check(int ok, const char *what) {
    if (!ok) {
        fprintf(stderr, "FAIL: %s\n", what);
        exit(1);
    }
}

static void tick(void) { nanosleep(&(struct timespec){0, 20000000}, NULL); }

static XImage *capture(void) {
    XImage *im = XGetImage(d, root, 0, 0, W, H, AllPlanes, ZPixmap);
    check(im && im->red_mask == 0xff0000 && im->green_mask == 0xff00 && im->blue_mask == 0xff,
          "expected 24-bit Xvfb RGB");
    return im;
}

static void dump_client(const char *file) {
    XImage *im = capture();
    FILE *out = fopen(file, "wb");
    check(out != NULL, "open client.ppm");
    fprintf(out, "P6\n%d %d\n255\n", W, H);
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x) {
            unsigned long p = XGetPixel(im, x, y);
            fputc(p >> 16, out);
            fputc((p >> 8) & 255, out);
            fputc(p & 255, out);
        }
    XDestroyImage(im);
    check(fclose(out) == 0, "write client.ppm");
}

static void compare_idle(void) {
    static unsigned char reference[W * H];
    FILE *f = fopen("0.pgm", "rb");
    int w, h, max;
    check(f && fscanf(f, "P5%d%d%d", &w, &h, &max) == 3 && w == W && h == H && max == 255 &&
              fgetc(f) == '\n' && fread(reference, 1, sizeof reference, f) == sizeof reference,
          "read 0.pgm");
    fclose(f);
    int mismatches = 0;
    for (int attempt = 0; attempt < tries; ++attempt) {
        XImage *im = capture();
        mismatches = 0;
        for (int i = 0; i < W * H; ++i)
            if (XGetPixel(im, i % W, i / W) != 0x010101UL * reference[i]) {
                if (attempt == tries - 1 && mismatches < 10)
                    fprintf(stderr, "%d,%d expected %d\n", i % W, i / W, reference[i]);
                ++mismatches;
            }
        XDestroyImage(im);
        if (!mismatches) {
            dump_client("idle.ppm");
            puts("Idle LCD matches 0.pgm (153600 pixels)");
            return;
        }
        tick();
    }
    fprintf(stderr, "Idle LCD differs at %d pixels\n", mismatches);
    exit(1);
}

static Window client(const char *title, unsigned long color) {
    Window win = XCreateSimpleWindow(d, root, 8, 5, 160, 80, 1, 0, color);
    XStoreName(d, win, title);
    XSetWMProtocols(d, win, &delete_window, 1);
    XMapWindow(d, win);
    return win;
}

static Window parent_of(Window win) {
    Window parent, r, *kids;
    unsigned int n;
    check(XQueryTree(d, win, &r, &parent, &kids, &n), "query client parent");
    if (kids)
        XFree(kids);
    return parent;
}

static void active(Window win, unsigned long color) {
    for (int i = 0; i < tries; ++i) {
        Window focus;
        int revert;
        XGetInputFocus(d, &focus, &revert);
        if (focus == win) {
            XImage *im = capture();
            unsigned long center = XGetPixel(im, W / 2, H / 2);
            XDestroyImage(im);
            if (center == color) {
                XWindowAttributes a;
                int x, y;
                Window child;
                check(parent_of(win) != root, "reparent client");
                check(XGetWindowAttributes(d, win, &a) && a.map_state == IsViewable &&
                          XTranslateCoordinates(d, win, root, 0, 0, &x, &y, &child) && x == 0 &&
                          y == 37 && a.width == W && a.height == 265,
                      "visible client geometry 480x265+0+37");
                return;
            }
        }
        tick();
    }
    fprintf(stderr, "FAIL: client 0x%lx did not gain focus and reach foreground\n", win);
    exit(1);
}

static void click(int x, int y) {
    XTestFakeMotionEvent(d, DefaultScreen(d), x, y, 0);
    XTestFakeButtonEvent(d, Button1, True, 0);
    XTestFakeButtonEvent(d, Button1, False, 0);
    XFlush(d);
}

static void check_keyboard(Window win) {
    XSelectInput(d, win, KeyPressMask);
    click(62, 310);
    unsigned char expected[133][353];
    FILE *f = fopen("keyboard.gray", "rb");
    check(f && fread(expected, 1, sizeof expected, f) == sizeof expected,
          "read keyboard reference");
    fclose(f);
    int diff = 1;
    for (int i = 0; i < tries && diff; i++) {
        tick();
        XImage *im = capture();
        diff = 0;
        for (int j = 0; j < 133; j++)
            for (int x = 0; x < 353; x++)
                diff += XGetPixel(im, 63 + x, 168 + j) != 0x010101UL * expected[j][x];
        XDestroyImage(im);
    }
    check(!diff, "all keyboard pixels");
    dump_client("keyboard.ppm");
    click(108, 211);
    XEvent e;
    for (int i = 0; i < tries; i++) {
        if (XCheckWindowEvent(d, win, KeyPressMask, &e)) {
            check(XLookupKeysym(&e.xkey, 0) == XK_q, "q key");
            click(400, 285);
            puts("Keyboard pixels and XTEST input passed");
            return;
        }
        tick();
    }
    check(0, "on-screen keyboard sends key to client");
}

static void request_close(Window win) {
    XTestFakeMotionEvent(d, DefaultScreen(d), 468, 310, 0);
    XTestFakeButtonEvent(d, Button1, True, 0);
    XTestFakeButtonEvent(d, Button1, False, 0);
    XFlush(d);
    for (int i = 0; i < tries; ++i) {
        XEvent e;
        while (XCheckTypedWindowEvent(d, win, ClientMessage, &e))
            if (e.xclient.message_type == protocols && e.xclient.format == 32 &&
                (Atom)e.xclient.data.l[0] == delete_window)
                return;
        tick();
    }
    check(0, "close button sends WM_DELETE_WINDOW");
}

int main(int argc, char **argv) {
    (void)argc;
    d = XOpenDisplay(NULL);
    check(d && DisplayWidth(d, DefaultScreen(d)) == W && DisplayHeight(d, DefaultScreen(d)) == H,
          "use check.sh to start Xvfb");
    root = DefaultRootWindow(d);
    XWindowAttributes a;
    check(XGetWindowAttributes(d, root, &a) && !(a.all_event_masks & SubstructureRedirectMask),
          "display already managed");
    int event, error, major, minor;
    check(XTestQueryExtension(d, &event, &error, &major, &minor), "XTEST extension");
    protocols = XInternAtom(d, "WM_PROTOCOLS", False);
    delete_window = XInternAtom(d, "WM_DELETE_WINDOW", False);
    wm = fork();
    check(wm >= 0, "fork");
    if (!wm) {
        close(ConnectionNumber(d));
        argv[0] = "./ematewm";
        execv(argv[0], argv);
        perror("execv");
        _exit(127);
    }
    atexit(cleanup);
    compare_idle();
    Window first = client("Untitled Paper", 0xffffff);
    active(first, 0xffffff);
    dump_client("client.ppm");
    check_keyboard(first);
    Window dialog = XCreateSimpleWindow(d, root, 0, 0, 140, 80, 0, 0, 0x888888);
    XSetTransientForHint(d, dialog, first);
    XMapWindow(d, dialog);
    for (int i = 0; i < tries; i++) {
        Window focus, child;
        int revert, x, y;
        XGetInputFocus(d, &focus, &revert);
        if (focus == dialog && XTranslateCoordinates(d, dialog, root, 0, 0, &x, &y, &child) &&
            x == 170 && y == 129)
            break;
        check(i < tries - 1, "centered transient");
        tick();
    }
    XUnmapWindow(d, dialog);
    active(first, 0xffffff);
    check(parent_of(dialog) == root, "withdrawn dialog released");
    XDestroyWindow(d, dialog);
    puts("Transient placement and withdrawal passed");
    Window second = client("Second", 0xcccccc);
    active(second, 0xcccccc);
    KeyCode alt = XKeysymToKeycode(d, XK_Alt_L), tab = XKeysymToKeycode(d, XK_Tab);
    XTestFakeKeyEvent(d, alt, True, 0);
    XTestFakeKeyEvent(d, tab, True, 0);
    XTestFakeKeyEvent(d, tab, False, 0);
    XTestFakeKeyEvent(d, alt, False, 0);
    active(first, 0xffffff);
    request_close(first);
    XDestroyWindow(d, first);
    active(second, 0xcccccc);
    puts("Reparent, geometry, stacking, focus, Alt+Tab and close passed");
    check(kill(wm, SIGTERM) == 0, "stop WM");
    int status = 0;
    for (int i = 0; i < tries; ++i) {
        if (waitpid(wm, &status, WNOHANG) == wm) {
            wm = 0;
            break;
        }
        tick();
    }
    check(!wm && WIFEXITED(status) && WEXITSTATUS(status) == 0, "clean WM exit");
    check(parent_of(second) == root && XGetWindowAttributes(d, second, &a) &&
              a.map_state == IsViewable,
          "client survives WM shutdown");
    puts("SIGTERM restored surviving client to root");
    XCloseDisplay(d);
    return 0;
}
