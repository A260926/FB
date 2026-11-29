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
 * oggz_packet_seek.c
 *
 * Page/packet index and replay machinery behind oggz_seek_packets().
 *
 * The first packet seek on a handle scans the whole container once with
 * a private sync state, recording per-page offsets, sequence numbers and
 * packet counts plus a per-stream anchor for every packet start. Packet
 * payloads are never retained. Later seeks only re-read the page
 * interval spanning the target packet and any packets of other streams
 * that are still open at that point, feeding those pages back through
 * the normal oggz_read_sync() path with user callbacks temporarily
 * suppressed.
 */

#include "config.h"

#if OGGZ_CONFIG_READ

#include <stdlib.h>
#include <string.h>
#include <limits.h>
#include <unistd.h>

#include <ogg/ogg.h>

#include "oggz_compat.h"
#include "oggz_private.h"
#include "oggz_packet_seek.h"

/*#define DEBUG*/

#define CHUNKSIZE 4096
#define PAGE_GROW 256
#define STREAM_GROW 8
#define ANCHOR_GROW 128

static long ps_packet_end_page (OggzPacketSeek * ps, OggzPSStream * st,
                                 ogg_int64_t ordinal, int early);
static int ps_early_on_page (OggzPSStream * st, ogg_int64_t ordinal);

/*
 * Authoritative IO cursor. oggz reads FILE handles through their raw
 * file descriptor while oggz_io_tell()/seek() use stdio, so ftell can
 * lag behind the kernel position. For FILE handles use lseek() directly;
 * custom IO already reports an exact position.
 */
static long
ps_io_tell (OGGZ * oggz)
{
  if (oggz->file != NULL)
    return lseek (fileno (oggz->file), 0, SEEK_CUR);
  return oggz_io_tell (oggz);
}

static int
ps_io_seek (OGGZ * oggz, long offset)
{
  if (oggz->file != NULL)
    return (lseek (fileno (oggz->file), offset, SEEK_SET) == offset)
      ? 0 : -1;
  return oggz_io_seek (oggz, offset, SEEK_SET);
}

static OggzPSStream *
ps_find_stream (OggzPacketSeek * ps, long serialno)
{
  int i;
  for (i = 0; i < ps->n_streams; i++) {
    if (ps->streams[i].serialno == serialno)
      return &ps->streams[i];
  }
  return NULL;
}

/* Snapshot of the mutable per-stream framing/delivery state. */
typedef struct {
  ogg_stream_state ss;
  ogg_int64_t packetno;
  ogg_int64_t last_granulepos;
  void * last_packet;
  int delivered_non_b_o_s;
  ogg_int64_t page_granulepos;
} StreamSnap;

static OggzPSStream *
ps_add_stream (OggzPacketSeek * ps, long serialno)
{
  OggzPSStream * st;

  if (ps->n_streams == ps->streams_cap) {
    int new_cap = ps->streams_cap + STREAM_GROW;
    OggzPSStream * grown =
      oggz_realloc (ps->streams, (size_t)new_cap * sizeof (OggzPSStream));
    if (grown == NULL) return NULL;
    ps->streams = grown;
    ps->streams_cap = new_cap;
  }

  st = &ps->streams[ps->n_streams++];
  st->serialno = serialno;
  st->n_packets = 0;   /* counts packet starts while scanning */
  st->cursor = 0;
  st->replay_cursor = 0;
  st->fix_packetno = 0;
  st->anchors = NULL;
  st->anchor_cap = 0;

  return st;
}

/* Record the start of one packet of st on page page_idx. */
static int
ps_add_anchor (OggzPSStream * st, long page_idx, int segment_index)
{
  OggzPSAnchor * grown;

  if (st->n_packets >= st->anchor_cap) {
    ogg_int64_t new_cap = st->anchor_cap + ANCHOR_GROW;
    grown = oggz_realloc (st->anchors,
                          (size_t)new_cap * sizeof (OggzPSAnchor));
    if (grown == NULL) return -1;
    st->anchors = grown;
    st->anchor_cap = new_cap;
  }

  st->anchors[st->n_packets].page_idx = page_idx;
  st->anchors[st->n_packets].segment_index = segment_index;
  st->n_packets++;

  return 0;
}

