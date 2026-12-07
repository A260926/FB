/*
 *  Copyright (c) 2025 The WebM project authors. All Rights Reserved.
 *
 *  Use of this source code is governed by a BSD-style license
 *  that can be found in the LICENSE file in the root of the source
 *  tree. An additional intellectual property rights grant can be found
 *  in the file PATENTS.  All contributing project authors may
 *  be found in the AUTHORS file in the root of the source tree.
 */

/*
 * Tests for VP9D_SET_BATCH_OUTPUT: a single vpx_codec_decode() call may carry
 * an indexed superframe with several subframes. Batch output exposes every
 * visible picture of such a batch through vpx_codec_get_frame() / the
 * iterator, in the order of the actual display events, while keeping the
 * codec's reference frame buffer ownership intact.
 *
 * The VP9 bitstreams are produced with the encoder in this tree. Subframe
 * framing (hidden key frames prepended next to an encoded frame, and
 * show_existing_frame chunks) is assembled here with raw bits, because the
 * encoder does not expose those decisions per frame. All pictures are
 * lossless so the expected pixel values are known exactly.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "task_support/check.h"
#include "vpx/vp8cx.h"
#include "vpx/vp8dx.h"
#include "vpx/vpx_decoder.h"
#include "vpx/vpx_encoder.h"

#define BATCH_MAX 8

/* Payload generator. Each encoded picture carries a distinct 8-bit pattern so
 * every plane row can be compared exactly after a lossless round trip. */
static unsigned char pattern(int k, int plane, int x, int y) {
  return (unsigned char)((13 * x + 7 * y + 31 * plane + 53 * k) & 255);
}

static void fill_image(vpx_image_t *img, int k) {
  int p, y, x;
  for (p = 0; p < 3; ++p) {
    const int pw = p ? (int)img->d_w / 2 : (int)img->d_w;
    const int ph = p ? (int)img->d_h / 2 : (int)img->d_h;
    for (y = 0; y < ph; ++y)
      for (x = 0; x < pw; ++x)
        img->planes[p][y * img->stride[p] + x] = pattern(k, p, x, y);
  }
}

static int compare_image(const vpx_image_t *img, int k) {
  int p, y, x;
  if (!img) return 0;
  for (p = 0; p < 3; ++p) {
    const int pw = p ? (int)img->d_w / 2 : (int)img->d_w;
    const int ph = p ? (int)img->d_h / 2 : (int)img->d_h;
    for (y = 0; y < ph; ++y)
      for (x = 0; x < pw; ++x)
        if (img->planes[p][y * img->stride[p] + x] != pattern(k, p, x, y))
          return 0;
  }
  return 1;
}

/* Returns non-zero if the image content matches any of the given payloads. */
static int matches_any(const vpx_image_t *img, const int *ks, int n) {
  int i;
  for (i = 0; i < n; ++i)
    if (compare_image(img, ks[i])) return 1;
  return 0;
}

/* ---- Compressed subframe helpers ---------------------------------------- */

typedef struct Packet {
  unsigned char *data;
  size_t size;
} Packet;

static void packet_free(Packet *p) {
  free(p->data);
  p->data = NULL;
  p->size = 0;
}

static int packet_copy(Packet *dst, const vpx_codec_cx_pkt_t *pkt) {
  dst->size = pkt->data.frame.sz;
  dst->data = (unsigned char *)malloc(dst->size);
  if (!dst->data) return 0;
  memcpy(dst->data, pkt->data.frame.buf, dst->size);
  return 1;
}

/* Collects the packets the encoder produced for one vpx_codec_encode() call.
 * A single encoded picture normally yields one packet. */
static int collect_packets(vpx_codec_ctx_t *enc, Packet *packets, int max) {
  vpx_codec_iter_t iter = NULL;
  const vpx_codec_cx_pkt_t *pkt;
  int n = 0;
  while ((pkt = vpx_codec_get_cx_data(enc, &iter)) != NULL) {
    if (pkt->kind != VPX_CODEC_CX_FRAME_PKT) continue;
    if (n >= max || !packet_copy(&packets[n], pkt)) return -1;
    ++n;
  }
  return n;
}

/* Encodes a single frame with the tree encoder. |force_key| requests a key
 * frame. The function returns the compressed picture packet. */
typedef struct Encoder {
  vpx_codec_ctx_t ctx;
  vpx_codec_enc_cfg_t cfg;
  vpx_image_t *img;
  int next_k;
} Encoder;

static int encoder_open(Encoder *e, int w, int h) {
  memset(e, 0, sizeof(*e));
  if (vpx_codec_enc_config_default(vpx_codec_vp9_cx(), &e->cfg, 0) !=
      VPX_CODEC_OK)
    return 0;
  e->cfg.g_w = w;
  e->cfg.g_h = h;
  e->cfg.g_timebase.num = 1;
  e->cfg.g_timebase.den = 30;
  e->cfg.g_threads = 1;
  e->cfg.g_lag_in_frames = 0;
  e->cfg.kf_mode = VPX_KF_DISABLED;
  if (vpx_codec_enc_init(&e->ctx, vpx_codec_vp9_cx(), &e->cfg, 0) !=
      VPX_CODEC_OK)
    return 0;
  if (vpx_codec_control(&e->ctx, VP9E_SET_LOSSLESS, 1) != VPX_CODEC_OK)
    return 0;
  e->img = vpx_img_alloc(NULL, VPX_IMG_FMT_I420, w, h, 1);
  if (!e->img) return 0;
  e->next_k = 0;
  return 1;
}

static void encoder_close(Encoder *e) {
  vpx_codec_destroy(&e->ctx);
  vpx_img_free(e->img);
  e->img = NULL;
}

/* Encodes payload |k| at |w| x |h| and stores the resulting picture packet in
 * |out|. */
static int encode_picture(Encoder *e, int k, int force_key, Packet *out) {
  Packet packets[4];
  int n, i;
  memset(packets, 0, sizeof(packets));
  fill_image(e->img, k);
  if (vpx_codec_encode(&e->ctx, e->img, e->next_k, 1,
                       force_key ? VPX_EFLAG_FORCE_KF : 0, VPX_DL_REALTIME) !=
      VPX_CODEC_OK)
    return 0;
  e->next_k += 10;
  n = collect_packets(&e->ctx, packets, 4);
  if (n != 1) {
    for (i = 0; i < n; ++i) packet_free(&packets[i]);
    return 0;
  }
  *out = packets[0];
  return 1;
}

/* ---- Raw subframe construction ------------------------------------------ */

