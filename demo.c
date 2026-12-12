#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef union { size_t size; long double alignment; } Header;
static size_t live, peak, calls;

static void *measured_alloc(size_t length)
{
    Header *p = malloc(length + sizeof *p);
    if (!p) return NULL;
    p->size = length;
    live += length;
    if (live > peak) peak = live;
    calls++;
    return p + 1;
}

static void *measured_calloc(size_t n, size_t length)
{
    if (length && n > SIZE_MAX / length) return NULL;
    void *p = measured_alloc(n * length);
    if (p) memset(p, 0, n * length);
    return p;
}

static void measured_free(void *value)
{
    if (!value) return;
    Header *p = (Header*)value - 1;
    live -= p->size;
    free(p);
}

static void *measured_realloc(void *value, size_t length)
{
    if (!value) return measured_alloc(length);
    Header *p = (Header*)value - 1;
    size_t old = p->size;
    p = realloc(p, length + sizeof *p);
    if (!p) return NULL;
    p->size = length;
    live = live - old + length;
    if (live > peak) peak = live;
    calls++;
    return p + 1;
}

#define malloc measured_alloc
#define calloc measured_calloc
#define realloc measured_realloc
#define free measured_free
#include "schrift.c"
#undef malloc
#undef calloc
#undef realloc
#undef free

int main(void)
{
    SFT_Font *font = sft_loadfile("resources/Ubuntu-Regular.ttf");
    if (font == NULL) return 1;
    SFT settings = {.font = font, .xScale = 383.5, .yScale = 446.25,
                    .xOffset = 0.375, .yOffset = 0.25};
    SFT_Glyph glyph;
    SFT_GMetrics m;
    if (sft_lookup(&settings, 'G', &glyph) || sft_gmetrics(&settings, glyph, &m)) return 2;
    size_t pixels = (size_t)m.minWidth * m.minHeight;
    unsigned char *mask = malloc(pixels);
    if (!mask) return 3;
    size_t baseline = peak = live;
    calls = 0;
    SFT_Image image = {.pixels = mask, .width = m.minWidth, .height = m.minHeight};
    if (sft_render(&settings, glyph, image)) return 4;
    printf("mask %d x %d, destination %zu B, extra heap %zu B, %zu allocations\n",
           image.width, image.height, pixels, peak - baseline, calls);
    free(mask);
    sft_freefont(font);
    return 0;
}
