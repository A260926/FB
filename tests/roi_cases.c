/*
 * ROI feature tests.
 *
 * The tests deliberately do not use the decoder's own bit reading code: the
 * leaf syntax is parsed here independently from the coded packets so that the
 * coordinates, QP prediction chain and split/leaf decisions can be checked
 * against the ROI map.  A few boundary-filter checks use a small independent
 * deblocking reference applied to the pre-filter reconstruction.
 */

#include "../task_support/check.h"

#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>

/* The ROI loader is exercised through its public API.  Pull in the
 * implementation so the test binary is self contained. */
#include "../enc/roi.c"

#define MAX_LEAVES 20000
#define MAX_W 512
#define MAX_H 512
#define MAX_CELLS 64

/* ------------------------------------------------------------------ */
/* Small helpers                                                       */
/* ------------------------------------------------------------------ */

static const char *build_dir(void) { return ".task-build"; }

static int write_bytes(const char *path, const unsigned char *data, long n)
{
  FILE *f = fopen(path, "wb");
  if (!f) return -1;
  if (n && fwrite(data, 1, (size_t)n, f) != (size_t)n) { fclose(f); return -1; }
  fclose(f);
  return 0;
}

static long file_size(const char *path)
{
  FILE *f = fopen(path, "rb");
  long n;
  if (!f) return -1;
  if (fseek(f, 0, SEEK_END)) { fclose(f); return -1; }
  n = ftell(f);
  fclose(f);
  return n;
}

static unsigned char *read_file(const char *path, long *size)
{
  FILE *f = fopen(path, "rb");
  unsigned char *buf;
  long n;
  if (!f) return NULL;
  fseek(f, 0, SEEK_END);
  n = ftell(f);
  fseek(f, 0, SEEK_SET);
  if (n < 0) { fclose(f); return NULL; }
  buf = (unsigned char *)malloc((size_t)n + 1);
  if (!buf) { fclose(f); return NULL; }
  if (n && fread(buf, 1, (size_t)n, f) != (size_t)n) { free(buf); fclose(f); return NULL; }
  fclose(f);
  *size = n;
  return buf;
}

/* Write a synthetic raw I420 sequence.  Pattern parameters vary so that
 * encoding produces a mix of intra modes and partition sizes. */
static int make_i420(const char *path, int w, int h, int frames, int variant)
{
  FILE *f = fopen(path, "wb");
  int fr, y, x, p;
  if (!f) return -1;
  for (fr = 0; fr < frames; fr++) {
    for (y = 0; y < h; y++) {
      for (x = 0; x < w; x++) {
        int v = (x * (3 + variant) + y * 5 + fr * (7 + variant)) % 180 + 30;
        unsigned char c = (unsigned char)v;
        if (fwrite(&c, 1, 1, f) != 1) { fclose(f); return -1; }
      }
    }
    for (p = 0; p < 2; p++) {
      for (y = 0; y < (h >> 1); y++) {
        for (x = 0; x < (w >> 1); x++) {
          unsigned char c = (unsigned char)(70 + p * 50 + ((x * 3 + y + fr + variant) % 40));
          if (fwrite(&c, 1, 1, f) != 1) { fclose(f); return -1; }
        }
      }
    }
  }
  fclose(f);
  return 0;
}

/* Write a ROI map from a callback: qp(frame, cx, cy). */
struct qp_map {
  int w, h, frames;
  int (*qp)(int fr, int cx, int cy, void *ctx);
  void *ctx;
};

static int write_roi(const char *path, const struct qp_map *m)
{
  FILE *f = fopen(path, "wb");
  int cx = (m->w + 15) / 16;
  int cy = (m->h + 15) / 16;
  int fr, x, y;
  if (!f) return -1;
  fprintf(f, "THOR_ROI_V1 %d %d %d\n", m->w, m->h, m->frames);
  for (fr = 0; fr < m->frames; fr++) {
    for (y = 0; y < cy; y++) {
      for (x = 0; x < cx; x++) {
        fprintf(f, "%d%c", m->qp(fr, x, y, m->ctx), x + 1 == cx ? '\n' : ' ');
      }
    }
  }
  fclose(f);
  return 0;
}

static int run_cmd(const char *cmd)
{
  return system(cmd);
}

/* ------------------------------------------------------------------ */
/* Independent bit reader (packet payloads)                            */
/* ------------------------------------------------------------------ */

typedef struct {
  const unsigned char *d;
  long nbits;
  long pos;
} bitreader;

static void br_init(bitreader *b, const unsigned char *d, long nbits)
{
  b->d = d; b->nbits = nbits; b->pos = 0;
}

static unsigned int br_bit(bitreader *b)
{
  unsigned int v;
  if (b->pos >= b->nbits) return 0;
  v = (b->d[b->pos >> 3] >> (7 - (b->pos & 7))) & 1;
  b->pos++;
  return v;
}

static unsigned int br_bits(bitreader *b, int n)
{
  unsigned int v = 0;
  int i;
  for (i = 0; i < n; i++) v = (v << 1) | br_bit(b);
  return v;
}

static unsigned int br_show(bitreader *b, int n)
{
  long save = b->pos;
  unsigned int v = br_bits(b, n);
  b->pos = save;
  return v;
}

static void br_skip(bitreader *b, int n) { b->pos += n; if (b->pos > b->nbits) b->pos = b->nbits; }

/* Same variable-length code as the codec (getvlc.c / putvlc.c). */
static unsigned int get_vlc_t(bitreader *b, int n)
{
  unsigned int val = 0, e = 5;
  int diff = 0;
  switch (n) {
  case 6:
  case 7:
    if (br_show(b, 2) == 2) { br_skip(b, 2); return 0; }
    if (n == 6) { diff = 1; n = 2; }
    else {
      if (br_show(b, 3) == 6) { br_skip(b, 3); return 1; }
      if (br_show(b, 3) == 7) { br_skip(b, 3); return 2 + (int)br_bit(b); }
      diff = 4; n = 3;
    }
    /* fallthrough */
  case 0: case 1: case 2: case 3: case 4: case 5:
    while (!br_bit(b)) val++;
    if (val <= e) val = (val << n) + br_bits(b, (int)n);
    else val = (((e - 1) + (1u << (val - e))) << n) + br_bits(b, (int)(n + val - e));
    break;
  case 8:
    while (!br_bit(b) && ++val < 4) ;
    val = (val * 2 + br_bit(b)) ^ (val > 2 ? 14 : 0);
    break;
  case 10:
    while (!br_bit(b)) val++;
    if (val) val = (1u << val) - 1 + br_bits(b, (int)val);
    break;
  case 11: case 12: case 13: case 14: case 15: case 16: case 17: case 18:
    while (!br_bit(b) && ++val < (unsigned int)n - 10) ;
    break;
  default:
    break;
  }
  return val - (unsigned int)diff;
}

static unsigned int get_flc_t(bitreader *b, int n) { return br_bits(b, n); }

/* Consume one coefficient block exactly as read_coeff does. */
static void skip_coeff(bitreader *b, int size, int type)
{
  int qsize = size < 16 ? size : 16;
  int N = qsize * qsize;
  int chroma_flag = type & 1;
  int intra_flag = (type >> 1) & 1;
  int vlc_adaptive = intra_flag && !chroma_flag;
  int pos = 0;
  int level_mode = 1, level = 1;

  if (chroma_flag) {
    if (br_bit(b)) {
      br_bit(b); /* sign */
      pos = N;
    }
  }
  while (pos < N) {
    if (level_mode) {
      while (pos < N && level > 0) {
        level = (int)get_vlc_t(b, vlc_adaptive);
        if (level) br_bit(b); /* sign */
        if (!chroma_flag) vlc_adaptive = level > 3;
        pos++;
      }
    }
    if (pos >= N) break;
    {
      int eob_pos = chroma_flag ? 0 : 2;
      int code = (chroma_flag && size <= 8) ? (int)get_vlc_t(b, 10) : (int)get_vlc_t(b, 6);
      int run, levelFlag;
      if (code == eob_pos) break;
      if (code > eob_pos) code -= 1;
      levelFlag = (code % 5) == 4;
      run = levelFlag ? code / 5 : 4 * (code / 5) + code % 5;
      pos += run;
      if (levelFlag) {
        int tmp = (int)get_vlc_t(b, 0);
        level = (tmp >> 1) + 2;
        (void)tmp;
      }
      else {
        level = 1;
        br_bit(b); /* sign */
      }
      level_mode = level > 1;
      pos++;
    }
  }
}

/* ------------------------------------------------------------------ */
/* Independent leaf parser                                             */
/* ------------------------------------------------------------------ */

typedef struct {
  int size;
  int xpos, ypos;
  int qp;
  int mode;      /* 0 skip, 1 intra, 2 inter, 4 merge (codec order) */
  int tb_split;
  int cbp_y, cbp_u, cbp_v;
  int bwidth, bheight;
  int frame;
} leaf_t;

typedef struct {
  leaf_t leaves[MAX_LEAVES];
  int num_leaves;
  int overflow;
} leaf_list;

typedef struct {
  /* sequence header */
  int roi_enabled, roi_version;
  int width, height, log2_sb;
  int pb_split, tb_enable, max_num_ref, interp_ref, max_delta_qp;
  int deblocking, clpf, use_ctx, bipred, qmtx, subsample;
  int num_reorder, cfl_intra, cfl_inter, bitdepth, input_bitdepth;
  /* per-frame */
  int frame_type, frame_qp, num_intra_modes, num_ref;
  int qpb;
  /* deblock grid for the current (intra-only) frame */
  unsigned char *db_mode;
  unsigned char *db_cbp;
  unsigned char *db_size;
  unsigned char *db_tb;
  unsigned char *db_qp;
  int gw, gh; /* grid in 4x4 units */
  leaf_list *out;
  int frame_ok;
} parser_t;

