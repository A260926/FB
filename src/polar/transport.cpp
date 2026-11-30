#include "transport.hpp"
#include "ray_tracer.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace polar {

namespace {

constexpr double kSqrt3 = 1.73205080756887729353;
// CF4 Gauss-Legendre nodes and Blanes-Moan (2006), eq. (43) coefficients.
constexpr double kC1 = 0.5 - kSqrt3 / 6.0;
constexpr double kC2 = 0.5 + kSqrt3 / 6.0;
constexpr double kA1 = (3.0 - 2.0 * kSqrt3) / 12.0;
constexpr double kA2 = (3.0 + 2.0 * kSqrt3) / 12.0;

bool finite(double x) { return std::isfinite(x); }

bool finite_dv(const DVec3& v) {
  return finite(v.x) && finite(v.y) && finite(v.z);
}

// Basis-dependent 3x6 contraction rows mapping an interpolated tensor
// B6 = (xx, yy, zz, xy, xz, yz) to
// g = (u^T B u - v^T B v, 2 u^T B v, 0).
std::array<std::array<double, 6>, 3>
contraction_rows(const DVec3& u, const DVec3& v) {
  std::array<std::array<double, 6>, 3> a{};
  a[0][0] = u.x * u.x - v.x * v.x;
  a[0][1] = u.y * u.y - v.y * v.y;
  a[0][2] = u.z * u.z - v.z * v.z;
  a[0][3] = 2.0 * (u.x * u.y - v.x * v.y);
  a[0][4] = 2.0 * (u.x * u.z - v.x * v.z);
  a[0][5] = 2.0 * (u.y * u.z - v.y * v.z);
  a[1][0] = 2.0 * u.x * v.x;
  a[1][1] = 2.0 * u.y * v.y;
  a[1][2] = 2.0 * u.z * v.z;
  a[1][3] = 2.0 * (u.x * v.y + u.y * v.x);
  a[1][4] = 2.0 * (u.x * v.z + u.z * v.x);
  a[1][5] = 2.0 * (u.y * v.z + u.z * v.y);
  return a;
}

DVec3 apply_contraction(const std::array<std::array<double, 6>, 3>& a,
                        const Tensor& b) {
  DVec3 g{};
  for (int r = 0; r < 3; ++r) {
    double acc = 0.0;
    for (int c = 0; c < 6; ++c) acc += a[r][c] * b[c];
    if (r == 0) g.x = acc;
    else if (r == 1) g.y = acc;
    else g.z = acc;
  }
  return g;
}

// Tensor at a stored trilinear stencil.
Tensor stencil_tensor(const TensorTexture& texture,
                      const TensorTexture::Stencil& st) {
  Tensor b{};
  const auto& nodes = texture.data();
  for (std::size_t k = 0; k < 8; ++k) {
    const Tensor& node = nodes[st.node[k]];
    for (int c = 0; c < 6; ++c) b[c] += st.weight[k] * node[c];
  }
  return b;
}

// Transverse basis (u, v) from the propagation direction k and the
// user-supplied reference. Rejects references parallel to k.
void transverse_basis(const DVec3& k, const DVec3& reference,
                      DVec3& u, DVec3& v) {
  const DVec3 proj = reference - k * reference.dot(k);
  const double pn = proj.norm();
  if (!(pn > 1e-12)) {
    throw std::invalid_argument(
        "polar observation: reference is parallel to the ray");
  }
  u = proj * (1.0 / pn);
  v = k.cross(u);
}

// Ray parameters where the line enters/leaves the field AABB.
// Returns false when the ray never crosses a positive-length segment.
bool clip_to_field(const DVec3& origin, const DVec3& dir,
                   const TensorTexture& texture,
                   double& t_lo, double& t_hi) {
  const DVec3 lo(texture.lo());
  const DVec3 hi(texture.hi());
  double t0 = 0.0;
  double t1 = std::numeric_limits<double>::infinity();
  for (int axis = 0; axis < 3; ++axis) {
    const double o = axis == 0 ? origin.x : (axis == 1 ? origin.y : origin.z);
    const double d = axis == 0 ? dir.x : (axis == 1 ? dir.y : dir.z);
    const double bmin = axis == 0 ? lo.x : (axis == 1 ? lo.y : lo.z);
    const double bmax = axis == 0 ? hi.x : (axis == 1 ? hi.y : hi.z);
    if (std::abs(d) < 1e-15) {
      if (o < bmin || o > bmax) return false;
      continue;
    }
    double ta = (bmin - o) / d;
    double tb = (bmax - o) / d;
    if (ta > tb) std::swap(ta, tb);
    t0 = std::max(t0, ta);
    t1 = std::min(t1, tb);
    if (t0 > t1) return false;
  }
  if (!(t1 > t0)) return false;
  t_lo = t0;
  t_hi = t1;
  return true;
}

// One cell interval in ray-parameter coordinates.
struct CellInterval {
  double t_near; // smaller ray parameter (camera side)
  double t_far;  // larger ray parameter (terminal side)
};

// Partition the clipped segment at every interior grid plane crossing.
std::vector<CellInterval>
partition_segment(const DVec3& origin, const DVec3& dir,
                  const TensorTexture& texture,
                  double t_a, double t_b) {
  std::vector<double> cuts;
  cuts.push_back(t_a);
  cuts.push_back(t_b);
  const DVec3 lo(texture.lo());
  const DVec3 hi(texture.hi());
  const auto& dims = texture.dimensions();
  const double o[3] = {origin.x, origin.y, origin.z};
  const double d[3] = {dir.x, dir.y, dir.z};
  for (int axis = 0; axis < 3; ++axis) {
    if (std::abs(d[axis]) < 1e-15) continue;
    const double span = (axis == 0 ? hi.x - lo.x
                                   : axis == 1 ? hi.y - lo.y : hi.z - lo.z);
    const double base = axis == 0 ? lo.x : (axis == 1 ? lo.y : lo.z);
    const std::size_t n = dims[axis];
    for (std::size_t j = 1; j + 1 < n; ++j) {
      const double plane = base + span * static_cast<double>(j) /
                                       static_cast<double>(n - 1);
      const double t = (plane - o[axis]) / d[axis];
      if (t > t_a && t < t_b) cuts.push_back(t);
    }
  }
  std::sort(cuts.begin(), cuts.end());
  // Merge crossings that coincide up to roundoff (rays on grid edges).
  const double tol = 1e-12 * std::max(1.0, t_b - t_a);
  std::vector<double> merged;
  for (double t : cuts) {
    if (merged.empty() || t - merged.back() > tol) merged.push_back(t);
    else merged.back() = 0.5 * (merged.back() + t);
  }
  std::vector<CellInterval> intervals;
  for (std::size_t i = 1; i < merged.size(); ++i) {
    if (merged[i] - merged[i - 1] > tol) {
      intervals.push_back({merged[i - 1], merged[i]});
    }
  }
  return intervals;
}

} // namespace

