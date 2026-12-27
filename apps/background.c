#include "app.h"
#include <strings.h>
#include <math.h>
#include <sys/stat.h>
#include "../root_background.h"

extern unsigned char *load_image(const char *, int *, int *);
extern int valid_size(int, int);
enum { PHOTO, ORDERED, MONO };
enum { COVER, CONTAIN, TILE, STRETCH };
static int mode = PHOTO, fit = COVER, fg = 11, bg = 12, pattern = 2, sw = 8, sh = 8;
static unsigned char *source;
static const char *modes[] = {"Photo", "Ordered", "Mono"};
static const char *fits[] = {"Cover", "Contain", "Tile", "Stretch"};
static const char *names[] = {"White", "LtGray", "Gray", "DkGray", "Black"};
// One bits select foreground. The two tones are independently selectable.
static const unsigned char masks[5][8] = {{0},
                                          {0xaa, 0, 0xaa, 0, 0xaa, 0, 0xaa, 0},
                                          {0xaa, 0x55, 0xaa, 0x55, 0xaa, 0x55, 0xaa, 0x55},
                                          {0xff, 0x55, 0xff, 0x55, 0xff, 0x55, 0xff, 0x55},
                                          {255, 255, 255, 255, 255, 255, 255, 255}};
static const unsigned char bayer[8][8] = {
    {0, 48, 12, 60, 3, 51, 15, 63}, {32, 16, 44, 28, 35, 19, 47, 31},
    {8, 56, 4, 52, 11, 59, 7, 55},  {40, 24, 36, 20, 43, 27, 39, 23},
    {2, 50, 14, 62, 1, 49, 13, 61}, {34, 18, 46, 30, 33, 17, 45, 29},
    {10, 58, 6, 54, 9, 57, 5, 53},  {42, 26, 38, 22, 41, 25, 37, 21}};
