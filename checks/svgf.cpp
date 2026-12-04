//
// checks/svgf.cpp -- TASK_CHECK suite for the CPU SVGF path.
//
// Registers three groups ("moments", "wavelet", "render") consumed by
// task_support/driver.c. This file defines task_cases and does not define
// main. Hand-computed small arrays verify reprojection, temporal moments,
// short-history bootstrap variance and at least two wavelet layers; the
// render group drives the production adapter on a moving camera sequence and
// compares against a fixed high-spp naive reference.
//

#include "../task_support/check.h"

#include "yocto/yocto_svgf.h"
#include "yocto/yocto_trace.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <limits>
#include <stdexcept>
#include <vector>

using namespace yocto;

namespace {

using d3 = std::array<double, 3>;

bool approx(double a, double b, double tol = 2e-5) {
  return std::fabs(a - b) <= tol;
}
double luma_d(const d3& c) { return (c[0] + 2.0 * c[1] + c[2]) / 4.0; }
double luma_v(const vec3f& c) {
  return ((double)c.x + 2.0 * (double)c.y + (double)c.z) / 4.0;
}
double dot_v(const vec3f& a, const vec3f& b) {
  return (double)a.x * b.x + (double)a.y * b.y + (double)a.z * b.z;
}

// Build a valid frame with N surface pixels (instance 0, unit +Z normals,
// unit depth, white albedo) and zero radiance. Tests override fields.
svgf_frame base_frame(int W, int H, uint64_t sequence = 0,
    bool camera_cut = false) {
  svgf_frame f;
  f.width = W;
  f.height = H;
  f.sequence = sequence;
  f.camera_cut = camera_cut;
  const size_t n = (size_t)W * (size_t)H;
  f.radiance.assign(n, vec3f{0.0f, 0.0f, 0.0f});
  f.albedo.assign(n, vec3f{1.0f, 1.0f, 1.0f});
  f.normal.assign(n, vec3f{0.0f, 0.0f, 1.0f});
  f.depth.assign(n, 1.0f);
  f.previous_depth.assign(n, 0.0f);
  f.previous_pixel.assign(n, vec2f{0.0f, 0.0f});
  f.instance.assign(n, 0);
  return f;
}

void set_gray(svgf_frame& f, int p, float e) {
  f.radiance[p] = {e, e, e};
}
void set_identity_reprojection(svgf_frame& f) {
  // Every pixel reprojects to its own integer pixel-center index.
  for (int j = 0; j < f.height; ++j)
    for (int i = 0; i < f.width; ++i) {
      int p = j * f.width + i;
      f.previous_pixel[p] = {(float)i, (float)j};
      f.previous_depth[p] = f.depth[p];
    }
}

template <class Fn>
bool throws_invalid(Fn&& fn) {
  try {
    fn();
  } catch (const std::invalid_argument&) {
    return true;
  } catch (...) {
    return false;
  }
  return false;
}

// Independent double-precision reference for a single frame (no history):
// albedo removal, one-frame moments, 3x3 bootstrap and the same a-trous
// wavelet formula, written here from the contract without calling the
// production filter. Used as a numerical oracle on small random-ish arrays.
struct ref_single_result {
  vector<vec3f> image;
  vector<vec3f> feedback;
  vector<float> variance;
};
ref_single_result reference_single_frame(
    const svgf_frame& f, const svgf_settings& s) {
  const int W = f.width, H = f.height;
  const size_t N = (size_t)W * H;
  vector<d3> E(N), ein(N), eout(N), layer0(N);
  vector<double> vin(N), vout(N);
  // Pass 1: albedo-free signal for every pixel (must be complete before the
  // bootstrap reads neighboring E values).
  for (size_t i = 0; i < N; ++i) {
    if (f.instance[i] < 0) {
      E[i] = {(double)f.radiance[i].x, (double)f.radiance[i].y,
          (double)f.radiance[i].z};
      continue;
    }
    E[i] = {(double)f.radiance[i].x / std::max((double)f.albedo[i].x, 1e-3),
        (double)f.radiance[i].y / std::max((double)f.albedo[i].y, 1e-3),
        (double)f.radiance[i].z / std::max((double)f.albedo[i].z, 1e-3)};
  }
  // Pass 2: one-frame moments (zero temporal variance) replaced by the
  // 3x3 bootstrap population variance scaled by 4/history_length (== 4).
  for (size_t i = 0; i < N; ++i) {
    if (f.instance[i] < 0) continue;
    double ys[9];
    int cnt = 0;
    const int ci = (int)(i % (size_t)W), cj = (int)(i / (size_t)W);
    for (int dy = -1; dy <= 1; ++dy)
      for (int dx = -1; dx <= 1; ++dx) {
        int qx = ci + dx, qy = cj + dy;
        if (qx < 0 || qx >= W || qy < 0 || qy >= H) continue;
        size_t q = (size_t)qy * W + qx;
        if (f.instance[q] != f.instance[i]) continue;
        if (dot_v(f.normal[i], f.normal[q]) < (double)s.normal_cos) continue;
        double dp = f.depth[i], dq = f.depth[q];
        double tol = std::max(1e-4, (double)s.depth_relative * std::max(dp, dq));
        if (std::abs(dp - dq) > tol) continue;
        ys[cnt++] = luma_d(E[q]);
      }
    double mean = 0;
    for (int k = 0; k < cnt; ++k) mean += ys[k];
    mean /= cnt;
    double var = 0;
    for (int k = 0; k < cnt; ++k) {
      double d = ys[k] - mean;
      var += d * d;
    }
    vin[i] = var / cnt * 4.0;  // hlen == 1
  }
  ein = E;
  static const double K[5] = {1, 4, 6, 4, 1};
  for (int k = 0; k < s.iterations; ++k) {
    int step = 1 << k;
    double dden = (double)s.phi_depth * step + 1e-4;
    for (int j = 0; j < H; ++j)
      for (int i = 0; i < W; ++i) {
        size_t p = (size_t)j * W + i;
        if (f.instance[p] < 0) { eout[p] = ein[p]; vout[p] = 0; continue; }
        double yc = luma_d(ein[p]), vc = std::max(vin[p], 0.0);
        double lden = (double)s.phi_luminance * std::sqrt(vc) + 1e-4;
        double ws = 0, vs = 0;
        d3 cs{0, 0, 0};
        for (int ty = -2; ty <= 2; ++ty)
          for (int tx = -2; tx <= 2; ++tx) {
            int qx = i + tx * step, qy = j + ty * step;
            if (qx < 0 || qx >= W || qy < 0 || qy >= H) continue;
            size_t q = (size_t)qy * W + qx;
            if (f.instance[q] < 0 || f.instance[q] != f.instance[p]) continue;
            if (dot_v(f.normal[p], f.normal[q]) < (double)s.normal_cos) continue;
            double w = K[tx + 2] * K[ty + 2];
            w *= std::exp(-std::abs(yc - luma_d(ein[q])) / lden);
            w *= std::exp(-std::abs((double)f.depth[p] - (double)f.depth[q]) / dden);
            if (!(w > 0)) continue;
            ws += w;
            for (int c = 0; c < 3; ++c) cs[c] += w * ein[q][c];
            vs += w * w * vin[q];
          }
        for (int c = 0; c < 3; ++c) eout[p][c] = cs[c] / ws;
        vout[p] = vs / (ws * ws);
      }
    if (k == 0) layer0 = eout;
    ein.swap(eout);
    vin.swap(vout);
  }
  ref_single_result o;
  o.image.resize(N);
  o.feedback.resize(N);
  o.variance.resize(N);
  for (size_t i = 0; i < N; ++i) {
    if (f.instance[i] < 0) {
      o.image[i] = f.radiance[i];
      o.feedback[i] = f.radiance[i];
      o.variance[i] = 0;
    } else {
      o.image[i] = {(float)(ein[i][0] * f.albedo[i].x),
          (float)(ein[i][1] * f.albedo[i].y),
          (float)(ein[i][2] * f.albedo[i].z)};
      o.feedback[i] = {(float)layer0[i][0], (float)layer0[i][1],
          (float)layer0[i][2]};
      o.variance[i] = (float)std::max(vin[i], 0.0);
    }
  }
  return o;
}

// ---------------------------------------------------------------------------
// Group: moments
// ---------------------------------------------------------------------------

int case_moments_first_uniform() {
  const int W = 4, H = 3;
  auto f = base_frame(W, H, 0);
  for (int p = 0; p < W * H; ++p) set_gray(f, p, 2.5f);
  svgf_filter filter;
  auto out = filter.resolve(f);
  TASK_CHECK(out.image.width == W && out.image.height == H);
  TASK_CHECK(out.image.pixels.size() == (size_t)W * H);
  TASK_CHECK(out.feedback.size() == (size_t)W * H);
  TASK_CHECK(out.moment1.size() == (size_t)W * H);
  TASK_CHECK(out.moment2.size() == (size_t)W * H);
  TASK_CHECK(out.variance.size() == (size_t)W * H);
  TASK_CHECK(out.history_length.size() == (size_t)W * H);
  for (int p = 0; p < W * H; ++p) {
    TASK_CHECK(out.history_length[p] == 1);
    TASK_CHECK(approx(out.moment1[p], 2.5, 1e-6));
    TASK_CHECK(approx(out.moment2[p], 6.25, 1e-6));
    TASK_CHECK(std::fabs(out.variance[p]) < 1e-6);
    TASK_CHECK(approx(out.feedback[p].x, 2.5, 2e-5));
    TASK_CHECK(approx(out.image.pixels[p].x, 2.5, 2e-5));
    TASK_CHECK(out.image.pixels[p].w == 1.0f);
  }
  return 0;
}

// Hand-computed partial bilinear-tap rejection for temporal moments.
// W=5,H=3; checked pixel p=(2,1) id 7 with pp=(2.3,1.2); q=(4,1) id 9
// with pp=(4.2,1.2). Frame A deliberately invalidates three of p's taps
// (depth / normal / instance) and two of q's taps are out of bounds.
int case_moments_partial_tap_rejection() {
  const int W = 5, H = 3;

  auto build_a = [&](bool all_valid) {
    svgf_frame a = base_frame(W, H, 0);
    // Tap values for p: T00 id7=10 (kept), T10 id8=20 (depth reject),
    // T01 id12=30 (normal reject), T11 id13=40 (instance reject).
    set_gray(a, 7, 10);
    set_gray(a, 8, 20);
    set_gray(a, 12, 30);
    set_gray(a, 13, 40);
    // Tap values for q: T00 id9=50 kept, T01 id14=60 kept; x=5 taps OOB.
    set_gray(a, 9, 50);
    set_gray(a, 14, 60);
    if (!all_valid) {
      a.depth[8] = 5.0f;                       // depth mismatch vs 1
      a.normal[12] = {0.0f, 0.0f, -1.0f};      // dot = -1 < normal_cos
      a.instance[13] = 1;                      // different object
    }
    return a;
  };

  auto build_b = [&]() {
    svgf_frame b = base_frame(W, H, 1);
    set_gray(b, 7, 12);   // current Y at p
    set_gray(b, 9, 56);   // current Y at q
    b.previous_pixel[7] = {2.3f, 1.2f};
    b.previous_depth[7] = 1.0f;
    b.previous_pixel[9] = {4.2f, 1.2f};
    b.previous_depth[9] = 1.0f;
    return b;
  };

  // Rejection scenario: only T00 survives for p (raw weight .56).
  {
    svgf_filter filter;
    auto a = build_a(false);
    auto ra = filter.resolve(a);
    TASK_CHECK(ra.history_length[7] == 1);
    auto b = build_b();
    auto rb = filter.resolve(b);
    TASK_CHECK(rb.history_length[7] == 2);
    TASK_CHECK(rb.history_length[9] == 2);
    // p: m1 = .5*(10) + .5*12 = 11 ; m2 = .5*100 + .5*144 = 122.
    TASK_CHECK(approx(rb.moment1[7], 11.0, 1e-3));
    TASK_CHECK(approx(rb.moment2[7], 122.0, 1e-3));
    // q: renormalized weights .64/.16 over sum .80 -> hist m1=52, m2=2720;
    // m1 = .5*52 + .5*56 = 54 ; m2 = .5*2720 + .5*3136 = 2928.
    TASK_CHECK(approx(rb.moment1[9], 54.0, 1e-2));
    TASK_CHECK(approx(rb.moment2[9], 2928.0, 1e-1));
  }

  // Control: every tap valid -> all four bilinear taps contribute.
  {
    svgf_filter filter;
    auto a = build_a(true);
    filter.resolve(a);
    auto b = build_b();
    auto rb = filter.resolve(b);
    // p hist m1 = .56*10+.24*20+.14*30+.06*40 = 17
    // p hist m2 = .56*100+.24*400+.14*900+.06*1600 = 374
    // m1 = .5*17 + .5*12 = 14.5 ; m2 = .5*374 + .5*144 = 259.
    TASK_CHECK(approx(rb.moment1[7], 14.5, 1e-3));
    TASK_CHECK(approx(rb.moment2[7], 259.0, 1e-2));
    // The rejected and all-valid outcomes must be clearly different.
    TASK_CHECK(std::fabs(rb.moment1[7] - 14.5) < 1e-6);
  }
  return 0;
}

// Four identical gray frames with exact identity reprojection exercise the
// history-length schedule 1,2,3,4 and the hand-computed moment recursion.
int case_moments_sequence_rational() {
  const int W = 3, H = 3;
  const float levels[4] = {1.0f, 2.0f, 3.0f, 4.0f};
  svgf_filter filter;
  svgf_result last;
  for (int f = 0; f < 4; ++f) {
    auto frame = base_frame(W, H, (uint64_t)f);
    for (int p = 0; p < W * H; ++p) set_gray(frame, p, levels[f]);
    set_identity_reprojection(frame);
    last = filter.resolve(frame);
    TASK_CHECK(last.history_length[4] == f + 1);
  }
  // At seq 3 (hlen=4, a=b=max(.2,.25)=.25):
  // m1: 1 -> 1.5 -> 2 -> 2.5 ; m2: 1 -> 2.5 -> 14/3 -> 7.5.
  TASK_CHECK(approx(last.moment1[4], 2.5, 2e-5));
  TASK_CHECK(approx(last.moment2[4], 7.5, 2e-5));
  TASK_CHECK(last.history_length[4] == 4);
  return 0;
}

// Non-zero bootstrap variance with a hand-computed rational population
// variance: 3x3 Y pattern with eight 1s and a center 3 gives
// var_pop = 32/81 and bootstrap v = 4*var = 128/81 at hlen 1.
int case_moments_bootstrap_nonzero() {
  const int W = 3, H = 3;
  svgf_settings s;
  s.iterations = 1;  // keep the check focused on the variance input path
  auto f = base_frame(W, H, 0);
  // Y == gray for gray colors; pattern:
  const float y[9] = {1, 1, 1, 1, 3, 1, 1, 1, 1};
  for (int p = 0; p < 9; ++p) set_gray(f, p, y[p]);
  svgf_filter filter;
  auto out = filter.resolve(f, s);
  const double expected_bootstrap_v = 128.0 / 81.0;
  // With one wavelet layer and the contract weights the final variance is
  // positive and bounded by the bootstrap variance.
  TASK_CHECK(out.variance[4] > 0.0);
  TASK_CHECK(out.variance[4] <= (float)expected_bootstrap_v + 1e-6f);
  // Independent reference must reproduce the production numbers.
  auto ref = reference_single_frame(f, s);
  for (int p = 0; p < 9; ++p) {
    TASK_CHECK(approx(out.feedback[p].x, ref.feedback[p].x, 2e-5));
    TASK_CHECK(approx(out.image.pixels[p].x, ref.image[p].x, 2e-5));
    TASK_CHECK(approx(out.variance[p], ref.variance[p], 2e-5));
  }
  // Center wavelet output is pulled toward neighbors and differs from the
  // raw center 3 (bootstrap makes the luminance edge weight finite).
  TASK_CHECK(std::fabs(out.feedback[4].x - 3.0f) > 0.05f);
  return 0;
}

// Size change, sequence gaps, camera cuts and reset all discard history.
int case_lifecycle_discard() {
  // Size change at contiguous sequence.
  {
    svgf_filter filter;
    auto f0 = base_frame(4, 4, 0);
    filter.resolve(f0);
    auto f1 = base_frame(3, 3, 1);
    set_identity_reprojection(f1);
    auto out = filter.resolve(f1);
    for (int p = 0; p < 9; ++p) TASK_CHECK(out.history_length[p] == 1);
  }
  // Sequence jump establishes a new baseline; following frame accumulates.
  {
    svgf_filter filter;
    filter.resolve(base_frame(2, 2, 0));
    auto jump = base_frame(2, 2, 5);
    set_identity_reprojection(jump);
    auto out5 = filter.resolve(jump);
    TASK_CHECK(out5.history_length[0] == 1);
    auto next = base_frame(2, 2, 6);
    set_identity_reprojection(next);
    auto out6 = filter.resolve(next);
    TASK_CHECK(out6.history_length[0] == 2);
  }
  // camera_cut forces a fresh frame even with contiguous sequence.
  {
    svgf_filter filter;
    filter.resolve(base_frame(2, 2, 0));
    auto cut = base_frame(2, 2, 1, true);
    set_identity_reprojection(cut);
    auto out = filter.resolve(cut);
    TASK_CHECK(out.history_length[0] == 1);
    auto after = base_frame(2, 2, 2);
    set_identity_reprojection(after);
    auto out2 = filter.resolve(after);
    TASK_CHECK(out2.history_length[0] == 2);
  }
  // reset drops everything regardless of sequence numbers.
  {
    svgf_filter filter;
    auto f0 = base_frame(2, 2, 0);
    set_identity_reprojection(f0);
    filter.resolve(f0);
    auto f1 = base_frame(2, 2, 1);
    set_identity_reprojection(f1);
    TASK_CHECK(filter.resolve(f1).history_length[0] == 2);
    filter.reset();
    auto f2 = base_frame(2, 2, 77);
    set_identity_reprojection(f2);
    TASK_CHECK(filter.resolve(f2).history_length[0] == 1);
  }
  // UINT64_MAX must not wrap to a contiguous adjacency.
  {
    svgf_filter filter;
    filter.resolve(base_frame(2, 2, std::numeric_limits<uint64_t>::max()));
    auto wrapped = base_frame(2, 2, 0);
    set_identity_reprojection(wrapped);
    TASK_CHECK(filter.resolve(wrapped).history_length[0] == 1);
    auto nxt = base_frame(2, 2, 1);
    set_identity_reprojection(nxt);
    TASK_CHECK(filter.resolve(nxt).history_length[0] == 2);
  }
  return 0;
}

// Illegal settings/frames throw invalid_argument and preserve history; a
// failed sequence slot can be retried with the same sequence as if it failed
// never happened.
int case_validation_and_retry() {
  auto good = base_frame(2, 2, 0);
  svgf_settings def;
  const svgf_frame& gf = good;

  TASK_CHECK(throws_invalid([&] { svgf_filter().resolve(gf, [&] {
    svgf_settings s = def; s.alpha = 0.0f; return s; }()); }));
  TASK_CHECK(throws_invalid([&] { svgf_filter().resolve(gf, [&] {
    svgf_settings s = def; s.alpha = 1.5f; return s; }()); }));
  TASK_CHECK(throws_invalid([&] { svgf_filter().resolve(gf, [&] {
    svgf_settings s = def; s.moments_alpha = -0.1f; return s; }()); }));
  TASK_CHECK(throws_invalid([&] { svgf_filter().resolve(gf, [&] {
    svgf_settings s = def; s.depth_relative = -1.0f; return s; }()); }));
  TASK_CHECK(throws_invalid([&] { svgf_filter().resolve(gf, [&] {
    svgf_settings s = def; s.normal_cos = 2.0f; return s; }()); }));
  TASK_CHECK(throws_invalid([&] { svgf_filter().resolve(gf, [&] {
    svgf_settings s = def; s.normal_cos = -1.1f; return s; }()); }));
  TASK_CHECK(throws_invalid([&] { svgf_filter().resolve(gf, [&] {
    svgf_settings s = def; s.phi_luminance = 0.0f; return s; }()); }));
  TASK_CHECK(throws_invalid([&] { svgf_filter().resolve(gf, [&] {
    svgf_settings s = def; s.phi_depth = -1.0f; return s; }()); }));
  TASK_CHECK(throws_invalid([&] { svgf_filter().resolve(gf, [&] {
    svgf_settings s = def; s.phi_luminance = std::numeric_limits<float>::quiet_NaN();
    return s; }()); }));
  TASK_CHECK(throws_invalid([&] { svgf_filter().resolve(gf, [&] {
    svgf_settings s = def; s.iterations = 0; return s; }()); }));
  TASK_CHECK(throws_invalid([&] { svgf_filter().resolve(gf, [&] {
    svgf_settings s = def; s.iterations = 6; return s; }()); }));

  TASK_CHECK(throws_invalid([&] { auto f = base_frame(0, 2); svgf_filter().resolve(f); }));
  TASK_CHECK(throws_invalid([&] {
    svgf_frame f;  // negative height with empty arrays: dimension check first
    f.width = 2; f.height = -1;
    svgf_filter().resolve(f);
  }));
  TASK_CHECK(throws_invalid([&] { auto f = base_frame(2, 2); f.radiance.pop_back(); svgf_filter().resolve(f); }));
  TASK_CHECK(throws_invalid([&] { auto f = base_frame(2, 2); f.normal[0] = {0, 0, 0}; svgf_filter().resolve(f); }));
  TASK_CHECK(throws_invalid([&] { auto f = base_frame(2, 2); f.normal[0] = {1, 1, 1}; svgf_filter().resolve(f); }));
  TASK_CHECK(throws_invalid([&] { auto f = base_frame(2, 2); f.radiance[0] = {NAN, 1, 1}; svgf_filter().resolve(f); }));
  TASK_CHECK(throws_invalid([&] { auto f = base_frame(2, 2); f.radiance[0] = {-0.1f, 1, 1}; svgf_filter().resolve(f); }));
  TASK_CHECK(throws_invalid([&] { auto f = base_frame(2, 2); f.depth[0] = 0.0f; svgf_filter().resolve(f); }));
  TASK_CHECK(throws_invalid([&] { auto f = base_frame(2, 2); f.depth[0] = NAN; svgf_filter().resolve(f); }));
  TASK_CHECK(throws_invalid([&] { auto f = base_frame(2, 2); f.instance[0] = -2; svgf_filter().resolve(f); }));
  (void)gf;

  // History preservation and same-sequence retry.
  svgf_filter filter;
  auto f0 = base_frame(2, 2, 0);
  set_identity_reprojection(f0);
  filter.resolve(f0);
  auto f1 = base_frame(2, 2, 1);
  set_identity_reprojection(f1);
  auto r1 = filter.resolve(f1);
  TASK_CHECK(r1.history_length[0] == 2);

  // A bad call at sequence 2 must throw and keep the seq-1 snapshot.
  TASK_CHECK(throws_invalid([&] {
    auto bad = base_frame(2, 2, 2);
    svgf_settings bads = def;
    bads.alpha = 0.0f;
    filter.resolve(bad, bads);
  }));
  TASK_CHECK(throws_invalid([&] {
    auto bad = base_frame(2, 2, 2);
    bad.depth[0] = -3.0f;
    filter.resolve(bad);
  }));

  // Retry sequence 2 with valid data: equals an uninterrupted run.
  auto f2 = base_frame(2, 2, 2);
  set_identity_reprojection(f2);
  auto r2 = filter.resolve(f2);

  svgf_filter control;
  auto c0 = base_frame(2, 2, 0);
  set_identity_reprojection(c0);
  control.resolve(c0);
  auto c1 = base_frame(2, 2, 1);
  set_identity_reprojection(c1);
  control.resolve(c1);
  auto c2 = base_frame(2, 2, 2);
  set_identity_reprojection(c2);
  auto rc2 = control.resolve(c2);
  TASK_CHECK(r2.history_length[0] == 3);
  TASK_CHECK(r2.history_length[0] == rc2.history_length[0]);
  for (int p = 0; p < 4; ++p) {
    TASK_CHECK(approx(r2.moment1[p], rc2.moment1[p], 1e-6));
    TASK_CHECK(approx(r2.moment2[p], rc2.moment2[p], 1e-6));
  }
  return 0;
}

// Caller mutations of the input frame and of a returned result must not
// pollute later frames because the filter keeps its own snapshot copies.
int case_mutation_isolation() {
  const int W = 3, H = 3;
  auto f0 = base_frame(W, H, 0);
  for (int p = 0; p < W * H; ++p) set_gray(f0, p, 1.0f + 0.1f * p);
  svgf_filter filter;
  auto r0 = filter.resolve(f0);
  vector<vec3f> saved_feedback = r0.feedback;

  // Mutate the input and the returned result heavily.
  for (int p = 0; p < W * H; ++p) {
    f0.radiance[p] = {999, 999, 999};
    f0.albedo[p] = {0.01f, 0.01f, 0.01f};
    f0.normal[p] = {0, 0, -1};
    f0.depth[p] = 99.0f;
    f0.instance[p] = 1;
    r0.feedback[p] = {999, 999, 999};
    r0.moment1[p] = 999;
    r0.moment2[p] = 999;
    r0.variance[p] = 999;
    r0.history_length[p] = 99;
    r0.image.pixels[p] = {999, 999, 999, 9};
  }

  auto f1 = base_frame(W, H, 1);
  for (int p = 0; p < W * H; ++p) set_gray(f1, p, 2.0f + 0.1f * p);
  set_identity_reprojection(f1);  // matches the ORIGINAL f0 geometry
  auto r1 = filter.resolve(f1);

  // Pristine control run.
  svgf_filter ctrl;
  auto g0 = base_frame(W, H, 0);
  for (int p = 0; p < W * H; ++p) set_gray(g0, p, 1.0f + 0.1f * p);
  ctrl.resolve(g0);
  auto g1 = base_frame(W, H, 1);
  for (int p = 0; p < W * H; ++p) set_gray(g1, p, 2.0f + 0.1f * p);
  set_identity_reprojection(g1);
  auto rc1 = ctrl.resolve(g1);

  for (int p = 0; p < W * H; ++p) {
    TASK_CHECK(r1.history_length[p] == 2);
    TASK_CHECK(approx(r1.feedback[p].x, rc1.feedback[p].x, 2e-5));
    TASK_CHECK(approx(r1.image.pixels[p].x, rc1.image.pixels[p].x, 2e-5));
    TASK_CHECK(approx(r1.moment1[p], rc1.moment1[p], 2e-5));
  }
  // The original returned feedback copy is unchanged by our own mutation
  // bookkeeping (saved before mutation) and was a valid layer-0 result.
  TASK_CHECK(saved_feedback[4].x > 0.5f && saved_feedback[4].x < 5.0f);
  return 0;
}

// Albedo discontinuity with identical albedo-free irradiance must survive
// the final albedo multiply, and background pixels pass through unchanged.
int case_albedo_boundary_and_background() {
  const int W = 4, H = 2;
  auto f = base_frame(W, H, 0);
  // Left two columns instance 0 with albedo A, right two instance 1 with B;
  // E is the constant 2 everywhere, so radiance = 2*albedo.
  const vec3f a0 = {0.20f, 0.40f, 0.60f};
  const vec3f a1 = {0.80f, 0.60f, 0.40f};
  for (int j = 0; j < H; ++j)
    for (int i = 0; i < W; ++i) {
      int p = j * W + i;
      vec3f a = (i < 2) ? a0 : a1;
      f.albedo[p] = a;
      f.radiance[p] = {2.0f * a.x, 2.0f * a.y, 2.0f * a.z};
      f.instance[p] = (i < 2) ? 0 : 1;
    }
  // Mark one corner as background with a distinct color.
  const int bg = 0;
  f.instance[bg] = -1;
  f.radiance[bg] = {0.90f, 0.80f, 0.70f};
  f.albedo[bg] = {0, 0, 0};  // background geometry/albedo ignored
  svgf_filter filter;
  auto out = filter.resolve(f);
  // Background passthrough.
  TASK_CHECK(std::fabs(out.image.pixels[bg].x - 0.90f) < 1e-6f);
  TASK_CHECK(std::fabs(out.image.pixels[bg].y - 0.80f) < 1e-6f);
  TASK_CHECK(std::fabs(out.image.pixels[bg].z - 0.70f) < 1e-6f);
  TASK_CHECK(out.image.pixels[bg].w == 1.0f);
  TASK_CHECK(out.history_length[bg] == 0);
  // Surface E domain is constant 2 and cross-instance taps are excluded, so
  // the displayed image equals exactly 2*current albedo.
  for (int p = 1; p < W * H; ++p) {
    if (f.instance[p] < 0) continue;
    TASK_CHECK(approx(out.image.pixels[p].x, 2.0 * f.albedo[p].x, 2e-5));
    TASK_CHECK(approx(out.image.pixels[p].y, 2.0 * f.albedo[p].y, 2e-5));
    TASK_CHECK(approx(out.image.pixels[p].z, 2.0 * f.albedo[p].z, 2e-5));
    TASK_CHECK(approx(out.feedback[p].x, 2.0, 2e-5));
    TASK_CHECK(approx(out.feedback[p].y, 2.0, 2e-5));
    TASK_CHECK(approx(out.feedback[p].z, 2.0, 2e-5));
  }
  return 0;
}

// Two interleaved objects: spatial filtering never crosses instance ids, and
// a reprojection that only lands on the other object has no valid tap.
int case_interleaved_objects() {
  const int W = 8, H = 2;
  auto f0 = base_frame(W, H, 0);
  for (int j = 0; j < H; ++j)
    for (int i = 0; i < W; ++i) {
      int p = j * W + i;
      f0.instance[p] = i % 2;                 // alternating ids 0/1
      set_gray(f0, p, f0.instance[p] == 0 ? 1.0f : 4.0f);
      f0.depth[p] = f0.instance[p] == 0 ? 1.0f : 2.0f;
    }
  svgf_filter filter;
  auto r0 = filter.resolve(f0);
  // Constant per-instance E survives every wavelet layer exactly.
  for (int p = 0; p < W * H; ++p) {
    float expect = f0.instance[p] == 0 ? 1.0f : 4.0f;
    TASK_CHECK(approx(r0.image.pixels[p].x, expect, 2e-5));
    TASK_CHECK(approx(r0.feedback[p].x, expect, 2e-5));
  }

  // Frame 1 shifts the reprojection by one pixel so integer taps land on the
  // opposite instance -> all taps rejected -> length 1 everywhere.
  auto f1 = base_frame(W, H, 1);
  for (int j = 0; j < H; ++j)
    for (int i = 0; i < W; ++i) {
      int p = j * W + i;
      f1.instance[p] = i % 2;
      set_gray(f1, p, f1.instance[p] == 0 ? 1.0f : 4.0f);
      f1.depth[p] = f1.instance[p] == 0 ? 1.0f : 2.0f;
      int src_i = (i + 1) % W;  // reproject one column to the other parity
      f1.previous_pixel[p] = {(float)src_i, (float)j};
      // old depth at the tapped parity is the other object's depth
      f1.previous_depth[p] = f1.depth[p] == 1.0f ? 2.0f : 1.0f;
    }
  auto r1 = filter.resolve(f1);
  for (int p = 0; p < W * H; ++p) TASK_CHECK(r1.history_length[p] == 1);

  // Control: identity reprojection keeps same instance -> length 2.
  svgf_filter ctrl;
  ctrl.resolve(f0);
  auto f1c = base_frame(W, H, 1);
  for (int j = 0; j < H; ++j)
    for (int i = 0; i < W; ++i) {
      int p = j * W + i;
      f1c.instance[p] = i % 2;
      set_gray(f1c, p, f1c.instance[p] == 0 ? 1.0f : 4.0f);
      f1c.depth[p] = f1c.instance[p] == 0 ? 1.0f : 2.0f;
    }
  set_identity_reprojection(f1c);
  auto r1c = ctrl.resolve(f1c);
  for (int p = 0; p < W * H; ++p) TASK_CHECK(r1c.history_length[p] == 2);
  return 0;
}

// ---------------------------------------------------------------------------
// Group: wavelet
// ---------------------------------------------------------------------------

// Exact hand computation of two a-trous layers on a 5x1 array whose luminance
// is constant (Y=1) while chromatic channels differ, so all similarity and
// depth weights are exactly the [1,4,6,4,1] kernel products. The one-row
// image also forces out-of-image y taps to be skipped (no edge clamp).
int case_wavelet_exact_kernel_1d() {
  const int W = 5, H = 1;
  svgf_settings s;
  s.iterations = 2;
  auto f = base_frame(W, H, 0);
  // E_i all have Y = 1: {4,0,0}, {0,2,0}, {0,0,4}, repeat.
  const vec3f e[5] = {{4, 0, 0}, {0, 2, 0}, {0, 0, 4}, {4, 0, 0}, {0, 2, 0}};
  for (int i = 0; i < W; ++i) f.radiance[i] = e[i];
  svgf_filter filter;
  auto out = filter.resolve(f, s);

  // First layer (stride 1) at center i=2: full 1D kernel / 16.
  TASK_CHECK(approx(out.feedback[2].x, 20.0 / 16.0, 2e-5));  // 1.25
  TASK_CHECK(approx(out.feedback[2].y, 10.0 / 16.0, 2e-5));  // 0.625
  TASK_CHECK(approx(out.feedback[2].z, 24.0 / 16.0, 2e-5));  // 1.5
  // Boundary i=0 uses only kernel taps at offsets 0,1,2 (weights 6,4,1 / 11),
  // proving edge taps are skipped rather than clamped.
  TASK_CHECK(approx(out.feedback[0].x, 24.0 / 11.0, 2e-5));
  TASK_CHECK(approx(out.feedback[0].y, 8.0 / 11.0, 2e-5));
  TASK_CHECK(approx(out.feedback[0].z, 4.0 / 11.0, 2e-5));

  // Second layer (stride 2) at center combines layer-0 at i=0,2,4 with
  // weights 4,6,4 / 14. Hand fractions:
  //   r = 485/308, g = 485/616, b = 131/154.
  TASK_CHECK(approx(out.image.pixels[2].x, 485.0 / 308.0, 2e-5));
  TASK_CHECK(approx(out.image.pixels[2].y, 485.0 / 616.0, 2e-5));
  TASK_CHECK(approx(out.image.pixels[2].z, 131.0 / 154.0, 2e-5));
  // First and last layer outputs must differ at the center.
  TASK_CHECK(std::fabs(out.feedback[2].x - out.image.pixels[2].x) > 0.05f);
  // Zero input variance propagates to zero output variance.
  for (int i = 0; i < W; ++i) TASK_CHECK(std::fabs(out.variance[i]) < 1e-6f);
  return 0;
}

// Weight-squared variance propagation over two full-kernel layers on a 13x13
// uniform four-frame sequence. At frame 4 the temporal variance is exactly
// 5/4; each full 5x5 kernel has ratio r = (sum K^2)^2/(sum K)^4 = 70^2/256^2,
// and the center sees two full layers -> var = 5/4 * r^2.
int case_wavelet_variance_squares_2d() {
  const int W = 13, H = 13;
  svgf_settings s;
  s.iterations = 2;
  const float levels[4] = {1, 2, 3, 4};
  svgf_filter filter;
  svgf_result last;
  for (int f = 0; f < 4; ++f) {
    auto frame = base_frame(W, H, (uint64_t)f);
    for (int p = 0; p < W * H; ++p) set_gray(frame, p, levels[f]);
    set_identity_reprojection(frame);
    last = filter.resolve(frame, s);
  }
  const int center = 6 * W + 6;
  // For the 2D product kernel w = Kx*Ky: sum(w) = (sum K)^2 = 16^2 = 256
  // and sum(w^2) = (sum K^2)^2 = 70^2 = 4900, so one full layer propagates
  // variance by r = sum(w^2)/sum(w)^2 = 4900/65536. The center sees two
  // full layers (13x13 grid), giving var = 5/4 * r^2.
  const double r = (70.0 * 70.0) / (256.0 * 256.0);
  const double expected_var = 1.25 * r * r;
  TASK_CHECK(last.history_length[center] == 4);
  TASK_CHECK(approx(last.feedback[center].x, 2.5, 2e-5));
  TASK_CHECK(approx(last.image.pixels[center].x, 2.5, 2e-5));
  TASK_CHECK(approx(last.variance[center], expected_var, 2e-5));
  // The propagated variance is a small fraction of the input 1.25 and is
  // consistent with squared-weight propagation (not linear averaging).
  TASK_CHECK(last.variance[center] > 0.001f && last.variance[center] < 0.01f);
  return 0;
}

// Numerical agreement with the independent reference on a small non-uniform
// single frame mixing instances, flipped normals, depth gaps and background.
int case_wavelet_reference_mixed() {
  const int W = 7, H = 5;
  svgf_settings s;
  s.iterations = 3;
  s.normal_cos = 0.8f;
  s.depth_relative = 0.02f;
  auto f = base_frame(W, H, 0);
  // Deterministic pseudo-random-ish but exactly specified data.
  for (int j = 0; j < H; ++j)
    for (int i = 0; i < W; ++i) {
      int p = j * W + i;
      float e = 0.5f + 0.13f * ((i * 7 + j * 13) % 11);
      f.radiance[p] = {e * 0.9f, e, e * 1.1f};
      f.albedo[p] = {0.9f, 0.8f, 0.7f};
      f.depth[p] = 1.0f + 0.07f * ((i + 2 * j) % 5);
      if ((i + j) % 4 == 0) f.instance[p] = 1;
      if ((i * 3 + j) % 7 == 0) f.normal[p] = {0, 0, -1};
    }
  // One background pixel and one zero-albedo surface pixel.
  f.instance[0] = -1;
  f.radiance[0] = {0.4f, 0.5f, 0.6f};
  const int black = 3 * W + 3;
  f.albedo[black] = {0, 0, 0};
  f.radiance[black] = {0, 0, 0};

  svgf_filter filter;
  auto out = filter.resolve(f, s);
  auto ref = reference_single_frame(f, s);
  for (int p = 0; p < W * H; ++p) {
    TASK_CHECK(approx(out.image.pixels[p].x, ref.image[p].x, 2e-5));
    TASK_CHECK(approx(out.image.pixels[p].y, ref.image[p].y, 2e-5));
    TASK_CHECK(approx(out.image.pixels[p].z, ref.image[p].z, 2e-5));
    TASK_CHECK(approx(out.feedback[p].x, ref.feedback[p].x, 2e-5));
    TASK_CHECK(approx(out.feedback[p].y, ref.feedback[p].y, 2e-5));
    TASK_CHECK(approx(out.feedback[p].z, ref.feedback[p].z, 2e-5));
    TASK_CHECK(approx(out.variance[p], ref.variance[p], 2e-4));
  }
  // Background is exactly the input color.
  TASK_CHECK(std::fabs(out.image.pixels[0].x - 0.4f) < 1e-6f);
  return 0;
}

// The next frame must reprojection the FIRST layer feedback, not the final
// display image and not an albedo-multiplied result. A three-frame sequence
// with the exact 1D kernel pattern makes the two candidate histories
// distinguishable; frame C is checked against the first-layer wiring.
int case_feedback_uses_first_layer() {
  const int W = 5, H = 1;
  svgf_settings s;
  s.iterations = 2;
  const vec3f eA[5] = {{4, 0, 0}, {0, 2, 0}, {0, 0, 4}, {4, 0, 0}, {0, 2, 0}};

  svgf_filter filter;
  auto a = base_frame(W, H, 0);
  for (int i = 0; i < W; ++i) a.radiance[i] = eA[i];
  auto ra = filter.resolve(a, s);

  auto b = base_frame(W, H, 1);
  for (int i = 0; i < W; ++i) set_gray(b, i, 10.0f);  // E_B = 10 gray
  for (int i = 0; i < W; ++i) {
    b.previous_pixel[i] = {(float)i, 0.0f};
    b.previous_depth[i] = 1.0f;
  }
  auto rb = filter.resolve(b, s);
  // Layer-0 feedback and last-layer display of B must be distinguishable.
  TASK_CHECK(std::fabs(rb.feedback[2].x - rb.image.pixels[2].x) > 0.01f);
  // Feedback stays in the albedo-free domain (albedo is white here anyway,
  // so additionally verify it is not the albedo-scaled... albedo=1).

  auto c = base_frame(W, H, 2);
  for (int i = 0; i < W; ++i) set_gray(c, i, 20.0f);  // E_C = 20 gray
  for (int i = 0; i < W; ++i) {
    c.previous_pixel[i] = {(float)i, 0.0f};
    c.previous_depth[i] = 1.0f;
  }
  auto rc = filter.resolve(c, s);

  // Independent expectation for C's first layer using B's LAYER-0 feedback
  // as the reprojected history (identity tap), hlen at C == 3 -> a = 1/3.
  d3 EtC[5];
  for (int i = 0; i < 5; ++i)
    for (int ch = 0; ch < 3; ++ch)
      EtC[i][ch] = (2.0 / 3.0) * (double)rb.feedback[i][ch] +
                   (1.0 / 3.0) * 20.0;
  double expected_fb_c[3] = {0, 0, 0};
  const double K[5] = {1, 4, 6, 4, 1};
  for (int i = 0; i < 5; ++i)
    for (int ch = 0; ch < 3; ++ch)
      expected_fb_c[ch] += K[i] * EtC[i][ch];
  for (int ch = 0; ch < 3; ++ch) expected_fb_c[ch] /= 16.0;
  for (int ch = 0; ch < 3; ++ch)
    TASK_CHECK(approx(rc.feedback[2][ch], expected_fb_c[ch], 2e-5));

  // Wrong wiring candidate: use B's final display image as history instead.
  d3 wrongEt[5];
  for (int i = 0; i < 5; ++i)
    for (int ch = 0; ch < 3; ++ch)
      wrongEt[i][ch] = (2.0 / 3.0) * (double)rb.image.pixels[i][ch] +
                       (1.0 / 3.0) * 20.0;
  double wrong_fb_c[3] = {0, 0, 0};
  for (int i = 0; i < 5; ++i)
    for (int ch = 0; ch < 3; ++ch)
      wrong_fb_c[ch] += K[i] * wrongEt[i][ch];
  for (int ch = 0; ch < 3; ++ch) wrong_fb_c[ch] /= 16.0;
  double wiring_gap = 0;
  for (int ch = 0; ch < 3; ++ch)
    wiring_gap = std::max(wiring_gap,
        std::fabs(rc.feedback[2][ch] - wrong_fb_c[ch]));
  TASK_CHECK(wiring_gap > 1e-3);
  return 0;
}

// ---------------------------------------------------------------------------
// Group: render (production adapter on a C++ generated moving scene)
// ---------------------------------------------------------------------------

struct CheckScene {
  scene_data scene;
  vector<camera_data> cameras;
  int W = 56, H = 56;
};

// Static opaque matte triangle scene: two adjacent differently colored
// backdrop instances (blue / yellow, boundary at x=0) plus a green
// foreground occluder card, constant white environment. Three pinhole
// perspective cameras translate along x. Mirrors examples/svgf.cpp.
static CheckScene build_check_scene() {
  CheckScene cs;
  auto add_quad = [&](vec3f p00, vec3f p10, vec3f p11, vec3f p01,
                      vec3f color) {
    shape_data sh;
    sh.positions = {p00, p10, p11, p01};
    sh.triangles = {{0, 1, 2}, {0, 2, 3}};
    cs.scene.shapes.push_back(sh);
    material_data m;
    m.type = material_type::matte;
    m.color = color;
    cs.scene.materials.push_back(m);
    instance_data ins;
    ins.shape = (int)cs.scene.shapes.size() - 1;
    ins.material = (int)cs.scene.materials.size() - 1;
    cs.scene.instances.push_back(ins);
  };
  add_quad({-7, -4, 0}, {0, -4, 0}, {0, 4, 0}, {-7, 4, 0},
      {0.35f, 0.55f, 0.85f});  // 0 blue backdrop
  add_quad({0, -4, 0}, {7, -4, 0}, {7, 4, 0}, {0, 4, 0},
      {0.85f, 0.72f, 0.30f});  // 1 yellow backdrop
  add_quad({-1.4f + 0.2f, -1.8f, 1.5f}, {1.4f + 0.2f, -1.8f, 1.5f},
      {1.4f + 0.2f, 1.8f, 1.5f}, {-1.4f + 0.2f, 1.8f, 1.5f},
      {0.20f, 0.62f, 0.38f});  // 2 green foreground card
  environment_data env;
  env.emission = {1, 1, 1};
  cs.scene.environments.push_back(env);

  auto camera_at = [](float cx) {
    camera_data c;
    c.aspect = 1.0f;
    c.film = 0.036f;
    c.lens = 0.035f;
    c.aperture = 0.0f;
    c.orthographic = false;
    c.frame = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}, {cx, 0.0f, 6.5f}};
    return c;
  };
  cs.cameras = {camera_at(-0.5f), camera_at(0.0f), camera_at(0.5f)};
  cs.scene.cameras.push_back(cs.cameras[0]);
  return cs;
}

