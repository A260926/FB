#include "sonic.h"
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static size_t copied;
static int measuring;

void *audio_memmove(void *dest, const void *src, size_t bytes) {
    if (measuring) copied += bytes;
    return memmove(dest, src, bytes);
}

void *audio_memcpy(void *dest, const void *src, size_t bytes) {
    if (measuring) copied += bytes;
    return memcpy(dest, src, bytes);
}

int main(void) {
    short input[2048*2], output[14];
    sonicStream track = sonicCreateStream(24000, 2);
    if (!track) return 2;
    for (int j = 0; j < 2048*2; ++j) input[j] = (short)((j*73)%29003 - 14000);
    if (!sonicWriteShortToStream(track, input, 2048)) return 3;
    measuring = 1;
    int frames = 0, n = 0;
    while ((n = sonicReadShortFromStream(track, output, 7)) > 0) frames += n;
    measuring = 0;
    printf("output_frames=%d copied_bytes_per_channel_sample=%.3f\n", frames, copied/(frames*2.0));
    if (!sonicWriteShortToStream(track, input, 23)) return 3;
    sonicSetSampleRate(track, 48000);
    printf("old_frames_available_after_format_change=%d\n", sonicSamplesAvailable(track));
    sonicDestroyStream(track);
    return 0;
}
