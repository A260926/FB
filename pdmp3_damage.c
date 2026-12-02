/*
 * pdmp3_damage.c - damage-aware streaming session for PDMP3.
 *
 * The session owns a normal pdmp3_handle (the original decoder state:
 * input ring, bit reservoirs, side information, main-data spectra,
 * polyphase output and - after the pdmp3_internal.h refactor - the
 * IMDCT overlap and QMF histories). It adds:
 *
 *   - a per-compressed-byte known mask parallel to the input ring,
 *   - a fixed cyclic window of the logical main-data byte tape
 *     (concatenated physical main-data slots, see damage-contract.md),
 *   - per-span validity and SCFSI source-group tracking,
 *   - a fixed 1152-frame delivery queue with per-frame suppression masks.
 *
 * Untrusted spans are never Huffman decoded; their bit length is skipped
 * so later spans stay parseable. Suppressed channels get a zero spectrum
 * at the requantized/reordered boundary and then run the unchanged
 * antialias -> IMDCT/window/overlap -> QMF chain, so previous tails and
 * filter memory continue to produce sound. No history is cleared and no
 * PCM is zeroed at the output.
 *
 * Fixed storage bounds (independent of stream length):
 *   input ring + mask : INBUF_SIZE bytes each (16384), at most
 *                       INBUF_SIZE-1 unconsumed bytes accepted by feed;
 *   tape window       : DM_TAPE_POOL bytes + DM_TAPE_POOL known flags
 *                       (4096, covers the 9-bit main_data_begin maximum
 *                       511 plus the largest MPEG-1 L3 slot ~1404);
 *   reservoir mask    : 2*1024 bytes;
 *   delivery queue    : DM_Q_CAP = 1152 channel frames (one physical
 *                       frame: 2 granules x 576).
 *
 * Public domain.
 */
#include "pdmp3_damage.h"
#include "pdmp3_internal.h"

#include <stdlib.h>
#include <string.h>

#define DM_TAPE_POOL 4096u
#define DM_RESV_SLOTS (2u * 1024u)
#define DM_Q_CAP 1152u            /* 2 granules * 576 frames */
#define DM_EOF_BYTE 0xffffffffu

/* Pump results */
enum { DM_PUMP_OK = 0, DM_PUMP_NEED = 1, DM_PUMP_END = 2, DM_PUMP_ERR = 3 };

typedef struct {
  int16_t s[2];                 /* s[0]=L/mono, s[1]=R */
  uint8_t mask;                 /* PDMP3_DAMAGE_MASK_L/R */
} dm_qentry;

struct pdmp3_damage_session {
  pdmp3_handle *d;

  int have_format;
  long rate;
  unsigned channels;

  int finished;
  int eof_clean;
  int eof_err;

  size_t fed_total;             /* compressed bytes pushed into d->in */
  unsigned long long tape_c;    /* C_i: main-data slot bytes before frame */
  unsigned long long frames;

  /* Cyclic logical tape window: byte and known flag at tape coordinate
   * coord live at index coord % DM_TAPE_POOL. */
  unsigned char tape_byte[DM_TAPE_POOL];
  unsigned char tape_known[DM_TAPE_POOL];

  /* Known flags parallel to d->g_main_data_vec slots for the assembled
   * buffer of the frame currently being processed. */
  unsigned char md_known[DM_RESV_SLOTS];

  /* SCFSI long-window group source known flags [gr][ch][group 0..3]. */
  unsigned char sf_known[2][2][4];

  /* Delivery queue (ring over DM_Q_CAP entries). */
  dm_qentry q[DM_Q_CAP];
  unsigned q_head;
  unsigned q_count;

  /* Suppression mask of the two granules of the frame last decoded. */
  uint8_t gr_mask[2];

  /* Tape-absolute bit coordinate of assembled reservoir bit 0 for the
   * frame currently being parsed (8*(C - main_data_begin)). */
  unsigned long long frame_bit0;
};

