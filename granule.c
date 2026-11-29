/*
 * libmad - MPEG audio decoder library
 *
 * Bounded granule pull session built on the shared Layer III granule
 * primitive (mad_layer3_granule) and range synthesis primitive
 * (mad_synth_range). Compressed input is copied into a fixed-size ring
 * and never borrowed; a physical frame is linearized once, with an 8-byte
 * guard, before header/CRC/side information preparation. Suspension
 * between the two granules of an MPEG-1 frame keeps every bit position,
 * remaining bit count, SCFSI scalefactor and overlap/filterbank history
 * inside the constant-size decoder object.
 */

# ifdef HAVE_CONFIG_H
#  include "config.h"
# endif

# include "global.h"

# include <stdlib.h>
# include <string.h>

# ifdef HAVE_LIMITS_H
#  include <limits.h>
# else
#  define CHAR_BIT 8
# endif

# include "bit.h"
# include "stream.h"
# include "frame.h"
# include "synth.h"
# include "layer3.h"
# include "granule.h"

/*
 * Largest ordinary Layer III physical frame (MPEG-1, 320 kbit/s, padded:
 * 144 * 320000 / 32000 + 1 = 1441 bytes). Free-format streams are
 * rejected, so no frame can exceed this bound.
 */
# define GRANULE_FRAME_MAX	1441

/*
 * Bounded post-frame-header lookahead: the next frame's main_data_begin
 * field lies within the first 8 bytes following the current frame.
 */
# define GRANULE_LOOKAHEAD	8

/* Largest linearized region: one physical frame plus the lookahead. */
# define GRANULE_LINEAR_MAX	(GRANULE_FRAME_MAX + GRANULE_LOOKAHEAD)

/* Ring capacity chosen so queue plus linearized region never exceed 16384. */
# define GRANULE_QUEUE_CAP	(16384 - GRANULE_LINEAR_MAX)

# define GRANULE_OPTION_MASK	(MAD_OPTION_IGNORECRC | MAD_OPTION_HALFSAMPLERATE)

struct mad_granule_decoder {
  int options;

  /* bounded compressed-byte ring */
  unsigned char queue[GRANULE_QUEUE_CAP];
  size_t q_head, q_tail, q_count;

  /* contiguous physical frame, bounded lookahead and a zeroed guard tail */
  unsigned char frame_buf[GRANULE_LINEAR_MAX + MAD_BUFFER_GUARD];
  size_t frame_avail;

  /* Layer III reservoir carried between physical frames */
  unsigned char main_data[MAD_BUFFER_MDLEN];
  unsigned int md_held;

  struct mad_stream stream;
  struct mad_frame frame;
  struct mad_synth synth;
  mad_fixed_t overlap[2][32][18];

  struct mad_layer3_context context;

  /* per-frame reservoir bookkeeping valid while frame_active is set */
  unsigned int frame_len;		/* physical frame length in bytes   */
  unsigned int frame_free;		/* slots unused by this main_data   */
  unsigned int next_md_begin;		/* next frame's main_data_begin     */
  unsigned int frame_mdb;		/* this frame's main_data_begin     */
  unsigned int frame_md_len;		/* assembled main_data length       */
  int frame_active;			/* sideinfo done, granules pending  */

  int finished;				/* finish() has been called         */
  int have_format;			/* a header has established format  */
  int lsf;				/* established MPEG-2 LSF identity  */
  unsigned int samplerate;		/* established sample rate          */
  unsigned int channels;		/* established channel count        */

  enum mad_error error;			/* latched stream error             */

  uint64_t granules;
  uint64_t physical_frames;
  uint64_t sample_frames;
};

/*
 * Copy n bytes out of the ring starting at logical position pos relative
 * to the current head.
 */
static
void queue_gather(struct mad_granule_decoder *decoder, size_t pos,
		  unsigned char *dest, size_t n)
{
  size_t index = (decoder->q_head + pos) % GRANULE_QUEUE_CAP;

  while (n--) {
    *dest++ = decoder->queue[index];
    if (++index == GRANULE_QUEUE_CAP)
      index = 0;
  }
}

static
void queue_advance(struct mad_granule_decoder *decoder, size_t n)
{
  decoder->q_head = (decoder->q_head + n) % GRANULE_QUEUE_CAP;
  decoder->q_count -= n;
}

/*
 * Validate the four header bytes for the formats this session supports:
 * MPEG-1/2 Layer III, ordinary bit rates, no MPEG-2.5, no free format.
 */
static
enum mad_error header_precheck(unsigned char const *bytes)
{
  if (!(bytes[0] == 0xff && (bytes[1] & 0xe0) == 0xe0))
    return MAD_ERROR_LOSTSYNC;