/*
 * Pull the next page from a private sync state.
 * Returns the page's absolute start offset, -2 on clean EOF, -1 on
 * error. *io_pos accumulates the bytes ever fed to the sync state; the
 * exact page offset is derived from its fill/returned counters, which
 * stays correct regardless of stdio/fd interaction in the IO layer.
 * *page_bytes receives the total page length.
 */
static oggz_off_t
ps_scan_next_page (OGGZ * oggz, ogg_sync_state * sync, ogg_page * og,
                   oggz_off_t * io_pos, long * page_bytes)
{
  char * buffer;
  long bytes, more;

  for ( ; ; ) {
    more = ogg_sync_pageseek (sync, og);

    if (more > 0) {
      /*
       * The page header sits at the parse cursor. After pageseek,
       * returned counts this page too, so subtract its length again.
       */
      *page_bytes = more;
      return *io_pos - sync->fill + sync->returned - more;
    }

    if (more < 0)
      continue; /* skipped capture junk; parse cursor already advanced */

    buffer = ogg_sync_buffer (sync, CHUNKSIZE);
    bytes = (long) oggz_io_read (oggz, buffer, CHUNKSIZE);
    if (bytes == OGGZ_ERR_SYSTEM)
      return -1;
    if (bytes == 0)
      return -2;
    *io_pos += bytes;
    ogg_sync_wrote (sync, bytes);
  }
}

void
oggz_packet_seek_free_ps (OggzPacketSeek * ps)
{
  int s;

  if (ps == NULL)
    return;

  for (s = 0; s < ps->n_streams; s++)
    oggz_free (ps->streams[s].anchors);
  oggz_free (ps->streams);
  oggz_free (ps->pages);
  oggz_free (ps);
}

/*
 * Initialize per-stream cursors. Two cases:
 *  - A byte/time seek left a marker at the next page boundary: count the
 *    packet anchors strictly before it.
 *  - Otherwise the handle has been reading sequentially, so the oggz
 *    stream's own packet counter already reflects deliveries; the
 *    per-stream cursor starts there and is maintained on each delivery.
 */
static void
ps_init_cursors (OGGZ * oggz, OggzPacketSeek * ps)
{
  int s;

  for (s = 0; s < ps->n_streams; s++) {
    OggzPSStream * st = &ps->streams[s];

    if (oggz->ps_marker_valid) {
      oggz_off_t boundary = oggz->ps_marker_offset;
      ogg_int64_t k, cursor = 0;

      /*
       * The marker sits at a page boundary after a byte/time seek.
       * Count packets that fully complete before it: a packet starting
       * on an earlier page but still open at the boundary must be
       * replayed and so is not yet delivered.
       */
      for (k = 0; k < st->n_packets; k++) {
        long end_page =
          ps_packet_end_page (ps, st, k, ps_early_on_page (st, k));
        if (end_page != -1 &&
            ps->pages[end_page].offset < boundary)
          cursor++;
        else
          break;
      }
      st->cursor = cursor;
    } else {
      oggz_stream_t * stream = oggz_get_stream (oggz, st->serialno);
      /*
       * stream->packetno is the ordinal of the last delivered packet;
       * the next to deliver is one past it. An unseen stream starts at 0.
       */
      ogg_int64_t cursor =
        (stream != NULL) ? (ogg_int64_t) stream->packetno + 1 : 0;
      if (cursor > st->n_packets)
        cursor = st->n_packets;
      st->cursor = cursor;
    }
  }
}

