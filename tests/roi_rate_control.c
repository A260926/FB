/*****************************************************************************
 * This file is part of Kvazaar HEVC encoder.
 *
 * Test driver for the optional ROI-aware (roi-rc) rate control mode.
 *
 * Standalone program with its own main, built and run by devcheck/target.sh.
 * It takes one of the group names
 *
 *     allocation  feedback  mapping  compatibility
 *
 * and exercises the real encoder library. On success it prints
 * "ROI_RC_CASE <group> PASS" and exits 0.
 ****************************************************************************/

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

#include "kvazaar.h"
#include "kvazaar_internal.h"
#include "encoderstate.h"
#include "rate_control.h"

/* Largest CTU grid used by the fixtures (192x136 and 264x130 are <= 5x3). */
#define ROI_TEST_MAX_CTUS 64

#define FAIL(...) do { \
  fprintf(stderr, "ROI_RC_CASE %s FAIL at line %d: ", g_group, __LINE__); \
  fprintf(stderr, __VA_ARGS__); \
  fprintf(stderr, "\n"); \
  exit(1); \
} while (0)

#define REQUIRE(cond) do { \
  if (!(cond)) FAIL("check failed: %s", #cond); \
} while (0)

#define REQUIRE_MSG(cond, ...) do { \
  if (!(cond)) FAIL(__VA_ARGS__); \
} while (0)

static const kvz_api *api;
static const char *g_group = "?";

/* ------------------------------------------------------------------------- */
/* Encoder helpers                                                           */
/* ------------------------------------------------------------------------- */

typedef struct enc_input {
  int width;
  int height;
  const int8_t *roi_map; /* attached to every frame, or NULL */
  int roi_width;
  int roi_height;
  int moving;            /* 0 = static texture, 1 = moving texture */
  int phase_shift;
} enc_input;

static void set_option(kvz_config *cfg, const char *name, const char *value)
{
  if (!api->config_parse(cfg, name, value)) {
    FAIL("config_parse failed for %s=%s", name, value ? value : "(null)");
  }
}

static void set_option_int(kvz_config *cfg, const char *name, int value)
{
  char buffer[32];
  snprintf(buffer, sizeof(buffer), "%d", value);
  set_option(cfg, name, buffer);
}

static void fill_input(kvz_picture *pic, const enc_input *input, int frame_index)
{
  const int width = input->width;
  const int height = input->height;
  for (int y = 0; y < height; y++) {
    for (int x = 0; x < width; x++) {
      int value = (x * 13 + y * 7 + (x * y) % 59) % 220;
      if (input->moving) {
        value = (value + (frame_index + input->phase_shift) * 19) % 220;
      }
      pic->y[y * pic->stride + x] = (uint8_t)(16 + value);
    }
  }
  for (int y = 0; y < height / 2; y++) {
    for (int x = 0; x < width / 2; x++) {
      pic->u[y * pic->stride / 2 + x] =
        (uint8_t)(96 + ((frame_index + input->phase_shift) % 16));
      pic->v[y * pic->stride / 2 + x] = 144;
    }
  }
}

static void attach_roi(kvz_picture *pic, const enc_input *input)
{
  if (!input->roi_map) return;
  const int size = input->roi_width * input->roi_height;
  pic->roi.width = input->roi_width;
  pic->roi.height = input->roi_height;
  pic->roi.roi_array = malloc((size_t)size);
  if (!pic->roi.roi_array) FAIL("out of memory for ROI map");
  memcpy(pic->roi.roi_array, input->roi_map, (size_t)size);
}

static kvz_config *make_config(const enc_input *input,
                               const char *preset,
                               const char *gop,
                               int bitrate,
                               const char *rc_algorithm,
                               int roi_rc,
                               const char *wpp,
                               int owf,
                               int threads,
                               const char *tiles)
{
  kvz_config *cfg = api->config_alloc();
  if (!cfg || !api->config_init(cfg)) FAIL("could not create config");

  cfg->width = input->width;
  cfg->height = input->height;
  set_option(cfg, "preset", preset);
  set_option(cfg, "gop", gop);
  set_option_int(cfg, "bitrate", bitrate);
  set_option(cfg, "rc-algorithm", rc_algorithm);
  set_option_int(cfg, "threads", threads > 0 ? threads : 1);
  set_option_int(cfg, "owf", owf);
  set_option(cfg, "wpp", wpp);
  if (tiles && tiles[0]) set_option(cfg, "tiles", tiles);
  if (roi_rc) set_option(cfg, "roi-rc", "true");
  return cfg;
}

/* Drive an already-open encoder over num_frames frames plus a flush. */
static uint64_t run_encoder(const enc_input *input,
                            kvz_encoder *enc,
                            int num_frames,
                            const char *out_path,
                            unsigned *frames_out)
{
  FILE *out = NULL;
  if (out_path) {
    out = fopen(out_path, "wb");
    if (!out) FAIL("could not open %s", out_path);
  }

  uint64_t bytes = 0;
  unsigned frames = 0;
  int fed = 0;
  int flush = 0;
  while (1) {
    kvz_picture *in = NULL;
    kvz_picture *rec = NULL;
    kvz_picture *src = NULL;
    kvz_data_chunk *chunks = NULL;
    uint32_t len = 0;

    if (fed < num_frames) {
      in = api->picture_alloc(input->width, input->height);
      if (!in) FAIL("picture_alloc failed");
      in->pts = fed;
      fill_input(in, input, fed);
      attach_roi(in, input);
      fed++;
    } else {
      flush++;
    }

    if (!api->encoder_encode(enc, in, &chunks, &len, &rec, &src, NULL)) {
      FAIL("encoder_encode failed");
    }
    if (out) {
      for (kvz_data_chunk *chunk = chunks; chunk; chunk = chunk->next) {
        if (fwrite(chunk->data, 1, chunk->len, out) != chunk->len) {
          FAIL("writing output failed");
        }
      }
    }
    bytes += len;
    if (rec) frames++;

    api->chunk_free(chunks);
    api->picture_free(rec);
    api->picture_free(src);
    api->picture_free(in);

    if (len == 0 && flush > 0) break;
    if (flush > 16) FAIL("flush did not terminate");
  }

  if (out && fclose(out) != 0) FAIL("closing output failed");
  if (frames_out) *frames_out = frames;
  return bytes;
}

