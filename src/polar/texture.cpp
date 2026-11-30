#include "texture.hpp"

#include <cmath>
#include <stdexcept>

namespace polar {

namespace {

bool finite_vec(const Vec3f& v) {
  return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
}

bool finite_tensor(const Tensor& t) {
  for (double x : t) {
    if (!std::isfinite(x)) return false;
  }
  return true;
}

} // namespace

TensorTexture::TensorTexture(std::array<std::size_t, 3> dimensions,
                             Vec3f lo, Vec3f hi,
                             const std::vector<Tensor>& nodes)
    : dims_(dimensions), lo_(lo), hi_(hi), nodes_(nodes) {
  if (dims_[0] < 2 || dims_[1] < 2 || dims_[2] < 2) {
    throw std::invalid_argument(
        "TensorTexture: each dimension must contain at least two vertices");
  }
  if (!finite_vec(lo_) || !finite_vec(hi_)) {
    throw std::invalid_argument("TensorTexture: non-finite field bounds");
  }
  if (!(lo_.x < hi_.x && lo_.y < hi_.y && lo_.z < hi_.z)) {
    throw std::invalid_argument(
        "TensorTexture: field AABB must satisfy lo < hi on every axis");
  }
  const std::size_t expected = dims_[0] * dims_[1] * dims_[2];
  if (nodes_.size() != expected) {
    throw std::invalid_argument(
        "TensorTexture: node count does not match the grid dimensions");
  }
  for (const Tensor& t : nodes_) {
    if (!finite_tensor(t)) {
      throw std::invalid_argument(
          "TensorTexture: all tensor entries must be finite");
    }
  }
}

AABB TensorTexture::bounds() const {
  AABB box;
  box.min = lo_;
  box.max = hi_;
  return box;
}

bool TensorTexture::stencil_at(const Vec3f& world, Stencil& out) const {
  if (!finite_vec(world)) return false;
  if (world.x < lo_.x || world.x > hi_.x ||
      world.y < lo_.y || world.y > hi_.y ||
      world.z < lo_.z || world.z > hi_.z) {
    return false;
  }
  // Normalized [0,1] position inside the field AABB.
  double fx = (static_cast<double>(world.x) - lo_.x) /
              static_cast<double>(hi_.x - lo_.x);
  double fy = (static_cast<double>(world.y) - lo_.y) /
              static_cast<double>(hi_.y - lo_.y);
  double fz = (static_cast<double>(world.z) - lo_.z) /
              static_cast<double>(hi_.z - lo_.z);

  // Cell-local coordinates in [0,1); guard against roundoff at hi.
  double gx = fx * static_cast<double>(dims_[0] - 1);
  double gy = fy * static_cast<double>(dims_[1] - 1);
  double gz = fz * static_cast<double>(dims_[2] - 1);
  std::size_t ix = static_cast<std::size_t>(gx);
  std::size_t iy = static_cast<std::size_t>(gy);
  std::size_t iz = static_cast<std::size_t>(gz);
  if (ix + 1 >= dims_[0]) ix = dims_[0] - 2;
  if (iy + 1 >= dims_[1]) iy = dims_[1] - 2;
  if (iz + 1 >= dims_[2]) iz = dims_[2] - 2;
  double tx = gx - static_cast<double>(ix);
  double ty = gy - static_cast<double>(iy);
  double tz = gz - static_cast<double>(iz);
  if (tx < 0.0) tx = 0.0;
  if (ty < 0.0) ty = 0.0;
  if (tz < 0.0) tz = 0.0;
  if (tx > 1.0) tx = 1.0;
  if (ty > 1.0) ty = 1.0;
  if (tz > 1.0) tz = 1.0;

  const double wx[2] = {1.0 - tx, tx};
  const double wy[2] = {1.0 - ty, ty};
  const double wz[2] = {1.0 - tz, tz};
  std::size_t slot = 0;
  for (std::size_t dz = 0; dz < 2; ++dz) {
    for (std::size_t dy = 0; dy < 2; ++dy) {
      for (std::size_t dx = 0; dx < 2; ++dx) {
        out.node[slot] = index(ix + dx, iy + dy, iz + dz);
        out.weight[slot] = wx[dx] * wy[dy] * wz[dz];
        ++slot;
      }
    }
  }
  return true;
}

Tensor TensorTexture::sample(const Vec3f& world) const {
  Stencil st;
  Tensor result{};
  if (!stencil_at(world, st)) return result;
  for (std::size_t k = 0; k < 8; ++k) {
    const Tensor& node = nodes_[st.node[k]];
    const double w = st.weight[k];
    for (int c = 0; c < 6; ++c) result[c] += w * node[c];
  }
  return result;
}

} // namespace polar
