#ifndef POLAR_TRANSPORT_HPP_
#define POLAR_TRANSPORT_HPP_

// Ordered monochromatic polarimetric transport through a trilinear
// tensor texture and its analytic linearization.
//
// Conventions (see task_support/polar_contract.md):
//   * A camera ray points toward the scene (direction d); light
//     propagates along k = -d with physical path length s.
//   * u is the normalized in-plane projection of the observation
//     reference perpendicular to k, v = cross(k, u).
//   * The polarization vector P = (Q, U, V) obeys dP/ds = g x P with
//     g = (u^T B u - v^T B v, 2 u^T B v, 0).
//   * Each cell interval is integrated far-to-near with the two-stage
//     fourth-order commutator-free (CF4) map built from genuine 3D
//     Rodrigues rotations; the rightmost factor acts first.
//
// The linearization records every discrete step (stencils, rotation
// factors and surrounding products) so Jvp/Vjp differentiate the exact
// CF4 map without parameter perturbations, finite differences or any
// autodiff library.

#include "texture.hpp"
#include "ray.hpp"

#include <array>
#include <cstddef>
#include <vector>

namespace polar {

// Lightweight double-precision 3-vector. The tracer's Vec3f is float;
// propagation, derivatives and solving all run in double per contract.
struct DVec3 {
  double x{0.0};
  double y{0.0};
  double z{0.0};

  DVec3() = default;
  DVec3(double xx, double yy, double zz) : x(xx), y(yy), z(zz) {}
  explicit DVec3(const Vec3f& v)
      : x(static_cast<double>(v.x)),
        y(static_cast<double>(v.y)),
        z(static_cast<double>(v.z)) {}

  DVec3 operator+(const DVec3& o) const {
    return {x + o.x, y + o.y, z + o.z};
  }
  DVec3 operator-(const DVec3& o) const {
    return {x - o.x, y - o.y, z - o.z};
  }
  DVec3 operator-() const { return {-x, -y, -z}; }
  DVec3 operator*(double s) const { return {x * s, y * s, z * s}; }
  DVec3& operator+=(const DVec3& o) {
    x += o.x;
    y += o.y;
    z += o.z;
    return *this;
  }
  DVec3& operator-=(const DVec3& o) {
    x -= o.x;
    y -= o.y;
    z -= o.z;
    return *this;
  }

  double dot(const DVec3& o) const {
    return x * o.x + y * o.y + z * o.z;
  }
  DVec3 cross(const DVec3& o) const {
    return {y * o.z - z * o.y,
            z * o.x - x * o.z,
            x * o.y - y * o.x};
  }
  double norm_sq() const { return dot(*this); }
  double norm() const;
  DVec3 unit() const;
  Vec3f as_vec3f() const {
    return Vec3f{static_cast<float>(x),
                 static_cast<float>(y),
                 static_cast<float>(z)};
  }
};

// Row-major 3x3 double matrix.
struct DMat3 {
  std::array<double, 9> a{};

  DMat3() = default;
  double& at(int r, int c) { return a[r * 3 + c]; }
  double at(int r, int c) const { return a[r * 3 + c]; }

  static DMat3 identity();
  // Skew-symmetric cross matrix [w]_x.
  static DMat3 cross_matrix(const DVec3& w);
  DMat3 transpose() const;
};

DVec3 operator*(const DMat3& m, const DVec3& v);
DMat3 operator*(const DMat3& a, const DMat3& b);
DMat3 operator+(const DMat3& a, const DMat3& b);

// R(w) = exp([w]_x), a genuine 3D rotation, with a continuous
// small-angle Taylor limit.
DMat3 Rodrigues(const DVec3& w);

// Analytic differential of p -> R(w) p in the rotation-vector
// direction dw (p fixed). Valid for zero and near-zero w.
DVec3 RotateDifferential(const DVec3& w, const DVec3& dw,
                         const DVec3& p);

// 3x3 Jacobian K such that RotateDifferential(w, dw, p) == K * dw for
// the fixed p. Built by evaluating the analytic differential on the
// coordinate basis, never by parameter perturbation.
DMat3 RotateVectorJacobian(const DVec3& w, const DVec3& p);

// One polarimetric observation: a world-distance ray, the transverse
// reference direction, the incident Stokes state at the terminal end,
// an analyzer angle (radians, in the ray's u/v basis), the measured
// analyzer intensity target and its positive least-squares weight.
struct Observation {
  Ray ray;
  Vec3f reference;
  Stokes incident;
  double analyzer{0.0};
  double target{0.0};
  double weight{1.0};
};

// Abstract scene hook: lets the polar transport reuse the tracer's
// real Object::Intersects / NormalAt / SampleColor geometry without
// depending on ray_tracer.hpp (which includes this header).
class Scene {
public:
  virtual ~Scene() = default;