/* The first byte of a lossless profile-0 key frame is 0x82: frame marker 0x2,
 * profile 0, show_existing_frame 0, frame_type 0 (key), show_frame 1,
 * error_resilient 0. Clearing bit 1 produces the same picture but hidden. */
#define KEY_HEADER_BYTE 0x82
#define KEY_HIDDEN_BYTE 0x80

/* A show_existing_frame chunk only needs frame_marker (2 bits), profile (2
 * bits), show_existing_frame = 1 (1 bit), and the reference slot (3 bits).
 * The remaining bits are padding, so 0x88 selects slot 0 an 0x89 slot 1,
 * etc, for profile 0. */
static unsigned char show_existing_byte(int ref_slot) {
  return (unsigned char)(0x88 | (ref_slot & 7));
}

typedef struct RawSuperframe {
  unsigned char *data;
  size_t size;
} RawSuperframe;

static void raw_superframe_free(RawSuperframe *sf) {
  free(sf->data);
  sf->data = NULL;
  sf->size = 0;
}

/* Wraps |count| subframes (each |sizes[i]| bytes from |subs[i]|) into an
 * indexed VP9 superframe. count must be in [1, 8]. */
static int raw_superframe_build(const unsigned char *const *subs,
                                const size_t *sizes, int count,
                                RawSuperframe *out) {
  size_t total = 0, index_size, off;
  unsigned max_size = 0;
  int magnitude = 1, i, j;
  unsigned char marker, *x;

  if (count < 1 || count > BATCH_MAX) return 0;
  for (i = 0; i < count; ++i) {
    total += sizes[i];
    if (sizes[i] > max_size) max_size = (unsigned)sizes[i];
  }
  while (magnitude < 4 && max_size >= (1u << (8 * magnitude)))
    ++magnitude;
  index_size = (size_t)(2 + magnitude * count);

  out->data = (unsigned char *)malloc(total + index_size);
  if (!out->data) return 0;
  out->size = total + index_size;

  off = 0;
  for (i = 0; i < count; ++i) {
    memcpy(out->data + off, subs[i], sizes[i]);
    off += sizes[i];
  }

  marker = (unsigned char)(0xc0 | (count - 1) | ((magnitude - 1) << 3));
  out->data[off] = marker;
  x = out->data + off + 1;
  for (i = 0; i < count; ++i) {
    unsigned s = (unsigned)sizes[i];
    for (j = 0; j < magnitude; ++j) {
      *x++ = (unsigned char)(s & 0xff);
      s >>= 8;
    }
  }
  *x++ = marker;
  return 1;
}

/* ---- Decoder helpers ---------------------------------------------------- */

typedef struct Decoder {
  vpx_codec_ctx_t ctx;
  int batch;
} Decoder;

static int decoder_open(Decoder *d, int threads) {
  vpx_codec_dec_cfg_t cfg;
  memset(d, 0, sizeof(*d));
  memset(&cfg, 0, sizeof(cfg));
  cfg.threads = (unsigned)threads;
  if (vpx_codec_dec_init(&d->ctx, vpx_codec_vp9_dx(), &cfg, 0) !=
      VPX_CODEC_OK)
    return 0;
  return 1;
}

static void decoder_close(Decoder *d) {
  vpx_codec_destroy(&d->ctx);
}

static int decoder_set_batch(Decoder *d, int enable) {
  vpx_codec_err_t res = vpx_codec_control(&d->ctx, VP9D_SET_BATCH_OUTPUT, enable);
  d->batch = enable;
  return res == VPX_CODEC_OK ? 1 : 0;
}

/* Drains the frames the decoder has for the current decode call. Returns the
 * number of frames, or -1 if more than |max| were produced. */
static int decoder_collect(Decoder *d, vpx_image_t **images, int max) {
  vpx_codec_iter_t iter = NULL;
  vpx_image_t *img;
  int n = 0;
  while ((img = vpx_codec_get_frame(&d->ctx, &iter)) != NULL) {
    if (n >= max) return -1;
    images[n++] = img;
  }
  return n;
}

/* ---- External frame buffer bookkeeping --------------------------------- */

/* One buffer handed out by the get callback. The callback keeps the memory
 * owned by the test, and only releases it back to the pool when libvpx calls
 * the release callback. */
typedef struct ExtBuffer {
  unsigned char *data;
  size_t size;
  int outstanding; /* number of libvpx references currently held */
  int used;        /* slot has ever been handed out */
  int releases;    /* release callback invocations */
} ExtBuffer;

typedef struct ExtPool {
  /* Enough to hold all REFFRAMES slots and work buffers libvpx may request
   * while a batch is live; tests allocate as many as libvpx asks for. */
  ExtBuffer buffers[BATCH_MAX * 4];
  char suffix[32];
  int gets;
  int releases;
  int live; /* buffers handed out and not released */
} ExtPool;

static void ext_pool_clear(ExtPool *pool);

static void ext_pool_init(ExtPool *pool, const char *suffix) {
  memset(pool, 0, sizeof(*pool));
  snprintf(pool->suffix, sizeof(pool->suffix), "%s", suffix);
}

static void ext_pool_clear(ExtPool *pool) {
  int i;
  for (i = 0; i < (int)(sizeof(pool->buffers) / sizeof(pool->buffers[0])); ++i) {
    free(pool->buffers[i].data);
    pool->buffers[i].data = NULL;
  }
  pool->gets = 0;
  pool->releases = 0;
  pool->live = 0;
}

static int ext_get_cb(void *priv, size_t min_size,
                      vpx_codec_frame_buffer_t *fb) {
  ExtPool *const pool = (ExtPool *)priv;
  int i;
  ExtBuffer *buf = NULL;
  for (i = 0; i < (int)(sizeof(pool->buffers) / sizeof(pool->buffers[0])); ++i) {
    if (!pool->buffers[i].outstanding) {
      buf = &pool->buffers[i];
      break;
    }
  }
  if (!buf) return -1;
  if (!buf->used || buf->size < min_size) {
    free(buf->data);
    buf->data = (unsigned char *)calloc(1, min_size);
    if (!buf->data) return -1;
    buf->size = min_size;
    buf->used = 1;
  }
  buf->outstanding = 1;
  buf->releases = 0;
  fb->data = buf->data;
  fb->size = buf->size;
  fb->priv = buf;
  ++pool->gets;
  ++pool->live;
  return 0;
}

static int ext_release_cb(void *priv, vpx_codec_frame_buffer_t *fb) {
  ExtPool *const pool = (ExtPool *)priv;
  ExtBuffer *const buf = (ExtBuffer *)fb->priv;
  if (!buf || !buf->outstanding) return -1;
  buf->outstanding = 0;
  ++buf->releases;
  --pool->live;
  ++pool->releases;
  return 0;
}

