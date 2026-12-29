// Files: an Xlib directory browser. No filenames are interpreted by a shell.
#ifdef __linux__
#define _GNU_SOURCE
#endif
#include "app.h"
#include "package_drag.h"
#include <dirent.h>
#include <fcntl.h>
#include <stdarg.h>
#include <strings.h>
#include <sys/stat.h>

typedef struct {
    char *name;
    off_t bytes;
    time_t modified;
    int folder, link, regular;
} Entry;

enum Action {
    UP,
    HOME,
    NOTES,
    TERM,
    HIDDEN,
    RELOAD,
    BACKGROUND,
    OPEN,
    CREATE,
    RENAME,
    COPY,
    PASTE,
    LOCATION,
    ASSIST,
    PACKAGES,
    INSTALL_PKG,
    REMOVE_PKG,
    NO_ACTION
};
typedef struct {
    int x, y, w;
    enum Action action;
} Hit;
static Hit hits[16];
static int nhits;
static Entry *entries;
static int count, selected = -1, first, hidden, sort_by, reverse_order;
static char folder[PATH_MAX], notes_dir[PATH_MAX], clipboard[PATH_MAX];
static const char *home;
static char status[PATH_MAX + 128], field[PATH_MAX];
static enum Action prompt = NO_ACTION;
static int replace_all, dragging;
static size_t cursor;
static Time last_click;
enum { ROW = 20, LIST_Y = 65 };

static int visible(void) { return H > LIST_Y + 44 + ROW ? (H - LIST_Y - 44) / ROW : 1; }
static int max_first(void) { return count > visible() ? count - visible() : 0; }
static int bound(int n, int hi) { return n < 0 ? 0 : n > hi ? hi : n; }
static Entry *choice(void) { return selected >= 0 && selected < count ? entries + selected : NULL; }
static void say(const char *fmt, ...) {
    va_list args;
    va_start(args, fmt);
    vsnprintf(status, sizeof status, fmt, args);
    va_end(args);
}
static void fail(const char *what) { say("%s: %s", what, strerror(errno)); }
static int join(char *out, const char *parent, const char *name) {
    if (snprintf(out, PATH_MAX, "%s%s%s", parent, strcmp(parent, "/") ? "/" : "", name) >=
        PATH_MAX) {
        say("Path too long");
        return 0;
    }
    return 1;
}
static void release(Entry *list, int n) {
    for (int i = 0; i < n; i++)
        free(list[i].name);
    free(list);
}
static int compare(const void *l, const void *r) {
    const Entry *a = l, *b = r;
    if (a->folder != b->folder)
        return b->folder - a->folder;
    int order = 0;
    if (sort_by == 1)
        order = (a->bytes > b->bytes) - (a->bytes < b->bytes);
    if (sort_by == 2)
        order = (a->modified > b->modified) - (a->modified < b->modified);
    if (!order)
        order = strcasecmp(a->name, b->name);
    if (!order)
        order = strcmp(a->name, b->name);
    return reverse_order ? -order : order;
}
static void select_row(int i) {
    selected = count ? bound(i, count - 1) : -1;
    if (selected < first)
        first = selected;
    if (selected >= first + visible())
        first = selected - visible() + 1;
    first = bound(first, max_first());
    status[0] = 0;
}
static void sort_and_select(const char *name) {
    if (count > 1)
        qsort(entries, count, sizeof *entries, compare);
    selected = -1;
    first = bound(first, max_first());
    if (name)
        for (int i = 0; i < count; i++)
            if (!strcmp(entries[i].name, name)) {
                select_row(i);
                break;
            }
    last_click = 0;
}
static int visit(const char *path, const char *highlight) {
    char resolved[PATH_MAX];
    if (!realpath(path, resolved)) {
        fail("Open");
        return 0;
    }
    DIR *dir = opendir(resolved);
    if (!dir) {
        fail("Open");
        return 0;
    }
    int cap = 0, n = 0;
    Entry *fresh = NULL;
    for (;;) {
        errno = 0;
        struct dirent *file = readdir(dir);
        if (!file)
            break;
        const char *name = file->d_name;
        if ((!hidden && *name == '.') || !strcmp(name, ".") || !strcmp(name, ".."))
            continue;
        if (n == cap) {
            cap = cap ? cap * 2 : 64;
            Entry *next = realloc(fresh, (size_t)cap * sizeof *fresh);
            if (!next)
                break;
            fresh = next;
        }
        struct stat st = {0};
        int fd = dirfd(dir);
        fstatat(fd, name, &st, AT_SYMLINK_NOFOLLOW);
        int link = S_ISLNK(st.st_mode);
        if (link)
            fstatat(fd, name, &st, 0);
        char *copy = strdup(name);
        if (!copy)
            break;
        fresh[n++] =
            (Entry){copy, st.st_size, st.st_mtime, S_ISDIR(st.st_mode), link, S_ISREG(st.st_mode)};
    }
    int err = errno;
    closedir(dir);
    if (err) {
        release(fresh, n);
        errno = err;
        fail("Read");
        return 0;
    }
    if (strcmp(folder, resolved))
        first = 0;
    strcpy(folder, resolved);
    Entry *old = entries;
    int old_count = count;
    entries = fresh;
    count = n;
    status[0] = 0;
    sort_and_select(highlight);
    release(old, old_count);
    return 1;
}
static void refresh(void) { visit(folder, choice() ? choice()->name : NULL); }