static int cell_qp_expected(const struct qp_map *m, int fr, int cx, int cy)
{
  return m->qp(fr, cx, cy, m->ctx);
}

static void fill_db_grid(parser_t *p, const leaf_t *lf)
{
  int m, n;
  int posy = lf->ypos / 4, posx = lf->xpos / 4;
  int bwidth = lf->xpos + lf->size <= p->width ? lf->size : p->width - lf->xpos;
  int bheight = lf->ypos + lf->size <= p->height ? lf->size : p->height - lf->ypos;
  if (bwidth < 0) bwidth = 0;
  if (bheight < 0) bheight = 0;
  for (m = 0; m < bheight / 4; m++) {
    for (n = 0; n < bwidth / 4; n++) {
      int idx = (posy + m) * p->gw + posx + n;
      p->db_mode[idx] = (unsigned char)lf->mode;
      p->db_cbp[idx] = (unsigned char)lf->cbp_y;
      p->db_size[idx] = (unsigned char)lf->size;
      p->db_tb[idx] = (unsigned char)lf->tb_split;
      p->db_qp[idx] = (unsigned char)lf->qp;
    }
  }
}

/* Parse one intra-only leaf body after its mode field (delta-QP already
 * consumed for ROI streams). */
static int parse_intra_body(parser_t *p, bitreader *b, int size, int ypos, int xpos, leaf_t *lf)
{
  (void)ypos; (void)xpos;
  int cbp_table[8] = {1, 0, 5, 2, 6, 3, 7, 4};
  int code, tmp, cbp_y, cbp_u, cbp_v, tb_split = 0;
  int sizeC = size >> 1;
  int ctx_cbp_zero = 0; /* use_block_contexts disabled in these tests */

  if (p->num_intra_modes <= 4)
    (void)get_flc_t(b, 2);
  else
    (void)get_vlc_t(b, 8);

  if (p->subsample == 400) {
    cbp_y = (int)get_flc_t(b, 1);
    if (p->tb_enable && cbp_y) {
      tb_split = (int)get_flc_t(b, 1);
      cbp_y &= !tb_split;
    }
    cbp_u = cbp_v = 0;
  }
  else {
    code = (int)get_vlc_t(b, 0);
    if (p->tb_enable) {
      tb_split = code == 2;
      if (code > 2) code -= 1;
    }
    if (tb_split) {
      cbp_y = cbp_u = cbp_v = 1;
    }
    else {
      if (ctx_cbp_zero && code < 2) code = 1 - code;
      tmp = 0;
      while (tmp < 8 && code != cbp_table[tmp]) tmp++;
      cbp_y = (tmp >> 0) & 1;
      cbp_u = (tmp >> 1) & 1;
      cbp_v = (tmp >> 2) & 1;
    }
  }

  if (!tb_split) {
    if (cbp_y) skip_coeff(b, size, (1 << 1) | 0);
    if (cbp_u) skip_coeff(b, sizeC, (1 << 1) | 1);
    if (cbp_v) skip_coeff(b, sizeC, (1 << 1) | 1);
  }
  else {
    int index;
    for (index = 0; index < 4; index++) {
      if (sizeC > 4) {
        code = (int)get_vlc_t(b, 0);
        tmp = 0;
        while (code != cbp_table[tmp] && tmp < 8) tmp++;
        if (ctx_cbp_zero && tmp < 2) tmp = 1 - tmp;
        cbp_y = (tmp >> 0) & 1;
        cbp_u = (tmp >> 1) & 1;
        cbp_v = (tmp >> 2) & 1;
        if (cbp_y) skip_coeff(b, size / 2, (1 << 1) | 0);
        if (cbp_u) skip_coeff(b, (size >> 1) / 2, (1 << 1) | 1);
        if (cbp_v) skip_coeff(b, (size >> 1) / 2, (1 << 1) | 1);
      }
      else {
        cbp_y = (int)get_flc_t(b, 1);
        if (cbp_y) skip_coeff(b, size / 2, (1 << 1) | 0);
      }
    }
    if (sizeC <= 4) {
      int v = (int)get_vlc_t(b, 13);
      cbp_u = v & 1;
      cbp_v = (v >> 1) & 1;
      if (cbp_u) skip_coeff(b, sizeC, (1 << 1) | 1);
      if (cbp_v) skip_coeff(b, sizeC, (1 << 1) | 1);
    }
    cbp_y = cbp_u = cbp_v = 1;
  }

  lf->tb_split = tb_split;
  lf->cbp_y = cbp_y;
  lf->cbp_u = cbp_u;
  lf->cbp_v = cbp_v;
  return 0;
}

static int parse_leaf_payload(parser_t *p, bitreader *b, int size, int ypos, int xpos,
                              const struct qp_map *map, int frame_idx)
{
  leaf_t lf;
  int decode_this_size = (ypos + size <= p->height) && (xpos + size <= p->width);
  int delta, qp;
  int cx, cy, cx0, cy0, cx1, cy1;

  memset(&lf, 0, sizeof(lf));
  lf.size = size;
  lf.xpos = xpos;
  lf.ypos = ypos;
  lf.mode = 1; /* intra */

  if (!decode_this_size)
    return 0; /* no leaf coded */

  delta = (int)get_vlc_t(b, 0);
  if (delta) delta = br_bit(b) ? -delta : delta;

  qp = p->qpb + delta;
  if (qp < 0 || qp > 51) return -1;
  p->qpb = qp;

  /* The leaf must use the ROI cell QP for every visible cell it covers, and
   * all those cells must share a QP. */
  cx0 = xpos >> 4;
  cy0 = ypos >> 4;
  cx1 = ((xpos + size <= p->width ? xpos + size : p->width) - 1) >> 4;
  cy1 = ((ypos + size <= p->height ? ypos + size : p->height) - 1) >> 4;
  if (cx1 < cx0) cx1 = cx0;
  if (cy1 < cy0) cy1 = cy0;
  for (cy = cy0; cy <= cy1; cy++) {
    for (cx = cx0; cx <= cx1; cx++) {
      if (cell_qp_expected(map, frame_idx, cx, cy) != qp)
        return -2;
    }
  }

  if (p->frame_type == 0) {
    if (parse_intra_body(p, b, size, ypos, xpos, &lf)) return -1;
  }
  else {
    /* Natural P-frame test: only skip leaves, with a single candidate, so no
     * skip index bits and no residual syntax. */
    lf.mode = 0;
    lf.tb_split = 0;
    lf.cbp_y = lf.cbp_u = lf.cbp_v = 0;
  }
  lf.qp = qp;
  lf.frame = frame_idx;

  if (p->out) {
    if (p->out->num_leaves >= MAX_LEAVES) { p->out->overflow = 1; return -1; }
    p->out->leaves[p->out->num_leaves++] = lf;
  }
  fill_db_grid(p, &lf);
  return 0;
}

static int parse_block_tree(parser_t *p, bitreader *b, int size, int ypos, int xpos,
                            const struct qp_map *map, int frame_idx);

static int split_subtree(parser_t *p, bitreader *b, int size, int ypos, int xpos,
                         const struct qp_map *map, int frame_idx)
{
  int ns = size / 2;
  if (parse_block_tree(p, b, ns, ypos + 0 * ns, xpos + 0 * ns, map, frame_idx)) return -1;
  if (parse_block_tree(p, b, ns, ypos + ns, xpos + 0 * ns, map, frame_idx)) return -1;
  if (parse_block_tree(p, b, ns, ypos + 0 * ns, xpos + ns, map, frame_idx)) return -1;
  if (parse_block_tree(p, b, ns, ypos + ns, xpos + ns, map, frame_idx)) return -1;
  return 0;
}

static int parse_block_tree(parser_t *p, bitreader *b, int size, int ypos, int xpos,
                            const struct qp_map *map, int frame_idx)
{
  int split_flag = 0;
  int decode_this_size;
  int decode_rectangular_size;
  int leaf;

  if (ypos >= p->height || xpos >= p->width)
    return 0;
  decode_this_size = (ypos + size <= p->height) && (xpos + size <= p->width);
  decode_rectangular_size = !decode_this_size && p->frame_type != 0;

  if (p->frame_type == 0) {
    if (size > 8 && decode_this_size) split_flag = (int)get_flc_t(b, 1);
    else split_flag = !decode_this_size;
  }
  else {
    /* P frames: derive the split/skip decision the same way the decoder
     * does.  Only skip leaves are used by the natural tests, which is enough
     * to check the skip-leaf delta-QP rule and per-frame prediction reset. */
    int split_possible = size > 8;

    int maxbit = 2 + p->num_ref + (split_possible ? 1 : 0);
    int code;
    if (!decode_this_size) {
      split_flag = !(int)get_flc_t(b, 1);
      if (!split_flag) return 0;
      return split_subtree(p, b, size, ypos, xpos, map, frame_idx);
    }
    code = (int)get_vlc_t(b, 10 + maxbit);
    if (split_possible && code == 1)
      split_flag = 1;
    else {
      /* Evaluate the super-mode for a skip leaf only. */
      if (!split_possible && code > 0) code += 1;
      if (code != 0) return -1;
      /* Skip index bits depend on the neighbour vectors; the natural test
       * uses the first block of the picture, which has one candidate. */
      split_flag = 0;
    }
  }

  if (split_flag && size >= 8) {
    return split_subtree(p, b, size, ypos, xpos, map, frame_idx);
  }
  else if (decode_this_size || decode_rectangular_size) {
    leaf = !(split_flag && size >= 8) && (decode_this_size || decode_rectangular_size);
    if (!leaf) return 0;
    if (parse_leaf_payload(p, b, size, ypos, xpos, map, frame_idx)) return -1;
  }
  return 0;
}