int
oggz_packet_seek_build (OGGZ * oggz)
{
  OggzPacketSeek * ps;
  ogg_sync_state sync;
  ogg_sync_state saved_sync;
  ogg_page og;
  long saved_pos;
  oggz_off_t saved_offset, io_pos;
  long page_bytes;
  oggz_off_t page_offset;
  ogg_int64_t * completions;
  int s, rc = -1, have_sync_snap = 0;
  int nstreams, si;
  OggzReader saved_reader;
  StreamSnap * stream_snaps = NULL;

  if (oggz == NULL) return -1;
  if (oggz->packet_seek != NULL) return 0;

  saved_pos = ps_io_tell (oggz);
  if (saved_pos == -1)
    return -1;
  saved_offset = oggz->offset;

  if (ps_io_seek (oggz, 0) == -1)
    return -1;

  ps = oggz_malloc (sizeof (OggzPacketSeek));
  if (ps == NULL)
    goto restore;
  memset (ps, 0, sizeof (OggzPacketSeek));

  if (ogg_sync_init (&sync) == -1) {
    oggz_free (ps);
    goto restore;
  }

  /*
   * Deep-snapshot the main reader's sync buffer. The full scan moves
   * the shared IO handle through the file and libogg may reallocate the
   * sync's storage, so a struct copy would alias freed memory. The
   * snapshot owns independent buffers that are swapped back afterwards,
   * leaving pre-buffered, unparsed bytes intact.
   */
  {
    ogg_sync_state * main_sync = &oggz->x.reader.ogg_sync;
    if (ogg_sync_init (&saved_sync) == -1) {
      ogg_sync_clear (&sync);
      oggz_free (ps);
      goto restore;
    }
    saved_sync.data = oggz_malloc ((size_t)main_sync->storage);
    if (saved_sync.data == NULL) {
      ogg_sync_clear (&saved_sync);
      ogg_sync_clear (&sync);
      oggz_free (ps);
      goto restore;
    }
    saved_sync.storage = main_sync->storage;
    saved_sync.fill = main_sync->fill;
    saved_sync.returned = main_sync->returned;
    saved_sync.unsynced = main_sync->unsynced;
    saved_sync.headerbytes = main_sync->headerbytes;
    saved_sync.bodybytes = main_sync->bodybytes;
    memcpy (saved_sync.data, main_sync->data, (size_t)main_sync->fill);
    have_sync_snap = 1;
  }

  /*
   * Snapshot the reader bookkeeping (the sync buffer is deep-copied
   * separately) and every stream's framing/delivery state. The scan only
   * drives its own sync state, but restoring the sync buffer alone is
   * not enough: the reader's current page offset fields and each
   * ogg_stream_state must be put back exactly or the next ordinary read
   * would mis-frame.
   */
  saved_reader = oggz->x.reader;

  nstreams = oggz_vector_size (oggz->streams);
  stream_snaps = oggz_malloc ((size_t)nstreams * sizeof (StreamSnap));
  if (stream_snaps == NULL)
    goto fail_nosync_snap;
  for (si = 0; si < nstreams; si++) {
    oggz_stream_t * stm = oggz_vector_nth_p (oggz->streams, si);
    stream_snaps[si].ss = stm->ogg_stream;
    stream_snaps[si].packetno = stm->packetno;
    stream_snaps[si].last_granulepos = stm->last_granulepos;
    stream_snaps[si].last_packet = stm->last_packet;
    stream_snaps[si].delivered_non_b_o_s = stm->delivered_non_b_o_s;
    stream_snaps[si].page_granulepos = stm->page_granulepos;
  }

  io_pos = 0;

  for ( ; ; ) {
    OggzPSPage * rec;
    OggzPSStream * st;
    long serialno;
    int nseg, i, continued;

    page_offset = ps_scan_next_page (oggz, &sync, &og, &io_pos,
                                     &page_bytes);
    if (page_offset == -2)
      break; /* clean EOF */
    if (page_offset == -1)
      goto fail;

    if (ps->n_pages == ps->pages_cap) {
      long new_cap = ps->pages_cap + PAGE_GROW;
      OggzPSPage * grown =
        oggz_realloc (ps->pages, (size_t)new_cap * sizeof (OggzPSPage));
      if (grown == NULL)
        goto fail;
      ps->pages = grown;
      ps->pages_cap = new_cap;
    }

    serialno = ogg_page_serialno (&og);
    st = ps_find_stream (ps, serialno);
    if (st == NULL) {
      st = ps_add_stream (ps, serialno);
      if (st == NULL)
        goto fail;
    }

    rec = &ps->pages[ps->n_pages];
    rec->offset = page_offset;
    rec->length = page_bytes;
    rec->ogg_pageno = ogg_page_pageno (&og);
    rec->serialno = serialno;
    rec->n_packets = ogg_page_packets (&og);
    rec->continued = ogg_page_continued (&og);

    nseg = og.header[26];
    continued = rec->continued;

    /*
     * Record packet start anchors from the lacing table. A
     * non-continued page starts a packet at segment 0; every
     * terminating segment (value < 255) followed by another segment
     * starts the next packet.
     */
    if (!continued) {
      if (ps_add_anchor (st, ps->n_pages, 0) == -1)
        goto fail;
    }
    for (i = 0; i < nseg - 1; i++) {
      if (og.header[27 + i] < 255) {
        if (ps_add_anchor (st, ps->n_pages, i + 1) == -1)
          goto fail;
      }
    }

    ps->n_pages++;
  }

  ogg_sync_clear (&sync);

  if (ps->n_pages == 0 || ps->n_streams == 0)
    goto fail_nosync;

  /*
   * In a valid immutable container every started packet completes, so
   * per-stream start counts must equal the completion counts derived
   * from ogg_page_packets().
   */
  completions = oggz_malloc ((size_t)ps->n_streams * sizeof (ogg_int64_t));
  if (completions == NULL)
    goto fail_nosync;
  memset (completions, 0, (size_t)ps->n_streams * sizeof (ogg_int64_t));

  {
    long p;
    for (p = 0; p < ps->n_pages; p++) {
      OggzPSStream * st = ps_find_stream (ps, ps->pages[p].serialno);
      completions[(int)(st - ps->streams)] += ps->pages[p].n_packets;
    }
  }

  for (s = 0; s < ps->n_streams; s++) {
    if (completions[s] != ps->streams[s].n_packets) {
      oggz_free (completions);
      goto fail_nosync;
    }
  }
  oggz_free (completions);

  ps->replay_active = 0;
  ps->replay_next_page = 0;
  ps->replay_end_page = -1;
  ps->replay_target_serial = -1;
  ps->replay_target = 0;

  ps_init_cursors (oggz, ps);

  oggz->packet_seek = ps;
  rc = 0;

restore:
  /* Swap the independent sync snapshot back in, then free the scan-time
   * sync state which now holds the snapshot's old storage. */
  if (have_sync_snap) {
    ogg_sync_state * main_sync = &oggz->x.reader.ogg_sync;
    ogg_sync_state tmp = saved_sync;
    saved_sync = *main_sync;
    *main_sync = tmp;
    ogg_sync_clear (&saved_sync);
  }

  /* Restore reader bookkeeping (preserving the just-restored sync). */
  if (stream_snaps != NULL) {
    ogg_sync_state live_sync = oggz->x.reader.ogg_sync;
    oggz->x.reader = saved_reader;
    oggz->x.reader.ogg_sync = live_sync;

    for (si = 0; si < nstreams; si++) {
      oggz_stream_t * stm = oggz_vector_nth_p (oggz->streams, si);
      stm->ogg_stream = stream_snaps[si].ss;
      stm->packetno = stream_snaps[si].packetno;
      stm->last_granulepos = stream_snaps[si].last_granulepos;
      stm->last_packet = stream_snaps[si].last_packet;
      stm->delivered_non_b_o_s = stream_snaps[si].delivered_non_b_o_s;
      stm->page_granulepos = stream_snaps[si].page_granulepos;
    }
    oggz_free (stream_snaps);
  }

  oggz->offset = saved_offset;
  if (ps_io_seek (oggz, saved_pos) == -1)
    rc = -1;
  return rc;

fail_nosync_snap:
  ogg_sync_clear (&saved_sync);
  have_sync_snap = 0;
fail:
  ogg_sync_clear (&sync);
fail_nosync:
  oggz_packet_seek_free_ps (ps);
  rc = -1;
  goto restore;
}

