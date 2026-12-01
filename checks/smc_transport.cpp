//
// SMC transport checks. Registered with the task_support harness in four
// groups (bridge, mutation, film, transport). No main() is defined here.
//

#include "task_support/check.h"

#include <yocto/yocto_smc.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <limits>
#include <memory>
#include <numeric>
#include <random>
#include <string>
#include <vector>

using namespace yocto;

// TASK_CHECK wrapper usable inside helper functions and templates.
#define TASK_CHECK_NOHDR(x) TASK_CHECK(x)

// Predeclared statistical tolerances (fixed before looking at any result).
static const double TOL_SE       = 5.0;  // standard-error tolerance
static const double TOL_DETAIL   = 1e-10;
static const double TOL_NUMERIC  = 1e-9;
static const double TOL_HARD_REL = 0.5;

// -----------------------------------------------------------------------------
// Shared piecewise deterministic kernels
// -----------------------------------------------------------------------------
namespace {

// Two brightness bands along u0, each band covering several whole pixels.
// With W = 4 the band boundary u0 = 0.5 lands on a pixel boundary, so every
// pixel has a constant value and its integral is known exactly.
struct piece_kernel {
  int    W = 4, H = 2, bounces = 1;
  bool   all_black = false;
  bool   failing   = false;
  vec3f  low       = {0.2f, 0.4f, 0.8f};
  vec3f  high      = {3.0f, 1.0f, 0.5f};

  int dims() const { return smc_dimensions(bounces); }

  void operator()(const vector<double>& u, int& pixel, vec3f& rgb) const {
    if (failing && u[0] > 0.25 && u[0] < 0.75) {
      rgb   = {std::numeric_limits<float>::quiet_NaN(), 0, 0};
      pixel = 0;
      return;
    }
    auto px = std::min((int)(W * u[0]), W - 1);
    auto py = std::min((int)(H * u[1]), H - 1);
    pixel   = py * W + px;
    if (all_black) {
      rgb = {0, 0, 0};
    } else {
      rgb = (u[0] < 0.5) ? high : low;
    }
  }
};

static double luma(const vec3f& c) {
  return 0.2126 * c.x + 0.7152 * c.y + 0.0722 * c.z;
}

static smc_params make_params(int W, int H, int N, int bounces,
    vector<double> betas, int moves, double width, uint64_t seed,
    double eps = 1e-3) {
  auto p             = smc_params{};
  p.width           = W;
  p.height          = H;
  p.population      = N;
  p.max_bounces     = bounces;
  p.epsilon         = eps;
  p.betas           = std::move(betas);
  p.moves           = moves;
  p.mutation_width  = width;
  p.seed            = seed;
  p.diagnostics     = true;
  return p;
}

// Run a whole population and return the completed engine.
template <typename K>
static smc_engine run_population(smc_params p, const K& k, uint64_t seed) {
  p.seed = seed;
  auto engine = smc_engine{p, smc_kernel_fn{k}};
  auto nlev   = (int)p.betas.size();
  for (auto t = 0; t < nlev; t++) {
    auto st = engine.advance();
    auto expected = (t < nlev - 1) ? smc_status::level_completed
                                    : smc_status::population_completed;
    if (st != expected) throw std::runtime_error{"unexpected advance status"};
  }
  return engine;
}

// mean / sample variance over population estimates of one flat pixel index
struct pixel_stats {
  double mean = 0, var = 0, se = 0;
};
static pixel_stats population_pixel_stats(
    const vector<vector<vec3f>>& estimates, int pixel, int channel) {
  auto n = (int)estimates.size();
  auto s = 0.0;
  for (auto& e : estimates)
    s += channel == 0 ? e[pixel].x : channel == 1 ? e[pixel].y : e[pixel].z;
  auto mean = s / n;
  auto ss   = 0.0;
  for (auto& e : estimates) {
    auto v = channel == 0 ? e[pixel].x : channel == 1 ? e[pixel].y : e[pixel].z;
    ss += (v - mean) * (v - mean);
  }
  return {mean, ss / (n - 1), std::sqrt(ss / (n - 1) / n)};
}

}  // namespace

