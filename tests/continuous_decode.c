/*
 * Tests for the continuous iLBC decoder entry points.
 *
 * The test binary is linked with task_support/driver.c, which runs every
 * registered case and prints GROUP lines.  Each case uses TASK_CHECK so that
 * a failed comparison fails the case.  The reference model lives in
 * tests/continuous_reference_model.inc and keeps its own absolute source
 * axis; it is never refreshed from the instance under test.
 */

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "task_support/check.h"
#include "ilbc/decode.h"
#include "ilbc/decoder_interpolate_lsf.h"
#include "ilbc/simple_lsf_dequant.h"
#include "ilbc/lsf_check.h"
#include "ilbc/decode_residual.h"
#include "ilbc/do_plc.h"
#include "ilbc/enhancer_interface.h"
#include "ilbc/constants.h"
#include "ilbc/swap_bytes.h"
#include "ilbc/unpack_bits.h"
#include "ilbc/index_conv_dec.h"

/* Independent reference implementation. */
#include "tests/continuous_reference_model.inc"

static int blockl_of(const iLBC_Dec_Inst_t *inst) {
  return inst->mode == 30 ? BLOCKL_30MS : BLOCKL_20MS;
}

/* A deterministic, voiced, non-silent source. */
static void make_speech(int16_t *x, int n, int offset) {
  int i;
  for (i = 0; i < n; i++) {
    double t = (double)(i + offset) / 8000.0;
    x[i] = (int16_t)(9000 * sin(6.283185307179586 * 173.0 * t) +
                     2200 * sin(6.283185307179586 * 347.0 * t) +
                     800 * sin(6.283185307179586 * 71.0 * t));
  }
}

typedef struct {
  iLBC_encinst_t *e20;
  iLBC_encinst_t *e30;
  iLBC_decinst_t *dec;
  int offset;
} harness_t;

static int harness_new(harness_t *h) {
  memset(h, 0, sizeof(*h));
  if (WebRtcIlbcfix_EncoderCreate(&h->e20) != 0) return -1;
  if (WebRtcIlbcfix_EncoderCreate(&h->e30) != 0) return -1;
  if (WebRtcIlbcfix_DecoderCreate(&h->dec) != 0) return -1;
  if (WebRtcIlbcfix_EncoderInit(h->e20, 20) != 0) return -1;
  if (WebRtcIlbcfix_EncoderInit(h->e30, 30) != 0) return -1;
  return 0;
}

static void harness_free(harness_t *h) {
  WebRtcIlbcfix_EncoderFree(h->e20);
  WebRtcIlbcfix_EncoderFree(h->e30);
  WebRtcIlbcfix_DecoderFree(h->dec);
}

static int encode_frame(harness_t *h, int mode, int16_t *packet) {
  int16_t speech[BLOCKL_MAX];
  int n = mode == 30 ? BLOCKL_30MS : BLOCKL_20MS;
  make_speech(speech, n, h->offset);
  h->offset += n;
  if (mode == 30) {
    return WebRtcIlbcfix_Encode(h->e30, speech, 240, packet);
  }
  return WebRtcIlbcfix_Encode(h->e20, speech, 160, packet);
}

/* Take a snapshot of everything that invalid calls must not disturb. */
typedef struct {
  int samples, lost, res_len, lpc_count;
  int16_t res[CONT_RES_HIST];
  int16_t lpc[CONT_LPC_SLOTS][LPC_FILTERORDER + 1];
} snapshot_t;

static void take_snapshot(iLBC_Dec_Inst_t *inst, snapshot_t *s) {
  s->samples = inst->cont_samples;
  s->lost = inst->cont_lost_samples;
  s->res_len = inst->cont_res_len;
  s->lpc_count = inst->cont_lpc_count;
  memcpy(s->res, inst->cont_res_hist, sizeof(s->res));
  memcpy(s->lpc, inst->cont_lpc_hist, sizeof(s->lpc));
}

static int snapshot_equal(const snapshot_t *a, const snapshot_t *b) {
  return a->samples == b->samples && a->lost == b->lost &&
         a->res_len == b->res_len && a->lpc_count == b->lpc_count &&
         !memcmp(a->res, b->res, sizeof(a->res)) &&
         !memcmp(a->lpc, b->lpc, sizeof(a->lpc));
}

