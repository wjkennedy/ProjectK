#include "icons.h"
#include "pointer.h"
#include <X11/Xresource.h>
#include <strings.h>

static const char *pref_names[] = {"Show dock",
                                   "Dock at top",
                                   "24-hour clock",
                                   "Large pointer",
                                   "Open in floating windows",
                                   "Focus follows pointer"};
static char settings_path[4096];
static int save_failed;
static int dock_extra;
static Cursor cursor;
static const char *greenbox_sizes[] = {"480x320", "640x480", "800x600", "1024x768", "1280x800", "1280x1024"};
static int greenbox_size = 3, greenbox_save_failed;
static char greenbox_size_path[4096];
static int xresource_loaded;

static const char *xresource_value(XrmDatabase db, const char *name, const char *class_name,
                                   XrmValue *value) {
    char *type = NULL;
    if (!db || !XrmGetResource(db, name, class_name, &type, value) || !value->addr)
        return NULL;
    return value->addr;
}
static int xresource_bool(const char *value, int fallback) {
    if (!value) return fallback;
    return !strcasecmp(value, "true") || !strcasecmp(value, "yes") || !strcmp(value, "1") ||
           !strcasecmp(value, "on");
}
static void load_xresources(void) {
    XrmInitialize();
    const char *raw = XResourceManagerString(d);
    if (!raw) return;
    XrmDatabase db = XrmGetStringDatabase(raw);
    if (!db) return;
    XrmValue value;
    const char *v;
#define XR_BOOL(field, lower, upper) \
    do { v = xresource_value(db, "projectK." lower, "ProjectK." upper, &value); \
         if (v) prefs[field] = xresource_bool(v, prefs[field]); } while (0)
    XR_BOOL(DOCK, "dock", "Dock");
    XR_BOOL(DOCK_TOP, "dockTop", "DockTop");
    XR_BOOL(MILITARY, "militaryClock", "MilitaryClock");
    XR_BOOL(LARGE, "largePointer", "LargePointer");
    XR_BOOL(FLOAT, "floatingWindows", "FloatingWindows");
    XR_BOOL(FOLLOW, "focusFollowsPointer", "FocusFollowsPointer");
#undef XR_BOOL
    v = xresource_value(db, "projectK.dockExtra", "ProjectK.DockExtra", &value);
    if (v) {
        char *end = NULL;
        unsigned long n = strtoul(v, &end, 0);
        if (end && end != v && n <= 63) dock_extra = (int)n;
    }
    v = xresource_value(db, "projectK.tint", "ProjectK.Tint", &value);
    if (!v) v = xresource_value(db, "projectK.backlight", "ProjectK.Backlight", &value);
    if (v) {
        unsigned long rgb = 0;
        if (sscanf(v, "#%lx", &rgb) == 1 || sscanf(v, "%lx", &rgb) == 1)
            if (rgb <= 0xffffff) palette(rgb);
    }
    v = xresource_value(db, "projectK.greenboxSize", "ProjectK.GreenboxSize", &value);
    if (v)
        for (int i = 0; i < 6; i++)
            if (!strcasecmp(v, greenbox_sizes[i])) greenbox_size = i;
    xresource_loaded = 1;
    XrmDestroyDatabase(db);
}
enum { bar_height = 22, dock_height = 54 };
static void load_greenbox_display(void) {
    const char *home = getenv("HOME");
    if (home) snprintf(greenbox_size_path, sizeof greenbox_size_path,
                       "%s/.project-k-greenbox-display", home);
    if (!greenbox_size_path[0]) return;
    FILE *f = fopen(greenbox_size_path, "r");
    if (!f) return;
    char value[32];
    if (fscanf(f, "%31s", value) == 1)
        for (int i = 0; i < 6; i++)
            if (!strcmp(value, greenbox_sizes[i])) greenbox_size = i;
    fclose(f);
}
static void save_greenbox_display(void) {
    greenbox_save_failed = 1;
    if (!greenbox_size_path[0]) return;
    char tmp[4120];
    snprintf(tmp, sizeof tmp, "%s.XXXXXX", greenbox_size_path);
    int fd = mkstemp(tmp);
    if (fd < 0) return;
    FILE *f = fdopen(fd, "w");
    if (!f) { close(fd); unlink(tmp); return; }
    int bad = fprintf(f, "%s\n", greenbox_sizes[greenbox_size]) < 0;
    if (fclose(f) || bad || rename(tmp, greenbox_size_path)) unlink(tmp);
    else greenbox_save_failed = 0;
}
static Window dock, bar;
static int worktop(void) {
    if (reference)
        return 37;
    return bar_height + (prefs[DOCK] && prefs[DOCK_TOP] ? dock_height : 0);
}
static int bottom(void) {
    if (reference)
        return H - 18;
    return H - (prefs[DOCK] && !prefs[DOCK_TOP] ? dock_height : 0);
}