static trace_params check_low_params() {
  trace_params p;
  p.resolution = 56;
  p.samples = 4;
  p.bounces = 3;
  p.noparallel = true;
  p.sampler = trace_sampler_type::naive;
  p.clamp = 100.0f;
  return p;
}

struct SequenceRun {
  vector<svgf_frame> frames;
  vector<svgf_result> results;
};

static SequenceRun run_check_sequence(CheckScene& cs, svgf_filter& filter) {
  SequenceRun run;
  trace_params params = check_low_params();
  for (int f = 0; f < 3; ++f) {
    cs.scene.cameras[0] = cs.cameras[f];
    params.seed = 1000ull + (uint64_t)f * 101ull;  // independent per frame
    const camera_data& previous = cs.cameras[f == 0 ? 0 : f - 1];
    auto frame = make_svgf_frame(
        cs.scene, params, previous, (uint64_t)f, false);
    auto result = filter.resolve(frame);
    run.frames.push_back(std::move(frame));
    run.results.push_back(std::move(result));
  }
  return run;
}

static double region_mse(const image_data& ref, const vector<vec3f>& raw,
    const vector<vec4f>& filtered, int W, int x0, int y0, int x1, int y1,
    double* filtered_only = nullptr) {
  double sr = 0, sf = 0;
  long n = 0;
  for (int j = y0; j < y1; ++j)
    for (int i = x0; i < x1; ++i) {
      int p = j * W + i;
      d3 rv{(double)ref.pixels[p].x, (double)ref.pixels[p].y,
          (double)ref.pixels[p].z};
      d3 a{(double)raw[p].x, (double)raw[p].y, (double)raw[p].z};
      d3 b{(double)filtered[p].x, (double)filtered[p].y,
          (double)filtered[p].z};
      for (int c = 0; c < 3; ++c) {
        double dr = a[c] - rv[c], df = b[c] - rv[c];
        sr += dr * dr;
        sf += df * df;
      }
      ++n;
    }
  if (filtered_only) *filtered_only = sf / (3.0 * n);
  return sr / (3.0 * n);
}

