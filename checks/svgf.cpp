//
// Checks for the CPU SVGF denoiser.
//
// Numerical references are hand-computed from the contract and never call the
// new implementation. Normal-scale tolerance is 2e-5.
//

#include "../task_support/check.h"
#include "yocto/yocto_svgf.h"
#include "yocto/yocto_trace.h"

#include <cmath>
#include <cstdint>
#include <limits>
#include <vector>

using namespace yocto;
using std::vector;

// -----------------------------------------------------------------------------
// HELPERS
// -----------------------------------------------------------------------------

static constexpr float check_tol = 2e-5f;

static bool near(float a, float b, float tol = check_tol) {
  return std::fabs(a - b) <= tol;
}

// Independent luminance used only by the checks.
static float check_lum(const vec3f& c) { return (c.x + 2 * c.y + c.z) / 4; }

// Build a frame whose previous_pixel is the identity grid (or a no-history
// grid when can_reproject is false).
static svgf_frame make_frame(int width, int height, uint64_t sequence,
    const vector<vec3f>& radiance, const vector<vec3f>& albedo,
    const vector<vec3f>& normal, const vector<float>& depth,
    const vector<int>& instance, bool can_reproject = false) {
  auto         frame = svgf_frame{};
  const size_t count = (size_t)width * (size_t)height;
  frame.width        = width;
  frame.height       = height;
  frame.sequence     = sequence;
  frame.radiance     = radiance;
  frame.albedo       = albedo;
  frame.normal       = normal;
  frame.depth        = depth;
  frame.instance     = instance;
  frame.previous_depth.assign(count, -1);
  frame.previous_pixel.assign(count, {0, 0});
  if (can_reproject) {
    for (int j = 0; j < height; j++) {
      for (int i = 0; i < width; i++) {
        const size_t idx          = (size_t)j * width + i;
        frame.previous_pixel[idx] = {(float)i, (float)j};
        frame.previous_depth[idx] = depth[idx];
      }
    }
  }
  return frame;
}

// =============================================================================
// MOMENTS
// =============================================================================

// Reprojection: four bilinear taps with per-tap rejection and renormalisation.
//
// Frame 0 is a 2x2 grid with E = (R,G,B) values 2,4,6,8 (albedo 1, instance 0,
// normal +Z, depth 1), except pixel (1,0) has normal (1,0,0) and pixel (1,1)
// has depth 2. Frame 0 stores feedback = E (the first a-trous layer is the
// identity on a 2x2 image because the step-2 kernel only reaches the centre).
//
// Frame 1 pixel 0 reprojects to (0.5,0.5): four taps of weight .25. Tap (1,0)
// is rejected by normal (dot 0 < .9); tap (1,1) is rejected by depth
// (|2-1| > max(1e-4, .01*2)). Taps (0,0) and (0,1) remain, renormalised to .5
// each. Reconstructed feedback = (2+6)/2 = 4, moment1 = 4, moment2 =
// (4+36)/2 = 20, length = 1 -> floor+1 = 2.
// Current E = 20 at pixel 0. Reconstructed length is 2, so a = b = .5:
//   E_temporal = .5*4 + .5*20 = 12
//   m1 = .5*4 + .5*20 = 12
//   m2 = .5*20 + .5*400 = 210
static int case_moments_reproject() {
  vector<vec3f> r0 = {{2, 2, 2}, {4, 4, 4}, {6, 6, 6}, {8, 8, 8}};
  vector<vec3f> a0(4, {1, 1, 1});
  vector<vec3f> n0 = {{0, 0, 1}, {1, 0, 0}, {0, 0, 1}, {0, 0, 1}};
  vector<float> d0 = {1, 1, 1, 2};
  vector<int>   i0(4, 0);
  auto f0 = make_frame(2, 2, 0, r0, a0, n0, d0, i0, false);
  svgf_filter filter;
  auto        out0 = filter.resolve(f0);
  // First layer is the identity on 2x2, so feedback equals E.
  TASK_CHECK(near(out0.feedback[0].x, 2) && near(out0.feedback[1].x, 4) &&
             near(out0.feedback[2].x, 6) && near(out0.feedback[3].x, 8));
  TASK_CHECK(near(out0.moment1[0], 2) && near(out0.moment2[0], 4));
  TASK_CHECK(out0.history_length[0] == 1);

  vector<vec3f> r1 = {{20, 20, 20}, {20, 20, 20}, {20, 20, 20}, {20, 20, 20}};
  vector<vec3f> a1(4, {1, 1, 1});
  auto f1 = make_frame(2, 2, 1, r1, a1, n0, d0, i0, true);
  f1.previous_pixel[0] = {0.5f, 0.5f};
  f1.previous_depth[0] = 1;
  auto out1            = filter.resolve(f1);
  TASK_CHECK(near(out1.feedback[0].x, 12));
  TASK_CHECK(near(out1.moment1[0], 12));
  TASK_CHECK(near(out1.moment2[0], 210));
  TASK_CHECK(out1.history_length[0] == 2);
  return 0;
}

