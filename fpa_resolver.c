/*
 * fpa_resolver.c - Presentation-order Frame Packing Arrangement state machine
 *
 * See fpa_resolver.h for the contract and the ordering guarantees.
 *
 * The resolver is event-sourced: every FPA message fed from a complete
 * access unit becomes a staged event anchored to the AU's decoded POC and
 * released on the presentation POC axis.  Presenting a POC applies the
 * events attached to that POC to per-id slots, evaluates period-0
 * expiry, and freezes a per-POC decision cache.
 *
 * This library is free software; you can redistribute it and/or modify
 * it under the terms of the GNU Lesser General Public License as
 * published by the Free Software Foundation; either version 2.1 of the
 * License, or (at your option) any later version.
 */

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "fpa_sei.h"
#include "fpa_resolver.h"

typedef struct
{
    int            seq;
    int            dec_poc;
    int            release_poc;
    uint32_t       arrangement_id;
    fpa_message_t  msg;
    int            consumed;
} fpa_event_t;

typedef struct
{
    uint32_t       id;
    int            used;
    int            active;         /* current message yields a layout      */
    int            cancelled;     /* current state is an explicit cancel   */
    int            one_shot_poc;  /* >= 0 while a repetition_period==0
                                     arrangement is valid only at that POC */
    int            effective_poc;     /* presentation POC of the effective msg */
    int            effective_dec_poc; /* decoded POC of the carrying AU */
    int            effective_seq;
    fpa_message_t  msg;
} id_slot_t;

typedef struct
{
    uint32_t        id;
    fpa_decision_t  decision;
} id_decision_t;

typedef struct
{
    int              poc;
    fpa_decision_t   display;
    id_decision_t*   ids;
    int              nids;
    int              cap_ids;
} poc_cache_t;

struct fpa_resolver
{
    int            has_cvs;
    uint64_t       cvs_id;
    int            have_cursor;
    int            cursor_poc;
    int            next_seq;

    fpa_event_t*   events;
    int            nevent;
    int            cap_event;

    id_slot_t*     slots;
    int            nslot;
    int            cap_slot;

    poc_cache_t*   cache;
    int            ncache;
    int            cap_cache;
};

static void cache_entry_free(poc_cache_t* c)
{
    if (c->ids != NULL)
    {
        free(c->ids);
        c->ids = NULL;
    }
    c->nids = 0;
    c->cap_ids = 0;
}

/* Clear all state belonging to the current coded video sequence. */
static void state_reset(fpa_resolver_t* r)
{
    int i;

    free(r->events);
    r->events = NULL;
    r->nevent = 0;
    r->cap_event = 0;

    free(r->slots);
    r->slots = NULL;
    r->nslot = 0;
    r->cap_slot = 0;

    for (i = 0; i < r->ncache; i++)
    {
        cache_entry_free(&r->cache[i]);
    }
    free(r->cache);
    r->cache = NULL;
    r->ncache = 0;
    r->cap_cache = 0;

    r->has_cvs = 0;
    r->cvs_id = 0;
    r->have_cursor = 0;
    r->cursor_poc = 0;
    r->next_seq = 0;
}

/* Switching to a different CVS clears the previous sequence. */
static int ensure_cvs(fpa_resolver_t* r, uint64_t cvs_id)
{
    if (!r->has_cvs || r->cvs_id != cvs_id)
    {
        state_reset(r);
        r->cvs_id = cvs_id;
        r->has_cvs = 1;
    }
    return FPA_OK;
}

fpa_resolver_t* fpa_resolver_new(void)
{
    fpa_resolver_t* r = (fpa_resolver_t*)calloc(1, sizeof(fpa_resolver_t));
    return r;
}

void fpa_resolver_free(fpa_resolver_t* r)
{
    if (r == NULL) return;
    state_reset(r);
    free(r);
}

void fpa_resolver_reset(fpa_resolver_t* r)
{
    if (r == NULL) return;
    state_reset(r);
}

