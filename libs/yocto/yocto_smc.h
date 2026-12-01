//
// # Yocto/SMC: Sequential Monte Carlo (annealed particle) transport
//
// Yocto/SMC implements an off-screen light transport estimator based on
// sequential Monte Carlo over the unit hypercube of primary sample vectors.
// A population of full light paths starts from uniform primary samples and is
// annealed, one temperature level per `advance()` call, toward the bright-path
// target h(u)^beta with h = epsilon + luminance. Each level performs
// incremental importance weighting, a partition-ratio estimate, a multinomial
// resampling that copies whole particle states, and a wrapping symmetric
// Metropolis random walk that leaves the current target invariant.
//
// The module is split in two layers:
// - a generic kernel (`smc_advance_level`) that only depends on a deterministic
//   user supplied mapping from a primary sample vector to a pixel and linear
//   RGB, and is callable on its own;
// - the production `SMCRenderer`, which drives the generic kernel with a real
//   Yocto scene path evaluator using the camera, the scene BVH, the materials
//   and the emissive environment.
//
// LICENSE:
//
// Copyright (c) 2016 -- 2022 Fabio Pellacini
//
// Permission is hereby granted, free of charge, to any person obtaining a copy
// of this software and associated documentation files (the "Software"), to deal
// in the Software without restriction, including without limitation the rights
// to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
// copies of the Software, and to permit persons to whom the Software is
// furnished to do so, subject to the following conditions:
//
// The above copyright notice and this permission notice shall be included in
// all copies or substantial portions of the Software.
//
// THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
// IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
// FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
// AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
// LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
// OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
// SOFTWARE.
//
//

#ifndef _YOCTO_SMC_H_
#define _YOCTO_SMC_H_

// -----------------------------------------------------------------------------
// INCLUDES
// -----------------------------------------------------------------------------

#include <cstdint>
#include <functional>
#include <stdexcept>
#include <string>
#include <vector>

#include "yocto_image.h"
#include "yocto_math.h"
#include "yocto_sampling.h"
#include "yocto_scene.h"
#include "yocto_trace.h"

// -----------------------------------------------------------------------------
// USING DIRECTIVES
// -----------------------------------------------------------------------------
namespace yocto {

using std::function;
using std::invalid_argument;
using std::runtime_error;
using std::string;
using std::vector;

}  // namespace yocto

// -----------------------------------------------------------------------------
// CORE SMC TYPES
// -----------------------------------------------------------------------------
namespace yocto {

// Deterministic particle: a full primary sample vector and the complete result
// of evaluating it. Pixel, RGB and luminance always travel together; they are
// never reassembled from different ancestors.
struct smc_particle {
  vector<double> u     = {};  // primary sample vector, D components in [0,1)
  int            pixel = -1;  // flattened pixel index
  vec3f          rgb   = {0, 0, 0};  // linear, nonnegative, finite F(u)
  double         h     = 0;          // epsilon + luminance(rgb)
};

// One Metropolis proposal record. Storage of these records may be capped per
// level, while the aggregate proposal/acceptance counts are always complete.
struct smc_proposal {
  int            particle      = -1;  // particle index within the level
  int            move          = -1;  // move index within the level
  vector<double> u_old         = {};
  vector<double> u_new         = {};
  double         log_target_old = 0;
  double         log_target_new = 0;
  bool           accepted      = false;
};

// Immutable, data-owning diagnostic snapshot of one completed temperature
// level. A copy stays valid and unchanged across subsequent advances.
struct smc_snapshot {
  // level bookkeeping
  int    level       = -1;  // index of the completed level (target beta index)
  double beta_old    = 0;
  double beta_new    = 0;
  int    population  = 0;   // population (round) index, zero based

  // population before the level and the incremental weights computed on it
  vector<smc_particle> before          = {};
  vector<double>       inc_log_weights = {};  // one log G_t per particle
  double               log_partition_ratio = 0;  // log Z_t / Z_{t-1}
  double               log_partition_total = 0;  // cumulative log Z estimate

