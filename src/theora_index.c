/*
 * src/theora_index.c
 *
 * Strict, self-contained scanner/indexer for Ogg/Theora shot-list editing.
 *
 * The source file is walked as an exact sequence of Ogg pages (no
 * synchroniser skips bytes): every byte must belong to a valid page, every
 * page CRC is verified, page numbers are continuous inside each logical
 * stream and logical streams are only allowed to appear one after another
 * (never interleaved).  Lacing is reassembled into packets while recording
 * the exact source byte intervals of every packet run.  All Theora
 * identification parameters and source granule anchors are checked against
 * the rebased granule formula used by the edit pipeline.
 *
 * Only the standard C library and the bundled libogg types are used here;
 * the output re-paging lives in src/theora_edit.c.
 */
#include "theora_edit_internal.h"

/* ------------------------------------------------------------------ */
/* Ogg CRC (polynomial 0x04c11db7, init/final xor 0)                  */
/* ------------------------------------------------------------------ */

static uint32_t te_crc_table[256];
static int te_crc_table_ready = 0;

static void te_crc_init(void)
{
    int i, j;
    for (i = 0; i < 256; ++i) {
        uint32_t c = (uint32_t)i << 24;
        for (j = 0; j < 8; ++j)
            c = (c & 0x80000000U) ? (c << 1) ^ 0x04c11db7U : (c << 1);
        te_crc_table[i] = c;
    }
    te_crc_table_ready = 1;
}

static uint32_t te_crc(const unsigned char *p, size_t n)
{
    uint32_t crc = 0;
    if (!te_crc_table_ready) te_crc_init();
    while (n--)
        crc = (crc << 8) ^ te_crc_table[((crc >> 24) & 0xffU) ^ *p++];
    return crc;
}

static uint32_t te_le32(const unsigned char *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static uint64_t te_le64(const unsigned char *p)
{
    uint64_t v = 0;
    int i;
    for (i = 7; i >= 0; --i) v = (v << 8) | p[i];
    return v;
}

static uint32_t te_be32(const unsigned char *p)
{
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) |
           ((uint32_t)p[2] << 8) | (uint32_t)p[3];
}

/* ------------------------------------------------------------------ */
/* Small dynamic array helpers                                         */
/* ------------------------------------------------------------------ */

static void *te_grow(void **arr, size_t *cap, size_t need, size_t elem)
{
    if (need <= *cap) return *arr;
    {
        size_t nc = *cap ? *cap * 2 : 64;
        void *np;
        while (nc < need) nc *= 2;
        np = realloc(*arr, nc * elem);
        if (!np) return NULL;
        *arr = np;
        *cap = nc;
    }
    return *arr;
}

static int te_buf_ensure(unsigned char **buf, size_t *cap, size_t need)
{
    unsigned char *nb;
    if (need <= *cap) return 0;
    {
        size_t nc = *cap ? *cap : 4096;
        while (nc < need) {
            if (nc > SIZE_MAX / 2) return -1;
            nc *= 2;
        }
        nb = realloc(*buf, nc);
        if (!nb) return -1;
        *buf = nb;
        *cap = nc;
    }
    return 0;
}

int te_packet_read(const ogg_theora_plan *plan, uint32_t idx,
                   unsigned char *dst)
{
    const te_packet *p;
    uint32_t i;
    size_t done = 0;

    if (!plan || idx >= plan->npackets || !dst) return OGG_THEORA_ERR_ARG;
    p = &plan->packets[idx];
    if (p->bytes == 0) return 0;
    for (i = 0; i < p->nchunks; ++i) {
        const te_chunk *c = &p->chunks[i];
        if (fseek(plan->source, (long)c->off, SEEK_SET) != 0)
            return OGG_THEORA_ERR_IO;
        if (c->len) {
            if (fread(dst + done, 1, c->len, plan->source) != c->len)
                return OGG_THEORA_ERR_IO;
        }
        done += c->len;
    }
    if (done != p->bytes) return OGG_THEORA_ERR_FORMAT;
    return OGG_THEORA_OK;
}

/* ------------------------------------------------------------------ */
/* Identification header parsing / validation                          */
/* ------------------------------------------------------------------ */

/*
 * The 3.2.1 identification header used by this task's material is a
 * 42-byte packet.  Its fixed fields are big-endian bit-packed: the frame
 * rate numerator/denominator are big-endian u32 at byte offsets 22 and
 * 26, and the 5-bit keyframe granule shift is the big-endian field
 * straddling bytes 40..41, i.e. exactly the extraction used by the fixed
 * consumer checks:
 *     shift = ((id[40] & 3) << 3) | (id[41] >> 5)
 */