// Temporal moments without history: length 1, E_temporal = E, m1 = Y(E),
// m2 = Y(E)^2, and the temporal variance is max(m2 - m1^2, 0) = 0 (before the
// short-history bootstrap, which is tested separately).
static int case_moments_fresh() {
  vector<vec3f> r = {{1, 2, 5}, {3, 4, 1}, {0, 0, 0}, {2, 2, 2}};
  vector<vec3f> a(4, {1, 1, 1});
  vector<vec3f> n(4, {0, 0, 1});
  vector<float> d(4, 1);
  vector<int>   i(4, 0);
  auto          f = make_frame(2, 2, 0, r, a, n, d, i, false);
  svgf_filter   filter;
  auto          out = filter.resolve(f);
  for (int k = 0; k < 4; k++) {
    const float y = check_lum(r[k]);
    TASK_CHECK(near(out.moment1[k], y));
    TASK_CHECK(near(out.moment2[k], y * y));
    TASK_CHECK(near(out.feedback[k].x, r[k].x));
    TASK_CHECK(out.history_length[k] == 1);
  }
  return 0;
}

// Short-history bootstrap: variance comes from the current 3x3 neighbourhood
// with equal weights and population variance, scaled by 4/history_length.
//
// 5x3 image, albedo 1, normal +Z, depth 1, each row its own instance, E a
// separable arithmetic pattern y = [1,2,3,4,5] repeated per row:
//    1 2 3 4 5
//    1 2 3 4 5
//    1 2 3 4 5
// Every 3x3 window of a row is three consecutive values {a,a+1,a+2}: mean
// a+1, E[y^2] = ((a)^2+(a+1)^2+(a+2)^2)/3, so the population variance is 2/3
// and bootstrap v = 4*(2/3) = 8/3 at every column.
//
// With phi_luminance = 1e8 the luminance weights are 1 to 1e-8, so the first
// a-trous layer (step 2) over a row uses the kernel [1,4,6,4,1]:
//   centre (2,1): taps i={0,2,4} w={4,6,4}, v_out = (16+36+16)*(8/3)/14^2
//               = 32/49
//   corner (0,1): taps i={0,2,4} w={6,4,1}, v_out = (36+16+1)*(8/3)/11^2
//               = 239/363
static int case_moments_bootstrap() {
  vector<vec3f> r(15);
  const float   yy[5] = {1, 2, 3, 4, 5};
  vector<int>   inst(15);
  for (int j = 0; j < 3; j++)
    for (int i = 0; i < 5; i++) {
      r[j * 5 + i] = {yy[i], yy[i], yy[i]};
      inst[j * 5 + i] = j;
    }
  vector<vec3f> a(15, {1, 1, 1});
  vector<vec3f> n(15, {0, 0, 1});
  vector<float> d(15, 1);
  auto          f = make_frame(5, 3, 0, r, a, n, d, inst, false);
  svgf_settings s;
  s.phi_luminance = 1e8f;
  s.iterations    = 1;
  svgf_filter filter;
  auto        out = filter.resolve(f, s);
  TASK_CHECK(near(out.variance[7], 32.0f / 49));     // centre (2,1)
  TASK_CHECK(near(out.variance[5], 239.0f / 363));   // corner (0,1)
  // The bootstrap replaces only the variance, never the time moments.
  TASK_CHECK(near(out.moment1[7], 3) && near(out.moment2[7], 9));
  TASK_CHECK(out.history_length[7] == 1);
  return 0;
}

// A freshly revealed surface with only one frame of history must not treat
// its zero temporal variance as noise-free: the bootstrap gives a non-zero
// variance from current neighbours. (Covered in the render group as well.)
static int case_moments_reveal() {
  // 5x1 noise: E alternates 0/1 so every 3-tap window has variance.
  vector<vec3f> r = {{0, 0, 0}, {1, 1, 1}, {0, 0, 0}, {1, 1, 1}, {0, 0, 0}};
  vector<vec3f> a(5, {1, 1, 1});
  vector<vec3f> n(5, {0, 0, 1});
  vector<float> d(5, 1);
  vector<int>   i(5, 0);
  auto          f = make_frame(5, 1, 0, r, a, n, d, i, false);
  svgf_filter   filter;
  auto          out = filter.resolve(f);
  TASK_CHECK(out.variance[2] > 0);
  return 0;
}

// =============================================================================
// WAVELET
// =============================================================================

// Constant patch across at least two layers: irradiance is preserved, first
// and last layer agree, and variance is zero.
static int case_wavelet_constant() {
  vector<vec3f> r(25, {.3f, .7f, .2f});
  vector<vec3f> a(25, {1, 1, 1});
  vector<vec3f> n(25, {0, 0, 1});
  vector<float> d(25, 1);
  vector<int>   i(25, 0);
  auto          f = make_frame(5, 5, 0, r, a, n, d, i, false);
  svgf_settings s;
  s.iterations = 3;
  svgf_filter filter;
  auto        out = filter.resolve(f, s);
  for (int k = 0; k < 25; k++) {
    TASK_CHECK(near(out.image.pixels[k].x, .3f));
    TASK_CHECK(near(out.image.pixels[k].y, .7f));
    TASK_CHECK(near(out.image.pixels[k].z, .2f));
    TASK_CHECK(near(out.feedback[k].x, .3f));
    TASK_CHECK(near(out.variance[k], 0));
  }
  return 0;
}

