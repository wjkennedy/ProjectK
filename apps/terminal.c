#include "app.h"
#include <vterm.h>
#include <sys/ioctl.h>
#include <sys/wait.h>
#ifdef __APPLE__
#include <util.h>
#else
#include <pty.h>
#endif

enum { HISTORY = 1500, BAR = 26 };
typedef struct {
    VTermScreenCell *cells;
    int n;
} Row;
static Row history[HISTORY];
static int head, stored, scroll, cols, rows, cw, ch, base, master, show_cursor = 1, alternate;
#include "minico.h"
static int anchor = -1, endpos = -1, selecting;
static char *selection, *copied;
static Atom clipboard, utf8, targets;
static VTerm *vt;
static VTermScreen *screen;
static pid_t shell;
static char pending[131072];
static size_t queued;
static int menu_open, menu_x, menu_y, quitting;
static char typed[4096], status_text[100];
static size_t typed_len;
static const char *term_actions[] = {"Cut", "Copy", "Paste", "Assist", "New terminal", "Scroll to bottom", "Font size", "Manage Assist / MCP..."};
enum { MENU_W = 178, MENU_ROW = 20, MENU_H = 164 };
static int64_t now_ms(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (int64_t)t.tv_sec*1000 + t.tv_nsec/1000000;
}
static void tell(const char *s) { snprintf(status_text,sizeof status_text,"%s",s); }
#include "assist.h"
static int push(int n, const VTermScreenCell *cells, void *unused) {
    (void)unused;
    Row *line = &history[head];
    void *p = realloc(line->cells, n * sizeof *cells);
    if (!p)
        return 0;
    line->cells = p;
    line->n = n;
    memcpy(p, cells, n * sizeof *cells);
    head = (head + 1) % HISTORY;
    if (stored < HISTORY)
        stored++;
    if (scroll && scroll < stored)
        scroll++;
    return 1;
}
static int clear_history(void *unused) {
    (void)unused;
    scroll = stored = head = 0;
    return 1;
}
static int prop(VTermProp key, VTermValue *v, void *unused) {
    (void)unused;
    if (key == VTERM_PROP_CURSORVISIBLE)
        show_cursor = v->boolean;
    if (key == VTERM_PROP_ALTSCREEN) {
        alternate = v->boolean;
        scroll = 0;
    }
    return 1;
}
static const VTermScreenCallbacks callbacks = {
    .sb_pushline = push, .sb_clear = clear_history, .settermprop = prop};