/* Open an encoder from cfg, encode, and close it. */
static uint64_t encode_sequence(const enc_input *input,
                                const kvz_config *cfg,
                                int num_frames,
                                const char *out_path,
                                unsigned *frames_out)
{
  kvz_encoder *enc = api->encoder_open(cfg);
  if (!enc) FAIL("encoder_open returned NULL");
  uint64_t bytes = run_encoder(input, enc, num_frames, out_path, frames_out);
  api->encoder_close(enc);
  return bytes;
}

static int files_equal(const char *path_a, const char *path_b)
{
  FILE *fa = fopen(path_a, "rb");
  FILE *fb = fopen(path_b, "rb");
  if (!fa || !fb) {
    if (fa) fclose(fa);
    if (fb) fclose(fb);
    return 0;
  }
  int equal = 1;
  while (1) {
    int a = fgetc(fa);
    int b = fgetc(fb);
    if (a != b) { equal = 0; break; }
    if (a == EOF) break;
  }
  fclose(fa);
  fclose(fb);
  return equal;
}

/* ------------------------------------------------------------------------- */
/* Allocation group                                                          */
/* ------------------------------------------------------------------------- */

/* Independent reference solver that only uses bisection on the same
 * definition. Used to cross-check the production solver. */
static void reference_alloc(int count,
                            const double *weights,
                            const double *areas,
                            const int *dqp,
                            double total_bits,
                            double *out)
{
  double total_area = 0.0;
  for (int i = 0; i < count; i++) total_area += areas[i];

  double *base = malloc(sizeof(double) * count);
  REQUIRE(base != NULL);
  double weight_sum = 0.0;
  for (int i = 0; i < count; i++) {
    if (weights[i] > 0.0 && isfinite(weights[i])) weight_sum += weights[i];
  }
  if (weight_sum <= 0.0) {
    for (int i = 0; i < count; i++) base[i] = areas[i] / total_area;
  } else {
    double lifted = 0.0;
    for (int i = 0; i < count; i++) {
      double value = (weights[i] > 0.0 && isfinite(weights[i])) ? weights[i] : 0.0;
      double floor_value = 1e-12 * areas[i] / total_area;
      if (value < floor_value) value = floor_value;
      base[i] = value;
      lifted += value;
    }
    for (int i = 0; i < count; i++) base[i] /= lifted;
  }

  double high = 0.0;
  for (int i = 0; i < count; i++) {
    double r = pow(2.0, -(double)dqp[i] / 6.0);
    double candidate = (total_bits * 4.0 * areas[i] / total_area) / (base[i] * r);
    if (candidate > high) high = candidate;
  }
  if (high <= 0.0) high = 1.0;

  double low = 0.0;
  for (int iteration = 0; iteration < 400; iteration++) {
    double middle = 0.5 * (low + high);
    double sum = 0.0;
    for (int i = 0; i < count; i++) {
      double r = pow(2.0, -(double)dqp[i] / 6.0);
      double t = middle * base[i] * r;
      double lo = total_bits * areas[i] / (4.0 * total_area);
      double hi = total_bits * 4.0 * areas[i] / total_area;
      if (t < lo) t = lo;
      else if (t > hi) t = hi;
      sum += t;
    }
    if (sum < total_bits) low = middle; else high = middle;
  }

  double solution = 0.5 * (low + high);
  for (int i = 0; i < count; i++) {
    double r = pow(2.0, -(double)dqp[i] / 6.0);
    double t = solution * base[i] * r;
    double lo = total_bits * areas[i] / (4.0 * total_area);
    double hi = total_bits * 4.0 * areas[i] / total_area;
    if (t < lo) t = lo;
    else if (t > hi) t = hi;
    out[i] = t;
  }
  free(base);
}

static double allocation_relative_error(int count,
                                        const double *a,
                                        const double *b)
{
  double worst = 0.0;
  for (int i = 0; i < count; i++) {
    double denominator = fabs(a[i]) + fabs(b[i]);
    if (denominator < 1e-300) denominator = 1.0;
    double error = 2.0 * fabs(a[i] - b[i]) / denominator;
    if (error > worst) worst = error;
  }
  return worst;
}

/* Verify conservation, clamp bounds, and agreement with the reference. */
static void check_allocation(int count,
                             const double *weights,
                             const double *areas,
                             const int *dqp,
                             double total_bits,
                             int expect_both_clamps,
                             const char *what)
{
  double *targets = malloc(sizeof(double) * count);
  double *reference = malloc(sizeof(double) * count);
  REQUIRE(targets && reference);

  int ok = kvz_roi_rc_allocate_bits(count, weights, areas, dqp, total_bits,
                                    targets);
  REQUIRE_MSG(ok, "%s: solver rejected valid input", what);

  double total_area = 0.0;
  for (int i = 0; i < count; i++) total_area += areas[i];

  double sum = 0.0;
  int clamped_low = 0, clamped_high = 0;
  for (int i = 0; i < count; i++) {
    REQUIRE_MSG(isfinite(targets[i]) && targets[i] >= 0.0,
                "%s: non-finite target at %d", what, i);
    sum += targets[i];
    double lower = total_bits * areas[i] / (4.0 * total_area);
    double upper = total_bits * 4.0 * areas[i] / total_area;
    REQUIRE_MSG(targets[i] >= lower * (1.0 - 1e-12) &&
                targets[i] <= upper * (1.0 + 1e-12),
                "%s: target %d outside clamps (%g not in [%g,%g])", what, i,
                targets[i], lower, upper);
    if (lower > 0.0 && targets[i] <= lower * (1.0 + 1e-12)) clamped_low++;
    if (upper > 0.0 && targets[i] >= upper * (1.0 - 1e-12)) clamped_high++;
  }
  REQUIRE_MSG(fabs(sum - total_bits) <= 1e-8 * fabs(total_bits),
              "%s: budget not conserved: sum=%g B=%g", what, sum, total_bits);

  reference_alloc(count, weights, areas, dqp, total_bits, reference);
  double relative = allocation_relative_error(count, targets, reference);
  REQUIRE_MSG(relative <= 1e-6,
              "%s: solver differs from reference by %g", what, relative);

  if (expect_both_clamps) {
    REQUIRE_MSG(clamped_low > 0 && clamped_high > 0,
                "%s: expected both clamps to bind (low=%d high=%d)", what,
                clamped_low, clamped_high);
  }

  free(targets);
  free(reference);
}

