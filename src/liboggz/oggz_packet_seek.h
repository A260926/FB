/*
   Copyright (C) 2026 Annodex Association

   Redistribution and use in source and binary forms, with or without
   modification, are permitted provided that the following conditions
   are met:

   - Redistributions of source code must retain the above copyright
   notice, this list of conditions and the following disclaimer.

   - Redistributions in binary form must reproduce the above copyright
   notice, this list of conditions and the following disclaimer in the
   documentation and/or other materials provided with the distribution.

   - Neither the name of the Annodex Association nor the names of its
   contributors may be used to endorse or promote products derived from
   this software without specific prior written permission.

   THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS
   ``AS IS'' AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT
   LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A
   PARTICULAR PURPOSE ARE DISCLAIMED.  IN NO EVENT SHALL THE ASSOCIATION OR
   CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL,
   EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO,
   PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR
   PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF
   LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING
   NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS
   SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
*/

/*
 * oggz_packet_seek.h
 *
 * Internal page/packet index backing oggz_seek_packets(). The index only
 * records byte offsets, page sequence numbers, packet counters and
 * continuation anchors; packet payloads are never stored.
 */

#ifndef __OGGZ_PACKET_SEEK_H__
#define __OGGZ_PACKET_SEEK_H__

#include "oggz_private.h"

/* One record per physical Ogg page, in physical order. */
typedef struct {
  oggz_off_t offset;       /* byte offset of the page start */
  long length;             /* total length (header + body) of the page */
  long ogg_pageno;         /* page sequence number from the Ogg header */
  long serialno;           /* logical bitstream of the page */
  int n_packets;           /* complete packets ending on this page */
  int continued;           /* page begins with a continued packet */
} OggzPSPage;

/*
 * Anchor describing where a packet starts: the page at which its first
 * segment appears (never a continued page), and the index of the
 * packet's first segment in that page's segment table (0-based).
 */
typedef struct {
  long page_idx;
  int segment_index;
} OggzPSAnchor;

/* One record per logical bitstream seen during the full scan. */
typedef struct {
  long serialno;
  ogg_int64_t n_packets;   /* total packets, BOS counted as packet 0 */
  ogg_int64_t cursor;      /* next packet to deliver, 0 at BOS */

  /*
   * Live ordinal used only while replay is suppressing callbacks; the
   * committed cursor above is already positioned past the replay.
   */
  ogg_int64_t replay_cursor;

  /*
   * Set once a packet seek resets this stream's libogg state. Its local
   * packet counter then restarts at zero while the index cursor keeps
   * the stream-global ordinal, so delivered packetnos must be rewritten.
   */
  int fix_packetno;

  /*
   * Packet start anchors for this stream, in packet order; the anchor
   * for packet k is anchors[k]. Grown with realloc, never holds
   * payload data.
   */
  OggzPSAnchor * anchors;
  ogg_int64_t anchor_cap;
} OggzPSStream;

/*
 * Full scan state. oggz_seek_packets() builds this once per handle by
 * reading the whole container; later seeks reuse it and only re-read the
 * page interval around the target.
 */
struct OggzPacketSeek {
  OggzPSPage * pages;      /* page index, grown with realloc */
  long n_pages;
  long pages_cap;

  OggzPSStream * streams;  /* per logical stream counters and anchors */
  int n_streams;
  int streams_cap;

  /* Replay state, active only while re-reading up to the seek target. */
  int replay_active;       /* user callbacks are suppressed while nonzero */
  long replay_next_page;   /* page index expected next from ogg_sync */
  long replay_end_page;    /* page on which the target packet completes */
  long replay_target_serial;
  ogg_int64_t replay_target;
};

/* Build (or reuse) the full index; returns 0 on success, -1 on failure. */
int oggz_packet_seek_build (OGGZ * oggz);

/* Free an index structure (not attached to a handle). */
void oggz_packet_seek_free_ps (OggzPacketSeek * ps);

/* Tear the index and any recovery state down. */
void oggz_packet_seek_close (OGGZ * oggz);

/*
 * Position the read machinery so the next delivered packet of serialno
 * is packet target. On success returns target; on failure returns -1
 * without disturbing the existing read position.
 */
long oggz_packet_seek_set (OGGZ * oggz, long serialno,
                           ogg_int64_t target);

/* True while oggz_read_sync() is replaying pages for a packet seek. */
int oggz_packet_seek_suppressing (OGGZ * oggz);

/*
 * True when libogg's framing state for serialno has been reset by a
 * packet/byte/time seek, so any hole marker it reports is the synthetic
 * recovery marker rather than genuine container corruption.
 */
int oggz_packet_seek_stream_reset (OGGZ * oggz, long serialno);

/* Called from oggz_read_sync() for each page pulled from ogg_sync. */
void oggz_packet_seek_note_page (OGGZ * oggz, ogg_page * og);

/*
 * Account for one packet extracted while callbacks are suppressed.
 * Returns 1 when the packet is the seek target: suppression is lifted
 * and oggz_read_sync() must deliver it through the normal callback.
 */
int oggz_packet_seek_replay_packet (OGGZ * oggz, long serialno);

/*
 * Called from oggz_read_sync() for every packet actually delivered to a
 * user callback, so the per-stream cursors track sequential reading.
 */
void oggz_packet_seek_note_delivery (OGGZ * oggz, long serialno);

/*
 * Rewrite op->packetno to the authoritative per-stream ordinal when an
 * index exists. libogg restarts its own counter after a stream reset,
 * so without this a packet delivered after a seek would keep a local,
 * restarted number rather than its original ordinal.
 */
void oggz_packet_seek_adjust_packetno (OGGZ * oggz, long serialno,
                                       ogg_packet * op);

/*
 * Rebuild the per-stream cursors from the current read frontier after a
 * byte or time seek. Does nothing if no index exists yet; the index
 * build performs the same calculation itself.
 */
void oggz_packet_seek_rebase (OGGZ * oggz);

/*
 * Cancel any packet-seek replay that has not been consumed yet. A byte
 * or time seek supersedes a pending packet seek.
 */
void oggz_packet_seek_cancel_replay (OGGZ * oggz);

#endif /* __OGGZ_PACKET_SEEK_H__ */
