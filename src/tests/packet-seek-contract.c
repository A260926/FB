/*
   Packet-seek contract tests for oggz_seek_packets().

   Builds a two-stream interleaved Ogg container with the in-tree libogg,
   independently records every packet's bytes and physical completion
   order straight from the generated pages, and checks that packet seeks
   reproduce exactly that delivery sequence through the normal
   oggz_read()/oggz_read_input() callback path.

   Only C and in-repo dependencies (libogg, liboggz, task_support/check.h)
   are used; no external codecs.
*/

#include "config.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ogg/ogg.h>
#include <oggz/oggz.h>

#include "task_support/check.h"

#define SER_A 10101
#define SER_B 20202

/* ------------------------------------------------------------------ */
/* Container construction                                              */
/* ------------------------------------------------------------------ */

typedef struct {
  long serial;
  long ordinal;
  long bytes;
  unsigned char fill;
  ogg_int64_t granulepos;
  int eos;
} Spec;

/* Per-stream packet specifications: empty, exact 255 multiples, a huge
 * packet spanning many pages, and several small packets. */
static const Spec spec_a[] = {
  { SER_A, 0, 3,       'A', 1000, 0 },  /* BOS header */
  { SER_A, 1, 0,       'B', 1100, 0 },  /* empty packet */
  { SER_A, 2, 255,     'C', 1200, 0 },  /* exactly one 255 segment */
  { SER_A, 3, 510,     'D', 1300, 0 },  /* 255 * 2 */
  { SER_A, 4, 200003,  'E', 1400, 0 },  /* spans many pages, left open */
  { SER_A, 5, 7,       'F', 1500, 0 },
  { SER_A, 6, 11,      'G', 1600, 0 },  /* shares a page with packet 5 */
  { SER_A, 7, 5,       'H', 1700, 1 },  /* EOS */
};
#define N_A ((long)(sizeof(spec_a)/sizeof(spec_a[0])))

static const Spec spec_b[] = {
  { SER_B, 0, 2,       'K', 2000, 0 },  /* BOS header */
  { SER_B, 1, 0,       'L', 2100, 0 },  /* empty packet */
  { SER_B, 2, 255,     'M', 2200, 0 },  /* exact 255 */
  { SER_B, 3, 130000,  'N', 2300, 0 },  /* big packet */
  { SER_B, 4, 4,       'O', 2400, 0 },
  { SER_B, 5, 6,       'P', 2500, 1 },  /* EOS, shares a page with 4 */
};
#define N_B ((long)(sizeof(spec_b)/sizeof(spec_b[0])))

typedef struct {
  long serial;
  long ordinal;
  long bytes;
  ogg_int64_t granulepos;
  int bos;
  int eos;
} Truth;

#define MAX_TRUTH 64

typedef struct {
  unsigned char * data;
  long len;
  long cap;
  Truth truth[MAX_TRUTH];
  int ntruth;
  long pc[2];          /* per-stream completed packet counters */
  long pending[2];     /* cross-page byte accumulators */
} Container;

static int
buf_append (Container * c, const void * p, long n)
{
  if (c->len + n > c->cap) {
    long ncap = c->cap ? c->cap * 2 : 1 << 16;
    unsigned char * nb;
    while (ncap < c->len + n) ncap *= 2;
    nb = realloc (c->data, (size_t)ncap);
    if (nb == NULL) return -1;
    c->data = nb;
    c->cap = ncap;
  }
  memcpy (c->data + c->len, p, (size_t)n);
  c->len += n;
  return 0;
}

/* Record what liboggz must later deliver for one physical page. */
static int
record_page (Container * c, ogg_page * og)
{
  int nseg = og->header[26];
  int i, last_term = -1;
  long serial = ogg_page_serialno (og);
  int which = serial == SER_A ? 0 : 1;
  long total = which == 0 ? N_A : N_B;

  for (i = 0; i < nseg; i++)
    if (og->header[27 + i] < 255) last_term = i;

  for (i = 0; i < nseg; i++) {
    int v = og->header[27 + i];
    c->pending[which] += v;
    if (v < 255) {
      Truth * t;
      if (c->ntruth >= MAX_TRUTH) return -1;
      t = &c->truth[c->ntruth++];
      t->serial = serial;
      t->ordinal = c->pc[which]++;
      t->bytes = c->pending[which];
      c->pending[which] = 0;
      /* libogg stamps the page granulepos on its last full packet */
      t->granulepos = (i == last_term) ? ogg_page_granulepos (og) : -1;
      t->bos = (t->ordinal == 0);
      t->eos = (t->ordinal == total - 1);
    }
  }
  return 0;
}

static int
emit_page (Container * c, ogg_page * og)
{
  if (buf_append (c, og->header, og->header_len) == -1) return -1;
  if (buf_append (c, og->body, og->body_len) == -1) return -1;
  return record_page (c, og);
}

static int
feed_spec (ogg_stream_state * st, const Spec * sp)
{
  unsigned char * buf;
  ogg_packet op;

  buf = malloc (sp->bytes ? (size_t)sp->bytes : 1);
  if (buf == NULL) return -1;
  memset (buf, sp->fill, sp->bytes ? (size_t)sp->bytes : 1);

  memset (&op, 0, sizeof (op));
  op.packet = buf;
  op.bytes = sp->bytes;
  op.b_o_s = (sp->ordinal == 0);
  op.e_o_s = sp->eos;
  op.granulepos = sp->granulepos;
  op.packetno = sp->ordinal;

  if (ogg_stream_packetin (st, &op) != 0) {
    free (buf);
    return -1;
  }
  free (buf);
  return 0;
}

