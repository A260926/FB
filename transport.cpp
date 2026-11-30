#include "task_support/transport.hpp"

#include <algorithm>
#include <tuple>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <map>
#include <stdexcept>
#include <utility>
#include <vector>

namespace transport {

namespace {

constexpr size_t kNoCell = static_cast<size_t>(-1);
constexpr unsigned kMaxLevel = 20;
constexpr double kTiny = 1e-300;

struct Key {
  unsigned level;
  uint32_t x, y, z;
};

struct KeyLess {
  bool operator()(const Key& a, const Key& b) const {
    if (a.level != b.level) return a.level < b.level;
    if (a.x != b.x) return a.x < b.x;
    if (a.y != b.y) return a.y < b.y;
    return a.z < b.z;
  }
};

struct RectKey {
  unsigned level;
  uint32_t u, v;
};

struct RectKeyLess {
  bool operator()(const RectKey& a, const RectKey& b) const {
    if (a.level != b.level) return a.level < b.level;
    if (a.u != b.u) return a.u < b.u;
    return a.v < b.v;
  }
};

struct Incoming {
  size_t cell;
  double area;
};

// One immutable snapshot of the grid: cells in input order, coefficients,
// patch adjacency and a dyadic leaf index used for ray traversal. Fields keep
// a shared reference to it, so releasing the Medium or the input vector never
// invalidates a solved Field.
struct Grid {
  Vec3 origin{};
  double side = 1.0;
  size_t n = 0;

  std::vector<Cell> cells;
  std::vector<unsigned> level;
  std::vector<double> h;     // edge length
  std::vector<double> vol;   // h^3
  std::vector<double> st;    // sigma_t
  std::vector<double> ss;    // sigma_s
  std::vector<double> sa;    // sigma_a
  std::vector<RGB> emission;
  std::vector<double> a;     // sigma_t*V + h^2
  std::vector<double> ssV;   // sigma_s*V
  std::vector<double> saV;   // sigma_a*V
  std::vector<double> h2;    // h^2

  std::vector<FacePatch> faces;
  std::vector<std::array<std::vector<Incoming>, 6>> incoming;
  std::vector<std::array<double, 6>> boundaryArea; // root face area by out-normal