static id_slot_t* slot_find(fpa_resolver_t* r, uint32_t id)
{
    int i;
    for (i = 0; i < r->nslot; i++)
    {
        if (r->slots[i].used && r->slots[i].id == id)
        {
            return &r->slots[i];
        }
    }
    return NULL;
}

static id_slot_t* slot_get(fpa_resolver_t* r, uint32_t id)
{
    id_slot_t* s = slot_find(r, id);
    id_slot_t* grown;

    if (s != NULL) return s;

    if (r->nslot >= r->cap_slot)
    {
        int newcap = r->cap_slot ? r->cap_slot * 2 : 8;
        grown = (id_slot_t*)realloc(r->slots, (size_t)newcap * sizeof(id_slot_t));
        if (grown == NULL) return NULL;
        r->slots = grown;
        r->cap_slot = newcap;
    }

    s = &r->slots[r->nslot++];
    memset(s, 0, sizeof(*s));
    s->used = 1;
    s->id = id;
    s->one_shot_poc = -1;
    return s;
}

static poc_cache_t* cache_find(fpa_resolver_t* r, int poc)
{
    int i;
    for (i = 0; i < r->ncache; i++)
    {
        if (r->cache[i].poc == poc)
        {
            return &r->cache[i];
        }
    }
    return NULL;
}

static int cache_add(fpa_resolver_t* r, int poc, const fpa_decision_t* display,
                     const id_slot_t* slots, int nslot)
{
    poc_cache_t* c;
    id_decision_t* ids;
    int i, nids = 0;

    if (r->ncache >= r->cap_cache)
    {
        int newcap = r->cap_cache ? r->cap_cache * 2 : 16;
        poc_cache_t* grown = (poc_cache_t*)realloc(r->cache,
                                                   (size_t)newcap * sizeof(poc_cache_t));
        if (grown == NULL) return FPA_ERR_NOMEM;
        r->cache = grown;
        r->cap_cache = newcap;
    }

    c = &r->cache[r->ncache++];
    memset(c, 0, sizeof(*c));
    c->poc = poc;
    c->display = *display;

    ids = (id_decision_t*)calloc((size_t)(nslot > 0 ? nslot : 1), sizeof(id_decision_t));
    if (ids == NULL)
    {
        /* The cache entry is still usable for the composite decision. */
        c->ids = NULL;
        c->nids = 0;
        c->cap_ids = 0;
        return FPA_OK;
    }

    for (i = 0; i < nslot; i++)
    {
        const id_slot_t* s = &slots[i];
        fpa_decision_t* d = &ids[nids].decision;
        ids[nids].id = s->id;

        memset(d, 0, sizeof(*d));
        d->cvs_id = r->cvs_id;
        d->arrangement_id = s->id;

        if (s->active && !s->msg.cancel_flag)
        {
            const fpa_message_t* m = &s->msg;
            d->valid = 1;
            d->cancelled = 0;
            d->layout = fpa_classify_type(m->arrangement_type);
            d->arrangement_type = m->arrangement_type;
            d->content_interpretation_type = m->content_interpretation_type;
            d->left_view_is_frame0 = fpa_left_view_is_frame0(
                m->content_interpretation_type);
            d->grid_present = m->grid_present;
            d->frame0_grid_position_x = m->frame0_grid_position_x;
            d->frame0_grid_position_y = m->frame0_grid_position_y;
            d->frame1_grid_position_x = m->frame1_grid_position_x;
            d->frame1_grid_position_y = m->frame1_grid_position_y;
            d->repetition_period = m->repetition_period;
            d->one_shot = (m->repetition_period == 0);
            d->source_dec_poc = s->effective_dec_poc;
            d->source_pres_poc = s->effective_poc;
        }
        else
        {
            d->valid = 0;
            d->cancelled = s->cancelled;
            d->layout = FPA_LAYOUT_UNKNOWN;
            d->source_dec_poc = s->effective_dec_poc;
            d->source_pres_poc = s->effective_poc;
        }
        nids++;
    }

    c->ids = ids;
    c->nids = nids;
    c->cap_ids = nslot;
    return FPA_OK;
}