/* Checks one trace field; returns nonzero when the field is correct. */
#define TRACE_FIELD(x) task_check(!!(x), #x, __FILE__, __LINE__)

/* Compare an instance's trace against the reference for the last frame.
 * Returns 1 when every field matches and 0 when any field does not. */
static int compare_trace(const iLBC_Dec_Inst_t *inst,
                         const cont_ref_t *ref, int mode, int lost) {
  int n = mode == 30 ? BLOCKL_30MS : BLOCKL_20MS;
  int T = cont_ref_axis(ref);
  int expected_start = T - n - CONT_DELAY;
  int ok = 1;
  int i, sub;

  ok &= TRACE_FIELD(inst->cont_trace.res_len == n);
  ok &= TRACE_FIELD(inst->cont_trace.res_axis_end == T);
  ok &= TRACE_FIELD(inst->cont_trace.enh_len == n);
  ok &= TRACE_FIELD(inst->cont_trace.enh_axis_start == expected_start);
  ok &= TRACE_FIELD(inst->cont_trace.lpc_count == n / SUBL);
  ok &= TRACE_FIELD(inst->cont_trace.plc_gain == cont_ref_gain(ref));

  for (i = 0; i < n; i++) {
    /* Enhanced samples before the stream began are zero. */
    ok &= TRACE_FIELD(inst->cont_trace.residual[i] ==
                      cont_ref_residual_at(ref, T - n + i));
    ok &= TRACE_FIELD(inst->cont_trace.enhanced[i] ==
                      cont_ref_last_enh(ref)[i]);
  }
  for (sub = 0; sub < n / SUBL; sub++) {
    int axis = expected_start + sub * SUBL;
    const int16_t *want = cont_ref_lpc_at(ref, axis < 0 ? 0 : axis);
    ok &= TRACE_FIELD(inst->cont_trace.lpc_axis_start[sub] == axis);
    if (axis < 0) {
      int expected[LPC_FILTERORDER + 1];
      int k;
      memset(expected, 0, sizeof(expected));
      expected[0] = 4096;
      for (k = 0; k <= LPC_FILTERORDER; k++) {
        ok &= TRACE_FIELD(inst->cont_trace.lpc[sub][k] == expected[k]);
      }
    } else {
      for (i = 0; i <= LPC_FILTERORDER; i++) {
        ok &= TRACE_FIELD(inst->cont_trace.lpc[sub][i] == want[i]);
      }
    }
  }
  (void)lost;
  return ok;
}

/* Run one frame on both the instance and the reference and compare. */
static int step_and_compare(harness_t *h, cont_ref_t *ref, int mode, int lost,
                            int16_t *out) {
  int16_t packet[NO_OF_WORDS_30MS];
  int16_t type = 0;
  int len = 0;
  int rc;
  if (!lost) {
    len = encode_frame(h, mode, packet);
  }
  rc = WebRtcIlbcfix_DecodeContinuous(
      h->dec, lost ? NULL : packet, lost ? 0 : (int16_t)len, (int16_t)mode,
      (int16_t)lost, out, &type);
  TASK_CHECK(rc == (mode == 30 ? BLOCKL_30MS : BLOCKL_20MS));
  TASK_CHECK(type == 1);
  cont_ref_step(ref, lost ? NULL : packet, mode, lost);
  TASK_CHECK(cont_ref_axis(ref) == ((iLBC_Dec_Inst_t*)h->dec)->cont_samples);
  TASK_CHECK(compare_trace((iLBC_Dec_Inst_t*)h->dec, ref, mode, lost));
  {
    int i, n = cont_ref_last_len(ref);
    for (i = 0; i < n; i++) {
      TASK_CHECK(out[i] == cont_ref_last_out(ref)[i]);
    }
  }
  return 1;
}

/* == timeline == */

/* A mixed 20 -> 30 -> 20 stream stays continuous and matches the reference
 * on the absolute axis. */
