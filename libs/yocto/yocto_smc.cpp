//
// # Yocto/SMC: Sequential Monte Carlo (annealed particle) transport
//
// See yocto_smc.h for the measure and the public interface.
//
// Unbiased normalization derivation (also summarized in the README):
//
// The primary sample space is the unit cube C = [0,1)^D with the uniform
// measure du. A deterministic path kernel maps u -> (p(u), F(u)) where p(u)
// is a pixel and F(u) is linear RGB. The pixel image is
//
//   I_p = W H integral_C 1[p(u) = p] F(u) du.
//
// Targets are gamma_t(u) = h(u)^beta_t with h = epsilon + luminance(F(u)),
// Z_t = integral gamma_t du and Z_0 = 1 because beta_0 = 0. At level t the
// incremental log weights G_t = (beta_t - beta_{t-1}) log h give the unbiased
// ratio estimate r_t = (1/N) sum_i G_t(u_i), so Z_T is estimated by the
// product of the r_t (tracked in log space). After multinomial resampling and
// the target-preserving Metropolis moves, the end particles are approximately
// distributed as gamma_T/Z_T. The self-normalized final estimator multiplies
// the estimated normalizing constant back:
//
//   I_p ~= Z_hat_T * (W H / N) sum_i 1[p_i = p] F(u_i) / h(u_i)^beta_T.
//
// Every factor is explicit; there is no unweighted final average and no
// external exposure calibration.
//
//

#include "yocto_smc.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <numeric>

#include "yocto_bvh.h"
#include "yocto_geometry.h"
#include "yocto_shading.h"