static void group_allocation(void)
{
  /* General layouts with some zero weights and both dqp signs. */
  for (int count = 0; count < 2; count++) {
    int n = count ? 64 : 9;
    double weights[64], areas[64];
    int dqp[64];
    for (int i = 0; i < n; i++) {
      areas[i] = 64.0 * 64.0;
      dqp[i] = (i % 4 == 0) ? -6 : ((i % 4 == 1) ? 6 : 0);
      weights[i] = (i % 5 == 0) ? 0.0 : (double)(1 + (i * 7) % 11);
    }
    check_allocation(n, weights, areas, dqp, 1000.0, 0, "general_weights");
  }

  /* Strong two-sided saturation. With N equal-area CTUs and the first N/5
   * boosted strongly, the exact solution pushes the boosted CTUs into the
   * upper clamp and the rest into the lower clamp at the same time. */
  for (int count = 0; count < 2; count++) {
    int n = count ? 40 : 20;
    double weights[64], areas[64];
    int dqp[64];
    for (int i = 0; i < n; i++) {
      weights[i] = 1.0;
      areas[i] = 64.0 * 64.0;
      dqp[i] = (i < n / 5) ? -60 : 60;
    }
    check_allocation(n, weights, areas, dqp, 1000.0, 1,
                     "two_sided_saturation");
  }

  /* All-zero weights fall back to area proportions. */
  {
    double weights[4] = {0.0, 0.0, 0.0, 0.0};
    double areas[4] = {100.0, 50.0, 25.0, 12.5};
    int dqp[4] = {0, 0, 0, 0};
    check_allocation(4, weights, areas, dqp, 100.0, 0, "all_zero_weights");
  }

  /* Non-positive or non-finite budget: must fail cleanly, no NaN. */
  {
    double weights[4] = {1.0, 2.0, 3.0, 4.0};
    double areas[4] = {10.0, 20.0, 30.0, 40.0};
    int dqp[4] = {0, 0, 0, 0};
    double targets[4];
    double nan_value = 0.0;
    nan_value /= nan_value;

    memset(targets, 0, sizeof(targets));
    REQUIRE(!kvz_roi_rc_allocate_bits(4, weights, areas, dqp, 0.0, targets));
    REQUIRE(!kvz_roi_rc_allocate_bits(4, weights, areas, dqp, -5.0, targets));
    REQUIRE(!kvz_roi_rc_allocate_bits(4, weights, areas, dqp, nan_value, targets));
    for (int i = 0; i < 4; i++) {
      REQUIRE_MSG(!isnan(targets[i]), "rejected budget produced NaN");
    }
  }

  /* Edge CTU areas for two non-CTU-aligned shapes. */
  {
    /* 192x136: 3 columns, 3 rows; the last row is 8 pixels tall. */
    REQUIRE_MSG(kvz_roi_rc_ctu_pixels(192, 136, 0, 0) == 4096.0, "192x136 (0,0)");
    REQUIRE_MSG(kvz_roi_rc_ctu_pixels(192, 136, 2, 0) == 4096.0, "192x136 (2,0)");
    REQUIRE_MSG(kvz_roi_rc_ctu_pixels(192, 136, 0, 2) == 512.0,  "192x136 (0,2)");
    REQUIRE_MSG(kvz_roi_rc_ctu_pixels(192, 136, 2, 2) == 512.0,  "192x136 (2,2)");
    REQUIRE_MSG(kvz_roi_rc_ctu_pixels(192, 136, 3, 0) == 0.0,    "192x136 outside");

    /* 264x130: 5 columns (last 8 wide), 3 rows (last 2 tall). */
    REQUIRE_MSG(kvz_roi_rc_ctu_pixels(264, 130, 0, 0) == 4096.0, "264x130 (0,0)");
    REQUIRE_MSG(kvz_roi_rc_ctu_pixels(264, 130, 3, 0) == 4096.0, "264x130 (3,0)");
    REQUIRE_MSG(kvz_roi_rc_ctu_pixels(264, 130, 4, 0) == 8.0 * 64.0, "264x130 (4,0)");
    REQUIRE_MSG(kvz_roi_rc_ctu_pixels(264, 130, 0, 2) == 64.0 * 2.0, "264x130 (0,2)");
    REQUIRE_MSG(kvz_roi_rc_ctu_pixels(264, 130, 4, 2) == 8.0 * 2.0,   "264x130 (4,2)");
  }

  /* Mapping helper: spot-check the documented formula directly. */
  {
    int8_t map[15] = {-9, 0, 12, -6, 4, 0, 7, 0, -3, 20, -12, 5, 0, 9, -15};
    /* 3x3 CTU grid (192x136) mapped to a 5x3 ROI map. */
    REQUIRE_MSG(kvz_roi_rc_map_dqp(map, 5, 3, 0, 0, 3, 3) == -9, "map (0,0)");
    REQUIRE_MSG(kvz_roi_rc_map_dqp(map, 5, 3, 2, 0, 3, 3) == -6, "map (2,0)");
    REQUIRE_MSG(kvz_roi_rc_map_dqp(map, 5, 3, 0, 2, 3, 3) == -12, "map (0,2)");
    REQUIRE_MSG(kvz_roi_rc_map_dqp(map, 5, 3, 2, 2, 3, 3) == 9, "map (2,2)");
    /* No map gives zero. */
    REQUIRE_MSG(kvz_roi_rc_map_dqp(NULL, 0, 0, 1, 1, 3, 3) == 0, "no map");
  }
}

/* ------------------------------------------------------------------------- */
/* Feedback group                                                            */
/* ------------------------------------------------------------------------- */

/* Encode a sequence with owf=0 (single shared frame state) and walk frame by
 * frame, verifying that:
 *   - the planned targets of every frame sum to its frame budget;
 *   - the model lambda and final QP came from the plan, and the final QP was
 *     the one written into the reconstruction;
 *   - the training inputs of frame N+1 are the actual bits and the final
 *     lambda of the same CTU in frame N.
 */