/* Flush exactly one page if one is available; return 1 if a page was
 * emitted, 0 otherwise. */
static int
flush_one (Container * c, ogg_stream_state * st)
{
  ogg_page og;
  if (ogg_stream_flush (st, &og) == 0) return 0;
  return emit_page (c, &og) == 0 ? 1 : -1;
}

static int
drain_stream (Container * c, ogg_stream_state * st)
{
  while (flush_one (c, st) == 1)
    ;
  return 0;
}

/*
 * Deliberately interleave the two streams so that packets of one stream
 * stay open across pages of the other.
 */
static int
build_container (Container * c)
{
  ogg_stream_state a, b;
  int r;

  memset (c, 0, sizeof (*c));
  if (ogg_stream_init (&a, SER_A) || ogg_stream_init (&b, SER_B))
    return -1;

  /* BOS pages of both logical streams first. */
  if (feed_spec (&a, &spec_a[0]) || feed_spec (&b, &spec_b[0])) goto fail;
  if (flush_one (c, &a) != 1 || flush_one (c, &b) != 1) goto fail;

  /* Empty + 255-byte + 510-byte packets, flushed together so pages can
   * hold several packets. */
  if (feed_spec (&a, &spec_a[1]) || feed_spec (&a, &spec_a[2]) ||
      feed_spec (&a, &spec_a[3])) goto fail;
  if (drain_stream (c, &a)) goto fail;

  if (feed_spec (&b, &spec_b[1]) || feed_spec (&b, &spec_b[2])) goto fail;
  if (drain_stream (c, &b)) goto fail;

  /* Start the huge A packet, emit only its first page, then put B's big
   * packet and its pages in between: A stays open across B pages. */
  if (feed_spec (&a, &spec_a[4])) goto fail;
  r = flush_one (c, &a);
  if (r != 1) goto fail;

  if (feed_spec (&b, &spec_b[3])) goto fail;
  if (drain_stream (c, &b)) goto fail;   /* B big packet while A open */

  /* Finish A's continuation pages. */
  if (drain_stream (c, &a)) goto fail;

  /* Two small A packets on one page, then the EOS packet. */
  if (feed_spec (&a, &spec_a[5]) || feed_spec (&a, &spec_a[6])) goto fail;
  if (drain_stream (c, &a)) goto fail;
  if (feed_spec (&a, &spec_a[7])) goto fail;
  if (drain_stream (c, &a)) goto fail;

  /* B tail: two packets sharing a page, last one EOS. */
  if (feed_spec (&b, &spec_b[4]) || feed_spec (&b, &spec_b[5])) goto fail;
  if (drain_stream (c, &b)) goto fail;

  ogg_stream_clear (&a);
  ogg_stream_clear (&b);

  /* Sanity: every specified packet was completed exactly once. */
  if (c->ntruth != N_A + N_B) goto fail;
  return 0;

fail:
  ogg_stream_clear (&a);
  ogg_stream_clear (&b);
  return -1;
}

static const Spec *
find_spec (long serial, long ordinal)
{
  if (serial == SER_A) return (ordinal < N_A) ? &spec_a[ordinal] : NULL;
  if (serial == SER_B) return (ordinal < N_B) ? &spec_b[ordinal] : NULL;
  return NULL;
}

/* ------------------------------------------------------------------ */
/* Read capture                                                        */
/* ------------------------------------------------------------------ */

typedef struct {
  Truth recs[MAX_TRUTH];
  int n;
  int stop_after;       /* return STOP_OK after this many callbacks, -1 */
  int page_calls;      /* page callbacks observed */
  int bad;
  long watch_serial;   /* when >=0, record tell() for this serial/ordinal */
  long watch_ordinal;
  oggz_off_t watch_offset;
} Capture;

static void
check_payload (const Spec * sp, ogg_packet * op, int * bad)
{
  long j;
  if (op->bytes != sp->bytes) { *bad = 1; return; }
  for (j = 0; j < op->bytes; j++)
    if (op->packet[j] != sp->fill) { *bad = 1; return; }
}

static int
packet_cb (OGGZ * z, oggz_packet * zp, long serial, void * user)
{
  Capture * cap = (Capture *) user;
  ogg_packet * op = &zp->op;
  Truth * t;
  const Spec * sp;

  (void)z;
  if (cap->n >= MAX_TRUTH) { cap->bad = 1; return OGGZ_STOP_ERR; }

  t = &cap->recs[cap->n++];
  t->serial = serial;
  t->ordinal = op->packetno;
  t->bytes = op->bytes;
  t->granulepos = op->granulepos;
  t->bos = op->b_o_s ? 1 : 0;
  t->eos = op->e_o_s ? 1 : 0;

  sp = find_spec (serial, op->packetno);
  if (sp == NULL) cap->bad = 1;
  else check_payload (sp, op, &cap->bad);

  /* zp->pos.begin_page_offset is the packet's true start even when it
   * spans several pages; oggz_tell() would point at its end page. */
  if (serial == cap->watch_serial && op->packetno == cap->watch_ordinal)
    cap->watch_offset = zp->pos.begin_page_offset;

  if (cap->stop_after >= 0 && cap->n >= cap->stop_after)
    return OGGZ_STOP_OK;
  return OGGZ_CONTINUE;
}

static int
page_cb (OGGZ * z, const ogg_page * og, long serial, void * user)
{
  Capture * cap = (Capture *) user;
  (void)z; (void)og; (void)serial;
  cap->page_calls++;
  return OGGZ_CONTINUE;
}