// ---------------------------------------------------------------------
// Small double linear algebra
// ---------------------------------------------------------------------

double DVec3::norm() const { return std::sqrt(norm_sq()); }

DVec3 DVec3::unit() const {
  const double n = norm();
  return {x / n, y / n, z / n};
}

DMat3 DMat3::identity() {
  DMat3 m;
  m.a = {1, 0, 0, 0, 1, 0, 0, 0, 1};
  return m;
}

DMat3 DMat3::cross_matrix(const DVec3& w) {
  DMat3 m;
  m.a = {0.0, -w.z,  w.y,
         w.z,  0.0, -w.x,
        -w.y,  w.x,  0.0};
  return m;
}

DMat3 DMat3::transpose() const {
  DMat3 r;
  for (int i = 0; i < 3; ++i)
    for (int j = 0; j < 3; ++j) r.at(i, j) = at(j, i);
  return r;
}

DVec3 operator*(const DMat3& m, const DVec3& v) {
  return {m.at(0, 0) * v.x + m.at(0, 1) * v.y + m.at(0, 2) * v.z,
          m.at(1, 0) * v.x + m.at(1, 1) * v.y + m.at(1, 2) * v.z,
          m.at(2, 0) * v.x + m.at(2, 1) * v.y + m.at(2, 2) * v.z};
}