static void feedback_run(const enc_input *input, int num_frames)
{
  kvz_config *cfg = make_config(input, "ultrafast", "8", 300000, "lambda",
                                1, "0", 0, 1, NULL);
  kvz_encoder *enc = api->encoder_open(cfg);
  REQUIRE(enc != NULL);
  REQUIRE_MSG(enc->num_encoder_states == 1,
              "feedback expects a single encoder state");

  const int columns = (input->width + 63) / 64;
  const int rows = (input->height + 63) / 64;
  const int ctu_count = columns * rows;
  REQUIRE(ctu_count <= ROI_TEST_MAX_CTUS);

  double previous_final_lambda[ROI_TEST_MAX_CTUS];
  uint32_t previous_bits[ROI_TEST_MAX_CTUS];
  int previous_frame = -1;
  int have_previous = 0;
  int chained = 0;

  for (int i = 0; i < ctu_count; i++) {
    previous_final_lambda[i] = 0.0;
    previous_bits[i] = 0;
  }

  kvz_roi_rc_stats stats;
  REQUIRE(kvz_internal_get_roi_rc_stats(enc, &stats));
  uint64_t budget_before = stats.budget_frames;

  int fed = 0;
  int flush = 0;
  while (1) {
    kvz_picture *in = NULL;
    kvz_picture *rec = NULL;
    kvz_picture *src = NULL;
    kvz_data_chunk *chunks = NULL;
    uint32_t len = 0;

    if (fed < num_frames) {
      in = api->picture_alloc(input->width, input->height);
      REQUIRE(in != NULL);
      in->pts = fed;
      fill_input(in, input, fed);
      attach_roi(in, input);
      fed++;
    } else {
      flush++;
    }
    REQUIRE(api->encoder_encode(enc, in, &chunks, &len, &rec, &src, NULL));
    api->chunk_free(chunks);
    api->picture_free(rec);
    api->picture_free(src);
    api->picture_free(in);

    /* With a GOP and owf=0 the input is buffered, so track progress by the
     * frame number held in the shared state rather than by calls. Frames
     * beyond the input are created by the flush and carry no plan, so only
     * frames with real input are inspected. */
    {
      kvz_roi_rc_ctu_observation obs;
      REQUIRE(kvz_internal_get_frame_observation(enc, 0, 0, &obs));
      if (obs.roi_rc_active && obs.frame_num > previous_frame &&
          obs.frame_num < num_frames) {
      REQUIRE_MSG(obs.frame_num == previous_frame + 1,
                  "unexpected frame number %d after %d", obs.frame_num,
                  previous_frame);

      double target_sum = 0.0;
      for (int i = 0; i < ctu_count; i++) {
        kvz_roi_rc_ctu_observation ctu;
        REQUIRE(kvz_internal_get_frame_observation(enc, 0, i, &ctu));
        REQUIRE_MSG(ctu.target_bits > 0.0,
                    "frame %d CTU %d has no target", obs.frame_num, i);
        REQUIRE_MSG(isfinite(ctu.model_lambda) && ctu.model_lambda > 0.0,
                    "frame %d CTU %d has no model lambda", obs.frame_num, i);
        REQUIRE_MSG(isfinite(ctu.final_lambda) && ctu.final_lambda > 0.0,
                    "frame %d CTU %d has no final lambda", obs.frame_num, i);
        REQUIRE_MSG(ctu.final_qp >= 0 && ctu.final_qp <= 51,
                    "frame %d CTU %d final QP %d out of range", obs.frame_num,
                    i, ctu.final_qp);
        target_sum += ctu.target_bits;

        /* A CU with residual is reconstructed with the final QP. CUs without
         * any coded block copy the prediction, so their stored QP is not
         * observable in the reconstruction and is not compared. */
        int cu_qp = 0;
        int has_residual = 0;
        int px = (i % columns) * 64;
        int py = (i / columns) * 64;
        if (kvz_internal_get_ctu_cu_qp(enc, 0, px, py, &cu_qp, &has_residual)) {
          if (has_residual) {
            REQUIRE_MSG(cu_qp == ctu.final_qp,
                        "frame %d CTU %d final QP %d not in reconstruction (%d)",
                        obs.frame_num, i, ctu.final_qp, cu_qp);
          }
        }

        if (have_previous) {
          /* The training sample must be the previous frame's result for the
           * same CTU: actual CABAC bits and the final lambda. */
          REQUIRE_MSG(ctu.train_lambda > 0.0,
                      "frame %d CTU %d has no training lambda", obs.frame_num, i);
          REQUIRE_MSG(ctu.train_bits == previous_bits[i],
                      "frame %d CTU %d train bits %u != previous actual %u",
                      obs.frame_num, i, ctu.train_bits, previous_bits[i]);
          REQUIRE_MSG(fabs(ctu.train_lambda - previous_final_lambda[i]) <=
                        1e-9 * (1.0 + fabs(previous_final_lambda[i])),
                      "frame %d CTU %d train lambda %g != previous final %g",
                      obs.frame_num, i, ctu.train_lambda,
                      previous_final_lambda[i]);
        }
        previous_final_lambda[i] = ctu.final_lambda;
        previous_bits[i] = ctu.actual_bits;
      }
      REQUIRE_MSG(fabs(target_sum - obs.budget_bits) <=
                    1e-8 * fabs(obs.budget_bits),
                  "frame %d targets sum %g != budget %g", obs.frame_num,
                  target_sum, obs.budget_bits);
      if (have_previous) chained++;
      previous_frame = obs.frame_num;
      have_previous = 1;
      }
    }

    if (len == 0 && flush > 0) break;
    if (flush > 16) FAIL("flush did not terminate");
  }

  REQUIRE_MSG(chained >= 2, "feedback: too few chained frames (%d)", chained);
  REQUIRE(kvz_internal_get_roi_rc_stats(enc, &stats));
  REQUIRE_MSG(stats.budget_frames - budget_before == (uint64_t)num_frames,
              "feedback: expected %d budgets, got %llu", num_frames,
              (unsigned long long)(stats.budget_frames - budget_before));
  REQUIRE_MSG(stats.budget_failures == 0,
              "feedback: %llu budget conservation failures",
              (unsigned long long)stats.budget_failures);

  api->encoder_close(enc);
  api->config_destroy(cfg);
}

