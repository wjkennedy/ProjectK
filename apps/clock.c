#include "app.h"
#include <math.h>

// Local wall time drives the clock and alarm. Stopwatch and timer use monotonic time.
enum {
    CLOCK,
    ALARM,
    TIMER,
    WATCH,
    FACE,
    FORMAT,
    START,
    RESET,
    LESS_A,
    MORE_A,
    LESS_B,
    MORE_B,
    DISMISS
};
static const char *tabs[] = {"Clock", "Alarm", "Timer", "Stopwatch"};
static int mode, digital, military, alarm_minutes = 7 * 60, enabled, alert;
static int64_t duration = 5 * 60000, remaining = 5 * 60000, deadline;
static int64_t started, accumulated, split = -1;
static time_t next_alarm;
static struct {
    int x, y, w, h;
} hits[DISMISS + 1];

static int64_t millis(void) {
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    return (int64_t)now.tv_sec * 1000 + now.tv_nsec / 1000000;
}

static void schedule_alarm(time_t now) {
    struct tm t = *localtime(&now);
    t.tm_hour = alarm_minutes / 60;
    t.tm_min = alarm_minutes % 60;
    t.tm_sec = 0;
    t.tm_isdst = -1;
    next_alarm = mktime(&t);
    if (next_alarm <= now) {
        t.tm_mday++;
        t.tm_isdst = -1;
        next_alarm = mktime(&t);
    }
}

static void change(int amount) {
    if (mode == ALARM) {
        alarm_minutes = (alarm_minutes + 1440 + amount) % 1440;
        if (enabled)
            schedule_alarm(time(NULL));
    } else if (mode == TIMER && !deadline) {
        int64_t value = ((remaining + 999) / 1000 + amount) * 1000;
        duration = remaining = value < 1000 ? 1000 : value > 59999000 ? 59999000 : value;
    }
}

static void act(int id) {
    int64_t now = millis();
    if (alert) {
        if (id == DISMISS || id == START) {
            alert = 0;
            XStoreName(d, win, "Clock");
        }
        return;
    }
    switch (id) {
    case CLOCK:
    case TIMER:
    case ALARM:
    case WATCH:
        mode = id;
        break;
    case FACE:
        digital = !digital;
        break;
    case FORMAT:
        military = !military;
        break;
    case LESS_A:
        change(-60);
        break;
    case MORE_A:
        change(60);
        break;
    case LESS_B:
        change(-1);
        break;
    case MORE_B:
        change(1);
        break;
    case RESET:
        if (mode == TIMER) {
            deadline = 0;
            remaining = duration;
        } else if (mode == WATCH) {
            if (started)
                split = split < 0 ? accumulated + now - started : -1;
            else {
                accumulated = 0;
                split = -1;
            }
        }
        break;
    case START:
        if (mode == CLOCK)
            digital = !digital;
        else if (mode == ALARM) {
            enabled = !enabled;
            if (enabled)
                schedule_alarm(time(NULL));
        } else if (mode == TIMER) {
            if (deadline) {
                remaining = deadline > now ? deadline - now : 0;
                deadline = 0;
            } else
                deadline = now + (remaining ? remaining : duration);
        } else if (started) {
            accumulated += now - started;
            started = 0;
            split = -1;
        } else
            started = now;
        break;
    }
}

static void ring(int which) {
    alert = which;
    XStoreName(d, win, which == ALARM ? "Clock - Daily Alarm" : "Clock - Time is up");
    XBell(d, 60);
    XWMHints hints = {.flags = XUrgencyHint};
    XSetWMHints(d, win, &hints);
}

static void control(int id, int x, int y, int width, const char *name, int selected) {
    hits[id].x = x;
    hits[id].y = y;
    hits[id].w = width;
    hits[id].h = 18;
    app_button(x, y, width, name, selected);
}

static void center(int cx, int cy, const char *s) {
    label(cx - textwidth(s) / 2, cy - 6, W, s, 1, 0);
}