  if ((bytes[1] & 0x10) == 0)		/* MPEG 2.5 indicator */
    return MAD_ERROR_LOSTSYNC;

  if (((bytes[1] >> 1) & 0x3) != 1)	/* Layer III only */
    return MAD_ERROR_BADLAYER;

  if ((bytes[2] >> 4) == 0 || (bytes[2] >> 4) == 15)
    return MAD_ERROR_BADBITRATE;	/* free format / forbidden rate */

  if (((bytes[2] >> 2) & 0x3) == 3)
    return MAD_ERROR_BADSAMPLERATE;

  return MAD_ERROR_NONE;
}

static
void decoder_reset_state(struct mad_granule_decoder *decoder)
{
  decoder->q_head = decoder->q_tail = decoder->q_count = 0;
  decoder->frame_avail = 0;
  decoder->md_held = 0;

  mad_stream_init(&decoder->stream);
  mad_stream_options(&decoder->stream, decoder->options);
  mad_frame_init(&decoder->frame);
  decoder->frame.options = decoder->options;
  memset(decoder->overlap, 0, sizeof decoder->overlap);
  decoder->frame.overlap = &decoder->overlap;
  mad_synth_init(&decoder->synth);

  memset(&decoder->context, 0, sizeof decoder->context);
  memset(decoder->main_data, 0, sizeof decoder->main_data);
  memset(decoder->frame_buf, 0, sizeof decoder->frame_buf);

  decoder->frame_len = 0;
  decoder->frame_free = 0;
  decoder->next_md_begin = 0;
  decoder->frame_mdb = 0;
  decoder->frame_md_len = 0;
  decoder->frame_active = 0;

  decoder->finished = 0;
  decoder->have_format = 0;
  decoder->lsf = 0;
  decoder->samplerate = 0;
  decoder->channels = 0;

  decoder->error = MAD_ERROR_NONE;

  decoder->granules = 0;
  decoder->physical_frames = 0;
  decoder->sample_frames = 0;
}

struct mad_granule_decoder *mad_granule_new(int options)
{
  struct mad_granule_decoder *decoder;

  if (options & ~GRANULE_OPTION_MASK)
    return 0;

  decoder = calloc(1, sizeof *decoder);
  if (decoder == 0)
    return 0;

  decoder->options = options;
  decoder_reset_state(decoder);

  return decoder;
}

void mad_granule_free(struct mad_granule_decoder *decoder)
{
  free(decoder);
}

int mad_granule_feed(struct mad_granule_decoder *decoder,
		     const unsigned char *data, size_t length,
		     size_t *accepted)
{
  size_t room, count;

  if (decoder == 0 || accepted == 0 || (data == 0 && length != 0))
    return -1;

  *accepted = 0;

  if (decoder->finished || decoder->error != MAD_ERROR_NONE)
    return -1;

  room = GRANULE_QUEUE_CAP - decoder->q_count;
  count = length < room ? length : room;

  while (count--) {
    decoder->queue[decoder->q_tail] = *data++;
    if (++decoder->q_tail == GRANULE_QUEUE_CAP)
      decoder->q_tail = 0;
    ++decoder->q_count;
    ++*accepted;
  }

  return 0;
}

int mad_granule_finish(struct mad_granule_decoder *decoder)
{
  if (decoder == 0)
    return -1;

  decoder->finished = 1;
  return 0;
}

int mad_granule_progress(const struct mad_granule_decoder *decoder,
			 struct mad_granule_progress *progress)
{
  if (decoder == 0 || progress == 0)
    return -1;

  progress->granules        = decoder->granules;
  progress->physical_frames = decoder->physical_frames;
  progress->sample_frames   = decoder->sample_frames;
  progress->buffered_bytes  = decoder->q_count;
  progress->error           = decoder->error;

  return 0;
}

void mad_granule_reset(struct mad_granule_decoder *decoder)
{
  if (decoder == 0)
    return;

  decoder_reset_state(decoder);
}

/*
 * Linearize the front of the queue: one physical frame plus, when present,
 * the bounded post-frame-header lookahead. The guard region is zeroed for
 * the bit reader.
 */
static
void refill_frame(struct mad_granule_decoder *decoder)
{
  decoder->frame_avail = decoder->q_count < GRANULE_LINEAR_MAX ?
    decoder->q_count : GRANULE_LINEAR_MAX;

  queue_gather(decoder, 0, decoder->frame_buf, decoder->frame_avail);
  memset(decoder->frame_buf + decoder->frame_avail, 0, MAD_BUFFER_GUARD);
}