DMat3 operator*(const DMat3& a, const DMat3& b) {
  DMat3 r;
  for (int i = 0; i < 3; ++i)
    for (int j = 0; j < 3; ++j)
      r.at(i, j) = a.at(i, 0) * b.at(0, j) +
                   a.at(i, 1) * b.at(1, j) +
                   a.at(i, 2) * b.at(2, j);
  return r;
}

DMat3 operator+(const DMat3& a, const DMat3& b) {
  DMat3 r;
  for (std::size_t k = 0; k < 9; ++k) r.a[k] = a.a[k] + b.a[k];
  return r;
}

DMat3 Rodrigues(const DVec3& w) {
  const double theta = w.norm();
  const DMat3 W = DMat3::cross_matrix(w);
  if (theta < 1e-4) {
    // Continuous small-angle Taylor expansion of exp([w]_x).
    const DMat3 W2 = W * W;
    const DMat3 W3 = W2 * W;
    const DMat3 W4 = W3 * W;
    DMat3 r = DMat3::identity();
    for (std::size_t k = 0; k < 9; ++k) {
      r.a[k] += W.a[k] + 0.5 * W2.a[k] +
                (1.0 / 6.0) * W3.a[k] + (1.0 / 24.0) * W4.a[k];
    }
    return r;
  }
  const double alpha = std::sin(theta) / theta;
  const double beta = (1.0 - std::cos(theta)) / (theta * theta);
  const DMat3 W2 = W * W;
  DMat3 r = DMat3::identity();
  for (std::size_t k = 0; k < 9; ++k)
    r.a[k] += alpha * W.a[k] + beta * W2.a[k];
  return r;
}

// Analytic differential of p -> R(w) p in the rotation-vector
// direction dw (p fixed). Valid at zero and near-zero w through the
// Taylor branch; no parameter perturbation is used.
DVec3 RotateDifferential(const DVec3& w, const DVec3& dw,
                         const DVec3& p) {
  const double theta2 = w.norm_sq();
  const DVec3 wp = w.cross(p);
  const DVec3 dwp = dw.cross(p);
  if (theta2 < 1e-8) {
    // R(w) p = p + [w]p + 1/2 [w]^2 p + 1/6 [w]^3 p + 1/24 [w]^4 p
    const DVec3 w2p = w.cross(wp);
    const DVec3 dw2p = dw * (w.dot(p)) + w * (dw.dot(p)) -
                       p * (2.0 * w.dot(dw));
    const DVec3 dw3p = wp * (-2.0 * w.dot(dw)) + dwp * (-theta2);
    const DVec3 dw4p = w2p * (-2.0 * w.dot(dw)) + dw2p * (-theta2);
    return dwp + dw2p * 0.5 + dw3p * (1.0 / 6.0) +
           dw4p * (1.0 / 24.0);
  }
  const double theta = std::sqrt(theta2);
  const double s = std::sin(theta);
  const double c = std::cos(theta);
  const double alpha = s / theta;
  const double beta = (1.0 - c) / theta2;
  const double dalpha = (theta * c - s) / theta2;
  const double dbeta = (theta * s - 2.0 * (1.0 - c)) / (theta2 * theta);
  const double dtheta = w.dot(dw) / theta;
  const DVec3 w2p = w.cross(wp);
  const DVec3 dw2p = dw * (w.dot(p)) + w * (dw.dot(p)) -
                     p * (2.0 * w.dot(dw));
  return wp * (dalpha * dtheta) + dwp * alpha +
         w2p * (dbeta * dtheta) + dw2p * beta;
}

DMat3 RotateVectorJacobian(const DVec3& w, const DVec3& p) {
  DMat3 k;
  const DVec3 e1{1, 0, 0}, e2{0, 1, 0}, e3{0, 0, 1};
  const DVec3 c1 = RotateDifferential(w, e1, p);
  const DVec3 c2 = RotateDifferential(w, e2, p);
  const DVec3 c3 = RotateDifferential(w, e3, p);
  k.at(0, 0) = c1.x; k.at(0, 1) = c2.x; k.at(0, 2) = c3.x;
  k.at(1, 0) = c1.y; k.at(1, 1) = c2.y; k.at(1, 2) = c3.y;
  k.at(2, 0) = c1.z; k.at(2, 1) = c2.z; k.at(2, 2) = c3.z;
  return k;
}