static void group_feedback(void)
{
  /* Moving texture, two GOPs. */
  const int8_t moving_roi[9] = {6, 0, 6, 0, 0, 0, 6, 0, 6};
  enc_input moving_input = {
    .width = 192, .height = 136,
    .roi_map = moving_roi, .roi_width = 3, .roi_height = 3,
    .moving = 1, .phase_shift = 0,
  };
  feedback_run(&moving_input, 20);

  /* Static picture, two GOPs. */
  const int8_t static_roi[25] = {
    -9, 0, 0, 0, 6,
     0, 0, 6, 0, 0,
     0, 6, 0, 0, 0,
     0, 0, 0, 6, 0,
     6, 0, 0, 0, -9,
  };
  enc_input static_input = {
    .width = 192, .height = 136,
    .roi_map = static_roi, .roi_width = 5, .roi_height = 5,
    .moving = 0, .phase_shift = 0,
  };
  feedback_run(&static_input, 20);
}

/* ------------------------------------------------------------------------- */
/* Mapping group                                                             */
/* ------------------------------------------------------------------------- */

/* Run a configuration and, for every frame number that appears, verify the
 * mapped ROI delta QP at one global CTU and that the frame has one complete
 * budget over all global CTUs. Same logical CTU across all parallel
 * configurations must map to the same ROI entry. Byte equality between
 * different parallel configurations is intentionally not required. */
static void mapping_check(const char *label,
                          const char *wpp,
                          const char *tiles,
                          int owf,
                          int probe_x,
                          int probe_y)
{
  const int8_t roi[15] = {
    -9, 0, 12, -6, 4,
     0,  7, 0, -3, 20,
    -12, 5, 0,  9, -15,
  };
  enc_input input = {
    .width = 192, .height = 136,
    .roi_map = roi, .roi_width = 5, .roi_height = 3,
    .moving = 1, .phase_shift = 0,
  };
  kvz_config *cfg = make_config(&input, "ultrafast", "8", 300000, "lambda",
                                1, wpp, owf, 4, tiles);
  kvz_encoder *enc = api->encoder_open(cfg);
  REQUIRE(enc != NULL);

  const int columns = 3;
  const int rows = 3;
  const int ctu_count = columns * rows;

  kvz_roi_rc_stats stats_before;
  REQUIRE(kvz_internal_get_roi_rc_stats(enc, &stats_before));

  /* Validate a frame number once, when it first becomes visible. */
  int validated[64];
  for (int i = 0; i < 64; i++) validated[i] = 0;
  int validated_count = 0;

  int fed = 0;
  int flush = 0;
  while (1) {
    kvz_picture *in = NULL;
    kvz_picture *rec = NULL;
    kvz_picture *src = NULL;
    kvz_data_chunk *chunks = NULL;
    uint32_t len = 0;

    if (fed < 10) {
      in = api->picture_alloc(input.width, input.height);
      REQUIRE(in != NULL);
      in->pts = fed;
      fill_input(in, &input, fed);
      attach_roi(in, &input);
      fed++;
    } else {
      flush++;
    }
    REQUIRE(api->encoder_encode(enc, in, &chunks, &len, &rec, &src, NULL));
    api->chunk_free(chunks);
    api->picture_free(rec);
    api->picture_free(src);
    api->picture_free(in);

    /* Inspect every encoder state. Any state whose frame has the ROI budget
     * active shares the main frame's lcu_stats, so global CTU indices are
     * valid regardless of tiles. Only frames with real input (num < 10)
     * carry a budget built from the supplied ROI map; flush frames have no
     * ROI map. */
    for (int state = 0; state < (int)enc->num_encoder_states; state++) {
      kvz_roi_rc_ctu_observation obs;
      if (!kvz_internal_get_frame_observation(enc, state, 0, &obs)) continue;
      if (!obs.roi_rc_active) continue;
      int frame = obs.frame_num;
      if (frame < 0 || frame >= 64) continue;
      if (frame >= 10) continue;
      if (validated[frame]) continue;

      int expected_x = (int)(((long long)probe_x * input.roi_width) / columns);
      int expected_y = (int)(((long long)probe_y * input.roi_height) / rows);
      int expected_dqp = roi[expected_x + expected_y * input.roi_width];

      kvz_roi_rc_ctu_observation probe;
      REQUIRE(kvz_internal_get_frame_observation(enc, state,
                                                 probe_x + probe_y * columns,
                                                 &probe));
      REQUIRE_MSG(probe.roi_dqp == expected_dqp,
                  "%s: frame %d global CTU (%d,%d) has dqp %d, expected %d",
                  label, frame, probe_x, probe_y, probe.roi_dqp, expected_dqp);
      REQUIRE_MSG(obs.ctu_count == ctu_count,
                  "%s: frame %d has %d CTUs, expected %d", label, frame,
                  obs.ctu_count, ctu_count);

      double target_sum = 0.0;
      for (int i = 0; i < ctu_count; i++) {
        kvz_roi_rc_ctu_observation ctu;
        REQUIRE(kvz_internal_get_frame_observation(enc, state, i, &ctu));
        REQUIRE(ctu.target_bits > 0.0);
        target_sum += ctu.target_bits;
      }
      REQUIRE_MSG(fabs(target_sum - obs.budget_bits) <=
                    1e-8 * fabs(obs.budget_bits),
                  "%s: frame %d budget incomplete (%g != %g)", label, frame,
                  target_sum, obs.budget_bits);

      validated[frame] = 1;
      validated_count++;
    }

    if (len == 0 && flush > 0) break;
    if (flush > 16) FAIL("flush did not terminate");
  }

  kvz_roi_rc_stats stats_after;
  REQUIRE(kvz_internal_get_roi_rc_stats(enc, &stats_after));
  REQUIRE_MSG(stats_after.budget_frames - stats_before.budget_frames >= 10,
              "%s: expected at least 10 frame budgets, got %llu", label,
              (unsigned long long)(stats_after.budget_frames -
                                   stats_before.budget_frames));
  REQUIRE_MSG(stats_after.budget_failures == stats_before.budget_failures,
              "%s: budget conservation failures", label);
  REQUIRE_MSG(validated_count == 10,
              "%s: only %d frames inspected", label, validated_count);

  api->encoder_close(enc);
  api->config_destroy(cfg);
}