/* Split the file into length-prefixed packets. */
static int packetize(const unsigned char *data, long n, const unsigned char **pkts, long *lens, int max)
{
  long pos = 0;
  int count = 0;
  while (pos + 4 <= n && count < max) {
    long len = ((long)data[pos] << 24) | ((long)data[pos + 1] << 16) |
               ((long)data[pos + 2] << 8) | data[pos + 3];
    pos += 4;
    if (len < 0 || pos + len > n) return -1;
    pkts[count] = data + pos;
    lens[count] = len;
    pos += len;
    count++;
  }
  return count;
}

/* Parse the sequence header (first packet only). */
static int parse_seq_header(parser_t *p, bitreader *b)
{
  memset(p, 0, sizeof(*p));
  p->roi_version = 0;
  if (br_show(b, 16) == 0 && br_show(b, 24) == 0x52) {
    br_skip(b, 16);
    if (get_flc_t(b, 16) != 0x5251) return -1;
    p->roi_version = (int)get_flc_t(b, 8);
    if (p->roi_version != 1) return -1;
    p->roi_enabled = 1;
  }
  p->width = (int)get_flc_t(b, 16);
  p->height = (int)get_flc_t(b, 16);
  p->log2_sb = (int)get_flc_t(b, 3);
  p->pb_split = (int)get_flc_t(b, 1);
  p->tb_enable = (int)get_flc_t(b, 1);
  p->max_num_ref = (int)get_flc_t(b, 2) + 1;
  p->interp_ref = (int)get_flc_t(b, 2);
  p->max_delta_qp = (int)get_flc_t(b, 1);
  p->deblocking = (int)get_flc_t(b, 1);
  p->clpf = (int)get_flc_t(b, 1);
  p->use_ctx = (int)get_flc_t(b, 1);
  p->bipred = (int)get_flc_t(b, 2);
  p->qmtx = (int)get_flc_t(b, 1);
  if (p->qmtx) (void)get_flc_t(b, 6);
  p->subsample = (int)get_flc_t(b, 2);
  p->subsample = (p->subsample & 1) * 20 + (p->subsample & 2) * 22 +
                 ((p->subsample & 3) == 3) * 2 + 400;
  p->num_reorder = (int)get_flc_t(b, 4);
  if (p->subsample != 400) {
    p->cfl_intra = (int)get_flc_t(b, 1);
    p->cfl_inter = (int)get_flc_t(b, 1);
  }
  p->bitdepth = get_flc_t(b, 1) ? 10 : 8;
  if (p->bitdepth == 10) p->bitdepth += 2 * get_flc_t(b, 1);
  p->input_bitdepth = get_flc_t(b, 1) ? 10 : 8;
  if (p->input_bitdepth == 10) p->input_bitdepth += 2 * get_flc_t(b, 1);
  if (p->clpf) return -1; /* tests keep CLPF out of parsed streams */
  return 0;
}

/* Parse the frame header that begins each packet. */
static int parse_frame_header(parser_t *p, bitreader *b)
{
  int i;
  p->frame_type = (int)get_flc_t(b, 1);
  p->frame_qp = (int)get_flc_t(b, 8);
  p->num_intra_modes = (int)get_flc_t(b, 4);
  p->num_ref = 0;
  if (p->frame_type != 0) {
    int r;
    p->num_ref = (int)get_flc_t(b, 2) + 1;
    for (r = 0; r < p->num_ref; r++) (void)get_flc_t(b, 6);
    if (p->num_ref == 2) {
      /* A -1 first reference (interpolated) appends a 5-bit index. */
      /* interp_ref is off in these tests, so nothing follows. */
    }
  }
  (void)get_flc_t(b, 16); /* frame number */


  /* CDEF parameters; the encoder writes 18 or 11 zero bits when off. */
  {
    int bits = 0;
    (void)get_flc_t(b, 2);
    bits = (int)get_flc_t(b, 2);
    for (i = 0; i < (1 << bits); i++) {
      (void)get_flc_t(b, 4);
      (void)get_flc_t(b, 1);
      (void)get_flc_t(b, 2);
      if (p->subsample != 400) {
        (void)get_flc_t(b, 4);
        (void)get_flc_t(b, 1);
        (void)get_flc_t(b, 2);
      }
    }
  }
  /* The encoder places the extended-marker first packet's frame header right
   * after the sequence header, so no extra alignment is present. */
  return 0;
}

/* Parse an intra-only ROI stream and validate leaf layout against the map. */
static int parse_intra_stream(const char *path, const struct qp_map *map, leaf_list *out)
{
  long n;
  unsigned char *data = read_file(path, &n);
  const unsigned char *pkts[64];
  long lens[64];
  int npk, i;
  parser_t p;
  int result = 0;

  if (!data) return -1;
  npk = packetize(data, n, pkts, lens, 64);
  if (npk != map->frames) { free(data); return -2; }

  memset(out, 0, sizeof(*out));

  for (i = 0; i < npk; i++) {
    bitreader b;
    br_init(&b, pkts[i], lens[i] * 8);
    if (i == 0) {
      if (parse_seq_header(&p, &b)) { result = -3; break; }
      if (!p.roi_enabled) { result = -4; break; }
      if (p.width != map->w || p.height != map->h) { result = -5; break; }
      p.gw = (p.width + 3) / 4;
      p.gh = (p.height + 3) / 4;
    }
    if (parse_frame_header(&p, &b)) { result = -9; break; }
    p.db_mode = (unsigned char *)calloc((size_t)p.gw * p.gh, 1);
    p.db_cbp = (unsigned char *)calloc((size_t)p.gw * p.gh, 1);
    p.db_size = (unsigned char *)calloc((size_t)p.gw * p.gh, 1);
    p.db_tb = (unsigned char *)calloc((size_t)p.gw * p.gh, 1);
    p.db_qp = (unsigned char *)calloc((size_t)p.gw * p.gh, 1);
    if (!p.db_mode || !p.db_cbp || !p.db_size || !p.db_tb || !p.db_qp) { result = -7; break; }


    p.out = out;
    p.qpb = p.frame_qp;

    {
      int sb = 1 << p.log2_sb;
      int nsh = (p.width + sb - 1) / sb;
      int nsv = (p.height + sb - 1) / sb;
      int sy, sx;
      for (sy = 0; sy < nsv && !result; sy++)
        for (sx = 0; sx < nsh && !result; sx++)
          if (parse_block_tree(&p, &b, sb, sy * sb, sx * sb, map, i)) result = -8;
    }
    /* Every frame starts its predictor at the frame-header QP. */
    free(p.db_mode); free(p.db_cbp); free(p.db_size); free(p.db_tb); free(p.db_qp);
    if (result) break;
  }
  free(data);
  return result;
}

/* Coverage and uniformity checks shared by syntax cases. */
static int check_coverage(const struct qp_map *map, const leaf_list *ll, int frame)
{
  int cx = (map->w + 15) / 16;
  int cy = (map->h + 15) / 16;
  int x, y, k;
  int covered[MAX_CELLS][MAX_CELLS];
  int qp_seen[MAX_CELLS][MAX_CELLS];
  if (cx > MAX_CELLS || cy > MAX_CELLS) return -1;
  memset(covered, 0, sizeof(covered));
  for (y = 0; y < cy; y++)
    for (x = 0; x < cx; x++) qp_seen[y][x] = -1;

  /* Only leaves of the requested frame are inspected; callers set up a fresh
   * list per frame where needed. */
  for (k = 0; k < ll->num_leaves; k++) {
    const leaf_t *lf = &ll->leaves[k];
    int x0, y0, x1, y1;
    if (lf->frame != frame) continue;
    x0 = lf->xpos; y0 = lf->ypos;
    x1 = x0 + lf->size; y1 = y0 + lf->size;
    int ix0, iy0;
    if (x1 > map->w) x1 = map->w;
    if (y1 > map->h) y1 = map->h;
    if (x0 >= x1 || y0 >= y1) continue;
    for (iy0 = y0 >> 4; iy0 <= (y1 - 1) >> 4; iy0++) {
      for (ix0 = x0 >> 4; ix0 <= (x1 - 1) >> 4; ix0++) {
        int w0 = x0 > ix0 * 16 ? x0 : ix0 * 16;
        int h0 = y0 > iy0 * 16 ? y0 : iy0 * 16;
        int w1 = x1 < (ix0 + 1) * 16 ? x1 : (ix0 + 1) * 16;
        int h1 = y1 < (iy0 + 1) * 16 ? y1 : (iy0 + 1) * 16;
        int area = (w1 - w0) * (h1 - h0);
        if (area <= 0) continue;
        covered[iy0][ix0] += area;
        if (qp_seen[iy0][ix0] < 0) qp_seen[iy0][ix0] = lf->qp;
        else if (qp_seen[iy0][ix0] != lf->qp) return -2;
        if (lf->qp != cell_qp_expected(map, frame, ix0, iy0)) return -3;
      }
    }
  }
  for (y = 0; y < cy; y++) {
    for (x = 0; x < cx; x++) {
      int w = (x + 1) * 16 <= map->w ? 16 : map->w - x * 16;
      int h = (y + 1) * 16 <= map->h ? 16 : map->h - y * 16;
      if (covered[y][x] != w * h) {
        return -4;
      }
      if (qp_seen[y][x] < 0) return -5;
    }
  }
  return 0;
}

/* ------------------------------------------------------------------ */
/* ROI map generators for test cases                                  */
/* ------------------------------------------------------------------ */