static int te_parse_id(te_stream *st, const unsigned char *id, size_t len)
{
    if (len < 42) return OGG_THEORA_ERR_FORMAT;
    if (id[0] != 0x80) return OGG_THEORA_ERR_FORMAT;
    if (memcmp(id + 1, "theora", 6) != 0) return OGG_THEORA_ERR_FORMAT;
    if (id[7] != 3 || id[8] != 2 || id[9] != 1)
        return OGG_THEORA_ERR_VERSION;

    st->fps_num = te_be32(id + 22);
    st->fps_den = te_be32(id + 26);
    if (st->fps_num == 0 || st->fps_den == 0)
        return OGG_THEORA_ERR_FORMAT; /* zero / undefined frame rate */

    st->shift = (uint8_t)(((id[40] & 0x03U) << 3) | (id[41] >> 5));
    /* shift is a 5-bit field, so it is always 0..31; the semantic
     * GOP-fit check happens while validating the frame sequence. */
    return OGG_THEORA_OK;
}

/* ------------------------------------------------------------------ */
/* Stream-level granule / keyframe validation                          */
/* ------------------------------------------------------------------ */

static int te_validate_stream(ogg_theora_plan *plan, te_stream *st)
{
    unsigned char *buf = plan->buf;
    int rc;
    uint64_t k = 0;            /* frame index of latest keyframe */
    int have_key = 0;
    uint32_t frame_cursor;    /* global packet index cursor */
    size_t pi;

    /* The three header packets must carry the expected Theora types and
     * magic. */
    rc = te_packet_read(plan, st->pkt_start + 0, buf);
    if (rc) return rc;
    rc = te_parse_id(st, buf, plan->packets[st->pkt_start + 0].bytes);
    if (rc) return rc;

    rc = te_packet_read(plan, st->pkt_start + 1, buf);
    if (rc) return rc;
    {
        const te_packet *cp = &plan->packets[st->pkt_start + 1];
        if (cp->bytes < 7 || buf[0] != 0x81 || memcmp(buf + 1, "theora", 6))
            return OGG_THEORA_ERR_FORMAT;
    }

    rc = te_packet_read(plan, st->pkt_start + 2, buf);
    if (rc) return rc;
    {
        const te_packet *sp = &plan->packets[st->pkt_start + 2];
        if (sp->bytes < 7 || buf[0] != 0x82 || memcmp(buf + 1, "theora", 6))
            return OGG_THEORA_ERR_FORMAT;
    }

    if (st->frame_count == 0)
        return OGG_THEORA_ERR_FORMAT; /* a Theora stream needs frames */

    /* The first video frame of a legal Theora stream is a keyframe. */
    {
        const te_packet *f0 = &plan->packets[st->pkt_start + 3];
        if (!f0->keyframe) return OGG_THEORA_ERR_NOKEY;
    }

    frame_cursor = st->pkt_start + 3;

    for (pi = st->first_page; pi <= st->last_page; ++pi) {
        te_page *pg = &plan->pages[pi];

        if (pg->last_done < 0) {
            /* Page completed no packet: a continuation-only (or empty)
             * page may not carry an anchor; -1 is the only legal value. */
            if (pg->granule != -1) return OGG_THEORA_ERR_GRANULE;
            continue;
        }

        {
            te_packet *done = &plan->packets[pg->last_done];

            if (done->kind != TE_PKT_FRAME) {
                /* A page whose completed packets are all headers has its
                 * granule treated as 0; there is no frame anchor to check. */
                continue;
            }

            /* Advance the frame keyframe state up to the last frame
             * completed on this page. */
            while (frame_cursor <= (uint32_t)pg->last_done) {
                te_packet *fp = &plan->packets[frame_cursor];
                uint64_t fn = (uint64_t)fp->ordinal - 3u;
                uint64_t gap;
                if (fp->keyframe) {
                    k = fn;
                    have_key = 1;
                }
                if (!have_key) return OGG_THEORA_ERR_NOKEY;
                gap = fn - k;
                /* The inter-key offset must fit the shift bits; otherwise
                 * the granule split cannot identify the keyframe. */
                if (gap >= (1ULL << st->shift))
                    return OGG_THEORA_ERR_GRANULE; /* illegal shift/GOP */
                ++frame_cursor;
            }
            {
                uint64_t n = (uint64_t)done->ordinal - 3u;

                if (pg->granule < 0) {
                    if (pg->granule != -1)
                        return OGG_THEORA_ERR_GRANULE; /* reserved negative anchor */
                    /* -1: no anchor on this page; nothing to verify. */
                    continue;
                }

                {
                    uint64_t expected = 0;
                    uint64_t got = (uint64_t)pg->granule;
                    if (te_granule_calc(n, k, st->shift, &expected) != 0)
                        return OGG_THEORA_ERR_GRANULE; /* overflow */
                    if (got != expected)
                        return OGG_THEORA_ERR_GRANULE; /* wrong anchor / key identity */
                }
            }
        }
    }

    /* Every frame must have been consumed by the cursor walk. */
    if (frame_cursor != st->pkt_start + 3 + st->frame_count)
        return OGG_THEORA_ERR_FORMAT;

    return OGG_THEORA_OK;
}

