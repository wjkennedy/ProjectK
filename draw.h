#include "font.h"
typedef struct {
    int w, h;
    const unsigned char *data;
} Sprite;
#include "sprites.h"

static unsigned long gray[16];
static GC gc;
static Pixmap canvas;

static inline void rect(int x, int y, int w, int h, int color) {
    if (w <= 0 || h <= 0)
        return;
    XSetForeground(d, gc, gray[color]);
    XFillRectangle(d, canvas, gc, x, y, w, h);
}
static inline int sample(Sprite s, int n) { return (s.data[n / 2] >> (n % 2 ? 0 : 4)) & 15; }
static inline void stamp(Sprite s, int x, int y) {
    for (int j = 0; j < s.h; j++) {
        for (int i = 0, k; i < s.w; i = k) {
            int c = sample(s, j * s.w + i);
            for (k = i + 1; k < s.w && sample(s, j * s.w + k) == c; k++)
                ;
            rect(x + i, y + j, k - i, 1, c);
        }
    }
}
static inline int label(int x, int y, int end, const char *s, int small, int color) {
    for (; *s; s++) {
        unsigned c = (unsigned char)*s;
        if (c < 32 || c > 126)
            c = '?';
        int step = small ? clock_advance[c] : advance[c];
        if (x + step > end)
            break;
        int left = x + (small ? clock_bearing[c] : bearing[c]);
        for (int j = 0; j < 14; j++) {
            unsigned row = small ? clock_glyph[c][j] : glyph[c][j];
            for (int i = 0; row; i++, row = (row << 1) & 65535)
                if (row & 32768)
                    rect(left + i, y + j, 1, 1, color);
        }
        x += step;
    }
    return x;
}
static unsigned long tint = 0xffffff;
static void palette(unsigned long rgb) {
    tint = rgb;
    for (int i=0;i<16;i++) {
        XColor c = {0};
        c.red = ((rgb >> 16)&255)*257*i/15;
        c.green = ((rgb >> 8)&255)*257*i/15;
        c.blue = (rgb&255)*257*i/15;
        XAllocColor(d,DefaultColormap(d,DefaultScreen(d)),&c);
        gray[i]=c.pixel;
    }
}
static void read_tint(void) {
    Atom type; int format; unsigned long n,after; unsigned char *data=NULL;
    if (XGetWindowProperty(d,root,XInternAtom(d,"_K_BACKLIGHT",False),0,1,False,
        XA_CARDINAL,&type,&format,&n,&after,&data)==Success && format==32 && n) {
        unsigned long rgb=*(unsigned long*)data;
        if (rgb!=tint) palette(rgb);
    }
    if(data) XFree(data);
}
static inline void initpaint(void) {
    gc = XCreateGC(d, root, 0, NULL);
    // Assist forks a tinted parent, then opens a fresh X connection.
    // Reset both the cached color and pixels before reading that connection.
    palette(0xffffff);
    read_tint();
}
static inline void box(int x, int y, int w, int h, int fill) {
    rect(x + 2, y, w - 4, h, 0);
    rect(x, y + 2, w, h - 4, 0);
    rect(x + 1, y + 1, w - 2, h - 2, 0);
    rect(x + 2, y + 2, w - 4, h - 4, fill);
}
static inline int textwidth(const char *s) {
    int width = 0;
    for (; *s; s++)
        width += clock_advance[(*s >= 32 && *s <= 126) ? (unsigned char)*s : 63];
    return width;
}
static inline void button(int x, int y, int w, const char *s) {
    box(x, y, w, 18, 15);
    label(x + (w - textwidth(s)) / 2, y + 3, x + w - 2, s, 1, 0);
}
