/*
 * libmad - MPEG audio decoder library
 *
 * Granule pull session: a bounded, single-threaded, push-input/pull-output
 * Layer III decoder. One call to mad_granule_next() performs at most the
 * scalefactor, Huffman, joint stereo, IMDCT/overlap-add and synthesis work
 * of one granule and delivers its native fixed-point PCM; the second
 * granule of an MPEG-1 frame is never computed before the first is pulled.
 *
 * The opaque decoder owns every input byte and all codec state, so the
 * caller may move or overwrite the buffers passed to mad_granule_feed()
 * as soon as that call returns. All storage has a fixed size and never
 * grows with the length of the stream.
 */

# ifndef LIBMAD_GRANULE_H
# define LIBMAD_GRANULE_H

# include <stddef.h>
# include <stdint.h>

# include "stream.h"
# include "synth.h"

# ifdef __cplusplus
extern "C" {
# endif

struct mad_granule_decoder;

enum mad_granule_status {
  MAD_GRANULE_ERROR      = -1,	/* stream error; the session is latched   */
  MAD_GRANULE_NEED_INPUT = 0,	/* more compressed bytes are required      */
  MAD_GRANULE_PCM        = 1,	/* one granule of PCM was delivered        */
  MAD_GRANULE_END        = 2	/* finished stream fully drained           */
};

struct mad_granule_progress {
  uint64_t granules;		/* successfully synthesized granules       */
  uint64_t physical_frames;	/* fully finalized physical MPEG frames    */
  uint64_t sample_frames;	/* PCM sample frames delivered per channel */
  size_t buffered_bytes;	/* compressed bytes currently held         */
  enum mad_error error;		/* latched stream error, if any            */
};

/*
 * Create a session. options is 0 or the bitwise OR of
 * MAD_OPTION_IGNORECRC and MAD_OPTION_HALFSAMPLERATE. Unsupported option
 * bits or allocation failure return NULL.
 */
struct mad_granule_decoder *mad_granule_new(int options);

/* Destroy a session; mad_granule_free(0) does nothing. */
void mad_granule_free(struct mad_granule_decoder *);

/*
 * Append compressed bytes. Only the bytes that fit the bounded queue are
 * copied; *accepted receives the copied count (including 0 under
 * backpressure) and no input pointer is retained. NULL data is valid only
 * when length is 0. No spectral or synthesis work is performed. Returns 0
 * on success and -1 for invalid arguments or after finish/error/reset
 * rules are violated.
 */
int mad_granule_feed(struct mad_granule_decoder *, const unsigned char *,
		     size_t length, size_t *accepted);

/*
 * Mark the input complete. Idempotent. Once finished, no further feed is
 * accepted until a reset. Returns 0 on success, -1 on invalid arguments.
 */
int mad_granule_finish(struct mad_granule_decoder *);

/*
 * Produce at most one granule. On MAD_GRANULE_PCM the caller-owned mad_pcm
 * receives 576 native samples per channel (288 with
 * MAD_OPTION_HALFSAMPLERATE); NEED_INPUT, END and ERROR set pcm.length to
 * 0 and leave the sample entries untouched. A stream error latches the
 * session and preserves the already delivered prefix.
 */
int mad_granule_next(struct mad_granule_decoder *, struct mad_pcm *);

/* Read counters without side effects. -1 only for invalid arguments. */
int mad_granule_progress(const struct mad_granule_decoder *,
			 struct mad_granule_progress *);

/*
 * Discard all compressed data, overlap and synthesis history, EOF and
 * error state while retaining the construction options. Afterwards the
 * session behaves like a freshly created one. mad_granule_reset(0) does
 * nothing.
 */
void mad_granule_reset(struct mad_granule_decoder *);

# ifdef __cplusplus
}
# endif

# endif