/* ------------------------------------------------------------------ */
/* Main build: strict page walk + index                                */
/* ------------------------------------------------------------------ */

int te_plan_build(ogg_theora_plan *plan,
                  const ogg_theora_cut *cuts,
                  size_t count)
{
    FILE *f = plan->source;
    long fsize_l;
    uint64_t size, pos = 0;
    unsigned char hdr[27];
    unsigned char segtab[255];
    unsigned char *pagebuf = NULL;
    size_t pagecap = 0;
    /* Packet reassembly accumulator uses plan->buf (one max packet buffer). */
    size_t acc_len = 0;
    te_chunk *acc_chunks = NULL;
    size_t acc_n = 0, acc_capc = 0;
    int cur_stream = -1;
    int rc = OGG_THEORA_OK;

    if (!plan || !f || !cuts || count == 0) return OGG_THEORA_ERR_ARG;

    if (!te_crc_table_ready) te_crc_init();

    if (fseek(f, 0, SEEK_END) != 0) return OGG_THEORA_ERR_IO;
    fsize_l = ftell(f);
    if (fsize_l < 0) return OGG_THEORA_ERR_IO;
    size = (uint64_t)fsize_l;
    if (fseek(f, 0, SEEK_SET) != 0) return OGG_THEORA_ERR_IO;

    while (pos < size) {
        uint32_t nseg, hlen, bodylen = 0, total;
        uint32_t serial, pageno, crc_stored, crc_calc;
        int64_t gp;
        unsigned flags;
        size_t pgi;
        te_page *pg;
        size_t body_off = 0;
        uint32_t si;

        if (size - pos < 27) { rc = OGG_THEORA_ERR_FORMAT; goto done; }
        if (fseek(f, (long)pos, SEEK_SET) != 0) { rc = OGG_THEORA_ERR_IO; goto done; }
        if (fread(hdr, 1, 27, f) != 27) { rc = OGG_THEORA_ERR_IO; goto done; }

        if (memcmp(hdr, "OggS", 4) != 0) {
            /* Bytes that a loose synchroniser would skip are a hard error. */
            rc = OGG_THEORA_ERR_FORMAT; goto done;
        }
        if (hdr[4] != 0) { rc = OGG_THEORA_ERR_FORMAT; goto done; } /* Ogg version */
        flags = hdr[5];
        if (flags & ~0x07u) { rc = OGG_THEORA_ERR_FORMAT; goto done; } /* reserved flags */
        nseg = hdr[26];
        hlen = 27u + nseg;
        if (nseg) {
            if (fread(segtab, 1, nseg, f) != nseg) { rc = OGG_THEORA_ERR_IO; goto done; }
        }
        for (si = 0; si < nseg; ++si) bodylen += segtab[si];
        total = hlen + bodylen;
        if (pos + (uint64_t)total > size) { rc = OGG_THEORA_ERR_FORMAT; goto done; } /* truncation */

        if (te_buf_ensure(&pagebuf, &pagecap, total) != 0) { rc = OGG_THEORA_ERR_NOMEM; goto done; }
        memcpy(pagebuf, hdr, 27);
        if (nseg) memcpy(pagebuf + 27, segtab, nseg);
        if (bodylen) {
            if (fread(pagebuf + hlen, 1, bodylen, f) != bodylen) {
                rc = OGG_THEORA_ERR_IO; goto done;
            }
        }

        serial = te_le32(hdr + 14);
        pageno = te_le32(hdr + 18);
        crc_stored = te_le32(hdr + 22);
        gp = (int64_t)te_le64(hdr + 6);

        /* Verify CRC over the whole page with the CRC field zeroed. */
        pagebuf[22] = pagebuf[23] = pagebuf[24] = pagebuf[25] = 0;
        crc_calc = te_crc(pagebuf, total);
        if (crc_calc != crc_stored) { rc = OGG_THEORA_ERR_CRC; goto done; }

        /* Record the page. */
        if (!te_grow((void **)&plan->pages, &plan->cap_pages,
                     plan->npages + 1, sizeof(te_page))) {
            rc = OGG_THEORA_ERR_NOMEM; goto done;
        }
        pgi = plan->npages++;
        pg = &plan->pages[pgi];
        memset(pg, 0, sizeof(*pg));
        pg->off = pos;
        pg->header_len = hlen;
        pg->body_len = bodylen;
        pg->pageno = pageno;
        pg->serial = serial;
        pg->granule = gp;
        pg->flags = (uint8_t)flags;
        pg->nseg = (uint8_t)nseg;
        pg->last_done = -1;
        pg->header_only = 1;

        /* Route the page to a logical stream and enforce ordering. */
        if (flags & 0x02u) { /* BOS: start of a new concatenated stream */
            te_stream *st;
            if (cur_stream >= 0 && !plan->streams[cur_stream].eos_seen) {
                rc = OGG_THEORA_ERR_FORMAT; goto done; /* interleaved/open stream */
            }
            if (acc_n != 0) { rc = OGG_THEORA_ERR_FORMAT; goto done; } /* truncated packet */
            if (pageno != 0) { rc = OGG_THEORA_ERR_HOLE; goto done; }
            if (!te_grow((void **)&plan->streams, &plan->cap_streams,
                         plan->nstreams + 1, sizeof(te_stream))) {
                rc = OGG_THEORA_ERR_NOMEM; goto done;
            }
            st = &plan->streams[plan->nstreams++];
            memset(st, 0, sizeof(*st));
            st->serial = serial;
            st->pkt_start = (uint32_t)plan->npackets;
            st->first_page = (uint32_t)pgi;
            st->next_pageno = 1;
            cur_stream = (int)(plan->nstreams - 1);
        } else {
            int found = -1;
            size_t s;
            for (s = 0; s < plan->nstreams; ++s) {
                if (plan->streams[s].serial == serial) { found = (int)s; break; }
            }
            if (found < 0) { rc = OGG_THEORA_ERR_FORMAT; goto done; } /* orphan page */
            if (found != cur_stream) { rc = OGG_THEORA_ERR_FORMAT; goto done; } /* interleaving */
            if (plan->streams[found].eos_seen) { rc = OGG_THEORA_ERR_FORMAT; goto done; } /* page after EOS */
            if (pageno != plan->streams[found].next_pageno) {
                rc = OGG_THEORA_ERR_HOLE; goto done; /* missing/reordered page */
            }
            plan->streams[found].next_pageno = pageno + 1u;
        }

        /* Continuation-flag / reassembly-state consistency. */
        if (flags & 0x01u) {
            if (acc_n == 0) { rc = OGG_THEORA_ERR_FORMAT; goto done; } /* orphan continuation */
        } else {
            if (acc_n != 0) { rc = OGG_THEORA_ERR_FORMAT; goto done; } /* missing CONT */
        }

        /* Walk the segment table, reassembling packets and recording runs. */
        for (si = 0; si < nseg; ++si) {
            uint32_t lv = segtab[si];
            uint64_t seg_off = pos + hlen + body_off;
            body_off += lv;

            if (lv) {
                if (te_buf_ensure(&plan->buf, &plan->buf_cap, acc_len + lv) != 0) {
                    rc = OGG_THEORA_ERR_NOMEM; goto done;
                }
                memcpy(plan->buf + acc_len, pagebuf + hlen + (body_off - lv), lv);
                acc_len += lv;
            }

            /* Merge this segment's interval into the current packet runs. */
            if (lv) {
                te_chunk *lastc;
                if (acc_n > 0) {
                    lastc = &acc_chunks[acc_n - 1];
                    if (lastc->off + lastc->len == seg_off &&
                        (uint64_t)lastc->len + lv <= UINT32_MAX) {
                        lastc->len += lv;
                    } else {
                        if (!te_grow((void **)&acc_chunks, &acc_capc,
                                     acc_n + 1, sizeof(te_chunk))) {
                            rc = OGG_THEORA_ERR_NOMEM; goto done;
                        }
                        acc_chunks[acc_n].off = seg_off;
                        acc_chunks[acc_n].len = lv;
                        ++acc_n;
                    }
                } else {
                    if (!te_grow((void **)&acc_chunks, &acc_capc,
                                 1, sizeof(te_chunk))) {
                        rc = OGG_THEORA_ERR_NOMEM; goto done;
                    }
                    acc_chunks[0].off = seg_off;
                    acc_chunks[0].len = lv;
                    acc_n = 1;
                }
            }

            if (lv < 255) {
                /* Packet completes here. */
                te_stream *st = &plan->streams[cur_stream];
                te_packet *tp;
                uint32_t ordinal = st->npackets;
                int kind;
                int keyframe = -1;

                if (!te_grow((void **)&plan->packets, &plan->cap_packets,
                             plan->npackets + 1, sizeof(te_packet))) {
                    rc = OGG_THEORA_ERR_NOMEM; goto done;
                }
                tp = &plan->packets[plan->npackets++];
                memset(tp, 0, sizeof(*tp));
                tp->stream = (uint32_t)cur_stream;
                tp->ordinal = ordinal;
                tp->bytes = acc_len;
                tp->chunks = acc_chunks;   /* transfer ownership */
                tp->nchunks = (uint32_t)acc_n;
                acc_chunks = NULL;
                acc_n = 0;
                acc_capc = 0;
                acc_len = 0;

                if (ordinal <= 2) {
                    kind = (int)ordinal; /* ID / COMMENT / SETUP */
                } else {
                    kind = TE_PKT_FRAME;
                    if (tp->bytes == 0) {
                        /* Zero-byte duplicate frame: legal, non-key. */
                        keyframe = 0;
                    } else {
                        unsigned char b0 = plan->buf[0];
                        if (b0 & 0x80u) {
                            rc = OGG_THEORA_ERR_FORMAT; goto done; /* extra header */
                        }
                        keyframe = (b0 & 0x40u) ? 0 : 1;
                    }
                    st->frame_count++;
                }
                tp->kind = (uint32_t)kind;
                tp->keyframe = keyframe;

                st->npackets++;
                pg->last_done = (int)(plan->npackets - 1);
                if (kind == TE_PKT_FRAME) pg->header_only = 0;
            }
        }

        {
            te_stream *st = &plan->streams[cur_stream];
            st->last_page = (uint32_t)pgi;
            if (flags & 0x04u) { /* EOS */
                if (acc_n != 0) { rc = OGG_THEORA_ERR_FORMAT; goto done; } /* packet runs past EOS */
                st->eos_seen = 1;
            }
        }

        pos += (uint64_t)total;
    }

    if (plan->nstreams == 0) { rc = OGG_THEORA_ERR_FORMAT; goto done; }
    {
        size_t s;
        for (s = 0; s < plan->nstreams; ++s)
            if (!plan->streams[s].eos_seen) { rc = OGG_THEORA_ERR_FORMAT; goto done; }
    }

    /* Validate every stream's headers and granule sequence. */
    {
        size_t s;
        for (s = 0; s < plan->nstreams; ++s) {
            rc = te_validate_stream(plan, &plan->streams[s]);
            if (rc) goto done;
        }
    }

    /* Validate and resolve the cut list. */
    if (count == 0 || cuts == NULL) { rc = OGG_THEORA_ERR_ARG; goto done; }
    if (!te_grow((void **)&plan->sel, &plan->cap_sel, count, sizeof(te_selection))) {
        rc = OGG_THEORA_ERR_NOMEM; goto done;
    }
    for (size_t i = 0; i < count; ++i) {
        const ogg_theora_cut *c = &cuts[i];
        te_stream *st;
        te_selection *sel;
        if (c->stream >= plan->nstreams) { rc = OGG_THEORA_ERR_RANGE; goto done; }
        st = &plan->streams[c->stream];
        if (c->begin >= c->end) { rc = OGG_THEORA_ERR_RANGE; goto done; } /* empty/inverted */
        if (c->end > (uint64_t)st->frame_count) { rc = OGG_THEORA_ERR_RANGE; goto done; } /* OOB */
        {
            te_packet *bk = &plan->packets[st->pkt_start + 3 + (uint32_t)c->begin];
            if (!bk->keyframe) { rc = OGG_THEORA_ERR_NOKEY; goto done; }
        }
        sel = &plan->sel[plan->nsel++];
        sel->stream = c->stream;
        sel->begin = c->begin;
        sel->end = c->end;
        sel->start_pkt = st->pkt_start + 3 + (uint32_t)c->begin;
        sel->end_pkt = st->pkt_start + 3 + (uint32_t)(c->end - 1);
    }

    /* The output headers are those of the first cut's stream.  Every
     * stream referenced by any cut must share byte-identical ID and
     * setup packets; comments may differ. */
    plan->header_stream = plan->sel[0].stream;
    {
        te_stream *hs = &plan->streams[plan->header_stream];
        const te_packet *idp = &plan->packets[hs->pkt_start + 0];
        const te_packet *cmp = &plan->packets[hs->pkt_start + 1];
        const te_packet *sup = &plan->packets[hs->pkt_start + 2];
        size_t i;

        plan->shift = hs->shift;
        plan->fps_num = hs->fps_num;
        plan->fps_den = hs->fps_den;

        plan->hdr_id = malloc((size_t)idp->bytes ? (size_t)idp->bytes : 1);
        plan->hdr_comment = malloc((size_t)cmp->bytes ? (size_t)cmp->bytes : 1);
        plan->hdr_setup = malloc((size_t)sup->bytes ? (size_t)sup->bytes : 1);
        if (!plan->hdr_id || !plan->hdr_comment || !plan->hdr_setup) {
            rc = OGG_THEORA_ERR_NOMEM; goto done;
        }
        plan->hdr_id_len = (size_t)idp->bytes;
        plan->hdr_comment_len = (size_t)cmp->bytes;
        plan->hdr_setup_len = (size_t)sup->bytes;
        if (te_packet_read(plan, hs->pkt_start + 0, plan->hdr_id) ||
            te_packet_read(plan, hs->pkt_start + 1, plan->hdr_comment) ||
            te_packet_read(plan, hs->pkt_start + 2, plan->hdr_setup)) {
            rc = OGG_THEORA_ERR_IO; goto done;
        }

        for (i = 0; i < plan->nsel; ++i) {
            uint32_t sidx = plan->sel[i].stream;
            te_stream *rs = &plan->streams[sidx];
            const te_packet *rid = &plan->packets[rs->pkt_start + 0];
            const te_packet *rsu = &plan->packets[rs->pkt_start + 2];
            int same_id = (rid->bytes == plan->hdr_id_len &&
                           te_packet_read(plan, rs->pkt_start + 0, plan->buf) == 0 &&
                           memcmp(plan->buf, plan->hdr_id, plan->hdr_id_len) == 0);
            int same_setup = (rsu->bytes == plan->hdr_setup_len &&
                              te_packet_read(plan, rs->pkt_start + 2, plan->buf) == 0 &&
                              memcmp(plan->buf, plan->hdr_setup, plan->hdr_setup_len) == 0);
            if (!same_id || !same_setup) { rc = OGG_THEORA_ERR_FORMAT; goto done; }
        }
    }

    /* Preflight the rebased output clock over the expanded cut sequence
     * (keyframe state resets at every cut begin, which is a keyframe). */
    {
        uint64_t on = 0, ok = 0;
        size_t i;
        for (i = 0; i < plan->nsel; ++i) {
            te_selection *sel = &plan->sel[i];
            te_stream *st = &plan->streams[sel->stream];
            uint64_t j;
            for (j = sel->begin; j < sel->end; ++j) {
                te_packet *fp = &plan->packets[st->pkt_start + 3 + (uint32_t)j];
                uint64_t g;
                if (fp->keyframe) ok = on;
                if (te_granule_calc(on, ok, plan->shift, &g) != 0) {
                    rc = OGG_THEORA_ERR_GRANULE; goto done;
                }
                ++on;
            }
        }
        plan->out_frames = on;
        if (on == 0) { rc = OGG_THEORA_ERR_RANGE; goto done; }
    }

    /* Parsing is finished: the page array is only needed during build. */
    free(plan->pages);
    plan->pages = NULL;
    plan->npages = plan->cap_pages = 0;

    rc = OGG_THEORA_OK;

done:
    free(pagebuf);
    free(acc_chunks);
    /* On failure the caller destroys the whole plan; on success the
     * transferred packet chunk arrays live in plan->packets and the
     * accumulator buffer is plan->buf (kept as the max-packet scratch). */
    return rc;
}
