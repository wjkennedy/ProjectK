#define _DARWIN_C_SOURCE
#define _XOPEN_SOURCE 700
#define _POSIX_C_SOURCE 200809L
#include <X11/Xlib.h>
#include <X11/XKBlib.h>
#include <X11/Xatom.h>
#include <X11/Xutil.h>
#include <X11/keysym.h>
#include <X11/extensions/XTest.h>
#include <signal.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

static Display *d;
static Window root, popup;
static int W, H, reference, nested;
#include "monitors.h"
#include "paint.h"
#include "root_background.h"

typedef struct Client {
    Window win, frame, closebox;
    int greenbox;
    int monitor, xephyr;
    int x, y, w, h, border, dialog, floating, hidden, full, placed, fx, fy, fw, fh;
    unsigned long order, desk;
    char title[256];
    struct Client *next;
} Client;
static Client *clients, *active;
static unsigned long desk;
#include "desktop.h"
static Atom protocols, del, take, state, netname, netactive, netlist;
static volatile sig_atomic_t done;
static const char *launcher = "k-terminal";
enum { NONE, LIST, KEYS, EDIT, SETTINGS, GBSETTINGS, KMENU, EXTRAS, ADD };
static int panel, shifted, caps, option, offset;
static int restart_wm, key_drag, key_dx, key_dy, key_x, key_y, key_w, key_h;
static int starting = 1, conflict;
static int squiggle_phase;

static void stop(int sig) {
    (void)sig;
    done = 1;
}
static int error(Display *display, XErrorEvent *e) {
    if (starting && e->error_code == BadAccess)
        conflict = 1;
    else if (e->error_code != BadWindow && e->error_code != BadDrawable) {
        char msg[128];
        XGetErrorText(display, e->error_code, msg, sizeof msg);
        fprintf(stderr, "ematewm: request %d: %s\n", e->request_code, msg);
    }
    return 0;
}
static Client *find(Window w) {
    for (Client *c = clients; c; c = c->next)
        if (c->win == w)
            return c;
    return NULL;
}
static void title(Client *c) {
    Atom type;
    int fmt;
    unsigned long n, after;
    unsigned char *p = NULL;
    XGetWindowProperty(d, c->win, netname, 0, 64, False, AnyPropertyType, &type, &fmt, &n, &after,
                       &p);
    if (!p || fmt != 8 || !n) {
        XFree(p);
        p = NULL;
        char *name = NULL;
        XFetchName(d, c->win, &name);
        p = (unsigned char *)name;
    }
    snprintf(c->title, sizeof c->title, "%s", p && *p ? (char *)p : "Untitled");
    XFree(p);
}
static void prop(Window w, Atom key, Atom type, unsigned long *data, int n) {
    XChangeProperty(d, w, key, type, 32, PropModeReplace, (unsigned char *)data, n);
}
static void publish(void) {
    XDeleteProperty(d, root, netlist);
    for (Client *c = clients; c; c = c->next)
        XChangeProperty(d, root, netlist, XA_WINDOW, 32, PropModeAppend, (unsigned char *)&c->win,
                        1);
}
static int send_protocol(Client *c, Atom a) {
    Atom *list = NULL;
    int n = 0, ok = 0;
    if (XGetWMProtocols(d, c->win, &list, &n)) {
        for (int i = 0; i < n; i++)
            if (list[i] == a)
                ok = 1;
        XFree(list);
    }
    if (ok) {
        XEvent e = {0};
        e.xclient = (XClientMessageEvent){.type = ClientMessage,
                                          .window = c->win,
                                          .message_type = protocols,
                                          .format = 32,
                                          .data.l = {(long)a, CurrentTime}};
        XSendEvent(d, c->win, False, NoEventMask, &e);
    }
    return ok;
}
static void close_active(void) {
    if (active && !send_protocol(active, del))
        XKillClient(d, active->win);
}
static void dismiss(void) {
    if (popup)
        XDestroyWindow(d, popup);
    popup = None;
    panel = NONE;
    shifted = option = caps = 0;
    key_drag = 0;
}