/*
 * Read the main_data_begin advertised by the frame beginning at offset
 * frame_len in the linearized region, mirroring the full-frame entry's
 * bounded lookahead. Returns 0 when the next header is not fully present.
 */
static
unsigned int peek_main_data_begin(struct mad_granule_decoder *decoder)
{
  struct mad_bitptr peek;
  unsigned long header;

  if (decoder->frame_avail < decoder->frame_len + GRANULE_LOOKAHEAD)
    return 0;

  mad_bit_init(&peek, decoder->frame_buf + decoder->frame_len);
  header = mad_bit_read(&peek, 32);

  if ((header & 0xffe60000L) /* syncword | layer */ != 0xffe20000L)
    return 0;

  if (!(header & 0x00010000L))		/* protection_bit */
    mad_bit_skip(&peek, 16);		/* crc_check */

  return mad_bit_read(&peek, (header & 0x00080000L) /* ID */ ? 9 : 8);
}

/*
 * Assemble this frame's reservoir main_data, following the full-frame
 * entry exactly: back-referenced bytes come from the retained reservoir
 * and the remainder from this frame's slot bytes. The bounded lookahead
 * determines how many trailing slot bytes already belong to the next
 * frame's reservoir, so in-flight data is never overwritten early.
 */
static
enum mad_error assemble_main_data(struct mad_granule_decoder *decoder)
{
  struct mad_layer3_context *context = &decoder->context;
  struct mad_stream *stream = &decoder->stream;
  unsigned int frame_space, frame_used = 0, md_len;
  unsigned int mdb = context->si.main_data_begin;

  decoder->next_md_begin = peek_main_data_begin(decoder);

  frame_space = stream->next_frame - mad_bit_nextbyte(&stream->ptr);

  if (decoder->next_md_begin > mdb + frame_space)
    decoder->next_md_begin = 0;

  md_len = mdb + frame_space - decoder->next_md_begin;
  if (md_len + MAD_BUFFER_GUARD > MAD_BUFFER_MDLEN)
    return MAD_ERROR_LOSTSYNC;

  if (mdb == 0) {
    context->ptr = stream->ptr;
    decoder->md_held = 0;
    frame_used = md_len;
  }
  else {
    if (mdb > decoder->md_held)
      return MAD_ERROR_BADDATAPTR;

    memmove(decoder->main_data,
	    decoder->main_data + decoder->md_held - mdb, mdb);
    decoder->md_held = mdb;
    mad_bit_init(&context->ptr, decoder->main_data);

    if (md_len > mdb) {
      memcpy(decoder->main_data + decoder->md_held,
	     mad_bit_nextbyte(&stream->ptr), md_len - mdb);
      frame_used = md_len - mdb;
      decoder->md_held += frame_used;
    }
  }

  decoder->frame_free   = frame_space - frame_used;
  decoder->frame_mdb    = mdb;
  decoder->frame_md_len = md_len;

  context->bits_left = md_len * CHAR_BIT;
  context->md_len    = md_len;

  return MAD_ERROR_NONE;
}

/*
 * Run once, after the last granule of a physical frame, to preload the
 * reservoir with the slot bytes the next frame will back-reference and
 * then release the frame. This is the same preload the full-frame entry
 * performs; sources are read from the owned ring so the linearized frame
 * can be discarded.
 */
static
void finalize_frame(struct mad_granule_decoder *decoder)
{
  unsigned int frame_free = decoder->frame_free;
  unsigned int next_md_begin = decoder->next_md_begin;
  unsigned int md_len = decoder->frame_md_len;
  unsigned int mdb = decoder->frame_mdb;

  if (frame_free >= next_md_begin) {
    queue_gather(decoder, decoder->frame_len - next_md_begin,
		 decoder->main_data, next_md_begin);
    decoder->md_held = next_md_begin;
  }
  else {
    if (md_len < mdb) {
      unsigned int extra = mdb - md_len;

      if (extra + frame_free > next_md_begin)
	extra = next_md_begin - frame_free;

      if (extra < decoder->md_held) {
	memmove(decoder->main_data,
		decoder->main_data + decoder->md_held - extra, extra);
	decoder->md_held = extra;
      }
    }
    else
      decoder->md_held = 0;

    queue_gather(decoder, decoder->frame_len - frame_free,
		 decoder->main_data + decoder->md_held, frame_free);
    decoder->md_held += frame_free;
  }

  queue_advance(decoder, decoder->frame_len);
  decoder->frame_active = 0;
  decoder->frame_avail = 0;
  ++decoder->physical_frames;
}