static void
cap_init (Capture * cap)
{
  memset (cap, 0, sizeof (*cap));
  cap->stop_after = -1;
  cap->watch_serial = -1;
  cap->watch_ordinal = -1;
  cap->watch_offset = -1;
}

/* Drive oggz_read() until EOF, tolerating the STOP_OK handshake: the
 * read immediately after a STOP_OK returns the stop code without
 * invoking a callback, and the following reads continue normally. */
static long
drain_oggz (OGGZ * z)
{
  long n;
  for ( ; ; ) {
    n = oggz_read (z, 256);
    if (n == OGGZ_ERR_STOP_OK)
      continue;
    if (n <= 0)
      break;
  }
  return n;
}

static int
truth_index_of (const Container * c, long serial, long ordinal)
{
  int i;
  for (i = 0; i < c->ntruth; i++)
    if (c->truth[i].serial == serial && c->truth[i].ordinal == ordinal)
      return i;
  return -1;
}

static int
expect_suffix (const Container * c, const Capture * cap, int start)
{
  int i;
  if (cap->bad) return 0;
  if (cap->n != c->ntruth - start) return 0;
  for (i = 0; i < cap->n; i++) {
    const Truth * want = &c->truth[start + i];
    const Truth * got = &cap->recs[i];
    if (want->serial != got->serial ||
        want->ordinal != got->ordinal ||
        want->bytes != got->bytes ||
        want->granulepos != got->granulepos ||
        want->bos != got->bos ||
        want->eos != got->eos)
      return 0;
  }
  return 1;
}

static OGGZ *
open_file (FILE * f)
{
  OGGZ * z = oggz_open_stdio (f, OGGZ_READ);
  if (z != NULL)
    oggz_set_read_callback (z, -1, packet_cb, NULL);
  return z;
}

/* ------------------------------------------------------------------ */
/* Custom memory IO with short reads and counters                      */
/* ------------------------------------------------------------------ */

typedef struct {
  const unsigned char * data;
  long len;
  long pos;
  long read_calls;
  long bytes_read;
  long zero_seeks;
  int short_read;
} MemIO;

static size_t
mem_read (void * handle, void * buf, size_t n)
{
  MemIO * io = (MemIO *) handle;
  size_t avail;
  if (io->pos >= io->len) return 0;
  avail = (size_t)(io->len - io->pos);
  if (io->short_read) {
    size_t cap = 37;                 /* force many small reads */
    if (cap < n) n = cap;
  }
  if (n > avail) n = avail;
  memcpy (buf, io->data + io->pos, n);
  io->pos += (long)n;
  io->read_calls++;
  io->bytes_read += (long)n;
  return n;
}

static int
mem_seek (void * handle, long offset, int whence)
{
  MemIO * io = (MemIO *) handle;
  switch (whence) {
  case SEEK_SET: io->pos = offset; break;
  case SEEK_CUR: io->pos += offset; break;
  case SEEK_END: io->pos = io->len + offset; break;
  default: return -1;
  }
  if (whence == SEEK_SET && offset == 0) io->zero_seeks++;
  return 0;
}

static long
mem_tell (void * handle)
{
  return ((MemIO *) handle)->pos;
}

static OGGZ *
open_mem (MemIO * io, const Container * c, int short_read)
{
  OGGZ * z;
  memset (io, 0, sizeof (*io));
  io->data = c->data;
  io->len = c->len;
  io->short_read = short_read;

  z = oggz_new (OGGZ_READ);
  if (z == NULL) return NULL;
  oggz_io_set_read (z, mem_read, io);
  oggz_io_set_seek (z, mem_seek, io);
  oggz_io_set_tell (z, mem_tell, io);
  oggz_set_read_callback (z, -1, packet_cb, NULL);
  return z;
}

/* ------------------------------------------------------------------ */
/* ordinal group                                                       */
/* ------------------------------------------------------------------ */

static int
case_sequential (void)
{
  Container c;
  OGGZ * z;
  Capture cap;
  FILE * f = tmpfile ();

  TASK_CHECK (f != NULL);
  TASK_CHECK (build_container (&c) == 0);
  fwrite (c.data, 1, (size_t)c.len, f);
  fflush (f); rewind (f);

  z = open_file (f);
  TASK_CHECK (z != NULL);
  cap_init (&cap);
  oggz_set_read_callback (z, -1, packet_cb, &cap);
  TASK_CHECK (drain_oggz (z) == 0);
  TASK_CHECK (!cap.bad);
  TASK_CHECK (cap.n == c.ntruth);
  TASK_CHECK (expect_suffix (&c, &cap, 0));

  oggz_close (z);
  fclose (f);
  free (c.data);
  return 0;
}

static int
case_set_every_ordinal (void)
{
  Container c;
  OGGZ * z;
  FILE * f = tmpfile ();
  long serials[2] = { SER_A, SER_B };
  long totals[2] = { N_A, N_B };
  int t;

  TASK_CHECK (f != NULL);
  TASK_CHECK (build_container (&c) == 0);
  fwrite (c.data, 1, (size_t)c.len, f);
  fflush (f); rewind (f);

  z = open_file (f);
  TASK_CHECK (z != NULL);

  for (t = 0; t < 2; t++) {
    long k;
    for (k = 0; k < totals[t]; k++) {
      Capture cap;
      int start = truth_index_of (&c, serials[t], k);
      TASK_CHECK (start >= 0);
      TASK_CHECK (oggz_seek_packets (z, serials[t], k, SEEK_SET) == k);
      cap_init (&cap);
      oggz_set_read_callback (z, -1, packet_cb, &cap);
      TASK_CHECK (drain_oggz (z) == 0);
      TASK_CHECK (expect_suffix (&c, &cap, start));
    }
  }

  oggz_close (z);
  fclose (f);
  free (c.data);
  return 0;
}

