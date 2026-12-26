#ifndef K_INK_H
#define K_INK_H
#include <stddef.h>
#include <stdint.h>

// Project K representation. Integer input coordinates, monotonic milliseconds.
// Preserve the pen-up time separately so a pause is not a synthesized point.
typedef struct { int32_t x, y; uint32_t ms; } KSample;
typedef struct { const KSample *points; size_t count; uint32_t up_ms; } KStroke;
typedef struct { const KStroke *strokes; size_t count; } KStrokeBundle;

typedef enum {
    K_TEXT, K_NUMBERS, K_LETTERS, K_INK_TEXT, K_TEXT_SHAPES, K_SHAPES, K_SKETCHES,
    K_MODE_COUNT
} KInputMode;
typedef enum { K_DEFAULT, K_NUMERIC_FIELD, K_LETTER_FIELD } KTextSetting;
typedef struct { int text, shapes, ink; KTextSetting setting; } KInputConfig;
extern const KInputConfig k_input_modes[K_MODE_COUNT];

// Only the endpoint gate. The caller supplies the sample minimum and scale
// (65536 for unit scale). A positive result does not classify the stroke.
int k_closed(const KStroke *stroke, size_t minimum, uint32_t scale16);
#endif
