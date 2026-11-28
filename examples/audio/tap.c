/*
  Simple DirectMedia Layer
  Copyright (C) 1997-2026 Sam Lantinga <slouken@libsdl.org>

  This software is provided 'as-is', without any express or implied
  warranty.  In no event will the authors be held liable for any damages
  arising from the use of this software.

  Permission is granted to anyone to use this software for any purpose,
  including commercial applications, and to alter it and redistribute it
  freely, subject to the following restrictions:

  1. The origin of this software must not be misrepresented; you must not
     claim that you wrote the original software. If you use this product,
     an acknowledgment in the product documentation would be appreciated but
     is not required.
  2. Altered source versions must be plainly marked as such, and must not be
     misrepresented as being the original software.
  3. This notice may not be removed or altered from any source distribution.
*/
// Audio stream tap demo: one decoded track feeds a local-playback route and a
// recording-conversion route at a different sample rate, with no audio device.
//
// The producer holds one copy of the generated stereo audio. Two taps convert
// it to 48 kHz and 32 kHz respectively; their output is checked against the
// original samples and an independently built reference conversion.

#include <SDL3/SDL.h>
#include <math.h>
#include <stdio.h>

#define FRAMES 2048

static int fail(const char *what)
{
    fprintf(stderr, "tap demo failed: %s (%s)\n", what, SDL_GetError());
    return 1;
}

// Read everything the stream can produce after a flush.
static int read_all(SDL_AudioStream *stream, Uint8 *out, int cap)
{
    int total = 0;
    for (;;) {
        int chunk = SDL_min(cap - total, 257 * (int)sizeof(float) * 2);
        int got = SDL_GetAudioStreamData(stream, out + total, chunk);
        if (got < 0) {
            return -1;
        }
        total += got;
        if (got == 0) {
            return total;
        }
    }
}

int main(void)
{
    const SDL_AudioSpec src = { SDL_AUDIO_F32, 2, 48000 };
    const SDL_AudioSpec dst_playback = { SDL_AUDIO_F32, 2, 48000 };
    const SDL_AudioSpec dst_recording = { SDL_AUDIO_F32, 2, 32000 };

    static float input[FRAMES * 2];
    for (int i = 0; i < FRAMES; ++i) {
        // Asymmetric, non-zero stereo content: distinct waves per channel.
        input[i * 2] = 0.5f * sinf(i * 2.0f * SDL_PI_F / 127.0f) + 0.25f * sinf(i * 2.0f * SDL_PI_F / 31.0f);
        input[i * 2 + 1] = 0.7f * sinf(i * 2.0f * SDL_PI_F / 97.0f) - 0.2f;
    }

    SDL_AudioStream *producer = SDL_CreateAudioStream(&src, &dst_playback);
    if (!producer) {
        return fail("SDL_CreateAudioStream");
    }

    SDL_AudioStream *playback = SDL_CreateAudioStreamTap(producer, &dst_playback);
    SDL_AudioStream *recording = SDL_CreateAudioStreamTap(producer, &dst_recording);
    if (!playback || !recording) {
        return fail("SDL_CreateAudioStreamTap");
    }

    // An independent reference conversion for the 32 kHz recording route.
    SDL_AudioStream *reference = SDL_CreateAudioStream(&src, &dst_recording);
    if (!reference) {
        return fail("reference SDL_CreateAudioStream");
    }

    if (!SDL_PutAudioStreamData(producer, input, sizeof(input)) ||
        !SDL_PutAudioStreamData(reference, input, sizeof(input))) {
        return fail("SDL_PutAudioStreamData");
    }
    if (!SDL_FlushAudioStream(producer) || !SDL_FlushAudioStream(reference)) {
        return fail("SDL_FlushAudioStream");
    }

    static Uint8 play_out[sizeof(input)];
    static Uint8 rec_out[sizeof(input) * 2];
    static Uint8 ref_out[sizeof(input) * 2];

    const int play_bytes = read_all(playback, play_out, sizeof(play_out));
    const int rec_bytes = read_all(recording, rec_out, sizeof(rec_out));
    const int ref_bytes = read_all(reference, ref_out, sizeof(ref_out));
    if (play_bytes != (int)sizeof(input) || rec_bytes <= 0 || ref_bytes <= 0) {
        return fail("drain length");
    }

    // Same-rate tap reproduces the generated samples exactly.
    if (SDL_memcmp(play_out, input, sizeof(input)) != 0) {
        return fail("playback content differs from input");
    }

    // The two rates produce different, sensibly sized frame counts.
    const int play_frames = play_bytes / (2 * (int)sizeof(float));
    const int rec_frames = rec_bytes / (2 * (int)sizeof(float));
    if (play_frames != FRAMES || rec_frames >= FRAMES) {
        return fail("unexpected frame counts");
    }

    // The resampled tap must match a standalone reference conversion exactly.
    if (rec_bytes != ref_bytes || SDL_memcmp(rec_out, ref_out, (size_t)rec_bytes) != 0) {
        return fail("recording content differs from reference conversion");
    }

    // Spot-check real signal content rather than just lengths.
    const float *rec = (const float *)rec_out;
    bool any_nonzero = false;
    for (int i = 0; i < rec_frames * 2; ++i) {
        if (rec[i] != 0.0f) {
            any_nonzero = true;
            break;
        }
    }
    if (!any_nonzero) {
        return fail("recording output is silent");
    }

    printf("tap demo: %d input frames -> %d playback frames, %d recording frames (32 kHz)\n",
           FRAMES, play_frames, rec_frames);

    SDL_DestroyAudioStream(reference);
    SDL_DestroyAudioStream(recording);
    SDL_DestroyAudioStream(playback);
    SDL_DestroyAudioStream(producer);

    puts("AUDIO_TAP_DEMO_OK");
    return 0;
}
