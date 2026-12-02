/*
 * Copyright © 2026 Mozilla Foundation
 *
 * Projection sampling API verification for the mono equirectangular
 * ProjectionPrivate / PixelCrop pipeline.  Reuses the EBML buffer helpers
 * and in-memory reader from test/indexing.c (its main is renamed).
 *
 * Build:
 *   cc -std=c99 -O2 -Wall -Wextra -Iinclude src/nestegg.c \
 *      task_support/projection_check.c -lm -o .task-build/projection_check
 */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define main dump_helpers_main
#include "../test/dump.c"
#undef main

#define main indexing_helpers_main
#include "../test/indexing.c"
#undef main

#define ID_PROJECTION_PRIVATE 0x7672U

static unsigned int g_checks;

#define CHECK(cond) do { \
  ++g_checks; \
  if (!(cond)) { \
    fprintf(stderr, "CHECK failed at %s:%d: %s\n", __FILE__, __LINE__, #cond); \
    exit(1); \
  } \
} while (0)

#define CHECK_RC(got, expected) do { \
  int rc_ = (got); \
  ++g_checks; \
  if (rc_ != (expected)) { \
    fprintf(stderr, "CHECK_RC failed at %s:%d: got %d expected %d\n", \
            __FILE__, __LINE__, rc_, (int) (expected)); \
    exit(1); \
  } \
} while (0)

static int
almost(double a, double b, double tol)
{
  double d = fabs(a - b);
  return d <= tol;
}

static void
put_angle8(struct buffer * buffer, uint32_t id, double value)
{
  uint64_t bits;

  CHECK(sizeof(bits) == sizeof(value));
  memcpy(&bits, &value, sizeof(bits));
  buffer_put_id(buffer, id);
  buffer_put_size(buffer, 8);
  buffer_put_be(buffer, bits, 8);
}

/* Emit a version-0 equi ProjectionPrivate payload from four 0.32 ratios. */
static void
put_equi_private(struct buffer * out, double top, double bottom,
                 double left, double right)
{
  uint32_t raw[4];
  unsigned int i;
  double ratios[4] = { top, bottom, left, right };

  buffer_put_id(out, ID_PROJECTION_PRIVATE);
  buffer_put_size(out, 20);
  buffer_put_be(out, 0, 4);
  for (i = 0; i < 4; ++i) {
    raw[i] = (uint32_t) (ratios[i] * 4294967296.0 + 0.5);
    buffer_put_be(out, raw[i], 4);
  }
}

/* Build a synthetic single-video-track WebM with fully parameterized
   Projection / PixelCrop metadata.  priv == NULL omits ProjectionPrivate;
   priv_len > 0 emits the raw bytes verbatim. */