static void output(const char *s, size_t n, void *unused) {
    (void)unused;
    if (n <= sizeof pending - queued) {
        memcpy(pending + queued, s, n);
        queued += n;
    }
}
static VTermScreenCell cell_at(int y, int x) {
    VTermScreenCell cell = {0};
    if (y < scroll) {
        Row *r = &history[(head + HISTORY + y - scroll) % HISTORY];
        if (x < r->n)
            cell = r->cells[x];
    } else
        vterm_screen_get_cell(screen, (VTermPos){y - scroll, x}, &cell);
    return cell;
}
static void size_grid(void) {
    int w = (W - 12) / cw, h = (H - BAR - 6) / ch;
    if (w < 2)
        w = 2;
    if (h < 1)
        h = 1;
    if (w == cols && h == rows)
        return;
    cols = w;
    rows = h;
    anchor = -1;
    if (vt) {
        vterm_set_size(vt, h, w);
        struct winsize ws = {.ws_col = w, .ws_row = h};
        ioctl(master, TIOCSWINSZ, &ws);
    }
}
static void draw(void) {
    app_begin();
    VTermPos cursor;
    vterm_state_get_cursorpos(vterm_obtain_state(vt), &cursor);
    int start = anchor < endpos ? anchor : endpos, stop = anchor > endpos ? anchor : endpos;
    for (int y = 0; y < rows; y++)
        for (int x = 0; x < cols; x++) {
            VTermScreenCell cell = cell_at(y, x);
            uint32_t c = cell.chars[0];
            int index = y * cols + x;
            int invert = cell.attrs.reverse ^ (anchor >= 0 && index >= start && index <= stop) ^
                         (show_cursor && !scroll && y == cursor.row && x == cursor.col);
            int px = 6 + x * cw, py = 3 + y * ch;
            if (invert)
                rect(px, py, cw, ch, 0);
            if (c && c != UINT32_MAX && !cell.attrs.conceal) {
                if (c > 65535)
                    c = '?';
                XChar2b letter = {c >> 8, c & 255};
                XSetForeground(d, gc, gray[invert ? 15 : 0]);
                if (minico_active && c >= 32 && c <= 126)
                    draw_minico(px, py, c, cell.attrs.bold);
                else {
                    XRectangle clip = {px, py, cw, ch};
                    if (minico_active)
                        XSetClipRectangles(d, gc, 0, 0, &clip, 1, Unsorted);
                    XDrawString16(d, canvas, gc, px, py + base, &letter, 1);
                    if (cell.attrs.bold)
                        XDrawString16(d, canvas, gc, px + 1, py + base, &letter, 1);
                    if (minico_active)
                        XSetClipMask(d, gc, None);
                }
            }
            if (cell.attrs.underline)
                rect(px, py + ch - 1, cw, 1, invert ? 15 : 0);
        }
    rect(0, H - BAR, W, BAR, 15);
    rect(0, H - BAR, W, 2, 0);
    char info[96];
    snprintf(info,sizeof info,"%d x %d   /   %d lines up",cols,rows,scroll);
    label(8,H-18,W-4,*status_text ? status_text : info,1,0);
    if (menu_open) {
        box(menu_x,menu_y,MENU_W,MENU_H,15);
        for (int i=0;i<8;i++)
            label(menu_x+9,menu_y+5+i*MENU_ROW,W,term_actions[i],0,0);
    }
    app_present();
}
static int position(int x, int y) {
    int col = (x - 6) / cw, row = (y - 3) / ch;
    return (row < 0       ? 0
            : row >= rows ? rows - 1
                          : row) *
               cols +
           (col < 0       ? 0
            : col >= cols ? cols - 1
                          : col);
}
static int capture_selection(void) {
    if (anchor < 0)
        return 0;
    int i = anchor < endpos ? anchor : endpos, last = anchor > endpos ? anchor : endpos;
    char *p = malloc((size_t)(last - i + 2) * 5);
    if (!p)
        return 0;
    free(selection);
    selection = p;
    for (; i <= last; i++) {
        uint32_t c = cell_at(i / cols, i % cols).chars[0];
        if (!c)
            c = ' ';
        if (c < 128)
            *p++ = c;
        else if (c < 2048) {
            *p++ = 192 | (c >> 6);
            *p++ = 128 | (c & 63);
        } else if (c <= 65535) {
            *p++ = 224 | (c >> 12);
            *p++ = 128 | ((c >> 6) & 63);
            *p++ = 128 | (c & 63);
        } else if (c != UINT32_MAX)
            *p++ = '?';
        if (i % cols == cols - 1 && i < last) {
            while (p > selection && p[-1] == ' ')
                p--;
            *p++ = '\n';
        }
    }
    *p = 0;
    XSetSelectionOwner(d, XA_PRIMARY, win, CurrentTime);
    return 1;
}
static void copy_selection(void) {
    if (!capture_selection()) return;
    char *snapshot = strdup(selection);
    if (!snapshot) return;
    free(copied);
    copied = snapshot;
    XSetSelectionOwner(d, clipboard, win, CurrentTime);
}
static void reply(XSelectionRequestEvent r) {
    XEvent e = {0};
    e.xselection = (XSelectionEvent){.type = SelectionNotify,
                                     .display = d,
                                     .requestor = r.requestor,
                                     .selection = r.selection,
                                     .target = r.target,
                                     .time = r.time,
                                     .property = None};
    const char *value = r.selection == clipboard ? copied : selection;
    Atom key = r.property ? r.property : r.target;
    if (r.target == targets) {
        Atom types[] = {targets, utf8, XA_STRING};
        XChangeProperty(d, r.requestor, key, XA_ATOM, 32, PropModeReplace, (unsigned char *)types,
                        3);
        e.xselection.property = key;
    } else if (value && (r.target == XA_STRING || r.target == utf8)) {
        XChangeProperty(d, r.requestor, key, r.target, 8, PropModeReplace,
                        (unsigned char *)value, strlen(value));
        e.xselection.property = key;
    }
    XSendEvent(d, r.requestor, False, 0, &e);
}
static void paste(Atom source) { typed_len=0; XConvertSelection(d, source, utf8, clipboard, win, CurrentTime); }
static void receive_paste(Atom key) {
    unsigned char *p = NULL;
    Atom type;
    int fmt;
    unsigned long n, remaining;
    if (!key)
        return;
    if (XGetWindowProperty(d, win, key, 0, 16384, True, AnyPropertyType, &type, &fmt, &n,
                           &remaining, &p) == Success &&
        fmt == 8 && !remaining && n + 32 < sizeof pending - queued) {
        vterm_keyboard_start_paste(vt);
        // Keep pasted shell input editable until the user presses Return.
        for (unsigned long i = 0; i < n; i++)
            if (p[i] < 32 || p[i] == 127)
                p[i] = ' ';
        output((char *)p, n, NULL);
        vterm_keyboard_end_paste(vt);
    }
    XFree(p);
}
static void move_scroll(int delta) {
    if (alternate)
        return;
    scroll += delta;
    if (scroll < 0)
        scroll = 0;
    if (scroll > stored)
        scroll = stored;
    anchor = -1;
}
static void keypress(XKeyEvent e) {
    KeySym k;
    char buf[64];
    int len = XLookupString(&e, buf, sizeof buf, &k, NULL);
    int mods = ((e.state & ShiftMask) ? VTERM_MOD_SHIFT : 0) |
               ((e.state & ControlMask) ? VTERM_MOD_CTRL : 0) |
               ((e.state & Mod1Mask) ? VTERM_MOD_ALT : 0);
    if ((e.state & (ControlMask | ShiftMask)) == (ControlMask | ShiftMask)) {
        if (k == XK_C) {
            copy_selection();
            return;
        }
        if (k == XK_V) {
            paste(clipboard);
            return;
        }
    }
    if ((e.state & ShiftMask) && (k == XK_Page_Up || k == XK_Page_Down)) {
        move_scroll(k == XK_Page_Up ? rows : -rows);
        return;
    }
    if (!mods && len == 1 && buf[0] >= 32 && buf[0] < 127 && typed_len < sizeof typed)
        typed[typed_len++] = buf[0];
    else typed_len = 0;
    status_text[0] = 0;
    scroll = 0;
    anchor = -1;
    static const struct {
        KeySym key;
        VTermKey vt;
    } keys[] = {{XK_Return, VTERM_KEY_ENTER},      {XK_KP_Enter, VTERM_KEY_ENTER},
                {XK_Tab, VTERM_KEY_TAB},           {XK_BackSpace, VTERM_KEY_BACKSPACE},
                {XK_Escape, VTERM_KEY_ESCAPE},     {XK_Up, VTERM_KEY_UP},
                {XK_Down, VTERM_KEY_DOWN},         {XK_Left, VTERM_KEY_LEFT},
                {XK_Right, VTERM_KEY_RIGHT},       {XK_Home, VTERM_KEY_HOME},
                {XK_End, VTERM_KEY_END},           {XK_Delete, VTERM_KEY_DEL},
                {XK_Insert, VTERM_KEY_INS},        {XK_Page_Up, VTERM_KEY_PAGEUP},
                {XK_Page_Down, VTERM_KEY_PAGEDOWN}};
    for (size_t i = 0; i < sizeof keys / sizeof *keys; i++)
        if (k == keys[i].key) {
            vterm_keyboard_key(vt, keys[i].vt, mods);
            return;
        }
    if (k >= XK_F1 && k <= XK_F12)
        vterm_keyboard_key(vt, VTERM_KEY_FUNCTION(k - XK_F1 + 1), mods);
    else if (len > 0) {
        if (e.state & Mod1Mask)
            output("\033", 1, NULL);
        output(buf, len, NULL);
    }
}
static void menu_action(int i) {
    if (i == 0) {
        VTermPos cursor;
        vterm_state_get_cursorpos(vterm_obtain_state(vt), &cursor);
        int first = anchor < endpos ? anchor : endpos;
        int last = anchor > endpos ? anchor : endpos;
        int n = last-first+1;
        if (anchor < 0 || alternate || scroll || tcgetpgrp(master) != shell ||
            first/cols != cursor.row || last+1 != cursor.row*cols+cursor.col ||
            (size_t)n > typed_len || queued) {
            tell("Cut: select typed input ending at the cursor");
            return;
        }
        for (int j=0;j<n;j++)
            if (cell_at(cursor.row,first%cols+j).chars[0] != (unsigned char)typed[typed_len-n+j]) {
                tell("Only editable input can be cut"); return;
            }
        copy_selection();
        struct termios term;
        unsigned char erase = tcgetattr(master,&term)==0 ? term.c_cc[VERASE] : 127;
        for (int j=0;j<n;j++) output((char *)&erase,1,NULL);
        typed_len -= n; anchor=-1;
    } else if (i==1) copy_selection();
    else if (i==2) { typed_len=0; paste(clipboard); }
    else if (i==3) {
        if (anchor>=0) capture_selection();
        assist_source="terminal";
        assist(anchor>=0 && selection ? selection : "");
    } else if (i==4) app_launch("k-terminal",NULL,NULL);
    else if (i==5) move_scroll(-stored);
    else if (i==6 && minico_active) {
        int old=ch;
        cw=cw==7 ? 4 : cw+1; ch=(int[]){9,10,12,18}[cw-4];
        base+=(ch-old)/2; size_grid();
    } else if (i==6) tell("Minico font is unavailable");
    else if (i==7) app_launch("k-assist-manager",NULL,NULL);
}
static int event(XEvent e) {
    if (app_event(&e))
        return 0;
    switch (e.type) {
    // The WM may briefly report FocusOut while replaying a button through the
    // managed frame. A context menu is owned by this terminal, so do not erase
    // it on that transient notification; the next click or key closes it.
    case FocusOut: break;
    case ConfigureNotify:
        menu_open=0;
        size_grid();
        break;
    case KeyPress:
        if (menu_open) menu_open=0; else keypress(e.xkey);
        break;
    case ButtonPress: {
        int x = e.xbutton.x, y = e.xbutton.y;
        if (e.xbutton.button == Button3) {
            menu_x=x+MENU_W>W ? W-MENU_W : x;
            menu_y=y+MENU_H>H ? H-MENU_H : y;
            if(menu_x<0) menu_x=0;
            if(menu_y<0) menu_y=0;
            selecting=0; menu_open=1;
        } else if (menu_open) {
            menu_open=0;
            if(e.xbutton.button==Button1 && x>=menu_x && x<menu_x+MENU_W &&
               y>=menu_y+2 && y<menu_y+2+8*MENU_ROW)
                menu_action((y-menu_y-2)/MENU_ROW);
        } else if (e.xbutton.button == Button4)
            move_scroll(3);
        else if (e.xbutton.button == Button5)
            move_scroll(-3);
        else if (e.xbutton.button == Button2)
            paste(XA_PRIMARY);
        else if (y < H-BAR && e.xbutton.button==Button1) {
            anchor = endpos = position(x, y);
            selecting = 1;
        }
        break;
    }
    case MotionNotify:
        if (selecting)
            endpos = position(e.xmotion.x, e.xmotion.y);
        break;
    case ButtonRelease:
        if (selecting) {
            selecting = 0;
            if (anchor != endpos)
                capture_selection();
            else
                anchor = -1;
        }
        break;
    case SelectionRequest:
        reply(e.xselectionrequest);
        break;
    case SelectionNotify:
        receive_paste(e.xselection.property);
        break;
    }
    return 1;
}
int main(void) {
    app_init("Terminal", 660, 418);
    XFontStruct *font =
        XLoadQueryFont(d, "-misc-fixed-medium-r-normal--15-140-75-75-c-90-iso10646-1");
    if (!font)
        font = XLoadQueryFont(d, "fixed");
    if (!font)
        return 1;
    XSetFont(d, gc, font->fid);
    cw = font->max_bounds.width;
    ch = font->ascent + font->descent + 1;
    base = font->ascent;
    minico_active = load_minico();
    if (minico_active)
        base = (ch - font->ascent - font->descent) / 2 + font->ascent;
    size_grid();
    clipboard = XInternAtom(d, "CLIPBOARD", False);
    utf8 = XInternAtom(d, "UTF8_STRING", False);
    targets = XInternAtom(d, "TARGETS", False);
    vt = vterm_new(rows, cols);
    vterm_set_utf8(vt, 1);
    screen = vterm_obtain_screen(vt);
    vterm_screen_enable_altscreen(screen, 1);
    vterm_screen_set_callbacks(screen, &callbacks, NULL);
    vterm_screen_reset(screen, 1);
    vterm_output_set_callback(vt, output, NULL);
    signal(SIGCHLD, SIG_DFL);
    struct winsize ws = {.ws_col = cols, .ws_row = rows};
    shell = forkpty(&master, NULL, NULL, &ws);
    if (shell < 0) {
        perror("forkpty");
        return 1;
    }
    if (!shell) {
        close(ConnectionNumber(d));
        setenv("TERM", "xterm", 1);
        unsetenv("COLORTERM");
        const char *cmd = getenv("SHELL");
        if (!cmd || cmd[0] != '/')
            cmd = "/bin/sh";
        execl(cmd, cmd, "-i", (char *)NULL);
        perror(cmd);
        _exit(127);
    }
    fcntl(master, F_SETFL, fcntl(master, F_GETFL) | O_NONBLOCK);
    fcntl(master, F_SETFD, FD_CLOEXEC);
    signal(SIGCHLD, SIG_IGN);
    int dirty = 1;
    for (;;) {
        while (XPending(d)) {
            XEvent e;
            XNextEvent(d, &e);
            if (!event(e))
                goto finish;
            if (e.type != NoExpose && (e.type != MotionNotify || selecting))
                dirty = 1;
        }
        if (dirty) {
            draw();
            dirty = 0;
        }
        struct pollfd fds[] = {{ConnectionNumber(d), POLLIN, 0},
                               {master, POLLIN | (queued ? POLLOUT : 0), 0}};
        if (poll(fds, 2, -1) < 0) {
            if (errno == EINTR)
                continue;
            break;
        }
        if (fds[1].revents & POLLOUT) {
            ssize_t n = write(master, pending, queued);
            if (n > 0) {
                queued -= n;
                memmove(pending, pending + n, queued);
            }
        }
        if (fds[1].revents & (POLLIN | POLLHUP | POLLERR)) {
            char buf[16384];
            ssize_t n = read(master, buf, sizeof buf);
            if (n > 0) {
                vterm_input_write(vt, buf, n);
                vterm_screen_flush_damage(screen);
                dirty = 1;
            } else if (!n || (errno != EAGAIN && errno != EINTR))
                break;
        }
    }
finish:
    close(master);
    kill(shell, SIGHUP);
    waitpid(shell, NULL, WNOHANG);
    vterm_free(vt);
    XCloseDisplay(d);
    return 0;
}