/* ---- Shared test batch --------------------------------------------------
 *
 * The batch used by most cases:
 *   0: visible key frame carrying payload 1      -> display: 1
 *   1: hidden key frame carrying payload 2       -> refresh only
 *   2: show_existing_frame(slot 1)               -> display: 2
 *   3: visible inter frame carrying payload 3    -> display: 3
 *   4: hidden key frame carrying payload 2? No: payload 4, hidden
 *   5: show_existing_frame(slot 0)               -> display: 4
 */
typedef struct Batch {
  Encoder enc;
  Packet visible_key;   /* payload 1 */
  Packet hidden_key;    /* payload 2, same bytes as a visible key frame */
  Packet visible_inter; /* payload 3 */
  Packet hidden_key2;   /* payload 4 */
  RawSuperframe sf;
} Batch;

static int batch_build(Batch *b, int w, int h) {
  int ok = 0;
  unsigned char show[3];
  const unsigned char *subs[6];
  size_t sizes[6];

  memset(b, 0, sizeof(*b));
  if (!encoder_open(&b->enc, w, h)) goto fail;
  if (!encode_picture(&b->enc, 1, 1, &b->visible_key)) goto fail;
  if (!encode_picture(&b->enc, 2, 1, &b->hidden_key)) goto fail;
  if (!encode_picture(&b->enc, 3, 0, &b->visible_inter)) goto fail;
  if (!encode_picture(&b->enc, 4, 1, &b->hidden_key2)) goto fail;
  encoder_close(&b->enc);

  if (b->visible_key.data[0] != KEY_HEADER_BYTE ||
      b->hidden_key.data[0] != KEY_HEADER_BYTE ||
      b->hidden_key2.data[0] != KEY_HEADER_BYTE)
    goto fail;
  b->hidden_key.data[0] = KEY_HIDDEN_BYTE;
  b->hidden_key2.data[0] = KEY_HIDDEN_BYTE;

  show[0] = show_existing_byte(1); /* frame 2 refreshed slot 1 */
  show[1] = show_existing_byte(1);
  show[2] = show_existing_byte(0); /* frame 4 refreshed slot 0 */

  subs[0] = b->visible_key.data;
  sizes[0] = b->visible_key.size;
  subs[1] = b->hidden_key.data;
  sizes[1] = b->hidden_key.size;
  subs[2] = show;
  sizes[2] = 1;
  subs[3] = b->visible_inter.data;
  sizes[3] = b->visible_inter.size;
  subs[4] = b->hidden_key2.data;
  sizes[4] = b->hidden_key2.size;
  subs[5] = show + 2;
  sizes[5] = 1;
  if (!raw_superframe_build(subs, sizes, 6, &b->sf)) goto fail;
  ok = 1;
fail:
  if (!ok) {
    packet_free(&b->visible_key);
    packet_free(&b->hidden_key);
    packet_free(&b->visible_inter);
    packet_free(&b->hidden_key2);
  }
  return ok;
}

static void batch_free(Batch *b) {
  encoder_close(&b->enc);
  packet_free(&b->visible_key);
  packet_free(&b->hidden_key);
  packet_free(&b->visible_inter);
  packet_free(&b->hidden_key2);
  raw_superframe_free(&b->sf);
}

/* ---- Reference order cases ---------------------------------------------- */

static int case_reference_order_basic(void) {
  Batch b;
  Decoder d;
  vpx_image_t *images[BATCH_MAX + 1];
  int n;
  TASK_CHECK(batch_build(&b, 64, 48));
  TASK_CHECK(decoder_open(&d, 1));
  TASK_CHECK(decoder_set_batch(&d, 1));
  TASK_CHECK(vpx_codec_decode(&d.ctx, b.sf.data, (unsigned)b.sf.size, NULL, 0) ==
             VPX_CODEC_OK);
  n = decoder_collect(&d, images, BATCH_MAX + 1);
  TASK_CHECK(n == 4);
  /* The hidden frame takes no output slot; repeated shows appear repeatedly. */
  TASK_CHECK(compare_image(images[0], 1));
  TASK_CHECK(compare_image(images[1], 2));
  TASK_CHECK(compare_image(images[2], 3));
  TASK_CHECK(compare_image(images[3], 4));
  {
    /* The current batch can also be walked again from scratch; the list
     * belongs to the decode call and holds four images, not an arbitrary
     * number of repeats. */
    vpx_codec_iter_t again = NULL;
    TASK_CHECK(vpx_codec_get_frame(&d.ctx, &again) == images[0]);
  }
  decoder_close(&d);
  batch_free(&b);
  return 0;
}

static int case_reference_order_repeat_show(void) {
  Batch b;
  Decoder d;
  vpx_image_t *images[BATCH_MAX + 1];
  int n;
  TASK_CHECK(batch_build(&b, 64, 48));
  TASK_CHECK(decoder_open(&d, 1));
  TASK_CHECK(decoder_set_batch(&d, 1));
  TASK_CHECK(vpx_codec_decode(&d.ctx, b.sf.data, (unsigned)b.sf.size, NULL, 0) ==
             VPX_CODEC_OK);
  n = decoder_collect(&d, images, BATCH_MAX + 1);
  TASK_CHECK(n == 4);
  /* Two independent show_existing entries of payload 2 look identical but
   * own distinct descriptors: no de-duplication by pixel address. */
  TASK_CHECK(images[1] != images[3]);
  TASK_CHECK(images[1] != images[2]);
  decoder_close(&d);
  batch_free(&b);
  return 0;
}

static int case_reference_order_hidden_not_output(void) {
  Batch b;
  Decoder d;
  vpx_image_t *images[BATCH_MAX + 1];
  int n;
  TASK_CHECK(batch_build(&b, 64, 48));
  TASK_CHECK(decoder_open(&d, 1));
  TASK_CHECK(decoder_set_batch(&d, 1));
  TASK_CHECK(vpx_codec_decode(&d.ctx, b.sf.data, (unsigned)b.sf.size, NULL, 0) ==
             VPX_CODEC_OK);
  n = decoder_collect(&d, images, BATCH_MAX + 1);
  TASK_CHECK(n == 4);
  /* payload 2 only appears through the two show_existing subframes; the two
   * hidden subframes (payload 2 and 4) do not add entries of their own. */
  TASK_CHECK(matches_any(images[0], (const int[]){ 1 }, 1));
  TASK_CHECK(matches_any(images[1], (const int[]){ 2 }, 1));
  TASK_CHECK(matches_any(images[2], (const int[]){ 3 }, 1));
  TASK_CHECK(matches_any(images[3], (const int[]){ 4 }, 1));
  TASK_CHECK(!matches_any(images[0], (const int[]){ 2, 3, 4 }, 3));
  decoder_close(&d);
  batch_free(&b);
  return 0;
}