static void
build_equi_file(struct buffer * file,
                unsigned int width, unsigned int height,
                unsigned int crop_top, unsigned int crop_bottom,
                unsigned int crop_left, unsigned int crop_right,
                unsigned int projection_type,
                int stereo_mode,
                int emit_private,
                unsigned char const * priv, size_t priv_len,
                double yaw, double pitch, double roll)
{
  struct buffer segment = { 0 };
  struct buffer tracks = { 0 };
  struct buffer entry = { 0 };
  struct buffer video = { 0 };
  struct buffer projection = { 0 };
  struct buffer cluster = { 0 };

  buffer_put_uint(&entry, ID_TRACK_NUMBER, 1);
  buffer_put_uint(&entry, ID_TRACK_UID, 10);
  buffer_put_uint(&entry, ID_TRACK_TYPE, 1);
  buffer_put_string(&entry, ID_CODEC_ID, "V_VP8");

  buffer_put_uint(&video, 0xb0, width);          /* PixelWidth */
  buffer_put_uint(&video, 0xba, height);         /* PixelHeight */
  buffer_put_uint(&video, 0x54aa, crop_bottom); /* PixelCropBottom */
  buffer_put_uint(&video, 0x54bb, crop_top);    /* PixelCropTop */
  buffer_put_uint(&video, 0x54cc, crop_left);   /* PixelCropLeft */
  buffer_put_uint(&video, 0x54dd, crop_right);   /* PixelCropRight */
  if (stereo_mode >= 0)
    buffer_put_uint(&video, 0x53b8, (uint64_t) stereo_mode); /* StereoMode */

  buffer_put_uint(&projection, 0x7671, projection_type);
  if (emit_private) {
    if (priv && priv_len) {
      buffer_put_id(&projection, ID_PROJECTION_PRIVATE);
      buffer_put_size(&projection, priv_len);
      buffer_put(&projection, priv, priv_len);
    } else {
      put_equi_private(&projection, 0.0, 0.0, 0.0, 0.0);
    }
  }
  put_angle8(&projection, 0x7673, yaw);
  put_angle8(&projection, 0x7674, pitch);
  put_angle8(&projection, 0x7675, roll);
  buffer_put_master(&video, 0x7670, &projection);

  buffer_put_master(&entry, 0xe0, &video);
  buffer_put_master(&tracks, ID_TRACK_ENTRY, &entry);
  buffer_put_master(&segment, ID_TRACKS, &tracks);

  buffer_put_uint(&cluster, ID_TIMECODE, 0);
  put_simple_block(&cluster, 1, 0x80, 1);
  buffer_put_master(&segment, ID_CLUSTER, &cluster);

  put_ebml_header(file);
  buffer_put_master(file, ID_SEGMENT, &segment);

  buffer_destroy(&cluster);
  buffer_destroy(&projection);
  buffer_destroy(&video);
  buffer_destroy(&entry);
  buffer_destroy(&tracks);
  buffer_destroy(&segment);
}

static void
check_sample_case(nestegg_projection const * p, char const * name,
                  double wx, double wy, double wz,
                  double exp_u, double exp_v, int exp_cov, int exp_bnd)
{
  nestegg_projection_sample_result out;
  int rc = nestegg_projection_sample(p, wx, wy, wz, &out);

  CHECK_RC(rc, NESTEGG_PROJECTION_OK);
  if (!almost(out.u, exp_u, 1e-8) || !almost(out.v, exp_v, 1e-8) ||
      out.covered != exp_cov || out.boundary != exp_bnd) {
    fprintf(stderr,
            "case %s: got u=%.12f v=%.12f cov=%d bnd=%d; "
            "expected u=%.12f v=%.12f cov=%d bnd=%d\n",
            name, out.u, out.v, out.covered, out.boundary,
            exp_u, exp_v, exp_cov, exp_bnd);
    exit(1);
  }
  ++g_checks;
  printf("  ok %-16s u=% .6f v=% .6f covered=%d boundary=%d\n",
         name, out.u, out.v, out.covered, out.boundary);
}