static void group_mapping(void)
{
  mapping_check("wpp_off", "0", "", 0, 2, 2);
  mapping_check("wpp_on", "1", "", 0, 2, 2);
  mapping_check("tiles_2x2", "0", "2x2", 0, 2, 2);
  mapping_check("wpp_tiles_3x2", "1", "3x2", 0, 2, 2);
  mapping_check("owf_2", "1", "", 2, 2, 2);
  mapping_check("wpp_owf_2", "1", "", 2, 2, 2);
  mapping_check("tiles_owf_2", "0", "2x2", 2, 1, 1);

  /* A per-frame changing ROI map: every frame must still get exactly one
   * complete budget. The map is selected by frame index. */
  {
    const int frames = 12;
    const int columns = 3;
    const int rows = 3;
    const int ctu_count = columns * rows;

    static const int8_t map0[9] = {6, 0, 0, 0, 0, 0, 0, 0, -6};
    static const int8_t map1[9] = {0, 0, 9, 0, 0, 0, -9, 0, 0};

    enc_input input = {
      .width = 192, .height = 136,
      .roi_map = NULL, .roi_width = 3, .roi_height = 3,
      .moving = 1, .phase_shift = 0,
    };
    kvz_config *cfg = make_config(&input, "ultrafast", "8", 300000,
                                  "lambda", 1, "1", 0, 1, NULL);
    kvz_encoder *enc = api->encoder_open(cfg);
    REQUIRE(enc != NULL);

    kvz_roi_rc_stats stats_before;
    REQUIRE(kvz_internal_get_roi_rc_stats(enc, &stats_before));

    int fed = 0;
    int flush = 0;
    int validated[32];
    for (int i = 0; i < 32; i++) validated[i] = 0;
    int validated_count = 0;
    while (1) {
      kvz_picture *in = NULL;
      kvz_picture *rec = NULL;
      kvz_picture *src = NULL;
      kvz_data_chunk *chunks = NULL;
      uint32_t len = 0;

      if (fed < frames) {
        in = api->picture_alloc(input.width, input.height);
        REQUIRE(in != NULL);
        in->pts = fed;
        fill_input(in, &input, fed);
        const int8_t *selected = (fed % 2) ? map1 : map0;
        in->roi.width = 3;
        in->roi.height = 3;
        in->roi.roi_array = malloc(9);
        REQUIRE(in->roi.roi_array);
        memcpy(in->roi.roi_array, selected, 9);
        fed++;
      } else {
        flush++;
      }
      REQUIRE(api->encoder_encode(enc, in, &chunks, &len, &rec, &src, NULL));
      api->chunk_free(chunks);
      api->picture_free(rec);
      api->picture_free(src);
      api->picture_free(in);

      for (int state = 0; state < (int)enc->num_encoder_states; state++) {
        kvz_roi_rc_ctu_observation obs;
        if (!kvz_internal_get_frame_observation(enc, state, 0, &obs)) continue;
        if (!obs.roi_rc_active) continue;
        int frame = obs.frame_num;
        if (frame < 0 || frame >= 32) continue;
        if (frame >= frames) continue;
        if (validated[frame]) continue;

        double target_sum = 0.0;
        for (int i = 0; i < ctu_count; i++) {
          kvz_roi_rc_ctu_observation ctu;
          REQUIRE(kvz_internal_get_frame_observation(enc, state, i, &ctu));
          REQUIRE(ctu.target_bits > 0.0);
          target_sum += ctu.target_bits;
        }
        REQUIRE_MSG(fabs(target_sum - obs.budget_bits) <=
                      1e-8 * fabs(obs.budget_bits),
                    "changing roi: frame %d incomplete budget", frame);
        validated[frame] = 1;
        validated_count++;
      }

      if (len == 0 && flush > 0) break;
      if (flush > 16) FAIL("flush did not terminate");
    }

    kvz_roi_rc_stats stats_after;
    REQUIRE(kvz_internal_get_roi_rc_stats(enc, &stats_after));
    REQUIRE_MSG(stats_after.budget_frames - stats_before.budget_frames >=
                  (uint64_t)frames,
                "changing roi: expected at least %d budgets, got %llu", frames,
                (unsigned long long)(stats_after.budget_frames -
                                     stats_before.budget_frames));
    REQUIRE_MSG(stats_after.budget_failures == stats_before.budget_failures,
                "changing roi: budget conservation failures");
    REQUIRE_MSG(validated_count == frames,
                "changing roi: only %d frames inspected", validated_count);

    api->encoder_close(enc);
    api->config_destroy(cfg);
  }
}

/* ------------------------------------------------------------------------- */
/* Compatibility group                                                       */
/* ------------------------------------------------------------------------- */

static void expect_open_failure(const kvz_config *cfg, const char *label)
{
  kvz_encoder *enc = api->encoder_open(cfg);
  REQUIRE_MSG(enc == NULL, "%s: encoder_open should have failed", label);
}

/* Run one encode in a child process so each encoder starts from a fresh
 * process image. Upstream Kvazaar reuses uninitialised padding across
 * encoders, so repeated encoders in one process are not byte-identical even
 * without any of our changes; a fresh child removes that. */
static void child_encode(const enc_input *input,
                         int fixed_qp,
                         const char *rc_algorithm,
                         int roi_rc,
                         int num_frames,
                         const char *path)
{
  pid_t pid = fork();
  REQUIRE(pid >= 0);
  if (pid == 0) {
    kvz_config *cfg = make_config(input, "ultrafast", "0",
                                  fixed_qp ? 0 : 180000, rc_algorithm,
                                  roi_rc, "0", 0, 1, NULL);
    if (fixed_qp) cfg->qp = 26;
    encode_sequence(input, cfg, num_frames, path, NULL);
    api->config_destroy(cfg);
    _exit(0);
  }
  int status = 0;
  waitpid(pid, &status, 0);
  REQUIRE_MSG(WIFEXITED(status) && WEXITSTATUS(status) == 0,
              "child encoder failed (status %d)", status);
}

