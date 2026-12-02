/*
 * pdmp3_damage.h - damage-aware streaming MPEG-1 Layer III session.
 *
 * The session drives the original PDMP3 decode chain (pdmp3.c) while a
 * per-compressed-byte "known" mask marks main-data slots whose bytes may
 * be missing/overwritten. Trusted granules decode normally; granules whose
 * declared span touches an unknown byte have their new spectrum cancelled
 * (zeroed at the spectral boundary) but the unchanged antialias / IMDCT /
 * overlap / QMF chain keeps running, so historical tails keep sounding.
 *
 * Units: all buffer capacities and frame_done counts are in complete
 * channel frames (one frame = one sample instant, i.e. one S16 sample per
 * channel; interleaved L/R for stereo). One physical MPEG-1 frame carries
 * two granules of 576 frames each, so a complete physical frame yields
 * 1152 channel frames.
 *
 * Status values: PDMP3_DAMAGE_OK=0, PDMP3_DAMAGE_END=1,
 * PDMP3_DAMAGE_ERR=-1, PDMP3_DAMAGE_NEED_MORE=-10,
 * PDMP3_DAMAGE_NO_SPACE=7.
 *
 * Public domain, same terms as pdmp3.c.
 */
#ifndef PDMP3_DAMAGE_H
#define PDMP3_DAMAGE_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

enum pdmp3_damage_status {
  PDMP3_DAMAGE_OK         = 0,
  PDMP3_DAMAGE_END        = 1,
  PDMP3_DAMAGE_ERR        = -1,
  PDMP3_DAMAGE_NEED_MORE  = -10,
  PDMP3_DAMAGE_NO_SPACE   = 7
};

/* Bit masks for pdmp3_damage_read() suppressed[] entries:
 * bit 0 (0x1) = left channel / mono new spectrum suppressed,
 * bit 1 (0x2) = right channel new spectrum suppressed.
 * The mask describes the source granule of the output frame; it does NOT
 * mean the PCM sample or the overlap/QMF tail is zero. */
#define PDMP3_DAMAGE_MASK_L 0x1u
#define PDMP3_DAMAGE_MASK_R 0x2u

typedef struct pdmp3_damage_session pdmp3_damage_session;

/* Create a session. Returns NULL on allocation failure. */
pdmp3_damage_session *pdmp3_damage_new(void);

/* Destroy a session (NULL is safe). */
void pdmp3_damage_delete(pdmp3_damage_session *s);

/* Atomically copy bytes and one known flag per byte (known[i]!=0 means
 * trusted). known==NULL means every byte is trusted. Zero bytes succeeds
 * without dereferencing data. Returns PDMP3_DAMAGE_NO_SPACE when the
 * fixed input ring cannot hold the whole chunk (nothing is copied; chunk
 * and retry, possibly after pdmp3_damage_read to drain). Invalid arguments
 * accept nothing. No feed is accepted after pdmp3_damage_finish(). */
int pdmp3_damage_feed(pdmp3_damage_session *s,
                      const unsigned char *data,
                      const unsigned char *known,
                      size_t bytes);

/* Mark the input stream complete. Idempotent; adds no padding frame.
 * After finish, read() drains every complete physical frame and then
 * returns END; a truncated trailing frame is reported as ERR once all
 * completed PCM has been drained. */
int pdmp3_damage_finish(pdmp3_damage_session *s);

/* Query the fixed stream format. Returns NEED_MORE before a complete
 * first header has been seen; OK afterwards. Does not advance decoding.
 * channels is 1 (mono) or 2 (stereo); rate is one of 32000/44100/48000. */
int pdmp3_damage_getformat(const pdmp3_damage_session *s,
                            long *rate, unsigned *channels);

/* Read interleaved native signed-16 PCM. frame_capacity is the number of
 * complete channel frames pcm can hold (pcm needs
 * frame_capacity*channels*sizeof(int16_t) bytes; suppressed needs
 * frame_capacity bytes). *frames_done receives the number of frames
 * written. Marks and PCM stay aligned even when a granule is split at any
 * sample. Zero capacity returns OK with *frames_done=0 and advances
 * nothing. A nonzero capacity requires both output pointers. */
int pdmp3_damage_read(pdmp3_damage_session *s,
                      int16_t *pcm, uint8_t *suppressed,
                      size_t frame_capacity, size_t *frames_done);

#ifdef __cplusplus
}
#endif

#endif /* PDMP3_DAMAGE_H */