/* ------------------------------------------------------------------ */
/* Small helpers                                                       */
/* ------------------------------------------------------------------ */

static size_t dm_min_size(size_t a, size_t b) { return a < b ? a : b; }

/* Decode the 4-byte header at the current ring read position without
 * consuming it. Mirrors Read_Header() validation. Returns 0 on a usable
 * MPEG-1 Layer III header. */
static int dm_peek_header(const pdmp3_handle *d, t_mpeg1_header *h, size_t occ) {
  unsigned b0, b1, b2, b3, header;
  if (occ < 4) return -1;
  b0 = d->in[d->istart];
  b1 = d->in[(d->istart + 1u) % INBUF_SIZE];
  b2 = d->in[(d->istart + 2u) % INBUF_SIZE];
  b3 = d->in[(d->istart + 3u) % INBUF_SIZE];
  header = (b0 << 24) | (b1 << 16) | (b2 << 8) | b3;
  if ((header & 0xfff00000u) != 0xfff00000u) return -1;

  h->id                 = (header & 0x00080000u) >> 19;
  h->layer              = (t_mpeg1_layer)((header & 0x00060000u) >> 17);
  h->protection_bit     = (header & 0x00010000u) >> 16;
  h->bitrate_index      = (header & 0x0000f000u) >> 12;
  h->sampling_frequency = (header & 0x00000c00u) >> 10;
  h->padding_bit        = (header & 0x00000200u) >> 9;
  h->private_bit        = (header & 0x00000100u) >> 8;
  h->mode               = (t_mpeg1_mode)((header & 0x000000c0u) >> 6);
  h->mode_extension     = (header & 0x00000030u) >> 4;
  h->copyright          = (header & 0x00000008u) >> 3;
  h->original_or_copy   = (header & 0x00000004u) >> 2;
  h->emphasis           = (header & 0x00000003u);

  if (h->id != 1) return -1;
  if (h->bitrate_index == 0 || h->bitrate_index == 15) return -1;
  if (h->sampling_frequency == 3) return -1;
  if (h->layer == mpeg1_layer_reserved) return -1;
  /* Read_Header remaps the raw layer field (1 = Layer III) to 3 so the
   * bitrate table index layer-1 selects the Layer III row. */
  h->layer = (t_mpeg1_layer)(4 - (unsigned)h->layer);
  if (h->layer != mpeg1_layer_1) return -1; /* remapped 3 == Layer III row */
  return 0;
}

static unsigned dm_nch(const t_mpeg1_header *h) {
  return h->mode == mpeg1_mode_single_channel ? 1u : 2u;
}

static size_t dm_frame_size(const t_mpeg1_header *h) {
  unsigned br = g_mpeg1_bitrates[(unsigned)h->layer - 1][h->bitrate_index];
  unsigned sr = g_sampling_frequency[h->sampling_frequency];
  return (size_t)((144u * br) / sr) + h->padding_bit;
}

/* True iff every tape byte overlapped by the half-open bit range
 * [bit_lo, bit_hi_excl) is marked known. Zero-length ranges intersect no
 * byte and are therefore known. */
static int dm_range_all_known(const pdmp3_damage_session *s,
                              unsigned long long bit_lo,
                              unsigned long long bit_hi_excl) {
  unsigned long long b, b_lo, b_hi;
  if (bit_hi_excl <= bit_lo) return 1;
  b_lo = bit_lo >> 3;
  b_hi = (bit_hi_excl - 1u) >> 3;
  for (b = b_lo; b <= b_hi; ++b) {
    if (!s->tape_known[(unsigned)(b % DM_TAPE_POOL)]) return 0;
  }
  return 1;
}

/* ------------------------------------------------------------------ */
/* Session lifecycle                                                    */
/* ------------------------------------------------------------------ */