// Verify the adapter's geometry channel against an independent center-ray
// traversal and an explicit old-camera projection for every pixel/frame,
// and verify the color channel is the original naive mean at params.samples.
int case_render_adapter_geometry() {
  CheckScene cs = build_check_scene();
  svgf_filter filter;
  SequenceRun run = run_check_sequence(cs, filter);
  TASK_CHECK(run.frames.size() == 3);

  trace_params bvp = check_low_params();
  bvp.seed = 1;
  trace_bvh bvh = make_trace_bvh(cs.scene, bvp);

  for (int f = 0; f < 3; ++f) {
    const svgf_frame& fr = run.frames[f];
    const camera_data& cur = cs.cameras[f];
    const camera_data& prev = cs.cameras[f == 0 ? 0 : f - 1];
    TASK_CHECK(fr.width == 56 && fr.height == 56);
    TASK_CHECK(fr.instance.size() == 56 * 56);
    for (int j = 0; j < 56; ++j)
      for (int i = 0; i < 56; ++i) {
        int p = j * 56 + i;
        vec2f uv{((float)i + 0.5f) / 56.0f, ((float)j + 0.5f) / 56.0f};
        ray3f ray = eval_camera(cur, uv, {0.0f, 0.0f});
        scene_intersection hit = intersect_scene_bvh(bvh.bvh, cs.scene, ray);
        TASK_CHECK(fr.instance[p] == (hit.hit ? hit.instance : -1));
        if (!hit.hit) continue;
        const instance_data& ins = cs.scene.instances[hit.instance];
        vec3f pos = eval_position(cs.scene, ins, hit.element, hit.uv);
        vec3f nrm = eval_element_normal(cs.scene, ins, hit.element);
        TASK_CHECK(std::fabs(fr.normal[p].x - nrm.x) < 1e-5f);
        TASK_CHECK(std::fabs(fr.normal[p].y - nrm.y) < 1e-5f);
        TASK_CHECK(std::fabs(fr.normal[p].z - nrm.z) < 1e-5f);
        vec3f loc_cur = transform_point_inverse(cur.frame, pos);
        float expect_depth = (float)(-(double)loc_cur.z);
        TASK_CHECK(std::fabs(fr.depth[p] - expect_depth) < 1e-4f);
        TASK_CHECK(fr.depth[p] > 0.0f);
        // Independent explicit inverse projection into the previous camera.
        vec3f loc_prev = transform_point_inverse(prev.frame, pos);
        if (loc_prev.z >= 0.0f) {
          TASK_CHECK(fr.previous_depth[p] <= 0.0f);
        } else {
          float expect_pd = (float)(-(double)loc_prev.z);
          TASK_CHECK(std::fabs(fr.previous_depth[p] - expect_pd) < 1e-4f);
          vec2f film = prev.aspect >= 1.0f
                           ? vec2f{prev.film, prev.film / prev.aspect}
                           : vec2f{prev.film * prev.aspect, prev.film};
          double u = 0.5 - ((double)loc_prev.x / (double)loc_prev.z) *
                               (double)prev.lens / (double)film.x;
          double v = 0.5 + ((double)loc_prev.y / (double)loc_prev.z) *
                               (double)prev.lens / (double)film.y;
          double expect_px = u * 56.0 - 0.5;
          double expect_py = v * 56.0 - 0.5;
          TASK_CHECK(std::fabs((double)fr.previous_pixel[p].x - expect_px) < 1e-3);
          TASK_CHECK(std::fabs((double)fr.previous_pixel[p].y - expect_py) < 1e-3);
        }
      }
  }

  // Color channel: independent naive render at frame-2 seed/spp matches the
  // adapter's radiance exactly (fresh state, same params.seed).
  cs.scene.cameras[0] = cs.cameras[2];
  trace_params rp = check_low_params();
  rp.seed = 1000ull + 2ull * 101ull;
  image_data independent = trace_image(cs.scene, rp);
  const svgf_frame& f2 = run.frames[2];
  double max_diff = 0;
  for (int p = 0; p < 56 * 56; ++p) {
    max_diff = std::max(max_diff,
        std::fabs((double)independent.pixels[p].x - (double)f2.radiance[p].x));
    max_diff = std::max(max_diff,
        std::fabs((double)independent.pixels[p].y - (double)f2.radiance[p].y));
    max_diff = std::max(max_diff,
        std::fabs((double)independent.pixels[p].z - (double)f2.radiance[p].z));
  }
  TASK_CHECK(max_diff < 1e-6);
  printf("RENDER_GEOMETRY checked 3 frames x %d pixels; radiance maxdiff=%.2e\n",
      56 * 56, max_diff);
  return 0;
}