// -----------------------------------------------------------------------------
// HELPERS
// -----------------------------------------------------------------------------
namespace yocto {

static inline bool finite_positive(double x) {
  return std::isfinite(x) && x > 0;
}

double smc_wrap1(double x) {
  x = std::fmod(x, 1.0);
  if (x < 0) x += 1.0;
  return x;
}

double smc_log_sum_exp(const vector<double>& log_weights) {
  auto m = -std::numeric_limits<double>::infinity();
  for (auto g : log_weights) m = std::max(m, g);
  if (!std::isfinite(m)) return m;
  auto s = 0.0;
  for (auto g : log_weights) s += std::exp(g - m);
  return m + std::log(s);
}

double smc_accept_prob(double log_target_old, double log_target_new) {
  if (!std::isfinite(log_target_new)) return 0;
  if (!std::isfinite(log_target_old)) return 1;
  return std::min(1.0, std::exp(log_target_new - log_target_old));
}

vector<double> smc_wrap_proposal(const vector<double>& u,
    const vector<double>& draws, double width) {
  auto v = u;
  for (auto i = (size_t)0; i < v.size(); i++)
    v[i] = smc_wrap1(v[i] + (2.0 * draws[i] - 1.0) * width);
  return v;
}

// Rec.709 luma weights mandated by the contract.
static inline double smc_luminance(const vec3f& rgb) {
  return 0.2126 * (double)rgb.x + 0.7152 * (double)rgb.y +
         0.0722 * (double)rgb.z;
}

static inline double smc_log_target(double beta, double h) {
  return beta * std::log(h);
}

void smc_validate_params(const smc_params& params) {
  if (params.width <= 0 || params.height <= 0)
    throw invalid_argument{"smc: width and height must be positive"};
  if (params.population <= 0)
    throw invalid_argument{"smc: population must be positive"};
  if (params.max_bounces < 1 || params.max_bounces > 32)
    throw invalid_argument{"smc: max_bounces must be in [1,32]"};
  if (!finite_positive(params.epsilon))
    throw invalid_argument{"smc: epsilon must be finite and strictly positive"};
  if (params.betas.size() < 2)
    throw invalid_argument{"smc: at least two temperatures are required"};
  if (params.betas.front() != 0.0 || params.betas.back() != 1.0)
    throw invalid_argument{"smc: betas must start at 0 and end at 1"};
  for (auto i = (size_t)1; i < params.betas.size(); i++) {
    if (!std::isfinite(params.betas[i]) ||
        !(params.betas[i] > params.betas[i - 1]))
      throw invalid_argument{
          "smc: betas must be finite and strictly increasing"};
  }
  if (params.moves < 0 || params.moves > 64)
    throw invalid_argument{"smc: moves must be in [0,64]"};
  if (!(params.mutation_width > 0.0) || params.mutation_width > 0.5)
    throw invalid_argument{"smc: mutation_width must be in (0,0.5]"};
  if (params.max_proposal_records < 0)
    throw invalid_argument{"smc: max_proposal_records must be nonnegative"};
}

// Validate a kernel result, returning an error message or an empty string.
static string smc_check_kernel_result(
    const smc_params& params, int pixel, const vec3f& rgb) {
  if (pixel < 0 || pixel >= params.width * params.height)
    return "smc: kernel returned an out-of-range pixel";
  for (auto c : std::array<float, 3>{rgb.x, rgb.y, rgb.z}) {
    if (!std::isfinite(c) || c < 0)
      return "smc: kernel returned a non-finite or negative RGB component";
  }
  return {};
}

// Evaluate a particle through the deterministic kernel and fill its fields.
static smc_particle smc_evaluate(const smc_params& params,
    const smc_kernel_fn& kernel, const vector<double>& u, uint64_t& evals) {
  auto p = smc_particle{};
  p.u    = u;
  auto pixel = 0;
  auto rgb   = vec3f{};
  kernel(p.u, pixel, rgb);
  auto err = smc_check_kernel_result(params, pixel, rgb);
  if (!err.empty()) throw runtime_error{err};
  p.pixel = pixel;
  p.rgb   = rgb;
  p.h     = params.epsilon + smc_luminance(rgb);
  evals++;
  return p;
}

// One uniform primary sample vector consumed from `rng`.
static vector<double> smc_uniform_vector(int dims, rng_state& rng) {
  auto u = vector<double>(dims);
  for (auto& x : u) x = (double)rand1f(rng);
  return u;
}

// -----------------------------------------------------------------------------
// SINGLE LEVEL KERNEL
// -----------------------------------------------------------------------------
void smc_advance_level(const smc_params& params, const smc_kernel_fn& kernel,
    rng_state& rng, int level, double beta_old, double beta_new,
    const vector<smc_particle>& before, double log_partition_total,
    smc_level_output& output) {
  auto n      = params.population;
  auto dims   = smc_dimensions(params.max_bounces);
  auto dbeta  = beta_new - beta_old;
  (void)level;

  output = smc_level_output{};

  // --- incremental importance weights on the pre-level population ----------
  output.inc_log_weights.resize(n);
  for (auto i = 0; i < n; i++)
    output.inc_log_weights[i] = dbeta * std::log(before[i].h);

  // log partition ratio with the log-sum-exp trick
  auto log_mean = smc_log_sum_exp(output.inc_log_weights) -
                  std::log((double)n);
  output.log_partition_ratio = log_mean;
  if (!std::isfinite(log_partition_total + log_mean))
    throw runtime_error{"smc: partition estimate left the finite range"};

  // normalized resampling weights
  auto cdf = vector<double>(n);
  auto norm = smc_log_sum_exp(output.inc_log_weights);
  auto acc  = 0.0;
  for (auto i = 0; i < n; i++) {
    acc += std::exp(output.inc_log_weights[i] - norm);
    cdf[i] = acc;
  }
  // normalize explicitly to guard against rounding drift
  for (auto& c : cdf) c /= acc;

  // --- exactly N multinomial draws, copying whole particle states -----------
  output.ancestors.resize(n);
  output.after_resample.resize(n);
  for (auto i = 0; i < n; i++) {
    auto r = (double)rand1f(rng);
    auto a = int(std::upper_bound(cdf.begin(), cdf.end(), r) - cdf.begin());
    if (a >= n) a = n - 1;
    output.ancestors[i]      = a;
    output.after_resample[i] = before[a];  // vector, pixel, rgb and h together
  }

  // --- wrapping symmetric Metropolis random walk at the current target ------
  auto current = output.after_resample;
  output.proposals_total = 0;
  output.accepted_total  = 0;

  for (auto move = 0; move < params.moves; move++) {
    for (auto i = 0; i < n; i++) {
      // all draws are consumed even if the proposal is rejected, and whether
      // diagnostics are stored or not
      auto draws = vector<double>(dims);
      for (auto& d : draws) d = (double)rand1f(rng);
      auto u_old = current[i].u;
      auto u_prop = smc_wrap_proposal(u_old, draws, params.mutation_width);

      auto prop    = smc_evaluate(params, kernel, u_prop, output.evaluations);
      auto log_old = smc_log_target(beta_new, current[i].h);
      auto log_new = smc_log_target(beta_new, prop.h);
      auto alpha   = smc_accept_prob(log_old, log_new);
      auto accept  = (double)rand1f(rng) < alpha;

      output.proposals_total++;
      if (accept) {
        current[i] = prop;  // whole state replaced atomically
        output.accepted_total++;
      }
      if (params.diagnostics &&
          (int)output.proposals.size() < params.max_proposal_records) {
        auto& rec          = output.proposals.emplace_back();
        rec.particle       = i;
        rec.move           = move;
        rec.u_old          = u_old;
        rec.u_new          = u_prop;
        rec.log_target_old = log_old;
        rec.log_target_new = log_new;
        rec.accepted       = accept;
      }
    }
  }

  output.particles = std::move(current);
}

// -----------------------------------------------------------------------------
// GENERIC ENGINE
// -----------------------------------------------------------------------------
smc_engine::smc_engine(const smc_params& params, smc_kernel_fn kernel)
    : _params(params), _kernel(std::move(kernel)) {
  smc_validate_params(_params);
  if (!_kernel) throw invalid_argument{"smc: kernel must not be empty"};
  _log_z      = 0;
  _evaluations = 0;
  _last_contribution.assign(_params.width * _params.height, vec3f{0, 0, 0});
}

// Sample and evaluate a fresh uniform population. The random stream of each
// round is a deterministic function of the configured seed and the round
// number, so independent populations have independent identities and a failed
// round retries with the same decisions. Everything is staged through locals:
// a kernel failure commits nothing.
vector<smc_particle> smc_engine_init_population(const smc_params& params,
    const smc_kernel_fn& kernel, uint64_t seed, int round, rng_state& rng,
    uint64_t& evaluations) {
  rng = make_rng(seed,
      0x9e3779b97f4a7c15ull * (uint64_t)(round + 1) + 0x1234567ull);
  auto dims      = smc_dimensions(params.max_bounces);
  auto particles = vector<smc_particle>(params.population);
  auto staged    = uint64_t{0};
  for (auto i = 0; i < params.population; i++) {
    auto u = smc_uniform_vector(dims, rng);
    particles[i] = smc_evaluate(params, kernel, u, staged);
  }
  evaluations += staged;
  return particles;
}

smc_status smc_engine::advance() {
  // Stage everything through locals: a kernel failure cannot publish half a
  // temperature level, and the committed random stream is untouched.
  auto rng_copy = rng_state{};
  auto before   = vector<smc_particle>{};
  auto staged_evals = uint64_t{0};
  if (_level < 0) {
    // first advance of a round: a fresh independent uniform population
    before = smc_engine_init_population(_params, _kernel, _params.seed,
        _completed, rng_copy, staged_evals);
  } else {
    rng_copy = _rng;
    before   = _particles;
  }

  auto next_level = _level + 1;
  auto beta_prev  = next_level == 0 ? 0.0 : _params.betas[next_level - 1];
  auto beta_new   = _params.betas[next_level];

  // every population restarts the partition estimate at log Z_0 = 0
  auto log_z_in = (_level < 0) ? 0.0 : _log_z;
  auto out      = smc_level_output{};
  smc_advance_level(_params, _kernel, rng_copy, next_level, beta_prev,
      beta_new, before, log_z_in, out);
  auto log_z_new = log_z_in + out.log_partition_ratio;
  auto new_evals = _evaluations + staged_evals + out.evaluations;

  auto final_level = next_level == (int)_params.betas.size() - 1;
  auto contrib     = vector<vec3f>{};
  if (final_level) {
    // build the single-population film estimate entirely on staged data, so a
    // range failure still leaves every committed member untouched
    auto npix      = _params.width * _params.height;
    auto log_scale = log_z_new +
                     std::log((double)npix / (double)_params.population);
    if (!std::isfinite(log_scale))
      throw runtime_error{"smc: final normalization left the finite range"};
    contrib.assign(npix, vec3f{0, 0, 0});
    for (auto& p : out.particles) {
      // weight = exp(log_scale) / h^beta, kept in log space
      auto log_w = log_scale - beta_new * std::log(p.h);
      if (!std::isfinite(log_w))
        throw runtime_error{"smc: final weight left the finite range"};
      auto w = std::exp(log_w);
      if (!std::isfinite(w))
        throw runtime_error{"smc: final weight left the finite range"};
      contrib[p.pixel] += vec3f{
          (float)(w * (double)p.rgb.x), (float)(w * (double)p.rgb.y),
          (float)(w * (double)p.rgb.z)};
    }
    for (auto& c : contrib) {
      if (!std::isfinite(c.x) || !std::isfinite(c.y) ||
          !std::isfinite(c.z))
        throw runtime_error{"smc: film contribution left the finite range"};
    }
  }

  // single commit point: nothing observable changes before this line
  _rng         = rng_copy;
  _particles   = std::move(out.particles);
  _log_z       = log_z_new;
  _evaluations = new_evals;
  _level       = next_level;

  auto& snap       = _snapshot;
  snap             = smc_snapshot{};
  snap.level       = next_level;
  snap.beta_old    = beta_prev;
  snap.beta_new    = beta_new;
  snap.population  = _completed;
  snap.before      = before;
  snap.inc_log_weights   = std::move(out.inc_log_weights);
  snap.log_partition_ratio = out.log_partition_ratio;
  snap.log_partition_total = _log_z;
  snap.ancestors   = std::move(out.ancestors);
  snap.after_resample = std::move(out.after_resample);
  snap.proposals   = std::move(out.proposals);
  snap.proposals_total  = out.proposals_total;
  snap.proposals_stored = (int)snap.proposals.size();
  snap.accepted_total   = out.accepted_total;
  snap.particles   = _particles;
  snap.level_evaluations = out.evaluations;
  snap.total_evaluations = _evaluations;

  if (final_level) {
    snap.final_contribution = contrib;
    snap.submitted          = true;
    _last_contribution      = std::move(contrib);
    _completed++;
    // next advance starts a fresh independent uniform population; its random
    // identity derives from the seed and the population (round) number
    _particles = {};
    _level     = -1;
    return smc_status::population_completed;
  }
  return smc_status::level_completed;
}

// -----------------------------------------------------------------------------
// SCENE VALIDATION
// -----------------------------------------------------------------------------
static bool finite_nonneg_color(const vec3f& c) {
  return std::isfinite(c.x) && std::isfinite(c.y) && std::isfinite(c.z) &&
         c.x >= 0 && c.y >= 0 && c.z >= 0;
}

static bool unit_range_color(const vec3f& c) {
  return c.x >= 0 && c.x <= 1 && c.y >= 0 && c.y <= 1 && c.z >= 0 &&
         c.z <= 1;
}

void smc_validate_scene(const scene_data& scene, int camera) {
  if (camera < 0 || camera >= (int)scene.cameras.size())
    throw invalid_argument{"smc: invalid camera index"};
  if (scene.cameras[camera].orthographic)
    throw invalid_argument{"smc: only perspective cameras are supported"};
  if (!scene.textures.empty())
    throw invalid_argument{"smc: textures are not supported"};
  for (auto& m : scene.materials) {
    if (m.type != material_type::matte &&
        !(m.type == material_type::reflective && m.roughness == 0))
      throw invalid_argument{
          "smc: only matte and roughness-0 reflective materials are supported"};
    if (!finite_nonneg_color(m.emission) || !finite_nonneg_color(m.color))
      throw invalid_argument{"smc: material colors must be finite nonnegative"};
    if (!unit_range_color(m.color))
      throw invalid_argument{"smc: material albedo/reflectance must be in [0,1]"};
    if (m.opacity != 1)
      throw invalid_argument{"smc: opaque materials only"};
    if (m.ior != 1.5f || m.metallic != 0 || m.scattering != vec3f{0, 0, 0} ||
        m.scanisotropy != 0 || m.trdepth != 0.01f)
      throw invalid_argument{"smc: unsupported material extension fields"};
  }
  for (auto& e : scene.environments) {
    if (e.emission_tex != invalidid)
      throw invalid_argument{"smc: only constant environments are supported"};
    if (!finite_nonneg_color(e.emission))
      throw invalid_argument{"smc: environment emission must be finite"};
  }
  for (auto& s : scene.shapes) {
    if (s.triangles.empty() || !s.lines.empty() || !s.points.empty() ||
        !s.quads.empty())
      throw invalid_argument{"smc: only triangle shapes are supported"};
    if (!s.texcoords.empty() || !s.tangents.empty() || !s.colors.empty() ||
        !s.radius.empty() || !s.normals.empty())
      throw invalid_argument{"smc: untextured flat triangle shapes only"};
  }
  for (auto& i : scene.instances) {
    if (i.shape < 0 || i.shape >= (int)scene.shapes.size() ||
        i.material < 0 || i.material >= (int)scene.materials.size())
      throw invalid_argument{"smc: instance references are out of range"};
  }
  if (!scene.subdivs.empty())
    throw invalid_argument{"smc: subdivision surfaces are not supported"};
}

// -----------------------------------------------------------------------------
// DETERMINISTIC PRODUCTION PATH
// -----------------------------------------------------------------------------
vec3f smc_eval_path(const scene_data& scene, const scene_bvh& bvh, int camera,
    int width, int height, int max_bounces, const vector<double>& u,
    int& pixel) {
  auto dims = smc_dimensions(max_bounces);
  if ((int)u.size() != dims)
    throw invalid_argument{"smc: primary sample vector has wrong dimension"};
  for (auto x : u)
    if (!(x >= 0.0) || !(x < 1.0))
      throw invalid_argument{"smc: primary sample components must be in [0,1)"};

  // pixel from the whole-film normalized film position, no tent filter
  auto px = (int)((double)width * u[0]);
  auto py = (int)((double)height * u[1]);
  if (px >= width) px = width - 1;
  if (py >= height) py = height - 1;
  pixel = py * width + px;

  // camera ray using the original sample_disk lens convention
  auto uv  = vec2f{(float)u[0], (float)u[1]};
  auto luv = sample_disk(vec2f{(float)u[2], (float)u[3]});
  auto ray = eval_camera(scene.cameras[camera], uv, luv);

  auto radiance = vec3f{0, 0, 0};
  auto weight   = vec3f{1, 1, 1};

  for (auto bounce = 0; bounce < max_bounces; bounce++) {
    auto intersection = intersect_scene_bvh(bvh, scene, ray);
    if (!intersection.hit) {
      // constant environment, visible from the camera as well (naive default)
      radiance += weight * eval_environment(scene, ray.d);
      break;
    }

    auto outgoing = -ray.d;
    auto position = eval_shading_position(
        scene, scene.instances[intersection.instance], intersection.element,
        intersection.uv, outgoing);
    auto normal = eval_shading_normal(
        scene, scene.instances[intersection.instance], intersection.element,
        intersection.uv, outgoing);
    auto material = eval_material(
        scene, scene.instances[intersection.instance], intersection.element,
        intersection.uv);

    // emissive hit
    if (dot(normal, outgoing) >= 0)
      radiance += weight * material.emission;

    // next direction. Each bounce owns three fixed dims: the first one selects
    // the material branch and the last two select the direction. Specular
    // reflections do not read the direction dims but the values still belong
    // to this bounce and are never borrowed by another one.
    const auto base = 4 + 3 * bounce;
    auto       incoming = vec3f{0, 0, 0};
    if (material.roughness != 0) {
      // matte diffuse lobe, cosine weighted
      auto rn = vec2f{(float)u[base + 1], (float)u[base + 2]};
      incoming = sample_matte(material.color, normal, outgoing, rn);
      if (incoming == vec3f{0, 0, 0}) break;
      auto pdf = sample_matte_pdf(material.color, normal, outgoing, incoming);
      if (pdf <= 0) break;
      weight *= eval_matte(material.color, normal, outgoing, incoming) / pdf;
    } else {
      // delta reflective: the branch dim is consumed but unused for a pure
      // mirror, matching the naive sampler's single-delta branch
      incoming = sample_reflective(material.color, normal, outgoing);
      if (incoming == vec3f{0, 0, 0}) break;
      weight *= eval_reflective(
                    material.color, normal, outgoing, incoming) /
                sample_reflective_pdf(
                    material.color, normal, outgoing, incoming);
    }

    if (weight == vec3f{0, 0, 0} || !isfinite(weight)) break;
    ray = {position, incoming};
  }

  if (!isfinite(radiance)) radiance = {0, 0, 0};
  return radiance;
}

// -----------------------------------------------------------------------------
// PRODUCTION RENDERER
// -----------------------------------------------------------------------------
struct SMCRenderer::impl {
  scene_data              owned_scene;
  const scene_data&       scene;
  scene_bvh               bvh;
  smc_render_params       params;
  smc_engine*             engine = nullptr;
  vector<vec3f>           film;          // running sum of population estimates
  int                     submitted = 0;