pdmp3_damage_session *pdmp3_damage_new(void) {
  pdmp3_damage_session *s = (pdmp3_damage_session *)calloc(1, sizeof(*s));
  pdmp3_handle *d;
  if (!s) return NULL;
  d = pdmp3_new(NULL, NULL);
  if (!d) { free(s); return NULL; }
  /* pdmp3_new is a bare malloc; start from deterministic zeros and let
   * pdmp3_open_feed install the stream indices and history clear flags. */
  memset(d, 0, sizeof(*d));
  if (pdmp3_open_feed(d) != PDMP3_OK) {
    pdmp3_delete(d);
    free(s);
    return NULL;
  }
  s->d = d;
  return s;
}

void pdmp3_damage_delete(pdmp3_damage_session *s) {
  if (!s) return;
  pdmp3_delete(s->d);
  free(s);
}

int pdmp3_damage_feed(pdmp3_damage_session *s,
                      const unsigned char *data,
                      const unsigned char *known,
                      size_t bytes) {
  pdmp3_handle *d;
  size_t occ;
  size_t i;
  if (!s) return PDMP3_DAMAGE_ERR;
  if (s->finished) return PDMP3_DAMAGE_ERR;
  if (bytes == 0) return PDMP3_DAMAGE_OK; /* never dereference data */
  if (!data) return PDMP3_DAMAGE_ERR;

  d = s->d;
  occ = s->fed_total - d->processed;
  /* Keep one ring slot free so the production Get_Byte() empty test
   * (istart == iend) never confuses a full ring with an empty one. */
  if (bytes > INBUF_SIZE - 1u - occ) return PDMP3_DAMAGE_NO_SPACE;

  for (i = 0; i < bytes; ++i) {
    unsigned pos = d->iend;
    d->in[pos] = data[i];
    d->damage_known[pos] = known ? (known[i] != 0 ? 1u : 0u) : 1u;
    pos++;
    if (pos == INBUF_SIZE) pos = 0;
    d->iend = pos;
  }
  s->fed_total += bytes;
  return PDMP3_DAMAGE_OK;
}

int pdmp3_damage_finish(pdmp3_damage_session *s) {
  if (!s) return PDMP3_DAMAGE_ERR;
  s->finished = 1; /* idempotent */
  return PDMP3_DAMAGE_OK;
}

int pdmp3_damage_getformat(const pdmp3_damage_session *s,
                           long *rate, unsigned *channels) {
  const pdmp3_handle *d;
  size_t occ;
  t_mpeg1_header h;
  if (!s || !rate || !channels) return PDMP3_DAMAGE_ERR;
  if (s->have_format) {
    *rate = s->rate;
    *channels = s->channels;
    return PDMP3_DAMAGE_OK;
  }
  d = s->d;
  occ = s->fed_total - d->processed;
  if (dm_peek_header(d, &h, occ) != 0) return PDMP3_DAMAGE_NEED_MORE;
  *rate = (long)g_sampling_frequency[h.sampling_frequency];
  *channels = dm_nch(&h);
  return PDMP3_DAMAGE_OK;
}

/* ------------------------------------------------------------------ */
/* Damage-aware main-data parsing                                       */
/* ------------------------------------------------------------------ */

/* Parse the scalefactor prefix of one span. For long blocks the four
 * SCFSI groups are tracked per source; trusted groups are read with the
 * production bit readers and preserved for gr1 reuse, unknown groups are
 * skipped by declared bit length and recorded as unknown sources.
 *
 * rel_start is the span's bit offset inside the assembled reservoir
 * (0 for the first span); the span's tape-absolute start is
 * s->frame_bit0 + rel_start. */