/*
 * First ordinal of st whose anchor page is at or after page_idx.
 * Anchor page indices increase monotonically within a stream.
 */
static ogg_int64_t
ps_first_ordinal_from (OggzPSStream * st, long page_idx)
{
  ogg_int64_t lo = 0, hi = st->n_packets;

  while (lo < hi) {
    ogg_int64_t mid = (lo + hi) / 2;
    if (st->anchors[mid].page_idx < page_idx)
      lo = mid + 1;
    else
      hi = mid;
  }
  return lo;
}

/*
 * Page on which packet ordinal of st completes. `early` packets of st
 * terminate on the packet's anchor page before the packet itself.
 */
static long
ps_packet_end_page (OggzPacketSeek * ps, OggzPSStream * st,
                    ogg_int64_t ordinal, int early)
{
  long i;
  ogg_int64_t acc = 0;

  for (i = st->anchors[ordinal].page_idx; i < ps->n_pages; i++) {
    if (ps->pages[i].serialno != st->serialno)
      continue;
    acc += ps->pages[i].n_packets;
    if (acc > (ogg_int64_t)early)
      return i;
  }
  return -1;
}

/*
 * Packets of st ending on the anchor page of ordinal before ordinal's
 * own first segment.
 */
static int
ps_early_on_page (OggzPSStream * st, ogg_int64_t ordinal)
{
  OggzPSAnchor * a = &st->anchors[ordinal];
  ogg_int64_t k;
  int early = 0;

  for (k = 0; k < ordinal; k++) {
    OggzPSAnchor * b = &st->anchors[k];
    if (b->page_idx == a->page_idx &&
        b->segment_index < a->segment_index)
      early++;
  }
  return early;
}

