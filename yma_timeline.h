#ifndef YMA_TIMELINE_H
#define YMA_TIMELINE_H

/*
	Continuous-predictor sample timelines over Yamaha ADPCM-A data.

	A yma_clip is an immutable, reference-counted description of a
	mono ADPCM-A sample sequence: raw nibbles plus concatenation,
	repetition and slicing. Positions and lengths count decoded mono
	samples, one per nibble, high nibble first.

	Construction failures (out of range, uint64 overflow, allocation
	failure, depth above 64) return NULL; existing objects are not
	affected. yma_clip_release and yma_cursor_free accept NULL.
*/

#include <stddef.h>
#include <stdint.h>

typedef struct yma_clip yma_clip;

typedef struct yma_cursor yma_cursor;

typedef struct yma_seek_stats {
	uint64_t scalar_steps; /* per-nibble production steps really executed */
	uint64_t map_entries;  /* transition map entries really inspected */
} yma_seek_stats;

/* New clip over count nibbles of data starting at nibble first_nibble.
 * data may be NULL only when bytes is 0 (and the range must be empty).
 * At most 1048576 bytes are accepted. The bytes are copied. */
yma_clip *yma_clip_new(const uint8_t *data, size_t bytes,
                       uint64_t first_nibble, uint64_t count);

/* Play a then b with no predictor reset at the join. */
yma_clip *yma_clip_concat(const yma_clip *a, const yma_clip *b);

/* Play a times times back to back with no predictor reset at the loops. */
yma_clip *yma_clip_repeat(const yma_clip *a, uint64_t times);

/* Take count nibbles starting at sample first. */
yma_clip *yma_clip_slice(const yma_clip *a, uint64_t first, uint64_t count);

uint64_t yma_clip_length(const yma_clip *clip);

/* Releases one reference; child clips keep the data they still need. */
void yma_clip_release(yma_clip *clip);

/* Cursor: independent reference to the whole track, starting at logical
 * position 0 with predictor history 0 and step_index 0. */
yma_cursor *yma_cursor_new(const yma_clip *clip);
void yma_cursor_free(yma_cursor *cursor);

/* Seek to 0..length. The resulting predictor state equals decoding every
 * preceding nibble from the start. Seeking to length is a recoverable EOF.
 * Out of range returns -1 and leaves position and state untouched. */
int yma_cursor_seek(yma_cursor *cursor, uint64_t position);

uint64_t yma_cursor_tell(const yma_cursor *cursor);

/* Decode up to capacity samples. Returns 0 on success; at EOF written is 0
 * and no padding is produced. capacity 0 allows out == NULL. On invalid
 * pointers returns -1 and changes nothing. */
int yma_cursor_read(yma_cursor *cursor, int16_t *out, size_t capacity,
                    size_t *written);

/* Statistics for the last seek or read; querying does not reset them. */
void yma_cursor_stats(const yma_cursor *cursor, yma_seek_stats *stats);

#endif