static void dm_parse_scalefactors(pdmp3_damage_session *s,
                                   unsigned gr, unsigned ch,
                                   unsigned rel_start) {
  pdmp3_handle *d = s->d;
  t_mpeg1_side_info *si = &d->g_side_info;
  unsigned sfc = si->scalefac_compress[gr][ch];
  unsigned slen1 = mpeg1_scalefac_sizes[sfc][0];
  unsigned slen2 = mpeg1_scalefac_sizes[sfc][1];
  int short_block = (si->win_switch_flag[gr][ch] != 0) &&
                    (si->block_type[gr][ch] == 2);
  unsigned consumed = 0; /* bits consumed within this span so far */

  if (short_block) {
    /* Exact production short/mixed scalefactor layout (no SCFSI). */
    if (si->mixed_block_flag[gr][ch] != 0) {
      unsigned sfb, win;
      Set_Main_Pos(d, rel_start + consumed);
      for (sfb = 0; sfb < 8; sfb++) {
        d->g_main_data.scalefac_l[gr][ch][sfb] = Get_Main_Bits(d, slen1);
        consumed += slen1;
      }
      for (sfb = 3; sfb < 12; sfb++) {
        unsigned nbits = (sfb < 6) ? slen1 : slen2;
        for (win = 0; win < 3; win++)
          d->g_main_data.scalefac_s[gr][ch][sfb][win] =
            Get_Main_Bits(d, nbits);
        consumed += 3u * nbits;
      }
    } else {
      unsigned sfb, win;
      Set_Main_Pos(d, rel_start + consumed);
      for (sfb = 0; sfb < 12; sfb++) {
        unsigned nbits = (sfb < 6) ? slen1 : slen2;
        for (win = 0; win < 3; win++)
          d->g_main_data.scalefac_s[gr][ch][sfb][win] =
            Get_Main_Bits(d, nbits);
        consumed += 3u * nbits;
      }
    }
    return;
  }

  /* Long blocks: four SCFSI groups with sfb ranges and slen class. */
  for (unsigned g = 0; g < 4; g++) {
    static const unsigned lo[4] = {0, 6, 11, 16};
    static const unsigned hi[4] = {6, 11, 16, 21};
    unsigned a = lo[g], b = hi[g];
    unsigned nbits = (g < 2) ? slen1 : slen2;
    unsigned count = b - a;
    unsigned glen = count * nbits;
    int reused = (gr == 1 && si->scfsi[ch][g] == 1);

    if (reused) {
      /* gr1 group copies gr0's parsed source; no bits in this span. */
      unsigned sfb;
      for (sfb = a; sfb < b; sfb++)
        d->g_main_data.scalefac_l[1][ch][sfb] =
          d->g_main_data.scalefac_l[0][ch][sfb];
      s->sf_known[1][ch][g] = s->sf_known[0][ch][g];
      continue;
    }

    {
      int known = dm_range_all_known(s,
                                     s->frame_bit0 + rel_start + consumed,
                                     s->frame_bit0 + rel_start + consumed + glen);
      unsigned sfb;
      Set_Main_Pos(d, rel_start + consumed);
      for (sfb = a; sfb < b; sfb++) {
        unsigned v = Get_Main_Bits(d, nbits);
        d->g_main_data.scalefac_l[gr][ch][sfb] = known ? v : 0u;
      }
      s->sf_known[gr][ch][g] = (unsigned char)known;
      consumed += glen;
    }
  }
}