static void
test_math_conventions(void)
{
  static const unsigned char zero_private[20] = { 0 };
  nestegg_projection p;

  printf("test_math_conventions\n");

  CHECK_RC(nestegg_projection_init(&p, 360, 180, 0, 0, 0, 0,
                                   0.0, 0.0, 0.0,
                                   zero_private, sizeof(zero_private)),
           NESTEGG_PROJECTION_OK);
  CHECK(p.magic == 0x4E505231U);
  CHECK(p.visible_width == 360 && p.visible_height == 180);

  /* Cardinal rays in the unrotated full 360x180 grid. */
  check_sample_case(&p, "front", 0, 0, 1, 0.5, 0.5, 1, 0);
  check_sample_case(&p, "right", 1, 0, 0, 0.75, 0.5, 1, 0);
  check_sample_case(&p, "left", -1, 0, 0, 0.25, 0.5, 1, 0);
  check_sample_case(&p, "up-pole", 0, 1, 0, 0.5, 0.0, 1, 1);
  check_sample_case(&p, "down-pole", 0, -1, 0, 0.5, 1.0, 1, 1);
  /* Seam direction is canonicalized to the half-open u = 0 end. */
  check_sample_case(&p, "back-seam", 0, 0, -1, 0.0, 0.5, 1, 0);

  /* Sign conventions for single pose angles. */
  CHECK_RC(nestegg_projection_init(&p, 360, 180, 0, 0, 0, 0,
                                   90.0, 0.0, 0.0,
                                   zero_private, sizeof(zero_private)),
           NESTEGG_PROJECTION_OK);
  check_sample_case(&p, "yaw+90-center", 0, 0, 1, 0.25, 0.5, 1, 0);

  CHECK_RC(nestegg_projection_init(&p, 360, 180, 0, 0, 0, 0,
                                   0.0, 90.0, 0.0,
                                   zero_private, sizeof(zero_private)),
           NESTEGG_PROJECTION_OK);
  check_sample_case(&p, "pitch+90-center", 0, 0, 1, 0.5, 1.0, 1, 1);

  CHECK_RC(nestegg_projection_init(&p, 360, 180, 0, 0, 0, 0,
                                   0.0, 0.0, 90.0,
                                   zero_private, sizeof(zero_private)),
           NESTEGG_PROJECTION_OK);
  check_sample_case(&p, "roll+90-center", 0, 0, 1, 0.5, 0.5, 1, 0);

  /* All three poses non-zero together with the task's reference crops and
     PixelCrop values (numbers match the independent Python reference). */
  {
    static const unsigned char base_private[20] = {
      0, 0, 0, 0,
      0x20, 0x00, 0x00, 0x00, /* top    0.125  */
      0x10, 0x00, 0x00, 0x00, /* bottom 0.0625  */
      0x40, 0x00, 0x00, 0x00, /* left   0.25    */
      0x10, 0x00, 0x00, 0x00  /* right  0.0625  */
    };
    CHECK_RC(nestegg_projection_init(&p, 320, 192, 0, 0, 4, 6,
                                     33.0, -12.0, 18.0,
                                     base_private, sizeof(base_private)),
             NESTEGG_PROJECTION_OK);
    CHECK(p.visible_x == 4 && p.visible_y == 0);
    CHECK(p.visible_width == 310 && p.visible_height == 192);
    CHECK(almost(p.spherical_crop_top, 0.125, 1e-15));
    CHECK(almost(p.spherical_crop_bottom, 0.0625, 1e-15));
    CHECK(almost(p.spherical_crop_left, 0.25, 1e-15));
    CHECK(almost(p.spherical_crop_right, 0.0625, 1e-15));

    check_sample_case(&p, "base-F", 0, 0, 1,
                      0.228245340916, 0.462505164144, 1, 0);
    check_sample_case(&p, "base-R", 1, 0, 0,
                      0.580299839389, 0.314379646429, 1, 0);
    check_sample_case(&p, "base-U-out", 0, 1, 0,
                      -0.122624146852, -0.006683844006, 0, 0);
    check_sample_case(&p, "base-B", 0, 0, -1,
                      0.932790795461, 0.460571758933, 1, 0);
    check_sample_case(&p, "base-L-out", -1, 0, 0,
                      -0.124245615156, 0.608697276648, 0, 0);
    check_sample_case(&p, "base-D", 0, -1, 0,
                      0.581921307693, 0.929760767083, 1, 0);
  }

  /* Spherical crop window: midpoint, edge boundary, outside and seam. */
  {
    static const unsigned char crop_private[20] = {
      0, 0, 0, 0,
      0x20, 0x00, 0x00, 0x00, /* top 0.125 */
      0x10, 0x00, 0x00, 0x00, /* bottom 0.0625 */
      0x40, 0x00, 0x00, 0x00, /* left 0.25 */
      0x10, 0x00, 0x00, 0x00  /* right 0.0625 */
    };
    CHECK_RC(nestegg_projection_init(&p, 320, 192, 0, 0, 0, 0,
                                     0, 0, 0,
                                     crop_private, sizeof(crop_private)),
             NESTEGG_PROJECTION_OK);
    /* Direction at full-coord (u=0.59375, v=0.53125), crop-domain center. */
    check_sample_case(&p, "crop-center",
                      0.552895010495, -0.098017140330, 0.827465858856,
                      0.5, 0.5, 1, 0);
    /* Left crop edge at u_full = 0.25 (longitude -90 deg). */
    check_sample_case(&p, "crop-left-edge", -1, 0, 0,
                      0.0, 0.461538461538, 1, 1);
    /* u_full = 0.1, outside the left crop; extrapolated crop coordinate. */
    check_sample_case(&p, "crop-outside",
                      -0.587785252292, 0.0, -0.809016994375,
                      -0.218181818182, 0.461538461538, 0, 0);
    /* Seam ray with both horizontal sides cropped is not covered and must
       not wrap to the other side of the seam. */
    check_sample_case(&p, "seam-cropped-out", 0, 0, -1,
                      1.090909090909, 0.461538461538, 0, 0);
  }

  /* PixelCrop stage two with no spherical crop. */
  {
    static const unsigned char zero_priv[20] = { 0 };
    CHECK_RC(nestegg_projection_init(&p, 320, 192, 2, 3, 4, 6,
                                     0, 0, 0,
                                     zero_priv, sizeof(zero_priv)),
             NESTEGG_PROJECTION_OK);
    CHECK(p.visible_x == 4 && p.visible_y == 2);
    CHECK(p.visible_width == 310 && p.visible_height == 187);
    check_sample_case(&p, "pix-front", 0, 0, 1,
                      0.496875, 0.497395833333, 1, 0);
    check_sample_case(&p, "pix-up-edge", 0, 1, 0,
                      0.496875, 0.010416666667, 1, 1);
    check_sample_case(&p, "pix-right", 1, 0, 0,
                      0.7390625, 0.497395833333, 1, 0);
    check_sample_case(&p, "pix-left", -1, 0, 0,
                      0.2546875, 0.497395833333, 1, 0);
  }

  /* Symmetric local field of view. */
  {
    static const unsigned char partial_priv[20] = {
      0, 0, 0, 0,
      0x40, 0x00, 0x00, 0x00, /* top 0.25 */
      0x40, 0x00, 0x00, 0x00, /* bottom 0.25 */
      0x40, 0x00, 0x00, 0x00, /* left 0.25 */
      0x40, 0x00, 0x00, 0x00  /* right 0.25 */
    };
    CHECK_RC(nestegg_projection_init(&p, 240, 120, 0, 0, 0, 0,
                                     0, 0, 0,
                                     partial_priv, sizeof(partial_priv)),
             NESTEGG_PROJECTION_OK);
    check_sample_case(&p, "partial-front", 0, 0, 1, 0.5, 0.5, 1, 0);
    check_sample_case(&p, "partial-right-edge", 1, 0, 0, 1.0, 0.5, 1, 1);
    check_sample_case(&p, "partial-outside",
                      -0.587785252292, 0.0, -0.809016994375,
                      -0.3, 0.5, 0, 0);
  }
}