static void load_settings(void) {
    load_greenbox_display();
    if (reference) {
        prefs[DOCK] = prefs[FLOAT] = 0;
        return;
    }
    const char *home = getenv("HOME");
    if (!home || snprintf(settings_path, sizeof settings_path, "%s/.ematewmrc", home) >=
                     (int)sizeof settings_path) {
        settings_path[0] = 0;
        load_xresources();
        return;
    }
    FILE *f = fopen(settings_path, "r");
    if (!f) {
        load_xresources();
        return;
    }
    for (int i = 0; i < OPTIONS; i++) {
        int v;
        if (fscanf(f, "%d", &v) != 1)
            break;
        prefs[i] = !!v;
    }
    if (fscanf(f, "%d", &dock_extra) != 1 || dock_extra < 0 || dock_extra > 63) dock_extra = 0;
    unsigned long rgb;
    if (fscanf(f,"%lx",&rgb)==1 && rgb<=0xffffff) palette(rgb);
    fclose(f);
    /* Xresources are the user-facing personalization layer and win over the
       legacy state file when both specify a value. */
    load_xresources();
}
static void save_settings(void) {
    if (reference)
        return;
    save_failed = 1;
    if (!settings_path[0])
        return;
    char tmp[4120];
    snprintf(tmp, sizeof tmp, "%s.XXXXXX", settings_path);
    int fd = mkstemp(tmp);
    if (fd < 0)
        return;
    FILE *f = fdopen(fd, "w");
    if (!f) {
        close(fd);
        unlink(tmp);
        return;
    }
    for (int i = 0; i < OPTIONS; i++)
        fprintf(f, "%d ", prefs[i]);
    fprintf(f, "%d ", dock_extra);
    fprintf(f,"%lx ",tint);
    int bad = ferror(f);
    if (fclose(f) || bad || rename(tmp, settings_path))
        unlink(tmp);
    else
        save_failed = 0;
}
static void set_pointer(void) {
    Cursor next = pointer_create(d, root, prefs[LARGE]);
    XDefineCursor(d, root, next);
    if (cursor)
        XFreeCursor(d, cursor);
    cursor = next;
}
static void settings_panel(void) {
    box(0, 0, 284, 320, 9);
    rect(6, 6, 272, 308, 15);
    label(15, 13, 265, "Preferences", 0, 0);
    rect(94, 18, 172, 3, 0);
    for (int i = 0; i < OPTIONS; i++) {
        int y = 39 + 22 * i;
        rect(17, y, 13, 13, 0);
        rect(19, y + 2, 9, 9, 15);
        if (prefs[i]) {
            for (int j = 0; j < 4; j++)
                rect(20 + j, y + 5 + j, 2, 2, 0);
            for (int j = 0; j < 8; j++)
                rect(23 + j, y + 8 - j, 2, 2, 0);
        }
        label(39, y, 269, pref_names[i], 0, 0);
    }
    label(15,204,270,"Backlight",0,0);
    button(15,224,60,"White");
    button(80,224,65,"Indiglo");
    label(15,250,270,"Choose a tint",1,0);
    for(int i=0;i<12;i++) {
        unsigned long colors[]={0xffd0d0,0xffdca0,0xffffa0,0xd0ff90,0xa0ffb0,0x80ffe0,
                                0x80ffff,0xa0d0ff,0xb0b0ff,0xe0a0ff,0xffa0e0,0xffffff};
        XColor c={.red=((colors[i]>>16)&255)*257,.green=((colors[i]>>8)&255)*257,.blue=(colors[i]&255)*257};
        XAllocColor(d,DefaultColormap(d,DefaultScreen(d)),&c);
        XSetForeground(d,gc,c.pixel);XFillRectangle(d,canvas,gc,15+i*21,266,18,14);
    }
    for(int channel=0;channel<3;channel++) {
        int left=15+channel*84, shift=16-channel*8;
        label(left,287,left+82,(const char*[]){"Red","Green","Blue"}[channel],1,0);
        for(int j=0;j<80;j++) {
            unsigned long rgb=(tint & ~(255UL<<shift)) | ((unsigned long)(j*255/79)<<shift);
            XColor c={.red=((rgb>>16)&255)*257,.green=((rgb>>8)&255)*257,.blue=(rgb&255)*257};
            XAllocColor(d,DefaultColormap(d,DefaultScreen(d)),&c);
            XSetForeground(d,gc,c.pixel);XFillRectangle(d,canvas,gc,left+j,300,1,12);
        }
        rect(left+((tint>>shift)&255)*79/255,300,1,12,0);
    }
    button(15, 175, 64, "Defaults");
    if (save_failed)
        label(86, 178, 210, "Save failed", 1, 0);
    else
        button(83, 175, 82, "Background");
    button(169, 175, 66, "GreenBox");
    button(239, 175, 35, "Done");
}
static void greenbox_settings_panel(void) {
    box(0, 0, 284, 202, 9);
    rect(6, 6, 272, 190, 15);
    label(15, 13, 265, "GreenBox display", 0, 0);
    rect(154, 18, 112, 3, 0);
    for (int i = 0; i < 6; i++) {
        int y = 36 + 22*i;
        rect(17, y, 13, 13, 0);
        rect(19, y+2, 9, 9, i == greenbox_size ? 0 : 15);
        label(40, y, 268, greenbox_sizes[i], 0, 0);
    }
    label(15, 170, 266, greenbox_save_failed ? "Could not save display size" :
          "Used when GreenBox next starts", 0, 0);
    button(219, 181, 50, "Done");
}