static int case_reference_order_display_order(void) {
  Batch b;
  Decoder d;
  vpx_image_t *images[BATCH_MAX + 1];
  int n, i;
  const int expected[4] = { 1, 2, 3, 4 };
  TASK_CHECK(batch_build(&b, 64, 48));
  TASK_CHECK(decoder_open(&d, 1));
  TASK_CHECK(decoder_set_batch(&d, 1));
  TASK_CHECK(vpx_codec_decode(&d.ctx, b.sf.data, (unsigned)b.sf.size, NULL, 0) ==
             VPX_CODEC_OK);
  n = decoder_collect(&d, images, BATCH_MAX + 1);
  TASK_CHECK(n == 4);
  /* Display order, not timestamp or coding order. */
  for (i = 0; i < n; ++i) TASK_CHECK(compare_image(images[i], expected[i]));
  decoder_close(&d);
  batch_free(&b);
  return 0;
}

static int case_reference_order_descriptors(void) {
  Batch b;
  Decoder d;
  vpx_image_t *images[BATCH_MAX + 1];
  int tag = 1234;
  int n, i;
  TASK_CHECK(batch_build(&b, 64, 48));
  TASK_CHECK(decoder_open(&d, 1));
  TASK_CHECK(decoder_set_batch(&d, 1));
  TASK_CHECK(vpx_codec_decode(&d.ctx, b.sf.data, (unsigned)b.sf.size, NULL, 0) ==
             VPX_CODEC_OK);
  { /* user_priv is supplied by a second decode at the same batch. */
    vpx_codec_iter_t iter_u = NULL;
    vpx_image_t *img_u;
    TASK_CHECK(vpx_codec_decode(&d.ctx, b.sf.data, (unsigned)b.sf.size, &tag,
                                0) == VPX_CODEC_OK);
    while ((img_u = vpx_codec_get_frame(&d.ctx, &iter_u)) != NULL)
      TASK_CHECK(img_u->user_priv == (void *)&tag);
  }
  TASK_CHECK(vpx_codec_decode(&d.ctx, b.sf.data, (unsigned)b.sf.size, NULL, 0) ==
             VPX_CODEC_OK);
  n = decoder_collect(&d, images, BATCH_MAX + 1);
  TASK_CHECK(n == 4);
  /* Each result owns its descriptor and reports the size of that picture. */
  TASK_CHECK(images[0]->d_w == 64 && images[0]->d_h == 48);
  TASK_CHECK(images[1]->d_w == 64 && images[1]->d_h == 48);
  TASK_CHECK(images[2]->d_w == 64 && images[2]->d_h == 48);
  TASK_CHECK(images[3]->d_w == 64 && images[3]->d_h == 48);
  TASK_CHECK(images[0]->planes[0] != NULL && images[0]->stride[0] > 0);
  /* Every list entry is its own descriptor and its planes respect the
   * per-picture stride. */
  for (i = 0; i < n; ++i) {
    int plane;
    TASK_CHECK(images[i] != images[0] || i == 0);
    for (plane = 0; plane < 3; ++plane)
      TASK_CHECK(images[i]->planes[plane] != NULL &&
                 images[i]->stride[plane] > 0);
  }
  decoder_close(&d);
  batch_free(&b);
  return 0;
}

static int case_reference_order_split_batches(void) {
  Batch b;
  Decoder d;
  vpx_image_t *images[BATCH_MAX + 1];
  int n;
  TASK_CHECK(batch_build(&b, 64, 48));
  TASK_CHECK(decoder_open(&d, 1));
  TASK_CHECK(decoder_set_batch(&d, 1));
  /* Deliver an ordinary single-frame packet, then the batch: the single frame
   * is its own batch and the following batch is complete. */
  TASK_CHECK(vpx_codec_decode(&d.ctx, b.visible_key.data,
                              (unsigned)b.visible_key.size, NULL, 0) ==
             VPX_CODEC_OK);
  n = decoder_collect(&d, images, BATCH_MAX + 1);
  TASK_CHECK(n == 1);
  TASK_CHECK(compare_image(images[0], 1));
  TASK_CHECK(vpx_codec_decode(&d.ctx, b.sf.data, (unsigned)b.sf.size, NULL, 0) ==
             VPX_CODEC_OK);
  n = decoder_collect(&d, images, BATCH_MAX + 1);
  TASK_CHECK(n == 4);
  TASK_CHECK(compare_image(images[0], 1));
  TASK_CHECK(compare_image(images[3], 4));
  decoder_close(&d);
  batch_free(&b);
  return 0;
}

static int case_reference_order_eight_subframes(void) {
  /* A full indexed batch of eight subframes: three visible pictures, two
   * hidden refreshers interleaved, and show_existing repeats. */
  Encoder enc;
  Packet visible_key, hidden_key, visible_inter;
  RawSuperframe sf;
  Decoder d;
  vpx_image_t *images[BATCH_MAX + 1];
  unsigned char show0, show1;
  const unsigned char *subs[8];
  size_t sizes[8];
  int n;

  memset(&visible_key, 0, sizeof(visible_key));
  memset(&hidden_key, 0, sizeof(hidden_key));
  memset(&visible_inter, 0, sizeof(visible_inter));
  memset(&sf, 0, sizeof(sf));
  TASK_CHECK(encoder_open(&enc, 64, 48));
  TASK_CHECK(encode_picture(&enc, 1, 1, &visible_key));
  TASK_CHECK(encode_picture(&enc, 2, 1, &hidden_key));
  TASK_CHECK(encode_picture(&enc, 3, 0, &visible_inter));
  encoder_close(&enc);
  TASK_CHECK(hidden_key.data[0] == KEY_HEADER_BYTE);
  hidden_key.data[0] = KEY_HIDDEN_BYTE;
  show0 = show_existing_byte(0); /* visible key refreshed every slot */
  show1 = show_existing_byte(2); /* hidden key refreshed every slot */

  subs[0] = visible_key.data;
  sizes[0] = visible_key.size;
  subs[1] = hidden_key.data;
  sizes[1] = hidden_key.size;
  subs[2] = &show0;
  sizes[2] = 1;
  subs[3] = &show1;
  sizes[3] = 1;
  subs[4] = visible_inter.data;
  sizes[4] = visible_inter.size;
  subs[5] = &show0;
  sizes[5] = 1;
  subs[6] = &show0;
  sizes[6] = 1;
  subs[7] = &show1;
  sizes[7] = 1;
  TASK_CHECK(raw_superframe_build(subs, sizes, 8, &sf));

  TASK_CHECK(decoder_open(&d, 1));
  TASK_CHECK(decoder_set_batch(&d, 1));
  TASK_CHECK(vpx_codec_decode(&d.ctx, sf.data, (unsigned)sf.size, NULL, 0) ==
             VPX_CODEC_OK);
  n = decoder_collect(&d, images, BATCH_MAX + 1);
  /* Display events: key=1, show(slot0)=2, show(slot2)=2, inter=3, then the
   * inter refreshed slot 0 so both repeats of slot 0 show 3 while slot 2
   * still shows 2. All seven get their own entries. */
  TASK_CHECK(n == 7);
  TASK_CHECK(compare_image(images[0], 1));
  TASK_CHECK(compare_image(images[1], 2));
  TASK_CHECK(compare_image(images[2], 2));
  TASK_CHECK(compare_image(images[3], 3));
  TASK_CHECK(compare_image(images[4], 3));
  TASK_CHECK(compare_image(images[5], 3));
  TASK_CHECK(compare_image(images[6], 2));
  decoder_close(&d);
  packet_free(&visible_key);
  packet_free(&hidden_key);
  packet_free(&visible_inter);
  raw_superframe_free(&sf);
  return 0;
}