// ---------------------------------------------------------------------
// Validation
// ---------------------------------------------------------------------

void ValidateObservation(const Observation& obs) {
  const Ray& ray = obs.ray;
  if (!finite_dv(DVec3(ray.origin)) || !finite_dv(DVec3(ray.dir))) {
    throw std::invalid_argument("polar observation: non-finite ray");
  }
  if (DVec3(ray.dir).norm_sq() == 0.0) {
    throw std::invalid_argument("polar observation: zero ray direction");
  }
  const DVec3 ref(obs.reference);
  if (!finite_dv(ref) || ref.norm_sq() == 0.0) {
    throw std::invalid_argument(
        "polar observation: reference must be finite and nonzero");
  }
  const Stokes& s = obs.incident;
  if (!(finite(s.I) && finite(s.Q) && finite(s.U) && finite(s.V))) {
    throw std::invalid_argument(
        "polar observation: non-finite incident Stokes state");
  }
  if (s.I < 0.0 ||
      s.I * s.I + 1e-12 < s.Q * s.Q + s.U * s.U + s.V * s.V) {
    throw std::invalid_argument(
        "polar observation: nonphysical incident Stokes state");
  }
  if (!finite(obs.analyzer) || !finite(obs.target) || !finite(obs.weight)) {
    throw std::invalid_argument(
        "polar observation: non-finite analyzer/target/weight");
  }
  if (!(obs.weight > 0.0)) {
    throw std::invalid_argument(
        "polar observation: weights must be strictly positive");
  }
}

// ---------------------------------------------------------------------
// Forward transport and recorded linearization
// ---------------------------------------------------------------------

TransportResult TransportObservation(const Scene& scene,
                                     const TensorTexture& texture,
                                     const Observation& obs,
                                     std::size_t steps_per_cell) {
  Linearization lin =
      Linearization::Build(scene, texture,
                           std::vector<Observation>{obs}, steps_per_cell);
  return {lin.states.front(), lin.values.front()};
}