// Enlarge the ROM strike on an integer grid. Keep digits on a stable pitch.
static void digits(int cx, int cy, const char *text, int space, int scale) {
    int units = 0;
    for (const char *p = text; *p; p++)
        units += (*p == ':' || *p == '.') ? 4 : 9;
    while (scale > 1 && scale * units > space)
        scale--;
    int x = cx - scale * units / 2;
    for (const char *p = text; *p; p++) {
        unsigned c = (unsigned char)*p;
        int pitch = (c == ':' || c == '.') ? 4 : 9;
        int left = x + scale * (pitch - advance[c]) / 2 + scale * bearing[c];
        for (int j = 0; j < 14; j++) {
            for (int i = 0; i < 16; i++) {
                if (glyph[c][j] & (0x8000 >> i))
                    rect(left + scale * i, cy + scale * (j - 6), scale, scale, 0);
            }
        }
        x += pitch * scale;
    }
}

static void line(int x, int y, int distance, double turn, int thickness, int color) {
    double angle = turn * 6.283185307179586;
    XSetForeground(d, gc, gray[color]);
    XSetLineAttributes(d, gc, thickness, LineSolid, CapRound, JoinRound);
    XDrawLine(d, canvas, gc, x, y, x + lround(distance * sin(angle)),
              y - lround(distance * cos(angle)));
}

static void dial(int x, int y, int radius, const struct tm *t) {
    XSetForeground(d, gc, gray[0]);
    XSetLineAttributes(d, gc, 2, LineSolid, CapRound, JoinRound);
    XDrawArc(d, canvas, gc, x - radius, y - radius, radius * 2, radius * 2, 0, 360 * 64);
    for (int i = 0; i < 60; i++) {
        double turn = i / 60., angle = turn * 6.283185307179586;
        int xx = x + lround((radius - 2) * sin(angle)), yy = y - lround((radius - 2) * cos(angle));
        line(xx, yy, i % 5 ? 1 : radius / 9, turn + .5, i % 5 ? 1 : 2, 0);
    }
    if (radius >= 52) {
        center(x, y - radius + 20, "12");
        center(x, y + radius - 19, "6");
        center(x + radius - 18, y, "3");
        center(x - radius + 18, y, "9");
    }
    double minutes = (t->tm_min + t->tm_sec / 60.) / 60.;
    line(x, y, radius * 5 / 9, (t->tm_hour + minutes) / 12., 4, 0);
    line(x, y, radius * 4 / 5, minutes, 2, 0);
    line(x, y, radius - 5, t->tm_sec / 60., 1, 6);
    line(x, y, radius / 6, t->tm_sec / 60. + .5, 1, 6);
    rect(x - 2, y - 2, 5, 5, 0);
    rect(x, y, 1, 1, 15);
    XSetLineAttributes(d, gc, 0, LineSolid, CapButt, JoinMiter);
}

static void print_time(char *buf, int hour, int minute, int sec) {
    snprintf(buf, 24, "%02d:%02d:%02d", military ? hour : ((hour + 11) % 12 + 1), minute, sec);
}