static void compatibility_case_determinism(void)
{
  const char *a = "devcheck/out/compat_a.hevc";
  const char *b = "devcheck/out/compat_b.hevc";
  enc_input plain = {192, 136, NULL, 0, 0, 0, 0};

  /* Switch off: the two fresh-process streams must be identical. */
  remove(a);
  remove(b);
  child_encode(&plain, 0, "lambda", 0, 10, a);
  child_encode(&plain, 0, "lambda", 0, 10, b);
  REQUIRE_MSG(files_equal(a, b),
              "roi-rc disabled: output is not deterministic");

  /* Switch on, no ROI map: must be byte-identical to switch off. */
  remove(b);
  child_encode(&plain, 0, "lambda", 1, 10, b);
  REQUIRE_MSG(files_equal(a, b),
              "roi-rc enabled without an ROI map changed the output");

  /* Fixed QP path is untouched; roi-rc cannot be combined with it (that is
   * an invalid combination checked above), so both runs use the switch
   * off. They must be deterministic. */
  const char *qa = "devcheck/out/compat_qp_a.hevc";
  const char *qb = "devcheck/out/compat_qp_b.hevc";
  remove(qa);
  remove(qb);
  child_encode(&plain, 1, "no-rc", 0, 10, qa);
  child_encode(&plain, 1, "no-rc", 0, 10, qb);
  REQUIRE_MSG(files_equal(qa, qb),
              "fixed QP path is not deterministic");
}

static void compatibility_case_legacy_roi(void)
{
  /* The original ROI usage (delta QP map, switch off) must still encode
   * deterministically and must not be routed through the budget path. */
  const int8_t legacy_roi[9] = {-6, 3, 3, 3, 3, 3, 3, 3, -6};
  enc_input input = {192, 136, legacy_roi, 3, 3, 0, 0};

  const char *a = "devcheck/out/compat_roi_a.hevc";
  const char *b = "devcheck/out/compat_roi_b.hevc";
  remove(a);
  remove(b);
  child_encode(&input, 0, "lambda", 0, 10, a);
  child_encode(&input, 0, "lambda", 0, 10, b);
  REQUIRE_MSG(files_equal(a, b),
              "legacy ROI output is not deterministic");

  /* Also check in-process that legacy ROI never forms a roi-rc budget. */
  kvz_config *cfg = make_config(&input, "ultrafast", "0", 180000, "lambda",
                                0, "0", 0, 1, NULL);
  kvz_encoder *enc = api->encoder_open(cfg);
  REQUIRE(enc != NULL);
  kvz_roi_rc_stats stats;
  REQUIRE(kvz_internal_get_roi_rc_stats(enc, &stats));

  uint64_t bytes = run_encoder(&input, enc, 10, NULL, NULL);
  REQUIRE(bytes > 0);
  REQUIRE(kvz_internal_get_roi_rc_stats(enc, &stats));
  REQUIRE_MSG(stats.budget_frames == 0,
              "legacy ROI unexpectedly formed %llu budgets",
              (unsigned long long)stats.budget_frames);
  api->encoder_close(enc);
  api->config_destroy(cfg);
}

/* A present but all-zero map must use the regular rate control path: the
 * output must be byte-identical to no ROI at all, the frame-level model must
 * be active and no CTU budget may be formed. */
static void compatibility_case_all_zero_roi(void)
{
  const int8_t zero_roi[9] = {0, 0, 0, 0, 0, 0, 0, 0, 0};
  enc_input zero_input = {192, 136, zero_roi, 3, 3, 0, 0};
  enc_input plain_input = {192, 136, NULL, 0, 0, 0, 0};

  const char *a = "devcheck/out/compat_zero_a.hevc";
  const char *b = "devcheck/out/compat_zero_b.hevc";
  remove(a);
  remove(b);
  /* Both use the roi-rc switch; only one supplies an all-zero map. */
  child_encode(&zero_input, 0, "lambda", 1, 10, a);
  child_encode(&plain_input, 0, "lambda", 1, 10, b);
  REQUIRE_MSG(files_equal(a, b),
              "all-zero ROI changed the output compared to no ROI");

  /* Same comparison against the switch fully off and no ROI. */
  const char *c = "devcheck/out/compat_zero_c.hevc";
  remove(c);
  child_encode(&plain_input, 0, "lambda", 0, 10, c);
  REQUIRE_MSG(files_equal(b, c),
              "roi-rc enabled without ROI differs from roi-rc disabled");

  /* In-process: an all-zero map must not create budgets, and the CTU path
   * must stay on the regular model (target stays zero). */
  kvz_config *cfg = make_config(&zero_input, "ultrafast", "0", 180000,
                                "lambda", 1, "0", 0, 1, NULL);
  kvz_encoder *enc = api->encoder_open(cfg);
  REQUIRE(enc != NULL);
  kvz_roi_rc_stats stats;
  REQUIRE(kvz_internal_get_roi_rc_stats(enc, &stats));
  uint64_t budget_before = stats.budget_frames;

  int fed = 0;
  int flush = 0;
  while (1) {
    kvz_picture *in = NULL;
    kvz_picture *rec = NULL;
    kvz_picture *src = NULL;
    kvz_data_chunk *chunks = NULL;
    uint32_t len = 0;
    if (fed < 5) {
      in = api->picture_alloc(192, 136);
      REQUIRE(in);
      in->pts = fed;
      fill_input(in, &zero_input, fed);
      attach_roi(in, &zero_input);
      fed++;
    } else {
      flush++;
    }
    REQUIRE(api->encoder_encode(enc, in, &chunks, &len, &rec, &src, NULL));
    api->chunk_free(chunks);
    api->picture_free(rec);
    api->picture_free(src);
    api->picture_free(in);
    if (len == 0 && flush > 0) break;
    if (flush > 16) FAIL("flush did not terminate");
  }

  REQUIRE(kvz_internal_get_roi_rc_stats(enc, &stats));
  REQUIRE_MSG(stats.budget_frames == budget_before,
              "all-zero ROI formed a budget");
  kvz_roi_rc_ctu_observation obs;
  REQUIRE(kvz_internal_get_frame_observation(enc, 0, 0, &obs));
  REQUIRE_MSG(!obs.roi_rc_active, "all-zero ROI activated the budget path");
  REQUIRE_MSG(obs.target_bits == 0.0, "all-zero ROI set a CTU target");

  api->encoder_close(enc);
  api->config_destroy(cfg);
}