static int
case_end_and_cur (void)
{
  Container c;
  OGGZ * z;
  FILE * f = tmpfile ();
  Capture cap;
  int start;

  TASK_CHECK (f != NULL);
  TASK_CHECK (build_container (&c) == 0);
  fwrite (c.data, 1, (size_t)c.len, f);
  fflush (f); rewind (f);

  z = open_file (f);
  TASK_CHECK (z != NULL);

  /* END -1 is the last packet; END 0 is one past the end and invalid. */
  TASK_CHECK (oggz_seek_packets (z, SER_A, -1, SEEK_END) == N_A - 1);
  TASK_CHECK (oggz_seek_packets (z, SER_A, 0, SEEK_END) == -1);
  TASK_CHECK (oggz_seek_packets (z, SER_A, -N_A, SEEK_END) == 0);
  TASK_CHECK (oggz_seek_packets (z, SER_A, -N_A - 1, SEEK_END) == -1);

  /* Cursor starts at 0; CUR moves relative to it. */
  TASK_CHECK (oggz_seek_packets (z, SER_B, 0, SEEK_SET) == 0);
  TASK_CHECK (oggz_seek_packets (z, SER_B, 3, SEEK_CUR) == 3);
  TASK_CHECK (oggz_seek_packets (z, SER_B, -2, SEEK_CUR) == 1);
  TASK_CHECK (oggz_seek_packets (z, SER_B, -5, SEEK_CUR) == -1);

  /* A successful SET lands exactly on the target packet. */
  TASK_CHECK (oggz_seek_packets (z, SER_A, N_A - 1, SEEK_SET) == N_A - 1);
  start = truth_index_of (&c, SER_A, N_A - 1);
  cap_init (&cap);
  oggz_set_read_callback (z, -1, packet_cb, &cap);
  TASK_CHECK (drain_oggz (z) == 0);
  TASK_CHECK (expect_suffix (&c, &cap, start));
  TASK_CHECK (cap.recs[0].eos);

  oggz_close (z);
  fclose (f);
  free (c.data);
  return 0;
}

static int
case_bos_is_zero (void)
{
  Container c;
  OGGZ * z;
  FILE * f = tmpfile ();
  Capture cap;

  TASK_CHECK (f != NULL);
  TASK_CHECK (build_container (&c) == 0);
  fwrite (c.data, 1, (size_t)c.len, f);
  fflush (f); rewind (f);

  z = open_file (f);
  TASK_CHECK (z != NULL);

  TASK_CHECK (oggz_seek_packets (z, SER_B, 0, SEEK_SET) == 0);
  cap_init (&cap);
  oggz_set_read_callback (z, -1, packet_cb, &cap);
  TASK_CHECK (drain_oggz (z) == 0);
  TASK_CHECK (cap.n > 0);

  /* Delivery follows physical page completion, so an earlier A packet may
   * precede B's BOS; the first B packet delivered must still be B's BOS. */
  {
    int bi = -1, q;
    for (q = 0; q < cap.n; q++)
      if (cap.recs[q].serial == SER_B) { bi = q; break; }
    TASK_CHECK (bi >= 0);
    TASK_CHECK (cap.recs[bi].ordinal == 0);
    TASK_CHECK (cap.recs[bi].bos);
    TASK_CHECK (cap.recs[bi].bytes == spec_b[0].bytes);
  }

  oggz_close (z);
  fclose (f);
  free (c.data);
  return 0;
}

/* ------------------------------------------------------------------ */
/* resume group                                                        */
/* ------------------------------------------------------------------ */

static int
case_stop_ok_resume (void)
{
  Container c;
  OGGZ * z;
  FILE * f = tmpfile ();
  Capture cap1, cap2;
  int start;
  long n;

  TASK_CHECK (f != NULL);
  TASK_CHECK (build_container (&c) == 0);
  fwrite (c.data, 1, (size_t)c.len, f);
  fflush (f); rewind (f);

  z = open_file (f);
  TASK_CHECK (z != NULL);

  TASK_CHECK (oggz_seek_packets (z, SER_A, 5, SEEK_SET) == 5);
  start = truth_index_of (&c, SER_A, 5);
  TASK_CHECK (start >= 0);

  /* STOP_OK after the single target packet. */
  cap_init (&cap1);
  cap1.stop_after = 1;
  oggz_set_read_callback (z, -1, packet_cb, &cap1);
  n = oggz_read (z, 4096);
  TASK_CHECK (n == OGGZ_ERR_STOP_OK || n > 0);
  TASK_CHECK (cap1.n == 1);
  TASK_CHECK (cap1.recs[0].serial == SER_A);
  TASK_CHECK (cap1.recs[0].ordinal == 5);

  /* Drain the rest: no duplicate, no skip. */
  cap_init (&cap2);
  oggz_set_read_callback (z, -1, packet_cb, &cap2);
  TASK_CHECK (drain_oggz (z) == 0);
  TASK_CHECK (!cap2.bad);
  TASK_CHECK (cap1.n + cap2.n == c.ntruth - start);
  TASK_CHECK (cap2.recs[0].serial == c.truth[start + 1].serial);
  TASK_CHECK (cap2.recs[0].ordinal == c.truth[start + 1].ordinal);

  oggz_close (z);
  fclose (f);
  free (c.data);
  return 0;
}