  impl(const scene_data& scene_, const smc_render_params& params_)
      : owned_scene(), scene(owned_scene), params(params_) {
    smc_validate_params(params);
    smc_validate_scene(scene_, params.camera);
    owned_scene = scene_;  // freeze an independent copy for the renderer life
    bvh         = make_scene_bvh(scene, false, true);

    auto npix = params.width * params.height;
    film.assign(npix, vec3f{0, 0, 0});

    auto* self = this;
    auto kernel = [self](const vector<double>& u, int& px, vec3f& rgb) {
      rgb = smc_eval_path(self->scene, self->bvh, self->params.camera,
          self->params.width, self->params.height,
          self->params.max_bounces, u, px);
    };
    engine = new smc_engine(params, smc_kernel_fn{kernel});
  }

  ~impl() { delete engine; }
};

SMCRenderer::SMCRenderer(
    const scene_data& scene, const smc_render_params& params) {
  _impl = new impl(scene, params);
}

SMCRenderer::~SMCRenderer() { delete _impl; }

smc_status SMCRenderer::advance() {
  auto status = _impl->engine->advance();
  if (status == smc_status::population_completed) {
    const auto& contrib = _impl->engine->last_contribution();
    for (auto i = (size_t)0; i < _impl->film.size(); i++)
      _impl->film[i] += contrib[i];
    _impl->submitted++;
  }
  return status;
}

int SMCRenderer::width() const { return _impl->params.width; }
int SMCRenderer::height() const { return _impl->params.height; }
int SMCRenderer::completed_populations() const {
  return _impl->engine->completed_populations();
}
int SMCRenderer::current_level() const {
  return _impl->engine->current_level();
}
uint64_t SMCRenderer::path_evaluations() const {
  return _impl->engine->evaluations();
}
const smc_snapshot& SMCRenderer::snapshot() const {
  return _impl->engine->snapshot();
}
const smc_render_params& SMCRenderer::params() const { return _impl->params; }

vector<vec3f> SMCRenderer::image() const {
  auto n = _impl->submitted;
  auto out = _impl->film;
  if (n > 0) {
    auto inv = 1.0 / (double)n;
    for (auto& c : out)
      c = vec3f{(float)(c.x * inv), (float)(c.y * inv), (float)(c.z * inv)};
  }
  return out;
}

image_data SMCRenderer::image_data_rgb() const {
  auto img = make_image(width(), height(), true);
  auto px  = image();
  for (auto i = (size_t)0; i < px.size(); i++)
    img.pixels[i] = vec4f{px[i].x, px[i].y, px[i].z, 1};
  return img;
}

}  // namespace yocto