static void focus(Client *c);
#include "windows.h"
static void focus(Client *c) {
    static unsigned long sequence;
    Client *previous = active;
    dismiss();
    if (c && c->desk != desk)
        switch_to(c->desk);
    active = c;
    if (previous && previous != c)
        frame_art(previous);
    if (c) {
        c->order = ++sequence;
        if (c->hidden) {
            c->hidden = 0;
            XMapWindow(d, c->frame);
            sync_state(c);
        }
        frame_art(c);
    }
    Window w = c ? c->win : None;
    if (c) {
        // Keep a transient above the document that owns it.
        Window owner;
        if (c->dialog && XGetTransientForHint(d, c->win, &owner)) {
            Client *parent = find(owner);
            if (parent)
                XRaiseWindow(d, parent->frame);
        }
        XRaiseWindow(d, c->frame);
        XWMHints *h = XGetWMHints(d, w);
        if (!h || !(h->flags & InputHint) || h->input)
            XSetInputFocus(d, w, RevertToPointerRoot, CurrentTime);
        XFree(h);
        send_protocol(c, take);
    } else
        XSetInputFocus(d, PointerRoot, RevertToPointerRoot, CurrentTime);
    prop(root, netactive, XA_WINDOW, &w, 1);
    repaint();
}
static void cycle(void) {
    Client *c = active;
    do {
        c = c && c->next ? c->next : clients;
        if (!c)
            return;
        if (c->desk == desk) {
            focus(c);
            return;
        }
    } while (c != active && (active || c->next));
}
static void manage(Window w) {
    XWindowAttributes a;
    if (find(w) || !XGetWindowAttributes(d, w, &a) || a.override_redirect || a.class == InputOnly)
        return;
    Client *c = calloc(1, sizeof *c);
    if (!c)
        exit(1);
    c->win = w;
    XClassHint hint = {0};
    if (XGetClassHint(d, w, &hint)) {
        c->xephyr = hint.res_class && !strcmp(hint.res_class, "Xephyr");
        c->greenbox = hint.res_class && !strcmp(hint.res_class, "GreenBox");
        XFree(hint.res_name);
        XFree(hint.res_class);
    }
    c->desk = desk;
    prop(w, netdesk, XA_CARDINAL, &desk, 1);
    c->border = a.border_width;
    Window parent;
    c->dialog = XGetTransientForHint(d, w, &parent);
    if (c->dialog && find(parent))
        c->monitor = find(parent)->monitor;
    // Clients can advertise fullscreen before the first MapRequest.
    Atom type;
    int format;
    unsigned long n, after;
    unsigned char *data = NULL;
    if (XGetWindowProperty(d, w, netstate, 0, 64, False, XA_ATOM, &type, &format, &n, &after,
                           &data) == Success &&
        format == 32) {
        for (unsigned long i = 0; i < n; i++)
            if (((Atom *)data)[i] == netfull)
                c->full = 1;
    }
    XFree(data);
    c->floating = !c->dialog && prefs[FLOAT];
    title(c);
    c->frame = XCreateSimpleWindow(d, root, 0, 0, 1, 1, 0, 0, gray[9]);
    XSelectInput(d, c->frame,
                 SubstructureRedirectMask | SubstructureNotifyMask | ButtonPressMask |
                     ButtonReleaseMask | ButtonMotionMask | EnterWindowMask);
    // Replay ordinary presses to the application after raising its frame.
    XGrabButton(d, AnyButton, AnyModifier, c->frame, False,
                ButtonPressMask | ButtonReleaseMask | ButtonMotionMask, GrabModeSync, GrabModeAsync,
                None, None);
    XSelectInput(d, w, PropertyChangeMask);
    XAddToSaveSet(d, w);
    XSetWindowBorderWidth(d, w, 0);
    XReparentWindow(d, w, c->frame, 0, 0);
    if (!c->full && !c->greenbox && (c->floating || c->dialog)) {
        c->closebox = XCreateSimpleWindow(d, c->frame, 0, 0, closebox.w, closebox.h, 0, gray[0], gray[15]);
        XSelectInput(d, c->closebox, ButtonPressMask | ExposureMask);
        draw_closebox(c->closebox);
    }
    // Leave room to reach other windows when a client requests the whole screen.
    if (c->floating && !reference) {
        a.width = clamp(a.width, 160, W * 4 / 5);
        a.height = clamp(a.height, 80, (bottom() - worktop()) * 4 / 5);
        XSizeHints hints;
        long supplied;
        if (XGetWMNormalHints(d, w, &hints, &supplied) && (hints.flags & USPosition)) {
            c->placed = 1;
            c->monitor = screen_at(a.x, a.y, 0);
            c->x = a.x;
            c->y = a.y;
        }
    }
    c->fw = a.width;
    c->fh = a.height;
    if (!c->floating && !c->dialog)
        c->fw = c->fh = 0;
    layout(c, a.width, a.height);
    XMapWindow(d, w);
    XMapWindow(d, c->frame);
    if (c->closebox) XMapWindow(d, c->closebox);
    present_from_bottom(c);
    sync_state(c);
    c->next = clients;
    clients = c;
    publish();
    focus(c);
}
static void remove_client(Client *c, int exiting) {
    Client **link = &clients;
    while (*link != c)
        link = &(*link)->next;
    *link = c->next;
    XSelectInput(d, c->win, NoEventMask);
    XReparentWindow(d, c->win, root, c->x, c->y);
    XSetWindowBorderWidth(d, c->win, c->border);
    XRemoveFromSaveSet(d, c->win);
    XDeleteProperty(d, c->win, state);
    if (exiting)
        XMapWindow(d, c->win);
    XDeleteProperty(d, c->win, netstate);
    XDeleteProperty(d, c->win, netdesk);
    if (dragging == c->win)
        dragging = None;
    if (c->closebox)
        XDestroyWindow(d, c->closebox);
    XDestroyWindow(d, c->frame);
    if (!exiting) {
        publish();
        Window owner = None;
        if (c->dialog)
            XGetTransientForHint(d, c->win, &owner);
        if (c == active) {
            active = NULL;
            focus(find(owner) ? find(owner) : visible());
        } else {
            if (panel == LIST)
                dismiss();
            repaint();
        }
    }
    free(c);
}
#include "launch.h"
static void run_app(const char *program) {
    spawn_program(program, NULL, NULL, ConnectionNumber(d));
}
static void toggle_app(const char *program, const char *title_prefix) {
    size_t n = strlen(title_prefix);
    for (Client *c = clients; c; c = c->next) {
        if (strncmp(c->title, title_prefix, n))
            continue;
        if (c == active && !c->hidden)
            minimize(c);
        else {
            c->hidden = 0;
            XMapWindow(d, c->frame);
            sync_state(c);
            focus(c);
        }
        return;
    }
    run_app(program);
}
static void animate_dialogs(void) {
    int have = 0;
    for (Client *c = clients; c; c = c->next)
        if (c->dialog && !c->hidden) {
            have = 1;
            frame_art(c);
        }
    if (have)
        squiggle_phase ^= 1;
}
static void restore_wallpaper(void) {
    const char *home = getenv("HOME");
    char path[4096];
    if (!reference && home &&
        snprintf(path, sizeof path, "%s/.project-k-background", home) < (int)sizeof path &&
        !access(path, R_OK))
        spawn_program("k-background", "--restore", NULL, ConnectionNumber(d));
}
static int count(void) {
    int n = 0;
    for (Client *c = clients; c; c = c->next)
        n++;
    return n;
}
static const char *kmenu[] = {"Settings", "Keys", "Extras", "Add to dock...", "Restart K", "Exit K"};
static const char *extras[] = {"Cards", "Calculator", "Windows", "Newton Calculator", "Newton Dates", "Newton Names"};
static const char *additems[] = {"Terminal", "Files", "Clock", "Notes", "Calculator", "Cards"};
static const char *addprograms[] = {"k-terminal", "k-files", "k-clock", "k-notes", "xcalc", "k-cards"};
static const char *edits[] = {"Undo", "Cut", "Copy", "Paste", "Select All"};
static void show(int kind, int start) {
    dismiss();
    panel = kind;
    int w = 210, h = 5 * 17 + 4, x = 44, y;
    if (kind == KMENU || kind == ADD) h = 106;
    if (kind == EXTRAS) h = 106;
    if (kind == SETTINGS || kind == GBSETTINGS) {
        w = 284;
        h = kind == SETTINGS ? 320 : 202;
    }
    if (kind == KEYS) {
        w = keyboard.w;
        h = keyboard.h;
    }
    if (kind == LIST) {
        int rows = (reference ? H - 60 : bottom() - worktop() - 21) / 17, n = count();
        if (start >= n || start < 0)
            start = 0;
        offset = start;
        h = 4 + 17 * (1 + (n - start > rows ? n - start : rows));
        x = W - w - 5;
    }
    if (kind == EDIT)
        w = 102;
    if (kind == KEYS)
        x = (W - w) / 2;
    y = kind == LIST ? 15 : H - 19 - h;
    if (!reference) {
        if (kind == KMENU || kind == ADD || kind == EXTRAS) { x=4; y=bar_height; }
        if (kind == EDIT) {
            x = 48;
            y = bar_height;
        }
        if (kind == LIST) {
            y = worktop();
            x = W >= 420 ? 150 : W - w - 5;
        }
        if (kind == KEYS)
            y = bottom() - h;
        if (y + h > H)
            y = H - h;
    }
    if (kind == SETTINGS || kind == GBSETTINGS) {
        x = (W - w) / 2;
        y = bottom() - worktop() >= h ? worktop() + (bottom() - worktop() - h) / 2 : (H - h) / 2;
    }
    canvas = XCreatePixmap(d, root, w, h, DefaultDepth(d, DefaultScreen(d)));
    if (kind == SETTINGS)
        settings_panel();
    else if (kind == GBSETTINGS)
        greenbox_settings_panel();
    else if (kind == KEYS)
        stamp(keyboard, 0, 0);
    else {
        rect(0, 0, w, h, 0);
        rect(2, 2, w - 4, h - 4, 15);
        if (kind == LIST) {
            int i = 0;
            for (Client *c = clients; c; c = c->next, i++) {
                if (i < offset)
                    continue;
                int top = 2 + 17 * (i - offset);
                if (top >= h - 19)
                    break;
                if (c == active)
                    rect(2, top, w - 4, 17, 0);
                char prefix[] = {(char)('1' + c->desk), c->hidden ? '-' : '.', 0};
                label(7, top + 2, 25, prefix, 1, c == active ? 15 : 0);
                label(26, top + 2, w - 6, c->title, 0, c == active ? 15 : 0);
            }
            label(7, h - 17, w - 6, count() > (h - 21) / 17 ? "More..." : "+ New", 0, 0);
        } else if (kind == KMENU || kind == EXTRAS || kind == ADD) {
            const char **items = kind == KMENU ? kmenu : kind == EXTRAS ? extras : additems;
            for (int i = 0; i < 6; i++) {
                if(kind==ADD && (dock_extra & (1<<i))) label(7,4+i*17,22,"+",0,0);
                label(kind==ADD?23:7, 4 + i * 17, w - 6, items[i], 0, 0);
            }
        } else
            for (int i = 0; i < 5; i++)
                label(7, 4 + i * 17, w - 6, edits[i], 0, 0);
    }
    XSetWindowAttributes attr = {
        .override_redirect = True, .background_pixmap = canvas, .event_mask = ButtonPressMask | ButtonReleaseMask | PointerMotionMask};
    popup = XCreateWindow(d, root, screens[0].x + x, screens[0].y + y, w, h, 0, CopyFromParent,
                          InputOutput, CopyFromParent,
                          CWOverrideRedirect | CWBackPixmap | CWEventMask, &attr);
    XFreePixmap(d, canvas);
    XStoreName(d,popup,kind==KMENU?"K Menu":kind==EXTRAS?"Extras":kind==ADD?"Dock items":kind==SETTINGS?"Settings":kind==GBSETTINGS?"GreenBox Settings":kind==KEYS?"Keys":"K panel");
    XMapRaised(d, popup);
}
static int have_xtest;
static void key(KeySym sym, int down) {
    KeyCode k = XKeysymToKeycode(d, sym);
    if (k)
        XTestFakeKeyEvent(d, k, down, 0);
}
static void typekey(KeySym sym, int ctrl) {
    if (!active || !sym)
        return;
    int upper = shifted ^ (caps && sym >= 'a' && sym <= 'z');
    if (!have_xtest) {
        // Rootless XQuartz may omit XTEST. Deliver only to the selected application.
        XEvent press = {0};
        press.xkey = (XKeyEvent){.type = KeyPress,
                                 .display = d,
                                 .window = active->win,
                                 .root = root,
                                 .same_screen = True,
                                 .time = CurrentTime,
                                 .keycode = XKeysymToKeycode(d, sym),
                                 .state = (ctrl ? ControlMask : 0) | (option ? Mod1Mask : 0) |
                                          (upper ? ShiftMask : 0)};
        if (press.xkey.keycode) {
            XSendEvent(d, active->win, False, KeyPressMask, &press);
            press.type = KeyRelease;
            XSendEvent(d, active->win, False, KeyReleaseMask, &press);
        }
        shifted = option = 0;
        return;
    }
    if (ctrl)
        key(XK_Control_L, 1);
    if (option)
        key(XK_Alt_L, 1);
    if (upper)
        key(XK_Shift_L, 1);
    key(sym, 1);
    key(sym, 0);
    if (upper)
        key(XK_Shift_L, 0);
    if (option)
        key(XK_Alt_L, 0);
    if (ctrl)
        key(XK_Control_L, 0);
    shifted = option = 0;
}
static void keyboard_click(int x, int y) {
    // Positions in the native 480x320 recording
    x += 63;
    y += 168;
    if (x < 70 || x >= 408 || y < 176)
        return;
    KeySym k = 0;
    if (y < 200)
        k = x < 83 ? '`' : x >= 371 ? XK_BackSpace : "1234567890-="[(x - 83) / 24];
    else if (y < 223)
        k = x < 95 ? XK_Tab : "qwertyuiop[]\\"[(x - 95) / 24];
    else if (y < 246) {
        if (x < 107) {
            caps = !caps;
            return;
        }
        k = x >= 371 ? XK_Return : "asdfghjkl;'"[(x - 107) / 24];
    } else if (y < 269) {
        if (x < 119 || x >= 359) {
            shifted = !shifted;
            return;
        }
        k = "zxcvbnm,./"[(x - 119) / 24];
    } else if (x >= 395) {
        dismiss();
        return;
    } else if (x < 107) {
        show(LIST, 0);
        return;
    } else if (x < 167) {
        option = !option;
        return;
    } else if (x < 371)
        k = x < 323 ? XK_space : x < 347 ? XK_Left : XK_Right;
    typekey(k, 0);
}
static void click(XButtonEvent e) {
    int x = e.x, y = e.y;
    if (e.window == popup) {
        int i = (y - 2) / 17;
        if (panel == KMENU) {
            if (i == 0) show(SETTINGS, 0);
            if (i == 1) show(KEYS, 0);
            if (i == 2) show(EXTRAS, 0);
            if (i == 3) show(ADD, 0);
            if (i == 4 || i == 5) { restart_wm = i == 4; done = 1; }
            return;
        }
        if (panel == EXTRAS) {
            dismiss();
            if (i == 0) toggle_app("k-cards", "Cards");
            if (i == 1) run_app("xcalc");
            if (i == 2) show(LIST, 0);
            if (i >= 3 && i < 6) {
                const char *symbols[] = {"calculator", "calendar", "cardfile"};
                spawn_program("greenbox", symbols[i - 3], NULL, ConnectionNumber(d));
            }
            return;
        }
        if (panel == ADD && i >= 0 && i < 6) {
            dock_extra ^= 1 << i;
            save_settings();
            dismiss();
            repaint();
            return;
        }
        if (panel == GBSETTINGS) {
            if (y >= 36 && y < 166 && x >= 15 && x < 270) {
                greenbox_size = (y - 36) / 22;
                save_greenbox_display();
                show(GBSETTINGS, 0);
            } else if (y >= 181 && x >= 219) show(SETTINGS, 0);
            return;
        }
        if (panel == SETTINGS) {
            if ((y>=224 && y<243 && ((x>=15 && x<75) || (x>=80 && x<145))) || (y>=266 && y<280) || (y>=300 && y<312 && x>=15 && x<263)) {
                unsigned long colors[]={0xffd0d0,0xffdca0,0xffffa0,0xd0ff90,0xa0ffb0,0x80ffe0,
                                        0x80ffff,0xa0d0ff,0xb0b0ff,0xe0a0ff,0xffa0e0,0xffffff};
                unsigned long rgb=tint;
                if(y<243) rgb=x<80?0xffffff:0x70ffe0;
                else if(y<280 && x>=15 && x<267) rgb=colors[(x-15)/21];
                else if(y>=300) {
                    int ch=(x-15)/84, pos=(x-15)%84;
                    if(pos>79) pos=79;
                    int shift=16-ch*8;
                    rgb=(rgb & ~(255UL<<shift)) | ((unsigned long)(pos*255/79)<<shift);
                }
                palette(rgb);
                XChangeProperty(d,root,XInternAtom(d,"_K_BACKLIGHT",False),XA_CARDINAL,32,PropModeReplace,(unsigned char*)&rgb,1);
                for(Client *c=clients;c;c=c->next) {
                    XEvent ev={0};ev.xexpose.type=Expose;ev.xexpose.window=c->win;
                    XSendEvent(d,c->win,False,ExposureMask,&ev);
                }
                tint_root();save_settings();repaint();show(SETTINGS,0);return;
            }
            if (y >= 175 && y < 194 && x >= 169 && x < 235) {
                show(GBSETTINGS, 0);
                return;
            }
            if (y >= 175 && y < 194 && x >= 83 && x < 165 && !save_failed) {
                dismiss();
                run_app("k-background");
                return;
            }
            if (y >= 35 && y < 167)
                prefs[(y - 35) / 22] ^= 1;
            else if (y >= 174 && y < 195 && x >= 14 && x < 80) {
                memset(prefs, 0, sizeof prefs);
                prefs[DOCK] = prefs[DOCK_TOP] = prefs[FLOAT] = 1;
            } else {
                if (y >= 174 && x >= 239)
                    dismiss();
                return;
            }
            apply_settings();
            show(SETTINGS, 0);
            return;
        }
        if (panel == KEYS) {
            if (y < 8) {
                key_drag = 1;
                key_dx = x; key_dy = y;
                return;
            }
            key_x = x; key_y = y; key_w = key_h = 1;
            int row = y < 32 ? 0 : y < 55 ? 1 : y < 78 ? 2 : y < 101 ? 3 : 4;
            int starts[] = {20,32,44,56,104};
            int top[] = {8,32,55,78,101};
            int left = starts[row];
            key_x = x < left ? 7 : left + (x-left)/24*24;
            key_y = top[row]; key_w = x < left ? left-7 : 24; key_h = 22;
            if (row == 4 && x >= 104 && x < 260) { key_x=104; key_w=156; }
            if(row==0 && x>=308) { key_x=308;key_w=37; }
            if(row==2 && x>=308) { key_x=308;key_w=37; }
            if(row==3 && x>=296) { key_x=296;key_w=49; }
            XSetForeground(d,gc,gray[0]^gray[15]);
            XSetFunction(d,gc,GXxor);
            XFillRectangle(d,popup,gc,key_x,key_y,key_w,key_h);
            XSetFunction(d,gc,GXcopy);
            keyboard_click(x, y);
            return;
        }
        if (panel == EDIT && i >= 0 && i < 5)
            typekey("zxcva"[i], 1);
        if (panel == LIST) {
            int rows = (reference ? H - 60 : bottom() - worktop() - 21) / 17;
            if (i >= rows || i + offset >= count()) {
                if (count() > rows) {
                    show(LIST, offset + rows);
                    return;
                }
                run_app(launcher);
            } else {
                Client *c = clients;
                for (int j = 0; j < i + offset; j++)
                    c = c->next;
                focus(c);
                return;
            }
        }
        dismiss();
        return;
    }
    if (panel) {
        int old = panel;
        dismiss();
        if (reference || (e.window == dock && x >= W - 62 && old == SETTINGS))
            return;
    }
    if (!reference && e.window == bar) {
        if (x >= W / 2 - 40 && x < W / 2 + 40)
            workspace((x - W / 2 + 40) / 20, e.state & ShiftMask ? active : NULL);
        else if (x < 50)
            show(KMENU, 0);
        else if (x < 86)
            show(EDIT, 0);
        else if (x < 126)
            run_app(launcher);
        else if (x < 164 && W >= 410)
            show(KEYS, 0);
        else if (!prefs[DOCK] && x >= W - 84) {
            prefs[DOCK] = 1;
            apply_settings();
        } else if (x >= W - 105)
            show(SETTINGS, 0);
        return;
    }
    if (!reference && e.window == dock) {
        if (e.button == Button3)
            show(KMENU, 0);
        else if (x < 54)
            toggle_app("k-terminal", "Terminal");
        else if (x < 103)
            toggle_app("k-files", "Files");
        else if (x < 150)
            toggle_app("k-clock", "Clock");
        else if (x < 202)
            toggle_app("k-notes", "Notes");
        else if (W >= 560 && x < 252)
            run_app("xcalc");
        else if (W >= 560 && x < 302)
            show(LIST, 0);
        else if (x < extra_start()) show(EXTRAS, 0);
        else if (x < task_start()) {
            int slot=(x-extra_start())/50;
            for(int id=0;id<6;id++) if(dock_extra & (1<<id)) {
                if(!slot--) { toggle_app(addprograms[id], additems[id]);break; }
            }
        }
        else if (x >= W - 62)
            show(SETTINGS, 0);
        else {
            int i = (x - task_start()) / task_width();
            Client *c = task_at(i);
            if (c && c == active)
                minimize(c);
            else if (c)
                focus(c);
        }
        return;
    }
    if (e.window != root)
        return;
    if (!reference) {
        if (e.button == Button3) {
            show(KMENU, 0);
            int px=e.x_root, py=e.y_root;
            if(px>screens[0].x+W-210) px=screens[0].x+W-210;
            if(py>screens[0].y+H-106) py=screens[0].y+H-106;
            XMoveWindow(d,popup,px,py);
        }
        return;
    }
    if (e.button == Button3 || (y < 15 && x > W - 110) || (y < 37 && (x < 18 || x > W - 40)))
        show(LIST, 0);
    else if (y >= H - 18) {
        if (x < 23)
            show(SETTINGS, 0);
        else if (x < 48)
            show(EDIT, 0);
        else if (x < 78)
            show(KEYS, 0);
        else if (x < 116)
            run_app(launcher);
        else if (x >= W - 22)
            close_active();
    }
}
static void handle(XEvent e) {
    Client *c;
    switch (e.type) {
    case MappingNotify:
        XRefreshKeyboardMapping(&e.xmapping);
        update_option_keys();
        break;
    case MapRequest:
        c = find(e.xmaprequest.window);
        if (c) {
            XMapWindow(d, c->win);
            focus(c);
        } else
            manage(e.xmaprequest.window);
        break;
    case ConfigureRequest: {
        XConfigureRequestEvent r = e.xconfigurerequest;
        c = find(r.window);
        if (c) {
            if (!c->full && (c->dialog || c->floating))
                layout(c, r.value_mask & CWWidth ? r.width : c->w,
                       r.value_mask & CWHeight ? r.height : c->h);
            else
                configure(c);
        } else {
            XWindowChanges wc = {r.x, r.y, r.width, r.height, r.border_width, r.above, r.detail};
            XConfigureWindow(d, r.window, r.value_mask, &wc);
        }
        break;
    }
    case UnmapNotify:
        c = find(e.xunmap.window);
        if (c && e.xunmap.event == c->frame)
            remove_client(c, 0);
        break;
    case DestroyNotify:
        c = find(e.xdestroywindow.window);
        if (c)
            remove_client(c, 0);
        break;
    case PropertyNotify:
        c = find(e.xproperty.window);
        if (c && (e.xproperty.atom == XA_WM_NAME || e.xproperty.atom == netname)) {
            title(c);
            frame_art(c);
            repaint();
        }
        break;
    case ClientMessage:
        c = find(e.xclient.window);
        if (e.xclient.message_type == netcurrent)
            workspace(e.xclient.data.l[0], NULL);
        else if (c && e.xclient.message_type == netdesk && (unsigned long)e.xclient.data.l[0] < 4) {
            c->desk = e.xclient.data.l[0];
            prop(c->win, netdesk, XA_CARDINAL, &c->desk, 1);
            workspace(desk, NULL);
        } else if (c && e.xclient.message_type == netactive)
            focus(c);
        else if (c && e.xclient.message_type == change_state && e.xclient.data.l[0] == IconicState)
            minimize(c);
        else if (c && e.xclient.message_type == netclose) {
            focus(c);
            close_active();
        } else if (c && e.xclient.message_type == netstate &&
                   ((Atom)e.xclient.data.l[1] == netfull || (Atom)e.xclient.data.l[2] == netfull)) {
            int op = e.xclient.data.l[0];
            fullscreen(c, op == 2 ? !c->full : op == 1);
        }
        break;
    case EnterNotify:
        c = frame_client(e.xcrossing.window);
        if (prefs[FOLLOW] && c && active != c && !panel && !dragging &&
            e.xcrossing.mode == NotifyNormal)
            focus(c);
        break;
    case Expose:
        c = closebox_client(e.xexpose.window);
        if (c && e.xexpose.count == 0)
            draw_closebox(c->closebox);
        break;
    case ButtonRelease:
        key_drag = 0;
        if (panel == KEYS && popup) XClearWindow(d,popup);
        dragging = None;
        break;
    case MotionNotify:
        if (key_drag && panel == KEYS) {
            XMoveWindow(d,popup,e.xmotion.x_root-key_dx,e.xmotion.y_root-key_dy);
            break;
        }
        motion(e.xmotion);
        break;
    case ButtonPress:
        c = closebox_client(e.xbutton.window);
        if (c) {
            focus(c);
            close_active();
        } else if (frame_client(e.xbutton.window))
            frame_press(e.xbutton);
        else
            click(e.xbutton);
        break;
    case KeyPress:
        switch (XLookupKeysym(&e.xkey, 0)) {
        case XK_1:
        case XK_2:
        case XK_3:
        case XK_4:
            workspace(XLookupKeysym(&e.xkey, 0) - XK_1, e.xkey.state & ShiftMask ? active : NULL);
            break;
        case XK_d:
            prefs[DOCK] ^= 1;
            apply_settings();
            break;
        case XK_m:
            minimize(active);
            break;
        case XK_f:
            if (active)
                fullscreen(active, !active->full);
            break;
        case XK_space:
            toggle_float(active);
            break;
        case XK_p:
            show(SETTINGS, 0);
            break;
        case XK_w:
            show(LIST, 0);
            break;
        case XK_Tab:
            cycle();
            break;
        case XK_F4:
            close_active();
            break;
        case XK_Return:
            run_app(launcher);
            break;
        case XK_q:
            if (nested && (e.xkey.state & ShiftMask))
                done = 1;
            break;
        case XK_Escape:
            dismiss();
            break;
        }
        break;
    case ConfigureNotify:
        if (e.xconfigure.window == root) {
            dragging = None;
            update_screens(e.xconfigure.width, e.xconfigure.height);
            restore_wallpaper();
            dismiss();
            for (c = clients; c; c = c->next)
                relayout(c);
            workarea();
            repaint();
        }
        break;
    }
}
int main(int argc, char **argv) {
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--reference"))
            reference = 1;
        else if (!strcmp(argv[i], "--nested"))
            nested = 1;
        else if (!strcmp(argv[i], "--new") && i + 1 < argc)
            launcher = argv[++i];
        else {
            fprintf(stderr, "usage: ematewm [--reference] [--new executable]\n");
            return 2;
        }
    }
    d = XOpenDisplay(NULL);
    if (!d) {
        fprintf(stderr, "Cannot open DISPLAY\n");
        return 1;
    }
    root = DefaultRootWindow(d);
    update_screens(DisplayWidth(d, DefaultScreen(d)), DisplayHeight(d, DefaultScreen(d)));
    if (W < 360 || H < 240) {
        fprintf(stderr, "Need at least 360x240\n");
        return 1;
    }
    XSetErrorHandler(error);
    XSelectInput(d, root,
                 SubstructureRedirectMask | SubstructureNotifyMask | ButtonPressMask |
                     StructureNotifyMask);
    XSync(d, False);
    if (conflict) {
        fprintf(stderr, "Another window manager owns this screen\n");
        return 1;
    }
    starting = 0;
    update_option_keys();
    int event_base, error_base, major, minor;
    have_xtest = XTestQueryExtension(d, &event_base, &error_base, &major, &minor);
    fprintf(stderr, "Project K on %s, %d screen(s), dock area %dx%d%+d%+d\n", DisplayString(d),
            nscreens, W, H, screens[0].x, screens[0].y);
    protocols = XInternAtom(d, "WM_PROTOCOLS", False);
    del = XInternAtom(d, "WM_DELETE_WINDOW", False);
    take = XInternAtom(d, "WM_TAKE_FOCUS", False);
    state = XInternAtom(d, "WM_STATE", False);
    netname = XInternAtom(d, "_NET_WM_NAME", False);
    netlist = XInternAtom(d, "_NET_CLIENT_LIST", False);
    netactive = XInternAtom(d, "_NET_ACTIVE_WINDOW", False);
    initpaint();
    if (!reference) {
        XSetWindowBackground(d, root, gray[11]);
        XClearWindow(d, root);
    }
    load_settings();
    if(!reference) tint_root();
    XChangeProperty(d,root,XInternAtom(d,"_K_BACKLIGHT",False),XA_CARDINAL,32,PropModeReplace,(unsigned char*)&tint,1);
    set_pointer();
    init_ewmh();
    restore_wallpaper();
    KeySym shortcuts[] = {XK_Tab, XK_F4, XK_Return, XK_Escape, XK_d,
                          XK_m,   XK_f,  XK_space,  XK_p,      XK_w};
    unsigned locks[] = {0, LockMask, Mod2Mask, LockMask | Mod2Mask};
    for (size_t i = 0; i < sizeof shortcuts / sizeof *shortcuts; i++)
        for (int j = 0; j < 4; j++)
            XGrabKey(d, XKeysymToKeycode(d, shortcuts[i]), Mod1Mask | locks[j], root, False,
                     GrabModeAsync, GrabModeAsync);
    for (int i = 0; i < 4; i++)
        for (int j = 0; j < 4; j++)
            for (int shift = 0; shift < 2; shift++)
                XGrabKey(d, XKeysymToKeycode(d, XK_1 + i),
                         Mod1Mask | locks[j] | (shift ? ShiftMask : 0), root, False, GrabModeAsync,
                         GrabModeAsync);
    if (nested)
        for (int j = 0; j < 4; j++)
            XGrabKey(d, XKeysymToKeycode(d, XK_q), Mod1Mask | ShiftMask | locks[j], root, False,
                     GrabModeAsync, GrabModeAsync);
    signal(SIGCHLD, SIG_IGN);
    signal(SIGINT, stop);
    signal(SIGTERM, stop);
    signal(SIGHUP, stop);
    Window rr, parent, *children = NULL;
    unsigned n = 0;
    XQueryTree(d, root, &rr, &parent, &children, &n);
    for (unsigned i = 0; i < n; i++) {
        XWindowAttributes a;
        if (XGetWindowAttributes(d, children[i], &a) && a.map_state == IsViewable)
            manage(children[i]);
    }
    XFree(children);
    if (!active)
        repaint();
    workarea();
    struct pollfd fd = {ConnectionNumber(d), POLLIN, 0};
    time_t minute = time(NULL) / 60;
    while (!done) {
        while (!done && XPending(d)) {
            XEvent e;
            XNextEvent(d, &e);
            handle(e);
        }
        if (!reference && time(NULL) / 60 != minute) {
            minute = time(NULL) / 60;
            repaint();
        }
        if (!reference)
            animate_dialogs();
        XFlush(d);
        if (!done)
            poll(&fd, 1, 250);
    }
    dismiss();
    while (clients)
        remove_client(clients, 1);
    XDeleteProperty(d, root, netcurrent);
    XDeleteProperty(d, root, netcount);
    if (dock)
        XDestroyWindow(d, dock);
    if (bar)
        XDestroyWindow(d, bar);
    XUndefineCursor(d, root);
    XDeleteProperty(d, root, netcheck);
    XDeleteProperty(d, root, supported);
    XDeleteProperty(d, root, netarea);
    XDeleteProperty(d, root, netactive);
    XDeleteProperty(d, root, netlist);
    XSetWindowBackgroundPixmap(d, root, None);
    XClearWindow(d, root);
    XCloseDisplay(d);
    if (restart_wm) execvp(argv[0],argv);
    return 0;
}