static void
test_validation(void)
{
  static const unsigned char good_private[20] = { 0 };
  static const unsigned char bad_prefix[20] = {
    0x00, 0x00, 0x00, 0x01, 0, 0, 0, 0, 0, 0, 0, 0,
    0, 0, 0, 0, 0, 0, 0, 0
  };
  static const unsigned char bad_pair_v[20] = {
    0, 0, 0, 0,
    0x80, 0x00, 0x00, 0x00, /* top    0.5 */
    0x80, 0x00, 0x00, 0x00, /* bottom 0.5 -> sum 1.0, rejected */
    0, 0, 0, 0, 0, 0, 0, 0
  };
  static const unsigned char bad_pair_h[20] = {
    0, 0, 0, 0,
    0, 0, 0, 0, 0, 0, 0, 0,
    0xFF, 0xFF, 0xFF, 0xFF, /* left  ~1.0 */
    0x00, 0x00, 0x00, 0x01  /* right 1/2^32 -> sum == 1, rejected */
  };
  unsigned char short_private[19] = { 0 };
  unsigned char long_private[21] = { 0 };
  nestegg_projection p;
  nestegg_projection_sample_result out;
  double nan_value = strtod("NaN", NULL);
  double inf_value = strtod("Infinity", NULL);

  printf("test_validation\n");

  CHECK_RC(nestegg_projection_init(NULL, 320, 192, 0, 0, 0, 0,
                                   0, 0, 0, good_private, 20),
           NESTEGG_PROJECTION_E_ARGUMENT);

  CHECK_RC(nestegg_projection_init(&p, 0, 192, 0, 0, 0, 0,
                                   0, 0, 0, good_private, 20),
           NESTEGG_PROJECTION_E_ARGUMENT);
  CHECK_RC(nestegg_projection_init(&p, 320, 192, 0, 0, 0, 0,
                                   nan_value, 0, 0, good_private, 20),
           NESTEGG_PROJECTION_E_INVALID_METADATA);
  CHECK_RC(nestegg_projection_init(&p, 320, 192, 0, 0, 0, 0,
                                   0, inf_value, 0, good_private, 20),
           NESTEGG_PROJECTION_E_INVALID_METADATA);

  CHECK_RC(nestegg_projection_init(&p, 320, 192, 0, 0, 0, 0,
                                   0, 0, 0, NULL, 0),
           NESTEGG_PROJECTION_E_INVALID_PRIVATE);
  CHECK_RC(nestegg_projection_init(&p, 320, 192, 0, 0, 0, 0,
                                   0, 0, 0, short_private, sizeof(short_private)),
           NESTEGG_PROJECTION_E_INVALID_PRIVATE);
  CHECK_RC(nestegg_projection_init(&p, 320, 192, 0, 0, 0, 0,
                                   0, 0, 0, long_private, sizeof(long_private)),
           NESTEGG_PROJECTION_E_INVALID_PRIVATE);
  CHECK_RC(nestegg_projection_init(&p, 320, 192, 0, 0, 0, 0,
                                   0, 0, 0, bad_prefix, sizeof(bad_prefix)),
           NESTEGG_PROJECTION_E_INVALID_PRIVATE);
  CHECK_RC(nestegg_projection_init(&p, 320, 192, 0, 0, 0, 0,
                                   0, 0, 0, bad_pair_v, sizeof(bad_pair_v)),
           NESTEGG_PROJECTION_E_INVALID_CROP);
  CHECK_RC(nestegg_projection_init(&p, 320, 192, 0, 0, 0, 0,
                                   0, 0, 0, bad_pair_h, sizeof(bad_pair_h)),
           NESTEGG_PROJECTION_E_INVALID_CROP);

  /* PixelCrop rectangle must stay non-empty inside the raster. */
  CHECK_RC(nestegg_projection_init(&p, 100, 100, 0, 0, 60, 40,
                                   0, 0, 0, good_private, 20),
           NESTEGG_PROJECTION_E_INVALID_CROP);
  CHECK_RC(nestegg_projection_init(&p, 100, 100, 60, 40, 0, 0,
                                   0, 0, 0, good_private, 20),
           NESTEGG_PROJECTION_E_INVALID_CROP);

  /* Sampling argument validation. */
  CHECK_RC(nestegg_projection_sample(NULL, 0, 0, 1, &out),
           NESTEGG_PROJECTION_E_ARGUMENT);
  CHECK_RC(nestegg_projection_sample(&p, 0, 0, 1, NULL),
           NESTEGG_PROJECTION_E_ARGUMENT);
  memset(&p, 0, sizeof(p)); /* magic missing */
  CHECK_RC(nestegg_projection_sample(&p, 0, 0, 1, &out),
           NESTEGG_PROJECTION_E_ARGUMENT);

  CHECK_RC(nestegg_projection_init(&p, 320, 192, 0, 0, 0, 0,
                                   0, 0, 0, good_private, 20),
           NESTEGG_PROJECTION_OK);
  CHECK_RC(nestegg_projection_sample(&p, 0, 0, 0, &out),
           NESTEGG_PROJECTION_E_ARGUMENT);
  CHECK_RC(nestegg_projection_sample(&p, nan_value, 0, 1, &out),
           NESTEGG_PROJECTION_E_ARGUMENT);
  CHECK_RC(nestegg_projection_sample(&p, 0, inf_value, 1, &out),
           NESTEGG_PROJECTION_E_ARGUMENT);
  {
    double vec[3] = { 1.0, 2.0, 3.0 };
    CHECK_RC(nestegg_projection_sample_direction(&p, vec, &out),
             NESTEGG_PROJECTION_OK);
    CHECK(out.covered == 1);
  }
}