/* ---- Buffer lifetime cases ---------------------------------------------- */

static int case_buffer_lifetime_next_batch(void) {
  Batch b;
  Decoder d;
  ExtPool pool;
  vpx_image_t *images[BATCH_MAX + 1];
  int n;
  TASK_CHECK(batch_build(&b, 64, 48));
  TASK_CHECK(decoder_open(&d, 1));
  TASK_CHECK(decoder_set_batch(&d, 1));
  ext_pool_init(&pool, "next-batch");
  TASK_CHECK(vpx_codec_set_frame_buffer_functions(&d.ctx, ext_get_cb,
                                                  ext_release_cb,
                                                  &pool) == VPX_CODEC_OK);
  TASK_CHECK(vpx_codec_decode(&d.ctx, b.sf.data, (unsigned)b.sf.size, NULL, 0) ==
             VPX_CODEC_OK);
  n = decoder_collect(&d, images, BATCH_MAX + 1);
  TASK_CHECK(n == 4);
  /* All four output pictures are still held by the decoder after the decode
   * call, so the buffers must still be outstanding. */
  TASK_CHECK(pool.live >= 1);
  /* Starting the next batch releases the previous output holds. */
  TASK_CHECK(vpx_codec_decode(&d.ctx, b.sf.data, (unsigned)b.sf.size, NULL, 0) ==
             VPX_CODEC_OK);
  TASK_CHECK(pool.live >= 1);
  decoder_close(&d);
  /* Destroy returns everything; nothing is left outstanding. */
  TASK_CHECK(pool.live == 0);
  ext_pool_clear(&pool);
  batch_free(&b);
  return 0;
}

static int case_buffer_lifetime_unconsumed_batch(void) {
  Batch b;
  Decoder d;
  ExtPool pool;
  vpx_image_t *images[BATCH_MAX + 1];
  int n;
  TASK_CHECK(batch_build(&b, 64, 48));
  TASK_CHECK(decoder_open(&d, 1));
  TASK_CHECK(decoder_set_batch(&d, 1));
  ext_pool_init(&pool, "unconsumed");
  TASK_CHECK(vpx_codec_set_frame_buffer_functions(&d.ctx, ext_get_cb,
                                                  ext_release_cb,
                                                  &pool) == VPX_CODEC_OK);
  TASK_CHECK(vpx_codec_decode(&d.ctx, b.sf.data, (unsigned)b.sf.size, NULL, 0) ==
             VPX_CODEC_OK);
  n = decoder_collect(&d, images, BATCH_MAX + 1);
  TASK_CHECK(n == 4);
  /* Do not read all of it; flush must not replay and must release holds. */
  TASK_CHECK(vpx_codec_decode(&d.ctx, NULL, 0, NULL, 0) == VPX_CODEC_OK);
  {
    /* A fresh iterator must not restart the walk; the list belongs to the
     * decode call, so once the call's frames were handed out there is
     * nothing more. */
    vpx_codec_iter_t fresh = NULL;
    TASK_CHECK(vpx_codec_get_frame(&d.ctx, &fresh) == NULL);
  }
  decoder_close(&d);
  TASK_CHECK(pool.live == 0);
  ext_pool_clear(&pool);
  batch_free(&b);
  return 0;
}

static int case_buffer_lifetime_pixels_after_next(void) {
  Batch b;
  Decoder d;
  vpx_image_t *images[BATCH_MAX + 1];
  vpx_image_t *first;
  int n;
  TASK_CHECK(batch_build(&b, 64, 48));
  TASK_CHECK(decoder_open(&d, 1));
  TASK_CHECK(decoder_set_batch(&d, 1));
  TASK_CHECK(vpx_codec_decode(&d.ctx, b.sf.data, (unsigned)b.sf.size, NULL, 0) ==
             VPX_CODEC_OK);
  n = decoder_collect(&d, images, BATCH_MAX + 1);
  TASK_CHECK(n == 4);
  first = images[0];
  /* The bytes stay valid until the next decode call. */
  TASK_CHECK(compare_image(first, 1));
  TASK_CHECK(vpx_codec_decode(&d.ctx, b.sf.data, (unsigned)b.sf.size, NULL, 0) ==
             VPX_CODEC_OK);
  /* Descriptors from the old batch remain readable (their pixels are owned by
   * the decoder reference buffers), independent of the new descriptors. */
  TASK_CHECK(compare_image(first, 1));
  decoder_close(&d);
  batch_free(&b);
  return 0;
}