  // resampling: ancestor[i] is the index, in `before`, of the whole particle
  // copied into slot i; after_resample holds the copied particle states
  vector<int>          ancestors       = {};
  vector<smc_particle> after_resample  = {};

  // Metropolis moves (storage may be capped; counts below are complete)
  vector<smc_proposal> proposals          = {};
  int                  proposals_total    = 0;
  int                  proposals_stored   = 0;
  int                  accepted_total     = 0;

  // population at the end of the level (after the Metropolis moves)
  vector<smc_particle> particles       = {};

  // nonzero only on the final level of a population: the per-pixel linear RGB
  // contribution of this single population, already scaled by W * H
  vector<vec3f>        final_contribution = {};
  bool                 submitted          = false;

  // number of deterministic kernel evaluations consumed by this level
  uint64_t             level_evaluations = 0;
  // cumulative kernel evaluations since the renderer/engine was created
  uint64_t             total_evaluations = 0;
};

// Outcome of an advance call.
enum struct smc_status {
  level_completed,       // a temperature level was completed, film untouched
  population_completed,  // final level done; the population was submitted once
};

// Generic options. The production renderer uses the same fields.
struct smc_params {
  int            width          = 0;       // film width W > 0
  int            height         = 0;       // film height H > 0
  int            population     = 0;       // particles N > 0
  int            max_bounces    = 1;       // path events, in [1,32]
  double         epsilon        = 0;       // > 0 and finite
  vector<double> betas          = {};      // strictly increasing, first 0 last 1
  int            moves          = 0;       // MH moves per level, in [0,64]
  double         mutation_width = 0;      // in (0,0.5]
  uint64_t       seed           = 712367;
  // when false, per-proposal records are not stored (no RNG is saved either)
  bool           diagnostics    = true;
  // maximum number of full proposal records kept per level
  int            max_proposal_records = 4096;
};

// Deterministic kernel: map a primary sample vector to a pixel and linear RGB.
// It must be a pure function of `u` (no hidden RNG) and return finite,
// nonnegative RGB together with a pixel in [0, W*H). The engine validates the
// result and fails the level atomically if the contract is violated.
using smc_kernel_fn = function<void(
    const vector<double>& u, int& pixel, vec3f& rgb)>;

// Primary sample vector dimensionality: 4 camera/lens dims plus 3 dims per
// bounce (one material branch dim and two direction dims).
inline int smc_dimensions(int max_bounces) {
  return 4 + 3 * max_bounces;
}

// Validate generic options, throwing invalid_argument on the first violation.
void smc_validate_params(const smc_params& params);

// Fractional part in [0,1), the wrapping used by the Metropolis random walk.
double smc_wrap1(double x);

// Deterministic wrapping proposal: each dimension independently receives an
// additive Uniform[-width, width] perturbation wrapped modulo 1. `draws` holds
// one uniform draw in [0,1) per dimension. Exposed so transition kernels can
// be enumerated independently in tests.
vector<double> smc_wrap_proposal(const vector<double>& u,
    const vector<double>& draws, double width);

// Metropolis acceptance probability for a symmetric proposal, computed from
// the log targets. Exposed for independent kernel enumeration.
double smc_accept_prob(double log_target_old, double log_target_new);

// Log-sum-exp over a nonempty range of log weights.
double smc_log_sum_exp(const vector<double>& log_weights);

// Standalone particle advance kernel: runs exactly one temperature level,
// taking the `before` population (already evaluated by the caller) from
// beta_old to beta_new. All results are written through the output arguments;
// the function owns no persistent state and only consumes randomness through
// `rng`. Throws runtime_error (without touching `rng` ordering requirements of
// the caller, which is responsible for rollback) if the kernel returns a
// non-finite/negative RGB or an out-of-range pixel.
struct smc_level_output {
  vector<smc_particle> particles          = {};
  vector<int>          ancestors          = {};
  vector<smc_particle> after_resample     = {};
  vector<double>       inc_log_weights    = {};
  vector<smc_proposal> proposals          = {};
  int                  proposals_total    = 0;
  int                  accepted_total     = 0;
  double               log_partition_ratio = 0;
  uint64_t             evaluations        = 0;
};

void smc_advance_level(const smc_params& params, const smc_kernel_fn& kernel,
    rng_state& rng, int level, double beta_old, double beta_new,
    const vector<smc_particle>& before, double log_partition_total,
    smc_level_output& output);

// Generic, stateful SMC engine over a user supplied deterministic kernel.
// Each instance owns its random stream and all particle state; instances do
// not share mutable state.
class smc_engine {
 public:
  smc_engine(const smc_params& params, smc_kernel_fn kernel);