static int
case_eof_backward (void)
{
  Container c;
  OGGZ * z;
  FILE * f = tmpfile ();
  Capture cap;
  int start;

  TASK_CHECK (f != NULL);
  TASK_CHECK (build_container (&c) == 0);
  fwrite (c.data, 1, (size_t)c.len, f);
  fflush (f); rewind (f);

  z = open_file (f);
  TASK_CHECK (z != NULL);
  cap_init (&cap);
  oggz_set_read_callback (z, -1, packet_cb, &cap);
  TASK_CHECK (drain_oggz (z) == 0);           /* reach EOF */
  TASK_CHECK (cap.n == c.ntruth);

  /* Reverse seek after EOF. */
  TASK_CHECK (oggz_seek_packets (z, SER_B, 1, SEEK_SET) == 1);
  start = truth_index_of (&c, SER_B, 1);
  cap_init (&cap);
  oggz_set_read_callback (z, -1, packet_cb, &cap);
  TASK_CHECK (drain_oggz (z) == 0);
  TASK_CHECK (expect_suffix (&c, &cap, start));

  /* All the way back to BOS. */
  TASK_CHECK (oggz_seek_packets (z, SER_A, 0, SEEK_SET) == 0);
  cap_init (&cap);
  oggz_set_read_callback (z, -1, packet_cb, &cap);
  TASK_CHECK (drain_oggz (z) == 0);
  TASK_CHECK (expect_suffix (&c, &cap, 0));

  oggz_close (z);
  fclose (f);
  free (c.data);
  return 0;
}

static int
case_byte_then_packet (void)
{
  Container c;
  OGGZ * z;
  FILE * f = tmpfile ();
  Capture cap;
  oggz_off_t anchor;
  int i;

  TASK_CHECK (f != NULL);
  TASK_CHECK (build_container (&c) == 0);
  fwrite (c.data, 1, (size_t)c.len, f);
  fflush (f); rewind (f);

  z = open_file (f);
  TASK_CHECK (z != NULL);

  /* Ordinary byte seek back to the start: relative cursors must be 0. */
  TASK_CHECK (oggz_seek (z, 0, SEEK_SET) == 0);
  TASK_CHECK (oggz_seek_packets (z, SER_A, 0, SEEK_CUR) == 0);
  TASK_CHECK (oggz_seek_packets (z, SER_B, 0, SEEK_CUR) == 0);

  /* Read the whole file once, capturing A4's begin-page offset from the
   * position info attached to its oggz_packet. */
  cap_init (&cap);
  cap.watch_serial = SER_A;
  cap.watch_ordinal = 4;
  oggz_set_read_callback (z, -1, packet_cb, &cap);
  TASK_CHECK (drain_oggz (z) == 0);
  anchor = cap.watch_offset;
  TASK_CHECK (anchor >= 0);

  /* Byte seek there: the relative cursor must already point at A4,
   * before any further reading occurs. */
  TASK_CHECK (oggz_seek (z, anchor, SEEK_SET) == anchor);
  TASK_CHECK (oggz_seek_packets (z, SER_A, 0, SEEK_CUR) == 4);

  /* And the suffix delivered afterwards really starts with A4. */
  cap_init (&cap);
  oggz_set_read_callback (z, -1, packet_cb, &cap);
  TASK_CHECK (drain_oggz (z) == 0);
  for (i = 0; i < cap.n; i++) {
    if (cap.recs[i].serial == SER_A) break;
  }
  TASK_CHECK (i < cap.n);
  TASK_CHECK (cap.recs[i].ordinal == 4);

  oggz_close (z);
  fclose (f);
  free (c.data);
  return 0;
}

static ogg_int64_t
linear_metric (OGGZ * z, long serial, ogg_int64_t granulepos, void * user)
{
  (void)z; (void)serial; (void)user;
  return granulepos;
}

static int
case_time_then_packet (void)
{
  Container c;
  OGGZ * z;
  FILE * f = tmpfile ();
  Capture cap;

  TASK_CHECK (f != NULL);
  TASK_CHECK (build_container (&c) == 0);
  fwrite (c.data, 1, (size_t)c.len, f);
  fflush (f); rewind (f);

  z = open_file (f);
  TASK_CHECK (z != NULL);

  /* Read BOS pages so the streams exist, then install a linear metric. */
  cap_init (&cap);
  cap.stop_after = 2;
  oggz_set_read_callback (z, -1, packet_cb, &cap);
  while (oggz_read (z, 256) > 0 && cap.n < 2)
    ;
  TASK_CHECK (oggz_set_metric (z, SER_A, linear_metric, NULL) == 0);
  TASK_CHECK (oggz_set_metric (z, SER_B, linear_metric, NULL) == 0);

  /* Read a data packet so the read position moves past the BOS pages;
   * the unit-0 time seek below then performs a real reset rather than a
   * no-op. */
  cap_init (&cap);
  cap.stop_after = 3;
  oggz_set_read_callback (z, -1, packet_cb, &cap);
  {
    long n = 0;
    while (cap.n < 3) {
      n = oggz_read (z, 256);
      if (n == OGGZ_ERR_STOP_OK)
        continue;
      if (n <= 0)
        break;
    }
  }
  TASK_CHECK (cap.n == 3);
  TASK_CHECK (oggz_tell (z) > 0);

  /*
   * An ordinary time seek to unit 0 takes the deterministic reset path
   * (no ratio search). Afterwards every per-stream packet cursor must be
   * rebuilt to 0; this is the packet-seek guarantee under test, not the
   * pre-existing BOS re-delivery semantics of oggz_seek_units().
   */
  TASK_CHECK (oggz_seek_units (z, 0, SEEK_SET) == 0);
  {
    long ca = oggz_seek_packets (z, SER_A, 0, SEEK_CUR);
    long cb = oggz_seek_packets (z, SER_B, 0, SEEK_CUR);
    TASK_CHECK (ca == 0);
    TASK_CHECK (cb == 0);
  }

  /* A second repositioning (byte seek back to offset 0) rebuilds the
   * cursors again even though the time unit was already zero. */
  TASK_CHECK (oggz_seek (z, 0, SEEK_SET) == 0);
  {
    long ca2 = oggz_seek_packets (z, SER_A, 0, SEEK_CUR);
    long cb2 = oggz_seek_packets (z, SER_B, 0, SEEK_CUR);
    TASK_CHECK (ca2 == 0);
    TASK_CHECK (cb2 == 0);
  }

  oggz_close (z);
  fclose (f);
  free (c.data);
  return 0;
}