static int case_buffer_lifetime_resize(void) {
  /* A size change inside one batch: the first picture is 64x48 and later
   * subframes are 32x16. Earlier queued pictures keep their own size, stride
   * and pixels. */
  Batch big, small;
  Decoder d;
  vpx_image_t *images[BATCH_MAX + 1];
  unsigned char show_big, show_small;
  const unsigned char *subs[4];
  size_t sizes[4];
  RawSuperframe sf;
  int n;

  TASK_CHECK(batch_build(&big, 64, 48));
  TASK_CHECK(batch_build(&small, 32, 16));
  show_big = show_existing_byte(0);
  show_small = show_existing_byte(1);
  /* big key -> 64x48 in every slot; small key -> 32x16 in every slot. */
  subs[0] = big.visible_key.data;
  sizes[0] = big.visible_key.size;
  subs[1] = small.visible_key.data;
  sizes[1] = small.visible_key.size;
  subs[2] = &show_big;
  sizes[2] = 1;
  subs[3] = &show_small;
  sizes[3] = 1;
  TASK_CHECK(raw_superframe_build(subs, sizes, 4, &sf));

  TASK_CHECK(decoder_open(&d, 1));
  TASK_CHECK(decoder_set_batch(&d, 1));
  TASK_CHECK(vpx_codec_decode(&d.ctx, sf.data, (unsigned)sf.size, NULL, 0) ==
             VPX_CODEC_OK);
  n = decoder_collect(&d, images, BATCH_MAX + 1);
  TASK_CHECK(n == 4);
  /* The size switch happened mid-batch, after the first picture was queued:
   * the 64x48 descriptor still reports 64x48 and its pixels. */
  TASK_CHECK(images[0]->d_w == 64 && images[0]->d_h == 48);
  TASK_CHECK(compare_image(images[0], 1));
  TASK_CHECK(images[1]->d_w == 32 && images[1]->d_h == 16);
  TASK_CHECK(compare_image(images[1], 1));
  /* Both keys refreshed every slot, so the later shows resolve to the small
   * key frame regardless of the slot they name. */
  TASK_CHECK(images[2]->d_w == 32 && images[2]->d_h == 16);
  TASK_CHECK(compare_image(images[2], 1));
  TASK_CHECK(images[3]->d_w == 32 && images[3]->d_h == 16);
  TASK_CHECK(compare_image(images[3], 1));

  /* A following batch at another size does not disturb the previous one. */
  TASK_CHECK(vpx_codec_decode(&d.ctx, small.sf.data, (unsigned)small.sf.size,
                              NULL, 0) == VPX_CODEC_OK);
  n = decoder_collect(&d, images, BATCH_MAX + 1);
  TASK_CHECK(n == 4);
  TASK_CHECK(images[0]->d_w == 32 && images[0]->d_h == 16);
  TASK_CHECK(compare_image(images[0], 1));

  decoder_close(&d);
  raw_superframe_free(&sf);
  batch_free(&small);
  batch_free(&big);
  return 0;
}

static int case_buffer_lifetime_reference_refresh(void) {
  Batch b;
  Decoder d;
  vpx_image_t *images[BATCH_MAX + 1];
  vpx_image_t *first;
  int n;
  TASK_CHECK(batch_build(&b, 64, 48));
  TASK_CHECK(decoder_open(&d, 1));
  TASK_CHECK(decoder_set_batch(&d, 1));
  TASK_CHECK(vpx_codec_decode(&d.ctx, b.sf.data, (unsigned)b.sf.size, NULL, 0) ==
             VPX_CODEC_OK);
  n = decoder_collect(&d, images, BATCH_MAX + 1);
  TASK_CHECK(n == 4);
  first = images[0]; /* payload 1 key frame, its slot is refreshed later */
  {
    int i;
    for (i = 0; i < n; ++i) TASK_CHECK(compare_image(images[i], i + 1));
  }
  /* The later hidden subframes refreshed reference slots 0 and 1; the queued
   * payload 1 and 2 pictures must not have changed. */
  TASK_CHECK(compare_image(first, 1));
  TASK_CHECK(compare_image(images[1], 2));
  decoder_close(&d);
  batch_free(&b);
  return 0;
}

static int case_buffer_lifetime_external_ownership(void) {
  Batch b;
  Decoder d;
  ExtPool pool;
  vpx_image_t *images[BATCH_MAX + 1];
  int n, i;
  int held = 0;
  TASK_CHECK(batch_build(&b, 64, 48));
  TASK_CHECK(decoder_open(&d, 1));
  TASK_CHECK(decoder_set_batch(&d, 1));
  ext_pool_init(&pool, "ownership");
  TASK_CHECK(vpx_codec_set_frame_buffer_functions(&d.ctx, ext_get_cb,
                                                  ext_release_cb,
                                                  &pool) == VPX_CODEC_OK);
  TASK_CHECK(vpx_codec_decode(&d.ctx, b.sf.data, (unsigned)b.sf.size, NULL, 0) ==
             VPX_CODEC_OK);
  n = decoder_collect(&d, images, BATCH_MAX + 1);
  TASK_CHECK(n == 4);
  /* Every queued picture carries the private data of the external buffer it
   * lives in, and that buffer is still held by the decoder even though the
   * decode call has returned. */
  for (i = 0; i < n; ++i) {
    ExtBuffer *const buf = (ExtBuffer *)images[i]->fb_priv;
    TASK_CHECK(buf != NULL);
    TASK_CHECK(buf->outstanding == 1);
    TASK_CHECK(images[i]->planes[0] >= buf->data);
    TASK_CHECK(images[i]->planes[0] < buf->data + buf->size);
    held = 1;
  }
  TASK_CHECK(held);
  TASK_CHECK(pool.live > 0);
  /* Starting the next batch returns the previous output holds to the pool. */
  TASK_CHECK(vpx_codec_decode(&d.ctx, b.sf.data, (unsigned)b.sf.size, NULL, 0) ==
             VPX_CODEC_OK);
  TASK_CHECK(pool.releases >= n);
  /* And the current batch is held again. */
  n = decoder_collect(&d, images, BATCH_MAX + 1);
  TASK_CHECK(n == 4);
  TASK_CHECK(pool.live > 0);
  decoder_close(&d);
  TASK_CHECK(pool.live == 0);
  ext_pool_clear(&pool);
  batch_free(&b);
  return 0;
}

static int case_buffer_lifetime_destroy_unconsumed(void) {
  Batch b;
  Decoder d;
  ExtPool pool;
  TASK_CHECK(batch_build(&b, 64, 48));
  TASK_CHECK(decoder_open(&d, 1));
  TASK_CHECK(decoder_set_batch(&d, 1));
  ext_pool_init(&pool, "destroy");
  TASK_CHECK(vpx_codec_set_frame_buffer_functions(&d.ctx, ext_get_cb,
                                                  ext_release_cb,
                                                  &pool) == VPX_CODEC_OK);
  TASK_CHECK(vpx_codec_decode(&d.ctx, b.sf.data, (unsigned)b.sf.size, NULL, 0) ==
             VPX_CODEC_OK);
  /* Retrieve nothing; destroying the decoder must still release every buffer
   * that the batch was holding. */
  decoder_close(&d);
  TASK_CHECK(pool.live == 0);
  ext_pool_clear(&pool);
  batch_free(&b);
  return 0;
}