// Publish only a complete copy. Neither link() nor the rename operations replace existing names.
static int copy_file(const char *target) {
    int src = open(clipboard, O_RDONLY | O_NOFOLLOW | O_NONBLOCK);
    if (src < 0)
        return -1;
    struct stat st;
    if (fstat(src, &st) < 0 || !S_ISREG(st.st_mode)) {
        close(src);
        errno = EINVAL;
        return -1;
    }
    char tmp[PATH_MAX];
    if (!join(tmp, folder, ".k-copy-XXXXXX")) {
        close(src);
        errno = ENAMETOOLONG;
        return -1;
    }
    int out = mkstemp(tmp), result = -1;
    if (out < 0) {
        int e = errno;
        close(src);
        errno = e;
        return -1;
    }
    char buf[65536];
    for (;;) {
        ssize_t n = read(src, buf, sizeof buf);
        if (n < 0 && errno == EINTR)
            continue;
        if (n < 0)
            break;
        if (!n) {
            if (close(out) == 0)
                result = link(tmp, target);
            out = -1;
            break;
        }
        for (ssize_t offset = 0; offset < n;) {
            ssize_t written = write(out, buf + offset, (size_t)(n - offset));
            if (written < 0 && errno == EINTR)
                continue;
            if (written <= 0)
                goto finish;
            offset += written;
        }
    }
finish:;
    int err = errno;
    if (out >= 0)
        close(out);
    close(src);
    unlink(tmp);
    errno = err;
    return result;
}
static int rename_unique(const char *source, const char *target) {
#ifdef __APPLE__
    return renamex_np(source, target, RENAME_EXCL);
#elif defined(__linux__)
    return renameat2(AT_FDCWD, source, AT_FDCWD, target, RENAME_NOREPLACE);
#else
    (void)source;
    (void)target;
    errno = ENOTSUP;
    return -1;
#endif
}
static void commit(void) {
    if (prompt == LOCATION) {
        char path[PATH_MAX];
        const char *target = field;
        if (!strcmp(field, "~"))
            target = home;
        else if (*field != '/') {
            int from_home = !strncmp(field, "~/", 2);
            if (!join(path, from_home ? home : folder, from_home ? field + 2 : field))
                return;
            target = path;
        }
        if (visit(target, NULL))
            prompt = NO_ACTION;
        return;
    }
    if (!*field || strchr(field, '/') || !strcmp(field, ".") || !strcmp(field, "..")) {
        say("Enter a single name");
        return;
    }
    char dest[PATH_MAX], src[PATH_MAX];
    if (!join(dest, folder, field))
        return;
    int result;
    if (prompt == CREATE)
        result = mkdir(dest, 0700);
    else if (prompt == PASTE)
        result = copy_file(dest);
    else {
        if (!choice() || !join(src, folder, choice()->name))
            return;
        if (!strcmp(src, dest)) {
            prompt = NO_ACTION;
            return;
        }
        result = rename_unique(src, dest);
        if (!result && !strcmp(src, clipboard))
            strcpy(clipboard, dest);
    }
    if (result < 0) {
        fail("Cannot save");
        return;
    }
    prompt = NO_ACTION;
    if (field[0] == '.')
        hidden = 1;
    visit(folder, field);
}
static int quitting, context_open, context_x, context_y;
static const char *context_items[] = {
    "Open", "Copy", "Rename", "Paste", "New folder", "Assist",
    "GreenBox packages", "Install in GreenBox", "Remove from GreenBox"
};
static const enum Action context_actions[] = {
    OPEN, COPY, RENAME, PASTE, CREATE, ASSIST, PACKAGES, INSTALL_PKG, REMOVE_PKG
};
static int context_rows;
enum { MENU_WIDTH = 170 };
static int64_t now_ms(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC,&t);
    return (int64_t)t.tv_sec*1000+t.tv_nsec/1000000;
}
#define tell(s) say("%s",s)
#include "assist.h"
#undef tell
static void action(enum Action op) {
    Entry *e = choice();
    char path[PATH_MAX];
    status[0] = 0;
    last_click = 0;
    if (op == OPEN || op == BACKGROUND || op == RENAME || op == COPY || op == ASSIST ||
        op == INSTALL_PKG || op == REMOVE_PKG) {
        if (!e) {
            say("Select an item first");
            return;
        }
        if (!join(path, folder, e->name))
            return;
    }
    switch (op) {
    case PACKAGES:
        app_launch("k-packages", NULL, folder);
        break;
    case INSTALL_PKG:
    case REMOVE_PKG:
        spawn_program_args("k-packages", op == INSTALL_PKG ? "--install" : "--remove",
                           path, folder, ConnectionNumber(d));
        break;
    case ASSIST: {
        char text[PATH_MAX+256];
        snprintf(text,sizeof text,"Selected path\n%s\n\nType\n%s\n\nSize\n%lld bytes\n",path,
                 e->link?"Symbolic link":e->folder?"Directory":e->regular?"File":"Special",
                 (long long)e->bytes);
        assist_source = "files";
        assist(text);
        break;
    }
    case UP:
        if (join(path, folder, "..")) {
            char old[PATH_MAX];
            strcpy(old, strrchr(folder, '/') + 1);
            visit(path, old);
        }
        break;
    case HOME:
        visit(home, NULL);
        break;
    case NOTES:
        if (!*notes_dir)
            say("Notes path too long");
        else if (mkdir(notes_dir, 0700) < 0 && errno != EEXIST)
            fail("Notes");
        else
            visit(notes_dir, NULL);
        break;
    case TERM:
        app_launch("k-terminal", NULL, folder);
        break;
    case HIDDEN:
        hidden = !hidden;
        refresh();
        break;
    case BACKGROUND:
        if (e->regular)
            app_launch("k-background", path, folder);
        else
            say("Select an image first");
        break;
    case RELOAD:
        refresh();
        break;
    case OPEN:
        if (e->folder) {
            visit(path, NULL);
            break;
        }
        if (!e->regular) {
            say("Cannot open this file type");
            break;
        }
        const char *ext = strrchr(e->name, '.');
        if (ext && !strcasecmp(ext, ".enote"))
            app_launch("k-notes", path, folder);
        else if (ext && !strcasecmp(ext, ".ata"))
            app_launch("k-cards", path, folder);
        else if (ext && !strcasecmp(ext, ".pkg"))
            app_launch("greenbox", path, folder);
#ifdef __APPLE__
        else
            app_launch("/usr/bin/open", path, folder);
#else
        else
            app_launch("xdg-open", path, folder);
#endif
        break;
    case COPY:
        if (e->link || !e->regular) {
            say("Select a regular file to copy");
            break;
        }
        strcpy(clipboard, path);
        say("Copied %s", e->name);
        break;
    case PASTE:
        if (!*clipboard) {
            say("Copy a file first");
            break;
        }
        /* fall through */
    case CREATE:
    case RENAME:
    case LOCATION:
        prompt = op;
        replace_all = 1;
        strcpy(field, op == LOCATION ? folder
                      : op == RENAME ? e->name
                      : op == PASTE  ? strrchr(clipboard, '/') + 1
                                     : "");
        cursor = strlen(field);
        break;
    default:
        break;
    }
}