// =============================================================================
// BRIDGE GROUP
// =============================================================================
namespace {

// Manual per-level partition ratios, ancestor coherence and cumulative Z.
int bridge_partition() {
  auto k = piece_kernel{};
  auto p = make_params(k.W, k.H, 32, k.bounces,
      vector<double>{0.0, 0.25, 0.6, 1.0}, 1, 0.1, 11);
  auto engine = smc_engine{p, smc_kernel_fn{k}};
  auto log_z  = 0.0;
  for (auto t = 0; t < (int)p.betas.size() - 1; t++) {
    auto st   = engine.advance();
    auto& sn  = engine.snapshot();
    TASK_CHECK(st == smc_status::level_completed);
    TASK_CHECK(sn.level == t);

    // recompute the ratio directly from the pre-level particle h values
    auto dbeta = sn.beta_new - sn.beta_old;
    auto manual = 0.0;
    for (auto& q : sn.before) manual += std::exp(dbeta * std::log(q.h));
    manual /= (double)sn.before.size();
    auto expect_log = std::log(manual);
    TASK_CHECK(std::fabs(expect_log - sn.log_partition_ratio) < TOL_NUMERIC);

    // incremental weights match the target-density ratio definition
    for (auto i = 0; i < p.population; i++)
      TASK_CHECK(std::fabs(sn.inc_log_weights[i] -
                           dbeta * std::log(sn.before[i].h)) < TOL_NUMERIC);

    // resampling copies whole particle states from the named ancestor
    TASK_CHECK((int)sn.ancestors.size() == p.population);
    for (auto i = 0; i < p.population; i++) {
      auto a = sn.ancestors[i];
      TASK_CHECK(a >= 0 && a < p.population);
      auto& src = sn.before[a];
      auto& dst = sn.after_resample[i];
      TASK_CHECK(dst.pixel == src.pixel && dst.h == src.h);
      TASK_CHECK(dst.rgb.x == src.rgb.x && dst.rgb.y == src.rgb.y &&
                 dst.rgb.z == src.rgb.z);
      TASK_CHECK(dst.u.size() == src.u.size());
      for (auto d = 0; d < (int)src.u.size(); d++)
        TASK_CHECK(dst.u[d] == src.u[d]);
    }
    log_z += expect_log;
    TASK_CHECK(std::fabs(log_z - sn.log_partition_total) < TOL_NUMERIC);
  }
  auto st = engine.advance();
  TASK_CHECK(st == smc_status::population_completed);
  TASK_CHECK(engine.completed_populations() == 1);
  return 0;
}

// 4096 independent small populations: mean and variance vs exact integrals.
int bridge_many_populations() {
  auto k = piece_kernel{};
  const auto npop = 4096;
  auto p = make_params(k.W, k.H, 8, k.bounces,
      vector<double>{0.0, 0.5, 1.0}, 1, 0.15, 7);
  auto estimates = vector<vector<vec3f>>{};
  estimates.reserve(npop);
  for (auto b = 0; b < npop; b++) {
    auto engine = run_population(p, k, 1000 + (uint64_t)b);
    estimates.push_back(engine.last_contribution());
  }
  // pixel 0 is in the high band, pixel 3 in the low band; pixel cells have
  // area 1/(W H), so the exact per-pixel integral equals its band RGB.
  for (auto pix : std::array<int, 2>{0, 3}) {
    auto exact = pix == 0 ? k.high : k.low;
    for (auto ch = 0; ch < 3; ch++) {
      auto st = population_pixel_stats(estimates, pix, ch);
      auto ex = ch == 0 ? exact.x : ch == 1 ? exact.y : exact.z;
      TASK_CHECK(st.var > 0);  // finite-particle variance must be visible
      TASK_CHECK(std::fabs(st.mean - ex) < TOL_SE * st.se);
    }
  }
  // luma difference between the two bands is recovered as well
  auto s0 = population_pixel_stats(estimates, 0, 1);
  auto s3 = population_pixel_stats(estimates, 3, 1);
  auto exact_diff = (double)k.high.y - (double)k.low.y;
  auto diff_se    = std::sqrt(s0.se * s0.se + s3.se * s3.se);
  TASK_CHECK(std::fabs((s0.mean - s3.mean) - exact_diff) <
             TOL_SE * diff_se);
  return 0;
}

// The same brightness lands on two distinct pixels and both integrate to it.
int bridge_two_pixels_same_brightness() {
  auto k = piece_kernel{};
  const auto npop = 1024;
  auto p = make_params(k.W, k.H, 16, k.bounces,
      vector<double>{0.0, 0.5, 1.0}, 1, 0.15, 23);
  auto acc0 = vec3f{0, 0, 0}, acc1 = vec3f{0, 0, 0};
  for (auto b = 0; b < npop; b++) {
    auto engine = run_population(p, k, 5000 + (uint64_t)b);
    acc0 += engine.last_contribution()[0];
    acc1 += engine.last_contribution()[1];  // same high band, other pixel
  }
  acc0 /= (float)npop;
  acc1 /= (float)npop;
  for (auto ch = 0; ch < 3; ch++) {
    auto a = ch == 0 ? acc0.x : ch == 1 ? acc0.y : acc0.z;
    auto c = ch == 0 ? acc1.x : ch == 1 ? acc1.y : acc1.z;
    auto e = ch == 0 ? k.high.x : ch == 1 ? k.high.y : k.high.z;
    TASK_CHECK(std::fabs(a - e) < 0.25 * e);
    TASK_CHECK(std::fabs(c - e) < 0.25 * e);
    TASK_CHECK(std::fabs(a - c) < 0.1 * e);
  }
  return 0;
}

// An all-black domain walks every temperature safely and contributes zero.
int bridge_all_black() {
  auto k = piece_kernel{};
  k.all_black = true;
  auto p = make_params(k.W, k.H, 32, k.bounces,
      vector<double>{0.0, 0.3, 0.7, 1.0}, 2, 0.2, 31);
  auto engine = smc_engine{p, smc_kernel_fn{k}};
  auto log_z = 0.0;
  for (auto t = 0; t < (int)p.betas.size() - 1; t++) {
    TASK_CHECK(engine.advance() == smc_status::level_completed);
    // constant target h = epsilon: Z_t = epsilon^beta_t, so each log ratio
    // is dbeta * log(epsilon); it is not zero, but the final 1/gamma weight
    // cancels it exactly
    auto dbeta = engine.snapshot().beta_new - engine.snapshot().beta_old;
    TASK_CHECK(std::fabs(engine.snapshot().log_partition_ratio -
                         dbeta * std::log(p.epsilon)) < TOL_NUMERIC);
    for (auto& w : engine.snapshot().inc_log_weights)
      TASK_CHECK(std::fabs(w - dbeta * std::log(p.epsilon)) < TOL_NUMERIC);
    log_z += dbeta * std::log(p.epsilon);
    TASK_CHECK(std::fabs(log_z - engine.snapshot().log_partition_total) <
               TOL_NUMERIC);
  }
  TASK_CHECK(engine.advance() == smc_status::population_completed);
  // Z_hat = epsilon and 1/h^beta_T = 1/epsilon cancel before touching F = 0
  TASK_CHECK(std::fabs(engine.log_partition() - std::log(p.epsilon)) <
             TOL_NUMERIC);
  for (auto& c : engine.last_contribution())
    TASK_CHECK(c.x == 0 && c.y == 0 && c.z == 0);
  return 0;
}

}  // namespace