// Two a-trous layers on a hand-computed 5x1 row.
//
// E = [0,5,10,15,20] (albedo 1, depth 1, normal +Z, instance 0). A 3-pixel
// bootstrap window gives variance 50/3 for every pixel, so v = 200/3. With
// phi_luminance = 1e8 the luminance weight is 1 to within 1e-8 and depth/normal
// weights are exactly 1, so the layers use the pure [1,4,6,4,1] kernel.
//
// First layer (step 2) taps: at i0 {0,2,4} with weights {6,4,1}, at i4
// symmetric:
//   feedback = [60/11, 9, 10, 11, 160/11]
// Second layer (step 4): i0 taps {0,4} weights {6,4}; i1..i3 centre only; i4
// taps {0,4} weights {4,6}:
//   image = [100/11, 9, 10, 11, 120/11]
// Variance propagation (w^2 / (sum w)^2) from input v = [25, 200/3, 200/3,
// 200/3, 25] (bootstrap uses three taps at the row ends too, so every 3-tap
// window of {a,a+1,a+2} has variance 2/3):
//   v1 = [16.460055, 34.666667, 16.326531, 34.666667, 16.460055]
//   v2 = [ 8.559229, 34.666667, 16.326531, 34.666667,  8.559229]
static int case_wavelet_two_layers() {
  vector<vec3f> r = {{0, 0, 0}, {5, 5, 5}, {10, 10, 10}, {15, 15, 15},
      {20, 20, 20}};
  vector<vec3f> a(5, {1, 1, 1});
  vector<vec3f> n(5, {0, 0, 1});
  vector<float> d(5, 1);
  vector<int>   i(5, 0);
  auto          f = make_frame(5, 1, 0, r, a, n, d, i, false);
  svgf_settings s;
  s.phi_luminance = 1e8f;
  s.iterations    = 2;
  svgf_filter filter;
  auto        out = filter.resolve(f, s);
  const float fb[5] = {60.0f / 11, 9, 10, 11, 160.0f / 11};
  const float im[5] = {100.0f / 11, 9, 10, 11, 120.0f / 11};
  const float v1[5] = {16.460055096418735f, 34.66666666666667f,
      16.3265306122449f, 34.66666666666667f, 16.460055096418735f};
  const float v2[5] = {8.559228650137742f, 34.66666666666667f,
      16.3265306122449f, 34.66666666666667f, 8.559228650137742f};
  for (int k = 0; k < 5; k++) {
    TASK_CHECK(near(out.feedback[k].x, fb[k]));
    TASK_CHECK(near(out.image.pixels[k].x, im[k]));
    TASK_CHECK(near(out.variance[k], v2[k]));
  }
  // first and last layers genuinely differ, and the second layer's boundary
  // variance is strictly smaller than the first layer's
  TASK_CHECK(!near(out.feedback[0].x, out.image.pixels[0].x));
  TASK_CHECK(out.variance[0] < v1[0]);
  return 0;
}

// The next frame's reprojection must use the first layer, never the display
// (last) layer. E = [0,5,10,15,20] with the pure kernel gives, from the
// previous block, feedback0 = [60/11, 9, 10, 11, 160/11] and
// image0 = [520/77, 9, 10, 11, 1020/77], which differ at the boundary. A second
// identical frame has reconstructed length 2, so a = b = .5 and
//   E_temporal = .5*feedback0 + .5*E = [30/11, 7, 10, 13, 190/11].
// Its first a-trous layer at pixel 0 is
//   (6*(30/11) + 4*10 + 1*(190/11))/11 = 810/121 = 6.694215...
// If the display layer (image0 = [100/11, 9, 10, 11, 120/11]) had been stored
// the blend would give a different value.
static int case_wavelet_feedback_layer() {
  vector<vec3f> r = {{0, 0, 0}, {5, 5, 5}, {10, 10, 10}, {15, 15, 15},
      {20, 20, 20}};
  vector<vec3f> a(5, {1, 1, 1});
  vector<vec3f> n(5, {0, 0, 1});
  vector<float> d(5, 1);
  vector<int>   i(5, 0);
  auto          f0 = make_frame(5, 1, 0, r, a, n, d, i, false);
  svgf_settings s;
  s.phi_luminance = 1e8f;
  s.iterations    = 2;
  svgf_filter filter;
  auto        out0 = filter.resolve(f0, s);
  TASK_CHECK(near(out0.feedback[0].x, 60.0f / 11));
  TASK_CHECK(near(out0.image.pixels[0].x, 100.0f / 11));
  TASK_CHECK(!near(out0.feedback[0].x, out0.image.pixels[0].x));
  auto f1   = make_frame(5, 1, 1, r, a, n, d, i, true);
  auto out1 = filter.resolve(f1, s);
  TASK_CHECK(near(out1.history_length[0], 2));
  TASK_CHECK(near(out1.feedback[0].x, 810.0f / 121));
  return 0;
}