static void decision_from_slot(const fpa_resolver_t* r, const id_slot_t* s,
                               int dec_poc_hint, fpa_decision_t* d)
{
    const fpa_message_t* m;

    memset(d, 0, sizeof(*d));
    d->cvs_id = r->cvs_id;
    d->arrangement_id = s->id;

    if (!s->active || s->msg.cancel_flag)
    {
        d->valid = 0;
        d->cancelled = s->cancelled;
        d->layout = FPA_LAYOUT_UNKNOWN;
        d->source_dec_poc = dec_poc_hint;
        d->source_pres_poc = s->effective_poc;
        return;
    }

    m = &s->msg;
    d->valid = 1;
    d->cancelled = 0;
    d->layout = fpa_classify_type(m->arrangement_type);
    d->arrangement_type = m->arrangement_type;
    d->content_interpretation_type = m->content_interpretation_type;
    d->left_view_is_frame0 = fpa_left_view_is_frame0(
        m->content_interpretation_type);
    d->grid_present = m->grid_present;
    d->frame0_grid_position_x = m->frame0_grid_position_x;
    d->frame0_grid_position_y = m->frame0_grid_position_y;
    d->frame1_grid_position_x = m->frame1_grid_position_x;
    d->frame1_grid_position_y = m->frame1_grid_position_y;
    d->repetition_period = m->repetition_period;
    d->one_shot = (m->repetition_period == 0);
    d->source_dec_poc = dec_poc_hint;
    d->source_pres_poc = s->effective_poc;
}

int fpa_resolver_feed_au(fpa_resolver_t* r, uint64_t cvs_id,
                         int dec_poc, int pres_poc,
                         const fpa_message_t* msgs, int nmsgs)
{
    int i;
    int rc = FPA_OK;

    if (r == NULL) return FPA_ERR_ARG;
    if (nmsgs < 0 || (nmsgs > 0 && msgs == NULL)) return FPA_ERR_ARG;

    ensure_cvs(r, cvs_id);

    for (i = 0; i < nmsgs; i++)
    {
        const fpa_message_t* m = &msgs[i];
        fpa_event_t* e;

        /*
         * Only period 0 (current picture) and period 1 (persistent) are
         * implemented, exactly as the task requires; any other value is
         * explicitly unsupported and the message is not staged.
         */
        if (m->repetition_period != 0 && m->repetition_period != 1)
        {
            rc = FPA_ERR_UNSUPPORTED_PERIOD;
            continue;
        }

        if (r->nevent >= r->cap_event)
        {
            int newcap = r->cap_event ? r->cap_event * 2 : 16;
            fpa_event_t* grown = (fpa_event_t*)realloc(r->events,
                                                       (size_t)newcap * sizeof(fpa_event_t));
            if (grown == NULL) return FPA_ERR_NOMEM;
            r->events = grown;
            r->cap_event = newcap;
        }

        e = &r->events[r->nevent++];
        memset(e, 0, sizeof(*e));
        e->seq = r->next_seq++;
        e->dec_poc = dec_poc;
        e->release_poc = pres_poc;
        e->arrangement_id = m->arrangement_id;
        e->msg = *m;
        e->consumed = 0;
    }

    return rc;
}

