/**
 * SDL_sound; An abstract sound format decoding API.
 *
 * Please see the file LICENSE.txt in the source's root directory.
 *
 * Finite, sample-frame-accurate looping for seekable WAV sources. The logic
 *  lives entirely below the public Sound_Decode() boundary: natural loop
 *  backjumps re-seek the decoder without ever flushing, clearing or
 *  recreating the SDL_AudioStream, so resampling history stays continuous
 *  across repeats. This header is force-included into every production
 *  translation unit, so it has to stand on its own.
 */

#ifndef SDL_SOUND_LOOP_H_
#define SDL_SOUND_LOOP_H_

#include <SDL3_sound/SDL_sound.h>

#ifdef __cplusplus
extern "C" {
#endif

/* This header is force-included ahead of the decoder sources, where the
   SOUND_SUPPORTS_* defaults from SDL_sound_internal.h may not be visible
   yet; match that header's default-on convention. */
#ifndef SOUND_SUPPORTS_WAV
#define SOUND_SUPPORTS_WAV 1
#endif

/* Opaque loop scene; one per Sound_Sample, allocated by Sound_SetLoop(). */
typedef struct Sound_LoopState Sound_LoopState;

/*
 * Install or replace a loop configuration, starting playback at logical
 *  frame zero. Validates every argument, including Uint64 overflow, before
 *  touching the sample; on failure the previous configuration (if any) is
 *  left intact. Returns 1 on success, 0 on error.
 */
int __Sound_LoopConfigure(Sound_Sample *sample, Uint64 start, Uint64 end,
                          Uint32 additional_repeats);

/* Tear down the loop scene during Sound_FreeSample(). */
void __Sound_LoopDestroy(Sound_Sample *sample);

/* Resize the private decoder staging area after Sound_SetBufferSize(). */
int __Sound_LoopResizeStaging(Sound_Sample *sample, Uint32 new_size);

/* Nonzero while a loop configuration is installed. */
int __Sound_LoopActive(const Sound_Sample *sample);

/*
 * Decoder-facing replacement for internal->funcs->read(): emits native PCM
 *  frames for the logical input, performing the loop backjumps itself. The
 *  caller keeps feeding everything returned here into the same
 *  SDL_AudioStream.
 */
Uint32 __Sound_LoopRead(Sound_Sample *sample);

/* Advance the delivered-frame clock by complete desired-format frames. */
void __Sound_LoopClockDelivered(Sound_Sample *sample, Uint32 desired_frames);

/* Explicit seek to a frame in the expanded logical input. */
int __Sound_LoopSeek(Sound_Sample *sample, Uint64 logical_frame);

/* Rewind to logical frame zero, keeping the configuration. */
int __Sound_LoopRewind(Sound_Sample *sample);

/* Fill the public position record from the delivered clock. */
int __Sound_LoopGetPosition(Sound_Sample *sample, Sound_LoopPosition *pos);

/*
 * WAV backend hooks. Frame-accurate seeking may land inside an ADPCM block
 *  and never rounds to milliseconds. Both are only compiled with the WAV
 *  decoder.
 */
#if SOUND_SUPPORTS_WAV
/* Reports the native frame count and whether this WAV can be looped. */
int __Sound_WAV_LoopInfo(Sound_Sample *sample, Uint64 *total_frames,
                         int *loop_capable);

/* Positions the decoder so the next emitted frame is the given one. */
int __Sound_WAV_SeekFrame(Sound_Sample *sample, Uint64 frame);
#endif

#ifdef __cplusplus
}
#endif

#endif /* SDL_SOUND_LOOP_H_ */
