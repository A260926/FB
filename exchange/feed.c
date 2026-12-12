#include "gifenc.h"
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>

static int recording;
static uint64_t bytes;

void *gif_probe_malloc(size_t size) {
    if (recording)
        bytes += size;
    return malloc(size);
}

void *gif_probe_calloc(size_t count, size_t size) {
    if (recording)
        bytes += (uint64_t)count * size;
    return calloc(count, size);
}

void *gif_probe_realloc(void *old, size_t size) {
    if (recording)
        bytes += size;
    return realloc(old, size);
}

int main(int argc, char **argv) {
    if (argc != 7)
        return 2;
    int width = atoi(argv[2]), height = atoi(argv[3]), depth = atoi(argv[4]);
    int background = atoi(argv[5]), loop = atoi(argv[6]);
    uint8_t palette[768];
    size_t palette_size = 3u << depth;
    if (fread(palette, 1, palette_size, stdin) != palette_size)
        return 3;
    ge_GIF *gif = ge_new_gif(argv[1], width, height, palette, depth, background, loop);
    if (!gif)
        return 4;
    size_t count = (size_t)width * height;
    uint8_t time[2];
    uint64_t maximum = 0;
    while (fread(time, 1, sizeof(time), stdin) == sizeof(time)) {
        if (fread(gif->frame, 1, count, stdin) != count)
            return 5;
        bytes = 0;
        recording = 1;
        ge_add_frame(gif, time[0] | (uint16_t)time[1] << 8);
        recording = 0;
        if (maximum < bytes)
            maximum = bytes;
    }
    ge_close_gif(gif);
    printf("%llu\n", (unsigned long long)maximum);
    return 0;
}