static void tool(int *x, int y, const char *name, enum Action op) {
    int width = textwidth(name) + 14;
    if (*x + width > W - 3)
        return;
    app_button(*x, y, width, name, op == HIDDEN && hidden);
    hits[nhits++] = (Hit){*x, y, width, op};
    *x += width + 3;
}
static void row_icon(int x, int y, Entry *e, int ink) {
    // The Notes folder (left half of "actions") and document buttons in LCD frame 0.
    Sprite art = e->folder ? actions : page;
    for (int j = 0; j < 15; j++)
        for (int i = 0; i < 17; i++)
            if (!sample(art, j * art.w + i))
                rect(x + i, y + j, 1, 1, ink);
    if (e->link)
        label(x + 11, y + 6, x + 22, ">", 1, ink);
}
static void file_size(char *s, Entry *e) {
    if (e->folder) {
        strcpy(s, "Folder");
        return;
    }
    if (!e->regular) {
        strcpy(s, "-");
        return;
    }
    const char *units[] = {"B", "K", "M", "G", "T", "P", "E"};
    int unit = 0;
    double amount = (double)e->bytes;
    while (amount >= 1024 && unit < 6) {
        unit++;
        amount /= 1024;
    }
    snprintf(s, 32, unit && amount < 10 ? "%.1f %s" : "%.0f %s", amount, units[unit]);
}
static const char *tail_text(const char *s, int width) {
    const char *p = s + strlen(s);
    while (p > s) {
        unsigned char c = (unsigned char)p[-1];
        width -= clock_advance[c >= 32 && c <= 126 ? c : '?'];
        if (width < 0)
            break;
        --p;
    }
    return p;
}
static int size_col(void) { return W >= 342 ? W - 188 : W >= 210 ? W - 81 : W - 14; }
static int date_col(void) { return W >= 342 ? W - 119 : W - 14; }
static void column(int x, int end, const char *name, int col) {
    if (end <= x)
        return;
    int right = label(x, 49, end, name, 1, 15);
    if (sort_by == col)
        for (int i = 0; i < 4; i++)
            rect(right + 8 - i, 53 + (reverse_order ? 3 - i : i), 1 + 2 * i, 1, 15);
}
static void paint(void) {
    app_begin();
    nhits = 0;
    int x = 5;
    for (int j = 0; j < 15; j++)
        for (int i = 0; i < 17; i++)
            if (!sample(actions, j * actions.w + i))
                rect(x + i, 3 + j, 1, 1, 0);
    const char *path = tail_text(folder, W - 46);
    if (path != folder)
        label(25, 5, 41, "...", 1, 0);
    label(path == folder ? 25 : 42, 5, W - 4, path, 1, 0);
    x = 4;
    rect(2, 27, W - 4, 2, 0);
    tool(&x, 23, "Up", UP);
    tool(&x, 23, "Home", HOME);
    tool(&x, 23, "Notes", NOTES);
    tool(&x, 23, "Terminal", TERM);
    tool(&x, 23, "Hidden", HIDDEN);
    tool(&x, 23, "Refresh", RELOAD);
    tool(&x, 23, "Background", BACKGROUND);
    tool(&x, 23, "GreenBox", PACKAGES);
    rect(0, 46, W, 17, 0);
    column(26, size_col(), "Name", 0);
    column(size_col(), date_col(), "Size", 1);
    column(date_col(), W - 13, "Modified", 2);
    if (!count)
        label(10, LIST_Y + 6, W - 15, "Empty folder", 0, 7);
    first = bound(first, max_first());
    int height = H - 44 - LIST_Y;
    if (max_first() && height > 10) {
        int thumb = bound((int)((long long)height * visible() / count), height);
        if (thumb < 10)
            thumb = 10;
        int y = LIST_Y + (int)((long long)(height - thumb) * first / max_first());
        rect(W - 11, LIST_Y, 10, height, 8);
        box(W - 11, y, 10, thumb, 15);
        for (int t = 3; t < thumb - 2; t += 3)
            rect(W - 8, y + t, 4, 1, 0);
    }
    for (int i = 0; i < visible() && first + i < count; i++) {
        int n = first + i, y = LIST_Y + i * ROW;
        Entry *e = entries + n;
        int ink = selected == n ? 15 : 0;
        if (ink)
            rect(1, y, W - 14, ROW, 0);
        row_icon(4, y + 2, e, ink);
        label(26, y + 4, size_col() - 4, e->name, 0, ink);
        if (size_col() < W - 14) {
            char size[32];
            file_size(size, e);
            label(size_col(), y + 4, date_col() - 2, size, 1, ink);
        }
        if (date_col() < W - 14) {
            char date[32] = "-";
            struct tm t;
            if (localtime_r(&e->modified, &t))
                strftime(date, sizeof date, "%m/%d/%y %H:%M", &t);
            label(date_col(), y + 4, W - 13, date, 1, ink);
        }
    }
    rect(0, H - 42, W, 1, 0);
    char info[PATH_MAX + 40];
    snprintf(info, sizeof info, "%d item%s%s%s", count, count == 1 ? "" : "s",
             choice() ? "   " : "", choice() ? choice()->name : "");
    label(5, H - 39, W - 4, *status ? status : info, 1, 0);
    if (prompt == NO_ACTION) {
        x = 4;
        rect(2, H - 16, W - 4, 2, 0);
        tool(&x, H - 21, "Open", OPEN);
        tool(&x, H - 21, "New folder", CREATE);
        tool(&x, H - 21, "Rename", RENAME);
        tool(&x, H - 21, "Copy", COPY);
        tool(&x, H - 21, "Paste", PASTE);
        tool(&x, H - 21, "Go to", LOCATION);
    } else {
        const char *title = prompt == CREATE   ? "Folder"
                            : prompt == RENAME ? "Rename"
                            : prompt == PASTE  ? "Paste as"
                                               : "Go to";
        int left = label(4, H - 18, W - 128, title, 1, 0) + 6;
        rect(left - 2, H - 22, W - left - 88, 18, 0);
        rect(left - 1, H - 21, W - left - 90, 16, replace_all ? 0 : 15);
        char next = field[cursor];
        field[cursor] = 0;
        const char *start = tail_text(field, W - left - 96);
        int caret = left + 1 + textwidth(start);
        field[cursor] = next;
        label(left + 1, H - 18, W - 94, start, 1, replace_all ? 15 : 0);
        rect(caret, H - 20, 1, 13, replace_all ? 15 : 0);
        button(W - 86, H - 22, 32, "OK");
        button(W - 51, H - 22, 48, "Cancel");
    }
    if(context_open) {
        box(context_x,context_y,MENU_WIDTH,6+context_rows*20,15);
        for(int i=0;i<context_rows;i++) label(context_x+8,context_y+6+i*20,context_x+MENU_WIDTH-4,context_items[i],0,0);
    }
    app_present();
}
static void scroll_to(int y) {
    int height = H - 44 - LIST_Y;
    if (height > 0)
        first = bound((int)((long long)(y - LIST_Y) * count / height) - visible() / 2, max_first());
}
static void mouse(XButtonEvent b) {
    int x = b.x, y = b.y;
    if(context_open) {
        context_open=0;
        if(b.button==Button1 && x>=context_x && x<context_x+MENU_WIDTH &&
           y>=context_y+3 && y<context_y+3+20*context_rows) action(context_actions[(y-context_y-3)/20]);
        return;
    }
    if(b.button==Button3 && prompt==NO_ACTION) {
        if(y>=LIST_Y && y<H-44) {
            int row=first+(y-LIST_Y)/ROW;
            if(row<count) select_row(row);
        }
        if(choice()) {
            Entry *entry = choice();
            const char *ext = strrchr(entry->name, '.');
            context_rows = entry->regular && ext && !strcasecmp(ext, ".pkg") ? 9 : 6;
            int height = 6 + context_rows * 20;
            context_x=x<W-MENU_WIDTH?x:W-MENU_WIDTH;
            context_y=y<H-height?y:H-height;
            if(context_x<0) context_x=0;
            if(context_y<0) context_y=0;
            context_open=1;
        }
        return;
    }
    if (prompt != NO_ACTION) {
        if (y >= H - 23 && x >= W - 51)
            prompt = NO_ACTION;
        else if (y >= H - 23 && x >= W - 86)
            commit();
        else
            replace_all = 0;
        return;
    }
    if (b.button == Button4 || b.button == Button5) {
        first = bound(first + (b.button == Button4 ? -3 : 3), max_first());
        return;
    }
    if (b.button != Button1)
        return;
    for (int i = 0; i < nhits; i++) {
        Hit *hit = hits + i;
        if (x >= hit->x && x < hit->x + hit->w && y >= hit->y && y < hit->y + 18) {
            action(hit->action);
            return;
        }
    }
    if (y < 20) {
        action(LOCATION);
        return;
    }
    if (y >= 46 && y < LIST_Y) {
        int col = x >= date_col() ? 2 : x >= size_col() ? 1 : 0;
        reverse_order = sort_by == col ? !reverse_order : col != 0;
        sort_by = col;
        first = 0;
        sort_and_select(choice() ? choice()->name : NULL);
        return;
    }
    if (y < LIST_Y || y >= H - 44)
        return;
    if (x >= W - 12 && max_first()) {
        dragging = 1;
        scroll_to(y);
        return;
    }
    int row = first + (y - LIST_Y) / ROW;
    if (row >= count || row >= first + visible()) {
        selected = -1;
        return;
    }
    if (selected == row && last_click && b.time - last_click < 400) {
        action(OPEN);
        return;
    }
    select_row(row);
    last_click = b.time;
    Entry *entry = choice();
    char path[PATH_MAX];
    const char *ext = entry ? strrchr(entry->name, '.') : NULL;
    if (entry && entry->regular && !entry->link && ext && !strcasecmp(ext, ".pkg") &&
        join(path, folder, entry->name))
        start_package(b, path);
}
static void key_input(XKeyEvent *ev) {
    KeySym sym;
    char text[32];
    int len = XLookupString(ev, text, sizeof text, &sym, NULL);
    if (prompt != NO_ACTION) {
        size_t n = strlen(field);
        status[0] = 0;
        if (sym == XK_Escape) {
            prompt = NO_ACTION;
            return;
        }
        if (sym == XK_Return || sym == XK_KP_Enter) {
            commit();
            return;
        }
        if (sym == XK_End || sym == XK_Home || sym == XK_Left || sym == XK_Right) {
            if (sym == XK_Home)
                cursor = 0;
            else if (sym == XK_End)
                cursor = n;
            else if (sym == XK_Left && cursor) {
                do {
                    --cursor;
                } while (cursor && (field[cursor] & 0xc0) == 0x80);
            } else if (sym == XK_Right && cursor < n) {
                do {
                    ++cursor;
                } while (cursor < n && (field[cursor] & 0xc0) == 0x80);
            }
            replace_all = 0;
            return;
        }
        if ((ev->state & ControlMask) && sym == XK_a) {
            replace_all = 1;
            return;
        }
        if (sym == XK_BackSpace || sym == XK_Delete) {
            size_t end = cursor;
            if (replace_all) {
                cursor = 0;
                end = n;
            } else if (sym == XK_BackSpace && cursor) {
                do {
                    --cursor;
                } while (cursor && (field[cursor] & 0xc0) == 0x80);
            } else if (sym == XK_Delete && end < n) {
                do {
                    ++end;
                } while (end < n && (field[end] & 0xc0) == 0x80);
            }
            memmove(field + cursor, field + end, n - end + 1);
            replace_all = 0;
            return;
        }
        if (len > 0 && (unsigned char)text[0] >= 32 && text[0] != 127) {
            if (replace_all) {
                cursor = n = 0;
                field[0] = 0;
            }
            if (n + (size_t)len < sizeof field) {
                memmove(field + cursor + len, field + cursor, n - cursor + 1);
                memcpy(field + cursor, text, len);
                cursor += len;
                replace_all = 0;
            }
        }
        return;
    }
    if (ev->state & ControlMask) {
        switch (sym) {
        case XK_c:
            action(COPY);
            break;
        case XK_v:
            action(PASTE);
            break;
        case XK_n:
            action(CREATE);
            break;
        case XK_l:
            action(LOCATION);
            break;
        case XK_h:
            action(HIDDEN);
            break;
        case XK_b:
            action(BACKGROUND);
            break;
        case XK_t:
            action(TERM);
            break;
        case XK_r:
            action(RELOAD);
            break;
        }
        return;
    }
    switch (sym) {
    case XK_Escape:
        selected = -1;
        status[0] = 0;
        break;
    case XK_F2:
        action(RENAME);
        break;
    case XK_F5:
        action(RELOAD);
        break;
    case XK_Return:
    case XK_KP_Enter:
    case XK_Right:
        action(OPEN);
        break;
    case XK_Left:
    case XK_BackSpace:
        action(UP);
        break;
    case XK_Down:
        select_row(selected + 1);
        break;
    case XK_Up:
        select_row(selected - 1);
        break;
    case XK_Home:
        select_row(0);
        break;
    case XK_End:
        select_row(count - 1);
        break;
    case XK_Page_Down:
        select_row(selected + visible());
        break;
    case XK_Page_Up:
        select_row(selected - visible());
        break;
    default:
        if (len == 1 && text[0] >= 32)
            for (int i = 1; i <= count; i++) {
                int row = (selected + i) % count;
                if (!strncasecmp(entries[row].name, text, 1)) {
                    select_row(row);
                    break;
                }
            }
    }
}

