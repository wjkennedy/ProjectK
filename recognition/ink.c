#include "ink.h"
#include <stdlib.h>

// R1, in the order of the seven picker frames.
const KInputConfig k_input_modes[K_MODE_COUNT] = {
    [K_TEXT]        = {1, 0, 1, K_DEFAULT},
    [K_NUMBERS]     = {1, 0, 1, K_NUMERIC_FIELD},
    [K_LETTERS]     = {1, 0, 1, K_LETTER_FIELD},
    [K_INK_TEXT]    = {0, 0, 1, K_DEFAULT},
    [K_TEXT_SHAPES] = {1, 1, 1, K_DEFAULT},
    [K_SHAPES]      = {0, 1, 0, K_DEFAULT},
    [K_SKETCHES]    = {0, 0, 0, K_DEFAULT}
};

// SH2. Widen before subtraction and scaling so large desktop coordinates work.
static int64_t distance16(KSample first, KSample last) {
    int64_t a = llabs((int64_t)first.x - last.x) * 65536;
    int64_t b = llabs((int64_t)first.y - last.y) * 65536;
    if (a < b) {
        int64_t swap = a;
        a = b;
        b = swap;
    }
    if (b < (a >> 1))
        return a + (b >> 2) - (b >> 7) - (b >> 8) - (b >> 9);
    return a - (a >> 3) - (a >> 5) - (a >> 6) + (b >> 1) + (b >> 4) + (b >> 5);
}

int k_closed(const KStroke *stroke, size_t minimum, uint32_t scale16) {
    if (!stroke || !stroke->points || stroke->count < 2 || stroke->count < minimum || !scale16)
        return 0;
    const KSample *p = stroke->points;
    int64_t left = p->x, right = p->x, top = p->y, bottom = p->y;
    for (size_t i = 1; i < stroke->count; ++i) {
        if (p[i].x < left) left = p[i].x;
        if (p[i].x > right) right = p[i].x;
        if (p[i].y < top) top = p[i].y;
        if (p[i].y > bottom) bottom = p[i].y;
    }
    int64_t w = right - left, h = bottom - top;
    int64_t limit = (w > h ? w : h) * 65536 / 5;
    if (limit < 5LL * scale16) limit = 5LL * scale16;
    if (limit > 20LL * scale16) limit = 20LL * scale16;
    return distance16(p[0], p[stroke->count - 1]) < limit;
}