  // Dyadic index and precomputed boxes for the ray marcher.
  std::map<Key, size_t, KeyLess> leaf;
  std::vector<std::array<double, 3>> lo, hi;
  std::array<double, 3> rootLo{}, rootHi{};
};

inline bool finite3(const Vec3& v) {
  return std::isfinite(v[0]) && std::isfinite(v[1]) && std::isfinite(v[2]);
}

inline double rectArea(double side, unsigned level) {
  return std::ldexp(side * side, -2 * static_cast<int>(level));
}

}  // namespace

// ---------------------------------------------------------------------------
// Medium
// ---------------------------------------------------------------------------

struct Medium::Impl {
  std::shared_ptr<const Grid> grid;
  size_t topologyTests = 0;
};

Medium::Medium(Vec3 origin, double side, const std::vector<Cell>& input) {
  if (!finite3(origin)) throw std::invalid_argument("transport: invalid root origin");
  if (!std::isfinite(side) || !(side > 0.0))
    throw std::invalid_argument("transport: invalid root side");
  if (input.empty()) throw std::invalid_argument("transport: empty cell list");

  auto g = std::make_shared<Grid>();
  g->origin = origin;
  g->side = side;
  g->n = input.size();
  g->cells = input;  // full copy; the input vector is never referenced again

  g->level.resize(g->n);
  g->h.resize(g->n);
  g->vol.resize(g->n);
  g->st.resize(g->n);
  g->ss.resize(g->n);
  g->sa.resize(g->n);
  g->emission.resize(g->n);
  g->a.resize(g->n);
  g->ssV.resize(g->n);
  g->saV.resize(g->n);
  g->h2.resize(g->n);
  g->lo.resize(g->n);
  g->hi.resize(g->n);

  std::map<Key, size_t, KeyLess> lookup;
  std::uint64_t covered = 0;
  const std::uint64_t rootUnits = std::uint64_t(1) << 60;  // 8^20

  for (size_t i = 0; i < g->n; ++i) {
    const Cell& c = input[i];
    if (c.level > kMaxLevel) throw std::invalid_argument("transport: level too large");
    unsigned size = 1u << c.level;
    if (c.x >= size || c.y >= size || c.z >= size)
      throw std::invalid_argument("transport: cell coordinate out of range");
    if (!std::isfinite(c.extinction) || c.extinction < 0.0)
      throw std::invalid_argument("transport: invalid extinction");
    if (!std::isfinite(c.albedo) || c.albedo < 0.0 || c.albedo > 1.0)
      throw std::invalid_argument("transport: invalid albedo");
    if (!finite3(c.emission) || c.emission[0] < 0.0 || c.emission[1] < 0.0 ||
        c.emission[2] < 0.0)
      throw std::invalid_argument("transport: invalid emission");

    Key k{c.level, c.x, c.y, c.z};
    if (!lookup.emplace(k, i).second)
      throw std::invalid_argument("transport: duplicate cell");

    double h = std::ldexp(side, -static_cast<int>(c.level));
    if (!std::isfinite(h) || !(h > 0.0))
      throw std::invalid_argument("transport: degenerate cell size");
    g->level[i] = c.level;
    g->h[i] = h;
    g->vol[i] = h * h * h;
    g->st[i] = c.extinction;
    g->ss[i] = c.extinction * c.albedo;
    g->sa[i] = c.extinction - g->ss[i];
    g->emission[i] = c.emission;
    g->h2[i] = h * h;
    g->a[i] = g->st[i] * g->vol[i] + g->h2[i];
    g->ssV[i] = g->ss[i] * g->vol[i];
    g->saV[i] = g->sa[i] * g->vol[i];
    covered += rootUnits >> (3 * c.level);  // volume in units of 8^-20 side^3
  }

  // No leaf may contain another: dyadic boxes are then pairwise disjoint.
  for (size_t i = 0; i < g->n; ++i) {
    Key k{0, 0, 0, 0};
    for (unsigned l = 0; l < g->level[i]; ++l) {
      unsigned shift = g->level[i] - l;
      k.level = l;
      k.x = static_cast<uint32_t>(g->cells[i].x >> shift);
      k.y = static_cast<uint32_t>(g->cells[i].y >> shift);
      k.z = static_cast<uint32_t>(g->cells[i].z >> shift);
      if (lookup.find(k) != lookup.end())
        throw std::invalid_argument("transport: ancestor and descendant leaves");
    }
  }

  // Disjoint dyadic boxes whose volumes sum exactly to the root cover it.
  if (covered != rootUnits)
    throw std::invalid_argument("transport: cells do not tile the root domain");

  // Build the leaf index and boxes.
  for (size_t i = 0; i < g->n; ++i) {
    Key k{g->level[i], g->cells[i].x, g->cells[i].y, g->cells[i].z};
    g->leaf.emplace(k, i);
    for (int axis = 0; axis < 3; ++axis) {
      unsigned coord = (&g->cells[i].x)[axis];
      g->lo[i][axis] = origin[axis] + double(coord) * g->h[i];
      g->hi[i][axis] = origin[axis] + double(coord + 1) * g->h[i];
    }
  }
  for (int axis = 0; axis < 3; ++axis) {
    g->rootLo[axis] = origin[axis];
    g->rootHi[axis] = origin[axis] + side;
  }

  g->incoming.resize(g->n);
  g->boundaryArea.resize(g->n);
  for (size_t i = 0; i < g->n; ++i)
    for (int d = 0; d < 6; ++d) g->boundaryArea[i][d] = 0.0;

  // Slice every cell face onto a dyadic quadtree indexed by its plane. Each
  // internal plane is processed once; a low-side rectangle is intersected with
  // the high-side quadtree, enumerating exactly the overlapping rectangles.
  struct PlaneKey {
    uint8_t axis;
    uint32_t coord;
    bool operator<(const PlaneKey& o) const {
      return std::tie(axis, coord) < std::tie(o.axis, o.coord);
    }
  };
  struct FaceRef {
    size_t cell;
    unsigned level;
    uint32_t u, v;
  };
  struct PlaneGroup {
    std::vector<FaceRef> low;
    std::vector<FaceRef> high;
  };
  std::map<PlaneKey, PlaneGroup> planes;

  auto addBoundary = [&](size_t cell, int axis, int sign, double area) {
    FacePatch fp{cell, kNoCell, static_cast<unsigned>(axis), sign, area};
    g->faces.push_back(fp);
    // Index by outward normal: +axis face is 2*axis, -axis face is 2*axis+1.
    int od = 2 * axis + (sign > 0 ? 0 : 1);
    g->boundaryArea[cell][od] += area;
  };

  size_t topologyTests = 0;
  for (size_t i = 0; i < g->n; ++i) {
    unsigned l = g->level[i];
    unsigned shift = kMaxLevel - l;
    for (int axis = 0; axis < 3; ++axis) {
      uint32_t coords[3];
      coords[0] = g->cells[i].x;
      coords[1] = g->cells[i].y;
      coords[2] = g->cells[i].z;
      int a0 = (axis + 1) % 3;
      int a1 = (axis + 2) % 3;
      uint32_t u = coords[a0];
      uint32_t v = coords[a1];
      uint32_t cmin = coords[axis] << shift;
      uint32_t cmax = (coords[axis] + 1) << shift;
      double area = rectArea(side, l);
      if (cmax == (1u << kMaxLevel)) {
        addBoundary(i, axis, +1, area);
      } else {
        planes[PlaneKey{static_cast<uint8_t>(axis), cmax}].low.push_back(
            FaceRef{i, l, u, v});
      }
      if (cmin == 0) {
        addBoundary(i, axis, -1, area);
      } else {
        planes[PlaneKey{static_cast<uint8_t>(axis), cmin}].high.push_back(
            FaceRef{i, l, u, v});
      }
    }
  }

  for (const auto& pkv : planes) {
    const PlaneKey& pk = pkv.first;
    const PlaneGroup& group = pkv.second;
    if (group.low.empty() || group.high.empty())
      throw std::invalid_argument("transport: uncovered internal face");

    std::map<RectKey, size_t, RectKeyLess> exact;
    std::map<RectKey, int, RectKeyLess> count;
    for (size_t j = 0; j < group.high.size(); ++j) {
      const FaceRef& fr = group.high[j];
      exact.emplace(RectKey{fr.level, fr.u, fr.v}, j);
      for (unsigned l = fr.level;; --l) {
        RectKey k{l, fr.u >> (fr.level - l), fr.v >> (fr.level - l)};
        ++count[k];
        if (l == 0) break;
      }
    }

    std::vector<double> highCover(group.high.size(), 0.0);
    for (const FaceRef& fr : group.low) {
      const double lowArea = rectArea(side, fr.level);
      double cover = 0.0;
      size_t found = 0;

      // A coarser high-side rectangle containing this face.
      for (unsigned l = fr.level; l-- > 0;) {
        ++topologyTests;
        RectKey k{l, fr.u >> (fr.level - l), fr.v >> (fr.level - l)};
        auto it = exact.find(k);
        if (it != exact.end()) {
          found = 1;
          cover += lowArea;
          double area = lowArea;
          const FaceRef& hf = group.high[it->second];
          g->incoming[fr.cell][2 * pk.axis + 1].push_back(Incoming{hf.cell, area});
          g->incoming[hf.cell][2 * pk.axis].push_back(Incoming{fr.cell, area});
          g->faces.push_back(FacePatch{fr.cell, hf.cell,
                                       static_cast<unsigned>(pk.axis), +1, area});
          highCover[it->second] += area;
          break;
        }
      }

      // Same-level neighbours and finer high-side rectangles.
      std::vector<RectKey> stack{RectKey{fr.level, fr.u, fr.v}};
      while (!stack.empty()) {
        RectKey k = stack.back();
        stack.pop_back();
        auto cnt = count.find(k);
        if (cnt == count.end() || cnt->second == 0) continue;
        ++topologyTests;
        auto it = exact.find(k);
        if (it != exact.end()) {
          const FaceRef& hf = group.high[it->second];
          double area = rectArea(side, hf.level);
          found = 1;
          cover += area;
          g->incoming[fr.cell][2 * pk.axis + 1].push_back(Incoming{hf.cell, area});
          g->incoming[hf.cell][2 * pk.axis].push_back(Incoming{fr.cell, area});
          g->faces.push_back(FacePatch{fr.cell, hf.cell,
                                       static_cast<unsigned>(pk.axis), +1, area});
          highCover[it->second] += area;
          continue;
        }
        if (k.level >= kMaxLevel) continue;
        for (uint32_t du = 0; du < 2; ++du) {
          for (uint32_t dv = 0; dv < 2; ++dv) {
            RectKey ch{k.level + 1, (k.u << 1) | du, (k.v << 1) | dv};
            auto c = count.find(ch);
            if (c != count.end() && c->second > 0) stack.push_back(ch);
          }
        }
      }

      const double tol = 1e-9 * lowArea + 1e-12 * side * side;
      if (!found || std::abs(cover - lowArea) > tol)
        throw std::invalid_argument("transport: incomplete face coverage");
    }

    for (size_t j = 0; j < group.high.size(); ++j) {
      const FaceRef& hf = group.high[j];
      double area = rectArea(side, hf.level);
      double tol = 1e-9 * area + 1e-12 * side * side;
      if (std::abs(highCover[j] - area) > tol)
        throw std::invalid_argument("transport: incomplete reverse face coverage");
    }
  }

  for (size_t i = 0; i < g->n; ++i) {
    double total[6];
    for (int d = 0; d < 6; ++d)
      total[d] = g->boundaryArea[i][2 * (d / 2) + (1 - (d % 2))];
    for (int d = 0; d < 6; ++d)
      for (const Incoming& in : g->incoming[i][d]) total[d] += in.area;
    for (int d = 0; d < 6; ++d) {
      double tol = 1e-9 * g->h2[i] + 1e-12 * side * side;
      if (std::abs(total[d] - g->h2[i]) > tol)
        throw std::invalid_argument("transport: face area accounting mismatch");
    }
  }

  auto impl = std::make_shared<Impl>();
  impl->grid = std::move(g);
  impl->topologyTests = topologyTests;
  data_ = std::move(impl);
}

const std::vector<FacePatch>& Medium::faces() const {
  return data_->grid->faces;
}

size_t Medium::topology_tests() const { return data_->topologyTests; }

// ---------------------------------------------------------------------------
// Field
// ---------------------------------------------------------------------------

struct Field::Impl {
  std::shared_ptr<const Grid> grid;
  std::vector<std::array<RGB, 6>> radiance;
  std::vector<RGB> mean;
  std::vector<RGB> source;  // j + sigma_s * M, the in-scattering source
  Balance balance;
};

Field Medium::solve(const Boundary& boundary, const Options& options) const {
  const Grid& g = *data_->grid;
  if (!std::isfinite(options.tolerance) || !(options.tolerance > 0.0) ||
      options.tolerance > 1e-3)
    throw std::invalid_argument("transport: invalid tolerance");
  if (options.max_applications == 0)
    throw std::invalid_argument("transport: invalid application budget");
  for (int d = 0; d < 6; ++d) {
    if (!finite3(boundary[d]) || boundary[d][0] < 0.0 || boundary[d][1] < 0.0 ||
        boundary[d][2] < 0.0)
      throw std::invalid_argument("transport: invalid boundary radiance");
  }

  const size_t n = g.n;
  const size_t nv = n * 6 * 3;
  const size_t maxApps = options.max_applications;
  const double tol = options.tolerance;

  // boundaryArea[i][od] is the area of the root face whose outward normal is
  // direction od. Radiation propagating along direction d enters the domain
  // through that same face only when od = d ^ 1 (opposite propagation).
  std::vector<double> b(nv, 0.0);
  for (size_t i = 0; i < n; ++i) {
    for (int d = 0; d < 6; ++d) {
      const double ba = g.boundaryArea[i][d ^ 1];
      for (int c = 0; c < 3; ++c)
        b[(i * 6 + d) * 3 + c] += g.emission[i][c] * g.vol[i] + ba * boundary[d][c];
    }
  }

  double bnorm = 0.0;
  for (double v : b) bnorm = std::max(bnorm, std::abs(v));
  const double denom = std::max(1.0, bnorm);

  size_t apps = 0;
  std::vector<double> Ax(nv, 0.0);

  auto apply = [&](const std::vector<double>& x, std::vector<double>& out) {
    if (apps >= maxApps)
      throw std::runtime_error(
          "transport: application budget exhausted before convergence");
    ++apps;
    std::vector<double> M3(3 * n, 0.0);
    for (size_t i = 0; i < n; ++i) {
      for (int d = 0; d < 6; ++d)
        for (int c = 0; c < 3; ++c)
          M3[c * n + i] += x[(i * 6 + d) * 3 + c];
    }
    for (size_t i = 0; i < n; ++i)
      for (int c = 0; c < 3; ++c) M3[c * n + i] /= 6.0;

    for (size_t i = 0; i < n; ++i) {
      for (int d = 0; d < 6; ++d) {
        const std::vector<Incoming>& in = g.incoming[i][d];
        for (int c = 0; c < 3; ++c) {
          double v = g.a[i] * x[(i * 6 + d) * 3 + c] -
                     g.ssV[i] * M3[c * n + i];
          for (const Incoming& e : in)
            v -= e.area * x[(e.cell * 6 + d) * 3 + c];
          if (!std::isfinite(v))
            throw std::runtime_error("transport: non-finite operator result");
          out[(i * 6 + d) * 3 + c] = v;
        }
      }
    }
  };

  // Inverse of the cell-local 6x6 block diag - sigma_s V/6 * ones.
  auto precondition = [&](const std::vector<double>& x, std::vector<double>& out) {
    for (size_t i = 0; i < n; ++i) {
      const double a = g.a[i];
      const double sumDiag = g.saV[i] + g.h2[i];  // a - sigma_s V
      const double c = g.ssV[i] / 6.0;
      for (int cch = 0; cch < 3; ++cch) {
        double s = 0.0;
        double v[6];
        for (int d = 0; d < 6; ++d) {
          v[d] = x[(i * 6 + d) * 3 + cch];
          s += v[d];
        }
        s /= sumDiag;
        for (int d = 0; d < 6; ++d)
          out[(i * 6 + d) * 3 + cch] = (v[d] + c * s) / a;
      }
    }
  };

  auto residualNorm = [&](const std::vector<double>& r) {
    double m = 0.0;
    for (size_t k = 0; k < nv; ++k) m = std::max(m, std::abs(r[k]));
    return m / denom;
  };

  // The tolerance is on the true residual. BiCGSTAB's recurrence can report a
  // tiny update residual while the accumulated true residual is stale, so
  // every accepted state is verified with an independent operator evaluation.
  std::vector<double> trueR(nv, 0.0);
  auto trueResidual = [&](const std::vector<double>& xv) {
    apply(xv, Ax);
    for (size_t k = 0; k < nv; ++k) trueR[k] = b[k] - Ax[k];
    return residualNorm(trueR);
  };

  // Initial residual: an independent operator evaluation.
  std::vector<double> zero(nv, 0.0), x(nv, 0.0), r(nv, 0.0);
  apply(zero, Ax);
  for (size_t k = 0; k < nv; ++k) r[k] = b[k] - Ax[k];
  double residual = residualNorm(r);
  if (residual <= tol) {
    // Zero is already a solution.
  } else {
    // Preconditioned BiCGSTAB on the full 6N x 3 system. Each application of
    // the sparse operator is counted, including independent residual checks.
    // Breakdowns (rho = 0) are handled by restarting with a fresh shadow
    // residual; the application budget still bounds the whole solve.
    std::vector<double> rhat = r, p(nv, 0.0), v(nv, 0.0), s(nv, 0.0),
        phat(nv, 0.0), shat(nv, 0.0), t(nv, 0.0);
    auto dot = [&](const std::vector<double>& a, const std::vector<double>& c) {
      double s = 0.0;
      for (size_t k = 0; k < nv; ++k) s += a[k] * c[k];
      return s;
    };
    auto maxabs = [&](const std::vector<double>& a) {
      double m = 0.0;
      for (double val : a) m = std::max(m, std::abs(val));
      return m;
    };
    double rho = dot(rhat, r);
    double rhoOld = 1.0;
    double alpha = 1.0, omega = 1.0;
    bool first = true;
    bool converged = false;
    bool restart = false;
    size_t breakdowns = 0;

    auto restartFromResidual = [&]() -> bool {
      residual = trueResidual(x);
      if (residual <= tol) return true;
      if (++breakdowns > 64) return false;
      restart = true;
      rhoOld = 1.0;
      alpha = omega = 1.0;
      return true;  // continue iterating
    };

    while (!converged) {
      if (restart) {
        rhat = r;
        rho = dot(rhat, r);
        first = true;
        restart = false;
      }
      if (std::abs(rho) < kTiny) {
        if (!restartFromResidual()) break;
        continue;
      }
      if (first) {
        p = r;
        first = false;
      } else {
        if (std::abs(omega) < kTiny) {
          if (!restartFromResidual()) break;
          continue;
        }
        double beta = (rho / rhoOld) * (alpha / omega);
        for (size_t k = 0; k < nv; ++k) p[k] = r[k] + beta * (p[k] - omega * v[k]);
      }
      precondition(p, phat);
      apply(phat, v);
      double den = dot(rhat, v);
      if (std::abs(den) < kTiny) {
        if (!restartFromResidual()) break;
        continue;
      }
      alpha = rho / den;
      for (size_t k = 0; k < nv; ++k) s[k] = r[k] - alpha * v[k];

      bool tryConverge = maxabs(s) / denom <= tol * 1e-2;
      if (tryConverge) {
        for (size_t k = 0; k < nv; ++k) x[k] += alpha * phat[k];
        residual = trueResidual(x);  // independent operator evaluation
        if (residual <= tol) {
          converged = true;
          break;
        }
        // The recurrence was optimistic; restore the true residual and restart.
        restartFromResidual();
        continue;
      }

      precondition(s, shat);
      apply(shat, t);
      double tt = dot(t, t);
      if (std::abs(tt) < kTiny) {
        if (!restartFromResidual()) break;
        continue;
      }
      omega = dot(t, s) / tt;
      if (std::abs(omega) < kTiny) {
        if (!restartFromResidual()) break;
        continue;
      }
      for (size_t k = 0; k < nv; ++k) {
        x[k] += alpha * phat[k] + omega * shat[k];
        r[k] = s[k] - omega * t[k];
      }
      if (maxabs(r) / denom <= tol * 1e-2) {
        residual = trueResidual(x);  // independent operator evaluation
        if (residual <= tol) {
          converged = true;
          break;
        }
        restartFromResidual();
        continue;
      }
      rhoOld = rho;
      rho = dot(rhat, r);
    }
  }

  if (residual > tol)
    throw std::runtime_error("transport: failed to converge within tolerance");

  std::vector<RGB> mean(n);
  std::vector<RGB> source(n);
  std::vector<std::array<RGB, 6>> radiance(n);
  double minValue = 0.0, maxValue = 0.0;
  for (size_t i = 0; i < n; ++i) {
    double ms[3] = {0.0, 0.0, 0.0};
    for (int d = 0; d < 6; ++d)
      for (int c = 0; c < 3; ++c) {
        double val = x[(i * 6 + d) * 3 + c];
        radiance[i][d][c] = val;
        ms[c] += val;
        minValue = std::min(minValue, val);
        maxValue = std::max(maxValue, val);
      }
    for (int c = 0; c < 3; ++c) {
      double m = ms[c] / 6.0;
      mean[i][c] = m;
      source[i][c] = g.emission[i][c] + g.ss[i] * m;
      if (!std::isfinite(m) || !std::isfinite(source[i][c]))
        throw std::runtime_error("transport: non-finite solution");
    }
  }
  if (!std::isfinite(residual))
    throw std::runtime_error("transport: non-finite residual");
  double scale = std::max(1.0, maxValue);
  if (minValue < -1e-7 * scale)
    throw std::runtime_error("transport: significantly negative radiance");

  Balance bal;
  for (int c = 0; c < 3; ++c) {
    double incoming = 0.0;
    for (int d = 0; d < 6; ++d) incoming += g.side * g.side * boundary[d][c] / 6.0;
    bal.incoming[c] = incoming;
    bal.outgoing[c] = 0.0;
    bal.absorbed[c] = 0.0;
    bal.emitted[c] = 0.0;
  }
  for (const FacePatch& fp : g.faces) {
    if (fp.b != kNoCell) continue;
    int d = 2 * int(fp.axis) + (fp.sign > 0 ? 0 : 1);
    for (int c = 0; c < 3; ++c)
      bal.outgoing[c] += fp.area * radiance[fp.a][d][c] / 6.0;
  }
  for (size_t i = 0; i < n; ++i) {
    for (int c = 0; c < 3; ++c) {
      bal.absorbed[c] += g.saV[i] * mean[i][c];
      bal.emitted[c] += g.emission[i][c] * g.vol[i];
    }
  }

  Field out;
  auto impl = std::make_shared<Field::Impl>();
  impl->grid = data_->grid;
  impl->radiance = radiance;
  impl->mean = mean;
  impl->source = source;
  impl->balance = bal;
  out.data_ = std::move(impl);
  out.radiance = radiance;
  out.mean = mean;
  out.residual = residual;
  out.operator_applications = apps;
  return out;
}

Balance Field::balance() const {
  if (!data_ || !data_->grid) throw std::invalid_argument("transport: invalid field");
  return data_->balance;
}

// ---------------------------------------------------------------------------
// Field::integrate
// ---------------------------------------------------------------------------

RGB Field::integrate(const Ray& ray, RGB background, TraceStats* stats) const {
  if (stats) stats->cell_tests = 0;
  if (!data_ || !data_->grid) throw std::invalid_argument("transport: invalid field");
  if (!finite3(ray.origin) || !finite3(ray.direction) ||
      !std::isfinite(ray.tmin) || !std::isfinite(ray.tmax))
    throw std::invalid_argument("transport: invalid ray");
  if (ray.direction[0] == 0.0 && ray.direction[1] == 0.0 &&
      ray.direction[2] == 0.0)
    throw std::invalid_argument("transport: zero direction");
  if (ray.tmin < 0.0 || ray.tmin > ray.tmax)
    throw std::invalid_argument("transport: invalid ray interval");
  if (!finite3(background) || background[0] < 0.0 || background[1] < 0.0 ||
      background[2] < 0.0)
    throw std::invalid_argument("transport: invalid background");

  const Grid& g = *data_->grid;
  const Vec3& O = ray.origin;
  const Vec3& D = ray.direction;

  // Clip the ray parameter interval to the root box.
  double t0 = ray.tmin, t1 = ray.tmax;
  for (int axis = 0; axis < 3; ++axis) {
    if (D[axis] == 0.0) {
      if (O[axis] < g.rootLo[axis] || O[axis] > g.rootHi[axis]) {
        RGB out = background;
        return out;
      }
      continue;
    }
    double ta = (g.rootLo[axis] - O[axis]) / D[axis];
    double tb = (g.rootHi[axis] - O[axis]) / D[axis];
    if (ta > tb) std::swap(ta, tb);
    t0 = std::max(t0, ta);
    t1 = std::min(t1, tb);
  }
  if (!(t1 > t0)) return background;

  const double span = std::sqrt(D[0] * D[0] + D[1] * D[1] + D[2] * D[2]);

  // Deterministic dyadic leaf lookup by descending the quadtree one level at
  // a time, comparing the point against the current cell midpoint. When the
  // point lies exactly on a cell boundary, the sign of the non-zero ray
  // component owns it: both forward and reverse traversals pick the same
  // side, so a shared face is never integrated twice at non-zero length.
  auto findLeaf = [&](const Vec3& p, size_t& cellIndex) {
    double q[3];
    for (int axis = 0; axis < 3; ++axis)
      q[axis] = std::min(std::max(p[axis], g.rootLo[axis]), g.rootHi[axis]);
    Key k{0, 0, 0, 0};
    for (unsigned l = 0; l <= kMaxLevel; ++l) {
      auto it = g.leaf.find(k);
      if (it != g.leaf.end()) {
        if (stats) ++stats->cell_tests;  // one actual leaf-box test
        cellIndex = it->second;
        return true;
      }
      if (l == kMaxLevel) return false;
      uint32_t child[3];
      const uint32_t base[3] = {k.x, k.y, k.z};
      for (int axis = 0; axis < 3; ++axis) {
        double mid = g.rootLo[axis] + g.side * (double(base[axis]) + 0.5) /
                                            std::ldexp(1.0, int(l));
        bool upper = q[axis] > mid || (q[axis] == mid && D[axis] > 0.0);
        child[axis] = base[axis] * 2u + (upper ? 1u : 0u);
      }
      k = Key{l + 1, child[0], child[1], child[2]};
    }
    return false;
  };

  double T = 1.0;
  RGB color{0.0, 0.0, 0.0};
  double t = t0;
  size_t cellIndex = 0;
  Vec3 p = {O[0] + t * D[0], O[1] + t * D[1], O[2] + t * D[2]};
  if (!findLeaf(p, cellIndex)) return background;

  size_t guard = 0;
  const size_t guardLimit = 8 * (g.n + 1) + 1024;
  while (t < t1) {
    const size_t i = cellIndex;
    double tExit = t1;
    for (int axis = 0; axis < 3; ++axis) {
      if (D[axis] == 0.0) continue;
      double bound = D[axis] > 0.0 ? g.hi[i][axis] : g.lo[i][axis];
      double te = (bound - O[axis]) / D[axis];
      tExit = std::min(tExit, te);
    }
    if (!(tExit > t)) {
      // The point sits on (or a rounding epsilon past) the exit face. Advance
      // by a tiny amount relative to this cell so the next lookup lands in the
      // true next leaf instead of integrating this cell a second time.
      double tiny = std::max(1e-9 * g.h[i] / span, 64.0 * std::numeric_limits<double>::epsilon() * std::max(1.0, t));
      tExit = std::min(t1, t + tiny);
    }
    double dt = tExit - t;
    if (dt > 0.0) {
      double ds = span * dt;
      if (!std::isfinite(ds) || ds < 0.0)
        throw std::runtime_error("transport: invalid integration step");
      double stt = g.st[i];
      RGB S = data_->source[i];
      double atten, ediff;
      if (stt > 0.0) {
        atten = std::exp(-stt * ds);
        ediff = -std::expm1(-stt * ds) / stt;
      } else {
        atten = 1.0;
        ediff = ds;
      }
      for (int c = 0; c < 3; ++c) color[c] += T * S[c] * ediff;
      T *= atten;
    }
    t = tExit;
    if (t >= t1) break;
    p = {O[0] + t * D[0], O[1] + t * D[1], O[2] + t * D[2]};
    if (!findLeaf(p, cellIndex)) break;
    if (++guard > guardLimit)
      throw std::runtime_error("transport: ray traversal did not terminate");
  }

  RGB out;
  for (int c = 0; c < 3; ++c) out[c] = color[c] + T * background[c];
  if (!finite3(out)) throw std::runtime_error("transport: non-finite integral");
  return out;
}

}  // namespace transport