static void compatibility_case_interleaved(void)
{
  /* Two encoders in one process must not share ROI budget state. */
  const int8_t map[9] = {6, 0, 6, 0, 0, 0, 6, 0, 6};
  const int frames = 8;
  enc_input roi_input = {192, 136, map, 3, 3, 1, 0};
  enc_input plain_input = {192, 136, NULL, 0, 0, 0, 0};

  kvz_config *cfg_plain = make_config(&plain_input, "ultrafast", "8",
                                      180000, "lambda", 0, "0", 0, 1, NULL);
  kvz_config *cfg_roi = make_config(&roi_input, "ultrafast", "8", 180000,
                                    "lambda", 1, "0", 0, 1, NULL);
  kvz_encoder *plain = api->encoder_open(cfg_plain);
  kvz_encoder *roi = api->encoder_open(cfg_roi);
  REQUIRE_MSG(plain && roi, "could not open two encoders");

  for (int step = 0; step < frames * 2 + 32; step++) {
    kvz_picture *in_plain = NULL;
    kvz_picture *in_roi = NULL;
    kvz_picture *rec = NULL;
    kvz_picture *src = NULL;
    kvz_data_chunk *chunks = NULL;
    uint32_t len = 0;

    if (step < frames) {
      in_plain = api->picture_alloc(192, 136);
      REQUIRE(in_plain);
      in_plain->pts = step;
      fill_input(in_plain, &plain_input, step);
    }
    REQUIRE(api->encoder_encode(plain, in_plain, &chunks, &len, &rec, &src,
                                NULL));
    api->chunk_free(chunks);
    api->picture_free(rec);
    api->picture_free(src);
    api->picture_free(in_plain);

    chunks = NULL; len = 0; rec = NULL; src = NULL;
    if (step < frames) {
      in_roi = api->picture_alloc(192, 136);
      REQUIRE(in_roi);
      in_roi->pts = step;
      fill_input(in_roi, &roi_input, step);
      attach_roi(in_roi, &roi_input);
    }
    REQUIRE(api->encoder_encode(roi, in_roi, &chunks, &len, &rec, &src,
                                NULL));
    api->chunk_free(chunks);
    api->picture_free(rec);
    api->picture_free(src);
    api->picture_free(in_roi);
  }

  kvz_roi_rc_stats stats_roi, stats_plain;
  REQUIRE(kvz_internal_get_roi_rc_stats(roi, &stats_roi));
  REQUIRE(kvz_internal_get_roi_rc_stats(plain, &stats_plain));
  REQUIRE_MSG(stats_roi.budget_frames >= (uint64_t)frames,
              "interleaved roi-rc instance lost its budgets");
  REQUIRE_MSG(stats_plain.budget_frames == 0,
              "interleaved plain instance gained ROI budgets");

  api->encoder_close(plain);
  api->encoder_close(roi);
  api->config_destroy(cfg_plain);
  api->config_destroy(cfg_roi);
}

static void compatibility_case_config(void)
{
  /* Defaults and command-line-style toggles. */
  kvz_config *cfg = api->config_alloc();
  REQUIRE(cfg && api->config_init(cfg));
  REQUIRE_MSG(cfg->roi_rc == 0, "roi_rc must default to off");
  REQUIRE(api->config_parse(cfg, "no-roi-rc", NULL));
  REQUIRE(cfg->roi_rc == 0);
  REQUIRE(api->config_parse(cfg, "roi-rc", "true"));
  REQUIRE(cfg->roi_rc == 1);
  REQUIRE(api->config_parse(cfg, "roi-rc", "false"));
  REQUIRE(cfg->roi_rc == 0);
  api->config_destroy(cfg);

  /* Invalid combinations must be refused at encoder_open. */
  enc_input input = {192, 136, NULL, 0, 0, 0, 0};

  kvz_config *bad = make_config(&input, "ultrafast", "8", 0, "lambda",
                                1, "0", 0, 1, NULL);
  expect_open_failure(bad, "roi_rc without positive bitrate");
  api->config_destroy(bad);

  bad = make_config(&input, "ultrafast", "8", 180000, "oba",
                    1, "0", 0, 1, NULL);
  expect_open_failure(bad, "roi_rc with oba");
  api->config_destroy(bad);

  bad = make_config(&input, "ultrafast", "8", 180000, "no-rc",
                    1, "0", 0, 1, NULL);
  expect_open_failure(bad, "roi_rc with no rate control");
  api->config_destroy(bad);

  /* The valid combination must open. */
  kvz_config *good = make_config(&input, "ultrafast", "8", 180000, "lambda",
                                 1, "0", 0, 1, NULL);
  kvz_encoder *enc = api->encoder_open(good);
  REQUIRE_MSG(enc != NULL, "valid roi-rc configuration was rejected");
  api->encoder_close(enc);
  api->config_destroy(good);
}

static void group_compatibility(void)
{
  compatibility_case_config();
  compatibility_case_determinism();
  compatibility_case_legacy_roi();
  compatibility_case_all_zero_roi();
  compatibility_case_interleaved();
}

/* ------------------------------------------------------------------------- */
/* Main                                                                      */
/* ------------------------------------------------------------------------- */

int main(int argc, char **argv)
{
  api = kvz_api_get(8);
  if (!api) {
    fprintf(stderr, "kvz_api_get returned NULL\n");
    return 1;
  }
  if (argc != 2) {
    fprintf(stderr,
            "usage: %s <allocation|feedback|mapping|compatibility>\n",
            argv[0]);
    return 2;
  }
  g_group = argv[1];

  if (!strcmp(g_group, "allocation")) {
    group_allocation();
  } else if (!strcmp(g_group, "feedback")) {
    group_feedback();
  } else if (!strcmp(g_group, "mapping")) {
    group_mapping();
  } else if (!strcmp(g_group, "compatibility")) {
    group_compatibility();
  } else {
    fprintf(stderr, "unknown group: %s\n", g_group);
    return 2;
  }

  printf("ROI_RC_CASE %s PASS\n", g_group);
  return 0;
}