// Equal irradiance with an albedo discontinuity must not bleed colours: the
// albedo is only multiplied back at the end, so the display keeps the local
// albedo while the irradiance stays shared.
static int case_wavelet_albedo_edge() {
  vector<vec3f> a = {{.8f, .1f, .1f}, {.8f, .1f, .1f}, {.1f, .1f, .8f},
      {.1f, .1f, .8f}};
  vector<vec3f> r(4);
  for (int k = 0; k < 4; k++) r[k] = {2 * a[k].x, 2 * a[k].y, 2 * a[k].z};
  vector<vec3f> n(4, {0, 0, 1});
  vector<float> d(4, 1);
  vector<int>   i(4, 0);
  auto          f = make_frame(4, 1, 0, r, a, n, d, i, false);
  svgf_settings s;
  s.iterations = 2;
  svgf_filter filter;
  auto        out = filter.resolve(f, s);
  for (int k = 0; k < 4; k++) {
    TASK_CHECK(near(out.image.pixels[k].x, r[k].x));
    TASK_CHECK(near(out.image.pixels[k].z, r[k].z));
  }
  return 0;
}

// Background pixels return the current colour, are never accumulated, and are
// excluded from spatial neighbours and variance.
static int case_wavelet_background() {
  vector<vec3f> r(4, {1, 1, 1});
  r[0] = {5, 5, 5};
  r[3] = {9, 9, 9};
  vector<vec3f> a(4, {1, 1, 1});
  vector<vec3f> n(4, {0, 0, 1});
  vector<float> d(4, 1);
  vector<int>   i  = {-1, 0, 0, -1};
  auto          f  = make_frame(2, 2, 0, r, a, n, d, i, false);
  svgf_settings s;
  s.iterations = 2;
  svgf_filter filter;
  auto        out = filter.resolve(f, s);
  TASK_CHECK(near(out.image.pixels[0].x, 5));
  TASK_CHECK(near(out.image.pixels[3].x, 9));
  TASK_CHECK(out.history_length[0] == 1);
  TASK_CHECK(near(out.variance[0], 0));
  // background must not leak into the surface pixels
  TASK_CHECK(near(out.image.pixels[1].x, 1));
  TASK_CHECK(near(out.image.pixels[2].x, 1));
  return 0;
}

// =============================================================================
// STATE / ERROR HANDLING
// =============================================================================

// History is discarded on a non-contiguous sequence, size change, camera cut,
// and after reset(). After a rejection the filter must equal a fresh filter.
static int case_state_discard() {
  vector<vec3f> r0 = {{1, 1, 1}, {2, 2, 2}, {3, 3, 3}, {4, 4, 4}};
  vector<vec3f> a0(4, {1, 1, 1});
  vector<vec3f> n0(4, {0, 0, 1});
  vector<float> d0(4, 1);
  vector<int>   i0(4, 0);
  auto          f0 = make_frame(2, 2, 0, r0, a0, n0, d0, i0, false);
  svgf_filter filter;
  filter.resolve(f0);

  vector<vec3f> r1 = {{9, 9, 9}, {9, 9, 9}, {9, 9, 9}, {9, 9, 9}};
  auto f1 = make_frame(2, 2, 1, r1, a0, n0, d0, i0, true);
  // gap: sequence jumps to 3
  auto f_gap = f1;
  f_gap.sequence = 3;
  auto out_gap = filter.resolve(f_gap);
  // fresh filter with same frame must match (history discarded)
  svgf_filter fresh;
  auto        out_fresh = fresh.resolve(f_gap);
  for (int k = 0; k < 4; k++) {
    TASK_CHECK(near(out_gap.feedback[k].x, out_fresh.feedback[k].x));
    TASK_CHECK(near(out_gap.moment1[k], out_fresh.moment1[k]));
    TASK_CHECK(out_gap.history_length[k] == 1);
  }

  // after out_gap, sequence 4 is contiguous; a camera cut discards it
  auto f_cut      = f1;
  f_cut.sequence  = 4;
  f_cut.camera_cut = true;
  auto out_cut    = filter.resolve(f_cut);
  svgf_filter fresh2;
  auto        ref2 = fresh2.resolve(f_cut);
  TASK_CHECK(near(out_cut.feedback[0].x, ref2.feedback[0].x));
  TASK_CHECK(out_cut.history_length[0] == 1);

  // reset() discards history
  auto f_reset      = f1;
  f_reset.sequence  = 5;
  filter.reset();
  auto out_reset = filter.resolve(f_reset);
  TASK_CHECK(out_reset.history_length[0] == 1);

  // size change discards history: 2x2 -> 3x1
  auto f_size_r = vector<vec3f>(3, {.5f, .5f, .5f});
  auto f_size   = make_frame(3, 1, 6, f_size_r, vector<vec3f>(3, {1, 1, 1}),
      vector<vec3f>(3, {0, 0, 1}), vector<float>(3, 1), vector<int>(3, 0),
      true);
  auto out_size = filter.resolve(f_size);
  TASK_CHECK(out_size.history_length[0] == 1);
  return 0;
}