static int qp_interleave(int fr, int cx, int cy, void *ctx)
{
  int mode = *(int *)ctx;
  switch (mode) {
  case 0: {
    int v[4] = {0, 51, 20, 51};
    return v[(cx + 2 * cy + fr) % 4];
  }
  case 1: {
    /* Blocks of 2x2 identical cells with frame-dependent offsets. */
    int base[4] = {5, 18, 33, 51};
    return base[((cx / 2) + 2 * (cy / 2)) % 4];
  }
  case 2: {
    /* Constant map, alternating between two QPs per frame. */
    return (fr & 1) ? 51 : 0;
  }
  case 3: {
    /* Mostly constant with a few isolated differing cells. */
    if ((cx * 7 + cy * 5 + fr) % 11 == 0) return 44;
    return 12;
  }
  default:
    return (cx * 13 + cy * 7 + fr * 3) % 52;
  }
}

static int qp_edges(int fr, int cx, int cy, void *ctx)
{
  (void)fr;
  int *dims = (int *)ctx;
  int w = dims[0], h = dims[1];
  int last_x = (w + 15) / 16 - 1;
  int last_y = (h + 15) / 16 - 1;
  if (cx == last_x || cy == last_y) return 40;
  if (cx == 0 && cy == 0) return 8;
  return 24;
}

/* ------------------------------------------------------------------ */
/* Crafted stream bit writer                                           */
/* ------------------------------------------------------------------ */

typedef struct {
  unsigned char data[4096];
  long bitpos;
} bitwriter;

static void bw_init(bitwriter *w) { memset(w, 0, sizeof(*w)); w->bitpos = 0; }
static void bw_bits(bitwriter *w, unsigned int v, int n)
{
  int i;
  for (i = n - 1; i >= 0; i--) {
    if ((v >> i) & 1)
      w->data[w->bitpos >> 3] |= (unsigned char)(1 << (7 - (w->bitpos & 7)));
    w->bitpos++;
  }
}
static unsigned int log2u(unsigned int x)
{
  unsigned int c = 0;
  while (x >>= 1) c++;
  return c;
}

static void bw_vlc(bitwriter *w, int n, unsigned int cn)
{
  unsigned int e = 5;
  if (n >= 10) {
    if (cn == (unsigned)n - 10) bw_bits(w, 0, n - 10);
    else bw_bits(w, 1, (int)cn + 1);
    return;
  }
  if (n == 6 || n == 7) {
    if (!cn) { bw_bits(w, 2, 2); return; }
    /* Only simple codes are needed by the crafted stream. */
    if (n == 6) { cn++; n = 2; }
    else {
      if (cn == 1) { bw_bits(w, 6, 3); return; }
      cn += 4; n = 3;
    }
  }
  if (cn < e * (1u << n)) {
    unsigned int tmp = 1u << n;
    unsigned int code = tmp + (cn & (tmp - 1));
    int len = 1 + n + (int)(cn >> n);
    bw_bits(w, code, len);
  }
  else {
    unsigned int code = cn - (e * (1u << n)) + (1u << n);
    int len = (int)(e - n) + 1 + 2 * (int)log2u(code);
    bw_bits(w, code, len);
  }
}

/* Build the minimal ROI stream used for negative decoder tests. */
static int build_crafted_skip_stream(const char *path, int frame_qp, int delta)
{
  bitwriter w;
  int payload, i;
  int refs = 1;
  bw_init(&w);
  /* marker */
  bw_bits(&w, 0, 16);
  bw_bits(&w, 0x5251, 16);
  bw_bits(&w, 1, 8);
  /* sequence header: 8x8 */
  bw_bits(&w, 8, 16);
  bw_bits(&w, 8, 16);
  bw_bits(&w, 6, 3);         /* log2_sb_size */
  bw_bits(&w, 0, 1);         /* pb_split */
  bw_bits(&w, 0, 1);         /* tb_split */
  bw_bits(&w, refs - 1, 2);  /* max_num_ref */
  bw_bits(&w, 0, 2);         /* interp_ref */
  bw_bits(&w, 0, 1);         /* max_delta_qp flag */
  bw_bits(&w, 0, 1);         /* deblocking */
  bw_bits(&w, 0, 1);         /* clpf */
  bw_bits(&w, 0, 1);         /* use_block_contexts */
  bw_bits(&w, 0, 2);         /* bipred */
  bw_bits(&w, 0, 1);         /* qmtx */
  bw_bits(&w, 1, 2);         /* subsample 420 */
  bw_bits(&w, 0, 4);         /* num_reorder */
  bw_bits(&w, 1, 1);         /* cfl_intra */
  bw_bits(&w, 0, 1);         /* cfl_inter */
  bw_bits(&w, 0, 1);         /* bitdepth != 8 */
  bw_bits(&w, 0, 1);         /* input_bitdepth != 8 */
  /* frame header: P frame */
  bw_bits(&w, 1, 1);         /* not I */
  bw_bits(&w, frame_qp, 8);
  bw_bits(&w, 4, 4);         /* num_intra_modes */
  bw_bits(&w, refs - 1, 2);  /* num_ref */
  bw_bits(&w, 1, 6);         /* ref array entry: reference index 0 */
  bw_bits(&w, 0, 16);        /* frame number */
  /* cdef params: 18 zero bits (cdef off, 420) */
  for (i = 0; i < 18; i++) bw_bits(&w, 0, 1);
  /* Block tree: 64 -> 32 -> 16 -> 8, splitting at each level.  For a P frame
   * with one reference the super-mode code uses get_vlc(10 + 2 + 1 + 1) = 14
   * while a split is possible; split is code 1.  At 8x8 split is no longer
   * possible, so the table becomes get_vlc(13) and skip is code 0. */
  bw_vlc(&w, 14, 1);
  bw_vlc(&w, 14, 1);
  bw_vlc(&w, 14, 1);
  bw_vlc(&w, 13, 0);
  /* No skip index bits (single candidate). */
  /* ROI leaf delta-QP. */
  bw_vlc(&w, 0, delta > 0 ? (unsigned)delta : (unsigned)(-delta));
  if (delta) bw_bits(&w, delta < 0, 1);

  payload = (int)((w.bitpos + 7) / 8);
  if (payload > (int)sizeof(w.data)) return -1;
  {
    FILE *f = fopen(path, "wb");
    unsigned char len[4];
    if (!f) return -1;
    len[0] = (unsigned char)(payload >> 24);
    len[1] = (unsigned char)(payload >> 16);
    len[2] = (unsigned char)(payload >> 8);
    len[3] = (unsigned char)payload;
    if (fwrite(len, 1, 4, f) != 4 || fwrite(w.data, 1, (size_t)payload, f) != (size_t)payload) {
      fclose(f);
      return -1;
    }
    fclose(f);
  }
  return 0;
}

/* ------------------------------------------------------------------ */
/* CLI helpers                                                         */
/* ------------------------------------------------------------------ */

static int encode_roi(const char *in, const char *out, const char *rec,
                      const char *roi, int w, int h, int n, int qp,
                      const char *extra)
{
  char cmd[1024];
  snprintf(cmd, sizeof(cmd),
           "%s/Thorenc -if %s -of %s -rf %s -width %d -height %d -n %d -qp %d "
           "-encoder_speed 2 -cdef 0 -log2_sb_size 6 -roi %s %s > %s/enc.log 2>&1",
           build_dir(), in, out, rec, w, h, n, qp, roi, extra ? extra : "", build_dir());
  return run_cmd(cmd);
}

static int encode_plain(const char *in, const char *out, const char *rec,
                        int w, int h, int n, int qp, const char *extra)
{
  char cmd[1024];
  snprintf(cmd, sizeof(cmd),
           "%s/Thorenc -if %s -of %s -rf %s -width %d -height %d -n %d -qp %d "
           "-encoder_speed 2 -cdef 0 %s > %s/enc.log 2>&1",
           build_dir(), in, out, rec, w, h, n, qp, extra ? extra : "", build_dir());
  return run_cmd(cmd);
}

static int decode_stream(const char *bit, const char *out)
{
  char cmd[1024];
  snprintf(cmd, sizeof(cmd), "%s/Thordec %s %s > %s/dec.log 2>&1",
           build_dir(), bit, out, build_dir());
  return run_cmd(cmd);
}

static int files_equal(const char *a, const char *b, long *size_out)
{
  long na, nb, i;
  unsigned char *ba = read_file(a, &na);
  unsigned char *bb = read_file(b, &nb);
  int eq = 1;
  if (!ba || !bb) { free(ba); free(bb); return 0; }
  if (na != nb) eq = 0;
  else for (i = 0; i < na; i++) if (ba[i] != bb[i]) { eq = 0; break; }
  if (size_out) *size_out = na;
  free(ba);
  free(bb);
  return eq;
}

/* ------------------------------------------------------------------ */
/* grid: ROI map loading and validation                                */
/* ------------------------------------------------------------------ */

static int load_and_check(const char *text, int w, int h, int frames,
                          int expect_ok, int q0, int q1)
{
  const char *path = ".task-build/roi_case.txt";
  thor_roi_t *roi = (thor_roi_t *)0x1;
  int rc;
  write_bytes(path, (const unsigned char *)text, (long)strlen(text));
  rc = thor_roi_load(path, w, h, frames, &roi);
  if (!expect_ok) {
    TASK_CHECK(rc < 0);
    TASK_CHECK(roi == NULL);
  }
  else {
    TASK_CHECK(rc == 0);
    TASK_CHECK(roi != NULL);
    if (roi) {
      TASK_CHECK(thor_roi_qp(roi, 0, 0, 0) == q0);
      TASK_CHECK(thor_roi_qp(roi, 0, 1, 0) == q1);
      TASK_CHECK(thor_roi_qp(roi, -1, 0, 0) == -1);
      TASK_CHECK(thor_roi_qp(roi, 999, 0, 0) == -1);
      TASK_CHECK(thor_roi_qp(roi, 0, -1, 0) == -1);
      TASK_CHECK(thor_roi_qp(roi, 0, 2, 0) == -1);
      TASK_CHECK(thor_roi_qp(NULL, 0, 0, 0) == -1);
      thor_roi_free(roi);
    }
  }
  return 0;
}