/* Decode one physical frame that is fully present in the input ring. */
static int dm_process_frame(pdmp3_damage_session *s) {
  pdmp3_handle *d = s->d;
  t_mpeg1_header *h = &d->g_frame_header;
  t_mpeg1_side_info *si = &d->g_side_info;
  unsigned nch, k, gr, ch;
  size_t C = (size_t)s->tape_c;
  size_t F, side_size, S;
  unsigned mdb;
  unsigned p23[4];
  unsigned long long bit0, cum;
  int span_trusted[4];
  int raw_supp[2][2];
  uint8_t mask[2];
  int joint_active;
  unsigned gidx;

  /* --- Production header / CRC / side-information parsing ---------- */
  if (Read_Header(d) != PDMP3_OK) return -1; /* consumes exactly 4 bytes */
  if ((unsigned)h->layer != mpeg1_layer_1) return -1; /* remapped L3 row */
  if (h->protection_bit == 0) {
    if (Read_CRC(d) != PDMP3_OK) return -1; /* consumes 2 CRC bytes */
  }
  if (Read_Audio_L3(d) != PDMP3_OK) return -1; /* side info + fields */

  nch = dm_nch(h);
  F = dm_frame_size(h);
  side_size = (nch == 1) ? 17u : 32u;
  if (F < 4u + side_size + (h->protection_bit == 0 ? 2u : 0u)) return -1;
  S = F - 4u - side_size - (h->protection_bit == 0 ? 2u : 0u);
  mdb = si->main_data_begin;
  if (S == 0 || S > 1500u) return -1;
  if ((unsigned long long)mdb + S > DM_RESV_SLOTS) return -1;
  if ((unsigned long long)mdb > C) return -1; /* invalid back-reference */

  /* --- Assemble the logical reservoir (tape pool + current slot) -- */
  d->g_main_data_ptr = &d->g_main_data_vec[0];
  d->g_main_data_idx = 0;
  d->g_main_data_top = mdb + (unsigned)S;

  for (unsigned i = 0; i < mdb; i++) {
    unsigned long long tc = (unsigned long long)C - mdb + i;
    unsigned pi = (unsigned)(tc % DM_TAPE_POOL);
    d->g_main_data_vec[i] = s->tape_byte[pi];
    s->md_known[i] = s->tape_known[pi];
  }
  for (size_t kk = 0; kk < S; kk++) {
    unsigned ring_pos = d->istart;
    unsigned kb = d->damage_known[ring_pos] ? 1u : 0u;
    unsigned b = Get_Byte(d);
    unsigned long long tc = (unsigned long long)C + kk;
    unsigned pi = (unsigned)(tc % DM_TAPE_POOL);
    if (b > 0xffu) return -1; /* ring underrun: frame was not complete */
    d->g_main_data_vec[mdb + kk] = b;
    s->md_known[mdb + kk] = (unsigned char)kb;
    s->tape_byte[pi] = (unsigned char)b;
    s->tape_known[pi] = (unsigned char)kb;
  }

  /* --- Span geometry on the global tape coordinate ---------------- */
  bit0 = 8ULL * ((unsigned long long)C - mdb);
  s->frame_bit0 = bit0;
  cum = 0;
  for (k = 0; k < 2u * nch; k++) {
    gr = k / nch;
    ch = k % nch;
    p23[k] = si->part2_3_length[gr][ch];
    span_trusted[k] = dm_range_all_known(s, bit0 + cum,
                                         bit0 + cum + p23[k]);
    cum += p23[k];
  }

  /* --- Parse every span in bitstream order ------------------------- */
  cum = 0;
  memset(s->sf_known, 0, sizeof(s->sf_known));
  for (k = 0; k < 2u * nch; k++) {
    gr = k / nch;
    ch = k % nch;
    unsigned rel = (unsigned)cum;
    if (span_trusted[k]) {
      /* Fully known span: original scalefactor parse + Huffman decode. */
      dm_parse_scalefactors(s, gr, ch, rel);
      Read_Huffman(d, rel, gr, ch);
    } else {
      /* Damaged span: preserve trusted long scalefactor groups that sit
       * before a damaged Huffman suffix (needed for SCFSI reuse), then
       * skip the rest by declared part2_3 length. Never Huffman decode. */
      int long_block = (si->win_switch_flag[gr][ch] == 0) ||
                       (si->block_type[gr][ch] != 2);
      if (long_block) dm_parse_scalefactors(s, gr, ch, rel);
      Set_Main_Pos(d, rel + p23[k]);
      si->count1[gr][ch] = 0;
      memset(d->g_main_data.is[gr][ch], 0,
             sizeof(d->g_main_data.is[gr][ch]));
    }
    cum += p23[k];
  }

  /* --- Per-channel suppression: span validity + SCFSI source ------- */
  memset(raw_supp, 0, sizeof(raw_supp));
  for (k = 0; k < 2u * nch; k++) {
    gr = k / nch;
    ch = k % nch;
    int suppressed = !span_trusted[k];
    /* The long-group SCFSI layout (four reuse groups) is used whenever
     * the span is not a pure short-block (block_type == 2 with window
     * switch); this also covers block types 1/3 which the production
     * parser feeds through the long scalefactor path. */
    int long_sf_layout = !(si->win_switch_flag[gr][ch] != 0 &&
                           si->block_type[gr][ch] == 2);
    if (!suppressed && gr == 1 && long_sf_layout) {
      /* Every SCFSI-reused group must have a known gr0 source; an
       * unknown reused source propagates suppression to this granule. */
      for (gidx = 0; gidx < 4; gidx++) {
        if (si->scfsi[ch][gidx] && !s->sf_known[0][ch][gidx]) {
          suppressed = 1;
          break;
        }
      }
    }
    raw_supp[gr][ch] = suppressed;
  }

  /* --- Joint stereo dependency: active M/S or intensity ties the
   * two channels of a granule together before stereo reconstruction. */
  joint_active = (h->mode == mpeg1_mode_joint_stereo &&
                  h->mode_extension != 0 && nch == 2);
  memset(mask, 0, sizeof(mask));
  for (gr = 0; gr < 2; gr++) {
    if (nch == 1) {
      if (raw_supp[gr][0]) mask[gr] |= PDMP3_DAMAGE_MASK_L;
    } else {
      if (joint_active && (raw_supp[gr][0] || raw_supp[gr][1])) {
        raw_supp[gr][0] = 1;
        raw_supp[gr][1] = 1;
      }
      if (raw_supp[gr][0]) mask[gr] |= PDMP3_DAMAGE_MASK_L;
      if (raw_supp[gr][1]) mask[gr] |= PDMP3_DAMAGE_MASK_R;
    }
    s->gr_mask[gr] = mask[gr];
  }

  /* --- Run the unchanged synthesis chain granule by granule --------- */
  for (gr = 0; gr < 2; gr++) {
    for (ch = 0; ch < nch; ch++) {
      if (mask[gr] & (ch == 0 ? PDMP3_DAMAGE_MASK_L : PDMP3_DAMAGE_MASK_R)) {
        /* Zero the new spectrum at the requantized/reordered boundary.
         * Requantize/Reorder still run over the zeroed array, and all
         * histories are retained. */
        memset(d->g_main_data.is[gr][ch], 0,
               sizeof(d->g_main_data.is[gr][ch]));
        si->count1[gr][ch] = 0;
      }
      L3_Requantize(d, gr, ch);
      L3_Reorder(d, gr, ch);
    }
    L3_Stereo(d, gr);

    for (ch = 0; ch < nch; ch++) {
      L3_Antialias(d, gr, ch);
      L3_Hybrid_Synthesis(d, gr, ch);
      L3_Frequency_Inversion(d, gr, ch);
      L3_Subband_Synthesis(d, gr, ch, d->out[gr]);
    }

    /* Enqueue the granule's 576 aligned frames with its mask. */
    for (unsigned i = 0; i < 576; i++) {
      unsigned idx = (s->q_head + s->q_count) % DM_Q_CAP;
      dm_qentry *e = &s->q[idx];
      uint32_t w = d->out[gr][i];
      if (nch == 1) {
        e->s[0] = (int16_t)(uint16_t)(w & 0xffffu);
        e->s[1] = 0;
      } else {
        e->s[0] = (int16_t)(uint16_t)((w >> 16) & 0xffffu); /* L */
        e->s[1] = (int16_t)(uint16_t)(w & 0xffffu);        /* R */
      }
      e->mask = mask[gr];
      s->q_count++;
    }
  }

  s->tape_c += S;
  s->frames++;
  s->have_format = 1;
  s->rate = (long)g_sampling_frequency[h->sampling_frequency];
  s->channels = nch;
  return 0;
}

