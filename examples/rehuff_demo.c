/********************************************************************
 * examples/rehuff_demo.c
 *
 * End-to-end demonstration of the direct Theora Huffman-table
 * rewriter (include/theora/rehuff.h):
 *
 *   1. Encode a short 4:2:0 clip with moving content using the stock
 *      libtheora encoder (at least three frames with motion).
 *   2. Build a second, genuinely different set of 80 complete
 *      Huffman codebooks and migrate every compressed data packet with
 *      th_rehuff_packetin(); the replacement setup packet is produced
 *      by th_rehuff_headerout().  No pixel planes are decoded or
 *      re-encoded on the rewrite path.
 *   3. Mux the identification/comment headers (kept unchanged), the
 *      replacement setup and the rewritten data packets into an Ogg
 *      Theora file with libogg.
 *   4. Demux and decode the written file with the normal decoder and
 *      compare every plane of every frame and every granule position
 *      against a decode of the original stream.
 *
 * Usage: rehuff_demo <output.ogv>
 *
 * On success prints exactly one line:
 *   REHUFF_DEMO frames=<N> changed=<M>
 * and exits 0; any mismatch or failure exits non-zero.
 ********************************************************************/

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

#include <ogg/ogg.h>
#include "theora/rehuff.h"
#include "theora/theoraenc.h"
#include "theora/theoradec.h"



/*Builds 80 complete prefix codebooks (32 symbols each) via deterministic
  tree splitting and canonical code assignment.  The resulting tables
  have varied code lengths (including long codes) and are accepted by
  th_rehuff_alloc().*/
static void make_books(th_huff_code book[80][32], unsigned seed) {
  unsigned r = seed * 2654435761u + 1u;
  int t, i;
  for (t = 0; t < 80; t++) {
    int depth[32], ord[32], n = 2;
    depth[0] = 1; depth[1] = 1;
    r = r * 1103515245u + 12345u;
    for (i = 0; i < 30; i++) {
      int pick = (int)(r % (unsigned)n), k, mx = 0;
      r = r * 1103515245u + 12345u;
      if (r % 3) {
        for (k = 0; k < n; k++) if (depth[k] > mx) mx = depth[k];
        for (k = 0; k < n; k++) if (depth[k] == mx) { pick = k; break; }
      }
      depth[pick]++;
      depth[n] = depth[pick];
      n++;
    }
    for (i = 0; i < 32; i++) ord[i] = i;
    for (i = 0; i < 31; i++)
      for (int j = i + 1; j < 32; j++)
        if (depth[ord[j]] < depth[ord[i]] ||
            (depth[ord[j]] == depth[ord[i]] && ord[j] < ord[i])) {
          int tmp = ord[i]; ord[i] = ord[j]; ord[j] = tmp;
        }
    {
      unsigned code = 0;
      int prev = depth[ord[0]];
      for (i = 0; i < 32; i++) {
        int sym = ord[i], len = depth[sym];
        if (i > 0) code = (code + 1) << (len - prev);
        book[t][sym].pattern = (ogg_uint32_t)code;
        book[t][sym].nbits = len;
        prev = len;
      }
    }
  }
}

typedef struct {
  unsigned char *data;
  long           bytes;
  ogg_packet     meta;
} packet_copy;

typedef struct {
  unsigned char **plane;   /*3 top-down planes per frame*/
  size_t         psize[3];
  ogg_int64_t    *gran;
  int             n;
} frames;

static void frames_free(frames *f) {
  int i;
  if (!f) return;
  if (f->plane) {
    int nplanes = f->n * 3;
    for (i = 0; i < nplanes; i++) free(f->plane[i]);
    free(f->plane);
  }
  free(f->gran);
  memset(f, 0, sizeof(*f));
}