// =============================================================================
// MUTATION GROUP
// =============================================================================
namespace {

static double interval_length(double a, double b) {
  return std::max(0.0, b - a);
}

// overlap of [b0,b1) with the wrapped interval [L,R) shifted by integers
static double wrap_overlap(double L, double R, double b0, double b1) {
  auto total = 0.0;
  for (auto kk = -2; kk <= 2; kk++) {
    total += interval_length(std::max(b0, L + kk), std::min(b1, R + kk));
  }
  return total;
}

// Exact wrapping-uniform proposal matrix between B equal bins on [0,1).
static vector<vector<double>> wrap_transition_matrix(int B, double w) {
  auto delta = 1.0 / B;
  auto q     = vector<vector<double>>(B, vector<double>(B, 0.0));
  for (auto i = 0; i < B; i++) {
    auto b0 = i * delta, b1 = (i + 1) * delta;
    for (auto j = 0; j < B; j++) {
      auto a0 = j * delta, a1 = (j + 1) * delta;
      // breakpoints of the piecewise-linear overlap(s) function
      auto cuts = vector<double>{-w, w};
      for (auto kk = -1; kk <= 1; kk++)
        for (auto a : std::array<double, 2>{a0, a1})
          for (auto b : std::array<double, 2>{b0, b1})
            cuts.push_back(a - b + kk);
      std::sort(cuts.begin(), cuts.end());
      cuts.erase(std::unique(cuts.begin(), cuts.end(),
                     [](double x, double y) { return std::fabs(x - y) < 1e-15; }),
          cuts.end());
      auto integral = 0.0;
      for (auto q2 = 0; q2 + 1 < (int)cuts.size(); q2++) {
        auto lo = cuts[q2], hi = cuts[q2 + 1];
        if (lo < -w - 1e-15 || hi > w + 1e-15) continue;
        // the overlap is linear in s inside each breakpoint cell
        auto f0 = wrap_overlap(a0 - lo, a1 - lo, b0, b1);
        auto f1 = wrap_overlap(a0 - hi, a1 - hi, b0, b1);
        integral += (hi - lo) * 0.5 * (f0 + f1);
      }
      q[i][j] = integral / (2 * w * delta);
    }
    auto row = 0.0;
    for (auto j = 0; j < B; j++) row += q[i][j];
    if (std::fabs(row - 1.0) >= 1e-12)
      throw std::runtime_error{"wrapping transition matrix does not sum to 1"};
  }
  return q;
}

// Enumerable Metropolis kernel and detailed balance, including wrap at zero.
int mutation_detailed_balance() {
  const auto B = 6;
  const auto w = 0.5;  // wide enough to wrap across the 0/1 boundary
  auto q = wrap_transition_matrix(B, w);
  TASK_CHECK(q[0][B - 1] > 0);  // wrap-around mass exists
  TASK_CHECK(q[B - 1][0] > 0);

  // non-uniform stationary target on bins
  auto h = vector<double>(B);
  for (auto i = 0; i < B; i++) h[i] = 0.05 + 0.5 * i;
  auto beta = 0.8;
  auto pi   = vector<double>(B);
  auto z    = 0.0;
  for (auto i = 0; i < B; i++) z += std::pow(h[i], beta);
  for (auto i = 0; i < B; i++) pi[i] = std::pow(h[i], beta) / z;

  auto P = vector<vector<double>>(B, vector<double>(B, 0.0));
  for (auto i = 0; i < B; i++) {
    auto keep = 0.0;
    for (auto j = 0; j < B; j++) {
      if (i == j) continue;
      auto a = 1.0;
      if (pi[i] * q[i][j] > 0)
        a = std::min(1.0, pi[j] * q[j][i] / (pi[i] * q[i][j]));
      P[i][j] = q[i][j] * a;
      keep += q[i][j] * (1 - a);
    }
    P[i][i] += q[i][i] + keep;
  }
  for (auto i = 0; i < B; i++) {
    auto row = 0.0;
    for (auto j = 0; j < B; j++) row += P[i][j];
    TASK_CHECK(std::fabs(row - 1.0) < TOL_DETAIL);
    for (auto j = 0; j < B; j++)
      TASK_CHECK(std::fabs(pi[i] * P[i][j] - pi[j] * P[j][i]) < TOL_DETAIL);
  }

  // direct wrap arithmetic
  TASK_CHECK(std::fabs(smc_wrap1(-0.1) - 0.9) < TOL_NUMERIC);
  TASK_CHECK(std::fabs(smc_wrap1(1.2) - 0.2) < TOL_NUMERIC);
  auto u     = vector<double>{0.1, 0.9};
  auto draws = vector<double>{0.0, 1.0};  // shifts -w and +w respectively
  auto v     = smc_wrap_proposal(u, draws, 0.2);
  TASK_CHECK(std::fabs(v[0] - 0.9) < TOL_NUMERIC);
  TASK_CHECK(std::fabs(v[1] - 0.1) < TOL_NUMERIC);
  return 0;
}

// Kernel whose target only depends on the bin of the first dimension.
struct bin_kernel {
  int B = 6;
  vector<double> h;
  int W = 2, H = 1, bounces = 1;
  void operator()(const vector<double>& u, int& pixel, vec3f& rgb) const {
    auto b = std::min((int)(B * u[0]), B - 1);
    pixel   = (int)(W * u[0]) >= W ? W - 1 : (int)(W * u[0]);
    auto lv = (float)h[b];
    rgb     = {lv, lv, lv};
  }
};

// Stationarity of the marginal chain under repeated constant-target levels.
int mutation_stationarity() {
  const auto B = 6;
  auto k = bin_kernel{};
  k.B = B;
  k.h = {0.05, 0.2, 0.6, 1.1, 2.0, 4.0};
  auto beta = 0.8;
  auto p = make_params(k.W, k.H, 20000, k.bounces,
      vector<double>{0.0, 1.0}, 2, 0.25, 41);
  auto rng = make_rng(991, 7);

  // all particles start in bin 0
  auto before = vector<smc_particle>(p.population);
  for (auto i = 0; i < p.population; i++) {
    auto u = vector<double>(smc_dimensions(k.bounces), 0.1);
    auto px = 0;
    auto rgb = vec3f{};
    k(u, px, rgb);
    before[i] = {u, px, rgb, p.epsilon + luma(rgb)};
  }
  auto total_evals = uint64_t{0};
  for (auto step = 0; step < 10; step++) {
    auto out = smc_level_output{};
    smc_advance_level(p, smc_kernel_fn{k}, rng, 0, beta, beta, before, 0.0,
        out);
    before = std::move(out.particles);
    total_evals += out.evaluations;
  }
  auto pi = vector<double>(B);
  auto z  = 0.0;
  for (auto i = 0; i < B; i++) z += std::pow(k.h[i], beta);
  auto hist = vector<double>(B, 0.0);
  for (auto& q : before) {
    auto b = std::min((int)(B * q.u[0]), B - 1);
    hist[b] += 1.0;
  }
  for (auto& x : hist) x /= (double)p.population;
  for (auto i = 0; i < B; i++) {
    pi[i] = std::pow(k.h[i], beta) / z;
    TASK_CHECK(std::fabs(hist[i] - pi[i]) < 0.03);
  }
  TASK_CHECK(total_evals > 0);
  return 0;
}

// Rejection restores the whole particle state and proposals stay coherent.
int mutation_reject_restore() {
  auto k = bin_kernel{};
  k.h = {0.02, 0.02, 0.02, 5.0, 0.02, 0.02};  // one sharply bright bin
  auto p = make_params(k.W, k.H, 64, k.bounces,
      vector<double>{0.0, 1.0}, 1, 0.2, 57);
  auto rng = make_rng(17, 3);
  auto before = vector<smc_particle>(p.population);
  for (auto i = 0; i < p.population; i++) {
    // start inside the bright bin (0.5..0.667); a width-0.2 walk frequently
    // proposes the dark neighbouring bins and must then be rejected
    auto u = vector<double>(smc_dimensions(k.bounces), 0.55);
    auto px = 0;
    auto rgb = vec3f{};
    k(u, px, rgb);
    before[i] = {u, px, rgb, p.epsilon + luma(rgb)};
  }
  auto out = smc_level_output{};
  smc_advance_level(p, smc_kernel_fn{k}, rng, 0, 1.0, 1.0, before, 0.0, out);
  TASK_CHECK(out.proposals_total == p.population);
  TASK_CHECK(out.proposals.size() == (size_t)p.population);

  auto rejected = 0;
  for (auto i = 0; i < p.population; i++) {
    auto& rec = out.proposals[i];
    if (!rec.accepted) {
      rejected++;
      // full state restored from the pre-proposal particle
      TASK_CHECK(out.particles[i].u == rec.u_old);
      TASK_CHECK(out.particles[i].pixel == out.after_resample[i].pixel);
      TASK_CHECK(out.particles[i].h == out.after_resample[i].h);
    } else {
      TASK_CHECK(out.particles[i].u == rec.u_new);
    }
    // every final particle is internally coherent: re-evaluating its vector
    // reproduces pixel, RGB and h exactly
    auto px = -1;
    auto rgb = vec3f{};
    k(out.particles[i].u, px, rgb);
    TASK_CHECK(px == out.particles[i].pixel);
    TASK_CHECK(rgb.x == out.particles[i].rgb.x);
    TASK_CHECK(std::fabs(out.particles[i].h -
                         (p.epsilon + luma(rgb))) < TOL_NUMERIC);
  }
  TASK_CHECK(rejected > 0);
  return 0;
}

// Zero moves: the level ends exactly at the resampled ancestors.
int mutation_zero_moves() {
  auto k = piece_kernel{};
  auto p = make_params(k.W, k.H, 24, k.bounces,
      vector<double>{0.0, 0.4, 1.0}, 0, 0.3, 71);
  auto engine = smc_engine{p, smc_kernel_fn{k}};
  TASK_CHECK(engine.advance() == smc_status::level_completed);
  auto& sn = engine.snapshot();
  TASK_CHECK(sn.proposals_total == 0 && sn.accepted_total == 0);
  for (auto i = 0; i < p.population; i++) {
    TASK_CHECK(sn.particles[i].u == sn.after_resample[i].u);
    TASK_CHECK(sn.particles[i].pixel == sn.after_resample[i].pixel);
  }
  return 0;
}

}  // namespace