static void draw(time_t wall, int64_t now) {
    struct tm t = *localtime(&wall);
    char buf[80];
    app_begin();
    memset(hits, 0, sizeof hits);
    int cx = W / 2, cy = H / 2 + 2;
    if (W < 230 || H < 145) {
        print_time(buf, t.tm_hour, t.tm_min, t.tm_sec);
        center(cx, cy, alert ? "Tap to dismiss" : buf);
        if (alert) {
            hits[DISMISS].w = W;
            hits[DISMISS].h = H;
        }
        app_present();
        return;
    }
    stamp(icon_clock, 6, 4);
    const char *title = W < 258         ? tabs[mode]
                        : mode == ALARM ? "Daily Alarm"
                        : mode == TIMER ? "Minute Timer"
                                        : tabs[mode];
    int end = label(41, 10, W - 130, title, W < 258, 0);
    rect(end + 5, 15, W - 135 - end, 2, 0);
    if (mode == CLOCK) {
        control(FACE, W - 125, 7, 57, digital ? "Analog" : "Digital", 0);
        control(FORMAT, W - 65, 7, 59, military ? "24 Hour" : "12 Hour", 0);
    } else if (mode == ALARM)
        control(START, W - 91, 7, 85, enabled ? "Alarm On" : "Alarm Off", enabled);
    else {
        int running = mode == TIMER ? deadline != 0 : started != 0;
        control(START, W - 125, 7, 57, running ? "Pause" : "Start", running);
        control(RESET, W - 65, 7, 59,
                mode == WATCH && running ? (split < 0 ? "Split" : "Live") : "Reset", 0);
    }
    rect(0, H - 25, W, 2, 0);
    int width = W < 360 ? (W - 10) / 4 : 87;
    for (int i = 0; i < 4; i++)
        control(i, cx - 2 * width + i * width + 1, H - 21, width - 2,
                width < 65 && i == WATCH ? "Watch" : tabs[i], mode == i);
    if (alert) {
        memset(hits, 0, sizeof hits);
        box(cx - 108, cy - 35, 216, 70, 9);
        rect(cx - 103, cy - 30, 206, 60, 15);
        center(cx, cy - 12, alert == ALARM ? "Daily Alarm" : "The minute timer is up");
        control(DISMISS, cx - 26, cy + 4, 52, "OK", 1);
    } else if (mode == CLOCK) {
        int radius = (H - 72) / 2;
        if (radius > W / 4 - 12)
            radius = W / 4 - 12;
        int left = 0;
        if (!digital && radius >= 32) {
            left = radius * 2 + 24;
            dial(radius + 12, cy, radius, &t);
        }
        int middle = left + (W - left) / 2;
        int scale = (H - 82) / 11;
        if (scale > (W - left - 8) / 62)
            scale = (W - left - 8) / 62;
        if (scale < 1)
            scale = 1;
        int gap = scale * 4 + 13;
        if (gap < 31)
            gap = 31;
        strftime(buf, sizeof buf, W - left < 142 ? "%a, %b %d" : "%A, %b %d", &t);
        center(middle, cy - gap, buf);
        print_time(buf, t.tm_hour, t.tm_min, t.tm_sec);
        digits(middle, cy, buf, W - left - 8, scale);
        if (military)
            strftime(buf, sizeof buf, "%Z", &t);
        else
            strftime(buf, sizeof buf, "%p   %Z", &t);
        center(middle, cy + gap, buf);
    } else if (mode == WATCH) {
        int64_t elapsed = split >= 0 ? split : accumulated + (started ? now - started : 0);
        long long s = elapsed / 1000;
        snprintf(buf, sizeof buf, "%02lld:%02lld:%02lld.%02lld", s / 3600, s / 60 % 60, s % 60,
                 (long long)(elapsed / 10 % 100));
        digits(cx, cy - 3, buf, W - 16, (H - 75) / 12);
        center(cx, cy + (H > 230 ? (H - 60) / 4 : 32),
               split >= 0 ? "Split time"
               : started  ? "Running"
               : elapsed  ? "Paused"
                          : "Ready");
    } else {
        long long seconds = deadline ? (deadline - now + 999) / 1000 : (remaining + 999) / 1000;
        int a = mode == ALARM ? alarm_minutes / 60 : seconds / 60;
        int b = mode == ALARM ? alarm_minutes % 60 : seconds % 60;
        int stride = W < 310 ? 56 : 70;
        int scale = H < 190 || a >= 100 || W < 310 ? 2 : 3;
        int allow = mode == ALARM || !deadline;
        if (allow) {
            control(LESS_A, cx - stride - 18, cy - 36, 36, "-", 0);
            control(MORE_A, cx - stride - 18, cy + 18, 36, "+", 0);
            control(LESS_B, cx + stride - 18, cy - 36, 36, "-", 0);
            control(MORE_B, cx + stride - 18, cy + 18, 36, "+", 0);
        }
        snprintf(buf, sizeof buf, "%02d", a);
        digits(cx - stride, cy, buf, 100, scale);
        snprintf(buf, sizeof buf, "%02d", b);
        digits(cx + stride, cy, buf, 100, scale);
        digits(cx, cy, ":", 24, scale);
        center(cx - stride + (W < 310 ? 34 : 40), cy + 1, mode == ALARM ? "hr" : "min");
        center(cx + stride + (W < 310 ? 34 : 40), cy + 1, mode == ALARM ? "min" : "sec");
        if (H >= 175) {
            if (mode == ALARM)
                center(cx, cy + 49, "24 Hour");
            else {
                rect(18, cy + 45, W - 36, 7, 0);
                rect(19, cy + 46, W - 38, 5, 15);
                rect(19, cy + 46, (int)((W - 38) * seconds * 1000 / duration), 5, 0);
            }
        }
    }
    app_present();
}