int fpa_resolver_present(fpa_resolver_t* r, uint64_t cvs_id, int pres_poc,
                         fpa_decision_t* out)
{
    poc_cache_t* cached;
    fpa_decision_t display;
    id_slot_t* winner = NULL;
    int i;
    int rc;

    if (r == NULL || out == NULL) return FPA_ERR_ARG;

    ensure_cvs(r, cvs_id);

    /* Already delivered: the frozen conclusion is authoritative. */
    cached = cache_find(r, pres_poc);
    if (cached != NULL)
    {
        *out = cached->display;
        return FPA_OK;
    }

    if (r->have_cursor && pres_poc < r->cursor_poc)
    {
        return FPA_ERR_OUT_OF_ORDER;
    }

    /*
     * Expire period-0 arrangements whose single picture has passed.
     * The slot is simply deactivated: the message it replaced (e.g. an
     * earlier period-1 arrangement for the same id) is never restored.
     */
    for (i = 0; i < r->nslot; i++)
    {
        id_slot_t* s = &r->slots[i];
        if (s->used && s->active && s->one_shot_poc >= 0 &&
            s->one_shot_poc < pres_poc)
        {
            s->active = 0;
            s->one_shot_poc = -1;
        }
    }

    /*
     * Release the events attached to this presentation POC, in ingestion
     * (SEI/NAL) order.  Events for other POCs stay staged; an event that
     * arrives after its POC was delivered is never applied here (it has
     * release_poc != pres_poc and the cursor only moves forward).
     */
    for (i = 0; i < r->nevent; i++)
    {
        fpa_event_t* e = &r->events[i];
        id_slot_t* s;

        if (e->consumed || e->release_poc != pres_poc) continue;

        e->consumed = 1;
        s = slot_get(r, e->arrangement_id);
        if (s == NULL) return FPA_ERR_NOMEM;

        if (e->msg.cancel_flag)
        {
            s->active = 0;
            s->cancelled = 1;
            s->one_shot_poc = -1;
        }
        else
        {
            s->msg = e->msg;
            s->active = 1;
            s->cancelled = 0;
            s->one_shot_poc = (e->msg.repetition_period == 0) ? pres_poc : -1;
        }
        s->effective_poc = pres_poc;
        s->effective_dec_poc = e->dec_poc;
        s->effective_seq = e->seq;
    }

    /* Composite display decision: most recently effective active id. */
    memset(&display, 0, sizeof(display));
    display.cvs_id = r->cvs_id;
    display.arrangement_id = 0;

    for (i = 0; i < r->nslot; i++)
    {
        id_slot_t* s = &r->slots[i];
        if (!s->used || !s->active) continue;
        if (winner == NULL ||
            s->effective_poc > winner->effective_poc ||
            (s->effective_poc == winner->effective_poc &&
             s->effective_seq > winner->effective_seq))
        {
            winner = s;
        }
    }

    if (winner != NULL)
    {
        decision_from_slot(r, winner, winner->effective_dec_poc, &display);
    }
    else
    {
        display.valid = 0;
        display.layout = FPA_LAYOUT_UNKNOWN;
        display.source_pres_poc = pres_poc;
    }

    rc = cache_add(r, pres_poc, &display, r->slots, r->nslot);
    if (rc != FPA_OK) return rc;

    r->have_cursor = 1;
    r->cursor_poc = pres_poc;

    *out = display;
    return FPA_OK;
}

int fpa_resolver_query_id(fpa_resolver_t* r, uint64_t cvs_id, int pres_poc,
                         uint32_t arrangement_id, fpa_decision_t* out)
{
    poc_cache_t* c;
    int i;

    if (r == NULL || out == NULL) return FPA_ERR_ARG;

    ensure_cvs(r, cvs_id);

    c = cache_find(r, pres_poc);
    if (c == NULL) return FPA_ERR_NOT_DELIVERED;

    memset(out, 0, sizeof(*out));
    out->cvs_id = r->cvs_id;
    out->arrangement_id = arrangement_id;

    for (i = 0; i < c->nids; i++)
    {
        if (c->ids[i].id == arrangement_id)
        {
            *out = c->ids[i].decision;
            return FPA_OK;
        }
    }

    /* Id never seen at that POC: no arrangement applies. */
    out->valid = 0;
    out->layout = FPA_LAYOUT_UNKNOWN;
    return FPA_OK;
}

int fpa_resolver_pending_events(const fpa_resolver_t* r)
{
    int i, n = 0;
    if (r == NULL) return 0;
    for (i = 0; i < r->nevent; i++)
    {
        if (!r->events[i].consumed) n++;
    }
    return n;
}

int fpa_resolver_delivered_pocs(const fpa_resolver_t* r)
{
    if (r == NULL) return 0;
    return r->ncache;
}