/* ---- Compatibility cases ------------------------------------------------ */

static int case_compat_default_single(void) {
  Batch b;
  Decoder d;
  vpx_image_t *images[BATCH_MAX + 1];
  int n;
  TASK_CHECK(batch_build(&b, 64, 48));
  TASK_CHECK(decoder_open(&d, 1));
  /* Default mode returns the last visible picture only. */
  TASK_CHECK(vpx_codec_decode(&d.ctx, b.sf.data, (unsigned)b.sf.size, NULL, 0) ==
             VPX_CODEC_OK);
  n = decoder_collect(&d, images, BATCH_MAX + 1);
  TASK_CHECK(n == 1);
  TASK_CHECK(compare_image(images[0], 4));
  decoder_close(&d);
  batch_free(&b);
  return 0;
}

static int case_compat_control_values(void) {
  Decoder d;
  TASK_CHECK(decoder_open(&d, 1));
  TASK_CHECK(vpx_codec_control(&d.ctx, VP9D_SET_BATCH_OUTPUT, 2) ==
             VPX_CODEC_INVALID_PARAM);
  TASK_CHECK(vpx_codec_control(&d.ctx, VP9D_SET_BATCH_OUTPUT, -1) ==
             VPX_CODEC_INVALID_PARAM);
  TASK_CHECK(vpx_codec_control(&d.ctx, VP9D_SET_BATCH_OUTPUT, 0) ==
             VPX_CODEC_OK);
  TASK_CHECK(vpx_codec_control(&d.ctx, VP9D_SET_BATCH_OUTPUT, 1) ==
             VPX_CODEC_OK);
  TASK_CHECK(vpx_codec_control(&d.ctx, VP9D_SET_BATCH_OUTPUT, 0) ==
             VPX_CODEC_OK);
  decoder_close(&d);
  return 0;
}

static int case_compat_locked_after_decode(void) {
  Batch b;
  Decoder d;
  vpx_image_t *images[BATCH_MAX + 1];
  int n;
  TASK_CHECK(batch_build(&b, 64, 48));
  TASK_CHECK(decoder_open(&d, 1));
  TASK_CHECK(decoder_set_batch(&d, 1));
  TASK_CHECK(vpx_codec_decode(&d.ctx, b.sf.data, (unsigned)b.sf.size, NULL, 0) ==
             VPX_CODEC_OK);
  n = decoder_collect(&d, images, BATCH_MAX + 1);
  TASK_CHECK(n == 4);
  /* Mode cannot be switched once decoding has started. */
  TASK_CHECK(vpx_codec_control(&d.ctx, VP9D_SET_BATCH_OUTPUT, 0) ==
             VPX_CODEC_INVALID_PARAM);
  TASK_CHECK(vpx_codec_control(&d.ctx, VP9D_SET_BATCH_OUTPUT, 1) ==
             VPX_CODEC_INVALID_PARAM);
  decoder_close(&d);
  batch_free(&b);
  return 0;
}

static int case_compat_off_single_frame(void) {
  Batch b;
  Decoder d;
  vpx_image_t *images[BATCH_MAX + 1];
  int n;
  TASK_CHECK(batch_build(&b, 64, 48));
  TASK_CHECK(decoder_open(&d, 1));
  TASK_CHECK(vpx_codec_control(&d.ctx, VP9D_SET_BATCH_OUTPUT, 0) ==
             VPX_CODEC_OK);
  TASK_CHECK(vpx_codec_decode(&d.ctx, b.visible_key.data,
                              (unsigned)b.visible_key.size, NULL, 0) ==
             VPX_CODEC_OK);
  n = decoder_collect(&d, images, BATCH_MAX + 1);
  TASK_CHECK(n == 1);
  TASK_CHECK(compare_image(images[0], 1));
  decoder_close(&d);
  batch_free(&b);
  return 0;
}

static int case_compat_flush_no_restart(void) {
  Batch b;
  Decoder d;
  vpx_image_t *images[BATCH_MAX + 1];
  int n;
  TASK_CHECK(batch_build(&b, 64, 48));
  TASK_CHECK(decoder_open(&d, 1));
  TASK_CHECK(decoder_set_batch(&d, 1));
  TASK_CHECK(vpx_codec_decode(&d.ctx, b.sf.data, (unsigned)b.sf.size, NULL, 0) ==
             VPX_CODEC_OK);
  n = decoder_collect(&d, images, BATCH_MAX + 1);
  TASK_CHECK(n == 4);
  /* An empty flush after a fully consumed batch delivers nothing again. */
  TASK_CHECK(vpx_codec_decode(&d.ctx, NULL, 0, NULL, 0) == VPX_CODEC_OK);
  {
    /* A fresh iterator must not restart the walk; the list belongs to the
     * decode call, so once the call's frames were handed out there is
     * nothing more. */
    vpx_codec_iter_t fresh = NULL;
    TASK_CHECK(vpx_codec_get_frame(&d.ctx, &fresh) == NULL);
  }
  decoder_close(&d);
  batch_free(&b);
  return 0;
}

static int case_compat_no_partial_list_on_error(void) {
  Batch b;
  Decoder d;
  ExtPool pool;
  vpx_image_t *images[BATCH_MAX + 1];
  int n;
  unsigned char *bad;
  size_t bad_size;

  TASK_CHECK(batch_build(&b, 64, 48));
  bad_size = b.sf.size;
  bad = (unsigned char *)malloc(bad_size);
  TASK_CHECK(bad != NULL);
  memcpy(bad, b.sf.data, bad_size);
  /* Rewrite the recorded size of the final subframe (in the superframe index
   * at the end of the packet) so it claims to run past the end of the buffer.
   * The bounds check happens per subframe, so the earlier subframes decode
   * and queue their pictures before the last one is rejected; the batch must
   * then be released as a whole. */
  {
    const unsigned char marker = bad[bad_size - 1];
    const int frames = (marker & 0x7) + 1;
    const int magnitude = ((marker >> 3) & 0x3) + 1;
    const size_t idx = 2 + (size_t)magnitude * frames;
    unsigned char *const entry = bad + bad_size - idx + 1 +
                                 (size_t)magnitude * (frames - 1);
    entry[0] = 0xff;
    if (magnitude > 1) entry[1] = 0xff;
  }

  TASK_CHECK(decoder_open(&d, 1));
  TASK_CHECK(decoder_set_batch(&d, 1));
  /* External buffers let us verify that the output holds taken for the
   * pictures queued before the failure are released again. */
  ext_pool_init(&pool, "partial");
  TASK_CHECK(vpx_codec_set_frame_buffer_functions(&d.ctx, ext_get_cb,
                                                  ext_release_cb,
                                                  &pool) == VPX_CODEC_OK);
  TASK_CHECK(vpx_codec_decode(&d.ctx, bad, (unsigned)bad_size, NULL, 0) !=
             VPX_CODEC_OK);
  n = decoder_collect(&d, images, BATCH_MAX + 1);
  TASK_CHECK(n == 0);
  {
    vpx_codec_iter_t iter = NULL;
    TASK_CHECK(vpx_codec_get_frame(&d.ctx, &iter) == NULL);
  }
  free(bad);
  decoder_close(&d);
  TASK_CHECK(pool.live == 0);
  ext_pool_clear(&pool);
  batch_free(&b);
  return 0;
}

