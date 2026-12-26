enum { DOCK, DOCK_TOP, MILITARY, LARGE, FLOAT, FOLLOW, OPTIONS };
static int prefs[OPTIONS] = {[DOCK] = 1, [DOCK_TOP] = 1, [FLOAT] = 1};
#include "draw.h"
// The Notes capture belongs exclusively to the 480x320 reference fixture.
static void reference_paper(const char *title) {
    const char *date = "Thu 12/24", *stamptext = "12:28 Thu 12/24";
    canvas = XCreatePixmap(d, root, W, H, DefaultDepth(d, DefaultScreen(d)));
    rect(0, 0, W, H, 15);
    rect(0, 0, W - 110, 15, 0);
    stamp(tab, W - 110, 0);
    label(W - 86, 4, W, "Unfiled Notes", 0, 0);
    label(4, 0, W - 110, stamptext, 1, 15);
    stamp(page, 0, 21);
    int end = label(19, 22, W - 44, title ? title : date, 0, 0);
    rect(end + 4, 27, W - 39 - end - 4, 3, 0);
    stamp(actions, W - 36, 21);
    if (H > 81) {
        // One server-side repeating pattern, even on a 4K root.
        static Pixmap tile;
        if (!tile) {
            tile = XCreatePixmap(d, root, 4, 28, DefaultDepth(d, DefaultScreen(d)));
            XSetForeground(d, gc, gray[15]);
            XFillRectangle(d, tile, gc, 0, 0, 4, 28);
            XSetForeground(d, gc, gray[0]);
            XDrawPoint(d, tile, gc, 2, 7);
        }
        XSetTile(d, gc, tile);
        XSetFillStyle(d, gc, FillTiled);
        XFillRectangle(d, canvas, gc, 0, 63, W, H - 81);
        XSetFillStyle(d, gc, FillSolid);
    }
    stamp(caret, 3, 62);
    rect(115, H - 14, W - 137, 2, 0);
    stamp(buttons, 0, H - 18);
    stamp(closebox, W - 22, H - 18);
    XSetWindowBackgroundPixmap(d, root, canvas);
    XClearWindow(d, root);
    XFreePixmap(d, canvas);
}