static int case_grid_api(void)
{
  TASK_CHECK(load_and_check("THOR_ROI_V1 32 16 1\n14 37\n", 32, 16, 1, 1, 14, 37) == 0);
  TASK_CHECK(load_and_check("THOR_ROI_V1 32 16 2\n14 37\n0 51\n", 32, 16, 2, 1, 14, 37) == 0);
  TASK_CHECK(load_and_check("THOR_ROI_V1 32 16 1\n14 37", 32, 16, 1, 1, 14, 37) == 0);
  TASK_CHECK(load_and_check("THOR_ROI_V1\t32\n16\r\n1 \t 14\n37 \n\n", 32, 16, 1, 1, 14, 37) == 0);
  return 0;
}

static int case_grid_geometry(void)
{
  /* 24x24 -> 2x2 cells; only 4 values required. */
  TASK_CHECK(load_and_check("THOR_ROI_V1 24 24 1\n1 2 3 4\n", 24, 24, 1, 1, 1, 2) == 0);
  /* Width/height/frames mismatches are rejected. */
  TASK_CHECK(load_and_check("THOR_ROI_V1 32 16 1\n14 37\n", 32, 24, 1, 0, 0, 0) == 0);
  TASK_CHECK(load_and_check("THOR_ROI_V1 32 16 1\n14 37\n", 40, 16, 1, 0, 0, 0) == 0);
  TASK_CHECK(load_and_check("THOR_ROI_V1 32 16 2\n14 37\n14 37\n", 32, 16, 1, 0, 0, 0) == 0);
  TASK_CHECK(load_and_check("THOR_ROI_V1 32 16 1\n14 37\n", 32, 16, 2, 0, 0, 0) == 0);
  /* Non multiple-of-8 geometry is rejected. */
  TASK_CHECK(load_and_check("THOR_ROI_V1 12 12 1\n1 2\n", 12, 12, 1, 0, 0, 0) == 0);
  return 0;
}

static int case_grid_values(void)
{
  /* Out-of-range values. */
  TASK_CHECK(load_and_check("THOR_ROI_V1 32 16 1\n14 52\n", 32, 16, 1, 0, 0, 0) == 0);
  TASK_CHECK(load_and_check("THOR_ROI_V1 32 16 1\n14 -1\n", 32, 16, 1, 0, 0, 0) == 0);
  TASK_CHECK(load_and_check("THOR_ROI_V1 32 16 1\n14 999999999\n", 32, 16, 1, 0, 0, 0) == 0);
  /* Too few / too many values. */
  TASK_CHECK(load_and_check("THOR_ROI_V1 32 16 1\n14\n", 32, 16, 1, 0, 0, 0) == 0);
  TASK_CHECK(load_and_check("THOR_ROI_V1 32 16 1\n14 37 10\n", 32, 16, 1, 0, 0, 0) == 0);
  TASK_CHECK(load_and_check("THOR_ROI_V1 32 16 1\n14 37\n0\n", 32, 16, 1, 0, 0, 0) == 0);
  /* Junk / malformed tokens. */
  TASK_CHECK(load_and_check("THOR_ROI_V1 32 16 1\n14 37x\n", 32, 16, 1, 0, 0, 0) == 0);
  TASK_CHECK(load_and_check("THOR_ROI_V1 32 16 1\n14,37\n", 32, 16, 1, 0, 0, 0) == 0);
  TASK_CHECK(load_and_check("BAD_ROI 32 16 1\n14 37\n", 32, 16, 1, 0, 0, 0) == 0);
  TASK_CHECK(load_and_check("THOR_ROI_V1 32 16 1\n", 32, 16, 1, 0, 0, 0) == 0);
  TASK_CHECK(load_and_check("THOR_ROI_V2 32 16 1\n14 37\n", 32, 16, 1, 0, 0, 0) == 0);
  return 0;
}

/* ------------------------------------------------------------------ */
/* syntax: parse real leaf syntax from produced streams                */
/* ------------------------------------------------------------------ */

static struct {
  int w, h, frames;
  int mode;
} map_ctx;

static int map_qp_default(int fr, int cx, int cy, void *ctx)
{
  (void)ctx;
  return qp_interleave(fr, cx, cy, &map_ctx.mode);
}
static int qp_uniform(int fr, int cx, int cy, void *ctx) { (void)fr; (void)cx; (void)cy; (void)ctx; return 24; }

static int do_syntax_encode(const char *tag, int w, int h, int frames, int mapmode,
                            int qp, int extra_intra, const char *extra,
                            leaf_list *out, struct qp_map *map)
{
  char in[256], bit[256], rec[256], dec[256], roi[256];
  snprintf(in, sizeof(in), "%s/%s_in.yuv", build_dir(), tag);
  snprintf(bit, sizeof(bit), "%s/%s.bit", build_dir(), tag);
  snprintf(rec, sizeof(rec), "%s/%s_rec.yuv", build_dir(), tag);
  snprintf(dec, sizeof(dec), "%s/%s_dec.yuv", build_dir(), tag);
  snprintf(roi, sizeof(roi), "%s/%s_roi.txt", build_dir(), tag);

  memset(map, 0, sizeof(*map));
  map->w = w; map->h = h; map->frames = frames;
  map->qp = map_qp_default;
  map_ctx.w = w; map_ctx.h = h; map_ctx.frames = frames; map_ctx.mode = mapmode;
  map->ctx = &map_ctx.mode;
  if (make_i420(in, w, h, frames, 1)) return -1;
  if (write_roi(roi, map)) return -2;
  {
    char ex[256];
    if (extra_intra >= 0)
      snprintf(ex, sizeof(ex), "-intra_period %d %s", extra_intra, extra ? extra : "");
    else
      snprintf(ex, sizeof(ex), "%s", extra ? extra : "");
    if (encode_roi(in, bit, rec, roi, w, h, frames, qp, ex)) return -3;
  }
  if (decode_stream(bit, dec)) return -4;
  {
    long sz = 0;
    if (!files_equal(rec, dec, &sz)) return -5;
    if (sz != (long)w * h * 3 / 2 * frames) return -6;
  }
  return parse_intra_stream(bit, map, out);
}

static int case_syntax_mixed(void)
{
  struct qp_map map;
  leaf_list ll;
  int rc;
  int has0 = 0, has51 = 0, i;

  rc = do_syntax_encode("syn_mixed", 128, 64, 3, 0, 26, 1, NULL, &ll, &map);
  TASK_CHECK(rc == 0);
  if (rc) return 0;
  TASK_CHECK(ll.num_leaves > 0);
  TASK_CHECK(ll.overflow == 0);
  {
    int cov = check_coverage(&map, &ll, 0);
    TASK_CHECK(cov == 0);
  }
  for (i = 0; i < ll.num_leaves; i++) {
    if (ll.leaves[i].frame != 0) continue;
    if (ll.leaves[i].qp == 0) has0 = 1;
    if (ll.leaves[i].qp == 51) has51 = 1;
    TASK_CHECK(ll.leaves[i].xpos + ll.leaves[i].size <= 128);
    TASK_CHECK(ll.leaves[i].ypos + ll.leaves[i].size <= 64);
  }

  TASK_CHECK(has0 && has51);
  /* Leaves smaller than 16 are legal and stay inside one cell. */
  return 0;
}

static int case_syntax_frames(void)
{
  /* Different map per frame: qp_interleave depends on fr, and mode 2 flips
   * between 0 and 51 per frame.  Check each frame separately. */
  struct qp_map map;
  leaf_list ll;
  int rc;

  rc = do_syntax_encode("syn_frames", 96, 48, 4, 2, 20, 1, NULL, &ll, &map);
  TASK_CHECK(rc == 0);
  if (rc) return 0;
  /* Each frame's leaves are validated against that frame's map inside the
   * parser, and the predictor resets to the frame-header QP for every frame
   * (any leak would desynchronise the syntax). */
  TASK_CHECK(ll.num_leaves >= 4);
  {
    int f, k, seen[4][52];
    memset(seen, 0, sizeof(seen));
    for (k = 0; k < ll.num_leaves; k++) {
      TASK_CHECK(ll.leaves[k].frame >= 0 && ll.leaves[k].frame < 4);
      TASK_CHECK(ll.leaves[k].qp == (ll.leaves[k].frame & 1 ? 51 : 0));
      seen[ll.leaves[k].frame][ll.leaves[k].qp] = 1;
    }
    for (f = 0; f < 4; f++) {
      TASK_CHECK(seen[f][f & 1 ? 51 : 0]);
      TASK_CHECK(check_coverage(&map, &ll, f) == 0);
    }
  }
  return 0;
}

static int case_syntax_edges(void)
{
  struct qp_map map;
  leaf_list ll;
  int dims[2] = {120, 72};
  int mode = 3;
  char in[256], bit[256], rec[256], dec[256], roi[256];
  int rc;

  snprintf(in, sizeof(in), "%s/syn_edge_in.yuv", build_dir());
  snprintf(bit, sizeof(bit), "%s/syn_edge.bit", build_dir());
  snprintf(rec, sizeof(rec), "%s/syn_edge_rec.yuv", build_dir());
  snprintf(dec, sizeof(dec), "%s/syn_edge_dec.yuv", build_dir());
  snprintf(roi, sizeof(roi), "%s/syn_edge_roi.txt", build_dir());
  memset(&map, 0, sizeof(map));
  map.w = 120; map.h = 72; map.frames = 2;
  map.qp = qp_edges;
  map.ctx = dims;
  TASK_CHECK(make_i420(in, 120, 72, 2, 2) == 0);
  TASK_CHECK(write_roi(roi, &map) == 0);
  TASK_CHECK(encode_roi(in, bit, rec, roi, 120, 72, 2, 30, "-intra_period 1") == 0);
  TASK_CHECK(decode_stream(bit, dec) == 0);
  TASK_CHECK(files_equal(rec, dec, NULL));
  rc = parse_intra_stream(bit, &map, &ll);
  TASK_CHECK(rc == 0);
  if (rc) return 0;
  TASK_CHECK(check_coverage(&map, &ll, 0) == 0);
  /* Edge cells: last cell is 8 wide (120 = 7*16 + 8) and 8 high. */
  TASK_CHECK((120 + 15) / 16 == 8);
  TASK_CHECK((72 + 15) / 16 == 5);
  (void)mode;
  return 0;
}