static int case_timeline_mixed(void) {
  harness_t h;
  cont_ref_t *ref;
  int16_t out[BLOCKL_MAX];
  int modes[] = {20, 30, 20, 20, 30, 30, 20, 30};
  int i;

  if (harness_new(&h)) return 1;
  ref = cont_ref_create(20);
  TASK_CHECK(ref != NULL);
  if (ref == NULL) return 1;
  TASK_CHECK(WebRtcIlbcfix_DecoderInitContinuous(h.dec, 20) == 0);
  for (i = 0; i < (int)(sizeof(modes) / sizeof(modes[0])); i++) {
    TASK_CHECK(step_and_compare(&h, ref, modes[i], 0, out));
  }
  cont_ref_destroy(ref);
  harness_free(&h);
  return 0;
}

/* The fixed 80-sample playback delay shows on every frame: the first 80
 * returned samples of the first call are zero, and later calls start with
 * the source axis position T-80. */
static int case_timeline_delay(void) {
  harness_t h;
  cont_ref_t *ref;
  int16_t out[BLOCKL_MAX];
  int i;
  iLBC_Dec_Inst_t *inst;

  if (harness_new(&h)) return 1;
  ref = cont_ref_create(20);
  TASK_CHECK(WebRtcIlbcfix_DecoderInitContinuous(h.dec, 30) == 0);
  inst = (iLBC_Dec_Inst_t*)h.dec;
  TASK_CHECK(step_and_compare(&h, ref, 20, 0, out));
  /* On the very first frame the returned block covers [-80, 80). */
  TASK_CHECK(inst->cont_trace.enh_axis_start == -CONT_DELAY);
  for (i = 1; i < 4; i++) {
    TASK_CHECK(step_and_compare(&h, ref, 20, 0, out));
  }
  /* Sample k of any call maps to source axis (T_before - 80 + k). */
  for (i = 0; i < CONT_DELAY; i++) {
    TASK_CHECK(inst->cont_trace.enh_axis_start + i ==
               inst->cont_trace.res_axis_end - inst->cont_trace.res_len +
               i - CONT_DELAY);
  }
  /* Later calls begin at the axis position T_before-80 and the enhanced
     block covers exactly that interval. */
  TASK_CHECK(inst->cont_trace.enh_axis_start ==
             inst->cont_trace.res_axis_end - blockl_of(inst) - CONT_DELAY);
  cont_ref_destroy(ref);
  harness_free(&h);
  return 0;
}

/* Consecutive 30 ms frames stay on the same axis and never reset. */
static int case_timeline_thirty(void) {
  harness_t h;
  cont_ref_t *ref;
  int16_t out[BLOCKL_MAX];
  int i;

  if (harness_new(&h)) return 1;
  ref = cont_ref_create(30);
  TASK_CHECK(WebRtcIlbcfix_DecoderInitContinuous(h.dec, 30) == 0);
  for (i = 0; i < 12; i++) {
    TASK_CHECK(step_and_compare(&h, ref, 30, 0, out));
  }
  cont_ref_destroy(ref);
  harness_free(&h);
  return 0;
}

/* == loss == */

/* Losses of different frame lengths accumulate their sample counts and the
 * base gain follows the contractual staircase. */
static int case_loss_cross_modes(void) {
  harness_t h;
  cont_ref_t *ref;
  int16_t out[BLOCKL_MAX];
  int modes[] = {30, 20, 30, 20, 30, 30, 20, 20, 30, 30};
  int losses[] = {0, 1, 0, 1, 1, 1, 0, 1, 1, 1};
  int i;
  iLBC_Dec_Inst_t *inst;

  if (harness_new(&h)) return 1;
  ref = cont_ref_create(30);
  TASK_CHECK(WebRtcIlbcfix_DecoderInitContinuous(h.dec, 30) == 0);
  inst = (iLBC_Dec_Inst_t*)h.dec;
  for (i = 0; i < (int)(sizeof(modes) / sizeof(modes[0])); i++) {
    TASK_CHECK(step_and_compare(&h, ref, modes[i], losses[i], out));
    if (losses[i]) {
      int expected;
      int lost = cont_ref_gain(ref);
      if (inst->cont_lost_samples > 1280) expected = 0;
      else if (inst->cont_lost_samples > 960) expected = 16384;
      else if (inst->cont_lost_samples > 640) expected = 22938;
      else if (inst->cont_lost_samples > 320) expected = 29491;
      else expected = 32767;
      TASK_CHECK(lost == expected);
      TASK_CHECK(inst->cont_trace.plc_gain == expected);
    } else {
      TASK_CHECK(inst->cont_lost_samples == 0);
    }
  }
  cont_ref_destroy(ref);
  harness_free(&h);
  return 0;
}