static void
test_track_path_and_lifetime(void)
{
  struct buffer file = { 0 };
  struct buffer_io io;
  nestegg * ctx = NULL;
  nestegg_projection p;
  nestegg_projection_sample_result out;
  static const unsigned char illegal_private[20] = {
    0, 0, 0, 0,
    0x80, 0x00, 0x00, 0x00,
    0x80, 0x00, 0x00, 0x00,
    0, 0, 0, 0, 0, 0, 0, 0
  };

  printf("test_track_path_and_lifetime\n");

  /* The exact metadata shape used by task_support/projection.c baseline. */
  {
    static const unsigned char base_private[20] = {
      0, 0, 0, 0,
      0x20, 0x00, 0x00, 0x00, /* top    0.125  */
      0x10, 0x00, 0x00, 0x00, /* bottom 0.0625  */
      0x40, 0x00, 0x00, 0x00, /* left   0.25    */
      0x10, 0x00, 0x00, 0x00  /* right  0.0625  */
    };
    build_equi_file(&file, 320, 192, 0, 0, 4, 6,
                    NESTEGG_VIDEO_PROJECTION_EQUIRECTANGULAR,
                    NESTEGG_VIDEO_MONO, 1,
                    base_private, sizeof(base_private),
                    33.0, -12.0, 18.0);
  }
  CHECK_RC(init_from_buffer(&ctx, &file, &io), 0);
  CHECK(nestegg_track_type(ctx, 0) == NESTEGG_TRACK_VIDEO);
  CHECK_RC(nestegg_track_projection(ctx, 0, &p), NESTEGG_PROJECTION_OK);
  CHECK(p.projection_type == NESTEGG_VIDEO_PROJECTION_EQUIRECTANGULAR);
  CHECK(almost(p.pose_yaw_deg, 33.0, 1e-12));
  CHECK(almost(p.pose_pitch_deg, -12.0, 1e-12));
  CHECK(almost(p.pose_roll_deg, 18.0, 1e-12));
  CHECK(almost(p.spherical_crop_left, 0.25, 1e-15));
  CHECK(almost(p.spherical_crop_top, 0.125, 1e-15));
  CHECK(p.width == 320 && p.height == 192);
  CHECK(p.pixel_crop_left == 4 && p.pixel_crop_right == 6);
  CHECK(p.visible_width == 310);

  /* The descriptor is independent of the reader: destroy and keep sampling. */
  nestegg_destroy(ctx);
  ctx = NULL;
  CHECK_RC(nestegg_projection_sample(&p, 0, 0, 1, &out),
           NESTEGG_PROJECTION_OK);
  CHECK(almost(out.u, 0.228245340916, 1e-8));
  CHECK(almost(out.v, 0.462505164144, 1e-8));
  CHECK(out.covered == 1);

  /* Error routing through the track API. */
  CHECK_RC(nestegg_track_projection(NULL, 0, &p),
           NESTEGG_PROJECTION_E_ARGUMENT);
  buffer_destroy(&file);

  build_equi_file(&file, 320, 192, 0, 0, 0, 0,
                  NESTEGG_VIDEO_PROJECTION_EQUIRECTANGULAR,
                  NESTEGG_VIDEO_MONO, 0, NULL, 0, 0, 0, 0);
  CHECK_RC(init_from_buffer(&ctx, &file, &io), 0);
  CHECK_RC(nestegg_track_projection(ctx, 0, &p),
           NESTEGG_PROJECTION_E_MISSING_PRIVATE);
  CHECK_RC(nestegg_track_projection(ctx, 99, &p),
           NESTEGG_PROJECTION_E_TRACK);
  nestegg_destroy(ctx);
  ctx = NULL;
  buffer_destroy(&file);

  build_equi_file(&file, 320, 192, 0, 0, 0, 0,
                  NESTEGG_VIDEO_PROJECTION_EQUIRECTANGULAR,
                  NESTEGG_VIDEO_MONO, 1,
                  illegal_private, sizeof(illegal_private), 0, 0, 0);
  CHECK_RC(init_from_buffer(&ctx, &file, &io), 0);
  CHECK_RC(nestegg_track_projection(ctx, 0, &p),
           NESTEGG_PROJECTION_E_INVALID_CROP);
  nestegg_destroy(ctx);
  ctx = NULL;
  buffer_destroy(&file);

  {
    unsigned char malformed[10] = { 0 };
    build_equi_file(&file, 320, 192, 0, 0, 0, 0,
                    NESTEGG_VIDEO_PROJECTION_EQUIRECTANGULAR,
                    NESTEGG_VIDEO_MONO, 1,
                    malformed, sizeof(malformed), 0, 0, 0);
    CHECK_RC(init_from_buffer(&ctx, &file, &io), 0);
    CHECK_RC(nestegg_track_projection(ctx, 0, &p),
             NESTEGG_PROJECTION_E_INVALID_PRIVATE);
    nestegg_destroy(ctx);
    ctx = NULL;
    buffer_destroy(&file);
  }

  /* Stereo equi is outside the mono scope. */
  build_equi_file(&file, 320, 192, 0, 0, 0, 0,
                  NESTEGG_VIDEO_PROJECTION_EQUIRECTANGULAR,
                  NESTEGG_VIDEO_STEREO_LEFT_RIGHT, 1, NULL, 0, 0, 0, 0);
  CHECK_RC(init_from_buffer(&ctx, &file, &io), 0);
  CHECK_RC(nestegg_track_projection(ctx, 0, &p),
           NESTEGG_PROJECTION_E_UNSUPPORTED);
  nestegg_destroy(ctx);
  ctx = NULL;
  buffer_destroy(&file);

  /* Cubemap is an unsupported layout even with a private payload. */
  build_equi_file(&file, 384, 192, 0, 0, 0, 0,
                  NESTEGG_VIDEO_PROJECTION_CUBEMAP,
                  NESTEGG_VIDEO_MONO, 1, NULL, 0, 0, 0, 0);
  CHECK_RC(init_from_buffer(&ctx, &file, &io), 0);
  CHECK_RC(nestegg_track_projection(ctx, 0, &p),
           NESTEGG_PROJECTION_E_UNSUPPORTED);
  nestegg_destroy(ctx);
  ctx = NULL;
  buffer_destroy(&file);
}

