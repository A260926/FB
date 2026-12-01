/*
** CCE (Coupling Channel Element) state and deferred PCM accumulation.
**
** Copyright (C) 2026 task environment
**
** This program is free software; you can redistribute it and/or modify
** it under the terms of the GNU General Public License as published by
** the Free Software Foundation; either version 2 of the License, or
** (at your option) any later version.
*/

#include "common.h"
#include "structs.h"

#include <stdlib.h>
#include <string.h>

#include "cce.h"

struct cce_ctx *cce_ctx_create(void)
{
    struct cce_ctx *c = (struct cce_ctx *)faad_malloc(sizeof(struct cce_ctx));
    if (c != NULL)
        memset(c, 0, sizeof(struct cce_ctx));
    return c;
}

void cce_ctx_destroy(struct cce_ctx *c)
{
    if (c != NULL)
        faad_free(c);
}

void cce_ctx_reset(struct cce_ctx *c)
{
    if (c != NULL)
        memset(c, 0, sizeof(struct cce_ctx));
}

void cce_begin_au(struct cce_ctx *c)
{
    if (c == NULL)
        return;
    c->au_cce_count = 0;
    c->audio_count = 0;
    c->contrib_count = 0;
    /* au_cce_tags[] is gated by au_cce_count. */
}

uint8_t cce_check_cce_tag(struct cce_ctx *c, uint8_t tag)
{
    uint8_t i;

    if (c == NULL)
        return 32;
    if (tag >= CCE_TAG_NUM)
        return CCE_ERR_UNSUPPORTED;

    if (c->au_cce_count >= CCE_MAX_PER_AU)
        return CCE_ERR_TOO_MANY_CCE;

    for (i = 0; i < c->au_cce_count; i++)
    {
        if (c->au_cce_tags[i] == tag)
            return CCE_ERR_DUP_CCE_TAG;
    }

    c->au_cce_tags[c->au_cce_count++] = tag;
    return 0;
}

struct cce_tag_state *cce_tag_state(struct cce_ctx *c, uint8_t tag)
{
    if (c == NULL || tag >= CCE_TAG_NUM)
        return NULL;
    c->tags[tag].seen = 1;
    c->tags[tag].tag = tag;
    return &c->tags[tag];
}

uint8_t cce_register_audio(struct cce_ctx *c, uint8_t is_cpe,
                           uint8_t tag, uint8_t base_channel)
{
    uint8_t i;

    if (c == NULL)
        return 32;

    for (i = 0; i < c->audio_count; i++)
    {
        if (c->audio[i].is_cpe == is_cpe && c->audio[i].tag == tag)
            return CCE_ERR_DUP_AUDIO;
    }

    if (c->audio_count >= CCE_MAX_AUDIO_ID)
        return 13;

    c->audio[c->audio_count].is_cpe = is_cpe;
    c->audio[c->audio_count].tag = tag;
    c->audio[c->audio_count].base_channel = base_channel;
    c->audio_count++;
    return 0;
}

uint8_t cce_add_contrib(struct cce_ctx *c, const struct cce_contrib *k)
{
    if (c == NULL || k == NULL)
        return 32;
    if (c->contrib_count >= CCE_MAX_CONTRIB)
        return 13;
    c->contrib[c->contrib_count++] = *k;
    return 0;
}

static uint8_t cce_add_to_channel(NeAACDecStruct *hDecoder, uint8_t channel,
                                 const struct cce_contrib *k,
                                 const struct cce_tag_state *st,
                                 uint16_t n)
{
    real_t *dst;
    uint16_t i;

    if (channel >= MAX_CHANNELS || hDecoder->time_out[channel] == NULL)
        return 15;

    dst = hDecoder->time_out[channel];
    for (i = 0; i < n; i++)
        dst[i] += k->gain * st->pcm[i];

    return 0;
}

uint8_t cce_apply_au(NeAACDecStruct *hDecoder)
{
    struct cce_ctx *c;
    uint16_t n;
    uint8_t ci;

    if (hDecoder == NULL || hDecoder->cce == NULL)
        return 0;

    c = hDecoder->cce;
    n = (hDecoder->frameLength > 0 ? hDecoder->frameLength : CCE_FRAME_SAMPLES);
    if (n > CCE_FRAME_SAMPLES)
        n = CCE_FRAME_SAMPLES;

    for (ci = 0; ci < c->contrib_count; ci++)
    {
        const struct cce_contrib *k = &c->contrib[ci];
        const struct cce_audio_id *a = NULL;
        const struct cce_tag_state *st;
        uint8_t ai;
        uint8_t err;

        for (ai = 0; ai < c->audio_count; ai++)
        {
            if (c->audio[ai].is_cpe == k->target_is_cpe &&
                c->audio[ai].tag == k->target_tag)
            {
                a = &c->audio[ai];
                break;
            }
        }

        /* The target identity was never declared/decoded in this AU. */
        if (a == NULL)
            return CCE_ERR_TARGET;

        if (k->cce_tag >= CCE_TAG_NUM)
            return CCE_ERR_UNSUPPORTED;
        st = &c->tags[k->cce_tag];

        if (k->mask & 0x1)
        {
            err = cce_add_to_channel(hDecoder, a->base_channel, k, st, n);
            if (err)
                return err;
        }
        if (k->mask & 0x2)
        {
            err = cce_add_to_channel(hDecoder, (uint8_t)(a->base_channel + 1),
                                     k, st, n);
            if (err)
                return err;
        }
    }

    return 0;
}