/* A run of 30 ms losses crosses every attenuation boundary: 320, 640, 960,
 * 1280 and beyond. */
static int case_loss_boundaries(void) {
  harness_t h;
  cont_ref_t *ref;
  int16_t out[BLOCKL_MAX];
  int gains[] = {32767, 29491, 22938, 22938, 16384, 0, 0, 0};
  int i, n;
  iLBC_Dec_Inst_t *inst;

  if (harness_new(&h)) return 1;
  ref = cont_ref_create(30);
  TASK_CHECK(WebRtcIlbcfix_DecoderInitContinuous(h.dec, 30) == 0);
  inst = (iLBC_Dec_Inst_t*)h.dec;

  /* Build a little real history first. */
  TASK_CHECK(step_and_compare(&h, ref, 30, 0, out));
  TASK_CHECK(step_and_compare(&h, ref, 30, 0, out));

  for (i = 0; i < 8; i++) {
    TASK_CHECK(step_and_compare(&h, ref, 30, 1, out));
    TASK_CHECK(inst->cont_trace.plc_gain == gains[i]);
  }

  /* Recovery after a long outage produces real audio again. */
  TASK_CHECK(step_and_compare(&h, ref, 30, 0, out));
  TASK_CHECK(inst->cont_lost_samples == 0);
  n = 0;
  for (i = 0; i < BLOCKL_30MS; i++) {
    n += out[i] != 0;
  }
  TASK_CHECK(n > 0);
  cont_ref_destroy(ref);
  harness_free(&h);
  return 0;
}

/* PLC prediction uses the newest real reconstruction, including PLC residual
 * generated earlier, and treats 80 samples of 30 ms history as history (not
 * as a full 30 ms frame). */
static int case_loss_history_queue(void) {
  harness_t h;
  cont_ref_t *ref;
  int16_t out[BLOCKL_MAX];
  int i;
  iLBC_Dec_Inst_t *inst;

  if (harness_new(&h)) return 1;
  ref = cont_ref_create(20);
  TASK_CHECK(WebRtcIlbcfix_DecoderInitContinuous(h.dec, 20) == 0);
  inst = (iLBC_Dec_Inst_t*)h.dec;
  for (i = 0; i < 3; i++) {
    TASK_CHECK(step_and_compare(&h, ref, 20, 0, out));
  }
  /* 20 ms good history is 160 samples.  A 30 ms loss must not treat the
     trailing 80 samples as a complete 30 ms frame: the reference drives the
     same contract and matches. */
  TASK_CHECK(step_and_compare(&h, ref, 30, 1, out));
  /* The first queue after a loss holds both real and PLC residual. */
  TASK_CHECK(inst->cont_res_len == CONT_RES_HIST);
  TASK_CHECK(step_and_compare(&h, ref, 20, 1, out));
  TASK_CHECK(step_and_compare(&h, ref, 30, 1, out));
  TASK_CHECK(step_and_compare(&h, ref, 20, 0, out));
  cont_ref_destroy(ref);
  harness_free(&h);
  return 0;
}

/* PLC immediately after a cold start, and after only a few real frames,
 * zero-pads the front of the history rather than shifting it. */