/* Make one complete frame available in the queue. */
static int dm_pump(pdmp3_damage_session *s) {
  pdmp3_handle *d = s->d;
  size_t occ = s->fed_total - d->processed;
  t_mpeg1_header h;
  size_t F;

  if (s->eof_err) return DM_PUMP_ERR;
  if (s->eof_clean) return DM_PUMP_END;

  if (occ < 4) {
    if (s->finished) {
      if (occ == 0) { s->eof_clean = 1; return DM_PUMP_END; }
      s->eof_err = 1; /* 1..3 trailing bytes: truncated final frame */
      return DM_PUMP_ERR;
    }
    return DM_PUMP_NEED;
  }
  if (dm_peek_header(d, &h, occ) != 0) {
    if (s->finished) { s->eof_err = 1; return DM_PUMP_ERR; }
    return DM_PUMP_NEED;
  }
  F = dm_frame_size(&h);
  if (F < 8 || F > 2000u) {
    if (s->finished) { s->eof_err = 1; return DM_PUMP_ERR; }
    return DM_PUMP_NEED;
  }
  if (occ < F) {
    if (s->finished) { s->eof_err = 1; return DM_PUMP_ERR; }
    return DM_PUMP_NEED; /* wait for more input */
  }
  if (s->q_count + 2u * 576u > DM_Q_CAP) return DM_PUMP_ERR; /* cannot happen */

  if (dm_process_frame(s) != 0) {
    s->eof_err = 1;
    return DM_PUMP_ERR;
  }
  return DM_PUMP_OK;
}