static void dock_icon(int x, Sprite s, const char *name) {
    int y = 3;
    stamp(s, x - s.w / 2, y + 3 + (30 - s.h) / 2);
    label(x - textwidth(name) / 2, y + 33, W, name, 1, 0);
}
static int extra_start(void) { return W >= 640 ? 352 : W >= 560 ? 302 : 202; }
static int extra_count(void) {
    int n=0;
    for(int i=0;i<6;i++) if(dock_extra & (1<<i)) n++;
    int capacity=(W-extra_start()-152)/50;
    return n < capacity ? n : capacity>0 ? capacity : 0;
}
static int task_start(void) { return extra_start()+50*extra_count(); }
static int slots(void) {
    return (W - task_start() - 62) / 90 > 0 ? (W - task_start() - 62) / 90 : 1;
}
static int task_width(void) { return (W - task_start() - 62) / slots(); }
// Keep the active client visible even when the workspace overflows the dock.
static Client *task_at(int index) {
    if (index >= slots())
        return NULL;
    int i = 0, seen = 0;
    for (Client *c = clients; c; c = c->next) {
        if (c->desk != desk)
            continue;
        if (c == active)
            seen = 1;
        if (i++ == index) {
            if (index == slots() - 1 && !seen && active)
                return active;
            return c;
        }
    }
    return NULL;
}
static void draw_dock(void) {
    int y = 3;
    rect(0, 0, W, dock_height, 15);
    rect(0, prefs[DOCK_TOP] ? dock_height - 2 : 0, W, 2, 0);
    dock_icon(27, icon_terminal, "Terminal");
    // Stack the native folder from the left half of the Notes header.
    for (int layer = -1; layer <= 1; layer++) {
        int left = 79 - 8 + layer * 6, top = y + 10 + layer * 6;
        rect(left, top, 17, 13, 15);
        for (int j = 0; j < 13; j++)
            for (int i = 0; i < 17; i++)
                if (!sample(actions, j * actions.w + i))
                    rect(left + i, top + j, 1, 1, 0);
    }
    label(79 - textwidth("Files") / 2, y + 33, W, "Files", 1, 0);
    dock_icon(126, icon_clock, "Clock");
    dock_icon(173, page, "Notes");
    if (W >= 560) {
        dock_icon(224, icon_calc, "Calc");
        dock_icon(273, icon_apps, "Windows");
    }
    if (W >= 640) {
        dock_icon(322, icon_apps, "Extras");
    }
    int added=0;
    for(int id=0;id<6 && added<extra_count();id++) if(dock_extra & (1<<id)) {
        const char *names[]={"Terminal","Files","Clock","Notes","Calc","Cards"};
        Sprite art=id==0?icon_terminal:id==2?icon_clock:id==4?icon_calc:id==5?icon_apps:page;
        dock_icon(extra_start()+25+50*added++,art,names[id]);
    }
    dock_icon(W - 32, icon_prefs, "Settings");
    for (int i = 6; i < 44; i += 3) {
        rect(task_start() - 3, y + i, 1, 1, 0);
        rect(W - 62, y + i, 1, 1, 0);
    }

    int i = 0;
    for (Client *c = task_at(0); c; c = task_at(i)) {
        int x = task_start() + i * task_width(), w = task_width() - 3;
        box(x, y + 12, w, 24, c == active ? 0 : 15);
        if (c->hidden)
            rect(x + 6, y + 27, 7, 2, 0);
        label(x + (c->hidden ? 16 : 6), y + 18, x + w - 4, c->title, 1, c == active ? 15 : 0);
        i++;
    }
    if (!i)
        label(task_start() + 9, y + 18, W - 65, "No windows", 1, 7);
}