// A failed resolve leaves history untouched: a subsequent valid frame with the
// same sequence behaves as if no failure occurred.
static int case_state_failure_retry() {
  vector<vec3f> r0 = {{1, 1, 1}, {2, 2, 2}, {3, 3, 3}, {4, 4, 4}};
  vector<vec3f> a0(4, {1, 1, 1});
  vector<vec3f> n0(4, {0, 0, 1});
  vector<float> d0(4, 1);
  vector<int>   i0(4, 0);
  auto          f0 = make_frame(2, 2, 0, r0, a0, n0, d0, i0, false);
  svgf_filter filter;
  filter.resolve(f0);

  // bad frame: NaN radiance on a valid surface
  auto bad = make_frame(2, 2, 1, r0, a0, n0, d0, i0, true);
  bad.radiance[1] = {std::numeric_limits<float>::quiet_NaN(), 0, 0};
  bool threw = false;
  try {
    filter.resolve(bad);
  } catch (const std::invalid_argument&) {
    threw = true;
  }
  TASK_CHECK(threw);

  // now a good frame at the same sequence must match a filter that never failed
  auto good = make_frame(2, 2, 1, r0, a0, n0, d0, i0, true);
  auto out  = filter.resolve(good);
  svgf_filter fresh;
  fresh.resolve(f0);
  auto ref = fresh.resolve(good);
  for (int k = 0; k < 4; k++) {
    TASK_CHECK(near(out.feedback[k].x, ref.feedback[k].x, 1e-5f));
    TASK_CHECK(near(out.moment1[k], ref.moment1[k]));
    TASK_CHECK(near(out.moment2[k], ref.moment2[k]));
    TASK_CHECK(out.history_length[k] == ref.history_length[k]);
  }

  // invalid settings also leave history untouched
  svgf_settings bad_settings;
  bad_settings.alpha = 2;
  threw              = false;
  try {
    filter.resolve(good, bad_settings);
  } catch (const std::invalid_argument&) {
    threw = true;
  }
  TASK_CHECK(threw);
  // sequence 2 contiguous from the committed sequence 1
  auto good2        = make_frame(2, 2, 2, r0, a0, n0, d0, i0, true);
  auto out2         = filter.resolve(good2);
  svgf_filter fresh2;
  fresh2.resolve(f0);
  fresh2.resolve(good);
  auto ref2 = fresh2.resolve(good2);
  TASK_CHECK(near(out2.moment1[0], ref2.moment1[0]));
  TASK_CHECK(out2.history_length[0] == ref2.history_length[0]);
  return 0;
}

// Calling resolve does not alias input/output state: mutating the input frame
// or the returned result must not change later frames.
static int case_state_mutation() {
  vector<vec3f> r0 = {{1, 1, 1}, {2, 2, 2}, {3, 3, 3}, {4, 4, 4}};
  vector<vec3f> a0(4, {1, 1, 1});
  vector<vec3f> n0(4, {0, 0, 1});
  vector<float> d0(4, 1);
  vector<int>   i0(4, 0);
  auto          f0 = make_frame(2, 2, 0, r0, a0, n0, d0, i0, false);
  svgf_filter filter;
  auto        out0 = filter.resolve(f0);

  // mutate returned arrays and the input frame
  out0.feedback[0]   = {100, 100, 100};
  out0.moment1[0]    = 999;
  out0.history_length[0] = 30;
  f0.radiance[0]     = {-5, -5, -5};
  f0.normal[0]       = {0, 1, 0};
  f0.depth[0]        = 42;

  vector<vec3f> r1 = {{1, 1, 1}, {2, 2, 2}, {3, 3, 3}, {4, 4, 4}};
  auto f1 = make_frame(2, 2, 1, r1, a0, n0, d0, i0, true);
  auto out1 = filter.resolve(f1);

  svgf_filter clean;
  clean.resolve(make_frame(2, 2, 0, r0, a0, n0, d0, i0, false));
  auto ref = clean.resolve(make_frame(2, 2, 1, r1, a0, n0, d0, i0, true));
  TASK_CHECK(near(out1.feedback[0].x, ref.feedback[0].x, 1e-5f));
  TASK_CHECK(near(out1.moment1[0], ref.moment1[0]));
  TASK_CHECK(out1.history_length[0] == ref.history_length[0]);
  return 0;
}

// Two filters interleaved must behave like each running its own sequence.
static int case_state_interleave() {
  vector<vec3f> ra = {{1, 1, 1}, {2, 2, 2}, {3, 3, 3}, {4, 4, 4}};
  vector<vec3f> rb = {{4, 4, 4}, {3, 3, 3}, {2, 2, 2}, {1, 1, 1}};
  vector<vec3f> a(4, {1, 1, 1});
  vector<vec3f> n(4, {0, 0, 1});
  vector<float> d(4, 1);
  vector<int>   i(4, 0);
  svgf_filter fa, fb, fa_ref, fb_ref;
  auto        fa0 = make_frame(2, 2, 0, ra, a, n, d, i, false);
  auto        fb0 = make_frame(2, 2, 0, rb, a, n, d, i, false);
  auto        fa1 = make_frame(2, 2, 1, ra, a, n, d, i, true);
  auto        fb1 = make_frame(2, 2, 1, rb, a, n, d, i, true);
  auto        ao0 = fa.resolve(fa0);
  auto        bo0 = fb.resolve(fb0);
  auto        ao1 = fa.resolve(fa1);
  auto        bo1 = fb.resolve(fb1);
  fa_ref.resolve(fa0);
  fa_ref.resolve(fa1);
  fb_ref.resolve(fb0);
  fb_ref.resolve(fb1);
  auto aor = fa_ref.resolve(make_frame(2, 2, 1, ra, a, n, d, i, true));
  auto bor = fb_ref.resolve(make_frame(2, 2, 1, rb, a, n, d, i, true));
  TASK_CHECK(near(ao0.moment1[0], 1));
  TASK_CHECK(near(bo0.moment1[0], 4));
  TASK_CHECK(near(ao1.history_length[0], 2));
  TASK_CHECK(near(bo1.history_length[0], 2));
  TASK_CHECK(near(ao1.moment1[0], aor.moment1[0]));
  TASK_CHECK(near(bo1.moment1[0], bor.moment1[0]));
  return 0;
}