/*Copies one decoded frame into tightly packed top-down plane buffers.*/
static int capture_frame(th_dec_ctx *d, frames *f) {
  th_ycbcr_buffer img;
  ogg_int64_t g = 0;
  int pl;
  if (th_decode_ycbcr_out(d, img) != 0) return -1;
  if (!f->plane) {
    f->plane = (unsigned char **)calloc(3 * 64, sizeof(unsigned char *));
    f->gran = (ogg_int64_t *)calloc(64, sizeof(ogg_int64_t));
    if (!f->plane || !f->gran) return -1;
  }
  if (f->n >= 64) return -1;
  f->gran[f->n] = g;
  for (pl = 0; pl < 3; pl++) {
    size_t sz = (size_t)img[pl].width * (size_t)img[pl].height;
    unsigned char *buf = (unsigned char *)malloc(sz ? sz : 1);
    int row;
    if (!buf) return -1;
    for (row = 0; row < img[pl].height; row++)
      memcpy(buf + (size_t)row * img[pl].width,
             img[pl].data + (ptrdiff_t)row * img[pl].stride,
             (size_t)img[pl].width);
    f->plane[(size_t)f->n * 3 + pl] = buf;
    f->psize[pl] = sz;
  }
  f->n++;
  return 0;
}

/*Feeds one Ogg packet to a Theora decoder being assembled.  Header
  packets drive th_decode_headerin(); once the setup arrives the decoder
  is allocated.  Data packets are decoded and frames captured.*/
typedef struct {
  th_info        info;
  th_comment     comment;
  th_setup_info *setup;
  th_dec_ctx    *dec;
  frames         frames;
  int            headers;
} demo_decoder;

static int demo_decoder_feed(demo_decoder *dd, ogg_packet *op) {
  if (th_packet_isheader(op)) {
    int r = th_decode_headerin(&dd->info, &dd->comment, &dd->setup, op);
    if (r < 0) return r;
    dd->headers++;
    if (dd->headers == 3) {
      int pp = 0;
      dd->dec = th_decode_alloc(&dd->info, dd->setup);
      th_setup_free(dd->setup);
      dd->setup = NULL;
      if (!dd->dec) return -1;
      th_decode_ctl(dd->dec, TH_DECCTL_SET_PPLEVEL, &pp, sizeof(pp));
    }
    return 0;
  }
  if (!dd->dec) return -1;
  {
    ogg_int64_t g = 0;
    int r = th_decode_packetin(dd->dec, op, &g);
    if (r < 0) return r;
    /*th_decode_packetin reports the granule via the pointer; capture it
      by temporarily using the decoder's last value through the call.*/
    if (capture_frame(dd->dec, &dd->frames) != 0) return -1;
    dd->frames.gran[dd->frames.n - 1] = g;
  }
  return 0;
}

static void demo_decoder_free(demo_decoder *dd) {
  if (dd->dec) th_decode_free(dd->dec);
  th_info_clear(&dd->info);
  th_comment_clear(&dd->comment);
  if (dd->setup) th_setup_free(dd->setup);
  frames_free(&dd->frames);
}

static int frames_equal(const frames *a, const frames *b) {
  int i, pl;
  if (a->n != b->n || a->n == 0) return 0;
  for (i = 0; i < a->n; i++) {
    if (a->gran[i] != b->gran[i]) return 0;
    for (pl = 0; pl < 3; pl++) {
      size_t sz = a->psize[pl];
      if (b->psize[pl] != sz) return 0;
      if (memcmp(a->plane[(size_t)i * 3 + pl],
                 b->plane[(size_t)i * 3 + pl], sz) != 0)
        return 0;
    }
  }
  return 1;
}

/*Writes all pages produced by the stream to f.*/
static int drain_pages(ogg_stream_state *os, FILE *f, int flush) {
  ogg_page og;
  int r;
  for (;;) {
    r = flush ? ogg_stream_flush(os, &og) : ogg_stream_pageout(os, &og);
    if (r <= 0) break;
    if (fwrite(og.header, 1, (size_t)og.header_len, f) != (size_t)og.header_len ||
        fwrite(og.body, 1, (size_t)og.body_len, f) != (size_t)og.body_len)
      return -1;
  }
  return 0;
}

