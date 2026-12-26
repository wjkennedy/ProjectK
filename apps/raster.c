#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include <ctype.h>
#include <limits.h>

int valid_size(int w, int h) {
    return w > 0 && h > 0 && w <= 32767 && h <= 32767 && (size_t)w * h <= 64000000;
}
static int number(FILE *f) {
    int c, v = 0;
    do {
        c = fgetc(f);
        if (c == '#') {
            while (c != EOF && c != '\n')
                c = fgetc(f);
        }
    } while (isspace(c));
    if (!isdigit(c))
        return -1;
    while (isdigit(c)) {
        if (v > 65535)
            return -1;
        v = v * 10 + c - '0';
        c = fgetc(f);
    }
    if (c == '\r') {
        c = fgetc(f);
        if (c != '\n')
            ungetc(c, f);
    }
    return v;
}
static unsigned char *pgm(FILE *f, int *w, int *h) {
    if (fgetc(f) != 'P')
        return NULL;
    int mode = fgetc(f);
    if (mode != '5' && mode != '2')
        return NULL;
    *w = number(f);
    *h = number(f);
    int max = number(f);
    if (!valid_size(*w, *h) || max < 1 || max > 255)
        return NULL;
    int n = *w * *h;
    unsigned char *buf = malloc(n);
    if (!buf)
        return NULL;
    for (int i = 0; i < n; i++) {
        int g = mode == '5' ? fgetc(f) : number(f);
        if (g < 0 || g > max) {
            free(buf);
            return NULL;
        }
        buf[i] = (g * 255 + max / 2) / max;
    }
    return buf;
}
#ifdef __APPLE__
#include <CoreGraphics/CoreGraphics.h>
#include <ImageIO/ImageIO.h>
static unsigned char *decode(const char *path, int *w, int *h) {
    CFURLRef url =
        CFURLCreateFromFileSystemRepresentation(NULL, (const UInt8 *)path, strlen(path), false);
    if (!url)
        return NULL;
    CGImageSourceRef source = CGImageSourceCreateWithURL(url, NULL);
    CFRelease(url);
    if (!source)
        return NULL;
    CGImageRef image = CGImageSourceCreateImageAtIndex(source, 0, NULL);
    CFRelease(source);
    if (!image)
        return NULL;
    *w = CGImageGetWidth(image);
    *h = CGImageGetHeight(image);
    unsigned char *buf = NULL;
    if (valid_size(*w, *h)) {
        CGColorSpaceRef rgb = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
        CGContextRef ctx = CGBitmapContextCreate(
            NULL, *w, *h, 8, 4 * *w, rgb, kCGImageAlphaPremultipliedLast | kCGBitmapByteOrder32Big);
        CGColorSpaceRelease(rgb);
        if (ctx) {
            CGRect bounds = CGRectMake(0, 0, *w, *h);
            CGContextSetRGBFillColor(ctx, 1, 1, 1, 1);
            CGContextFillRect(ctx, bounds);
            CGContextDrawImage(ctx, bounds, image);
            unsigned char *p = CGBitmapContextGetData(ctx);
            buf = malloc(*w * *h);
            if (buf)
                for (int i = 0; i < *w * *h; i++, p += 4)
                    buf[i] = (77 * p[0] + 150 * p[1] + 29 * p[2] + 128) >> 8;
            CGContextRelease(ctx);
        }
    }
    CGImageRelease(image);
    return buf;
}
#else
#include <unistd.h>
#include <sys/wait.h>
static unsigned char *decode(const char *path, int *w, int *h) {
    int fds[2];
    if (pipe(fds) < 0)
        return NULL;
    pid_t pid = fork();
    if (!pid) {
        close(fds[0]);
        dup2(fds[1], 1);
        close(fds[1]);
        if (!freopen(path, "rb", stdin))
            _exit(1);
        execlp("magick", "magick", "-[0]", "-background", "white", "-alpha", "remove",
               "-colorspace", "Gray", "-depth", "8", "pgm:-", (char *)NULL);
        _exit(1);
    }
    close(fds[1]);
    if (pid < 0) {
        close(fds[0]);
        return NULL;
    }
    FILE *f = fdopen(fds[0], "rb");
    unsigned char *buf = f ? pgm(f, w, h) : NULL;
    if (f)
        fclose(f);
    else
        close(fds[0]);
    waitpid(pid, NULL, 0);
    return buf;
}
#endif
unsigned char *load_image(const char *path, int *w, int *h) {
    FILE *f = fopen(path, "rb");
    if (!f)
        return NULL;
    unsigned char *buf = pgm(f, w, h);
    fclose(f);
    return buf ? buf : decode(path, w, h);
}