static int qp_constant_pair(int fr, int cx, int cy, void *ctx)
{
  (void)cx; (void)cy;
  return (*(int *)ctx ^ fr) ? 51 : 0;
}

static int case_syntax_skip_natural(void)
{
  /* A still picture codes its P frames as skip.  The ROI map switches between
   * QP 0 and QP 51 across frames, so this also covers the per-frame predictor
   * reset at both QP extremes. */
  const char *in = ".task-build/syn_skipnat_in.yuv";
  const char *bit = ".task-build/syn_skipnat.bit";
  const char *rec = ".task-build/syn_skipnat_rec.yuv";
  const char *dec = ".task-build/syn_skipnat_dec.yuv";
  const char *roi = ".task-build/syn_skipnat_roi.txt";
  struct qp_map map;
  int flip = 0;
  long n;
  unsigned char *data;

  memset(&map, 0, sizeof(map));
  map.w = 64; map.h = 64; map.frames = 4;
  map.qp = qp_constant_pair;
  map.ctx = &flip; /* returns 0 for even frames, 51 for odd */
  TASK_CHECK(make_i420(in, 64, 64, 4, 0) == 0);
  /* Freeze the input so P frames are pure skip. */
  {
    FILE *f = fopen(in, "rb");
    unsigned char frame[64 * 64 * 3 / 2];
    int fr;
    TASK_CHECK(f != NULL && fread(frame, 1, sizeof(frame), f) == sizeof(frame));
    if (!f) return 0;
    fclose(f);
    f = fopen(in, "wb");
    TASK_CHECK(f != NULL);
    if (!f) return 0;
    for (fr = 0; fr < 4; fr++) TASK_CHECK(fwrite(frame, 1, sizeof(frame), f) == sizeof(frame));
    fclose(f);
  }
  TASK_CHECK(write_roi(roi, &map) == 0);
  TASK_CHECK(encode_roi(in, bit, rec, roi, 64, 64, 4, 30, "-intra_period 0") == 0);
  TASK_CHECK(decode_stream(bit, dec) == 0);
  TASK_CHECK(files_equal(rec, dec, NULL));
  {
    leaf_list ll;
    int rc2 = parse_intra_stream(bit, &map, &ll), k, skips = 0, qp0 = 0, qp51 = 0;
    TASK_CHECK(rc2 == 0);
    for (k = 0; k < ll.num_leaves; k++) {
      if (ll.leaves[k].mode == 0) skips++;
      if (ll.leaves[k].qp == 0) qp0++;
      if (ll.leaves[k].qp == 51) qp51++;
    }
    TASK_CHECK(skips > 0);
    TASK_CHECK(qp0 > 0 && qp51 > 0);
  }
  /* The stream extends the legacy format and has one packet per frame. */
  data = read_file(bit, &n);
  TASK_CHECK(data && n > 8);
  if (data) {
    TASK_CHECK(data[8] == 1); /* version byte */
    free(data);
  }
  return 0;
}

static int case_syntax_skip(void)
{
  /* Crafted P-frame stream: a single 8x8 skip leaf with a delta-QP.  The
   * stream is built bit by bit so the test reads the real leaf syntax:
   * marker, headers, split bits, skip code, then the leaf delta-QP. */
  const char *bit = ".task-build/syn_skip.bit";
  long n;
  unsigned char *data;
  bitreader b;
  parser_t p;
  int delta, qp;

  TASK_CHECK(build_crafted_skip_stream(bit, 20, 5) == 0);
  data = read_file(bit, &n);
  TASK_CHECK(data != NULL);
  if (!data) return 0;
  TASK_CHECK(n > 8);
  br_init(&b, data + 4, (n - 4) * 8);
  TASK_CHECK(parse_seq_header(&p, &b) == 0);
  TASK_CHECK(parse_frame_header(&p, &b) == 0);
  TASK_CHECK(p.roi_enabled && p.roi_version == 1);
  TASK_CHECK(p.width == 8 && p.height == 8);
  TASK_CHECK(p.frame_type == 1);
  TASK_CHECK(p.frame_qp == 20);
  /* split codes 64->32->16 (split is code 1 of get_vlc(14)) */
  TASK_CHECK(get_vlc_t(&b, 14) == 1);
  TASK_CHECK(get_vlc_t(&b, 14) == 1);
  TASK_CHECK(get_vlc_t(&b, 14) == 1);
  /* super mode skip (vlc 13 code 0) */
  TASK_CHECK(get_vlc_t(&b, 13) == 0);
  /* leaf delta-QP, then no further syntax (skip has no cbp/coeffs) */
  delta = (int)get_vlc_t(&b, 0);
  if (delta) delta = br_bit(&b) ? -delta : delta;
  qp = p.frame_qp + delta;
  TASK_CHECK(delta == 5);
  TASK_CHECK(qp == 25);
  TASK_CHECK(b.pos == b.nbits || b.pos <= b.nbits);
  free(data);

  /* The crafted stream must decode successfully. */
  TASK_CHECK(decode_stream(bit, ".task-build/syn_skip_dec.yuv") == 0);
  TASK_CHECK(file_size(".task-build/syn_skip_dec.yuv") == 8 * 8 * 3 / 2);
  return 0;
}

/* ------------------------------------------------------------------ */
/* reference: independent boundary filter + compatibility             */
/* ------------------------------------------------------------------ */

/* Minimal independent deblocking reference for intra-only pictures.  It
 * reimplements the vertical/horizontal filters with the edge QP defined as
 * the ceiling average of the two leaves' QPs. */

typedef struct {
  int w, h;
  const unsigned char *y;  /* luma plane, stride w */
  const unsigned char *u, *v; /* chroma planes, stride cw */
  int cw, ch;
  const unsigned char *db_qp;   /* 4x4 grid */
  const unsigned char *db_mode;
  const unsigned char *db_size;
  const unsigned char *db_tb;
  int gw, gh;
  unsigned char *oy;
  unsigned char *ou, *ov;
} deblock_ref;

static const int ref_chroma_qp[52] = {
  0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16,
  17, 18, 19, 20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 29,
  30, 31, 32, 33, 33, 34, 34, 35, 35, 36, 36, 37, 37, 38,
  39, 40, 41, 42, 43, 44, 45
};
static const int ref_beta[52] = {
  0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,6,7,8,9,10,11,12,13,14,15,
  16,17,18,20,22,24,26,28,30,32,34,36,38,40,42,44,46,48,50,52,54,56,58,60,62,64
};
static const int ref_tc[56] = {
  0,0,1,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17,18,20,22,24,26,28,30,32,
  36,40,44,48,52,56,60,64,68,72,80,88,96,104,112,128,144,152,160,168,176,184,
  192,200,208,216,224,232
};

static int ref_clip(int v, int lo, int hi) { return v < lo ? lo : (v > hi ? hi : v); }
static int ref_sat(int v, int bd) { int hi = (1 << bd) - 1; return v < 0 ? 0 : (v > hi ? hi : v); }
static int edge_qp_avg(int a, int b) { return (a + b + 1) >> 1; }