static int case_loss_young_stream(void) {
  harness_t h;
  cont_ref_t *ref;
  int16_t out[BLOCKL_MAX];
  int i;
  iLBC_Dec_Inst_t *inst;

  if (harness_new(&h)) return 1;
  ref = cont_ref_create(20);
  TASK_CHECK(WebRtcIlbcfix_DecoderInitContinuous(h.dec, 20) == 0);
  inst = (iLBC_Dec_Inst_t*)h.dec;

  /* Loss on the very first call: history is entirely zero padding. */
  TASK_CHECK(step_and_compare(&h, ref, 20, 1, out));
  TASK_CHECK(step_and_compare(&h, ref, 30, 1, out));

  /* One real frame (160 samples), then a 20 ms loss: the queue is shorter
     than 240 samples and its front must stay zero. */
  TASK_CHECK(step_and_compare(&h, ref, 20, 0, out));
  TASK_CHECK(step_and_compare(&h, ref, 20, 1, out));
  TASK_CHECK(inst->cont_res_len == CONT_RES_HIST);
  TASK_CHECK(step_and_compare(&h, ref, 20, 0, out));

  /* A short stream that recovers must still use the real samples at the
     tail of the queue. */
  TASK_CHECK(step_and_compare(&h, ref, 20, 0, out));
  TASK_CHECK(step_and_compare(&h, ref, 30, 0, out));
  cont_ref_destroy(ref);
  harness_free(&h);
  return 0;
}

/* == compatibility == */

/* A continuously decoded 30 ms-only stream is sample-identical to the legacy
 * fixed-mode entry point. */
static int case_compat_thirty_equals_legacy(void) {
  harness_t cont_h, legacy_h;
  int16_t out_cont[BLOCKL_MAX];
  int16_t out_legacy[BLOCKL_MAX];
  int16_t packet[NO_OF_WORDS_30MS];
  int16_t type;
  int i, f;

  if (harness_new(&cont_h)) return 1;
  if (harness_new(&legacy_h)) return 1;
  TASK_CHECK(WebRtcIlbcfix_DecoderInitContinuous(cont_h.dec, 30) == 0);
  TASK_CHECK(WebRtcIlbcfix_DecoderInit(legacy_h.dec, 30) == 0);
  /* Feed both encoders the same deterministic audio. */
  legacy_h.offset = 0;
  cont_h.offset = 0;
  for (f = 0; f < 16; f++) {
    int16_t speech[BLOCKL_30MS];
    int16_t len;
    make_speech(speech, 240, f * 240);
    len = WebRtcIlbcfix_Encode(cont_h.e30, speech, 240, packet);
    TASK_CHECK(len == 50);
    TASK_CHECK(WebRtcIlbcfix_DecodeContinuous(cont_h.dec, packet, 50, 30, 0,
                                              out_cont, &type) == 240);
    TASK_CHECK(WebRtcIlbcfix_Decode(legacy_h.dec, packet, 50, out_legacy,
                                    &type) == 240);
    for (i = 0; i < 240; i++) {
      TASK_CHECK(out_cont[i] == out_legacy[i]);
    }
  }
  harness_free(&cont_h);
  harness_free(&legacy_h);
  return 0;
}

/* The legacy entry points refuse a continuously initialized instance, and
 * re-initialization switches back cleanly. */
static int case_compat_entry_points(void) {
  harness_t h;
  int16_t packet[NO_OF_WORDS_30MS];
  int16_t out[BLOCKL_MAX];
  int16_t type = 0;

  if (harness_new(&h)) return 1;
  TASK_CHECK(WebRtcIlbcfix_DecoderInitContinuous(h.dec, 30) == 0);
  TASK_CHECK(encode_frame(&h, 30, packet) == 50);
  TASK_CHECK(WebRtcIlbcfix_DecodeContinuous(h.dec, packet, 50, 30, 0, out,
                                            &type) == 240);
  TASK_CHECK(WebRtcIlbcfix_Decode(h.dec, packet, 50, out, &type) == -1);
  TASK_CHECK(WebRtcIlbcfix_DecodePlc(h.dec, out, 1) == -1);
  /* Switching back through the legacy initializer is allowed. */
  TASK_CHECK(WebRtcIlbcfix_DecoderInit(h.dec, 30) == 0);
  TASK_CHECK(WebRtcIlbcfix_Decode(h.dec, packet, 50, out, &type) == 240);
  TASK_CHECK(WebRtcIlbcfix_DecodeContinuous(h.dec, packet, 50, 30, 0, out,
                                            &type) == -1);
  harness_free(&h);
  return 0;
}