int main(int argc, char **argv) {
    home = getenv("HOME");
    if (!home || !*home)
        home = "/";
    if (!join(notes_dir, home, "K Notes"))
        notes_dir[0] = 0;
    if (!visit(argc > 1 ? argv[1] : home, NULL)) {
        char err[sizeof status];
        strcpy(err, status);
        if (!visit(".", NULL))
            return 1;
        say("%s", err);
    }
    app_init("Files", 534, 382);
    paint();
    for (;;) {
        XEvent e;
        XNextEvent(d, &e);
        if (app_event(&e))
            break;
        switch (e.type) {
        case Expose:
        case ConfigureNotify:
            break;
        case KeyPress:
            context_open=0;
            key_input(&e.xkey);
            break;
        case ButtonPress:
            mouse(e.xbutton);
            break;
        case ButtonRelease:
            if (e.xbutton.button == Button1)
                release_package(e.xbutton);
            dragging = 0;
            continue;
        case ClientMessage:
        case SelectionRequest:
            package_reply(e);
            continue;
        case MotionNotify:
            drag_package(e.xmotion);
            if (!dragging)
                continue;
            scroll_to(e.xmotion.y);
            break;
        default:
            continue;
        }
        paint();
    }
    release(entries, count);
    XCloseDisplay(d);
    return 0;
}