static void ref_deblock_luma(deblock_ref *r)
{
  int i, j, k, l, m, n;
  int stride = r->w;
  unsigned char *y = r->oy;
  memcpy(y, r->y, (size_t)r->w * r->h);

  /* vertical edges */
  for (i = 0; i < r->h; i += 8) {
    for (j = 8; j < r->w; j += 8) {
      int d15, d26;
      d15 = abs(y[(i + 1) * stride + j - 2] - y[(i + 1) * stride + j - 1]) +
            abs(y[(i + 1) * stride + j + 0] - y[(i + 1) * stride + j + 1]) +
            abs(y[(i + 5) * stride + j - 2] - y[(i + 5) * stride + j - 1]) +
            abs(y[(i + 5) * stride + j + 0] - y[(i + 5) * stride + j + 1]);
      d26 = abs(y[(i + 2) * stride + j - 2] - y[(i + 2) * stride + j - 1]) +
            abs(y[(i + 2) * stride + j + 0] - y[(i + 2) * stride + j + 1]) +
            abs(y[(i + 6) * stride + j - 2] - y[(i + 6) * stride + j - 1]) +
            abs(y[(i + 6) * stride + j + 0] - y[(i + 6) * stride + j + 1]);
      for (m = 0; m < 8; m += 4) {
        int qi = ((i + m) / 4) * r->gw + (j / 4);
        int pi = qi - 1;
        int qsize = r->db_size[qi];
        if (r->db_tb[qi] && qsize > 8) qsize /= 2;
        int interior = (j % qsize) > 0;
        int eqp = edge_qp_avg(r->db_qp[pi], r->db_qp[qi]);
        int beta = ref_beta[eqp];
        int tc = ref_tc[eqp] >> 4; /* 8-bit: tc_table[qp] >> (12-bitdepth) */
        int do_filter = !interior; /* intra mode is always true here */
        if (!do_filter) continue;
        for (k = m; k < m + 4; k++) {
          int d = (k & 1) ? d26 : d15;
          int p2, p1, p0, q0, q1, q2, delta;
          if (d >= beta) continue;
          p2 = y[(i + k) * stride + j - 3];
          p1 = y[(i + k) * stride + j - 2];
          p0 = y[(i + k) * stride + j - 1];
          q0 = y[(i + k) * stride + j + 0];
          q1 = y[(i + k) * stride + j + 1];
          q2 = y[(i + k) * stride + j + 2];
          delta = (18 * (q0 - p0) - 6 * (q1 - p1) + 0 * (q2 - p2) + 16) >> 5;
          delta = ref_clip(delta, -tc, tc);
          y[(i + k) * stride + j - 2] = (unsigned char)ref_sat(p1 + delta / 2, 8);
          y[(i + k) * stride + j - 1] = (unsigned char)ref_sat(p0 + delta, 8);
          y[(i + k) * stride + j + 0] = (unsigned char)ref_sat(q0 - delta, 8);
          y[(i + k) * stride + j + 1] = (unsigned char)ref_sat(q1 - delta / 2, 8);
        }
      }
    }
  }

  /* horizontal edges */
  for (i = 8; i < r->h; i += 8) {
    for (j = 0; j < r->w; j += 8) {
      int d15, d26;
      d15 = abs(y[(i - 2) * stride + j + 1] - y[(i - 1) * stride + j + 1]) +
            abs(y[(i + 0) * stride + j + 1] - y[(i + 1) * stride + j + 1]) +
            abs(y[(i - 2) * stride + j + 5] - y[(i - 1) * stride + j + 5]) +
            abs(y[(i + 0) * stride + j + 5] - y[(i + 1) * stride + j + 5]);
      d26 = abs(y[(i - 2) * stride + j + 2] - y[(i - 1) * stride + j + 2]) +
            abs(y[(i + 0) * stride + j + 2] - y[(i + 1) * stride + j + 2]) +
            abs(y[(i - 2) * stride + j + 6] - y[(i - 1) * stride + j + 6]) +
            abs(y[(i + 0) * stride + j + 6] - y[(i + 1) * stride + j + 6]);
      for (n = 0; n < 8; n += 4) {
        int qi = (i / 4) * r->gw + ((j + n) / 4);
        int pi = qi - r->gw;
        int qsize = r->db_size[qi];
        if (r->db_tb[qi] && qsize > 8) qsize /= 2;
        int interior = (i % qsize) > 0;
        int eqp = edge_qp_avg(r->db_qp[pi], r->db_qp[qi]);
        int beta = ref_beta[eqp];
        int tc = ref_tc[eqp] >> 4; /* 8-bit: tc_table[qp] >> (12-bitdepth) */
        if (interior) continue;
        for (l = n; l < n + 4; l++) {
          int d = (l & 1) ? d26 : d15;
          int p2, p1, p0, q0, q1, q2, delta;
          if (d >= beta) continue;
          p2 = y[(i - 3) * stride + j + l];
          p1 = y[(i - 2) * stride + j + l];
          p0 = y[(i - 1) * stride + j + l];
          q0 = y[(i + 0) * stride + j + l];
          q1 = y[(i + 1) * stride + j + l];
          q2 = y[(i + 2) * stride + j + l];
          delta = (18 * (q0 - p0) - 6 * (q1 - p1) + 0 * (q2 - p2) + 16) >> 5;
          delta = ref_clip(delta, -tc, tc);
          y[(i - 2) * stride + j + l] = (unsigned char)ref_sat(p1 + delta / 2, 8);
          y[(i - 1) * stride + j + l] = (unsigned char)ref_sat(p0 + delta, 8);
          y[(i + 0) * stride + j + l] = (unsigned char)ref_sat(q0 - delta, 8);
          y[(i + 1) * stride + j + l] = (unsigned char)ref_sat(q1 - delta / 2, 8);
        }
      }
    }
  }
}

static void ref_deblock_chroma(deblock_ref *r)
{
  int i, j, k, l, uv;
  int width = r->w, height = r->h;
  int cw = r->cw, ch = r->ch;
  for (uv = 0; uv < 2; uv++) {
    unsigned char *ysrc = (unsigned char *)(uv ? r->v : r->u);
    unsigned char *yc = (unsigned char *)(uv ? r->ov : r->ou);
    memcpy(yc, ysrc, (size_t)cw * ch);
    /* vertical */
    for (i = 0; i < height; i += 8) {
      for (j = 8; j < width; j += 8) {
        int i2 = i >> 1, j2 = j >> 1;
        int qi = (i / 4) * r->gw + (j / 4);
        int pi = qi - 1;
        int qsize = r->db_size[qi];
        if (r->db_tb[qi] && qsize > 8) qsize /= 2;
        int interior = (j % qsize) > 0;
        int eqp = edge_qp_avg(r->db_qp[pi], r->db_qp[qi]);
        int tc = ref_tc[ref_chroma_qp[eqp]] >> 4;
        if (interior) continue;
        for (k = 0; k < 4; k++) {
          int p1 = yc[(i2 + k) * cw + j2 - 2];
          int p0 = yc[(i2 + k) * cw + j2 - 1];
          int q0 = yc[(i2 + k) * cw + j2 + 0];
          int q1 = yc[(i2 + k) * cw + j2 + 1];
          int delta = (4 * (q0 - p0) + (p1 - q1) + 4) >> 3;
          delta = ref_clip(delta, -tc, tc);
          yc[(i2 + k) * cw + j2 - 1] = (unsigned char)ref_sat(p0 + delta, 8);
          yc[(i2 + k) * cw + j2 + 0] = (unsigned char)ref_sat(q0 - delta, 8);
        }
      }
    }
    /* horizontal */
    for (i = 8; i < height; i += 8) {
      for (j = 0; j < width; j += 8) {
        int i2 = i >> 1, j2 = j >> 1;
        int qi = (i / 4) * r->gw + (j / 4);
        int pi = qi - r->gw;
        int qsize = r->db_size[qi];
        if (r->db_tb[qi] && qsize > 8) qsize /= 2;
        int interior = (i % qsize) > 0;
        int eqp = edge_qp_avg(r->db_qp[pi], r->db_qp[qi]);
        int tc = ref_tc[ref_chroma_qp[eqp]] >> 4;
        if (interior) continue;
        for (l = 0; l < 4; l++) {
          int p1 = yc[(i2 - 2) * cw + j2 + l];
          int p0 = yc[(i2 - 1) * cw + j2 + l];
          int q0 = yc[(i2 + 0) * cw + j2 + l];
          int q1 = yc[(i2 + 1) * cw + j2 + l];
          int delta = (4 * (q0 - p0) + (p1 - q1) + 4) >> 3;
          delta = ref_clip(delta, -tc, tc);
          yc[(i2 - 1) * cw + j2 + l] = (unsigned char)ref_sat(p0 + delta, 8);
          yc[(i2 + 0) * cw + j2 + l] = (unsigned char)ref_sat(q0 - delta, 8);
        }
      }
    }
  }
}

/* Run a deblocking comparison for a mixed-QP intra stream.  pre_rec is the
 * deblocking-disabled reconstruction; filtered is the decoder output. */
static int check_deblock_reference_ex(const char *tag, int w, int h, int qp, int uniform)
{
  char in[256], roi[256], bit0[256], rec0[256], bit1[256], dec1[256];
  struct qp_map map;
  int mode = 4; /* mixed isolates */
  leaf_list ll;
  int rc;
  long npre, nfilt;
  unsigned char *pre, *filt, *out;
  int cw = w / 2, ch = h / 2;
  deblock_ref r;
  int i, cw4 = (w + 3) / 4, ch4 = (h + 3) / 4;
  unsigned char *grid_qp, *grid_mode, *grid_size, *grid_tb;
  int mixed_edges = 0;

  snprintf(in, sizeof(in), "%s/%s_in.yuv", build_dir(), tag);
  snprintf(roi, sizeof(roi), "%s/%s_roi.txt", build_dir(), tag);
  snprintf(bit0, sizeof(bit0), "%s/%s0.bit", build_dir(), tag);
  snprintf(rec0, sizeof(rec0), "%s/%s0_rec.yuv", build_dir(), tag);
  snprintf(bit1, sizeof(bit1), "%s/%s1.bit", build_dir(), tag);
  snprintf(dec1, sizeof(dec1), "%s/%s1_dec.yuv", build_dir(), tag);

  memset(&map, 0, sizeof(map));
  map.w = w; map.h = h; map.frames = 1;
  map.qp = uniform ? qp_uniform : map_qp_default;
  map_ctx.mode = mode;
  map.ctx = uniform ? NULL : &map_ctx.mode;

  TASK_CHECK(make_i420(in, w, h, 1, 5) == 0);
  TASK_CHECK(write_roi(roi, &map) == 0);
  /* Deblocking off gives the pre-filter reconstruction; on gives the
   * reference-filtered output. */
  TASK_CHECK(encode_roi(in, bit0, rec0, roi, w, h, 1, qp, "-deblocking 0") == 0);
  TASK_CHECK(encode_roi(in, bit1, dec1, roi, w, h, 1, qp, "-deblocking 1") == 0);
  TASK_CHECK(decode_stream(bit1, dec1) == 0);

  rc = parse_intra_stream(bit1, &map, &ll);
  TASK_CHECK(rc == 0);
  if (rc) return 0;

  pre = read_file(rec0, &npre);
  filt = read_file(dec1, &nfilt);
  TASK_CHECK(pre && filt);
  if (!pre || !filt) { free(pre); free(filt); return 0; }
  TASK_CHECK(npre == (long)w * h * 3 / 2);
  TASK_CHECK(nfilt == npre);

  grid_qp = (unsigned char *)calloc((size_t)cw4 * ch4, 1);
  grid_mode = (unsigned char *)calloc((size_t)cw4 * ch4, 1);
  grid_size = (unsigned char *)calloc((size_t)cw4 * ch4, 1);
  grid_tb = (unsigned char *)calloc((size_t)cw4 * ch4, 1);
  TASK_CHECK(grid_qp && grid_mode && grid_size);
  if (!grid_qp || !grid_mode || !grid_size) { free(pre); free(filt); return 0; }

  /* Build the 4x4 grid from parsed leaves. */
  {
    int li;
    for (li = 0; li < ll.num_leaves; li++) {
      const leaf_t *lf = &ll.leaves[li];
      int bx = lf->xpos + lf->size <= w ? lf->size : w - lf->xpos;
      int by = lf->ypos + lf->size <= h ? lf->size : h - lf->ypos;
      int m, nn;
      for (m = 0; m < by / 4; m++) {
        for (nn = 0; nn < bx / 4; nn++) {
          int idx = ((lf->ypos / 4) + m) * cw4 + (lf->xpos / 4) + nn;
          grid_qp[idx] = (unsigned char)lf->qp;
          grid_mode[idx] = (unsigned char)lf->mode;
          grid_size[idx] = (unsigned char)lf->size;
          grid_tb[idx] = (unsigned char)lf->tb_split;
        }
      }
    }
  }
  /* Count edges where the two leaf QPs differ: the mixed-QP rule matters. */
  for (i = 0; i < cw4 * ch4; i++) {
    if (i % cw4 && grid_qp[i] != grid_qp[i - 1]) mixed_edges++;
    if (i >= cw4 && grid_qp[i] != grid_qp[i - cw4]) mixed_edges++;
  }
  if (!uniform) TASK_CHECK(mixed_edges > 0);

  out = (unsigned char *)malloc((size_t)npre);
  TASK_CHECK(out != NULL);
  if (!out) { free(pre); free(filt); free(grid_qp); free(grid_mode); free(grid_size); return 0; }

  r.w = w; r.h = h;
  r.y = pre;
  r.u = pre + w * h;
  r.v = pre + w * h + cw * ch;
  r.cw = cw; r.ch = ch;
  r.db_qp = grid_qp; r.db_mode = grid_mode; r.db_size = grid_size; r.db_tb = grid_tb;
  r.gw = cw4; r.gh = ch4;
  r.oy = out;
  r.ou = out + w * h;
  r.ov = out + w * h + cw * ch;

  ref_deblock_luma(&r);
  ref_deblock_chroma(&r);

  /* The independent reference must reproduce the decoder output exactly. */
  {
    long bad = 0;
    for (i = 0; i < npre; i++) if (out[i] != filt[i]) bad++;
    TASK_CHECK(bad == 0);
  }

  free(out);
  free(pre);
  free(filt);
  free(grid_qp);
  free(grid_mode);
  free(grid_size);
  free(grid_tb);
  return 0;
}