/* Invalid arguments return -1 and leave the instance state and output
 * untouched; retrying afterwards works. */
static int case_compat_reject(void) {
  harness_t h;
  int16_t packet30[NO_OF_WORDS_30MS];
  int16_t packet20[NO_OF_WORDS_20MS];
  int16_t out[BLOCKL_MAX];
  int16_t before[BLOCKL_MAX];
  int16_t type = 0;
  snapshot_t snap;
  iLBC_Dec_Inst_t *inst;

  if (harness_new(&h)) return 1;
  TASK_CHECK(WebRtcIlbcfix_DecoderInitContinuous(h.dec, 20) == 0);
  inst = (iLBC_Dec_Inst_t*)h.dec;
  TASK_CHECK(encode_frame(&h, 20, packet20) == 38);
  TASK_CHECK(encode_frame(&h, 30, packet30) == 50);
  TASK_CHECK(WebRtcIlbcfix_DecodeContinuous(h.dec, packet20, 38, 20, 0, out,
                                            &type) == 160);

  memset(before, 0x5a, sizeof(before));
  memcpy(out, before, sizeof(before));
  take_snapshot(inst, &snap);

  TASK_CHECK(WebRtcIlbcfix_DecodeContinuous(h.dec, packet30, 50, 25, 0, out,
                                            &type) == -1);
  TASK_CHECK(!memcmp(out, before, sizeof(before)));
  {
    snapshot_t after;
    take_snapshot(inst, &after);
    TASK_CHECK(snapshot_equal(&snap, &after));
  }

  take_snapshot(inst, &snap);
  TASK_CHECK(WebRtcIlbcfix_DecodeContinuous(h.dec, packet30, 38, 30, 0, out,
                                            &type) == -1);
  TASK_CHECK(!memcmp(out, before, sizeof(before)));
  {
    snapshot_t after;
    take_snapshot(inst, &after);
    TASK_CHECK(snapshot_equal(&snap, &after));
  }

  take_snapshot(inst, &snap);
  TASK_CHECK(WebRtcIlbcfix_DecodeContinuous(h.dec, NULL, 0, 30, 0, out,
                                            &type) == -1);
  TASK_CHECK(!memcmp(out, before, sizeof(before)));
  {
    snapshot_t after;
    take_snapshot(inst, &after);
    TASK_CHECK(snapshot_equal(&snap, &after));
  }

  take_snapshot(inst, &snap);
  TASK_CHECK(WebRtcIlbcfix_DecodeContinuous(h.dec, NULL, 38, 20, 1, out,
                                            &type) == -1);
  {
    snapshot_t after;
    take_snapshot(inst, &after);
    TASK_CHECK(snapshot_equal(&snap, &after));
  }

  TASK_CHECK(WebRtcIlbcfix_DecodeContinuous(h.dec, packet30, 50, 30, 1, out,
                                            &type) == -1);
  take_snapshot(inst, &snap);
  TASK_CHECK(WebRtcIlbcfix_DecodeContinuous(h.dec, packet30, 0, 30, 1, out,
                                            &type) == -1);
  {
    snapshot_t after;
    take_snapshot(inst, &after);
    TASK_CHECK(snapshot_equal(&snap, &after));
  }
  TASK_CHECK(WebRtcIlbcfix_DecodeContinuous(h.dec, packet30, 50, 30, 2, out,
                                            &type) == -1);

  /* Initializer validation. */
  TASK_CHECK(WebRtcIlbcfix_DecoderInitContinuous(h.dec, 25) == -1);

  /* Retry after all rejections still works. */
  TASK_CHECK(WebRtcIlbcfix_DecodeContinuous(h.dec, packet30, 50, 30, 0, out,
                                            &type) == 240);
  TASK_CHECK(type == 1);
  harness_free(&h);
  return 0;
}