// =============================================================================
// FILM GROUP
// =============================================================================
namespace {

// Intermediate levels never touch the film; the final level submits exactly
// once, with the W*H factor already included.
int film_submit_once() {
  auto k = piece_kernel{};
  auto betas = vector<double>{0.0, 0.3, 0.7, 1.0};
  auto p = make_params(k.W, k.H, 32, k.bounces, betas, 1, 0.1, 83);
  auto engine = smc_engine{p, smc_kernel_fn{k}};
  for (auto t = 0; t < (int)betas.size() - 1; t++) {
    TASK_CHECK(engine.advance() == smc_status::level_completed);
    TASK_CHECK(engine.snapshot().submitted == false);
    for (auto& c : engine.last_contribution())
      TASK_CHECK(c.x == 0 && c.y == 0 && c.z == 0);
  }
  TASK_CHECK(engine.advance() == smc_status::population_completed);
  TASK_CHECK(engine.snapshot().submitted == true);
  TASK_CHECK(engine.completed_populations() == 1);
  auto any = false;
  for (auto& c : engine.last_contribution()) any |= c.x + c.y + c.z > 0;
  TASK_CHECK(any);
  // next advance starts a brand new population
  TASK_CHECK(engine.current_level() == -1);
  TASK_CHECK(engine.advance() == smc_status::level_completed);
  TASK_CHECK(engine.snapshot().population == 1);
  return 0;
}

// W*H normalization against the exact piecewise integral over many rounds.
int film_wh_normalization() {
  auto k = piece_kernel{};
  const auto npop = 512;
  auto p = make_params(k.W, k.H, 16, k.bounces,
      vector<double>{0.0, 0.5, 1.0}, 1, 0.15, 91);
  auto acc = vector<vec3f>(k.W * k.H, vec3f{0, 0, 0});
  for (auto b = 0; b < npop; b++) {
    auto engine = run_population(p, k, 700 + (uint64_t)b);
    auto& e = engine.last_contribution();
    for (auto i = 0; i < k.W * k.H; i++) acc[i] += e[i];
  }
  // every high-band pixel integrates to `high`, every low-band one to `low`
  for (auto pix = 0; pix < k.W * k.H; pix++) {
    auto exact = (pix % k.W < 2) ? k.high : k.low;
    for (auto ch = 0; ch < 3; ch++) {
      auto mean = (ch == 0 ? acc[pix].x : ch == 1 ? acc[pix].y : acc[pix].z) /
                  npop;
      auto ex = ch == 0 ? exact.x : ch == 1 ? exact.y : exact.z;
      TASK_CHECK(std::fabs(mean - ex) < 0.2 * std::max(1.0, (double)ex));
    }
  }
  return 0;
}

// Arithmetic mean of independent populations, checked contribution by
// contribution.
int film_population_average() {
  auto k = piece_kernel{};
  auto p = make_params(k.W, k.H, 24, k.bounces,
      vector<double>{0.0, 0.5, 1.0}, 1, 0.1, 101);
  const auto rounds = 4;
  auto npix = k.W * k.H;
  auto per_round = vector<vector<vec3f>>(rounds);
  for (auto b = 0; b < rounds; b++) {
    auto p2 = p;
    p2.seed = 333 + (uint64_t)b;
    auto engine = smc_engine{p2, smc_kernel_fn{k}};
    while (engine.advance() == smc_status::level_completed) {}
    per_round[b] = engine.last_contribution();
  }
  auto running = vector<vec3f>(npix, vec3f{0, 0, 0});
  for (auto b = 0; b < rounds; b++) {
    for (auto i = 0; i < npix; i++) running[i] += per_round[b][i];
    for (auto i = 0; i < npix; i++) {
      auto mean = running[i] / (float)(b + 1);
      auto check = vec3f{0, 0, 0};
      for (auto c = 0; c <= b; c++) check += per_round[c][i];
      check /= (float)(b + 1);
      TASK_CHECK(mean == check);
    }
  }
  return 0;
}

// A failing callback fails the level atomically; after repair the same random
// decisions reproduce the reference run.
int film_failure_retry() {
  auto good = piece_kernel{};
  auto bad  = piece_kernel{};
  bad.failing = true;
  auto p = make_params(good.W, good.H, 32, good.bounces,
      vector<double>{0.0, 0.5, 1.0}, 1, 0.12, 123);

  auto ref = smc_engine{p, smc_kernel_fn{good}};
  TASK_CHECK(ref.advance() == smc_status::level_completed);

  auto broken = smc_engine{p, smc_kernel_fn{bad}};
  auto threw = false;
  try {
    broken.advance();
  } catch (const std::runtime_error&) {
    threw = true;
  }
  TASK_CHECK(threw);
  TASK_CHECK(broken.current_level() == -1);
  TASK_CHECK(broken.completed_populations() == 0);
  TASK_CHECK(broken.evaluations() == 0);
  for (auto& c : broken.last_contribution())
    TASK_CHECK(c.x == 0 && c.y == 0 && c.z == 0);

  // repair the callback and retry: staged RNG means identical decisions
  bad.failing = false;
  auto repaired = smc_engine{p, smc_kernel_fn{bad}};
  TASK_CHECK(repaired.advance() == smc_status::level_completed);
  auto& a = ref.snapshot();
  auto& b = repaired.snapshot();
  TASK_CHECK(a.particles.size() == b.particles.size());
  for (auto i = 0; i < p.population; i++) {
    TASK_CHECK(a.particles[i].u == b.particles[i].u);
    TASK_CHECK(a.particles[i].pixel == b.particles[i].pixel);
    TASK_CHECK(a.particles[i].h == b.particles[i].h);
    TASK_CHECK(a.ancestors[i] == b.ancestors[i]);
  }
  TASK_CHECK(a.accepted_total == b.accepted_total);
  return 0;
}

// Snapshots own their data and instances are fully isolated.
int film_snapshot_and_isolation() {
  auto k = piece_kernel{};
  auto p = make_params(k.W, k.H, 16, k.bounces,
      vector<double>{0.0, 0.4, 1.0}, 1, 0.15, 201);
  auto a = smc_engine{p, smc_kernel_fn{k}};
  auto b = smc_engine{p, smc_kernel_fn{k}};
  TASK_CHECK(a.advance() == smc_status::level_completed);
  TASK_CHECK(b.advance() == smc_status::level_completed);
  auto snap = a.snapshot();  // deep owning copy
  auto usnap = snap.particles[0].u;

  // interleave the intermediate level across all four engines
  auto c = smc_engine{p, smc_kernel_fn{k}};
  auto d = smc_engine{p, smc_kernel_fn{k}};
  TASK_CHECK(c.advance() == smc_status::level_completed);  // C level 0
  TASK_CHECK(d.advance() == smc_status::level_completed);  // D level 0
  TASK_CHECK(a.advance() == smc_status::level_completed);  // A level 1
  TASK_CHECK(c.advance() == smc_status::level_completed);  // C level 1
  TASK_CHECK(b.advance() == smc_status::level_completed);  // B level 1
  TASK_CHECK(d.advance() == smc_status::level_completed);  // D level 1
  TASK_CHECK(a.advance() == smc_status::population_completed);
  TASK_CHECK(c.advance() == smc_status::population_completed);
  TASK_CHECK(b.advance() == smc_status::population_completed);
  TASK_CHECK(d.advance() == smc_status::population_completed);

  // the old snapshot is untouched by later advances
  TASK_CHECK(snap.particles[0].u == usnap);
  TASK_CHECK(snap.level == 0);

  for (auto i = 0; i < p.population; i++) {
    TASK_CHECK(a.snapshot().particles[i].u == c.snapshot().particles[i].u);
    TASK_CHECK(b.snapshot().particles[i].u == d.snapshot().particles[i].u);
  }
  for (auto i = 0; i < k.W * k.H; i++) {
    TASK_CHECK(a.last_contribution()[i] == c.last_contribution()[i]);
    TASK_CHECK(b.last_contribution()[i] == d.last_contribution()[i]);
  }
  return 0;
}

// Early termination leaves the image zero and resuming finishes identically.
int film_early_termination() {
  auto k = piece_kernel{};
  auto betas = vector<double>{0.0, 0.25, 0.75, 1.0};
  auto p = make_params(k.W, k.H, 20, k.bounces, betas, 1, 0.15, 303);
  auto stopped = smc_engine{p, smc_kernel_fn{k}};
  stopped.advance();
  stopped.advance();  // two of three levels done
  TASK_CHECK(stopped.current_level() == 1);
  for (auto& c : stopped.last_contribution())
    TASK_CHECK(c.x == 0 && c.y == 0 && c.z == 0);

  auto straight = smc_engine{p, smc_kernel_fn{k}};
  for (auto t = 0; t < (int)betas.size() - 1; t++)
    TASK_CHECK(straight.advance() == smc_status::level_completed);
  TASK_CHECK(straight.advance() == smc_status::population_completed);
  // resuming the stopped engine finishes the same single population
  TASK_CHECK(stopped.advance() == smc_status::level_completed);
  TASK_CHECK(stopped.advance() == smc_status::population_completed);
  TASK_CHECK(stopped.completed_populations() == 1);
  TASK_CHECK(straight.completed_populations() == 1);
  for (auto i = 0; i < k.W * k.H; i++)
    TASK_CHECK(stopped.last_contribution()[i] ==
               straight.last_contribution()[i]);
  return 0;
}

// Illegal options are rejected before any level is published.
int film_invalid_options() {
  auto k = piece_kernel{};
  auto base = make_params(k.W, k.H, 16, k.bounces,
      vector<double>{0.0, 0.5, 1.0}, 1, 0.1, 7);
  auto bad = base;
  bad.population = 0;
  auto threw = false;
  try { smc_engine{bad, smc_kernel_fn{k}}; }
  catch (const std::invalid_argument&) { threw = true; }
  TASK_CHECK(threw);

  bad = base;
  bad.betas = {0.0, 0.8, 0.4, 1.0};  // not increasing
  threw = false;
  try { smc_engine{bad, smc_kernel_fn{k}}; }
  catch (const std::invalid_argument&) { threw = true; }
  TASK_CHECK(threw);

  bad = base;
  bad.betas = {0.0, 0.5, 0.9};  // does not end at 1
  threw = false;
  try { smc_engine{bad, smc_kernel_fn{k}}; }
  catch (const std::invalid_argument&) { threw = true; }
  TASK_CHECK(threw);

  bad = base;
  bad.epsilon = 0;
  threw = false;
  try { smc_engine{bad, smc_kernel_fn{k}}; }
  catch (const std::invalid_argument&) { threw = true; }
  TASK_CHECK(threw);

  bad = base;
  bad.mutation_width = 0.6;
  threw = false;
  try { smc_engine{bad, smc_kernel_fn{k}}; }
  catch (const std::invalid_argument&) { threw = true; }
  TASK_CHECK(threw);

  bad = base;
  bad.max_bounces = 0;
  threw = false;
  try { smc_engine{bad, smc_kernel_fn{k}}; }
  catch (const std::invalid_argument&) { threw = true; }
  TASK_CHECK(threw);

  // empty kernel
  threw = false;
  try { smc_engine{base, smc_kernel_fn{}}; }
  catch (const std::invalid_argument&) { threw = true; }
  TASK_CHECK(threw);
  return 0;
}

// Switching diagnostics off stores no proposals but changes no random draws.
int film_diagnostics_off() {
  auto k = piece_kernel{};
  auto p1 = make_params(k.W, k.H, 24, k.bounces,
      vector<double>{0.0, 0.4, 1.0}, 2, 0.15, 444);
  auto p2 = p1;
  p2.diagnostics = false;
  auto a = smc_engine{p1, smc_kernel_fn{k}};
  auto b = smc_engine{p2, smc_kernel_fn{k}};
  while (true) {
    auto sa = a.advance();
    auto sb = b.advance();
    TASK_CHECK(sa == sb);
    TASK_CHECK(a.snapshot().particles.size() == b.snapshot().particles.size());
    for (auto i = 0; i < p1.population; i++)
      TASK_CHECK(a.snapshot().particles[i].u ==
                 b.snapshot().particles[i].u);
    TASK_CHECK(a.snapshot().proposals_total ==
               b.snapshot().proposals_total);
    TASK_CHECK(a.snapshot().accepted_total == b.snapshot().accepted_total);
    TASK_CHECK(b.snapshot().proposals.empty());
    TASK_CHECK(!a.snapshot().proposals.empty());
    if (sa == smc_status::population_completed) break;
  }
  return 0;
}

// A failure raised at the final level rolls the whole level back: the engine
// stays at the previous level, the film is untouched, and a repaired callback
// reproduces an uninterrupted reference run.
int film_range_failure() {
  auto base = piece_kernel{};
  auto p = make_params(base.W, base.H, 32, base.bounces,
      vector<double>{0.0, 0.4, 1.0}, 1, 0.12, 555);
  auto broken = false;
  auto kernel = [&](const vector<double>& u, int& pixel, vec3f& rgb) {
    if (broken) {
      rgb = {std::numeric_limits<float>::infinity(), 0, 0};
      pixel = 0;
      return;
    }
    base(u, pixel, rgb);
  };

  auto engine = smc_engine{p, smc_kernel_fn{kernel}};
  TASK_CHECK(engine.advance() == smc_status::level_completed);  // level 0
  auto evals = engine.evaluations();
  auto snap0 = engine.snapshot();

  broken = true;  // the next (final) level must fail inside an MH proposal
  auto threw = false;
  try {
    engine.advance();
  } catch (const std::runtime_error&) {
    threw = true;
  }
  TASK_CHECK(threw);
  TASK_CHECK(engine.current_level() == 0);
  TASK_CHECK(engine.completed_populations() == 0);
  TASK_CHECK(engine.evaluations() == evals);  // no half-level counters
  for (auto& c : engine.last_contribution())
    TASK_CHECK(c.x == 0 && c.y == 0 && c.z == 0);
  TASK_CHECK(engine.snapshot().level == snap0.level);

  // repair and finish: staging gives the same decisions as a clean run
  broken = false;
  TASK_CHECK(engine.advance() == smc_status::level_completed);       // level 1
  TASK_CHECK(engine.advance() == smc_status::population_completed);  // level 2
  auto ref = smc_engine{p, smc_kernel_fn{base}};
  TASK_CHECK(ref.advance() == smc_status::level_completed);
  TASK_CHECK(ref.advance() == smc_status::level_completed);
  TASK_CHECK(ref.advance() == smc_status::population_completed);
  for (auto i = 0; i < p.population; i++)
    TASK_CHECK(engine.snapshot().particles[i].u ==
               ref.snapshot().particles[i].u);

  // the same rollback guarantee applies to an out-of-range pixel
  auto oor = [&](const vector<double>& u, int& pixel, vec3f& rgb) {
    pixel = base.W * base.H + 7;  // always invalid
    rgb = {1, 1, 1};
  };
  auto bad2 = smc_engine{p, smc_kernel_fn{oor}};
  threw = false;
  try {
    bad2.advance();
  } catch (const std::runtime_error&) {
    threw = true;
  }
  TASK_CHECK(threw);
  TASK_CHECK(bad2.current_level() == -1);
  TASK_CHECK(bad2.completed_populations() == 0);
  TASK_CHECK(bad2.evaluations() == 0);
  return 0;
}

// Per-proposal storage may be capped, but the aggregate counts stay complete
// and the capped run makes identical random decisions to an uncapped one.
int film_proposal_cap() {
  auto k = piece_kernel{};
  auto capped = make_params(k.W, k.H, 64, k.bounces,
      vector<double>{0.0, 0.4, 1.0}, 3, 0.15, 606);
  capped.max_proposal_records = 20;
  auto full = capped;
  full.max_proposal_records = 100000;

  auto a = smc_engine{capped, smc_kernel_fn{k}};
  auto b = smc_engine{full, smc_kernel_fn{k}};
  while (true) {
    auto sa = a.advance();
    auto sb = b.advance();
    TASK_CHECK(sa == sb);
    auto expected_total = 64 * 3;
    TASK_CHECK(a.snapshot().proposals_total == expected_total);
    TASK_CHECK((int)a.snapshot().proposals.size() == 20);
    TASK_CHECK(a.snapshot().proposals_stored == 20);
    TASK_CHECK(b.snapshot().proposals_total == expected_total);
    TASK_CHECK((int)b.snapshot().proposals.size() == expected_total);
    TASK_CHECK(a.snapshot().accepted_total == b.snapshot().accepted_total);
    for (auto i = 0; i < 64; i++)
      TASK_CHECK(a.snapshot().particles[i].u ==
                 b.snapshot().particles[i].u);
    if (sa == smc_status::population_completed) break;
  }
  // a zero cap stores nothing while the counts remain complete
  auto none = capped;
  none.max_proposal_records = 0;
  auto c = smc_engine{none, smc_kernel_fn{k}};
  TASK_CHECK(c.advance() == smc_status::level_completed);
  TASK_CHECK(c.snapshot().proposals.empty());
  TASK_CHECK(c.snapshot().proposals_total == 64 * 3);
  return 0;
}

}  // namespace
namespace {

// Scene with two diffuse bounces available, a roughness-0 mirror, a small area
// light and an occluding box.
scene_data make_smc_room() {
  auto scene = scene_data{};
  auto& cam = scene.cameras.emplace_back();
  cam.frame = frame3f{{1, 0, 0}, {0, 1, 0}, {0, 0, 1}, {0, 1.1f, 3.9f}};
  cam.lens = 0.035f;
  cam.film = 0.024f;
  cam.aspect = 1;
  cam.focus = 3.9f;

  auto add_mat = [&](vec3f color, vec3f emission = {0, 0, 0},
                     material_type type = material_type::matte) {
    auto& m = scene.materials.emplace_back();
    m.color = color;
    m.emission = emission;
    m.type = type;
    m.roughness = type == material_type::reflective ? 0.0f : 1.0f;
    return (int)scene.materials.size() - 1;
  };
  auto wall_mat = add_mat({0.7f, 0.7f, 0.7f});
  auto floor_mat = add_mat({0.6f, 0.55f, 0.5f});
  auto mirror_mat = add_mat({0.95f, 0.95f, 0.95f}, {0, 0, 0},
      material_type::reflective);
  auto box_mat = add_mat({0.55f, 0.3f, 0.2f});
  auto light_mat = add_mat({0, 0, 0}, {18, 14, 6});

  auto add_quad = [&](array<vec3f, 4> p, int mat) {
    auto& s = scene.shapes.emplace_back();
    s.positions = {p[0], p[1], p[2], p[3]};
    s.triangles = {{0, 1, 2}, {2, 3, 0}};
    auto& in = scene.instances.emplace_back();
    in.shape = (int)scene.shapes.size() - 1;
    in.material = mat;
  };
  // room shell
  add_quad({vec3f{-2, 0, 2}, {2, 0, 2}, {2, 0, -2}, {-2, 0, -2}}, floor_mat);
  add_quad({vec3f{-2, 2.4f, -2}, {2, 2.4f, -2}, {2, 2.4f, 2},
               {-2, 2.4f, 2}}, wall_mat);
  add_quad({vec3f{-2, 0, -2}, {2, 0, -2}, {2, 2.4f, -2}, {-2, 2.4f, -2}},
      wall_mat);
  add_quad({vec3f{2, 0, -2}, {2, 0, 2}, {2, 2.4f, 2}, {2, 2.4f, -2}},
      wall_mat);
  add_quad({vec3f{-2, 0, 2}, {-2, 0, -2}, {-2, 2.4f, -2}, {-2, 2.4f, 2}},
      wall_mat);

  // small area light in the ceiling (about 2.5% of the ceiling area)
  add_quad({vec3f{-0.32f, 2.39f, 0.32f}, {-0.32f, 2.39f, -0.32f},
               {0.32f, 2.39f, -0.32f}, {0.32f, 2.39f, 0.32f}}, light_mat);

  // mirror panel on the back wall
  add_quad({vec3f{-0.8f, 0.4f, -1.98f}, {0.8f, 0.4f, -1.98f},
               {0.8f, 1.7f, -1.98f}, {-0.8f, 1.7f, -1.98f}}, mirror_mat);

  // occluding box between the light and the back of the room
  auto& box = scene.shapes.emplace_back();
  box.positions = {{0.2f, 0, 0.1f}, {0.8f, 0, 0.1f}, {0.8f, 0, -0.4f},
      {0.2f, 0, -0.4f}, {0.2f, 0.9f, 0.1f}, {0.8f, 0.9f, 0.1f},
      {0.8f, 0.9f, -0.4f}, {0.2f, 0.9f, -0.4f}};
  box.triangles = {{0, 1, 2}, {2, 3, 0}, {4, 5, 6}, {6, 7, 4}, {0, 1, 5},
      {5, 4, 0}, {1, 2, 6}, {6, 5, 1}, {2, 3, 7}, {7, 6, 2}, {3, 0, 4},
      {4, 7, 3}};
  auto& bin = scene.instances.emplace_back();
  bin.shape = (int)scene.shapes.size() - 1;
  bin.material = box_mat;
  return scene;
}

// Determinism and real use of camera / BVH / materials / emissive surfaces.
int transport_determinism() {
  auto scene = make_smc_room();
  smc_validate_scene(scene, 0);
  auto p = smc_render_params{};
  p.width = 16;
  p.height = 16;
  p.population = 32;
  p.max_bounces = 4;
  p.epsilon = 1e-3;
  p.betas = {0, 0.5, 1};
  p.moves = 1;
  p.mutation_width = 0.1;
  p.seed = 5;
  auto renderer = SMCRenderer{scene, p};
  auto bvh = make_scene_bvh(scene, false, true);
  auto dims = smc_dimensions(p.max_bounces);
  auto u = vector<double>(dims);
  auto rng = make_rng(42, 1);
  for (auto& x : u) x = rand1f(rng);
  auto px1 = -1, px2 = -2;
  auto f1 = smc_eval_path(scene, bvh, 0, p.width, p.height, p.max_bounces, u,
      px1);
  auto f2 = smc_eval_path(scene, bvh, 0, p.width, p.height, p.max_bounces, u,
      px2);
  TASK_CHECK(px1 == px2 && f1 == f2);
  TASK_CHECK(px1 >= 0 && px1 < p.width * p.height);
  for (auto c : std::array<float, 3>{f1.x, f1.y, f1.z})
    TASK_CHECK(std::isfinite(c) && c >= 0);

  // the full production run finishes every level and submits once
  while (renderer.advance() == smc_status::level_completed) {}
  TASK_CHECK(renderer.completed_populations() == 1);
  TASK_CHECK(renderer.path_evaluations() > 0);
  auto img = renderer.image();
  auto nz = 0;
  auto total = 0.0;
  for (auto& c : img) {
    TASK_CHECK(std::isfinite(c.x) && std::isfinite(c.y) && c.x >= 0);
    nz += (c.x + c.y + c.z) > 0;
    total += c.x + c.y + c.z;
  }
  TASK_CHECK(nz > 0 && total > 0);
  return 0;
}

// Uniform finite-depth reference using the same deterministic path kernel.
static vector<vec3f> uniform_reference(const scene_data& scene,
    const scene_bvh& bvh, const smc_render_params& p, int samples,
    uint64_t seed) {
  auto acc = vector<vec3f>(p.width * p.height, vec3f{0, 0, 0});
  auto rng = make_rng(seed, 11);
  auto dims = smc_dimensions(p.max_bounces);
  auto npix = (double)p.width * p.height;
  for (auto s = 0; s < samples; s++) {
    auto u = vector<double>(dims);
    for (auto& x : u) x = rand1f(rng);
    auto px = 0;
    auto f = smc_eval_path(scene, bvh, 0, p.width, p.height, p.max_bounces, u,
        px);
    acc[px] += vec3f{(float)npix, (float)npix, (float)npix} * f;
  }
  for (auto& c : acc) c /= (float)samples;
  return acc;
}

// Eight independent batches compared on region means, standard errors and
// spatial distribution against the independent uniform path sampler.
int transport_batches() {
  auto scene = make_smc_room();
  const auto W = 24, H = 24, batches = 8, pops_per_batch = 8;
  const auto uniform_samples = 8192;
  auto p = smc_render_params{};
  p.width = W;
  p.height = H;
  p.population = 256;
  p.max_bounces = 4;
  p.epsilon = 0.02;
  p.betas = {0, 0.125, 0.25, 0.375, 0.5, 0.625, 0.75, 0.875, 1};
  p.moves = 4;
  p.mutation_width = 0.1;
  auto bvh = make_scene_bvh(scene, false, true);

  // 3x3 regions
  const auto R = 3;
  auto region_pixels = [&](int rx, int ry) {
    vector<int> ids;
    for (auto y = ry * H / R; y < (ry + 1) * H / R; y++)
      for (auto x = rx * W / R; x < (rx + 1) * W / R; x++)
        ids.push_back(y * W + x);
    return ids;
  };
  auto region_mean = [&](const vector<vec3f>& img, const vector<int>& ids) {
    auto s = 0.0;
    for (auto id : ids) s += (double)img[id].x + img[id].y + img[id].z;
    return s / (3.0 * ids.size());
  };

  auto smc_batch = vector<vector<double>>(batches);
  auto uni_batch = vector<vector<double>>(batches);
  auto smc_total = vector<double>(batches, 0);
  auto uni_total = vector<double>(batches, 0);
  auto smc_paths = 0, uni_paths = 0;
  for (auto b = 0; b < batches; b++) {
    // SMC batch: two independent populations
    auto p2 = p;
    p2.seed = 9000 + (uint64_t)b;
    auto renderer = SMCRenderer{scene, p2};
    auto sum = vector<vec3f>(W * H, vec3f{0, 0, 0});
    for (auto q2 = 0; q2 < pops_per_batch; q2++) {
      while (renderer.advance() == smc_status::level_completed) {}
      auto& e = renderer.snapshot().final_contribution;
      for (auto i = 0; i < W * H; i++) sum[i] += e[i];
    }
    for (auto& c : sum) c /= (float)pops_per_batch;
    smc_paths += (int)renderer.path_evaluations();

    auto ref = uniform_reference(
        scene, bvh, p, uniform_samples, 12000 + (uint64_t)b);
    uni_paths += uniform_samples;

    smc_batch[b].resize(R * R);
    uni_batch[b].resize(R * R);
    for (auto ry = 0; ry < R; ry++)
      for (auto rx = 0; rx < R; rx++) {
        auto ids = region_pixels(rx, ry);
        smc_batch[b][ry * R + rx] = region_mean(sum, ids);
        uni_batch[b][ry * R + rx] = region_mean(ref, ids);
        smc_total[b] += smc_batch[b][ry * R + rx];
        uni_total[b] += uni_batch[b][ry * R + rx];
      }
  }

  auto failures = 0;
  std::printf("transport region comparison (tolerance %.1f SE):\n", TOL_SE);
  for (auto r = 0; r < R * R; r++) {
    auto ms = 0.0, mu = 0.0;
    for (auto b = 0; b < batches; b++) {
      ms += smc_batch[b][r];
      mu += uni_batch[b][r];
    }
    ms /= batches;
    mu /= batches;
    auto vs = 0.0, vu = 0.0;
    for (auto b = 0; b < batches; b++) {
      vs += (smc_batch[b][r] - ms) * (smc_batch[b][r] - ms);
      vu += (uni_batch[b][r] - mu) * (uni_batch[b][r] - mu);
    }
    vs /= (batches - 1);
    vu /= (batches - 1);
    auto se = std::sqrt((vs + vu) / batches);
    auto err = std::fabs(ms - mu);
    auto tol = TOL_SE * se;
    std::printf("  region %d: smc=%.5f uniform=%.5f err=%.5f se=%.5f "
                "tol=%.5f\n",
        r, ms, mu, err, se, tol);
    if (!(err <= tol)) failures++;
    // hard relative guard against gross normalization errors
    if (mu > 0.05)
      TASK_CHECK(std::fabs(ms - mu) / mu < TOL_HARD_REL);
  }
  TASK_CHECK(failures == 0);

  // spatial distribution: per-batch normalized region profiles, compared with
  // a predeclared standard-error tolerance across the independent batches
  auto prof_diffs = vector<vector<double>>(batches,
      vector<double>(R * R, 0.0));
  auto l1 = 0.0;
  for (auto b = 0; b < batches; b++) {
    for (auto r = 0; r < R * R; r++) {
      auto ps = smc_batch[b][r] / smc_total[b];
      auto pu = uni_batch[b][r] / uni_total[b];
      prof_diffs[b][r] = ps - pu;
    }
  }
  for (auto r = 0; r < R * R; r++) {
    auto md = 0.0;
    for (auto b = 0; b < batches; b++) md += prof_diffs[b][r];
    md /= batches;
    auto vd = 0.0;
    for (auto b = 0; b < batches; b++)
      vd += (prof_diffs[b][r] - md) * (prof_diffs[b][r] - md);
    vd /= (batches - 1);
    auto se = std::sqrt(vd / batches);
    TASK_CHECK(std::fabs(md) <= TOL_SE * se);
    l1 += std::fabs(md);
  }
  TASK_CHECK(l1 < 0.15);  // overall L1 distance of the region profiles
  std::printf("transport samples: smc_paths=%d uniform_paths=%d batches=%d "
              "profile_l1=%.4f\n",
      smc_paths, uni_paths, batches, l1);
  return 0;
}

// Constant environment over a matte plane: analytic albedo * L.
int transport_environment_plane() {
  auto scene = scene_data{};
  auto& cam = scene.cameras.emplace_back();
  // looking straight down at the plane
  cam.frame = frame3f{{1, 0, 0}, {0, 0, -1}, {0, 1, 0}, {0, 1, 0}};
  cam.lens = 0.035f;
  cam.film = 0.024f;
  cam.aspect = 1;
  cam.focus = 1;
  auto& m = scene.materials.emplace_back();
  m.color = {0.6f, 0.5f, 0.4f};
  m.roughness = 1;
  auto& s = scene.shapes.emplace_back();
  s.positions = {{-200, 0, -200}, {200, 0, -200}, {200, 0, 200},
      {-200, 0, 200}};
  s.triangles = {{0, 1, 2}, {2, 3, 0}};
  auto& in = scene.instances.emplace_back();
  in.shape = 0;
  in.material = 0;
  auto& env = scene.environments.emplace_back();
  env.emission = {0.7f, 0.8f, 0.9f};
  smc_validate_scene(scene, 0);

  const auto W = 12, H = 12;
  auto p = smc_render_params{};
  p.width = W;
  p.height = H;
  p.population = 256;
  p.max_bounces = 3;
  p.epsilon = 1e-3;
  p.betas = {0, 0.4, 1};
  p.moves = 1;
  p.mutation_width = 0.1;
  p.seed = 17;
  auto renderer = SMCRenderer{scene, p};
  const auto npop = 6;
  auto acc = vector<vec3f>(W * H, vec3f{0, 0, 0});
  for (auto b = 0; b < npop; b++) {
    while (renderer.advance() == smc_status::level_completed) {}
    auto e = renderer.snapshot().final_contribution;
    for (auto i = 0; i < W * H; i++) acc[i] += e[i];
  }
  for (auto& c : acc) c /= (float)npop;

  auto bvh = make_scene_bvh(scene, false, true);
  auto ref = uniform_reference(scene, bvh, p, 4096, 4242);

  // central 4x4 region: every ray hits the plane and bounces into the env
  auto analytic = vec3f{m.color.x * env.emission.x,
      m.color.y * env.emission.y, m.color.z * env.emission.z};
  auto smc_mean = vec3f{0, 0, 0}, uni_mean = vec3f{0, 0, 0};
  auto count = 0;
  for (auto y = 4; y < 8; y++)
    for (auto x = 4; x < 8; x++) {
      smc_mean += acc[y * W + x];
      uni_mean += ref[y * W + x];
      count++;
    }
  smc_mean /= (float)count;
  uni_mean /= (float)count;
  std::printf("env-plane analytic=(%.4f %.4f %.4f) smc=(%.4f %.4f %.4f) "
              "uniform=(%.4f %.4f %.4f)\n",
      analytic.x, analytic.y, analytic.z, smc_mean.x, smc_mean.y, smc_mean.z,
      uni_mean.x, uni_mean.y, uni_mean.z);
  for (auto ch = 0; ch < 3; ch++) {
    auto a = ch == 0 ? analytic.x : ch == 1 ? analytic.y : analytic.z;
    auto q2 = ch == 0 ? smc_mean.x : ch == 1 ? smc_mean.y : smc_mean.z;
    auto u = ch == 0 ? uni_mean.x : ch == 1 ? uni_mean.y : uni_mean.z;
    TASK_CHECK(std::fabs(q2 - a) < 0.1 * a);
    TASK_CHECK(std::fabs(u - a) < 0.1 * a);
  }
  return 0;
}

// Lightless scene: all paths are black and every level is safe.
int transport_black() {
  auto scene = make_smc_room();
  for (auto& m : scene.materials) m.emission = {0, 0, 0};
  auto p = smc_render_params{};
  p.width = 8;
  p.height = 8;
  p.population = 64;
  p.max_bounces = 3;
  p.epsilon = 1e-4;
  p.betas = {0, 0.5, 1};
  p.moves = 2;
  p.mutation_width = 0.2;
  p.seed = 3;
  auto renderer = SMCRenderer{scene, p};
  while (renderer.advance() == smc_status::level_completed) {}
  for (auto& c : renderer.image())
    TASK_CHECK(c.x == 0 && c.y == 0 && c.z == 0);
  TASK_CHECK(renderer.completed_populations() == 1);
  return 0;
}

}  // namespace