static int
case_repeated_seek_no_rescan (void)
{
  Container c;
  MemIO io;
  OGGZ * z;
  long zero_after_first, bytes_after_first;
  Capture cap;

  TASK_CHECK (build_container (&c) == 0);
  z = open_mem (&io, &c, 1);
  TASK_CHECK (z != NULL);

  /* First seek builds the full index with one scan from offset 0. */
  TASK_CHECK (oggz_seek_packets (z, SER_A, 2, SEEK_SET) == 2);
  TASK_CHECK (io.zero_seeks >= 1);
  zero_after_first = io.zero_seeks;
  bytes_after_first = io.bytes_read;

  /*
   * Further seeks must never re-scan the whole container from the start:
   * no additional offset-0 seeks, and the data read stays within a small
   * bounded window around each target (a full scan reads every byte).
   */
  TASK_CHECK (oggz_seek_packets (z, SER_B, 3, SEEK_SET) == 3);
  TASK_CHECK (oggz_seek_packets (z, SER_A, 6, SEEK_SET) == 6);
  TASK_CHECK (oggz_seek_packets (z, SER_B, 0, SEEK_SET) == 0);
  TASK_CHECK (io.zero_seeks == zero_after_first);
  TASK_CHECK (io.bytes_read - bytes_after_first < c.len);

  /* And delivery remains correct through the short-read source. */
  cap_init (&cap);
  oggz_set_read_callback (z, -1, packet_cb, &cap);
  TASK_CHECK (drain_oggz (z) == 0);
  TASK_CHECK (expect_suffix (&c, &cap,
                             truth_index_of (&c, SER_B, 0)));

  oggz_close (z);
  free (c.data);
  return 0;
}

/* ------------------------------------------------------------------ */
/* interleave group                                                    */
/* ------------------------------------------------------------------ */

static int
case_open_packet_other_track (void)
{
  Container c;
  OGGZ * z;
  FILE * f = tmpfile ();
  Capture cap;
  int start, i;
  int saw_open_whole = 0;

  TASK_CHECK (f != NULL);
  TASK_CHECK (build_container (&c) == 0);
  fwrite (c.data, 1, (size_t)c.len, f);
  fflush (f); rewind (f);

  z = open_file (f);
  TASK_CHECK (z != NULL);

  /* A4 is the huge packet left open across B's big packet. Seek
   * directly to it: the pages of B that sit inside its span must be
   * replayed silently, and A4 itself is then delivered whole. */
  TASK_CHECK (oggz_seek_packets (z, SER_A, 4, SEEK_SET) == 4);
  start = truth_index_of (&c, SER_A, 4);
  TASK_CHECK (start >= 0);

  cap_init (&cap);
  oggz_set_read_callback (z, -1, packet_cb, &cap);
  TASK_CHECK (drain_oggz (z) == 0);
  TASK_CHECK (expect_suffix (&c, &cap, start));
  TASK_CHECK (cap.recs[0].serial == SER_A);
  TASK_CHECK (cap.recs[0].ordinal == 4);
  TASK_CHECK (cap.recs[0].bytes == spec_a[4].bytes);
  saw_open_whole = 1;
  TASK_CHECK (saw_open_whole);

  oggz_close (z);
  fclose (f);
  free (c.data);
  return 0;
}

static int
case_same_page_order (void)
{
  Container c;
  OGGZ * z;
  FILE * f = tmpfile ();
  Capture cap;
  int start;

  TASK_CHECK (f != NULL);
  TASK_CHECK (build_container (&c) == 0);
  fwrite (c.data, 1, (size_t)c.len, f);
  fflush (f); rewind (f);

  z = open_file (f);
  TASK_CHECK (z != NULL);

  /* Packets A5 and A6 share a page; seek to A5 and confirm both arrive,
   * in segment order, with the EOS packet after them. */
  TASK_CHECK (oggz_seek_packets (z, SER_A, 5, SEEK_SET) == 5);
  start = truth_index_of (&c, SER_A, 5);
  cap_init (&cap);
  oggz_set_read_callback (z, -1, packet_cb, &cap);
  TASK_CHECK (drain_oggz (z) == 0);
  TASK_CHECK (expect_suffix (&c, &cap, start));
  TASK_CHECK (cap.recs[0].ordinal == 5);
  TASK_CHECK (cap.recs[1].ordinal == 6);

  oggz_close (z);
  fclose (f);
  free (c.data);
  return 0;
}