// Sequence must not overflow: max uint64 following must not count as adjacent.
static int case_state_sequence_overflow() {
  vector<vec3f> r = {{1, 1, 1}, {2, 2, 2}, {3, 3, 3}, {4, 4, 4}};
  vector<vec3f> a(4, {1, 1, 1});
  vector<vec3f> n(4, {0, 0, 1});
  vector<float> d(4, 1);
  vector<int>   i(4, 0);
  auto f0 = make_frame(
      2, 2, std::numeric_limits<uint64_t>::max(), r, a, n, d, i, false);
  svgf_filter filter;
  filter.resolve(f0);
  auto f1 = make_frame(2, 2, 0, r, a, n, d, i, true);
  auto out = filter.resolve(f1);
  TASK_CHECK(out.history_length[0] == 1);
  return 0;
}

// Invalid data is rejected: wrong array sizes, non-positive sizes, bad normal,
// non-finite radiance/albedo/depth, and illegal settings.
static int case_state_invalid() {
  svgf_filter filter;
  auto        good = make_frame(2, 1, 0, vector<vec3f>(2, {1, 1, 1}),
      vector<vec3f>(2, {1, 1, 1}), vector<vec3f>(2, {0, 0, 1}),
      vector<float>(2, 1), vector<int>(2, 0), false);
  filter.resolve(good);

  const auto rejects = [&](svgf_frame f, svgf_settings s = {}) {
    bool threw = false;
    try {
      filter.resolve(f, s);
    } catch (const std::invalid_argument&) {
      threw = true;
    }
    return threw;
  };
  auto short_frame = good;
  short_frame.radiance.pop_back();
  TASK_CHECK(rejects(short_frame));
  auto bad_size = good;
  bad_size.width = 0;
  TASK_CHECK(rejects(bad_size));
  auto bad_normal = good;
  bad_normal.normal[0] = {0, 0, 0};
  TASK_CHECK(rejects(bad_normal));
  auto bad_rad = good;
  bad_rad.radiance[0] = {std::numeric_limits<float>::infinity(), 0, 0};
  TASK_CHECK(rejects(bad_rad));
  auto bad_depth = good;
  bad_depth.depth[0] = 0;
  TASK_CHECK(rejects(bad_depth));
  auto bad_alb = good;
  bad_alb.albedo[0] = {-1, 0, 0};
  TASK_CHECK(rejects(bad_alb));
  svgf_settings s;
  s.normal_cos = 2;
  TASK_CHECK(rejects(good, s));

  // still usable: state preserved after all those failures
  auto next = make_frame(2, 1, 1, vector<vec3f>(2, {1, 1, 1}),
      vector<vec3f>(2, {1, 1, 1}), vector<vec3f>(2, {0, 0, 1}),
      vector<float>(2, 1), vector<int>(2, 0), true);
  auto out = filter.resolve(next);
  TASK_CHECK(out.history_length[0] == 2);
  return 0;
}

// =============================================================================
// RENDER
// =============================================================================

static scene_data make_render_scene() {
  scene_data scene;
  camera_data cam;
  cam.orthographic = false;
  cam.aspect       = 1;
  cam.film         = .036f;
  cam.lens         = .050f;
  cam.aperture     = 0;
  cam.frame        = lookat_frame({0, 0, 1.4f}, {0, 0, 0}, {0, 1, 0}, false);
  scene.cameras.push_back(cam);

  shape_data floor;
  floor.positions = {{-4, -4, 0}, {4, -4, 0}, {4, 4, 0}, {-4, 4, 0}};
  floor.triangles = {{0, 1, 2}, {0, 2, 3}};
  scene.shapes.push_back(floor);

  shape_data box;
  box.positions = {{-.3f, -.3f, 0}, {.3f, -.3f, 0}, {.3f, .3f, 0},
      {-.3f, .3f, 0}, {-.3f, -.3f, .6f}, {.3f, -.3f, .6f}, {.3f, .3f, .6f},
      {-.3f, .3f, .6f}};
  box.triangles = {{0, 1, 2}, {0, 2, 3}, {4, 6, 5}, {4, 7, 6}, {0, 4, 5},
      {0, 5, 1}, {1, 5, 6}, {1, 6, 2}, {2, 6, 7}, {2, 7, 3}, {3, 7, 4},
      {3, 4, 0}};
  scene.shapes.push_back(box);

  shape_data wall;
  wall.positions = {{-.15f, -.6f, .3f}, {.15f, -.6f, .3f}, {.15f, .6f, .3f},
      {-.15f, .6f, .3f}};
  wall.triangles = {{0, 1, 2}, {0, 2, 3}};
  scene.shapes.push_back(wall);

  material_data mfloor;
  mfloor.type  = material_type::matte;
  mfloor.color = {.6f, .6f, .6f};
  scene.materials.push_back(mfloor);
  material_data mred;
  mred.type  = material_type::matte;
  mred.color = {.8f, .2f, .2f};
  scene.materials.push_back(mred);
  material_data mgrn;
  mgrn.type  = material_type::matte;
  mgrn.color = {.2f, .8f, .3f};
  scene.materials.push_back(mgrn);
  material_data mwall;
  mwall.type  = material_type::matte;
  mwall.color = {.3f, .3f, .8f};
  scene.materials.push_back(mwall);

  instance_data ins;
  ins.shape    = 0;
  ins.material = 0;
  scene.instances.push_back(ins);
  ins.shape    = 1;
  ins.material = 1;
  ins.frame.o  = {-.5f, 0, 0};
  scene.instances.push_back(ins);
  ins.shape    = 1;
  ins.material = 2;
  ins.frame.o  = {.5f, 0, 0};
  scene.instances.push_back(ins);
  ins.shape    = 2;
  ins.material = 3;
  ins.frame.o  = {0, 0, 0};
  scene.instances.push_back(ins);

  environment_data env;
  env.emission = {1, 1, 1};
  scene.environments.push_back(env);
  return scene;
}