static int tone(int x, int y) {
    return ((masks[pattern][y & 7] >> (7 - (x & 7))) & 1 ? fg : bg) * 17;
}
static int bounded(int x, int max) { return x < 0 ? 0 : x > max ? max : x; }
static int at(int x, int y) { return source[bounded(y, sh - 1) * sw + bounded(x, sw - 1)]; }
static int sample_image(int x, int y, int w, int h) {
    if (fit == TILE)
        return source[(y % sh) * sw + x % sw];
    double sx = (double)sw / w, sy = (double)sh / h;
    if (fit == COVER)
        sx = sy = fmin(sx, sy);
    if (fit == CONTAIN)
        sx = sy = fmax(sx, sy);
    double u = (x + .5 - w * .5) * sx + sw * .5, v = (y + .5 - h * .5) * sy + sh * .5;
    if (u < 0 || u >= sw || v < 0 || v >= sh)
        return bg * 17;
    u -= .5;
    v -= .5;
    int ix = floor(u), iy = floor(v);
    u -= ix;
    v -= iy;
    return (int)(.5 + (1 - v) * ((1 - u) * at(ix, iy) + u * at(ix + 1, iy)) +
                 v * ((1 - u) * at(ix, iy + 1) + u * at(ix + 1, iy + 1)));
}
static unsigned char *render(int w, int h) {
    if (!valid_size(w, h))
        return NULL;
    unsigned char *p = malloc((size_t)w * h);
    if (!p)
        return NULL;
    for (int y = 0; y < h; y++) {
        int error = 0;
        for (int x = 0; x < w; x++) {
            int q;
            if (!source)
                q = tone(x, y);
            else {
                int g = sample_image(x, y, w, h);
                if (mode == ORDERED) {
                    int up = (g % 17) * 128 > (2 * bayer[y & 7][x & 7] + 1) * 17;
                    q = (g / 17 + up) * 17;
                } else {
                    int step = mode == MONO ? 255 : 17;
                    int target = g + error;
                    q = bounded((target + step / 2) / step * step, 255);
                    error = target - q;
                }
            }
            p[y * w + x] = q;
        }
    }
    return p;
}
static int write_pgm(FILE *f, unsigned char *buf, int w, int h) {
    return fprintf(f, "P5\n%d %d\n255\n", w, h) > 0 && fwrite(buf, 1, w * h, f) == (size_t)w * h;
}
static char config[PATH_MAX];
static int save_config(void) {
    if (!*config)
        return 0;
    char tmp[PATH_MAX + 16];
    snprintf(tmp, sizeof tmp, "%s.XXXXXX", config);
    int fd = mkstemp(tmp);
    if (fd < 0)
        return 0;
    FILE *f = fdopen(fd, "wb");
    if (!f) {
        close(fd);
        unlink(tmp);
        return 0;
    }
    int ok = fprintf(f, "EMBG1 %d %d %d %d %d %d %d\n", mode, fit, fg, bg, pattern, source ? sw : 0,
                     source ? sh : 0) > 0;
    if (source)
        ok = ok && fwrite(source, 1, sw * sh, f) == (size_t)sw * sh;
    if (fclose(f) || !ok || rename(tmp, config)) {
        unlink(tmp);
        return 0;
    }
    return 1;
}
static int restore(void) {
    FILE *f = fopen(config, "rb");
    if (!f)
        return 0;
    int w, h;
    char line[160];
    int ok =
        fgets(line, sizeof line, f) &&
        sscanf(line, "EMBG1 %d %d %d %d %d %d %d", &mode, &fit, &fg, &bg, &pattern, &w, &h) == 7 &&
        (unsigned)mode < 3 && (unsigned)fit < 4 && (unsigned)fg < 16 && (unsigned)bg < 16 &&
        (unsigned)pattern < 5;
    if (ok && (w || h)) {
        ok = valid_size(w, h) && (source = malloc(w * h)) &&
             fread(source, 1, w * h, f) == (size_t)w * h;
        sw = w;
        sh = h;
    }
    fclose(f);
    return ok;
}
static int put_bitmap(Drawable dest, int x, int y, int w, int h) {
    unsigned char *pixels = render(w, h);
    if (!pixels)
        return 0;
    XImage *im = XCreateImage(d, DefaultVisual(d, DefaultScreen(d)),
                              DefaultDepth(d, DefaultScreen(d)), ZPixmap, 0, NULL, w, h, 32, 0);
    if (!im) {
        free(pixels);
        return 0;
    }
    im->data = calloc(h, im->bytes_per_line);
    if (!im->data) {
        XDestroyImage(im);
        free(pixels);
        return 0;
    }
    for (int j = 0; j < h; j++)
        for (int i = 0; i < w; i++)
            XPutPixel(im, i, j, gray[pixels[j * w + i] / 17]);
    XPutImage(d, dest, gc, im, 0, 0, x, y, w, h);
    XDestroyImage(im);
    free(pixels);
    return 1;
}
static int apply(void) {
    XWindowAttributes a;
    if (!XGetWindowAttributes(d, root, &a))
        return 0;
    int w = source ? a.width : 8, h = source ? a.height : 8;
    Pixmap pix = XCreatePixmap(d, root, w, h, a.depth);
    read_tint();
    unsigned long color=tint;
    palette(0xffffff);
    int ok = put_bitmap(pix, 0, 0, w, h);
    palette(color);
    if (ok) {
        // A dedicated connection retains only this pixmap, never UI windows.
        Display *owner=XOpenDisplay(DisplayString(d));
        if(!owner) { XFreePixmap(d,pix);return 0; }
        Pixmap neutral=XCreatePixmap(owner,DefaultRootWindow(owner),w,h,a.depth);
        GC copy=XCreateGC(owner,neutral,0,NULL);
        XSync(d,False);
        XCopyArea(owner,pix,neutral,copy,0,0,w,h,0,0);
        XFreeGC(owner,copy);
        XSync(owner,False);
        Atom prop=XInternAtom(d,"_K_BACKGROUND_GRAY",False), type;
        int format;unsigned long n,after;unsigned char *old=NULL;
        if(XGetWindowProperty(d,root,prop,0,1,False,XA_PIXMAP,&type,&format,&n,&after,&old)==Success &&
           type==XA_PIXMAP && format==32 && n) XFreePixmap(d,*(Pixmap*)old);
        if(old) XFree(old);
        XChangeProperty(d,root,prop,XA_PIXMAP,32,PropModeReplace,(unsigned char*)&neutral,1);
        XSetCloseDownMode(owner,RetainPermanent);
        XCloseDisplay(owner);
        tint_root();
    }
    XFreePixmap(d, pix);
    XSync(d, False);
    return ok;
}
// A rootless server may hide the root entirely. Offer an explicit, temporary
// full-size view which can be dismissed without changing the saved image.
static Window backdrop;
static const char *message = "";
static void toggle_backdrop(void) {
    if (backdrop) {
        XDestroyWindow(d, backdrop);
        backdrop = None;
        message = "";
        return;
    }
    XWindowAttributes a;
    if (!XGetWindowAttributes(d, root, &a))
        return;
    int w = source ? a.width : 8, h = source ? a.height : 8;
    Pixmap pix = XCreatePixmap(d, root, w, h, a.depth);
    if (!put_bitmap(pix, 0, 0, w, h)) {
        XFreePixmap(d, pix);
        message = "Preview failed";
        return;
    }
    XSetWindowAttributes opts = {
        .override_redirect = True, .event_mask = ButtonPressMask, .background_pixmap = pix};
    backdrop =
        XCreateWindow(d, root, 0, 0, a.width, a.height, 0, CopyFromParent, InputOutput,
                      CopyFromParent, CWOverrideRedirect | CWEventMask | CWBackPixmap, &opts);
    XFreePixmap(d, pix);
    XStoreName(d, backdrop, "Project K Background Preview");
    XLowerWindow(d, backdrop);
    XMapWindow(d, backdrop);
    XRaiseWindow(d, win);
    message = "Click the backdrop to dismiss it.";
}
static void preview(void) {
    app_begin();
    rect(0, 0, W, 20, 0);
    label(8, 4, W, "Project K   /   Background", 0, 15);
    if (source) {
        for (int i = 0; i < 3; i++)
            app_button(6 + i * 74, 26, 70, modes[i], mode == i);
        for (int i = 0; i < 4; i++)
            app_button(6 + i * 74, 49, 70, fits[i], fit == i);
    } else {
        for (int i = 0; i < 5; i++)
            app_button(6 + i * 62, 26, 58, names[i], pattern == i);
        for (int i = 0; i < 2; i++) {
            char buf[32];
            int x = 6 + 160 * i;
            button(x, 49, 24, "-");
            button(x + 119, 49, 24, "+");
            snprintf(buf, sizeof buf, "%s  %2d", i ? "Back" : "Ink", i ? bg : fg);
            label(x + 38, 52, x + 118, buf, 1, 0);
        }
    }
    if (W > 16 && H > 123) {
        rect(6, 74, W - 12, H - 119, 0);
        if (!put_bitmap(canvas, 7, 75, W - 14, H - 121))
            message = "Preview failed";
    }
    label(7, H - 43, W - 4, message, 1, 0);
    button(6, H - 23, 52, "Files");
    if (W >= 357)
        button(64, H - 23, 86, backdrop ? "Hide preview" : "Full size");
    button(W - 198, H - 23, 60, "Apply");
    button(W - 134, H - 23, 73, "Set default");
    button(W - 57, H - 23, 51, "Close");
    app_present();
}
static void ui(void) {
    app_init("Background", 452, 330);
    message = source ? "Apply to the root or save for future sessions."
                     : "Select an image in Files and click Background.";
    preview();
    for (;;) {
        XEvent e;
        XNextEvent(d, &e);
        if (backdrop && e.xany.window == backdrop) {
            if (e.type == ButtonPress) {
                toggle_backdrop();
                preview();
            }
            continue;
        }
        if (app_event(&e))
            break;
        if (e.type == Expose && e.xexpose.count == 0) {
            app_present();
            continue;
        }
        if (e.type == ConfigureNotify) {
            preview();
            continue;
        }
        if (e.type == KeyPress && XLookupKeysym(&e.xkey, 0) == XK_Escape)
            break;
        if (e.type != ButtonPress)
            continue;
        int x = e.xbutton.x, y = e.xbutton.y;
        message = "";
        if (y >= H - 24) {
            if (x >= W - 57)
                break;
            if (x >= W - 198) {
                int save = x >= W - 134;
                message = !apply() ? "Apply failed"
                          : save   ? save_config() ? "Saved and applied" : "Save failed"
                                   : "Applied to X root";
            } else if (W >= 357 && x >= 64 && x < 150)
                toggle_backdrop();
            else if (x < 60)
                app_launch("k-files", NULL, NULL);
        } else if (y >= 26 && y < 44 && x >= 6) {
            int i = (x - 6) / (source ? 74 : 62);
            if (source && i < 3)
                mode = i;
            if (!source && i < 5)
                pattern = i;
        } else if (y >= 49 && y < 67 && x >= 6) {
            if (source) {
                if (x < 302)
                    fit = (x - 6) / 74;
            } else if (x < 310) {
                int *v = x < 166 ? &fg : &bg;
                int offset = (x - 6) % 160;
                *v = bounded(*v + (offset < 24 ? -1 : offset >= 119 ? 1 : 0), 15);
            }
        }
        if (backdrop && y < H - 24) {
            toggle_backdrop();
            toggle_backdrop();
        }
        preview();
    }
}
static int choice(const char *value, const char **options, int n) {
    for (int i = 0; i < n; i++)
        if (!strcasecmp(value, options[i]))
            return i;
    return -1;
}
static int level(const char *arg) {
    char *end;
    long x = strtol(arg, &end, 10);
    return *arg && !*end && x >= 0 && x < 16 ? (int)x : -1;
}
int main(int argc, char **argv) {
    int save = 0, load = 0, display = 0, interactive = 0, w = 0, h = 0;
    const char *file = NULL, *out = NULL, *home = getenv("HOME");
    if (home &&
        snprintf(config, sizeof config, "%s/.project-k-background", home) >= (int)sizeof config)
        config[0] = 0;
    for (int i = 1; i < argc; i++) {
        const char *a = argv[i];
        if (!strcmp(a, "--apply"))
            display = 1;
        else if (!strcmp(a, "--save"))
            save = display = 1;
        else if (!strcmp(a, "--restore"))
            load = display = 1;
        else if (!strcmp(a, "--preview"))
            interactive = 1;
        else if (!strcmp(a, "--mode") && i + 1 < argc)
            mode = choice(argv[++i], modes, 3);
        else if (!strcmp(a, "--fit") && i + 1 < argc)
            fit = choice(argv[++i], fits, 4);
        else if (!strcmp(a, "--fg") && i + 1 < argc)
            fg = level(argv[++i]);
        else if (!strcmp(a, "--bg") && i + 1 < argc)
            bg = level(argv[++i]);
        else if (!strcmp(a, "--pattern") && i + 1 < argc) {
            const char *s = argv[++i];
            pattern = choice(!strncmp(s, "vf", 2) ? s + 2 : s, names, 5);
        } else if (!strcmp(a, "--size") && i + 1 < argc) {
            if (sscanf(argv[++i], "%5dx%5d", &w, &h) != 2 || !valid_size(w, h))
                goto usage;
        } else if (!strcmp(a, "--output") && i + 1 < argc)
            out = argv[++i];
        else if (*a != '-' && !file)
            file = a;
        else
            goto usage;
    }
    if (mode < 0 || fit < 0 || fg < 0 || bg < 0 || pattern < 0)
        goto usage;
    if (load) {
        if (!restore())
            return 1;
    } else if (file) {
        source = load_image(file, &sw, &sh);
        if (!source) {
            fprintf(stderr, "Unable to decode %s\n", file);
            return 1;
        }
    }
    if (out) {
        if (!w) {
            w = sw;
            h = sh;
        }
        unsigned char *pixels = render(w, h);
        if (!pixels)
            return 1;
        FILE *f = fopen(out, "wbx");
        if (!f) {
            perror(out);
            return 1;
        }
        int ok = write_pgm(f, pixels, w, h);
        free(pixels);
        if (fclose(f) || !ok)
            return 1;
    }
    if (display) {
        d = XOpenDisplay(NULL);
        if (!d) {
            fprintf(stderr, "No X display\n");
            return 1;
        }
        root = DefaultRootWindow(d);
        initpaint();
        if (!apply() || (save && !save_config()))
            return 1;
        XCloseDisplay(d);
    }
    if (interactive || (!display && !out))
        ui();
    free(source);
    return 0;
usage:
    fprintf(stderr,
            "Usage: %s [image] [--mode photo|ordered|mono] [--fit cover|contain|tile|stretch]\n"
            "  [--pattern White|LtGray|Gray|DkGray|Black] [--fg 0..15] [--bg 0..15]\n"
            "  [--size WxH] [--output new.pgm] [--apply|--save|--restore] [--preview]\n",
            argv[0]);
    return 2;
}