Linearization Linearization::Build(const Scene& scene,
                                   const TensorTexture& texture,
                                   const std::vector<Observation>& observations,
                                   std::size_t steps_per_cell) {
  if (steps_per_cell < 1) {
    throw std::invalid_argument(
        "polar transport: steps_per_cell must be at least one");
  }
  Linearization out;
  out.node_count_ = texture.node_count();
  out.values.resize(observations.size());
  out.states.resize(observations.size());
  out.records_.resize(observations.size());

  for (std::size_t i = 0; i < observations.size(); ++i) {
    const Observation& obs = observations[i];
    ValidateObservation(obs);
    Record& rec = out.records_[i];
    rec.analyzer = obs.analyzer;

    // World-distance ray, normalized defensively.
    const DVec3 origin(obs.ray.origin);
    DVec3 dir(obs.ray.dir);
    dir = dir.unit();
    // Light propagates opposite to the camera ray.
    const DVec3 k = dir * (-1.0);
    DVec3 u, v;
    transverse_basis(k, DVec3(obs.reference), u, v);
    rec.u = u;
    rec.v = v;
    rec.contraction = contraction_rows(u, v);

    // Real scene geometry decides the terminal; no new intersection code.
    Scene::Terminal terminal = scene.TraceTerminal(obs.ray);
    const double endpoint = terminal.hit
                                ? terminal.distance
                                : std::numeric_limits<double>::infinity();
    rec.multiplier = terminal.hit
                         ? terminal.multiplier
                         : scene.BackgroundMultiplier(obs.ray.dir);

    rec.incident_I = rec.multiplier * obs.incident.I;
    rec.p0 = DVec3{obs.incident.Q, obs.incident.U, obs.incident.V} *
             rec.multiplier;

    // Clip the ray against the field AABB and [0, endpoint]. A surface
    // behind the box cannot extend the field segment.
    double box_lo = 0.0, box_hi = 0.0;
    const bool crosses = clip_to_field(origin, dir, texture, box_lo, box_hi);
    if (crosses) {
      const double t_a = std::max(box_lo, 0.0);
      const double t_b = std::min(box_hi, endpoint);
      if (t_b > t_a) {
        std::vector<CellInterval> intervals =
            partition_segment(origin, dir, texture, t_a, t_b);
        // Far-to-near traversal: intervals are stored near-to-far in
        // ray parameter t, so walk them in reverse.
        for (auto it = intervals.rbegin(); it != intervals.rend(); ++it) {
          const double cell_length = it->t_far - it->t_near;
          const double h = cell_length /
                           static_cast<double>(steps_per_cell);
          for (std::size_t m = 0; m < steps_per_cell; ++m) {
            // This substep spans ray parameters [t_hi, t_hi - h] with
            // t_hi the terminal-side end; s grows toward the camera.
            const double t_hi = it->t_far -
                                static_cast<double>(m) * h;
            const Vec3f p1 =
                (origin + dir * (t_hi - kC1 * h)).as_vec3f();
            const Vec3f p2 =
                (origin + dir * (t_hi - kC2 * h)).as_vec3f();
            Step step;
            step.h = h;
            if (!texture.stencil_at(p1, step.sample1.stencil) ||
                !texture.stencil_at(p2, step.sample2.stencil)) {
              throw std::runtime_error(
                  "polar transport: sample escaped the field");
            }
            const Tensor b1 = stencil_tensor(texture, step.sample1.stencil);
            const Tensor b2 = stencil_tensor(texture, step.sample2.stencil);
            const DVec3 g1 = apply_contraction(rec.contraction, b1);
            const DVec3 g2 = apply_contraction(rec.contraction, b2);
            step.w1 = (g1 * kA1 + g2 * kA2) * h;
            step.w2 = (g1 * kA2 + g2 * kA1) * h;
            step.rotation2 = Rodrigues(step.w2);
            step.rotation1 = Rodrigues(step.w1);
            step.chain = step.rotation1 * step.rotation2;
            rec.steps.push_back(std::move(step));
          }
        }
      }
    }

    // Ordered forward sweep. The rightmost rotation factor acts first.
    DVec3 p = rec.p0;
    for (Step& step : rec.steps) {
      step.p_old = p;
      step.q2 = step.rotation2 * p;
      p = step.rotation1 * step.q2;
    }
    rec.p_final = p;

    const double c2a = std::cos(2.0 * rec.analyzer);
    const double s2a = std::sin(2.0 * rec.analyzer);
    const double intensity =
        0.5 * (rec.incident_I + p.x * c2a + p.y * s2a);
    out.states[i] = Stokes{rec.incident_I, p.x, p.y, p.z};
    out.values[i] = intensity;
  }
  return out;
}

// Tangent g at a stored trilinear stencil from a tensor direction.
static DVec3 tangent_g(const TensorTexture::Stencil& stencil,
                       const std::array<std::array<double, 6>, 3>& contraction,
                       const std::vector<Tensor>& direction) {
  Tensor db{};
  for (std::size_t k = 0; k < 8; ++k) {
    const Tensor& node = direction[stencil.node[k]];
    const double w = stencil.weight[k];
    for (int c = 0; c < 6; ++c) db[c] += w * node[c];
  }
  return apply_contraction(contraction, db);
}