  // Advance exactly one temperature level. A failed level (bad kernel result)
  // throws and leaves the engine, the film-side data and the random state
  // exactly as they were before the call, so a repaired kernel retries with
  // the same random decisions.
  smc_status advance();

  // read-only observations
  int                 completed_populations() const { return _completed; }
  int                 current_level() const { return _level; }
  int                 dimensions() const { return smc_dimensions(_params.max_bounces); }
  const smc_params&   params() const { return _params; }
  const smc_particle& particle(int i) const { return _particles[i]; }
  const vector<smc_particle>& particles() const { return _particles; }
  const smc_snapshot& snapshot() const { return _snapshot; }
  double              log_partition() const { return _log_z; }
  uint64_t            evaluations() const { return _evaluations; }
  const vector<vec3f>& last_contribution() const { return _last_contribution; }

 private:
  smc_params          _params;
  smc_kernel_fn       _kernel;
  rng_state           _rng        = {};
  int                 _level      = -1;  // last completed level, -1 at start
  int                 _completed  = 0;
  vector<smc_particle> _particles = {};
  vector<vec3f>       _last_contribution = {};
  double              _log_z      = 0;
  uint64_t            _evaluations = 0;
  smc_snapshot        _snapshot   = {};
};

}  // namespace yocto

// -----------------------------------------------------------------------------
// PRODUCTION SCENE PATH EVALUATION
// -----------------------------------------------------------------------------
namespace yocto {

// Options for the production renderer. The scene is referenced, not copied:
// the caller owns it and must keep it alive and unmodified for the whole
// lifetime of the SMCRenderer. The renderer freezes its own BVH at
// construction; rebuilding a renderer clears every accumulated result.
struct smc_render_params : smc_params {
  int camera = 0;
};

// Deterministic finite-depth naive-style physical path for one primary sample
// vector. Uses the real camera, the scene BVH, the material BSDFs, emissive
// hits and the constant environment. The same vector always produces the same
// pixel and RGB; no RNG state is consumed. Bounces are capped at max_bounces,
// there is no Russian roulette and no explicit light selection. The three
// dims reserved per bounce are always owned by that bounce, even when a
// specular reflection does not read them.
vec3f smc_eval_path(const scene_data& scene, const scene_bvh& bvh, int camera,
    int width, int height, int max_bounces, const vector<double>& u,
    int& pixel);

// Validate a scene against the supported measure, throwing invalid_argument
// with a descriptive message on the first violation. Existing trace interfaces
// are not restricted by this; only the SMC renderer is.
void smc_validate_scene(const scene_data& scene, int camera);

// Production SMC renderer with independent state. Constructing it builds and
// owns the BVH. Throws invalid_argument on illegal options or scenes.
class SMCRenderer {
 public:
  SMCRenderer(const scene_data& scene, const smc_render_params& params);
  ~SMCRenderer();
  SMCRenderer(const SMCRenderer&)            = delete;
  SMCRenderer& operator=(const SMCRenderer&) = delete;

  // One temperature level per call; the film changes only when the final
  // level of a population completes, and then exactly once.
  smc_status advance();

  // observations
  int               width() const;
  int               height() const;
  int               completed_populations() const;
  int               current_level() const;
  uint64_t          path_evaluations() const;
  const smc_snapshot& snapshot() const;
  const smc_render_params& params() const;

  // Film as the arithmetic mean, over completed populations, of unbiased
  // per-population estimates, in linear RGB scaled by W * H. Returns zeros
  // until the first population completes.
  vector<vec3f>     image() const;
  image_data        image_data_rgb() const;

 private:
  struct impl;
  impl* _impl;
};

}  // namespace yocto

#endif