/* ------------------------------------------------------------------ */
/* Public read                                                          */
/* ------------------------------------------------------------------ */

int pdmp3_damage_read(pdmp3_damage_session *s,
                      int16_t *pcm, uint8_t *suppressed,
                      size_t frame_capacity, size_t *frames_done) {
  size_t produced = 0;

  if (!s || !frames_done) return PDMP3_DAMAGE_ERR;
  *frames_done = 0;
  if (frame_capacity == 0) return PDMP3_DAMAGE_OK; /* no advance */
  if (!pcm || !suppressed) return PDMP3_DAMAGE_ERR;

    while (produced < frame_capacity) {
      if (s->q_count > 0) {
      size_t n = dm_min_size(frame_capacity - produced, s->q_count);
      size_t i;
      for (i = 0; i < n; i++) {
        unsigned idx = (s->q_head + (unsigned)i) % DM_Q_CAP;
        const dm_qentry *e = &s->q[idx];
        if (s->channels == 1) {
          pcm[produced + i] = e->s[0];
        } else {
          pcm[2 * (produced + i)] = e->s[0];
          pcm[2 * (produced + i) + 1] = e->s[1];
        }
        suppressed[produced + i] = e->mask;
      }
      s->q_head = (s->q_head + (unsigned)n) % DM_Q_CAP;
      s->q_count -= (unsigned)n;
      produced += n;
      *frames_done = produced;
      if (produced == frame_capacity) return PDMP3_DAMAGE_OK;
    } else {
      int pr = dm_pump(s);
      if (pr == DM_PUMP_OK) continue;
      /* Any PCM already produced by this call is reported as OK; the
       * sticky terminal status is returned by the next (empty) read, so
       * "ERR after completed PCM is drained" holds for any capacity. */
      if (pr == DM_PUMP_NEED)
        return produced ? PDMP3_DAMAGE_OK : PDMP3_DAMAGE_NEED_MORE;
      if (pr == DM_PUMP_END)
        return produced ? PDMP3_DAMAGE_OK : PDMP3_DAMAGE_END;
      return produced ? PDMP3_DAMAGE_OK : PDMP3_DAMAGE_ERR;
    }
  }
  return PDMP3_DAMAGE_OK;
}