int main(int argc, char **argv) {
  const char *outpath = argc > 1 ? argv[1] : "rehuff-demo.ogv";
  enum { W = 160, H = 128, NFRAMES = 12 };
  th_info info, dinfo;
  th_comment comment, dcomment;
  th_setup_info *setup = NULL;
  th_enc_ctx *enc;
  ogg_packet p;
  packet_copy hdr[3];
  packet_copy *orig = NULL;
  packet_copy *migrated = NULL;
  int norig = 0, i, changed = 0, rc = 1;
  th_huff_code books[80][32];
  th_rehuff_ctx *cx = NULL;
  ogg_packet setup_pkt;
  unsigned char *setup_bytes = NULL;
  size_t setup_len = 0;
  FILE *f = NULL;
  ogg_stream_state os;
  int os_init = 0;
  demo_decoder refdec;
  demo_decoder readdec;
  ogg_sync_state oy;
  int sync_init = 0;
  memset(&refdec, 0, sizeof(refdec));
  memset(&readdec, 0, sizeof(readdec));
  memset(hdr, 0, sizeof(hdr));

  make_books(books, 0x4E485546u);

  /*---- 1. Encode a motion-rich clip and capture the packets. ----*/
  th_info_init(&info);
  th_comment_init(&comment);
  th_info_init(&dinfo);
  th_comment_init(&dcomment);
  info.frame_width = info.pic_width = W;
  info.frame_height = info.pic_height = H;
  info.fps_numerator = 25; info.fps_denominator = 1;
  info.aspect_numerator = 1; info.aspect_denominator = 1;
  info.pixel_fmt = TH_PF_420;
  info.quality = 30;
  info.keyframe_granule_shift = 6;
  enc = th_encode_alloc(&info);
  if (!enc) { fprintf(stderr, "REHUFF_DEMO: encoder alloc failed\n"); goto out; }

  while (th_encode_flushheader(enc, &comment, &p) > 0) {
    int idx = -1;
    for (i = 0; i < 3; i++) if (hdr[i].data == NULL) { idx = i; break; }
    if (idx < 0) { fprintf(stderr, "REHUFF_DEMO: too many headers\n"); goto out; }
    hdr[idx].data = (unsigned char *)malloc((size_t)p.bytes);
    if (!hdr[idx].data) goto out;
    memcpy(hdr[idx].data, p.packet, (size_t)p.bytes);
    hdr[idx].bytes = p.bytes;
    hdr[idx].meta = p;
    hdr[idx].meta.packet = hdr[idx].data;
    if (th_decode_headerin(&dinfo, &dcomment, &setup, &p) < 0) {
      fprintf(stderr, "REHUFF_DEMO: header decode failed\n"); goto out;
    }
  }
  orig = (packet_copy *)calloc((size_t)(NFRAMES + 2), sizeof(packet_copy));
  if (!orig) goto out;

  {
    unsigned char *y = (unsigned char *)malloc((size_t)W * H);
    unsigned char *cb = (unsigned char *)malloc((size_t)(W / 2) * (H / 2));
    unsigned char *cr = (unsigned char *)malloc((size_t)(W / 2) * (H / 2));
    th_ycbcr_buffer in;
    int f, px;
    if (!y || !cb || !cr) { free(y); free(cb); free(cr); goto out; }
    in[0] = (th_img_plane){ W, H, W, y };
    in[1] = (th_img_plane){ W / 2, H / 2, W / 2, cb };
    in[2] = (th_img_plane){ W / 2, H / 2, W / 2, cr };
    for (f = 0; f < NFRAMES; f++) {
      /*A moving bright block plus a drifting gradient guarantees real
        inter prediction and motion vectors.*/
      int bx = 12 + (f * 7) % (W - 40);
      int by = 10 + (f * 5) % (H - 40);
      for (px = 0; px < W * H; px++) {
        int x = px % W, yy = px / W;
        int v = 36 + ((x / 16) + (yy / 16)) * 12 + ((x + f * 4) % 21);
        if (x >= bx && x < bx + 24 && yy >= by && yy < by + 20) v = 235;
        y[px] = (unsigned char)(v > 255 ? 255 : v);
      }
      for (px = 0; px < (W / 2) * (H / 2); px++) {
        int x = px % (W / 2), yy = px / (W / 2);
        cb[px] = (unsigned char)(90 + (x + yy + f * 2) % 40);
        cr[px] = (unsigned char)(160 - (x * 2 + yy + f) % 40);
      }
      if (th_encode_ycbcr_in(enc, in) != 0) {
        fprintf(stderr, "REHUFF_DEMO: ycbcr in failed\n"); free(y); free(cb); free(cr); goto out;
      }
      for (;;) {
        int r = th_encode_packetout(enc, f == NFRAMES - 1, &p);
        if (r <= 0) break;
        if (norig >= NFRAMES + 2) { free(y); free(cb); free(cr); goto out; }
        orig[norig].data = (unsigned char *)malloc((size_t)p.bytes ? (size_t)p.bytes : 1);
        if (!orig[norig].data) { free(y); free(cb); free(cr); goto out; }
        if (p.bytes > 0) memcpy(orig[norig].data, p.packet, (size_t)p.bytes);
        orig[norig].bytes = p.bytes;
        orig[norig].meta = p;
        orig[norig].meta.packet = orig[norig].data;
        norig++;
      }
    }
    free(y); free(cb); free(cr);
  }
  th_encode_free(enc); enc = NULL;
  if (norig < 3) { fprintf(stderr, "REHUFF_DEMO: need >=3 frames\n"); goto out; }

  /*---- 2. Migrate to the target codebooks. ----*/
  cx = th_rehuff_alloc(&dinfo, setup, books);
  if (!cx) { fprintf(stderr, "REHUFF_DEMO: alloc failed\n"); goto out; }
  if (th_rehuff_headerout(cx, &setup_pkt) != 0) {
    fprintf(stderr, "REHUFF_DEMO: headerout failed\n"); goto out;
  }
  setup_len = (size_t)setup_pkt.bytes;
  setup_bytes = (unsigned char *)malloc(setup_len);
  if (!setup_bytes) goto out;
  memcpy(setup_bytes, setup_pkt.packet, setup_len);

  migrated = (packet_copy *)calloc((size_t)norig, sizeof(packet_copy));
  if (!migrated) goto out;
  for (i = 0; i < norig; i++) {
    ogg_packet inp = orig[i].meta, outp;
    int r = th_rehuff_packetin(cx, &inp, &outp);
    if (r != 0) { fprintf(stderr, "REHUFF_DEMO: packetin %d failed %d\n", i, r); goto out; }
    migrated[i].data = (unsigned char *)malloc((size_t)outp.bytes ? (size_t)outp.bytes : 1);
    if (!migrated[i].data) goto out;
    if (outp.bytes > 0) memcpy(migrated[i].data, outp.packet, (size_t)outp.bytes);
    migrated[i].bytes = outp.bytes;
    migrated[i].meta = outp;
    migrated[i].meta.packet = migrated[i].data;
    if (outp.bytes != orig[i].bytes ||
        memcmp(migrated[i].data, orig[i].data, (size_t)orig[i].bytes) != 0)
      changed++;
  }
  if (changed == 0) { fprintf(stderr, "REHUFF_DEMO: no packet changed\n"); goto out; }
  th_rehuff_free(cx); cx = NULL;
  th_setup_free(setup); setup = NULL;

  /*---- 3. Mux the migrated stream into the output Ogg file. ----*/
  f = fopen(outpath, "wb");
  if (!f) { fprintf(stderr, "REHUFF_DEMO: cannot open %s\n", outpath); goto out; }
  if (ogg_stream_init(&os, 0x4E455248) != 0) {
    fprintf(stderr, "REHUFF_DEMO: ogg_stream_init failed\n"); goto out;
  }
  os_init = 1;
  {
    ogg_packet op;
    /*Identification header (unchanged, BOS).*/
    op = hdr[0].meta; op.packet = hdr[0].data; op.bytes = hdr[0].bytes;
    op.b_o_s = 1; op.e_o_s = 0; op.granulepos = 0; op.packetno = 0;
    if (ogg_stream_packetin(&os, &op) != 0) goto out;
    if (drain_pages(&os, f, 0) != 0) goto out;
    /*Comment header (unchanged).*/
    op = hdr[1].meta; op.packet = hdr[1].data; op.bytes = hdr[1].bytes;
    op.b_o_s = 0; op.e_o_s = 0; op.granulepos = 0; op.packetno = 1;
    if (ogg_stream_packetin(&os, &op) != 0) goto out;
    if (drain_pages(&os, f, 0) != 0) goto out;
    /*Replacement setup header.*/
    memset(&op, 0, sizeof(op));
    op.packet = setup_bytes; op.bytes = (long)setup_len;
    op.b_o_s = 0; op.e_o_s = 0; op.granulepos = 0; op.packetno = 2;
    if (ogg_stream_packetin(&os, &op) != 0) goto out;
    if (drain_pages(&os, f, 0) != 0) goto out;
    /*Rewritten data packets (metadata preserved by the rewriter).*/
    for (i = 0; i < norig; i++) {
      op = migrated[i].meta;
      op.packet = migrated[i].data;
      op.bytes = migrated[i].bytes;
      if (ogg_stream_packetin(&os, &op) != 0) goto out;
      if (drain_pages(&os, f, 0) != 0) goto out;
    }
    if (drain_pages(&os, f, 1) != 0) goto out;
  }
  ogg_stream_clear(&os); os_init = 0;
  if (fclose(f) != 0) { f = NULL; goto out; }
  f = NULL;

  /*---- 4a. Reference decode of the original captured packets. ----*/
  {
    ogg_packet op;
    op = hdr[0].meta; op.packet = hdr[0].data; op.bytes = hdr[0].bytes;
    if (demo_decoder_feed(&refdec, &op) != 0) { fprintf(stderr,"ref info\n"); goto out; }
    op = hdr[1].meta; op.packet = hdr[1].data; op.bytes = hdr[1].bytes;
    if (demo_decoder_feed(&refdec, &op) != 0) { fprintf(stderr,"ref comment\n"); goto out; }
    op = hdr[2].meta; op.packet = hdr[2].data; op.bytes = hdr[2].bytes;
    if (demo_decoder_feed(&refdec, &op) != 0) { fprintf(stderr,"ref setup\n"); goto out; }
    for (i = 0; i < norig; i++) {
      op = orig[i].meta; op.packet = orig[i].data; op.bytes = orig[i].bytes;
      if (demo_decoder_feed(&refdec, &op) < 0) { fprintf(stderr,"ref data %d\n", i); goto out; }
    }
  }
  if (refdec.frames.n != NFRAMES) {
    fprintf(stderr, "REHUFF_DEMO: reference frames %d != %d\n", refdec.frames.n, NFRAMES);
    goto out;
  }

  /*---- 4b. Demux and decode the written Ogg file. ----*/
  f = fopen(outpath, "rb");
  if (!f) { fprintf(stderr, "REHUFF_DEMO: cannot reopen %s\n", outpath); goto out; }
  if (ogg_sync_init(&oy) != 0) goto out;
  sync_init = 1;
  {
    ogg_page og;
    ogg_stream_state rs;
    int rs_init = 0;
    char *buf;
    size_t nread;
    for (;;) {
      buf = ogg_sync_buffer(&oy, 4096);
      nread = fread(buf, 1, 4096, f);
      if (nread > 0) ogg_sync_wrote(&oy, (long)nread);
      while (ogg_sync_pageout(&oy, &og) == 1) {
        ogg_packet op;
        if (!rs_init) {
          if (ogg_stream_init(&rs, ogg_page_serialno(&og)) != 0) goto out;
          rs_init = 1;
        }
        if (ogg_stream_pagein(&rs, &og) != 0) continue;
        while (ogg_stream_packetout(&rs, &op) == 1) {
          if (demo_decoder_feed(&readdec, &op) < 0) {
            fprintf(stderr, "readback packet feed failed\n");
            goto out;
          }
        }
      }
      if (nread == 0) break;
    }
    if (rs_init) ogg_stream_clear(&rs);
  }
  ogg_sync_clear(&oy); sync_init = 0;
  fclose(f); f = NULL;

  if (readdec.frames.n != NFRAMES) {
    fprintf(stderr, "REHUFF_DEMO: readback frames %d != %d\n", readdec.frames.n, NFRAMES);
    goto out;
  }
  if (!frames_equal(&refdec.frames, &readdec.frames)) {
    fprintf(stderr, "REHUFF_DEMO: pixel/granule mismatch after migration\n");
    goto out;
  }

  printf("REHUFF_DEMO frames=%d changed=%d\n", NFRAMES, changed);
  rc = 0;
out:
  if (f) fclose(f);
  if (os_init) ogg_stream_clear(&os);
  if (sync_init) ogg_sync_clear(&oy);
  if (cx) th_rehuff_free(cx);
  if (enc) th_encode_free(enc);
  if (setup) th_setup_free(setup);
  th_info_clear(&info);
  th_comment_clear(&comment);
  th_info_clear(&dinfo);
  th_comment_clear(&dcomment);
  demo_decoder_free(&refdec);
  demo_decoder_free(&readdec);
  for (i = 0; i < 3; i++) free(hdr[i].data);
  if (orig) { for (i = 0; i < norig; i++) free(orig[i].data); free(orig); }
  if (migrated) { for (i = 0; i < norig; i++) free(migrated[i].data); free(migrated); }
  free(setup_bytes);
  return rc;
}