int main(void) {
    app_init("Clock", 356, 222);
    // Inherit the dock's clock format, leaving the global preference untouched.
    const char *home = getenv("HOME");
    char path[PATH_MAX];
    if (home && snprintf(path, sizeof path, "%s/.ematewmrc", home) < (int)sizeof path) {
        FILE *f = fopen(path, "r");
        if (f) {
            int format;
            if (fscanf(f, "%*d %*d %d", &format) == 1)
                military = !!format;
            fclose(f);
        }
    }
    struct pollfd fd = {.fd = ConnectionNumber(d), .events = POLLIN};
    int dirty = 1;
    int64_t last = -1;
    for (;;) {
        while (XPending(d)) {
            XEvent e;
            XNextEvent(d, &e);
            if (app_event(&e))
                return 0;
            if (e.type == Expose || e.type == ConfigureNotify)
                dirty = 1;
            if (e.type == ButtonPress || e.type == KeyPress) {
                int id = -1;
                if (e.type == ButtonPress) {
                    int x = e.xbutton.x, y = e.xbutton.y;
                    for (int i = 0; i <= DISMISS; i++)
                        if (x >= hits[i].x && x < hits[i].x + hits[i].w && y >= hits[i].y &&
                            y < hits[i].y + hits[i].h)
                            id = i;
                } else {
                    switch (XLookupKeysym(&e.xkey, 0)) {
                    case XK_1:
                    case XK_2:
                    case XK_3:
                    case XK_4:
                        id = XLookupKeysym(&e.xkey, 0) - XK_1;
                        break;
                    case XK_space:
                    case XK_Return:
                        id = START;
                        break;
                    case XK_Escape:
                        id = DISMISS;
                        break;
                    case XK_r:
                        id = RESET;
                        break;
                    case XK_Up:
                        id = MORE_A;
                        break;
                    case XK_Down:
                        id = LESS_A;
                        break;
                    case XK_Left:
                        id = LESS_B;
                        break;
                    case XK_Right:
                        id = MORE_B;
                        break;
                    }
                }
                if (id >= 0) {
                    int ringing = alert;
                    act(id);
                    if (ringing && !alert) {
                        XWMHints h = {.flags = 0};
                        XSetWMHints(d, win, &h);
                    }
                    dirty = 1;
                }
            }
        }
        int64_t now = millis();
        time_t wall = time(NULL);
        if (enabled && wall >= next_alarm) {
            ring(ALARM);
            schedule_alarm(wall);
            dirty = 1;
        }
        if (deadline && now >= deadline) {
            remaining = deadline = 0;
            ring(TIMER);
            dirty = 1;
        }
        int fast = mode == WATCH && started && split < 0;
        int64_t tick = fast                        ? now / 40
                       : mode == TIMER && deadline ? (deadline - now + 999) / 1000
                                                   : wall;
        if (dirty || tick != last) {
            draw(wall, now);
            dirty = 0;
            last = tick;
        }
        if (poll(&fd, 1, fast ? 40 : 150) < 0 && errno != EINTR)
            return 1;
    }
}