static void
test_fixture_projection_webm(void)
{
  FILE * fp = fopen("test/media/projection.webm", "rb");
  nestegg_io io;
  nestegg * ctx = NULL;
  nestegg_projection p;
  unsigned int tracks = 0;

  printf("test_fixture_projection_webm\n");
  CHECK(fp != NULL);

  io.read = stdio_read;
  io.seek = stdio_seek;
  io.tell = stdio_tell;
  io.userdata = fp;

  CHECK_RC(nestegg_init(&ctx, io, NULL, -1), 0);
  CHECK_RC(nestegg_track_count(ctx, &tracks), 0);
  CHECK(tracks >= 2);

  /* The shipped fixture is rectangular with roll -90: the new equi-only
     descriptor must report an unsupported layout while the legacy params
     interface keeps its exact behaviour. */
  {
    nestegg_video_params params;
    CHECK_RC(nestegg_track_video_params(ctx, 0, &params), 0);
    CHECK(params.width == 638 && params.height == 480);
    CHECK(params.projection_type == NESTEGG_VIDEO_PROJECTION_RECTANGULAR);
    CHECK(almost(params.projection_pose_roll, -90.0, 1e-9));
  }
  CHECK_RC(nestegg_track_projection(ctx, 0, &p),
           NESTEGG_PROJECTION_E_UNSUPPORTED);
  /* Track 1 is audio in this fixture. */
  CHECK(nestegg_track_type(ctx, 1) == NESTEGG_TRACK_AUDIO);
  CHECK_RC(nestegg_track_projection(ctx, 1, &p),
           NESTEGG_PROJECTION_E_TRACK);

  nestegg_destroy(ctx);
  fclose(fp);
}

int
main(void)
{
  test_math_conventions();
  test_validation();
  test_track_path_and_lifetime();
  test_fixture_projection_webm();
  printf("PROJECTION_CHECK_OK (%u assertions)\n", g_checks);
  return 0;
}