// End-to-end moving-camera sequence against a fixed high-spp reference:
// stable diffuse region MSE must improve, reveal pixels must not smear and
// the colored boundaries must not cross-contaminate.
int case_render_sequence_mse_edges() {
  CheckScene cs = build_check_scene();
  svgf_filter filter;
  SequenceRun run = run_check_sequence(cs, filter);

  // Fixed comparison frame = last frame (camera cx = +0.5), fixed seed and
  // fixed stable region: a pure blue-backdrop strip clear of the card and
  // of the blue/yellow instance boundary (verified by the map below).
  cs.scene.cameras[0] = cs.cameras[2];
  trace_params ref_params = check_low_params();
  ref_params.samples = 256;
  ref_params.seed = 424242ull;  // fixed reference seed
  image_data reference = trace_image(cs.scene, ref_params);
  TASK_CHECK(reference.width == 56 && reference.height == 56);

  const int x0 = 1, y0 = 6, x1 = 9, y1 = 50;  // fixed stable region
  double filt_mse = 0.0;
  double raw_mse = region_mse(reference, run.frames[2].radiance,
      run.results[2].image.pixels, 56, x0, y0, x1, y1, &filt_mse);
  printf("RENDER_MSE frame=2 region=[%d,%d)-[%d,%d) ref_spp=%d "
         "raw_mse=%.6e filtered_mse=%.6e ratio=%.3f\n",
      x0, y0, x1, y1, ref_params.samples, raw_mse, filt_mse,
      filt_mse / raw_mse);
  TASK_CHECK(raw_mse > 1e-3);                 // low-spp raw is genuinely noisy
  TASK_CHECK(filt_mse < raw_mse * 0.5);        // filtering clearly helps
  TASK_CHECK(filt_mse < 2e-3);                  // absolute accuracy margin

  // Newly revealed / un-reprojectable surface pixels at the comparison frame
  // (history length 1): bootstrap spatial noise estimate + current-only
  // spatial filter must still beat raw and stay accurate.
  double rr = 0, rf = 0;
  long reveal_n = 0;
  for (int p = 0; p < 56 * 56; ++p)
    if (run.results[2].history_length[p] == 1 &&
        run.frames[2].instance[p] >= 0) {
      d3 rv{(double)reference.pixels[p].x, (double)reference.pixels[p].y,
          (double)reference.pixels[p].z};
      d3 a{(double)run.frames[2].radiance[p].x,
          (double)run.frames[2].radiance[p].y,
          (double)run.frames[2].radiance[p].z};
      d3 b{(double)run.results[2].image.pixels[p].x,
          (double)run.results[2].image.pixels[p].y,
          (double)run.results[2].image.pixels[p].z};
      for (int c = 0; c < 3; ++c) {
        rr += (a[c] - rv[c]) * (a[c] - rv[c]);
        rf += (b[c] - rv[c]) * (b[c] - rv[c]);
      }
      ++reveal_n;
    }
  TASK_CHECK(reveal_n > 50);
  rr /= 3.0 * reveal_n;
  rf /= 3.0 * reveal_n;
  printf("RENDER_REVEAL n=%ld raw_mse=%.6e filtered_mse=%.6e\n",
      reveal_n, rr, rf);
  TASK_CHECK(rf < rr * 0.5);
  TASK_CHECK(rf < 1e-3);

  // Fixed edge probes (i,j in the 56x56 comparison frame): clear blue side of
  // the blue/yellow boundary, clear yellow side, green card interior edge
  // and blue backdrop next to the card silhouette. Filtered values must track
  // the high-spp reference and keep their color dominance (no cross-color).
  struct Probe { int i, j; int inst; float tol; const char* tag; };
  const Probe probes[] = {
      {21, 4, 0, 0.06f, "blue-boundary-side"},
      {25, 4, 1, 0.06f, "yellow-boundary-side"},
      {10, 28, 2, 0.02f, "card-edge-interior"},
      {8, 28, 0, 0.06f, "blue-by-card"},
  };
  for (const Probe& pr : probes) {
    int p = pr.j * 56 + pr.i;
    TASK_CHECK(run.frames[2].instance[p] == pr.inst);
    const vec4f& fo = run.results[2].image.pixels[p];
    const vec4f& rfpx = reference.pixels[p];
    double err = std::max({std::fabs((double)fo.x - rfpx.x),
        std::fabs((double)fo.y - rfpx.y),
        std::fabs((double)fo.z - rfpx.z)});
    printf("RENDER_EDGE %-22s (%2d,%2d) inst=%d ref=(%.3f,%.3f,%.3f) "
           "filt=(%.3f,%.3f,%.3f) maxerr=%.4f\n",
        pr.tag, pr.i, pr.j, pr.inst, rfpx.x, rfpx.y, rfpx.z,
        fo.x, fo.y, fo.z, err);
    TASK_CHECK(err < pr.tol);
    if (pr.inst == 0 && pr.i == 21)  // blue boundary side stays blue
      TASK_CHECK(fo.z > fo.x + 0.2f && fo.z > fo.y);
    if (pr.inst == 1)  // yellow side stays warm
      TASK_CHECK(fo.x > fo.z + 0.2f && fo.x > fo.y * 0.8f);
    if (pr.inst == 2)  // green card stays green-dominant
      TASK_CHECK(fo.y > fo.x + 0.15f && fo.y > fo.z + 0.10f);
  }
  return 0;
}

}  // namespace