/*
 * Ordinal of the first packet of st that will emerge from pages at or
 * after replay_start. Normally that is the first anchor on/after
 * replay_start, but if the preceding packet is still open there (it
 * started earlier and completes on a replayed page) it is replayed too,
 * so the cursor must point at it instead.
 */
static ogg_int64_t
ps_replay_initial_cursor (OggzPacketSeek * ps, OggzPSStream * st,
                          long replay_start)
{
  ogg_int64_t ord = ps_first_ordinal_from (st, replay_start);

  if (ord > 0) {
    long open_end =
      ps_packet_end_page (ps, st, ord - 1,
                          ps_early_on_page (st, ord - 1));
    if (open_end != -1 && open_end >= replay_start)
      return ord - 1;
  }
  return ord;
}

/*
 * Ordinal of the first packet of st delivered after replay reaches
 * end_page: the number of its packets completing on earlier pages.
 * end_page belongs to the target stream, so another stream never
 * completes a packet on it.
 */
static ogg_int64_t
ps_post_replay_cursor (OggzPacketSeek * ps, OggzPSStream * st,
                       long end_page)
{
  ogg_int64_t consumed = 0;
  long p;

  for (p = 0; p < end_page && p < ps->n_pages; p++) {
    if (ps->pages[p].serialno == st->serialno)
      consumed += ps->pages[p].n_packets;
  }
  return consumed;
}

