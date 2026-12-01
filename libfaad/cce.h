/*
** CCE (Coupling Channel Element) support for the floating-point AAC-LC
** decoder.
**
** The supported subset is intentionally narrow (see the task specification):
**   - ind_sw_cce_flag == 1
**   - cc_domain == 1
**   - gain_element_sign == 0
**   - gain_element_scale in {0,1,2,3}
**   - at most two CCE elements per access unit, CCE tags in 0..15
**
** Every CCE tag owns its own synthesis history (overlap buffer and previous
** window shape).  A CCE never occupies a public output channel and never
** touches a target channel's filterbank history: after the whole access unit
** has been rebuilt, each coupling PCM is multiplied by its gain and added to
** the resolved target's time_out[] buffers.
**
** This module only keeps state and performs the deferred accumulation; the
** bitstream parsing and spectral reconstruction live in syntax.c / specrec.c.
*/

#ifndef __CCE_H__
#define __CCE_H__

#ifdef __cplusplus
extern "C" {
#endif

#include "common.h"
#include "structs.h"

#define CCE_TAG_NUM          16  /* element_instance_tag is 4 bits */
#define CCE_MAX_PER_AU       2
#define CCE_MAX_AUDIO_ID     16
#define CCE_MAX_CONTRIB      64
#define CCE_FRAME_SAMPLES    1024

/* CCE-specific error codes, appended after the standard err_msg[] table
 * (codes 0..34). */
#define CCE_ERR_UNSUPPORTED   35  /* unsupported CCE form */
#define CCE_ERR_TARGET       36  /* target audio identity not present */
#define CCE_ERR_DUP_AUDIO    37  /* duplicate SCE/CPE identity in AU */
#define CCE_ERR_DUP_CCE_TAG  38  /* duplicate CCE tag in same AU */
#define CCE_ERR_TOO_MANY_CCE 39  /* more than two CCEs in one AU */

/* Persistent synthesis state of one CCE tag. */
struct cce_tag_state
{
    uint8_t seen;
    uint8_t tag;
    uint8_t prev_window_shape;
    real_t overlap[CCE_FRAME_SAMPLES]; /* filterbank overlap history */
    real_t pcm[CCE_FRAME_SAMPLES];     /* current AU CCE PCM */
};

/* An ordinary audio element (SCE/LFE or CPE) registered while parsing the
 * current access unit.  base_channel is the index into time_out[] of the
 * element's first (or only) synthesis channel. */
struct cce_audio_id
{
    uint8_t is_cpe;
    uint8_t tag;
    uint8_t base_channel;
};

/* One gain-weighted coupling contribution collected from a CCE.  mask bits
 * select the target channels: bit0 -> time_out[base], bit1 ->
 * time_out[base+1].  A cc_l/cc_r == 0/0 descriptor produces a single
 * contribution with mask == 0x3 (same gain on both CPE channels). */
struct cce_contrib
{
    uint8_t cce_tag;
    uint8_t target_is_cpe;
    uint8_t target_tag;
    uint8_t mask;
    real_t gain;
};

struct cce_ctx
{
    struct cce_tag_state tags[CCE_TAG_NUM];

    /* per-access-unit bookkeeping */
    uint8_t au_cce_tags[CCE_MAX_PER_AU];
    uint8_t au_cce_count;
    struct cce_audio_id audio[CCE_MAX_AUDIO_ID];
    uint8_t audio_count;
    struct cce_contrib contrib[CCE_MAX_CONTRIB];
    uint8_t contrib_count;
};

struct cce_ctx *cce_ctx_create(void);
void cce_ctx_destroy(struct cce_ctx *c);

/* Clear all persistent CCE tag history and per-AU state.  Used by
 * NeAACDecPostSeekReset() and NeAACDecInit2(). */
void cce_ctx_reset(struct cce_ctx *c);

/* Start of a new access unit: drop the per-AU identity/contribution lists
 * but keep every tag's synthesis history. */
void cce_begin_au(struct cce_ctx *c);

/* Register a CCE tag seen in this AU, enforcing the per-AU CCE limit and
 * rejecting duplicate tags.  Returns 0 or a CCE_ERR_* code. */
uint8_t cce_check_cce_tag(struct cce_ctx *c, uint8_t tag);

/* Get (and lazily mark seen) the persistent state for a CCE tag. */
struct cce_tag_state *cce_tag_state(struct cce_ctx *c, uint8_t tag);

/* Register an ordinary SCE/LFE (is_cpe == 0) or CPE (is_cpe == 1) identity
 * decoded in this AU, rejecting duplicate (type, tag) identities. */
uint8_t cce_register_audio(struct cce_ctx *c, uint8_t is_cpe,
                           uint8_t tag, uint8_t base_channel);

/* Append one coupling contribution for the current AU. */
uint8_t cce_add_contrib(struct cce_ctx *c, const struct cce_contrib *k);

/* Resolve every collected contribution against the AU audio registry and
 * add gain * CCE PCM to the target time_out[] channels.  Called after the
 * whole access unit (ordinary elements and CCEs) has been reconstructed and
 * before output format conversion. */
uint8_t cce_apply_au(NeAACDecStruct *hDecoder);

#ifdef __cplusplus
}
#endif

#endif /* __CCE_H__ */
