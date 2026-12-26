#ifndef EMATE_POINTER_H
#define EMATE_POINTER_H

#include <X11/Xlib.h>

/* Newton arrow tool, 6 x 10, MSB first. See pointer.md for the ROM object chain.
 * The icon has no mask. Add a one-pixel white rim before integer scaling. */
static Cursor pointer_create(Display *display, Window root, int large) {
    static const unsigned char rows[] = {
        0x80, 0xc0, 0xe0, 0xf0, 0xf8, 0xfc, 0xf0, 0xb0, 0x18, 0x18
    };
    const int scale = large ? 2 : 1;
    char ink[48] = {0}, mask[48] = {0};
    for (int y = 0; y < 10; ++y) {
        for (int x = 0; x < 6; ++x) {
            if (!(rows[y] & (0x80 >> x)))
                continue;
            for (int j = y * scale; j < (y + 3) * scale; ++j) {
                for (int i = x * scale; i < (x + 3) * scale; ++i) {
                    /* X bitmap rows use the opposite bit order from Newton. */
                    int index = j * scale + i / 8;
                    unsigned bit = 1u << (i % 8);
                    mask[index] |= bit;
                    if (j / scale == y + 1 && i / scale == x + 1)
                        ink[index] |= bit;
                }
            }
        }
    }
    Pixmap source = XCreateBitmapFromData(display, root, ink, 8 * scale, 12 * scale);
    Pixmap shape = XCreateBitmapFromData(display, root, mask, 8 * scale, 12 * scale);
    XColor black = {0}, white = {.red = 65535, .green = 65535, .blue = 65535};
    Cursor cursor = XCreatePixmapCursor(display, source, shape, &black, &white, scale, scale);
    XFreePixmap(display, source);
    XFreePixmap(display, shape);
    return cursor;
}
#endif