long
oggz_packet_seek_set (OGGZ * oggz, long serialno, ogg_int64_t target)
{
  OggzPacketSeek * ps = oggz->packet_seek;
  OggzPSStream * target_st;
  OggzPSAnchor * anchor;
  long start_page, replay_start, end_page, saved_pos, i;
  oggz_off_t saved_offset;
  int s, nstreams, early;
  StreamSnap * snaps = NULL;
  OggzReader * reader;
  ogg_int64_t saved_unit, saved_granulepos;
  long saved_serialno, saved_page_bytes;
  oggz_off_t saved_begin_offset;
  int saved_pages, saved_seg_index, saved_cb_next;
  int saved_marker_valid;
  oggz_off_t saved_marker_offset;

  if (ps == NULL)
    return -1;

  target_st = ps_find_stream (ps, serialno);
  if (target_st == NULL)
    return -1;
  if (target < 0 || target >= target_st->n_packets)
    return -1;

  reader = &oggz->x.reader;
  nstreams = oggz_vector_size (oggz->streams);

  anchor = &target_st->anchors[target];
  start_page = anchor->page_idx;
  early = ps_early_on_page (target_st, target);

  end_page = ps_packet_end_page (ps, target_st, target, early);
  if (end_page == -1)
    return -1;

  /*
   * Replay must begin at the target's anchor page, or earlier wherever
   * another stream has a packet that started before that page and is
   * still open when the page is parsed.
   */
  replay_start = start_page;
  for (s = 0; s < ps->n_streams; s++) {
    OggzPSStream * st2 = &ps->streams[s];
    ogg_int64_t ord;
    long open_page, open_end_page;

    ord = ps_first_ordinal_from (st2, start_page);
    if (ord == 0)
      continue;
    ord--; /* last packet starting before the target's start page */
    open_page = st2->anchors[ord].page_idx;
    if (open_page >= start_page)
      continue;

    open_end_page = ps_packet_end_page (ps, st2, ord,
                                        ps_early_on_page (st2, ord));
    if (open_end_page == -1)
      return -1;
    if (open_end_page >= start_page && open_page < replay_start)
      replay_start = open_page;
  }

  /* Snapshot all mutable read state. */
  saved_pos = ps_io_tell (oggz);
  if (saved_pos == -1)
    return -1;
  saved_offset = oggz->offset;
  saved_cb_next = oggz->cb_next;
  saved_marker_valid = oggz->ps_marker_valid;
  saved_marker_offset = oggz->ps_marker_offset;
  saved_unit = reader->current_unit;
  saved_granulepos = reader->current_granulepos;
  saved_serialno = reader->current_serialno;
  saved_page_bytes = reader->current_page_bytes;
  saved_begin_offset = reader->current_packet_begin_page_offset;
  saved_pages = reader->current_packet_pages;
  saved_seg_index = reader->current_packet_begin_segment_index;

  snaps = oggz_malloc ((size_t)nstreams * sizeof (StreamSnap));
  if (snaps == NULL)
    return -1;

  for (i = 0; i < nstreams; i++) {
    oggz_stream_t * stream = oggz_vector_nth_p (oggz->streams, (int)i);
    snaps[i].ss = stream->ogg_stream;
    snaps[i].packetno = stream->packetno;
    snaps[i].last_granulepos = stream->last_granulepos;
    snaps[i].last_packet = stream->last_packet;
    snaps[i].delivered_non_b_o_s = stream->delivered_non_b_o_s;
    snaps[i].page_granulepos = stream->page_granulepos;
  }

  /* Reposition the underlying IO and reset libogg state. */
  if (ps_io_seek (oggz,
                    (long)ps->pages[replay_start].offset) == -1)
    goto fail;
  if (ps_io_tell (oggz) != (long)ps->pages[replay_start].offset)
    goto fail;

  oggz_reset_streams (oggz);
  ogg_sync_reset (&reader->ogg_sync);

  oggz->offset = ps->pages[replay_start].offset;
  oggz->cb_next = 0;

  reader->current_serialno = -1;
  reader->current_page_bytes = 0;
  reader->current_packet_begin_page_offset =
    ps->pages[replay_start].offset;
  reader->current_packet_pages = 1;
  reader->current_packet_begin_segment_index = 0;

  for (i = 0; i < nstreams; i++) {
    oggz_stream_t * stream = oggz_vector_nth_p (oggz->streams, (int)i);
    stream->packetno = -1;
    stream->delivered_non_b_o_s = 0;
    stream->last_granulepos = -1;
    stream->page_granulepos = 0;
    stream->last_packet = NULL;
  }

  /*
   * Two cursors per stream while replay is pending: replay_cursor walks
   * the ordinals actually replayed (including packets still open on the
   * first replayed page), and cursor is committed immediately to the
   * post-replay position so SEEK_CUR is correct before any read occurs.
   * Every stream's libogg state was reset, so packet numbers delivered
   * from now on must be rewritten to the global ordinals.
   */
  for (s = 0; s < ps->n_streams; s++) {
    OggzPSStream * os2 = &ps->streams[s];
    os2->replay_cursor =
      ps_replay_initial_cursor (ps, os2, replay_start);
    os2->fix_packetno = 1;
    if (os2->serialno == serialno)
      os2->cursor = target;
    else
      os2->cursor = ps_post_replay_cursor (ps, os2, end_page);
  }

  ps->replay_active = 1;
  ps->replay_next_page = replay_start;
  ps->replay_end_page = end_page;
  ps->replay_target_serial = serialno;
  ps->replay_target = target;

  /* Replay owns the frontier; the byte-seek marker is superseded. */
  oggz->ps_marker_valid = 0;

  oggz_free (snaps);
  return target;

fail:
  oggz->offset = saved_offset;
  oggz->cb_next = saved_cb_next;
  oggz->ps_marker_valid = saved_marker_valid;
  oggz->ps_marker_offset = saved_marker_offset;
  reader->current_unit = saved_unit;
  reader->current_granulepos = saved_granulepos;
  reader->current_serialno = saved_serialno;
  reader->current_page_bytes = saved_page_bytes;
  reader->current_packet_begin_page_offset = saved_begin_offset;
  reader->current_packet_pages = saved_pages;
  reader->current_packet_begin_segment_index = saved_seg_index;

  for (i = 0; i < nstreams; i++) {
    oggz_stream_t * stream = oggz_vector_nth_p (oggz->streams, (int)i);
    stream->ogg_stream = snaps[i].ss;
    stream->packetno = snaps[i].packetno;
    stream->last_granulepos = snaps[i].last_granulepos;
    stream->last_packet = snaps[i].last_packet;
    stream->delivered_non_b_o_s = snaps[i].delivered_non_b_o_s;
    stream->page_granulepos = snaps[i].page_granulepos;
  }
  oggz_free (snaps);

  if (ps_io_seek (oggz, saved_pos) == -1)
    return -1;
  return -1;
}

