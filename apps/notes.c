// A document is positioned text plus an ordered ink layer. Erasure is a
// reversible white stroke. The paper rules and text remain independent.
#include "app.h"
#include "../recognition/shape.h"
#include <sys/stat.h>
#include <signal.h>
#include <X11/cursorfont.h>

enum { ROWS = 512, COLS = 512, POINTS = 200000, HISTORY = 128, PITCH = 28, BASE = 63 };
enum { PEN, TEXT, ERASE, SHAPES, UNDO, NEW, OPEN, SAVE, COPY, ASSIST };
typedef struct {
    int x;
    char text[COLS];
} Line;
typedef struct {
    short x, y;
    char kind;
} Point;
typedef struct {
    int first, n, row, col;
    Line line;
    int removed;
} Change;
static Line lines[ROWS];
static Point pts[POINTS];
static int removed[POINTS], nremoved;
static Change history[HISTORY];
static int recent_count;
static uint32_t pen_down;
static int npts, changes, row, col, scroll, pan, tool, stroke, dirty, inktool;
static char folder[PATH_MAX], path[PATH_MAX], name[136], status[128];
static int naming;
static struct stat known;
static volatile sig_atomic_t quitting;
static Cursor cursors[4];
static const char *tools[] = {"Pen",   "Text", "Erase", "Shapes", "Undo",
                              "+ New", "Open", "Save",  "Copy",   "Assist"};
static const int widths[] = {36, 37, 44, 55, 41, 47, 42, 39, 40, 52};

