/*
 * src/theora_edit.c
 *
 * Public ogg_theora_plan API: plan creation/destruction and the
 * stateless, repeatable write path.
 *
 * Every write builds a fresh libogg encode state, re-reads the selected
 * packets (including the three headers of the first cut's stream) from
 * the original source through their recorded byte intervals, and re-pages
 * them with the ordinary ogg_stream_packetin/pageout/flush path.  Source
 * pages are never copied and no CRC is patched by hand.
 */
#include "theora_edit_internal.h"

/* ------------------------------------------------------------------ */
/* Lifecycle                                                           */
/* ------------------------------------------------------------------ */

void ogg_theora_plan_destroy(ogg_theora_plan *plan)
{
    size_t i;
    if (!plan) return;

    for (i = 0; i < plan->npackets; ++i)
        free(plan->packets[i].chunks);
    free(plan->packets);
    free(plan->streams);
    free(plan->pages);
    free(plan->sel);
    free(plan->buf);
    free(plan->hdr_id);
    free(plan->hdr_comment);
    free(plan->hdr_setup);
    free(plan);
}

int ogg_theora_plan_create(FILE *source,
                           const ogg_theora_cut *cuts,
                           size_t count,
                           ogg_theora_plan **out)
{
    ogg_theora_plan *plan;
    int rc;

    if (!out) return OGG_THEORA_ERR_ARG;
    *out = NULL; /* required: create always leaves *out empty first */

    if (!source || !cuts || count == 0)
        return OGG_THEORA_ERR_ARG;

    plan = calloc(1, sizeof(*plan));
    if (!plan) return OGG_THEORA_ERR_NOMEM;
    plan->magic = TE_PLAN_MAGIC;
    plan->source = source;

    rc = te_plan_build(plan, cuts, count);
    if (rc != OGG_THEORA_OK) {
        ogg_theora_plan_destroy(plan);
        return rc;
    }

    *out = plan;
    return OGG_THEORA_OK;
}

/* ------------------------------------------------------------------ */
/* Write helpers                                                       */
/* ------------------------------------------------------------------ */

/* Write every page currently ready in the libogg stream state.  When
 * use_flush is non-zero the forced flush call is used (header pages);
 * otherwise the normal pageout heuristic is used (frame packets). */
static int te_drain_pages(ogg_stream_state *os, FILE *output, int use_flush)
{
    ogg_page page;

    for (;;) {
        int got = use_flush ? ogg_stream_flush(os, &page)
                            : ogg_stream_pageout(os, &page);
        if (got <= 0) return OGG_THEORA_OK;

        if (fwrite(page.header, 1, (size_t)page.header_len, output) !=
            (size_t)page.header_len)
            return OGG_THEORA_ERR_IO;
        if (fwrite(page.body, 1, (size_t)page.body_len, output) !=
            (size_t)page.body_len)
            return OGG_THEORA_ERR_IO;
        /* Flush per page so a failing output (e.g. an error-injecting
         * stream) is reported immediately rather than at close. */
        if (fflush(output) != 0 || ferror(output))
            return OGG_THEORA_ERR_IO;
    }
}

static int te_emit_packet(ogg_theora_plan *plan, ogg_stream_state *os,
                          FILE *output, uint32_t pkt_index,
                          ogg_int64_t granule, int e_o_s, int forced_flush)
{
    te_packet *tp = &plan->packets[pkt_index];
    ogg_packet op;
    int rc;

    if (te_packet_read(plan, pkt_index, plan->buf) != OGG_THEORA_OK)
        return OGG_THEORA_ERR_IO;

    memset(&op, 0, sizeof(op));
    op.packet = plan->buf;
    op.bytes = (long)tp->bytes;
    op.b_o_s = 0;
    op.e_o_s = e_o_s ? 1 : 0;
    op.granulepos = granule;

    if (ogg_stream_packetin(os, &op) != 0)
        return OGG_THEORA_ERR_NOMEM;

    rc = te_drain_pages(os, output, forced_flush);
    if (rc != OGG_THEORA_OK) return rc;
    return OGG_THEORA_OK;
}

/* ------------------------------------------------------------------ */
/* Write                                                               */
/* ------------------------------------------------------------------ */

int ogg_theora_plan_write(ogg_theora_plan *plan, FILE *output, int serial)
{
    ogg_stream_state os;
    int os_init = 0;
    int rc = OGG_THEORA_OK;
    uint64_t out_n = 0; /* output frame number n (0-based, continuous) */
    uint64_t out_k = 0; /* output frame number of latest keyframe */
    size_t ci;

    if (!plan || plan->magic != TE_PLAN_MAGIC)
        return OGG_THEORA_ERR_ARG;
    if (!output)
        return OGG_THEORA_ERR_ARG;
    /* The plan re-reads from plan->source while writing; aliasing the
     * output with the source FILE would corrupt the seek/read stream. */
    if ((const void *)output == (const void *)plan->source)
        return OGG_THEORA_ERR_ARG;
    if (plan->nsel == 0 || !plan->sel)
        return OGG_THEORA_ERR_ARG;
    /* The scratch buffer must be able to hold any packet we read. */
    if (!plan->buf || plan->buf_cap == 0)
        return OGG_THEORA_ERR_FORMAT;

    if (ogg_stream_init(&os, serial) != 0)
        return OGG_THEORA_ERR_NOMEM;
    os_init = 1;

    /* 1) The three headers of the first cut's stream.  The identification
     *    packet is emitted first; libogg places it alone on the BOS page
     *    with granule 0.  Comment + setup are then force-flushed into the
     *    following header page(s).  All header granules are 0. */
    {
        uint32_t hs = plan->header_stream;
        uint32_t base = plan->streams[hs].pkt_start;

        rc = te_emit_packet(plan, &os, output, base + 0, 0, 0, 0);
        if (rc) goto out;

        rc = te_emit_packet(plan, &os, output, base + 1, 0, 0, 1);
        if (rc) goto out;
        rc = te_emit_packet(plan, &os, output, base + 2, 0, 0, 1);
        if (rc) goto out;
    }

    /* 2) Selected frame packets in cut order.  Granules are rebased onto
     *    the single continuous output clock using the plan shift.  Only
     *    the very last output packet carries EOS. */
    for (ci = 0; ci < plan->nsel; ++ci) {
        te_selection *sel = &plan->sel[ci];
        te_stream *st = &plan->streams[sel->stream];
        uint64_t j;

        for (j = sel->begin; j < sel->end; ++j) {
            uint32_t pkt_index = st->pkt_start + 3u + (uint32_t)j;
            te_packet *fp = &plan->packets[pkt_index];
            uint64_t granule = 0;
            int last_packet;

            if (fp->keyframe) out_k = out_n;
            if (te_granule_calc(out_n, out_k, plan->shift, &granule) != 0) {
                rc = OGG_THEORA_ERR_GRANULE;
                goto out;
            }

            last_packet = (ci == plan->nsel - 1 && j == sel->end - 1);
            rc = te_emit_packet(plan, &os, output, pkt_index,
                                (ogg_int64_t)granule, last_packet, 0);
            if (rc) goto out;

            ++out_n;
        }
    }

    /* 3) Force any remaining buffered page (the EOS page is normally
     *    already flushed by the e_o_s pageout path). */
    rc = te_drain_pages(&os, output, 1);
    if (rc) goto out;
    if (fflush(output) != 0 || ferror(output)) {
        rc = OGG_THEORA_ERR_IO;
        goto out;
    }

out:
    if (os_init) ogg_stream_clear(&os);
    return rc;
}