static int
case_huge_and_empty (void)
{
  Container c;
  OGGZ * z;
  FILE * f = tmpfile ();
  Capture cap;
  int start;

  TASK_CHECK (f != NULL);
  TASK_CHECK (build_container (&c) == 0);
  fwrite (c.data, 1, (size_t)c.len, f);
  fflush (f); rewind (f);

  z = open_file (f);
  TASK_CHECK (z != NULL);

  /* Seek directly to the huge packet spanning many pages. */
  TASK_CHECK (oggz_seek_packets (z, SER_A, 4, SEEK_SET) == 4);
  start = truth_index_of (&c, SER_A, 4);
  cap_init (&cap);
  oggz_set_read_callback (z, -1, packet_cb, &cap);
  TASK_CHECK (drain_oggz (z) == 0);
  TASK_CHECK (expect_suffix (&c, &cap, start));
  TASK_CHECK (cap.recs[0].bytes == spec_a[4].bytes);

  /* And to an empty packet on the other stream. */
  TASK_CHECK (oggz_seek_packets (z, SER_B, 1, SEEK_SET) == 1);
  start = truth_index_of (&c, SER_B, 1);
  cap_init (&cap);
  oggz_set_read_callback (z, -1, packet_cb, &cap);
  TASK_CHECK (drain_oggz (z) == 0);
  TASK_CHECK (expect_suffix (&c, &cap, start));
  TASK_CHECK (cap.recs[0].bytes == 0);

  oggz_close (z);
  fclose (f);
  free (c.data);
  return 0;
}

static int
case_short_read_io (void)
{
  Container c;
  MemIO io;
  OGGZ * z;
  Capture cap;
  int start;

  TASK_CHECK (build_container (&c) == 0);
  z = open_mem (&io, &c, 1);
  TASK_CHECK (z != NULL);

  TASK_CHECK (oggz_seek_packets (z, SER_A, N_A - 1, SEEK_SET)
              == N_A - 1);
  start = truth_index_of (&c, SER_A, N_A - 1);
  cap_init (&cap);
  oggz_set_read_callback (z, -1, packet_cb, &cap);
  TASK_CHECK (drain_oggz (z) == 0);
  TASK_CHECK (expect_suffix (&c, &cap, start));
  TASK_CHECK (io.read_calls > c.len / 64);  /* reads really were short */

  oggz_close (z);
  free (c.data);
  return 0;
}

/* ------------------------------------------------------------------ */
/* reject group                                                        */
/* ------------------------------------------------------------------ */

static int
case_bad_arguments (void)
{
  Container c;
  OGGZ * z, * zw;
  FILE * f = tmpfile ();

  TASK_CHECK (f != NULL);
  TASK_CHECK (build_container (&c) == 0);
  fwrite (c.data, 1, (size_t)c.len, f);
  fflush (f); rewind (f);

  z = open_file (f);
  TASK_CHECK (z != NULL);

  TASK_CHECK (oggz_seek_packets (z, 999999, 0, SEEK_SET) == -1); /* serial */
  TASK_CHECK (oggz_seek_packets (z, SER_A, N_A, SEEK_SET) == -1);
  TASK_CHECK (oggz_seek_packets (z, SER_A, -1, SEEK_SET) == -1);
  TASK_CHECK (oggz_seek_packets (z, SER_A, 1, 9999) == -1);    /* whence */
  TASK_CHECK (oggz_seek_packets (z, SER_A, 1, SEEK_END) == -1);
  TASK_CHECK (oggz_seek_packets (z, SER_B, N_B + 100, SEEK_CUR) == -1);

  zw = oggz_new (OGGZ_WRITE);
  TASK_CHECK (zw != NULL);
  TASK_CHECK (oggz_seek_packets (zw, SER_A, 0, SEEK_SET) == -1);
  oggz_close (zw);

  oggz_close (z);
  fclose (f);
  free (c.data);
  return 0;
}

static int
case_no_seek_io (void)
{
  Container c;
  OGGZ * z;
  MemIO io;

  TASK_CHECK (build_container (&c) == 0);

  memset (&io, 0, sizeof (io));
  io.data = c.data;
  io.len = c.len;

  z = oggz_new (OGGZ_READ);
  TASK_CHECK (z != NULL);
  TASK_CHECK (oggz_io_set_read (z, mem_read, &io) == 0);
  /* No seek/tell registered: packet seeking must be refused. */
  TASK_CHECK (oggz_seek_packets (z, SER_A, 0, SEEK_SET) == -1);

  oggz_close (z);
  free (c.data);
  return 0;
}

static int
case_reject_keeps_position (void)
{
  Container c;
  OGGZ * z;
  FILE * f = tmpfile ();
  Capture cap_before, cap_after;
  Truth expected;

  TASK_CHECK (f != NULL);
  TASK_CHECK (build_container (&c) == 0);
  fwrite (c.data, 1, (size_t)c.len, f);
  fflush (f); rewind (f);

  z = open_file (f);
  TASK_CHECK (z != NULL);

  /* Establish a position partway through, with data pre-read. */
  cap_init (&cap_before);
  cap_before.stop_after = 4;
  oggz_set_read_callback (z, -1, packet_cb, &cap_before);
  while (oggz_read (z, 4096) > 0 && cap_before.n < 4) ;
  TASK_CHECK (cap_before.n == 4);
  expected = c.truth[4];   /* next packet that must be delivered */

  /* A battery of rejected requests. */
  TASK_CHECK (oggz_seek_packets (z, 999999, 0, SEEK_SET) == -1);
  TASK_CHECK (oggz_seek_packets (z, SER_A, 1 << 20, SEEK_SET) == -1);
  TASK_CHECK (oggz_seek_packets (z, SER_A, 1, 4242) == -1);

  /* Reading resumes exactly where it left off. */
  cap_init (&cap_after);
  oggz_set_read_callback (z, -1, packet_cb, &cap_after);
  TASK_CHECK (drain_oggz (z) == 0);
  if (cap_after.bad) {
    int q;
    fprintf (stderr, "DBG keep-pos n=%d expected s%ld o%ld b%ld\n",
             cap_after.n, expected.serial, expected.ordinal, expected.bytes);
    for (q = 0; q < cap_after.n && q < 8; q++)
      fprintf (stderr, "DBG  got s%ld o%ld b%ld\n",
               cap_after.recs[q].serial, cap_after.recs[q].ordinal,
               cap_after.recs[q].bytes);
  }
  TASK_CHECK (!cap_after.bad);
  TASK_CHECK (cap_after.n == c.ntruth - 4);
  TASK_CHECK (cap_after.recs[0].serial == expected.serial);
  TASK_CHECK (cap_after.recs[0].ordinal == expected.ordinal);
  TASK_CHECK (cap_after.recs[0].bytes == expected.bytes);

  oggz_close (z);
  fclose (f);
  free (c.data);
  return 0;
}