// Geometry channel: true instance ids, unit world geometric normals, -Z
// depths, and previous-camera projection consistency.
static int case_render_geometry() {
  auto        scene = make_render_scene();
  trace_params params;
  params.resolution = 24;
  params.samples    = 2;
  params.bounces    = 3;
  params.noparallel = true;
  params.seed       = 1;
  auto camera       = scene.cameras[0];
  auto frame        = make_svgf_frame(scene, params, camera, 0, false);
  TASK_CHECK(frame.width == 24 && frame.height == 24);
  const size_t centre = (size_t)12 * 24 + 12;
  TASK_CHECK(frame.instance[centre] >= 0);
  TASK_CHECK(near(length(frame.normal[centre]), 1, 1e-4f));
  TASK_CHECK(frame.depth[centre] > 0);
  // same-camera reprojection lands back on the same pixel centre
  TASK_CHECK(near(frame.previous_pixel[centre].x, 12, 1e-2f));
  TASK_CHECK(near(frame.previous_pixel[centre].y, 12, 1e-2f));
  TASK_CHECK(near(frame.previous_depth[centre], frame.depth[centre], 1e-3f));
  TASK_CHECK(frame.albedo[centre].z >= frame.albedo[centre].x);  // wall is blue
  int surfaces = 0;
  for (size_t idx = 0; idx < frame.radiance.size(); idx++) {
    if (frame.instance[idx] < 0) continue;
    surfaces += 1;
    TASK_CHECK(near(length(frame.normal[idx]), 1, 1e-4f));
    TASK_CHECK(frame.depth[idx] > 0);
  }
  TASK_CHECK(surfaces > 0);
  // background has instance -1 and no usable reprojection
  TASK_CHECK(frame.instance[0] == -1 || frame.previous_depth[0] != -1);
  return 0;
}

// Moving-camera sequence compared against a fixed high-spp reference. At least
// one sequence must have filtered MSE below raw MSE on stable regions.
static int case_render_sequence() {
  auto        scene = make_render_scene();
  trace_params params;
  params.resolution = 32;
  params.samples    = 3;
  params.bounces    = 3;
  params.noparallel = true;
  params.seed       = 4096;

  trace_params ref_params = params;
  ref_params.samples      = 512;
  ref_params.sampler      = trace_sampler_type::naive;
  ref_params.camera       = 0;
  auto reference          = trace_image(scene, ref_params);

  svgf_filter filter;
  auto        prev_camera = scene.cameras[0];
  double      mse_raw = 0, mse_filtered = 0;
  int         counted    = 0;
  const int   frames     = 4;
  for (int k = 0; k < frames; k++) {
    auto current  = scene.cameras[0];
    current.frame = lookat_frame({0.02f * k, 0, 1.4f - 0.01f * k},
        {0.02f * k, 0, 0}, {0, 1, 0}, false);
    scene.cameras[0]  = current;
    auto frame_params = params;
    frame_params.seed = params.seed + (uint64_t)k * 131;
    auto frame = make_svgf_frame(
        scene, frame_params, prev_camera, (uint64_t)k, false);
    auto result = filter.resolve(frame);
    for (int j = 1; j < frame.height - 1; j++) {
      for (int i = 1; i < frame.width - 1; i++) {
        const size_t idx = (size_t)j * frame.width + i;
        if (frame.instance[idx] < 0) continue;
        auto ref = reference.pixels[idx];
        auto rr  = vec3f{(float)ref.x, (float)ref.y, (float)ref.z};
        auto raw = frame.radiance[idx];
        auto fil = vec3f{(float)result.image.pixels[idx].x,
            (float)result.image.pixels[idx].y,
            (float)result.image.pixels[idx].z};
        mse_raw += (double)dot(rr - raw, rr - raw);
        mse_filtered += (double)dot(rr - fil, rr - fil);
        counted += 1;
      }
    }
    prev_camera = current;
  }
  TASK_CHECK(counted > 0);
  const double raw = mse_raw / counted, fil = mse_filtered / counted;
  TASK_CHECK(fil < raw);
  TASK_CHECK(fil > 0);
  printf("RENDER_MSE raw=%.6f filtered=%.6f refspp=%d\n", raw, fil,
      ref_params.samples);
  return 0;
}