// =============================================================================
// REGISTRATION
// =============================================================================
extern const struct task_case task_cases[] = {
    {"bridge", "partition", bridge_partition},
    {"bridge", "many_populations", bridge_many_populations},
    {"bridge", "two_pixels_same_brightness", bridge_two_pixels_same_brightness},
    {"bridge", "all_black", bridge_all_black},
    {"mutation", "detailed_balance", mutation_detailed_balance},
    {"mutation", "stationarity", mutation_stationarity},
    {"mutation", "reject_restore", mutation_reject_restore},
    {"mutation", "zero_moves", mutation_zero_moves},
    {"film", "submit_once", film_submit_once},
    {"film", "wh_normalization", film_wh_normalization},
    {"film", "population_average", film_population_average},
    {"film", "failure_retry", film_failure_retry},
    {"film", "snapshot_and_isolation", film_snapshot_and_isolation},
    {"film", "early_termination", film_early_termination},
    {"film", "invalid_options", film_invalid_options},
    {"film", "diagnostics_off", film_diagnostics_off},
    {"film", "range_failure", film_range_failure},
    {"film", "proposal_cap", film_proposal_cap},
    {"transport", "determinism", transport_determinism},
    {"transport", "batches", transport_batches},
    {"transport", "environment_plane", transport_environment_plane},
    {"transport", "black", transport_black},
};
const size_t task_case_count =
    sizeof(task_cases) / sizeof(task_cases[0]);