/* Two instances interleaved on different timelines stay independent. */
static int case_compat_interleaved(void) {
  harness_t a, b;
  cont_ref_t *ra, *rb;
  int16_t outa[BLOCKL_MAX], outb[BLOCKL_MAX];
  int i;

  if (harness_new(&a)) return 1;
  if (harness_new(&b)) return 1;
  ra = cont_ref_create(20);
  rb = cont_ref_create(30);
  TASK_CHECK(WebRtcIlbcfix_DecoderInitContinuous(a.dec, 20) == 0);
  TASK_CHECK(WebRtcIlbcfix_DecoderInitContinuous(b.dec, 30) == 0);


  /* a: 20 ms good frames; b: 30 ms with losses. */
  for (i = 0; i < 8; i++) {
    TASK_CHECK(step_and_compare(&a, ra, 20, 0, outa));
    TASK_CHECK(step_and_compare(&b, rb, 30, (i & 1), outb));
  }
  /* Their axes are independent and different. */
  TASK_CHECK(((iLBC_Dec_Inst_t*)a.dec)->cont_samples == 8 * 160);
  TASK_CHECK(((iLBC_Dec_Inst_t*)b.dec)->cont_samples == 8 * 240);
  /* Another b frame, through the reference, must not disturb a. */
  TASK_CHECK(step_and_compare(&b, rb, 30, 0, outb));
  TASK_CHECK(((iLBC_Dec_Inst_t*)a.dec)->cont_samples == 8 * 160);
  cont_ref_destroy(ra);
  cont_ref_destroy(rb);
  harness_free(&a);
  harness_free(&b);
  return 0;
}

/* Re-initialization switches between entry points without stale state. */
static int case_compat_reinit(void) {
  harness_t h;
  int16_t packet[NO_OF_WORDS_30MS];
  int16_t packet20[NO_OF_WORDS_20MS];
  int16_t out[BLOCKL_MAX];
  int16_t type = 0;

  if (harness_new(&h)) return 1;
  TASK_CHECK(WebRtcIlbcfix_DecoderInitContinuous(h.dec, 30) == 0);
  TASK_CHECK(encode_frame(&h, 30, packet) == 50);
  TASK_CHECK(WebRtcIlbcfix_DecodeContinuous(h.dec, packet, 50, 30, 0, out,
                                            &type) == 240);
  TASK_CHECK(WebRtcIlbcfix_DecoderInitContinuous(h.dec, 20) == 0);
  TASK_CHECK(((iLBC_Dec_Inst_t*)h.dec)->cont_samples == 0);
  TASK_CHECK(encode_frame(&h, 20, packet20) == 38);
  TASK_CHECK(WebRtcIlbcfix_DecodeContinuous(h.dec, packet20, 38, 20, 0, out,
                                            &type) == 160);
  TASK_CHECK(((iLBC_Dec_Inst_t*)h.dec)->cont_samples == 160);
  harness_free(&h);
  return 0;
}

/* The public headers keep the new entry points and the struct fields that
 * the tests rely on. */
static int case_compat_layout(void) {
  iLBC_Dec_Inst_t inst;
  TASK_CHECK(sizeof(inst.cont_res_hist) / sizeof(inst.cont_res_hist[0]) ==
             CONT_RES_HIST);
  TASK_CHECK(CONT_DELAY == 80);
  TASK_CHECK(&WebRtcIlbcfix_DecoderInitContinuous != NULL);
  TASK_CHECK(&WebRtcIlbcfix_DecodeContinuous != NULL);
  return 0;
}

const struct task_case task_cases[] = {
  {"timeline", "mixed_20_30_20", case_timeline_mixed},
  {"timeline", "fixed_delay", case_timeline_delay},
  {"timeline", "consecutive_30", case_timeline_thirty},
  {"loss", "cross_modes", case_loss_cross_modes},
  {"loss", "boundaries", case_loss_boundaries},
  {"loss", "history_queue", case_loss_history_queue},
  {"loss", "young_stream", case_loss_young_stream},
  {"compatibility", "30ms_equals_legacy", case_compat_thirty_equals_legacy},
  {"compatibility", "entry_points", case_compat_entry_points},
  {"compatibility", "reject_args", case_compat_reject},
  {"compatibility", "interleaved", case_compat_interleaved},
  {"compatibility", "reinit", case_compat_reinit},
  {"compatibility", "layout", case_compat_layout},
};

const size_t task_case_count =
    sizeof(task_cases) / sizeof(task_cases[0]);