static int case_ref_deblock(void)
{
  TASK_CHECK(check_deblock_reference_ex("ref_deb_u", 96, 64, 30, 0) == 0);
  return 0;
}



static int case_ref_legacy(void)
{
  const char *in = ".task-build/ref_legacy_in.yuv";
  const char *bit = ".task-build/ref_legacy.bit";
  const char *rec = ".task-build/ref_legacy_rec.yuv";
  const char *dec = ".task-build/ref_legacy_dec.yuv";
  long n;
  unsigned char *data;
  int width_bits;

  TASK_CHECK(make_i420(in, 64, 32, 3, 3) == 0);
  TASK_CHECK(encode_plain(in, bit, rec, 64, 32, 3, 28, "-n 3") == 0);
  TASK_CHECK(decode_stream(bit, dec) == 0);
  TASK_CHECK(files_equal(rec, dec, NULL));

  /* Legacy stream starts directly with the non-zero 16-bit width; there is no
   * ROI marker in front of it. */
  data = read_file(bit, &n);
  TASK_CHECK(data && n > 8);
  if (data) {
    width_bits = (data[4] << 8) | data[5];
    TASK_CHECK(width_bits == 64);
    free(data);
  }
  return 0;
}

static int case_ref_invalid(void)
{
  const char *in = ".task-build/ref_bad_in.yuv";
  const char *roi = ".task-build/ref_bad_roi.txt";
  const char *bit = ".task-build/ref_bad.bit";
  const char *rec = ".task-build/ref_bad_rec.yuv";
  char cmd[1024];
  FILE *f;

  TASK_CHECK(make_i420(in, 64, 32, 3, 1) == 0);
  /* Map does not match the picture geometry. */
  f = fopen(roi, "wb");
  TASK_CHECK(f != NULL);
  if (!f) return 0;
  fprintf(f, "THOR_ROI_V1 64 32 2\n");
  { int i; for (i = 0; i < 2 * 4 * 2; i++) fprintf(f, "10 "); }
  fprintf(f, "\n");
  fclose(f);

  remove(bit);
  remove(rec);
  snprintf(cmd, sizeof(cmd),
           "%s/Thorenc -if %s -of %s -rf %s -width 64 -height 32 -n 3 -qp 30 "
           "-encoder_speed 2 -cdef 0 -roi %s > %s/enc.log 2>&1",
           build_dir(), in, bit, rec, roi, build_dir());
  TASK_CHECK(run_cmd(cmd) != 0);
  /* No output file may have been created before validation failed. */
  TASK_CHECK(file_size(bit) < 0);
  TASK_CHECK(file_size(rec) < 0);

  /* Conflicting parameters are rejected too. */
  {
    char good[256];
    snprintf(good, sizeof(good), "%s/ref_bad_good.txt", build_dir());
    f = fopen(good, "wb");
    TASK_CHECK(f != NULL);
    if (f) {
      int fr, i, cx = 4, cy = 2;
      fprintf(f, "THOR_ROI_V1 64 32 3\n");
      for (fr = 0; fr < 3; fr++) {
        for (i = 0; i < cx * cy; i++) fprintf(f, "20 ");
        fprintf(f, "\n");
      }
      fclose(f);
    }
    snprintf(cmd, sizeof(cmd),
             "%s/Thorenc -if %s -of %s -rf %s -width 64 -height 32 -n 3 -qp 30 "
             "-encoder_speed 2 -cdef 0 -roi %s -max_delta_qp 1 > %s/enc.log 2>&1",
             build_dir(), in, bit, rec, good, build_dir());
    TASK_CHECK(run_cmd(cmd) != 0);
    TASK_CHECK(file_size(bit) < 0);
    snprintf(cmd, sizeof(cmd),
             "%s/Thorenc -if %s -of %s -rf %s -width 64 -height 32 -n 3 -qp 30 "
             "-encoder_speed 2 -cdef 0 -roi %s -bitrate 100000 > %s/enc.log 2>&1",
             build_dir(), in, bit, rec, good, build_dir());
    TASK_CHECK(run_cmd(cmd) != 0);
    TASK_CHECK(file_size(bit) < 0);
    snprintf(cmd, sizeof(cmd),
             "%s/Thorenc -if %s -of %s -rf %s -width 64 -height 32 -n 3 -qp 30 "
             "-encoder_speed 2 -cdef 2 -roi %s > %s/enc.log 2>&1",
             build_dir(), in, bit, rec, good, build_dir());
    TASK_CHECK(run_cmd(cmd) != 0);
    TASK_CHECK(file_size(bit) < 0);
    snprintf(cmd, sizeof(cmd),
             "%s/Thorenc -if %s -of %s -rf %s -width 64 -height 32 -n 3 -qp 30 "
             "-encoder_speed 2 -cdef 0 -skip 1 -roi %s > %s/enc.log 2>&1",
             build_dir(), in, bit, rec, good, build_dir());
    TASK_CHECK(run_cmd(cmd) != 0);
    TASK_CHECK(file_size(bit) < 0);
  }
  return 0;
}

static int case_ref_decoder_rejects(void)
{
  const char *bit = ".task-build/ref_reject.bit";
  const char *dec = ".task-build/ref_reject_dec.yuv";
  long n;
  unsigned char *data;

  /* Unsupported extension version: patch the 8-bit version field of a valid
   * crafted stream.  The marker is 16 zero bits, 16 bits 0x5251 and the
   * version byte, so the version is payload byte 4 (file byte 8). */
  TASK_CHECK(build_crafted_skip_stream(bit, 20, 3) == 0);
  data = read_file(bit, &n);
  TASK_CHECK(data != NULL);
  if (!data) return 0;
  TASK_CHECK(n > 9 && data[4 + 4] == 1);
  data[4 + 4] = 2;
  TASK_CHECK(write_bytes(bit, data, n) == 0);
  free(data);
  TASK_CHECK(decode_stream(bit, dec) != 0);

  /* QP out of range after delta prediction: frame QP 51 plus delta +1. */
  TASK_CHECK(build_crafted_skip_stream(bit, 51, 1) == 0);
  TASK_CHECK(decode_stream(bit, dec) != 0);
  return 0;
}

/* ------------------------------------------------------------------ */
/* Registration                                                        */
/* ------------------------------------------------------------------ */

const struct task_case task_cases[] = {
  {"grid", "api", case_grid_api},
  {"grid", "geometry", case_grid_geometry},
  {"grid", "values", case_grid_values},
  {"syntax", "mixed", case_syntax_mixed},
  {"syntax", "frames", case_syntax_frames},
  {"syntax", "edges", case_syntax_edges},
  {"syntax", "skip", case_syntax_skip},
  {"syntax", "skip_natural", case_syntax_skip_natural},
  {"reference", "deblock_mixed", case_ref_deblock},
  {"reference", "legacy_compat", case_ref_legacy},
  {"reference", "invalid_map", case_ref_invalid},
  {"reference", "decoder_rejects", case_ref_decoder_rejects},
};

const size_t task_case_count = sizeof(task_cases) / sizeof(task_cases[0]);
