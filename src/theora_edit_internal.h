/*
 * src/theora_edit_internal.h
 *
 * Private shared definitions for the theora_edit implementation.  This is
 * not an installed/public header; both src/theora_index.c and
 * src/theora_edit.c include it via a quoted include (the directory of
 * the including source is searched first).
 */
#ifndef THEORA_EDIT_INTERNAL_H
#define THEORA_EDIT_INTERNAL_H

#include <stdio.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include <ogg/ogg.h>
#include <ogg/theora_edit.h>

#define TE_PLAN_MAGIC 0x74686564u /* 'thed' */

/* A contiguous run of a reassembled packet inside the source file.
 * Packet segments that are contiguous within a page body are merged; a
 * packet spanning pages yields one run per page it touches. */
typedef struct te_chunk {
    uint64_t off;   /* absolute source file offset of the run */
    uint32_t len;   /* length in bytes */
} te_chunk;

typedef enum te_pkt_kind {
    TE_PKT_ID = 0,       /* stream packet ordinal 0: identification header */
    TE_PKT_COMMENT = 1,  /* stream packet ordinal 1: comment header */
    TE_PKT_SETUP = 2,    /* stream packet ordinal 2: setup header */
    TE_PKT_FRAME = 3     /* stream packet ordinal >= 3: one video frame */
} te_pkt_kind;

typedef struct te_packet {
    uint32_t stream;     /* logical stream ordinal */
    uint32_t ordinal;   /* packet ordinal inside its stream (0-based) */
    uint32_t kind;      /* te_pkt_kind */
    uint64_t bytes;     /* reassembled packet length */
    te_chunk *chunks;  /* source byte runs; NULL when bytes == 0 */
    uint32_t nchunks;
    int keyframe;      /* frames: 1 keyframe, 0 inter/zero-byte duplicate;
                           headers: -1 */
} te_packet;

typedef struct te_stream {
    uint32_t serial;       /* Ogg page serial number */
    uint32_t pkt_start;   /* index into plan->packets of this stream's first packet */
    uint32_t npackets;    /* total packets (3 headers + frame_count) */
    uint32_t frame_count;
    uint32_t first_page;  /* index into plan->pages */
    uint32_t last_page;
    uint32_t next_pageno; /* expected next Ogg page number */
    uint8_t  eos_seen;
    /* Parsed Theora identification parameters (version must be 3.2.1). */
    uint8_t  shift;
    uint32_t fps_num;
    uint32_t fps_den;
} te_stream;

typedef struct te_page {
    uint64_t off;       /* offset of the page capture in the source */
    uint32_t header_len;
    uint32_t body_len;
    uint32_t pageno;
    uint32_t serial;
    int64_t  granule;   /* raw signed granulepos; -1 means no anchor */
    uint8_t  flags;      /* raw header flag byte */
    uint8_t  nseg;
    int      last_done;  /* global packet index of the last packet completed
                            on this page, or -1 if none completed */
    int      header_only;/* every packet completed here is a header packet */
} te_page;

typedef struct te_selection {
    uint32_t stream;
    uint64_t begin;
    uint64_t end;
    uint32_t start_pkt; /* global packet index of frame 'begin' */
    uint32_t end_pkt;   /* global packet index of frame 'end-1' */
} te_selection;

struct ogg_theora_plan {
    uint32_t magic;
    FILE    *source;

    te_packet  *packets;
    size_t      npackets, cap_packets;

    te_stream  *streams;
    size_t      nstreams, cap_streams;

    te_page    *pages;
    size_t      npages, cap_pages;

    te_selection *sel;
    size_t        nsel, cap_sel;

    /* One reusable scratch buffer large enough for any single packet. */
    unsigned char *buf;
    size_t         buf_cap;

    /* The three headers of the first selected stream (a few retained
     * header bytes used for the create-time identity comparison; write
     * still re-reads every packet from the source). */
    unsigned char *hdr_id;     size_t hdr_id_len;
    unsigned char *hdr_comment; size_t hdr_comment_len;
    unsigned char *hdr_setup;  size_t hdr_setup_len;

    uint32_t header_stream; /* stream ordinal of sel[0] */
    uint8_t  shift;
    uint32_t fps_num;
    uint32_t fps_den;
    uint64_t out_frames;
};

/* Build the full index and run all create-time preflight checks.
 * Returns OGG_THEORA_OK or one of the OGG_THEORA_ERR_* codes. */
int te_plan_build(ogg_theora_plan *plan,
                  const ogg_theora_cut *cuts,
                  size_t count);

/* Read one indexed packet from the source into dst (dst must hold at
 * least plan->packets[idx].bytes bytes).  Returns 0 on success. */
int te_packet_read(const ogg_theora_plan *plan, uint32_t idx,
                   unsigned char *dst);

/* The task's rebased Theora granule formula:
 *   granule = ((k + 1) << shift) + (n - k)
 * where n is the 0-based frame number and k is the 0-based frame number
 * of the most recent keyframe.  Returns -1 on overflow / non-representable
 * (negative-sentinel) result. */
static inline int te_granule_calc(uint64_t n, uint64_t k, unsigned shift,
                                  uint64_t *out)
{
    uint64_t high;
    uint64_t shifted;
    uint64_t offset;

    if (k > n) return -1;
    if (shift >= 64u) return -1;
    high = k + 1u;
    if (high == 0) return -1; /* k == UINT64_MAX */
    if (high > (UINT64_MAX >> shift)) return -1;
    shifted = high << shift;
    offset = n - k;
    if (shifted > UINT64_MAX - offset) return -1;
    *out = shifted + offset;
    /* The Ogg granule field is 64 bits and -1 is the no-anchor sentinel;
     * every real anchor must be a non-negative signed 64-bit value. */
    if (*out > 0x7fffffffffffffffULL) return -1;
    return 0;
}

#endif /* THEORA_EDIT_INTERNAL_H */