int
oggz_packet_seek_suppressing (OGGZ * oggz)
{
  OggzPacketSeek * ps = oggz->packet_seek;
  return ps != NULL && ps->replay_active;
}

int
oggz_packet_seek_stream_reset (OGGZ * oggz, long serialno)
{
  OggzPacketSeek * ps = oggz->packet_seek;
  OggzPSStream * st;

  if (ps == NULL)
    return 0;
  st = ps_find_stream (ps, serialno);
  return st != NULL && st->fix_packetno;
}

void
oggz_packet_seek_note_page (OGGZ * oggz, ogg_page * og)
{
  OggzPacketSeek * ps = oggz->packet_seek;
  OggzReader * reader;
  OggzPSPage * rec;
  int identity_ok;

  if (ps == NULL)
    return;

  reader = &oggz->x.reader;

  if (ps->replay_next_page >= ps->n_pages) {
    ps->replay_active = 0;
    return;
  }

  rec = &ps->pages[ps->replay_next_page];

  identity_ok =
    rec->length == reader->current_page_bytes &&
    rec->serialno == reader->current_serialno &&
    rec->ogg_pageno == ogg_page_pageno (og);

  /*
   * oggz_read_get_next_page() adds the previous page length on every
   * call, including calls that return "need more data", so with small
   * read sizes oggz->offset can drift ahead of the true page boundary.
   * Identity fields do not drift; whenever the page matches the index,
   * pin the offset back to the authoritative recorded value. This keeps
   * packet position information correct during and after replay.
   */
  if (!identity_ok) {
    /* A genuine mismatch only matters while replay requires exact
     * pages; outside replay the reader may simply be elsewhere. */
    ps->replay_active = 0;
    return;
  }

  oggz->offset = rec->offset;
  ps->replay_next_page++;
}

