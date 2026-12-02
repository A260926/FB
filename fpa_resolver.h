/*
 * fpa_resolver.h - Presentation-order Frame Packing Arrangement state machine
 *
 * Why this module exists
 * -----------------------
 * A stereoscopic source can switch packing layout (e.g. side-by-side
 * type 3 -> top-bottom type 4) mid-sequence.  With B-frame reordering
 * the NAL/decode order of access units differs from the decoder output
 * (presentation) order.  Updating the display configuration while
 * walking NALs therefore flips the layout at the wrong moment: the first
 * one or two pictures just after a cut can still be presented with the
 * previous arrangement.
 *
 * This resolver keeps the FPA state machine on the *presentation* POC
 * axis.  The caller:
 *
 *   1. assembles complete access units in decode/NAL order and calls
 *      fpa_resolver_feed_au(), supplying the coded-video-sequence id,
 *      the decoded picture POC (the picture the carried SEI belongs to)
 *      and the picture's presentation POC, plus the typed FPA messages
 *      parsed from that AU's SEI NAL(s);
 *   2. drives the display side by calling fpa_resolver_present() with
 *      presentation POCs in strictly increasing order; the FPA state of
 *      an arrangement id changes only when the picture carrying the
 *      message is presented;
 *   3. queries the per-id conclusion with fpa_resolver_query_id() (or
 *      uses the display decision returned by fpa_resolver_present()).
 *
 * Semantics implemented per ITU-T H.264 (08/2024) D.1.26:
 *
 *   - repetition_period == 0: the arrangement applies only to the
 *     current picture (the one whose AU carries the message);
 *   - repetition_period == 1: the arrangement persists to later
 *     pictures until a later message with the same arrangement id
 *     replaces or cancels it;
 *   - any other repetition_period is explicitly rejected
 *     (FPA_ERR_UNSUPPORTED_PERIOD) and never staged;
 *   - state is kept per arrangement id: cancelling id A never touches
 *     id B; a later message for the same id replaces the previous state
 *     (a consumed period-0 message never restores an earlier persistent
 *     message);
 *   - switching to a new cvs_id clears the previous sequence entirely;
 *   - every delivered POC conclusion is frozen: late feeds and repeated
 *     queries cannot rewrite it.
 *
 * The model covers progressive complete frames identified by a unique
 * in-sequence POC; independent field pictures are not handled.
 *
 * This library is free software; you can redistribute it and/or modify
 * it under the terms of the GNU Lesser General Public License as
 * published by the Free Software Foundation; either version 2.1 of the
 * License, or (at your option) any later version.
 */

#ifndef _FPA_RESOLVER_H
#define _FPA_RESOLVER_H

#include <stdint.h>
#include <stddef.h>

#include "fpa_sei.h"

#ifdef __cplusplus
extern "C" {
#endif

/*
 * The layout conclusion for one picture / one arrangement id.
 * valid == 0 means no arrangement currently applies (never seen,
 * cancelled, or a period-0 message that has expired without a
 * replacement).
 */
typedef struct
{
    int      valid;                 /* an arrangement is in effect        */
    int      cancelled;            /* the last event for this id was a
                                       cancellation                       */
    uint64_t cvs_id;                /* coded video sequence this belongs to */
    uint32_t arrangement_id;       /* which arrangement id produced it    */

    fpa_layout_class_t layout;     /* FPA_LAYOUT_SBS / _TAB / _OTHER ...  */
    uint8_t  arrangement_type;     /* raw frame_packing_arrangement_type  */
    uint8_t  content_interpretation_type;
    int      left_view_is_frame0;  /* 1 frame0=left, 0 frame0=right,
                                      -1 unspecified                      */

    int      grid_present;
    uint8_t  frame0_grid_position_x;
    uint8_t  frame0_grid_position_y;
    uint8_t  frame1_grid_position_x;
    uint8_t  frame1_grid_position_y;

    uint32_t repetition_period;    /* period of the effective message      */
    int      one_shot;             /* 1 when repetition_period == 0        */
    int      source_dec_poc;       /* decoded POC of the carrying AU       */
    int      source_pres_poc;      /* presentation POC at which it took
                                      effect                              */
} fpa_decision_t;

typedef struct fpa_resolver fpa_resolver_t;

fpa_resolver_t* fpa_resolver_new(void);
void            fpa_resolver_free(fpa_resolver_t* r);

/* Drop all staged events, per-id state and delivered conclusions. */
void            fpa_resolver_reset(fpa_resolver_t* r);

/*
 * Feed one complete access unit (decode/NAL order).
 *
 * cvs_id   : caller-chosen identity of the coded video sequence (e.g.
 *            the active SPS id or a sequence counter).  A call carrying
 *            a different cvs_id switches sequence and clears the state
 *            of the previous sequence.
 * dec_poc  : POC of the decoded picture contained in this AU.
 * pres_poc : POC at which the decoder outputs this picture; for
 *            progressive frame pictures dec_poc == pres_poc.  The event
 *            is released on the presentation axis at pres_poc.
 * msgs/n   : typed FPA messages extracted from the AU.  May be
 *            NULL/0 for an AU without FPA SEI.
 *
 * Returns FPA_OK when all messages were staged.  If one or more messages
 * carry an unsupported repetition_period (not 0/1), those messages are
 * skipped and FPA_ERR_UNSUPPORTED_PERIOD is returned; the valid messages
 * in the same AU are still staged.
 */
int fpa_resolver_feed_au(fpa_resolver_t* r, uint64_t cvs_id,
                         int dec_poc, int pres_poc,
                         const fpa_message_t* msgs, int nmsgs);

/*
 * Present picture pres_poc (display side, increasing POC order).
 * Advances the state machine to that POC, activates the FPA events
 * attached to it, and returns the display-facing decision: the
 * arrangement of the most recently effective arrangement id that is
 * currently active (cancelled ids are excluded; an active id from an
 * earlier POC keeps persisting).  The conclusion is frozen afterwards.
 *
 * Repeated calls for an already delivered POC return the cached
 * conclusion without touching state.
 */
int fpa_resolver_present(fpa_resolver_t* r, uint64_t cvs_id, int pres_poc,
                         fpa_decision_t* out);

/*
 * Return the frozen per-arrangement-id conclusion for a delivered POC.
 * If that POC has not been presented yet, returns FPA_ERR_NOT_DELIVERED.
 * If the id is known but inactive at that POC, returns FPA_OK with
 * out->valid == 0.
 */
int fpa_resolver_query_id(fpa_resolver_t* r, uint64_t cvs_id, int pres_poc,
                         uint32_t arrangement_id, fpa_decision_t* out);

/* Diagnostics: number of fed events not yet released by presentation. */
int fpa_resolver_pending_events(const fpa_resolver_t* r);

/* Diagnostics: number of frozen POC conclusions. */
int fpa_resolver_delivered_pocs(const fpa_resolver_t* r);

#ifdef __cplusplus
}
#endif

#endif /* _FPA_RESOLVER_H */