std::vector<double>
Linearization::Jvp(const std::vector<Tensor>& direction) const {
  if (direction.size() != node_count_) {
    throw std::invalid_argument(
        "Linearization::Jvp: direction size does not match the grid");
  }
  std::vector<double> result(records_.size(), 0.0);
  for (std::size_t i = 0; i < records_.size(); ++i) {
    const Record& rec = records_[i];
    // Geometry, sources and incident states are fixed parameters.
    DVec3 p_dot{};
    for (const Step& step : rec.steps) {
      const DVec3 g1_dot =
          tangent_g(step.sample1.stencil, rec.contraction, direction);
      const DVec3 g2_dot =
          tangent_g(step.sample2.stencil, rec.contraction, direction);
      const DVec3 w1_dot = (g1_dot * kA1 + g2_dot * kA2) * step.h;
      const DVec3 w2_dot = (g1_dot * kA2 + g2_dot * kA1) * step.h;
      // Inner factor R(w2) acts on p_old first; carry the tangent of
      // the propagated state as well as the rotation-vector variation.
      const DVec3 q2_dot =
          RotateVectorJacobian(step.w2, step.p_old) * w2_dot +
          step.rotation2 * p_dot;
      // Outer factor R(w1) acts on the rotated intermediate state.
      const DVec3 p_new_dot =
          RotateDifferential(step.w1, w1_dot, step.q2) +
          step.rotation1 * q2_dot;
      p_dot = p_new_dot;
    }
    const double c2a = std::cos(2.0 * rec.analyzer);
    const double s2a = std::sin(2.0 * rec.analyzer);
    result[i] = 0.5 * (p_dot.x * c2a + p_dot.y * s2a);
  }
  return result;
}

// Scatter a g-space adjoint back to node tensors through the shared
// trilinear stencil and the basis contraction.
static void scatter_g_adjoint(
    const TensorTexture::Stencil& stencil,
    const std::array<std::array<double, 6>, 3>& contraction,
    const DVec3& lambda_g,
    std::vector<Tensor>& gradient) {
  // lambda_b = A^T lambda_g, six tensor components.
  Tensor lambda_b{};
  for (int c = 0; c < 6; ++c) {
    lambda_b[c] = contraction[0][c] * lambda_g.x +
                  contraction[1][c] * lambda_g.y +
                  contraction[2][c] * lambda_g.z;
  }
  for (std::size_t k = 0; k < 8; ++k) {
    Tensor& node = gradient[stencil.node[k]];
    const double w = stencil.weight[k];
    for (int c = 0; c < 6; ++c) node[c] += w * lambda_b[c];
  }
}

std::vector<Tensor>
Linearization::Vjp(const std::vector<double>& weights) const {
  if (weights.size() != records_.size()) {
    throw std::invalid_argument(
        "Linearization::Vjp: one scalar weight per observation is required");
  }
  std::vector<Tensor> gradient(node_count_, Tensor{});
  for (std::size_t i = 0; i < records_.size(); ++i) {
    const Record& rec = records_[i];
    const double beta = weights[i];
    if (beta == 0.0) continue;
    const double c2a = std::cos(2.0 * rec.analyzer);
    const double s2a = std::sin(2.0 * rec.analyzer);
    // Adjoint of the analyzer intensity w.r.t. the final (Q, U, V).
    DVec3 lambda{0.5 * beta * c2a, 0.5 * beta * s2a, 0.0};
    // Reverse ordered sweep: undo the outer factor before the inner.
    for (auto it = rec.steps.rbegin(); it != rec.steps.rend(); ++it) {
      const Step& step = *it;
      // p_new = R(w1) q2, q2 = R(w2) p_old.
      const DMat3 k1 = RotateVectorJacobian(step.w1, step.q2);
      const DMat3 k2 = RotateVectorJacobian(step.w2, step.p_old);
      const DVec3 lambda_w1 = k1.transpose() * lambda;
      const DVec3 lambda_q2 = step.rotation1.transpose() * lambda;
      const DVec3 lambda_w2 = k2.transpose() * lambda_q2;
      const DVec3 lambda_p_old = step.rotation2.transpose() * lambda_q2;
      // Back through the stage coefficients.
      DVec3 lambda_g1{};
      DVec3 lambda_g2{};
      lambda_g1 += lambda_w1 * (step.h * kA1);
      lambda_g2 += lambda_w1 * (step.h * kA2);
      lambda_g1 += lambda_w2 * (step.h * kA2);
      lambda_g2 += lambda_w2 * (step.h * kA1);
      scatter_g_adjoint(step.sample1.stencil, rec.contraction, lambda_g1, gradient);
      scatter_g_adjoint(step.sample2.stencil, rec.contraction, lambda_g2, gradient);
      lambda = lambda_p_old;
    }
  }
  return gradient;
}

} // namespace polar

