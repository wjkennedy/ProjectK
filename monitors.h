// XQuartz can expose a non-rectangular arrangement as a single X root.
// Use Xinerama's first physical screen for the dock and for new clients.
#include <X11/extensions/Xinerama.h>
typedef struct {
    int x, y, w, h;
} Monitor;
static Monitor screens[32];
static int nscreens;
static void update_screens(int width, int height) {
    nscreens = 0;
    if (!reference && XineramaIsActive(d)) {
        int n = 0;
        XineramaScreenInfo *info = XineramaQueryScreens(d, &n);
        for (int i = 0; info && n > 1 && i < n && nscreens < 32; i++) {
            if (info[i].width < 360 || info[i].height < 240)
                continue;
            screens[nscreens++] =
                (Monitor){info[i].x_org, info[i].y_org, info[i].width, info[i].height};
        }
        XFree(info);
    }
    if (!nscreens)
        screens[nscreens++] = (Monitor){0, 0, width, height};
    W = screens[0].w;
    H = screens[0].h;
}
static int screen_at(int x, int y, int fallback) {
    for (int i = 0; i < nscreens; i++) {
        Monitor m = screens[i];
        if (x >= m.x && x < m.x + m.w && y >= m.y && y < m.y + m.h)
            return i;
    }
    return fallback;
}
