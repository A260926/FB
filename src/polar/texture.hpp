#ifndef POLAR_TEXTURE_HPP_
#define POLAR_TEXTURE_HPP_

// Volumetric symmetric optical-tensor texture for the monochromatic
// polarimetric transmission mode. A node stores the six independent
// entries of a symmetric 3x3 tensor B as
//   {B_xx, B_yy, B_zz, B_xy, B_xz, B_yz}.
// Everything in this header is self-contained: it only relies on the
// project's math/ray headers and the C++17 standard library.

#include "vec.hpp"
#include "ray.hpp"

#include <array>
#include <cstddef>
#include <vector>

namespace polar {

// Six independent entries of a symmetric 3D optical tensor.
using Tensor = std::array<double, 6>;

struct Stokes {
  double I{0.0};
  double Q{0.0};
  double U{0.0};
  double V{0.0};
};

// Axis-aligned trilinear tensor texture. Nodes are stored x fastest,
// then y, then z. The texture copies its node data on construction so
// later edits of the caller's vector cannot affect it.
class TensorTexture {
public:
  TensorTexture(std::array<std::size_t, 3> dimensions,
                Vec3f lo, Vec3f hi,
                const std::vector<Tensor>& nodes);

  const std::array<std::size_t, 3>& dimensions() const { return dims_; }
  std::size_t node_count() const { return nodes_.size(); }
  const Vec3f& lo() const { return lo_; }
  const Vec3f& hi() const { return hi_; }

  const std::vector<Tensor>& data() const { return nodes_; }

  // Flat index of grid vertex (ix, iy, iz); x varies fastest.
  std::size_t index(std::size_t ix, std::size_t iy, std::size_t iz) const {
    return (iz * dims_[1] + iy) * dims_[0] + ix;
  }

  // World AABB of the texture.
  AABB bounds() const;

  // One trilinear sample stencil: the eight surrounding vertex indices
  // and their weights (matching the index order). Weights sum to one.
  struct Stencil {
    std::array<std::size_t, 8> node{};
    std::array<double, 8> weight{};
  };
  bool stencil_at(const Vec3f& world, Stencil& out) const;

  // Trilinearly interpolated tensor at a world point. Returns a zero
  // tensor when the point lies outside the field.
  Tensor sample(const Vec3f& world) const;

private:
  std::array<std::size_t, 3> dims_{};
  Vec3f lo_{};
  Vec3f hi_{};
  std::vector<Tensor> nodes_{};
};

} // namespace polar

#endif // POLAR_TEXTURE_HPP_