static int bound(int n, int min, int max) { return n < min ? min : n > max ? max : n; }
static int length(int r) { return (int)strlen(lines[r].text); }
static int ypos(int r) { return BASE + (r - scroll) * PITCH; }
static int xpos(int r, int c) {
    int x = lines[r].x;
    for (int i = 0; i < c; i++)
        x += advance[(unsigned char)lines[r].text[i]];
    return x;
}
static void tell(const char *s) { snprintf(status, sizeof status, "%s", s); }
#include "note_selection.h"
#include "enote.h"
static void title(void) {
    char text[PATH_MAX + 32];
    snprintf(text, sizeof text, "Notes - %s", *path ? strrchr(path, '/') + 1 : "Untitled");
    XStoreName(d, win, text);
}
static int same_version(struct stat *s) {
    if (s->st_dev != known.st_dev || s->st_ino != known.st_ino || s->st_size != known.st_size)
        return 0;
#ifdef __APPLE__
    return s->st_mtimespec.tv_sec == known.st_mtimespec.tv_sec &&
           s->st_mtimespec.tv_nsec == known.st_mtimespec.tv_nsec;
#else
    return s->st_mtim.tv_sec == known.st_mtim.tv_sec && s->st_mtim.tv_nsec == known.st_mtim.tv_nsec;
#endif
}
static int own_folder(void) {
    if (!folder[0])
        return 0;
    if (mkdir(folder, 0700) == 0)
        return 1;
    struct stat st;
    return errno == EEXIST && stat(folder, &st) == 0 && S_ISDIR(st.st_mode);
}
// Write beside the destination. Publish new documents by link so that even
// simultaneous Notes windows cannot overwrite each other's new files.
static int save(int copy) {
    if (!dirty && *path && !copy) {
        tell("Saved");
        return 1;
    }
    char tmp[PATH_MAX], dest[PATH_MAX], base[PATH_MAX];
    struct stat st;
    int fresh = copy || !*path;
    if (!fresh && (lstat(path, &st) || !same_version(&st)))
        fresh = 1;
    if (fresh) {
        if (!own_folder())
            goto fail;
        strcpy(base, folder);
    } else {
        strcpy(base, path);
        *strrchr(base, '/') = 0;
    }
    if (snprintf(tmp, sizeof tmp, "%s/.enote.XXXXXX", base) >= (int)sizeof tmp)
        goto fail;
    int fd = mkstemp(tmp);
    if (fd < 0)
        goto fail;
    FILE *f = fdopen(fd, "w");
    if (!f) {
        close(fd);
        unlink(tmp);
        goto fail;
    }
    write_note(f);
    int bad = ferror(f) || fflush(f) || fsync(fd) || fstat(fd, &st);
    if (fclose(f) || bad) {
        unlink(tmp);
        goto fail;
    }
    if (fresh) {
        char date[64];
        time_t now = time(NULL);
        strftime(date, sizeof date, "Note %Y-%m-%d %H%M%S", localtime(&now));
        int len = copy ? snprintf(dest, sizeof dest, "%s/%s.enote", folder, name)
                       : snprintf(dest, sizeof dest, "%s/%s-%s.enote", folder, date,
                                  tmp + strlen(tmp) - 6);
        if (len >= (int)sizeof dest || link(tmp, dest)) {
            int exists = errno == EEXIST;
            unlink(tmp);
            if (exists) {
                tell("Name in use");
                return 0;
            }
            goto fail;
        }
        unlink(tmp);
        tell(*path && !copy ? "Conflict: saved a copy" : "Saved");
        strcpy(path, dest);
        title();
    } else if (rename(tmp, path)) {
        unlink(tmp);
        goto fail;
    } else
        tell("Saved");
    known = st;
    dirty = 0;
    return 1;
fail:
    tell("Save failed");
    return 0;
}
static int load(const char *file) {
    if (!realpath(file, path))
        return 0;
    struct stat st;
    if (stat(path, &st) || !S_ISREG(st.st_mode) || st.st_size > 16 * 1024 * 1024)
        return 0;
    FILE *f = fopen(path, "r");
    if (!f)
        return 0;
    char buf[1024];
    int ok = !fstat(fileno(f), &known) && fgets(buf, sizeof buf, f);
    if (ok && !strcmp(buf, NOTE_HEADER)) {
        ok = read_note(f);
        fclose(f);
        return ok;
    }
    ok = ok && !strcmp(buf, "ENOTE 1\n");
    while (ok && fgets(buf, sizeof buf, f)) {
        int a, b, pos = 0;
        // Bounded fields, printable text, no partial records.
        if (!strchr(buf, '\n') || sscanf(buf + 1, "%6d %6d%n", &a, &b, &pos) != 2) {
            ok = 0;
            break;
        }
        char *tail = buf + 1 + pos;
        if (buf[0] == 'T') {
            if (a < 0 || a >= ROWS || b < 0 || b > 24000 || *tail++ != ' ' || length(a)) {
                ok = 0;
                break;
            }
            size_t len = strcspn(tail, "\n");
            if (len >= COLS) {
                ok = 0;
                break;
            }
            for (size_t j = 0; j < len; j++)
                if (tail[j] < 32 || tail[j] > 126)
                    ok = 0;
            tail[len] = 0;
            strcpy(lines[a].text, tail);
            lines[a].x = b;
        } else if (strchr("PEM", buf[0]) && a >= 0 && a <= 32000 && b >= 0 && b < ROWS * PITCH &&
                   npts < POINTS && (buf[0] != 'M' || npts) && !strcmp(tail, "\n"))
            pts[npts++] = (Point){a, b, buf[0]};
        else
            ok = 0;
    }
    if (ferror(f))
        ok = 0;
    fclose(f);
    return ok;
}
static void reset(void) {
    memset(lines, 0, sizeof lines);
    memset(geometry, 0, sizeof geometry);
    for (int i = 0; i < ROWS; i++)
        lines[i].x = 8;
    anchor = -1;
    recent_count = 0;
    selecting = nremoved = 0;
    npts = row = col = scroll = pan = changes = stroke = dirty = 0;
    *path = *status = 0;
}
// Save a burst of writing together. Never interrupt a pen-down stroke.
static int64_t save_by, idle_at;
static int64_t now_ms(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (int64_t)t.tv_sec * 1000 + t.tv_nsec / 1000000;
}
static void edited(void) {
    int64_t now = now_ms();
    if (!dirty)
        save_by = now + 2000;
    idle_at = now + 400;
    dirty = 1;
    tell("Editing");
}
static void record(int first) {
    if (changes == HISTORY) {
        memmove(history, history + 1, (HISTORY - 1) * sizeof(Change));
        changes--;
    }
    history[changes++] = (Change){first, npts, row, col, lines[row], nremoved};
    edited();
}
static void reveal(void) {
    int visible = bound((H - 32 - BASE) / PITCH + 1, 1, ROWS);
    scroll = bound(scroll, row - visible + 1, row);
    if (scroll < 0)
        scroll = 0;
    int x = xpos(row, col);
    if (x - pan >= W - 16)
        pan = bound(x - W + 30, 0, 24000);
    if (x - pan < 6)
        pan = bound(x - 8, 0, 24000);
}
static void undo(void) {
    recent_count = 0;
    if (!changes)
        return;
    Change *u = &history[--changes];
    row = u->row;
    col = u->col;
    if (u->first >= 0) {
        lines[u->first] = u->line;
        reveal();
    }
    while (nremoved > u->removed)
        pts[removed[--nremoved]].kind = 'P';
    npts = u->n;
    edited();
}
static void select_tool(int t) {
    recent_count = 0;
    tool = t;
    XDefineCursor(d, win, cursors[tool]);
}
#include "note_shapes.h"
#include "scrub.h"
#include "assist.h"
static int assist_x(void) { return W - widths[ASSIST] - 3; }
static void action(int id) {
    selecting = 0;
    if (id == ASSIST) {
        assist(selected_text());
        return;
    }
    anchor = -1;
    stroke = 0;
    if (id <= SHAPES)
        select_tool(id);
    if (id == UNDO)
        undo();
    if (id == NEW && (!dirty || save(0))) {
        reset();
        title();
    }
    if (id == OPEN) {
        if ((!dirty || save(0)) && own_folder())
            app_launch("k-files", folder, NULL);
        else
            tell("Cannot open notes");
    }
    if (id == SAVE)
        save(0);
    if (id == COPY) {
        naming = 1;
        *name = 0;
        tell("");
    }
}
static void draw_ink(void) {
    // One polyline per stroke. Chunk long strokes at X request boundaries.
    XPoint points[2048];
    int n = 0, eraser = 0;
    for (int i = 0; i < npts; i++) {
        Point p = pts[i];
        if (p.kind == 'D') {
            while (i + 1 < npts && pts[i + 1].kind == 'M')
                i++;
            continue;
        }
        if (p.kind != 'M') {
            eraser = p.kind == 'E';
            XSetLineAttributes(d, gc, eraser ? 14 : 2, LineSolid, CapRound, JoinRound);
            XSetForeground(d, gc, gray[eraser ? 15 : 0]);
            if (geometry[i]) {
                int end = i + 1;
                while (end < npts && pts[end].kind == 'M')
                    end++;
                draw_shape(i, end);
                i = end - 1;
                continue;
            }
        }
        points[n++] = (XPoint){p.x - pan, p.y - scroll * PITCH};
        int end = i + 1 == npts || pts[i + 1].kind != 'M';
        if (n == 2048 || end) {
            if (n == 1) {
                points[1] = points[0];
                n++;
            }
            XDrawLines(d, canvas, gc, points, n, CoordModeOrigin);
            points[0] = points[n - 1];
            n = end ? 0 : 1;
        }
    }
    XSetLineAttributes(d, gc, 0, LineSolid, CapButt, JoinMiter);
}
static void clip_paper(void) {
    XRectangle clip = {0, 37, (unsigned short)W, (unsigned short)(H > 59 ? H - 59 : 1)};
    XSetClipRectangles(d, gc, 0, 0, &clip, 1, Unsorted);
}