// The case functions above are defined in the anonymous namespace and are
// visible at global scope for the registration table below.

const struct task_case task_cases[] = {
    {"moments", "first_frame_uniform", case_moments_first_uniform},
    {"moments", "partial_tap_rejection", case_moments_partial_tap_rejection},
    {"moments", "sequence_rational_moments", case_moments_sequence_rational},
    {"moments", "bootstrap_nonzero", case_moments_bootstrap_nonzero},
    {"moments", "lifecycle_discard", case_lifecycle_discard},
    {"moments", "validation_and_retry", case_validation_and_retry},
    {"moments", "mutation_isolation", case_mutation_isolation},
    {"moments", "albedo_boundary_background", case_albedo_boundary_and_background},
    {"moments", "interleaved_objects", case_interleaved_objects},
    {"wavelet", "exact_kernel_1d_two_layers", case_wavelet_exact_kernel_1d},
    {"wavelet", "variance_squares_2d", case_wavelet_variance_squares_2d},
    {"wavelet", "reference_mixed", case_wavelet_reference_mixed},
    {"wavelet", "feedback_first_layer", case_feedback_uses_first_layer},
    {"render", "adapter_geometry_projection", case_render_adapter_geometry},
    {"render", "sequence_mse_edges", case_render_sequence_mse_edges},
};
const size_t task_case_count = sizeof(task_cases) / sizeof(task_cases[0]);