// ---------------------------------------------------------------------
// RayTracer integration.
//
// These adapters live in a polar translation unit so the ordinary
// tracer (and the baseline build, which does not link the polar
// objects) carries no unresolved dependency on this code. They reuse
// RayTracer::FindNearestHit and the real Object geometry exclusively.
// ---------------------------------------------------------------------

// Adapts the tracer's real geometry to polar::Scene. Friended by
// RayTracer in ray_tracer.hpp to reach the shared nearest-hit helper
// and the solid background color.
class PolarSceneBridge : public polar::Scene {
public:
  explicit PolarSceneBridge(const RayTracer& tracer) : tracer_(tracer) {}

  Terminal TraceTerminal(const Ray& ray) const override {
    TraceRecord rec = tracer_.FindNearestHit(ray);
    Terminal out;
    out.hit = rec.hit;
    if (rec.hit) {
      out.distance = static_cast<double>(rec.t);
      out.point = rec.hit_point;
      out.normal = rec.normal;
      // Opaque unlit terminal: scale only by the real SampleColor red.
      out.multiplier =
          static_cast<double>(
              rec.obj->SampleColor(rec.hit_point, rec.normal).x) /
          255.0;
    }
    return out;
  }

  double BackgroundMultiplier(const Vec3f& /*dir*/) const override {
    // The monochromatic mode rejects an image background; only the
    // configured solid background color is admissible.
    if (tracer_.has_background_) {
      throw std::logic_error(
          "RenderPolar/LinearizePolar: image backgrounds are not "
          "supported in the polarimetric transmission mode");
    }
    return static_cast<double>(tracer_.background_color_.x) / 255.0;
  }

private:
  const RayTracer& tracer_;
};

polar::Linearization RayTracer::LinearizePolar(
    const polar::TensorTexture& texture,
    const std::vector<polar::Observation>& observations,
    std::size_t steps_per_cell) const {
  const PolarSceneBridge scene(*this);
  return polar::Linearization::Build(scene, texture, observations,
                                     steps_per_cell);
}

polar::Frame RayTracer::RenderPolar(const polar::TensorTexture& texture,
                                    polar::Stokes incident,
                                    Vec3f reference, double analyzer,
                                    std::size_t steps_per_cell) const {
  if (camera_.width() < 2 || camera_.height() < 2) {
    throw std::invalid_argument(
        "RenderPolar: camera width and height must both be at least two");
  }
  const PolarSceneBridge scene(*this);
  const std::size_t w = camera_.width();
  const std::size_t h = camera_.height();
  polar::Frame frame;
  frame.width = w;
  frame.height = h;
  frame.intensity.resize(w * h);
  frame.states.resize(w * h);

  // Match Trace()'s exact row/column interpolation of the camera plane.
  const auto corners = camera_.CornersWorld();
  const Vec3f world_tl = corners[0];
  const Vec3f world_tr = corners[1];
  const Vec3f world_bl = corners[2];
  const Vec3f span_h = world_tr - world_tl;
  const Vec3f span_v = world_bl - world_tl;
  const Vec3f center = camera_.center();
  for (std::size_t row = 0; row < h; ++row) {
    const float rv =
        static_cast<float>(row) / static_cast<float>(h - 1);
    for (std::size_t col = 0; col < w; ++col) {
      const float cu =
          static_cast<float>(col) / static_cast<float>(w - 1);
      const Vec3f point_world = world_tl + span_h * cu + span_v * rv;
      Ray ray(center, point_world);
      polar::Observation obs{ray, reference, incident, analyzer, 0.0, 1.0};
      polar::TransportResult result = polar::TransportObservation(
          scene, texture, obs, steps_per_cell);
      const std::size_t idx = row * w + col;
      frame.intensity[idx] = result.intensity;
      frame.states[idx] = result.state;
    }
  }
  return frame;
}

polar::FitResult RayTracer::FitPolar(
    const polar::TensorTexture& texture,
    const std::vector<polar::Observation>& observations,
    const polar::FitOptions& options) const {
  const PolarSceneBridge scene(*this);
  return polar::SolveInverse(scene, texture, observations, options);
}