// Black ink only adds pixels. Erasing still needs the underlying rules and text.
static void show_segment(void) {
    Point b = pts[npts - 1], a = b.kind == 'M' ? pts[npts - 2] : b;
    int x = a.x - pan, y = a.y - scroll * PITCH;
    int dx = b.x - a.x, dy = b.y - a.y;
    clip_paper();
    XSetForeground(d, gc, gray[0]);
    XSetLineAttributes(d, gc, 2, LineSolid, CapRound, JoinRound);
    XDrawLine(d, canvas, gc, x, y, x + dx, y + dy);
    XSetLineAttributes(d, gc, 0, LineSolid, CapButt, JoinMiter);
    int l = bound(x + (dx < 0 ? dx : 0) - 2, 0, W);
    int t = bound(y + (dy < 0 ? dy : 0) - 2, 0, H);
    int r = bound(x + (dx > 0 ? dx : 0) + 3, 0, W);
    int bottom = bound(y + (dy > 0 ? dy : 0) + 3, 0, H);
    if (l < r && t < bottom)
        XCopyArea(d, canvas, win, gc, l, t, r - l, bottom - t, l, t);
    XSetClipMask(d, gc, None);
}
static void draw_status(void) {
    rect(0, 20, W, 17, 15);
    stamp(page, 0, 21);
    const char *file = *path ? strrchr(path, '/') + 1 : "Untitled";
    int x = label(19, 22, W - 126, file, 0, 0);
    int sw = textwidth(status);
    rect(x + 5, 27, W - sw - x - 16, 3, 0);
    label(W - sw - 5, 22, W, status, 1, 0);
}
static void render(void) {
    app_begin();
    clip_paper();
    draw_ink();
    for (int i = scroll; i < ROWS && ypos(i) < H; i++) {
        int y = ypos(i);
        for (int x = 2; x < W; x += 4)
            rect(x, y, 1, 1, 0);
        if (anchor >= 0) {
            int start, end;
            selection_span(i, &start, &end);
            if (end > start)
                rect(xpos(i, start) - pan, y - 15, xpos(i, end) - xpos(i, start), 15, 11);
        }
        label(lines[i].x - pan, y - 14, W, lines[i].text, 0, 0);
    }
    if (tool == TEXT)
        stamp(caret, xpos(row, col) - 5 - pan, ypos(row) - 1);
    XSetClipMask(d, gc, None);
    rect(0, 0, W - 110, 15, 0);
    stamp(tab, W - 110, 0);
    label(W - 86, 4, W, "Unfiled Notes", 0, 0);
    time_t now = time(NULL);
    char date[64];
    strftime(date, sizeof date, "%a %m/%d", localtime(&now));
    label(4, 0, W - 111, date, 1, 15);
    draw_status();
    rect(0, H - 14, W, 2, 0);
    int x = 3;
    for (int i = 0; i < ASSIST; i++) {
        if (x + widths[i] <= assist_x() - 2)
            app_button(x, H - 19, widths[i], tools[i], tool == i);
        x += widths[i] + 2;
    }
    app_button(assist_x(), H - 19, widths[ASSIST], tools[ASSIST], 0);
    if (naming) {
        int l = (W - 268) / 2, t = (H - 95) / 2;
        box(l, t, 268, 95, 15);
        label(l + 10, t + 8, l + 248, "Save a copy in K Notes", 0, 0);
        rect(l + 10, t + 29, 247, 22, 0);
        rect(l + 11, t + 30, 245, 20, 15);
        int start = 0;
        while (textwidth(name + start) > 233)
            start++;
        int cx = label(l + 14, t + 34, l + 251, name + start, 1, 0);
        rect(cx, t + 33, 1, 13, 0);
        label(l + 10, t + 61, l + 125, status, 1, 0);
        button(l + 137, t + 59, 57, "Cancel");
        button(l + 197, t + 59, 58, "Save");
    }
    app_present();
}