/*
 * Account for one packet extracted while callbacks are suppressed.
 * Returns 1 when the packet is the seek target: suppression is lifted
 * and oggz_read_sync() must deliver it through the normal callback.
 * Committed cursors were positioned at seek-set time; only the live
 * replay_cursor walks the replayed ordinals.
 */
int
oggz_packet_seek_replay_packet (OGGZ * oggz, long serialno)
{
  OggzPacketSeek * ps = oggz->packet_seek;
  OggzPSStream * st;

  if (ps == NULL || !ps->replay_active)
    return 0;

  st = ps_find_stream (ps, serialno);
  if (st == NULL) {
    ps->replay_active = 0;
    return 0;
  }

  if (serialno == ps->replay_target_serial &&
      st->replay_cursor == ps->replay_target) {
    /* The target is the next packet to be delivered; suppression ends
     * here while fix_packetno keeps restoring global ordinals. */
    ps->replay_active = 0;
    return 1;
  }

  st->replay_cursor++;
  return 0;
}

void
oggz_packet_seek_note_delivery (OGGZ * oggz, long serialno)
{
  OggzPacketSeek * ps = oggz->packet_seek;
  OggzPSStream * st;

  if (ps == NULL || ps->replay_active)
    return;

  st = ps_find_stream (ps, serialno);
  if (st != NULL && st->cursor < st->n_packets)
    st->cursor++;
}

void
oggz_packet_seek_adjust_packetno (OGGZ * oggz, long serialno,
                                  ogg_packet * op)
{
  OggzPacketSeek * ps = oggz->packet_seek;
  OggzPSStream * st;

  if (ps == NULL || op == NULL)
    return;

  /*
   * On a handle that has never been packet-seeked, libogg's own packet
   * numbering is already the stream-global ordinal. After a packet seek
   * the stream's framing state was reset, so its local counter restarts
   * and must be replaced with the index cursor (the true ordinal).
   */
  st = ps_find_stream (ps, serialno);
  if (st == NULL || !st->fix_packetno)
    return;
  if (st->cursor < st->n_packets)
    op->packetno = st->cursor;
}

void
oggz_packet_seek_close (OGGZ * oggz)
{
  if (oggz == NULL || oggz->packet_seek == NULL)
    return;
  oggz_packet_seek_free_ps (oggz->packet_seek);
  oggz->packet_seek = NULL;
}

void
oggz_packet_seek_rebase (OGGZ * oggz)
{
  OggzPacketSeek * ps = oggz->packet_seek;
  int s;

  if (ps == NULL)
    return;

  /*
   * The byte/time seek reset every stream's framing, so libogg's local
   * packet numbers restart; enable ordinal rewriting and rebuild the
   * authoritative cursors.
   */
  for (s = 0; s < ps->n_streams; s++)
    ps->streams[s].fix_packetno = 1;

  ps_init_cursors (oggz, ps);
}

void
oggz_packet_seek_cancel_replay (OGGZ * oggz)
{
  OggzPacketSeek * ps = oggz->packet_seek;

  if (ps == NULL)
    return;
  ps->replay_active = 0;
  /* A byte/time seek reset the framing too; the rebased cursors remain
   * the authoritative ordinals, so keep fixing packet numbers. */
}

#else /* !OGGZ_CONFIG_READ */

#include "oggz_private.h"

void
oggz_packet_seek_close (OGGZ * oggz)
{
  (void)oggz;
}

#endif