static int
case_independent_handles (void)
{
  Container c;
  OGGZ * z1, * z2;
  FILE * f1, * f2;
  Capture cap1, cap2;
  int start;

  TASK_CHECK (build_container (&c) == 0);

  f1 = tmpfile ();
  f2 = tmpfile ();
  TASK_CHECK (f1 != NULL && f2 != NULL);
  fwrite (c.data, 1, (size_t)c.len, f1);
  fwrite (c.data, 1, (size_t)c.len, f2);
  fflush (f1); rewind (f1);
  fflush (f2); rewind (f2);

  z1 = open_file (f1);
  z2 = open_file (f2);
  TASK_CHECK (z1 != NULL && z2 != NULL);

  /* Seek the first handle deep into A. */
  TASK_CHECK (oggz_seek_packets (z1, SER_A, 6, SEEK_SET) == 6);

  /* The second handle is untouched and still starts at BOS. */
  TASK_CHECK (oggz_seek_packets (z2, SER_A, 0, SEEK_CUR) == 0);
  TASK_CHECK (oggz_seek_packets (z2, SER_B, 0, SEEK_CUR) == 0);

  cap_init (&cap2);
  oggz_set_read_callback (z2, -1, packet_cb, &cap2);
  TASK_CHECK (drain_oggz (z2) == 0);
  if (!expect_suffix (&c, &cap2, 0)) {
    int q;
    fprintf (stderr, "DBG indep n=%d ntruth=%d\n", cap2.n, c.ntruth);
    for (q = 0; q < cap2.n && q < 8; q++)
      fprintf (stderr, "DBG  s%ld o%ld b%ld\n", cap2.recs[q].serial,
               cap2.recs[q].ordinal, cap2.recs[q].bytes);
  }
  TASK_CHECK (expect_suffix (&c, &cap2, 0));

  /* First handle still lands on its own target. */
  start = truth_index_of (&c, SER_A, 6);
  cap_init (&cap1);
  oggz_set_read_callback (z1, -1, packet_cb, &cap1);
  TASK_CHECK (drain_oggz (z1) == 0);
  TASK_CHECK (expect_suffix (&c, &cap1, start));

  oggz_close (z1);
  oggz_close (z2);
  fclose (f1);
  fclose (f2);
  free (c.data);
  return 0;
}

static int
case_no_callbacks_during_seek (void)
{
  Container c;
  OGGZ * z;
  FILE * f = tmpfile ();
  Capture cap;

  TASK_CHECK (f != NULL);
  TASK_CHECK (build_container (&c) == 0);
  fwrite (c.data, 1, (size_t)c.len, f);
  fflush (f); rewind (f);

  z = open_file (f);
  TASK_CHECK (z != NULL);
  cap_init (&cap);
  oggz_set_read_callback (z, -1, packet_cb, &cap);
  oggz_set_read_page (z, -1, page_cb, &cap);

  TASK_CHECK (oggz_seek_packets (z, SER_B, 4, SEEK_SET) == 4);
  /* Positioning must invoke neither callback. */
  TASK_CHECK (cap.n == 0);
  TASK_CHECK (cap.page_calls == 0);

  /* Afterwards packet delivery resumes through the normal callback. */
  TASK_CHECK (drain_oggz (z) == 0);
  TASK_CHECK (cap.n > 0);

  oggz_close (z);
  fclose (f);
  free (c.data);
  return 0;
}

/* ------------------------------------------------------------------ */
/* Registration                                                        */
/* ------------------------------------------------------------------ */

const struct task_case task_cases[] = {
  { "ordinal", "sequential",        case_sequential },
  { "ordinal", "set_every_ordinal", case_set_every_ordinal },
  { "ordinal", "end_and_cur",       case_end_and_cur },
  { "ordinal", "bos_is_zero",       case_bos_is_zero },

  { "resume", "stop_ok_resume",       case_stop_ok_resume },
  { "resume", "eof_backward",         case_eof_backward },
  { "resume", "byte_then_packet",     case_byte_then_packet },
  { "resume", "time_then_packet",     case_time_then_packet },
  { "resume", "repeated_no_rescan",   case_repeated_seek_no_rescan },

  { "interleave", "open_packet_other_track", case_open_packet_other_track },
  { "interleave", "same_page_order",         case_same_page_order },
  { "interleave", "huge_and_empty",          case_huge_and_empty },
  { "interleave", "short_read_io",           case_short_read_io },

  { "reject", "bad_arguments",          case_bad_arguments },
  { "reject", "no_seek_io",             case_no_seek_io },
  { "reject", "reject_keeps_position",  case_reject_keeps_position },
  { "reject", "independent_handles",    case_independent_handles },
  { "reject", "no_callbacks_during_seek", case_no_callbacks_during_seek },
};

const size_t task_case_count =
  sizeof (task_cases) / sizeof (task_cases[0]);
