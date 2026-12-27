#include "shape.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

static KShape replay(const char *path, int start, int end, size_t expected, KInputMode mode) {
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
    KShape fit = {0};
    if (config->shapes) {
        assert(k_closed(bundle.strokes, 3, 65536));
        fit=k_fit(bundle.strokes);
        assert(fit.type==(start==254 ? K_CIRCLE : K_RECT));
        assert(fit.p[1].x-fit.p[0].x==fit.p[1].y-fit.p[0].y);
    }
    if (config->text) {
        assert(bundle.strokes[6].up_ms == 6500);
        assert(k_closed(&bundle.strokes[6], 3, 65536)); // The "o" is closed too.
    }
    printf("%s frames %d-%d: %zu strokes, %zu samples\n", path, start, end, bundle.count, next);
    return fit;
}

static void groups(void) {
    KSample top[] = {{50,50,0},{151,52,20}};
    KSample bottom[] = {{149,150,100},{51,151,120}};
    KSample left[] = {{52,148,200},{51,50,220}};
    KSample right[] = {{150,49,300},{150,149,320}};
    KStroke strokes[] = {{top,2,30},{bottom,2,130},{left,2,230},{right,2,330}};
    KStrokeBundle bundle = {strokes,4};
    KShape rect = k_join(&bundle);
    assert(rect.type == K_RECT);
    right[0].ms = 230 + K_JOIN_MS + 1;
    assert(!k_join(&bundle).type);
    right[0].ms = 300;
    right[1].y = 110;
    assert(!k_join(&bundle).type);
    KSample upper[17], lower[17];
    for (int i = 0; i <= 16; i++) {
        double t = i * 3.141592653589793 / 16;
        int x = 200 + (int)round(50 * cos(t)), y = (int)round(50 * sin(t));
        upper[i] = (KSample){x,100-y,0};
        lower[i] = (KSample){x,100+y,200};
    }
    KStroke arcs[] = {{upper,17,100},{lower,17,300}};
    KShape ring = k_join(&(KStrokeBundle){arcs,2});
    assert(ring.type == K_CIRCLE);
    KShape line = {K_LINE,2,{{254,104,0},{345,104,0}}};
    KShape snapped = k_connect(line, &ring, 1);
    assert(snapped.p[0].x == ring.p[1].x && snapped.p[0].y == 100 && snapped.p[1].y == 100);
    KSample retrace[] = {{0,10,0},{90,10,0},{60,10,0},{100,10,0}};
    assert(!k_fit(&(KStroke){retrace,4,0}).type);
    KSample tilted[] = {{70,10,0},{150,50,0},{130,90,0},{50,50,0},{70,10,0}};
    KShape rotated = k_fit(&(KStroke){tilted,5,0});
    assert(rotated.type == K_POLYGON && rotated.count == 4);
    puts("Joined edges and arcs, gap and pause rejection, connectors and rotated boxes passed");
}

static void hand_loops(void) {
    // The old strict closure gate rejected both a gap and an overshoot.
    // Perturb the radius slowly and vary sample density across the loop.
    KSample p[49];
    for (int direction = -1; direction <= 1; direction += 2) {
        for (int i = 0; i <= 48; i++) {
            double t = i / 48.;
            double a = (6.28 + direction * .45) * t * (1.35 - .35 * t);
            double r = 64 + 6 * sin(3 * a) + 3 * cos(5 * a);
            p[i] = (KSample){120 + (int)round(r * cos(a)),
                             110 + (int)round(.91 * r * sin(a)), i};
        }
        KStroke stroke = {p, 49, 50};
        assert(!k_closed(&stroke, 4, 65536));
        assert(k_fit(&stroke).type == K_CIRCLE);
        stroke.count = 28;
        assert(k_fit(&stroke).type == K_RAW);
    }
    // A round contour with eight uneven radii used to
    // reach polygon simplification when the ellipse residual was too high.
    KSample rough[] = {{145,100,0},{137,132,0},{100,145,0},{65,130,0},{51,100,0},
                       {65,70,0},{100,60,0},{143,63,0},{145,100,0}};
    assert(k_fit(&(KStroke){rough,9,0}).type == K_CIRCLE);
    puts("Uneven loops, gaps, overshoot, sparse contours and open arcs passed");
}

int main(void) {
    hand_loops();
    groups();
    KSample line[]={{5,50,0},{40,52,0},{100,51,0}};
    KShape fit=k_fit(&(KStroke){line,3,0});
    assert(fit.type==K_LINE && fit.p[0].y==fit.p[1].y);
    KSample triangle[]={{50,0,0},{90,80,0},{10,80,0},{51,1,0}};
    fit=k_fit(&(KStroke){triangle,4,0});
    assert(fit.type==K_POLYGON && fit.count==3);
    KSample open[]={{20,30,0},{50,60,0},{70,30,0},{90,60,0}};
    assert(k_fit(&(KStroke){open,4,0}).type==K_RAW);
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
    KShape circle = replay("recognition/fixtures/smile.txt", 254, 291, 1, K_SHAPES);
    KShape square = replay("recognition/fixtures/smile.txt", 317, 350, 1, K_SHAPES);
    square = k_align(square, circle);
    assert(circle.p[1].x - circle.p[0].x == 88); // 90 pixels with the 2px pen
    assert(square.p[0].y == circle.p[0].y && square.p[1].y == circle.p[1].y);
    assert(square.p[1].x - square.p[0].x == 88);
    assert(square.p[0].x > circle.p[1].x);
    replay("recognition/fixtures/recognition.txt", 102, 156, 7, K_TEXT);
}