static int case_compat_svc_incompatible(void) {
  Decoder d;
  TASK_CHECK(decoder_open(&d, 1));
  /* Order 1: SVC first, then batch output. */
  TASK_CHECK(vpx_codec_control(&d.ctx, VP9_DECODE_SVC_SPATIAL_LAYER, 0) ==
             VPX_CODEC_OK);
  TASK_CHECK(vpx_codec_control(&d.ctx, VP9D_SET_BATCH_OUTPUT, 1) ==
             VPX_CODEC_INVALID_PARAM);
  decoder_close(&d);
  /* Order 2: batch output first, then SVC. */
  TASK_CHECK(decoder_open(&d, 1));
  TASK_CHECK(decoder_set_batch(&d, 1));
  TASK_CHECK(vpx_codec_control(&d.ctx, VP9_DECODE_SVC_SPATIAL_LAYER, 0) ==
             VPX_CODEC_INVALID_PARAM);
  decoder_close(&d);
  /* Legacy SVC use keeps working when batch output stays off. */
  TASK_CHECK(decoder_open(&d, 1));
  TASK_CHECK(vpx_codec_control(&d.ctx, VP9D_SET_BATCH_OUTPUT, 0) ==
             VPX_CODEC_OK);
  TASK_CHECK(vpx_codec_control(&d.ctx, VP9_DECODE_SVC_SPATIAL_LAYER, 1) ==
             VPX_CODEC_OK);
  decoder_close(&d);
  return 0;
}

static int case_compat_batch_after_first_decode(void) {
  Batch b;
  Decoder d;
  vpx_image_t *images[BATCH_MAX + 1];
  int n;
  TASK_CHECK(batch_build(&b, 64, 48));
  TASK_CHECK(decoder_open(&d, 1));
  /* Decode once in default mode, then try to enable batch output. */
  TASK_CHECK(vpx_codec_decode(&d.ctx, b.visible_key.data,
                              (unsigned)b.visible_key.size, NULL, 0) ==
             VPX_CODEC_OK);
  n = decoder_collect(&d, images, BATCH_MAX + 1);
  TASK_CHECK(n == 1);
  TASK_CHECK(vpx_codec_control(&d.ctx, VP9D_SET_BATCH_OUTPUT, 1) ==
             VPX_CODEC_INVALID_PARAM);
  decoder_close(&d);
  batch_free(&b);
  return 0;
}

static int case_compat_legacy_svc_decode(void) {
  Batch b;
  Decoder d;
  vpx_image_t *images[BATCH_MAX + 1];
  int n;
  TASK_CHECK(batch_build(&b, 64, 48));
  TASK_CHECK(decoder_open(&d, 1));
  /* Legacy SVC usage must keep working: with batch output off, the spatial
   * layer control selects the last subframe and only one visible picture is
   * returned, exactly as before this change. */
  TASK_CHECK(vpx_codec_control(&d.ctx, VP9_DECODE_SVC_SPATIAL_LAYER, 0) ==
             VPX_CODEC_OK);
  TASK_CHECK(vpx_codec_decode(&d.ctx, b.sf.data, (unsigned)b.sf.size, NULL, 0) ==
             VPX_CODEC_OK);
  n = decoder_collect(&d, images, BATCH_MAX + 1);
  TASK_CHECK(n == 1);
  TASK_CHECK(compare_image(images[0], 1));
  decoder_close(&d);
  batch_free(&b);
  return 0;
}

/* ---- Case registry ------------------------------------------------------ */

const struct task_case task_cases[] = {
  { "ReferenceOrder", "basic_batch", case_reference_order_basic },
  { "ReferenceOrder", "repeat_show_existing", case_reference_order_repeat_show },
  { "ReferenceOrder", "hidden_not_output", case_reference_order_hidden_not_output },
  { "ReferenceOrder", "display_order", case_reference_order_display_order },
  { "ReferenceOrder", "descriptors", case_reference_order_descriptors },
  { "ReferenceOrder", "split_batches", case_reference_order_split_batches },
  { "ReferenceOrder", "eight_subframes", case_reference_order_eight_subframes },

  { "BufferLifetime", "next_batch", case_buffer_lifetime_next_batch },
  { "BufferLifetime", "unconsumed_batch", case_buffer_lifetime_unconsumed_batch },
  { "BufferLifetime", "pixels_after_next", case_buffer_lifetime_pixels_after_next },
  { "BufferLifetime", "resize", case_buffer_lifetime_resize },
  { "BufferLifetime", "reference_refresh", case_buffer_lifetime_reference_refresh },
  { "BufferLifetime", "external_ownership", case_buffer_lifetime_external_ownership },
  { "BufferLifetime", "destroy_unconsumed", case_buffer_lifetime_destroy_unconsumed },

  { "Compatibility", "default_single", case_compat_default_single },
  { "Compatibility", "control_values", case_compat_control_values },
  { "Compatibility", "locked_after_decode", case_compat_locked_after_decode },
  { "Compatibility", "off_single_frame", case_compat_off_single_frame },
  { "Compatibility", "flush_no_restart", case_compat_flush_no_restart },
  { "Compatibility", "no_partial_list_on_error", case_compat_no_partial_list_on_error },
  { "Compatibility", "svc_incompatible", case_compat_svc_incompatible },
  { "Compatibility", "batch_after_first_decode", case_compat_batch_after_first_decode },
  { "Compatibility", "legacy_svc_decode", case_compat_legacy_svc_decode },
};

const size_t task_case_count = sizeof(task_cases) / sizeof(task_cases[0]);
