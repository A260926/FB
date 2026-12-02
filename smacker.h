/**
	libsmacker - A C library for decoding .smk Smacker Video files
	Copyright (C) 2012-2020 Greg Kennedy

	libsmacker is a cross-platform C library which can be used for
	decoding Smacker Video files produced by RAD Game Tools.

	This program is free software: you can redistribute it and/or modify
	it under the terms of the GNU Lesser General Public License as published by
	the Free Software Foundation, either version 2.1 of the License, or
	(at your option) any later version.

	This program is distributed in the hope that it will be useful,
	but WITHOUT ANY WARRANTY; without even the implied warranty of
	MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
	GNU Lesser General Public License for more details.

	You should have received a copy of the GNU Lesser General Public License
	along with this program.  If not, see <http://www.gnu.org/licenses/>.
*/

#ifndef SMACKER_H
#define SMACKER_H

/* includes - needed for FILE* here */
#include <stdio.h>

/** forward-declaration for an struct */
typedef struct smk_t * smk;

/** a few defines as return codes from smk_next() */
#define SMK_DONE	0x00
#define SMK_MORE	0x01
#define SMK_LAST	0x02
#define SMK_ERROR	-1

/** return codes from the smk_preview_* snapshot API */
#define SMK_PREVIEW_OK		0x00
/** a required compressed chunk is not currently available (streaming mode) */
#define SMK_PREVIEW_MISSING	0x01
/** replaying up to the requested frame would exceed the block budget */
#define SMK_PREVIEW_BUDGET	0x02
/** bad argument / frame number */
#define SMK_PREVIEW_BADARG	0x03

/** file-processing mode, pass to smk_open_file */
#define SMK_MODE_DISK          0x00
#define SMK_MODE_MEMORY	       0x01
#define SMK_MODE_MEMORY_STREAM 0x02

/** Y-scale meanings */
#define	SMK_FLAG_Y_NONE	0x00
#define	SMK_FLAG_Y_INTERLACE	0x01
#define	SMK_FLAG_Y_DOUBLE	0x02

/** track mask and enable bits */
#define	SMK_AUDIO_TRACK_0	0x01
#define	SMK_AUDIO_TRACK_1	0x02
#define	SMK_AUDIO_TRACK_2	0x04
#define	SMK_AUDIO_TRACK_3	0x08
#define	SMK_AUDIO_TRACK_4	0x10
#define	SMK_AUDIO_TRACK_5	0x20
#define	SMK_AUDIO_TRACK_6	0x40
#define	SMK_VIDEO_TRACK	0x80

/* PUBLIC FUNCTIONS */
#ifdef __cplusplus
extern "C" {
#endif

/* OPEN OPERATIONS */
/** open an smk (from a file) */
smk smk_open_file(const char * filename, unsigned char mode);
/** open an smk (from a file pointer) */
smk smk_open_filepointer(FILE * file, unsigned char mode);
/** read an smk (from a memory buffer) */
smk smk_open_memory(const unsigned char * buffer, unsigned long size);
/** read an smk (from a memory buffer; without reading frames) */
smk smk_open_memory_stream(const unsigned char * buffer, unsigned long size);

/* CLOSE OPERATIONS */
/** close out an smk file and clean up memory */
void smk_close(smk object);

/* GET FILE INFO OPERATIONS */
char smk_info_all(const smk object, unsigned long * frame, unsigned long * frame_count, unsigned char * frame_type, double * usf);
char smk_info_video(const smk object, unsigned long * w, unsigned long * h, unsigned char * y_scale_mode);
char smk_info_audio(const smk object, unsigned char * track_mask, unsigned char channels[7], unsigned char bitdepth[7], unsigned long audio_rate[7]);

/* ENABLE/DISABLE Switches */
char smk_enable_all(smk object, unsigned char mask);
char smk_enable_video(smk object, unsigned char enable);
char smk_enable_audio(smk object, unsigned char track, unsigned char enable);

/** Retrieve palette */
const unsigned char * smk_get_palette(const smk object);
/** Retrieve video frame, as a buffer of size w*h */
const unsigned char * smk_get_video(const smk object);
/** Retrieve decoded audio chunk, track N */
const unsigned char * smk_get_audio(const smk object, unsigned char track);
/** Get size of currently pointed decoded audio chunk, track N */
unsigned long smk_get_audio_size(const smk object, unsigned char track);

/** rewind to first frame and unpack */
char smk_first(smk object);
/** advance to next frame and unpack */
char smk_next(smk object);
/** seek to first keyframe before/at N in an smk */
char smk_seek_keyframe(smk object, unsigned long frame);
/** set chunk data pointer for MEMORY_STREAM mode */
char smk_set_chunk(smk object, unsigned long frame, unsigned char * chunk);

/* PREVIEW (thumbnail snapshot) OPERATIONS */
/**
 * A self-contained thumbnail snapshot.
 *
 * The palette and indexed image are owned by this result: later previews,
 * continued playback on the source smk, or destroying the preview instance
 * never modify them.  Release with smk_preview_result_free().
 *
 * frame         - logical frame number represented by the snapshot
 *                 (a ring block is a loop transition, never an extra frame)
 * w, h          - image dimensions; image holds w*h palette indices
 * palette       - 256 RGB entries (768 bytes), 8-bit per channel
 * image         - w*h palette indices
 * audio_size[7] - size of the audio record carried by the represented block,
 *                 per track (0 when the block has no record for that track);
 *                 this is metadata, no audio samples are decoded
 * replayed      - number of compressed blocks actually replayed/parsed to
 *                 satisfy the request (including any anchor preparation)
 */
typedef struct smk_preview_result_t {
	unsigned long frame;
	unsigned long w;
	unsigned long h;
	unsigned char * palette;
	unsigned char * image;
	unsigned long audio_size[7];
	unsigned long replayed;
} smk_preview_result;

/** opaque preview instance handle */
typedef struct smk_preview_t * smk_preview;

/**
 * Create a preview instance bound to an open smk.
 *
 * The instance never touches the playback handle's decode position, palette,
 * frame buffer, audio buffers or public cursor: all replay uses a private,
 * single decode working state.  Works with every source backend
 * (smk_open_filepointer / smk_open_memory / smk_open_memory_stream +
 * smk_set_chunk), reusing those existing read boundaries.
 */
smk_preview smk_preview_open(smk object);

/**
 * Produce a snapshot of logical frame number 'frame'.
 *
 * Replay starts only from a provable anchor (a block that is both a video
 * keyframe and carries a full palette) and reuses the real delta and palette
 * parsers.  'max_blocks' caps the number of compressed blocks that may be
 * entered for this request (anchor preparation included); a zero budget may
 * only be served from the instance's existing complete caches.
 *
 * On SMK_PREVIEW_OK the result (caller-owned, free it with
 * smk_preview_result_free) is fully populated and 'replayed' reports the
 * blocks actually consumed.  On SMK_PREVIEW_MISSING / SMK_PREVIEW_BUDGET no
 * result is returned and '*replayed' (when non-NULL) still reports how many
 * blocks were actually replayed before giving up; the playback handle is
 * left untouched in every case.
 */
char smk_preview_get(smk_preview pv, unsigned long frame,
	unsigned long max_blocks, smk_preview_result ** result,
	unsigned long * replayed);

/** free a result returned by smk_preview_get() */
void smk_preview_result_free(smk_preview_result * result);

/** destroy a preview instance and its private caches */
void smk_preview_close(smk_preview pv);

#ifdef __cplusplus
}
#endif

#endif