  struct Terminal {
    bool hit{false};
    double distance{0.0};   // world distance to the nearest hit
    Vec3f point{};
    Vec3f normal{};
    double multiplier{1.0}; // SampleColor(...).x / 255 on a hit
  };

  // Nearest positive intersection of the world-distance ray, selected
  // with the ordinary tracer's nearest-hit logic.
  virtual Terminal TraceTerminal(const Ray& ray) const = 0;
  // Solid background red/255 used when the ray misses every object.
  virtual double BackgroundMultiplier(const Vec3f& dir) const = 0;
};

struct Frame {
  std::size_t width{0};
  std::size_t height{0};
  std::vector<double> intensity;
  std::vector<Stokes> states;
};

// Result of one forward transport: full terminal Stokes state at the
// camera side and the analyzer intensity.
struct TransportResult {
  Stokes state;
  double intensity{0.0};
};

// Validate one observation against the contract. Throws
// std::invalid_argument on any non-finite/nonphysical field.
void ValidateObservation(const Observation& obs);

// Run the production forward transport for a single observation.
TransportResult TransportObservation(const Scene& scene,
                                     const TensorTexture& texture,
                                     const Observation& obs,
                                     std::size_t steps_per_cell);

// Analytic linearization of the analyzer intensities of a batch of
// observations sharing one field. Owns all field-dependent stencils and
// step records, so it keeps working after the source texture or tracer
// are modified or destroyed.
class Linearization {
public:
  Linearization() = default;

  std::vector<double> values;
  std::vector<Stokes> states;

  // J v: derivatives of every analyzer intensity w.r.t. a full
  // six-component tensor direction over all grid nodes.
  std::vector<double> Jvp(const std::vector<Tensor>& direction) const;
  // J^T w: true transpose of Jvp applied to scalar output weights.
  std::vector<Tensor> Vjp(const std::vector<double>& weights) const;

  std::size_t observation_count() const { return records_.size(); }
  std::size_t node_count() const { return node_count_; }

  // Builds the full recorded linearization through the scene.
  static Linearization Build(const Scene& scene,
                             const TensorTexture& texture,
                             const std::vector<Observation>& observations,
                             std::size_t steps_per_cell);

private:
  // One trilinear sample of the g-vector field: a texture stencil plus
  // the basis-dependent 3x6 contraction rows (constant per ray).
  struct GSample {
    TensorTexture::Stencil stencil;
  };

  // One CF4 substep, stored in propagation (far-to-near) order.
  struct Step {
    double h{0.0};
    GSample sample1;   // at s + c1*h
    GSample sample2;   // at s + c2*h
    DVec3 w1{};        // h*(a1*g1 + a2*g2)
    DVec3 w2{};        // h*(a2*g1 + a1*g2)
    DMat3 rotation1{}; // R(w1), outer (left) factor
    DMat3 rotation2{}; // R(w2), inner (right, first-acting) factor
    DMat3 chain{};     // rotation1 * rotation2
    DVec3 p_old{};     // P entering this step
    DVec3 q2{};        // rotation2 * p_old
  };

  struct Record {
    double multiplier{1.0};
    double analyzer{0.0};
    double incident_I{0.0};
    DVec3 u{};
    DVec3 v{};
    DVec3 p0{};          // multiplier * incident (Q,U,V) at the far end
    DVec3 p_final{};     // (Q,U,V) at the camera side
    std::array<std::array<double, 6>, 3> contraction{}; // 3x6 A rows
    std::vector<Step> steps;
  };

  std::vector<Record> records_;
  std::size_t node_count_{0};
};

} // namespace polar

#endif // POLAR_TRANSPORT_HPP_