static void draw_bar(void) {
    time_t now = time(NULL);
    struct tm *t = localtime(&now);
    char stamptext[48];
    if (prefs[MILITARY])
        strftime(stamptext, sizeof stamptext, "%a %m/%d  %H:%M", t);
    else
        snprintf(stamptext, sizeof stamptext, "%d:%02d %s  %d/%d", (t->tm_hour + 11) % 12 + 1,
                 t->tm_min, t->tm_hour < 12 ? "AM" : "PM", t->tm_mon + 1, t->tm_mday);
    rect(0, 0, W, bar_height, 0);
    rect(7, 3, 29, 16, 15);
    label(17, 5, 34, "K", 0, 0);
    label(55, 5, 85, "Edit", 0, 15);
    label(91, 5, 125, "New", 0, 15);
    if (W >= 410)
        label(132, 5, 164, "Keys", 0, 15);
    for (unsigned long i = 0; i < 4; i++) {
        int x = W / 2 - 40 + i * 20;
        char num[] = {(char)('1' + i), 0};
        if (i == desk)
            rect(x + 2, 3, 16, 16, 15);
        label(x + 7, 5, x + 19, num, 1, i == desk ? 0 : 15);
    }
    if (!prefs[DOCK])
        button(W - 84, 2, 78, "Show dock");
    else
        label(W - textwidth(stamptext) - 9, 5, W, stamptext, 1, 15);
}
// Keep desktop controls independent of root pixmap changes and ordinary client stacking.
static void panel_surface(Window *id, const char *name, int y, int h, void (*draw)(void)) {
    if (!*id) {
        XSetWindowAttributes a = {.override_redirect = True, .event_mask = ButtonPressMask};
        *id = XCreateWindow(d, root, screens[0].x, screens[0].y + y, W, h, 0, CopyFromParent,
                            InputOutput, CopyFromParent, CWOverrideRedirect | CWEventMask, &a);
        XStoreName(d, *id, name);
        Atom type = XInternAtom(d, "_NET_WM_WINDOW_TYPE_DOCK", False);
        XChangeProperty(d, *id, XInternAtom(d, "_NET_WM_WINDOW_TYPE", False), XA_ATOM, 32,
                        PropModeReplace, (unsigned char *)&type, 1);
    }
    canvas = XCreatePixmap(d, root, W, h, DefaultDepth(d, DefaultScreen(d)));
    draw();
    XSetWindowBackgroundPixmap(d, *id, canvas);
    XFreePixmap(d, canvas);
    XMoveResizeWindow(d, *id, screens[0].x, screens[0].y + y, W, h);
    XClearWindow(d, *id);
    XMapRaised(d, *id);
}
static void repaint(void) {
    if (reference) {
        reference_paper(active ? active->title : NULL);
        return;
    }
    if (active && active->full && active->monitor == 0) {
        if (bar)
            XUnmapWindow(d, bar);
        if (dock)
            XUnmapWindow(d, dock);
        return;
    }
    panel_surface(&bar, "Project K Menu", 0, bar_height, draw_bar);
    if (prefs[DOCK])
        panel_surface(&dock, "Project K Dock", prefs[DOCK_TOP] ? bar_height : H - dock_height,
                      dock_height, draw_dock);
    else if (dock)
        XUnmapWindow(d, dock);
    if (popup)
        XRaiseWindow(d, popup);
}