static void finish_name(void) {
    if (!*name) {
        tell("Enter a name");
        return;
    }
    if (save(1))
        naming = 0;
}
static void ink(int x, int y, int first) {
    if (npts >= POINTS) {
        stroke = 0;
        tell("Ink limit reached");
        return;
    }
    x = bound(x + pan, 0, 32000);
    y = bound(y + scroll * PITCH, 0, ROWS * PITCH - 1);
    if (!first && pts[npts - 1].x == x && pts[npts - 1].y == y)
        return;
    if (first) {
        geometry[npts] = K_RAW;
        record(-1);
    }
    pts[npts++] = (Point){x, y, first ? (inktool == ERASE ? 'E' : 'P') : 'M'};
}
static void click(XButtonEvent e) {
    int x = e.x, y = e.y;
    if (naming) {
        x -= (W - 268) / 2;
        y -= (H - 95) / 2;
        if (y >= 59 && y < 77) {
            if (x >= 197 && x < 255)
                finish_name();
            else if (x >= 137 && x < 194) {
                naming = 0;
                tell("");
            }
        }
        return;
    }
    if (e.button == Button4 || e.button == Button5) {
        int step = e.button == Button4 ? -1 : 1;
        if (e.state & ShiftMask)
            pan = bound(pan + step * 90, 0, 24000);
        else
            scroll = bound(scroll + step * 3, 0, ROWS - 1);
        return;
    }
    if (y >= H - 20) {
        if (x >= assist_x()) {
            action(ASSIST);
            return;
        }
        int l = 3;
        for (int i = 0; i < ASSIST; i++) {
            if (l + widths[i] <= assist_x() - 2 && x >= l && x < l + widths[i])
                action(i);
            l += widths[i] + 2;
        }
        return;
    }
    if (y < 37) {
        if (y > 15)
            action(OPEN);
        return;
    }
    anchor = -1;
    if (e.button == Button3 || tool != TEXT) {
        pen_down = e.time;
        if (e.button == Button3 || tool != SHAPES)
            recent_count = 0;
        stroke = e.button;
        inktool = e.button == Button3 ? ERASE : tool;
        ink(x, y, 1);
    } else {
        locate(x, y);
        if (!length(row))
            lines[row].x = bound(x + pan, 8, 24000);
        anchor = position();
        selecting = 1;
    }
}
static void key(XKeyEvent e) {
    char bytes[32];
    KeySym sym;
    int n = XLookupString(&e, bytes, sizeof bytes, &sym, NULL);
    if (naming) {
        size_t len = strlen(name);
        if (sym == XK_Escape) {
            naming = 0;
            tell("");
        } else if (sym == XK_Return || sym == XK_KP_Enter)
            finish_name();
        else if (sym == XK_BackSpace) {
            if (len)
                name[len - 1] = 0;
        } else if (n == 1 && bytes[0] >= 32 && bytes[0] < 127 && bytes[0] != '/' &&
                   len + 1 < sizeof name) {
            name[len] = bytes[0];
            name[len + 1] = 0;
        }
        return;
    }
    if (sym == XK_F10) {
        action(ASSIST);
        return;
    }
    if (e.state & ControlMask) {
        switch (XLookupKeysym(&e, 0)) {
        case XK_z:
            action(UNDO);
            break;
        case XK_s:
            action(e.state & ShiftMask ? COPY : SAVE);
            break;
        case XK_n:
            action(NEW);
            break;
        case XK_o:
            action(OPEN);
            break;
        case XK_p:
            action(PEN);
            break;
        case XK_t:
            action(TEXT);
            break;
        case XK_g:
            action(SHAPES);
            break;
        case XK_e:
            action(ERASE);
            break;
        }
        return;
    }
    anchor = -1;
    selecting = 0;
    if (sym == XK_Escape) {
        select_tool(PEN);
        return;
    }
    if (sym == XK_Page_Up || sym == XK_Page_Down) {
        int pageRows = bound((H - 60) / PITCH, 1, ROWS);
        scroll = bound(scroll + (sym == XK_Page_Up ? -pageRows : pageRows), 0, ROWS - 1);
        return;
    }
    char *s = lines[row].text;
    switch (sym) {
    case XK_Left:
        if (col)
            col--;
        break;
    case XK_Right:
        if (col < length(row))
            col++;
        break;
    case XK_Home:
        col = 0;
        break;
    case XK_End:
        col = length(row);
        break;
    case XK_Up:
        if (row)
            row--;
        break;
    case XK_Down:
        if (row < ROWS - 1)
            row++;
        break;
    case XK_Return:
    case XK_KP_Enter:
        if (row < ROWS - 1) {
            row++;
            col = 0;
        }
        break;
    case XK_BackSpace:
        if (col) {
            record(row);
            memmove(s + col - 1, s + col, length(row) - col + 1);
            col--;
        } else if (row) {
            row--;
            col = length(row);
        }
        break;
    case XK_Delete:
        if (col < length(row)) {
            record(row);
            memmove(s + col, s + col + 1, length(row) - col);
        }
        break;
    default:
        if (n != 1 || bytes[0] < 32 || bytes[0] > 126)
            return;
        if ((length(row) >= COLS - 1 ||
             xpos(row, col) + advance[(unsigned char)bytes[0]] > W - 8 + pan) &&
            col == length(row) && row < ROWS - 1 && !length(row + 1)) {
            row++;
            col = 0;
            s = lines[row].text;
        }
        if (length(row) >= COLS - 1) {
            tell("Line full");
            return;
        }
        record(row);
        memmove(s + col + 1, s + col, length(row) - col + 1);
        s[col++] = bytes[0];
    }
    col = bound(col, 0, length(row));
    select_tool(TEXT);
    reveal();
}
static void stop(int sig) {
    (void)sig;
    quitting = 1;
}
int main(int argc, char **argv) {
    reset();
    const char *home = getenv("HOME");
    if (!home || snprintf(folder, sizeof folder, "%s/K Notes", home) >= (int)sizeof folder)
        folder[0] = 0;
    if (argc > 1 && !load(argv[1])) {
        fprintf(stderr, "Cannot read note %s\n", argv[1]);
        reset();
        tell("Open failed");
    }
    app_init("Notes", 600, 414);
    title();
    cursors[PEN] = XCreateFontCursor(d, XC_pencil);
    cursors[TEXT] = XCreateFontCursor(d, XC_xterm);
    cursors[SHAPES] = XCreateFontCursor(d, XC_crosshair);
    cursors[ERASE] = XCreateFontCursor(d, XC_target);
    select_tool(PEN);
    signal(SIGINT, stop);
    signal(SIGTERM, stop);
    signal(SIGHUP, stop);
    struct pollfd p = {ConnectionNumber(d), POLLIN, 0};
    int redraw = 1;
    while (!quitting) {
        // Bound each batch so a busy pointer cannot starve display updates.
        for (int batch = 0; batch < 64 && XPending(d); ++batch) {
            XEvent e;
            XNextEvent(d, &e);
            if (app_event(&e)) {
                if (!dirty || save(0))
                    quitting = 1;
                redraw = 1;
                break;
            }
            switch (e.type) {
            case KeyPress:
                if (!stroke)
                    key(e.xkey);
                break;
            case ButtonPress: {
                if (stroke)
                    continue;
                click(e.xbutton);
                if (stroke && inktool != ERASE && !redraw) {
                    draw_status();
                    XCopyArea(d, canvas, win, gc, 0, 20, W, 17, 0, 20);
                    show_segment();
                    continue;
                }
                break;
            }
            case MotionNotify: {
                if (selecting) {
                    locate(e.xmotion.x, e.xmotion.y);
                    break;
                }
                if (!stroke)
                    continue;
                int before = npts;
                ink(e.xmotion.x, e.xmotion.y, 0);
                if (stroke && inktool != ERASE && !redraw) {
                    if (npts > before)
                        show_segment();
                    continue;
                }
                break;
            }
            case ButtonRelease:
                if (selecting) {
                    selecting = 0;
                    locate(e.xbutton.x, e.xbutton.y);
                    break;
                }
                if (stroke && stroke == (int)e.xbutton.button) {
                    stroke = 0;
                    idle_at = now_ms() + 400;
                    if (interpret(e.xbutton.time) || scrub())
                        redraw = 1;
                }
                continue;
            case FocusOut:
                recent_count = 0;
                selecting = stroke = 0;
                if (dirty)
                    save(0);
                break;
            case ConfigureNotify:
            case Expose:
                break;
            default:
                continue;
            }
            redraw = 1;
        }
        if (quitting)
            break;
        if (redraw) {
            render();
            redraw = 0;
        }
        XFlush(d);
        int timeout = 500;
        if (dirty && !stroke && !naming) {
            int64_t remaining = (idle_at < save_by ? idle_at : save_by) - now_ms();
            if (remaining <= 0) {
                if (!save(0))
                    idle_at = save_by = now_ms() + 2000;
                redraw = 1;
                continue;
            }
            timeout = (int)remaining;
        }
        if (!XPending(d))
            poll(&p, 1, timeout);
    }
    if (dirty && !save(0))
        fprintf(stderr, "Notes: %s\n", status);
    XCloseDisplay(d);
    return dirty ? 1 : 0;
}