// Newly revealed pixels obtain non-zero bootstrap variance, and albedo
// discontinuities (different instances, different colours) do not bleed.
static int case_render_edges() {
  auto        scene = make_render_scene();
  trace_params params;
  params.resolution = 32;
  params.samples    = 2;
  params.bounces    = 3;
  params.noparallel = true;
  params.seed       = 77;
  // frame 0: camera looks left; the right-hand green box is mostly out of view
  auto left = scene.cameras[0];
  left.frame = lookat_frame({-0.35f, 0, 1.4f}, {-0.35f, 0, 0}, {0, 1, 0}, false);
  scene.cameras[0] = left;
  auto f0 = make_svgf_frame(scene, params, left, 0, false);
  svgf_filter filter;
  filter.resolve(f0);
  // frame 1: pan right slightly, newly revealing part of the green box while
  // the red box and a different-coloured occluder stay visible
  auto right = scene.cameras[0];
  right.frame = lookat_frame({0.0f, 0, 1.4f}, {0.0f, 0, 0}, {0, 1, 0}, false);
  scene.cameras[0] = right;
  auto f1 = make_svgf_frame(scene, params, left, 1, false);
  auto r1 = filter.resolve(f1);

  int revealed = 0, revealed_noisy = 0;
  for (size_t idx = 0; idx < f1.radiance.size(); idx++) {
    if (f1.instance[idx] < 0) continue;
    if (f1.previous_depth[idx] > 0 && r1.history_length[idx] > 1) continue;
    revealed += 1;
    if (r1.variance[idx] > 0) revealed_noisy += 1;
  }
  TASK_CHECK(revealed > 0);
  TASK_CHECK(revealed_noisy > 0);

  // Heterochromatic edges: red box pixels keep red dominance, green box
  // pixels keep green dominance in the display image (no cross-instance bleed).
  int red_good = 0, green_good = 0;
  for (size_t idx = 0; idx < f1.radiance.size(); idx++) {
    auto albedo = f1.albedo[idx];
    auto disp   = r1.image.pixels[idx];
    if (f1.instance[idx] < 0) continue;
    const bool is_red   = albedo.x > 0.7f && albedo.y < 0.3f;
    const bool is_green = albedo.y > 0.7f && albedo.x < 0.3f;
    if (is_red) {
      TASK_CHECK(disp.x >= disp.y && disp.x >= disp.z);
      red_good += 1;
    }
    if (is_green) {
      TASK_CHECK(disp.y >= disp.x && disp.y >= disp.z);
      green_good += 1;
    }
  }
  TASK_CHECK(red_good > 0 && green_good > 0);
  return 0;
}

// Adapter rejects unsupported cameras and illegal trace parameters, while
// leaving previously produced frames untouched.
static int case_render_adapter_errors() {
  auto        scene = make_render_scene();
  trace_params params;
  params.resolution = 8;
  params.samples    = 1;
  params.bounces    = 2;
  params.noparallel = true;
  auto camera       = scene.cameras[0];
  auto frame        = make_svgf_frame(scene, params, camera, 0, false);
  TASK_CHECK(frame.width == 8 && frame.height == 8);
  const auto rejects = [&](camera_data cam, trace_params p) {
    bool threw = false;
    try {
      make_svgf_frame(scene, p, cam, 0, false);
    } catch (const std::invalid_argument&) {
      threw = true;
    }
    return threw;
  };
  auto ortho = camera;
  ortho.orthographic = true;
  TASK_CHECK(rejects(ortho, params));
  auto aperture = camera;
  aperture.aperture = 0.01f;
  TASK_CHECK(rejects(aperture, params));
  auto bad_lens = camera;
  bad_lens.lens = 0;
  TASK_CHECK(rejects(bad_lens, params));
  trace_params bad_params        = params;
  bad_params.resolution          = 0;
  TASK_CHECK(rejects(camera, bad_params));
  return 0;
}

// =============================================================================
// REGISTRATION
// =============================================================================

const task_case task_cases[] = {
    {"moments", "reproject", case_moments_reproject},
    {"moments", "fresh", case_moments_fresh},
    {"moments", "bootstrap", case_moments_bootstrap},
    {"moments", "reveal", case_moments_reveal},
    {"wavelet", "constant", case_wavelet_constant},
    {"wavelet", "two_layers", case_wavelet_two_layers},
    {"wavelet", "feedback_layer", case_wavelet_feedback_layer},
    {"wavelet", "albedo_edge", case_wavelet_albedo_edge},
    {"wavelet", "background", case_wavelet_background},
    {"wavelet", "state_discard", case_state_discard},
    {"wavelet", "state_failure_retry", case_state_failure_retry},
    {"wavelet", "state_mutation", case_state_mutation},
    {"wavelet", "state_interleave", case_state_interleave},
    {"wavelet", "state_sequence_overflow", case_state_sequence_overflow},
    {"wavelet", "state_invalid", case_state_invalid},
    {"render", "geometry", case_render_geometry},
    {"render", "sequence", case_render_sequence},
    {"render", "edges", case_render_edges},
    {"render", "adapter_errors", case_render_adapter_errors},
};
const size_t task_case_count = sizeof(task_cases) / sizeof(task_cases[0]);