/*
 * Prepare a new physical frame: bounded lookahead for the header, then
 * CRC and the complete side information, then the reservoir assembly.
 * Returns MAD_ERROR_NONE with frame_active set when a granule can run;
 * MAD_ERROR_BUFLEN alone means more input is required.
 */
static
enum mad_error prepare_frame(struct mad_granule_decoder *decoder)
{
  struct mad_stream *stream = &decoder->stream;
  struct mad_frame *frame = &decoder->frame;
  struct mad_header *header = &frame->header;
  enum mad_error error;
  unsigned int channels;

  refill_frame(decoder);

  if (decoder->frame_avail < 4)
    return MAD_ERROR_BUFLEN;

  error = header_precheck(decoder->frame_buf);
  if (error != MAD_ERROR_NONE)
    return error;

  mad_stream_buffer(stream, decoder->frame_buf,
		    decoder->frame_avail + MAD_BUFFER_GUARD);
  stream->options = decoder->options;

  if (mad_header_decode(header, stream) == -1)
    return stream->error;		/* BUFLEN or a structural header error */

  if (header->layer != MAD_LAYER_III)
    return MAD_ERROR_BADLAYER;

  channels = MAD_NCHANNELS(header);

  if (decoder->have_format) {
    if (((header->flags & MAD_FLAG_LSF_EXT) != 0) != decoder->lsf ||
	header->samplerate != decoder->samplerate ||
	channels != decoder->channels)
      return MAD_ERROR_LOSTSYNC;
  }
  else {
    decoder->have_format = 1;
    decoder->lsf = (header->flags & MAD_FLAG_LSF_EXT) != 0;
    decoder->samplerate = header->samplerate;
    decoder->channels = channels;
  }

  decoder->frame_len = stream->next_frame - stream->this_frame;
  frame->options = decoder->options;

  /*
   * The reservoir preload needs the next frame's main_data_begin, which
   * sits inside the bounded lookahead. Wait for it unless the stream has
   * already been finished: then a frame ending at the last byte is the
   * final one and legitimately has no next-frame reservoir.
   */
  if (decoder->q_count < decoder->frame_len + GRANULE_LOOKAHEAD &&
      !decoder->finished)
    return MAD_ERROR_BUFLEN;

  error = mad_layer3_sideinfo(stream, frame, &decoder->context);
  if (error != MAD_ERROR_NONE)
    return error;

  error = assemble_main_data(decoder);
  if (error != MAD_ERROR_NONE)
    return error;

  decoder->frame_active = 1;
  return MAD_ERROR_NONE;
}

int mad_granule_next(struct mad_granule_decoder *decoder,
		     struct mad_pcm *pcm)
{
  enum mad_error error;

  if (decoder == 0 || pcm == 0)
    return -1;

  pcm->length = 0;

  if (decoder->error != MAD_ERROR_NONE)
    return MAD_GRANULE_ERROR;

  if (!decoder->frame_active) {
    if (decoder->q_count == 0) {
      if (decoder->finished)
	return MAD_GRANULE_END;
      return MAD_GRANULE_NEED_INPUT;
    }

    error = prepare_frame(decoder);
    if (error == MAD_ERROR_BUFLEN) {
      if (decoder->finished) {
	decoder->error = MAD_ERROR_BUFLEN;
	return MAD_GRANULE_ERROR;
      }
      return MAD_GRANULE_NEED_INPUT;
    }
    if (error != MAD_ERROR_NONE) {
      decoder->error = error;
      return MAD_GRANULE_ERROR;
    }
  }

  /* exactly one granule: scalefactors/Huffman/stereo/IMDCT/overlap */

  error = mad_layer3_granule(&decoder->context, &decoder->frame);
  if (error != MAD_ERROR_NONE) {
    decoder->error = error;
    return MAD_GRANULE_ERROR;
  }

  /* exactly one 18-subband-step synthesis range for this granule */

  {
    unsigned int gr = decoder->context.gr - 1;

    mad_synth_range(&decoder->synth, &decoder->frame, 18 * gr, 18);
  }

  pcm->samplerate = decoder->synth.pcm.samplerate;
  pcm->channels   = decoder->synth.pcm.channels;
  pcm->length     = decoder->synth.pcm.length;
  {
    unsigned int ch;
    for (ch = 0; ch < pcm->channels; ++ch) {
      memcpy(pcm->samples[ch], decoder->synth.pcm.samples[ch],
	     pcm->length * sizeof(pcm->samples[ch][0]));
    }
  }

  ++decoder->granules;
  decoder->sample_frames += pcm->length;

  if (decoder->context.gr >= decoder->context.ngr)
    finalize_frame(decoder);

  return MAD_GRANULE_PCM;
}
