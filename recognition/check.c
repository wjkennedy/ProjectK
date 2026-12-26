#include "ink.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static void replay(const char *path, int start, int end, size_t expected, KInputMode mode) {
    FILE *f = fopen(path, "r");
    assert(f);
    KSample points[256];
    KStroke strokes[16];
    size_t next = 0, first = 0;
    KStrokeBundle bundle = {strokes, 0};
    char line[128], action[16];
    int frame, x, y;
    while (fgets(line, sizeof line, f)) {
        int n = sscanf(line, "%d %15s %d %d", &frame, action, &x, &y);
        assert(n >= 2);
        if (frame < start || frame > end) continue;
        uint32_t ms = frame * 1000 / 24;
        if (strcmp(action, "down") == 0) {
            assert(n == 4 && next < 256);
            points[next++] = (KSample){x, y, ms};
        } else {
            assert(!strcmp(action, "up") && next > first && bundle.count < 16);
            strokes[bundle.count++] = (KStroke){points + first, next - first, ms};
            first = next;
        }
    }
    fclose(f);
    assert(first == next && bundle.count == expected);
    const KInputConfig *config = &k_input_modes[mode];
    if (config->shapes) assert(k_closed(bundle.strokes, 3, 65536));
    if (config->text) {
        assert(bundle.strokes[6].up_ms == 6500);
        assert(k_closed(&bundle.strokes[6], 3, 65536)); // The "o" is closed too.
    }
    printf("%s frames %d-%d: %zu strokes, %zu samples\n", path, start, end, bundle.count, next);
}

int main(void) {
    KSample p[] = {{0,0,0}, {50,50,1}, {9,0,2}};
    KStroke s = {p, 3, 3};
    assert(k_closed(&s, 3, 65536));
    assert(!k_closed(&s, 4, 65536));
    p[2].x = 10;
    assert(!k_closed(&s, 3, 65536));
    assert(k_closed(&s, 3, 3 * 65536));
    p[1].x = 500;
    p[2].x = 20;
    assert(!k_closed(&s, 3, 65536));
    p[2].x = p[2].y = 14;
    assert(k_closed(&s, 3, 65536));
    p[2].y = 15;
    assert(!k_closed(&s, 3, 65536));
    replay("recognition/fixtures/smile.txt", 254, 291, 1, K_SHAPES);
    replay("recognition/fixtures/smile.txt", 317, 350, 1, K_SHAPES);
    replay("recognition/fixtures/recognition.txt", 102, 156, 7, K_TEXT);
}
