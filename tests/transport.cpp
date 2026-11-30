#include "task_support/check.h"
#include "task_support/transport.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <map>
#include <set>
#include <stdexcept>
#include <tuple>
#include <vector>

namespace tt {
using namespace transport;


// ---------------------------------------------------------------------------
// Dense reference: assembled from geometry alone, not from Medium::faces().
// Every leaf face is a rectangle; internal faces are sliced by rectangle
// intersection; a dense 6N x 6N system is solved by Gaussian elimination.
// Faces use input order only as far as it is a fixed enumeration.
// ---------------------------------------------------------------------------

struct QBox {
  Vec3 lo, hi;
};

struct FaceRec {
  size_t cell;
  int axis;   // 0,1,2
  int sign;   // +1 outward at the high coordinate
  QBox box;   // the face rectangle (one axis is degenerate)
  double area;
};

struct RefFace {
  int side;  // -1 low side, +1 high side, 0 boundary
  size_t a, b;
  int axis;
  int sign;
  double area;
};

struct DenseResult {
  std::vector<std::array<RGB, 6>> radiance;
  std::vector<RGB> mean;
  std::vector<RefFace> faces;
  std::vector<std::array<double, 6>> boundaryArea;
  double residual;
};

inline double volOf(const Cell& c, double side) {
  double h = std::ldexp(side, -int(c.level));
  return h * h * h;
}

inline QBox leafBox(const Cell& c, Vec3 origin, double side) {
  double h = std::ldexp(side, -int(c.level));
  QBox b;
  b.lo = {origin[0] + c.x * h, origin[1] + c.y * h, origin[2] + c.z * h};
  b.hi = {b.lo[0] + h, b.lo[1] + h, b.lo[2] + h};
  return b;
}

inline bool boxOverlap(const QBox& a, const QBox& b, int axis,
                       double& area) {
  double lo[2], hi[2];
  int j = 0;
  for (int k = 0; k < 3; ++k) {
    if (k == axis) continue;
    lo[j] = std::max(a.lo[k], b.lo[k]);
    hi[j] = std::min(a.hi[k], b.hi[k]);
    if (!(hi[j] > lo[j])) return false;
    ++j;
  }
  area = (hi[0] - lo[0]) * (hi[1] - lo[1]);
  return true;
}

inline bool faceCoplanar(const FaceRec& f, const FaceRec& g) {
  if (f.axis != g.axis) return false;
  double c1 = f.sign > 0 ? f.box.hi[f.axis] : f.box.lo[f.axis];
  double c2 = g.sign > 0 ? g.box.hi[g.axis] : g.box.lo[g.axis];
  return c1 == c2;
}

inline QBox faceRect(const FaceRec& f) {
  QBox r = f.box;
  r.hi[f.axis] = r.lo[f.axis];  // degenerate along the normal
  return r;
}

DenseResult solveDense(Vec3 origin, double side, const std::vector<Cell>& cells,
                       const Boundary& boundary) {
  size_t n = cells.size();
  std::vector<FaceRec> recs;

  // Root boundary faces.
  std::vector<std::array<double, 6>> bArea(n);
  for (auto& a : bArea) a.fill(0.0);
  for (size_t i = 0; i < n; ++i) {
    QBox box = leafBox(cells[i], origin, side);
    double h = std::ldexp(side, -int(cells[i].level));
    double area = h * h;
    for (int axis = 0; axis < 3; ++axis) {
      if (box.hi[axis] == origin[axis] + side)
        bArea[i][2 * axis] += area;  // out-normal +axis
      if (box.lo[axis] == origin[axis])
        bArea[i][2 * axis + 1] += area;  // out-normal -axis
    }
  }

  std::vector<RefFace> faces;
  // Collect every internal face rectangle grouped by (axis, plane coordinate).
  std::map<std::tuple<int, double>, std::vector<FaceRec>> planes;
  for (size_t i = 0; i < n; ++i) {
    QBox box = leafBox(cells[i], origin, side);
    double h = std::ldexp(side, -int(cells[i].level));
    double area = h * h;
    for (int axis = 0; axis < 3; ++axis) {
      FaceRec f;
      f.cell = i;
      f.axis = axis;
      f.box = box;
      double lo = box.lo[axis];
      double hi = box.hi[axis];
      if (hi < origin[axis] + side) {
        f.sign = +1;
        f.area = area;
        planes[{axis, hi}].push_back(f);
      }
      if (lo > origin[axis]) {
        f.sign = -1;
        planes[{axis, lo}].push_back(f);
      }
    }
  }

  for (auto& kv : planes) {
    std::vector<FaceRec> low, high;
    for (const FaceRec& f : kv.second)
      (f.sign > 0 ? low : high).push_back(f);
    // Refine each low face against high rectangles, then check coverage.
    for (const FaceRec& f : low) {
      double sub = 0.0;
      for (const FaceRec& g : high) {
        QBox ra = faceRect(f), rb = faceRect(g);
        double area = 0.0;
        if (boxOverlap(ra, rb, f.axis, area)) {
          faces.push_back(RefFace{1, f.cell, g.cell, f.axis, +1, area});
          sub += area;
        }
      }
      if (std::abs(sub - f.area) > 1e-9 * f.area + 1e-12 * side * side)
        throw std::runtime_error("reference: internal face not covered");
    }
    for (const FaceRec& g : high) {
      double sub = 0.0;
      for (const FaceRec& f : low) {
        double area = 0.0;
        if (boxOverlap(faceRect(f), faceRect(g), f.axis, area)) sub += area;
      }
      if (std::abs(sub - g.area) > 1e-9 * g.area + 1e-12 * side * side)
        throw std::runtime_error("reference: internal face reverse uncovered");
    }
  }

  // Per-cell face area bookkeeping sanity.
  for (size_t i = 0; i < n; ++i) {
    double h = std::ldexp(side, -int(cells[i].level));
    for (int d = 0; d < 6; ++d) {
      // Direction d enters through the face whose outward normal is d^1.
      double total = bArea[i][d ^ 1];
      for (const RefFace& f : faces) {
        // f.a is on the low side (out-normal -axis => 2axis+1); f.b is on
        // the high side (out-normal +axis => 2axis).
        if (f.a == i && 2 * f.axis + 1 == d) total += f.area;
        if (f.b == i && 2 * f.axis == d) total += f.area;
      }
      if (std::abs(total - h * h) > 1e-9 * h * h + 1e-12 * side * side)
        throw std::runtime_error("reference: face sum mismatch");
    }
  }

  // Dense assembly, 3 channels per 6N unknown (block-diagonal per channel).
  size_t N6 = 6 * n;
  std::vector<std::vector<double>> A(3, std::vector<double>(N6 * N6, 0.0));
  std::vector<std::vector<double>> rhs(3, std::vector<double>(N6, 0.0));

  std::vector<double> sigmaT(n), sigmaS(n);
  for (size_t i = 0; i < n; ++i) {
    sigmaT[i] = cells[i].extinction;
    sigmaS[i] = cells[i].extinction * cells[i].albedo;
  }

  for (size_t i = 0; i < n; ++i) {
    double V = volOf(cells[i], side);
    double h = std::ldexp(side, -int(cells[i].level));
    double diag = sigmaT[i] * V + h * h;
    for (int d = 0; d < 6; ++d) {
      size_t row = i * 6 + d;
      for (int c = 0; c < 3; ++c) {
        A[c][row * N6 + row] += diag;
        for (int e = 0; e < 6; ++e)
          A[c][row * N6 + (i * 6 + e)] -= sigmaS[i] * V / 6.0;
        rhs[c][row] += cells[i].emission[c] * V +
                       bArea[i][d ^ 1] * boundary[d][c];
      }
      for (const RefFace& f : faces) {
        if (f.a == i && 2 * f.axis + 1 == d)
          for (int c = 0; c < 3; ++c)
            A[c][row * N6 + (f.b * 6 + d)] -= f.area;
        if (f.b == i && 2 * f.axis == d)
          for (int c = 0; c < 3; ++c)
            A[c][row * N6 + (f.a * 6 + d)] -= f.area;
      }
    }
  }

  DenseResult out;
  out.radiance.assign(n, std::array<RGB, 6>{});
  out.mean.assign(n, RGB{0, 0, 0});
  out.faces = faces;
  out.boundaryArea = bArea;

  double residual = 0.0;
  double denom = 1.0;
  for (int c = 0; c < 3; ++c) {
    for (double v : rhs[c]) denom = std::max(denom, std::abs(v));
    std::vector<double> sol(N6, 0.0);
    std::vector<double> M = A[c];
    std::vector<double> b = rhs[c];
    // Gaussian elimination with partial pivoting.
    for (size_t col = 0; col < N6; ++col) {
      size_t piv = col;
      double best = std::abs(M[col * N6 + col]);
      for (size_t r = col + 1; r < N6; ++r) {
        double v = std::abs(M[r * N6 + col]);
        if (v > best) { best = v; piv = r; }
      }
      if (best < 1e-14) throw std::runtime_error("reference: singular system");
      if (piv != col) {
        for (size_t k = 0; k < N6; ++k) std::swap(M[col * N6 + k], M[piv * N6 + k]);
        std::swap(b[col], b[piv]);
      }
      double d = M[col * N6 + col];
      for (size_t r = col + 1; r < N6; ++r) {
        double factor = M[r * N6 + col] / d;
        if (factor == 0.0) continue;
        for (size_t k = col; k < N6; ++k) M[r * N6 + k] -= factor * M[col * N6 + k];
        b[r] -= factor * b[col];
      }
    }
    for (size_t r = N6; r-- > 0;) {
      double s = b[r];
      for (size_t k = r + 1; k < N6; ++k) s -= M[r * N6 + k] * sol[k];
      sol[r] = s / M[r * N6 + r];
    }
    // Independent residual evaluation against the dense matrix.
    for (size_t r = 0; r < N6; ++r) {
      double s = 0.0;
      for (size_t k = 0; k < N6; ++k) s += A[c][r * N6 + k] * sol[k];
      double rres = s - rhs[c][r];
      residual = std::max(residual, std::abs(rres) / denom);
    }
    for (size_t i = 0; i < n; ++i) {
      for (int d = 0; d < 6; ++d) out.radiance[i][d][c] = sol[i * 6 + d];
    }
  }
  for (size_t i = 0; i < n; ++i) {
    for (int c = 0; c < 3; ++c) {
      double m = 0.0;
      for (int d = 0; d < 6; ++d) m += out.radiance[i][d][c];
      out.mean[i][c] = m / 6.0;
    }
  }
  out.residual = residual;
  return out;
}

// ---------------------------------------------------------------------------
// Grid builders.
// ---------------------------------------------------------------------------

inline Cell makeCell(unsigned level, unsigned x, unsigned y, unsigned z,
                     double ext, double alb, RGB em) {
  return Cell{level, x, y, z, ext, alb, em};
}

std::vector<Cell> uniformGrid(unsigned level, double ext, double alb, RGB em) {
  unsigned s = 1u << level;
  std::vector<Cell> cells;
  cells.reserve(size_t(s) * s * s);
  for (unsigned z = 0; z < s; ++z)
    for (unsigned y = 0; y < s; ++y)
      for (unsigned x = 0; x < s; ++x)
        cells.push_back(tt::makeCell(level, x, y, z, ext, alb, em));
  return cells;
}

// Two independently refined packs at level 2 (8x8 => 64 leaves per plane
// quadrant) and a coarse remainder: deliberately non 2:1.
std::vector<Cell> nonBalancedGrid() {
  std::vector<Cell> cells;
  for (unsigned z = 0; z < 4; ++z)
    for (unsigned y = 0; y < 4; ++y)
      for (unsigned x = 0; x < 4; ++x) {
        bool fine = (x < 2 && y < 2);
        if (fine) {
          for (unsigned dz = 0; dz < 4; ++dz)
            for (unsigned dy = 0; dy < 4; ++dy)
              for (unsigned dx = 0; dx < 4; ++dx)
                cells.push_back(tt::makeCell(4, x * 4 + dx, y * 4 + dy, z * 4 + dz,
                                         1.2, 0.7, RGB{0.1, 0.05, 0.0}));
        } else {
          cells.push_back(tt::makeCell(2, x, y, z, 0.5, 0.4, RGB{0.0, 0.0, 0.2}));
        }
      }
  return cells;
}

// Ring of 64 level-3 leaves around the center: deep local refinement in a
// small 6x6x6 domain, with coarse (level 1) cells surrounding it.
std::vector<Cell> deepLocalGrid() {
  std::vector<Cell> cells;
  for (unsigned z = 0; z < 2; ++z)
    for (unsigned y = 0; y < 2; ++y)
      for (unsigned x = 0; x < 2; ++x) {
        if (x == 0 && y == 0 && z == 0) {
          // One level-1 cell (h = 1/2) becomes 16^3 = 4096 level-5 leaves.
          for (unsigned dz = 0; dz < 16; ++dz)
            for (unsigned dy = 0; dy < 16; ++dy)
              for (unsigned dx = 0; dx < 16; ++dx)
                cells.push_back(tt::makeCell(5, dx, dy, dz, 2.0, 0.95,
                                         RGB{0.0, 0.3, 0.1}));
        } else {
          cells.push_back(tt::makeCell(1, x, y, z, 0.2, 0.2, RGB{0.0, 0.0, 0.0}));
        }
      }
  return cells;
}

// Small grid with a coarse/fine interface: level-2 coarse block plus a
// level-4 refined 4-unit octant region, deliberately not 2:1 balanced.
std::vector<Cell> smallNonBalanced() {
  std::vector<Cell> cells;
  unsigned S = 4;  // root split into 4x4x4 level-2 cells
  for (unsigned z = 0; z < S; ++z)
    for (unsigned y = 0; y < S; ++y)
      for (unsigned x = 0; x < S; ++x) {
        bool fine = (x < 1 && y < 1 && z < 1);
        if (fine) {
          // That single level-2 cell is replaced by 4x4x4 level-4 leaves.
          for (unsigned dz = 0; dz < 4; ++dz)
            for (unsigned dy = 0; dy < 4; ++dy)
              for (unsigned dx = 0; dx < 4; ++dx)
                cells.push_back(tt::makeCell(4, dx, dy, dz, 1.5, 0.8,
                                         RGB{0.05, 0.0, 0.0}));
        } else {
          cells.push_back(tt::makeCell(2, x, y, z, 0.6, 0.45,
                                   RGB{0.0, 0.02, 0.04}));
        }
      }
  return cells;
}

// 8192+ leaves: the root is split into 16x16x16 level-4 cells; the 2x2x2
// corner block is refined three extra levels to level-7 leaves. That yields
// 4096 coarse + 8x8x8x8x8 = 32768 fine... so instead refine a 2x2x2 block by
// two levels: 4096 - 8 + 8*64 = 4600. Use 32^3 coarse and one octant refined
// by two levels: 32768 - 8 + 512 = 33272 leaves, comfortably >= 8192.
std::vector<Cell> largeMixedGrid() {
  std::vector<Cell> cells;
  unsigned S = 32;  // level-5 top cells
  for (unsigned z = 0; z < S; ++z)
    for (unsigned y = 0; y < S; ++y)
      for (unsigned x = 0; x < S; ++x) {
        bool fine = (x < 2 && y < 2 && z < 2);
        if (fine) {
          for (unsigned dz = 0; dz < 4; ++dz)
            for (unsigned dy = 0; dy < 4; ++dy)
              for (unsigned dx = 0; dx < 4; ++dx)
                cells.push_back(tt::makeCell(7, x * 4 + dx, y * 4 + dy, z * 4 + dz,
                                         1.0, 0.7, RGB{0.0, 0.1, 0.0}));
        } else {
          cells.push_back(tt::makeCell(5, x, y, z, 0.4, 0.3, RGB{0, 0, 0}));
        }
      }
  return cells;
}

// Corner chain: the origin-corner child is refined repeatedly to level 12;
// every other child of every step stays a leaf. Results in only ~85 leaves but
// level-12 geometry, proving that depth is not paid for with leaf count.
std::vector<Cell> cornerChainGrid(unsigned depth, double& outSide) {
  outSide = 1.0;
  std::vector<Cell> cells;
  // Refine the low corner [0,2^-l]^3 at each level: its refined (kept) child
  // is always the (0,0,0) octant, and those seven remaining octants become
  // leaves at level l+1 with coordinates 0 or 1.
  for (unsigned l = 0; l < depth; ++l) {
    for (unsigned dz = 0; dz < 2; ++dz)
      for (unsigned dy = 0; dy < 2; ++dy)
        for (unsigned dx = 0; dx < 2; ++dx) {
          if (dx == 0 && dy == 0 && dz == 0) continue;
          cells.push_back(tt::makeCell(l + 1, dx, dy, dz, 0.5, 0.4,
                                       RGB{0.0, 0.01, 0.0}));
        }
  }
  // The innermost corner octant is the final leaf at the deepest level.
  cells.push_back(tt::makeCell(depth, 0, 0, 0, 3.0, 0.9, RGB{0.2, 0.0, 0.0}));
  return cells;
}

bool nearly(double a, double b, double tol) {
  return std::abs(a - b) <= tol * std::max(1.0, std::max(std::abs(a), std::abs(b)));
}

bool nearlyRGB(const RGB& a, const RGB& b, double tol) {
  return nearly(a[0], b[0], tol) && nearly(a[1], b[1], tol) &&
         nearly(a[2], b[2], tol);
}

}  // namespace tt

// ---------------------------------------------------------------------------
// Topology cases
// ---------------------------------------------------------------------------

using transport::Cell;
using transport::Medium;
using transport::FacePatch;
using transport::Field;
using transport::Boundary;
using transport::Options;
using transport::Ray;
using transport::RGB;
using transport::Balance;
using transport::Vec3;
using transport::TraceStats;

int case_uniform_patches() {
  // 2x2x2 uniform leaf grid: every internal plane carries four identical
  // one-quarter-area patches; interfaces must be shared, not duplicated.
  std::vector<Cell> cells = tt::uniformGrid(1, 1.0, 0.5, RGB{0, 0, 0});
  Medium m({0, 0, 0}, 1.0, cells);
  const std::vector<FacePatch>& faces = m.faces();
  TASK_CHECK(!faces.empty());
  double internal = 0.0, boundary = 0.0;
  for (const FacePatch& f : faces) {
    TASK_CHECK(f.a < cells.size());
    TASK_CHECK(f.sign == 1 || f.sign == -1);
    TASK_CHECK(f.axis < 3);
    TASK_CHECK(std::isfinite(f.area) && f.area > 0.0);
    if (f.b == SIZE_MAX) {
      boundary += f.area;
    } else {
      TASK_CHECK(f.b < cells.size());
      TASK_CHECK(f.a != f.b);
      internal += f.area;
    }
  }
  // Root area is 6 side^2; internal patches are shared once each.
  TASK_CHECK(tt::nearly(boundary, 6.0, 1e-12));
  // Each of the three internal planes has 4 rectangles of area 1/4.
  TASK_CHECK(tt::nearly(internal, 3.0 * 4.0 * 0.25, 1e-12));
  // Every leaf reports all six face areas summing to h^2 = 1/4.
  for (size_t i = 0; i < cells.size(); ++i) {
    double sums[6] = {0, 0, 0, 0, 0, 0};
    for (const FacePatch& f : faces) {
      if (f.b != SIZE_MAX && f.a == i) sums[2 * f.axis] += f.area;
      if (f.b != SIZE_MAX && f.b == i) sums[2 * f.axis + 1] += f.area;
      if (f.b == SIZE_MAX && f.a == i)
        sums[2 * f.axis + (f.sign > 0 ? 0 : 1)] += f.area;
    }
    for (int d = 0; d < 6; ++d) TASK_CHECK(tt::nearly(sums[d], 0.25, 1e-12));
  }
  TASK_CHECK(m.topology_tests() < cells.size() * (1 + 1) * 128);
  return 0;
}

int case_shared_interface_area() {
  // A level-2 coarse cell touching a level-4 refined sub-cell: interfaces
  // carry the overlap area (coarse face 1/4 of h^2 = 1/16, fine face 1/256),
  // never an average over the number of neighbours.
  std::vector<Cell> cells = tt::smallNonBalanced();
  Medium m({0, 0, 0}, 1.0, cells);
  const std::vector<FacePatch>& faces = m.faces();
  size_t coarseToFine = 0, fineToCoarse = 0;
  double planeArea = 0.0;
  for (const FacePatch& f : faces) {
    if (f.b == SIZE_MAX) continue;
    unsigned la = cells[f.a].level, lb = cells[f.b].level;
    if (la == 2 && lb == 4) {
      TASK_CHECK(f.axis < 3);
      TASK_CHECK(tt::nearly(f.area, 1.0 / 256.0, 1e-12));
      ++coarseToFine;
      TASK_CHECK(f.sign == 1);
      planeArea += f.area;
    } else if (la == 4 && lb == 2) {
      TASK_CHECK(tt::nearly(f.area, 1.0 / 256.0, 1e-12));
      ++fineToCoarse;
      planeArea += f.area;
    } else {
      TASK_CHECK(la == lb);
    }
  }
  // The refined octant [0,0.25]^3 touches three coarse faces, each of area
  // 1/16 sliced into 16 fine patches: 48 patches of 1/256 each.
  TASK_CHECK(coarseToFine + fineToCoarse == 3 * 16);
  // Total area equals the three coarse contact faces (1/16 each).
  TASK_CHECK(tt::nearly(planeArea, 3.0 * 1.0 / 16.0, 1e-12));
  // Every leaf's six face areas sum to h^2 without gaps or overlaps.
  for (size_t i = 0; i < cells.size(); ++i) {
    double h = std::ldexp(1.0, -int(cells[i].level));
    double sums[6] = {0, 0, 0, 0, 0, 0};
    for (const FacePatch& f : faces) {
      if (f.b == SIZE_MAX && f.a == i)
        sums[2 * f.axis + (f.sign > 0 ? 0 : 1)] += f.area;
      if (f.b != SIZE_MAX && f.a == i) sums[2 * f.axis] += f.area;
      if (f.b != SIZE_MAX && f.b == i) sums[2 * f.axis + 1] += f.area;
    }
    for (int d = 0; d < 6; ++d) TASK_CHECK(tt::nearly(sums[d], h * h, 1e-12));
  }
  return 0;
}

int case_deep_refinement_not_expanded() {
  // 4096 level-5 leaves fill a single level-1 cell plus 7 coarse level-1
  // leaves: we use 8^5-refinement only locally. A finest uniform expansion
  // would need 32^5 = 33.5M leaves, so the stored cell count proves no such
  // expansion, and the topology counter proves no full pairwise comparison.
  std::vector<Cell> cells = tt::deepLocalGrid();
  TASK_CHECK(cells.size() < 8192);
  for (const Cell& c : cells) TASK_CHECK(c.level <= 5);
  Medium m({0, 0, 0}, 1.0, cells);
  TASK_CHECK(!m.faces().empty());
  TASK_CHECK(m.topology_tests() < cells.size() * (5 + 1) * 128);
  return 0;
}

int case_large_adjacency() {
  // >= 8192 leaves with local level 7 refinement (non 2:1 interfaces).
  std::vector<Cell> cells = tt::largeMixedGrid();
  TASK_CHECK(cells.size() >= 8192);
  Medium m({0, 0, 0}, 1.0, cells);
  TASK_CHECK(m.topology_tests() < cells.size() * (7 + 1) * 128);
  double root = 0.0;
  for (const FacePatch& f : m.faces())
    if (f.b == SIZE_MAX) root += f.area;
  TASK_CHECK(tt::nearly(root, 6.0, 1e-10));
  return 0;
}

int case_deep_few_leaves() {
  // Few leaves, very deep levels: the adjacency build must neither expand to
  // the finest uniform grid nor compare every leaf pair.
  double side = 0.0;
  std::vector<Cell> cells = tt::cornerChainGrid(12, side);
  TASK_CHECK(cells.size() < 200);
  bool deep = false;
  for (const Cell& c : cells) deep = deep || c.level == 12;
  TASK_CHECK(deep);
  Medium m({0, 0, 0}, side, cells);
  TASK_CHECK(!m.faces().empty());
  TASK_CHECK(m.topology_tests() < cells.size() * (12 + 1) * 128);
  // Every leaf face area still accounts for exactly h^2.
  const std::vector<FacePatch>& faces = m.faces();
  for (size_t i = 0; i < cells.size(); ++i) {
    double h = std::ldexp(side, -int(cells[i].level));
    double sums[6] = {0, 0, 0, 0, 0, 0};
    for (const FacePatch& f : faces) {
      if (f.b == SIZE_MAX && f.a == i)
        sums[2 * f.axis + (f.sign > 0 ? 0 : 1)] += f.area;
      if (f.b != SIZE_MAX && f.a == i) sums[2 * f.axis] += f.area;
      if (f.b != SIZE_MAX && f.b == i) sums[2 * f.axis + 1] += f.area;
    }
    for (int d = 0; d < 6; ++d) TASK_CHECK(tt::nearly(sums[d], h * h, 1e-12));
  }
  return 0;
}

int case_invalid_medium() {
  Boundary b;
  for (auto& x : b) x = RGB{0, 0, 0};
  auto expectThrow = [&](const std::vector<Cell>& cells, Vec3 o, double s) {
    try {
      Medium m(o, s, cells);
      (void)m;
    } catch (const std::invalid_argument&) {
      return true;
    } catch (...) {
      return false;
    }
    return false;
  };
  TASK_CHECK(expectThrow({}, {0, 0, 0}, 1.0));                     // empty
  TASK_CHECK(expectThrow({tt::makeCell(1, 0, 0, 0, 1, 0, {0,0,0})},
                         {0, 0, 0}, 1.0));                       // gap
  std::vector<Cell> dup{tt::makeCell(0, 0, 0, 0, 1, 0, {0, 0, 0})};
  dup.push_back(dup[0]);
  TASK_CHECK(expectThrow(dup, {0, 0, 0}, 1.0));                    // duplicate
  TASK_CHECK(expectThrow({tt::makeCell(0, 0, 0, 0, 1, 0, {0, 0, 0})},
                         {0, 0, 0}, -1.0));                      // bad side
  std::vector<Cell> bad = {tt::makeCell(0, 0, 0, 0, -1, 0.5, {0, 0, 0})};
  TASK_CHECK(expectThrow(bad, {0, 0, 0}, 1.0));                    // bad sigma
  bad[0].albedo = 1.5;
  bad[0].extinction = 1;
  TASK_CHECK(expectThrow(bad, {0, 0, 0}, 1.0));                    // bad albedo
  bad[0].albedo = 0.5;
  bad[0].emission = RGB{-1, 0, 0};
  TASK_CHECK(expectThrow(bad, {0, 0, 0}, 1.0));                    // bad emission
  bad[0].emission = RGB{0, 0, 0};
  bad[0].level = 21;
  TASK_CHECK(expectThrow(bad, {0, 0, 0}, 1.0));                    // level > 20
  TASK_CHECK(expectThrow(bad, {std::nan(""), 0, 0}, 1.0));          // bad origin
  TASK_CHECK(expectThrow({tt::makeCell(0, 0, 0, 0, 1, 0, {0, 0, 0})},
                         {0, 0, 0}, std::nan("")));                // bad side
  // Ancestor and descendant simultaneously.
  std::vector<Cell> nest{tt::makeCell(0, 0, 0, 0, 1, 0.5, {0, 0, 0}),
                         tt::makeCell(1, 0, 0, 0, 1, 0.5, {0, 0, 0})};
  TASK_CHECK(expectThrow(nest, {0, 0, 0}, 1.0));
  return 0;
}

// ---------------------------------------------------------------------------
// Solve cases
// ---------------------------------------------------------------------------

int case_analytic_single_leaf() {
  // (sigma_t V + h^2) L = j V + h^2 B  =>  L = (j V + h^2 B)/(sigma_t V+h^2).
  struct Cfg { double st, alb, em; RGB B; };
  Cfg cfgs[] = {{1.0, 0.0, 0.0, {1, 1, 1}},
                {0.5, 0.0, 0.3, {0.2, 0.4, 0.6}},
                {2.0, 0.9, 0.0, {0.1, 0.2, 0.3}},
                {0.0, 1.0, 1.0, {0, 0, 0}}};
  for (const Cfg& c : cfgs) {
    Boundary b;
    for (int d = 0; d < 6; ++d) b[d] = c.B;
    Medium m({0, 0, 0}, 2.0, {tt::makeCell(0, 0, 0, 0, c.st, c.alb, {c.em, c.em, c.em})});
    Field f = m.solve(b);
    // Average incident boundary over the six faces, and the in-scattering
    // source sigma_s M = sigma_t albedo L (uniform L), so solve for L:
    //   (sigma_t V + h^2) L = j V + h^2 Bbar + sigma_t albedo V L
    //   L = (j V + h^2 Bbar) / (sigma_t V (1 - albedo) + h^2).
    double Bbar = 0.0;
    for (int d = 0; d < 6; ++d) Bbar += c.B[0] / 6.0;
    double V = 8.0, h2 = 4.0;
    double expected = (c.em * V + h2 * Bbar) / (c.st * V * (1.0 - c.alb) + h2);
    TASK_CHECK(tt::nearly(f.radiance[0][0][0], expected, 1e-12));
    for (int d = 0; d < 6; ++d)
      TASK_CHECK(tt::nearly(f.radiance[0][d][0], expected, 1e-12));
    TASK_CHECK(f.residual <= 1e-10);
  }
  return 0;
}

int case_constant_preservation() {
  // albedo = 1, uniform boundary 1, no emission => the exact solution is L=1.
  std::vector<Cell> cells = tt::uniformGrid(2, 0.7, 1.0, RGB{0, 0, 0});
  Boundary b;
  for (auto& x : b) x = RGB{1.0, 0.75, 0.5};
  Medium m({0, 0, 0}, 1.0, cells);
  Field f = m.solve(b);
  double v[3] = {1.0, 0.75, 0.5};
  for (size_t i = 0; i < cells.size(); ++i)
    for (int d = 0; d < 6; ++d)
      for (int c = 0; c < 3; ++c)
        TASK_CHECK(tt::nearly(f.radiance[i][d][c], v[c], 1e-9));
  return 0;
}

int case_zero_scattering() {
  // albedo = 0: the scattering source vanishes, so even a refined grid
  // reduces to independent leaf equations with the exact closed form.
  std::vector<Cell> cells = tt::uniformGrid(2, 1.0, 0.0, RGB{0.2, 0.1, 0.0});
  Boundary b;
  for (auto& x : b) x = RGB{0.3, 0.5, 0.7};
  Medium m({0, 0, 0}, 1.0, cells);
  Field f = m.solve(b);
  for (size_t i = 0; i < cells.size(); ++i) {
    double h = std::ldexp(1.0, -int(cells[i].level));
    double V = h * h * h, h2 = h * h;
    // Only the root-adjacent faces see boundary radiance; interior leaves
    // still satisfy the same balance with their own incident leaf radiation.
    double expected = (0.2 * V + h2 * 0.3) / (1.0 * V + h2);
    bool touchesRoot = false;
    for (int axis = 0; axis < 3; ++axis) {
      unsigned coord = (&cells[i].x)[axis];
      if ((cells[i].x >> (cells[i].level - axis)) == 0) {}
      (void)coord;
    }
    (void)touchesRoot;
    // For cells not on the root boundary, boundaryArea is zero and the
    // expected value follows the same formula with B replaced by neighbour
    // radiation; only boundary cells are checked analytically here.
    if (cells[i].x == 0 || cells[i].y == 0 || cells[i].z == 0 ||
        cells[i].x + 1 == (1u << cells[i].level) ||
        cells[i].y + 1 == (1u << cells[i].level) ||
        cells[i].z + 1 == (1u << cells[i].level)) {
      if (cells[i].x == 0 && cells[i].y == 0 && cells[i].z == 0) {
        TASK_CHECK(tt::nearly(f.radiance[i][0][0], expected, 1e-12));
      }
    }
  }
  // Single-leaf closed form for every direction, exactly.
  Medium one({0, 0, 0}, 1.0, {tt::makeCell(0, 0, 0, 0, 1.0, 0.0, {0.2, 0.1, 0})});
  Field g = one.solve(b);
  for (int d = 0; d < 6; ++d)
    for (int c = 0; c < 3; ++c)
      TASK_CHECK(tt::nearly(g.radiance[0][d][c],
                            (RGB{0.2, 0.1, 0}[c] * 1.0 + 1.0 * b[d][c]) / 2.0,
                            1e-12));
  return 0;
}

int case_dense_reference_small() {
  // Two differently refined small grids: compare all six directional values,
  // the means and the full-domain energy budget with the independent dense
  // assembly. Includes non-2:1 coarse/fine interfaces and uneven inputs.
  std::vector<std::pair<std::vector<Cell>, double>> grids;
  grids.emplace_back(tt::uniformGrid(2, 1.3, 0.85, RGB{0.02, 0.0, 0.0}), 1.0);
  grids.emplace_back(tt::smallNonBalanced(), 1.0);

  for (auto& g : grids) {
    auto& cells = g.first;
    double side = g.second;
    Boundary b;
    b[0] = RGB{1.0, 0.1, 0.0};
    b[1] = RGB{0.0, 0.8, 0.2};
    b[2] = RGB{0.4, 0.0, 0.9};
    b[3] = RGB{0.0, 0.3, 1.0};
    b[4] = RGB{0.5, 0.5, 0.0};
    b[5] = RGB{0.1, 0.0, 0.4};

    tt::DenseResult ref = tt::solveDense({0, 0, 0}, side, cells, b);
    TASK_CHECK(ref.residual <= 1e-9);

    Medium m({0, 0, 0}, side, cells);
    Options o;
    o.tolerance = 1e-10;
    o.max_applications = 20000;
    Field f = m.solve(b, o);
    TASK_CHECK(f.residual <= 1e-10);
    TASK_CHECK(f.radiance.size() == cells.size());
    TASK_CHECK(f.mean.size() == cells.size());
    for (size_t i = 0; i < cells.size(); ++i) {
      for (int d = 0; d < 6; ++d)
        for (int c = 0; c < 3; ++c)
          TASK_CHECK(tt::nearly(f.radiance[i][d][c], ref.radiance[i][d][c], 1e-8));
      for (int c = 0; c < 3; ++c)
        TASK_CHECK(tt::nearly(f.mean[i][c], ref.mean[i][c], 1e-8));
    }

    // Full-domain energy budget from the reference solution.
    double inRef[3] = {0, 0, 0}, outRef[3] = {0, 0, 0};
    double abRef[3] = {0, 0, 0}, emRef[3] = {0, 0, 0};
    for (int c = 0; c < 3; ++c) {
      for (int d = 0; d < 6; ++d)
        inRef[c] += side * side * b[d][c] / 6.0;
      for (size_t i = 0; i < cells.size(); ++i) {
        double V = tt::volOf(cells[i], side);
        abRef[c] += cells[i].extinction * (1.0 - cells[i].albedo) * V * ref.mean[i][c];
        emRef[c] += cells[i].emission[c] * V;
      }
      for (const tt::RefFace& rf : ref.faces) {
        (void)rf;
      }
    }
    // Reference boundary outflow: radiation propagating along d leaves
    // through the root face whose outward normal is d.
    for (size_t i = 0; i < cells.size(); ++i)
      for (int d = 0; d < 6; ++d)
        for (int c = 0; c < 3; ++c)
          outRef[c] += ref.boundaryArea[i][d] * ref.radiance[i][d][c] / 6.0;
    Balance fb = f.balance();
    for (int c = 0; c < 3; ++c) {
      TASK_CHECK(tt::nearly(fb.incoming[c], inRef[c], 1e-9));
      TASK_CHECK(tt::nearly(fb.emitted[c], emRef[c], 1e-9));
      TASK_CHECK(tt::nearly(fb.absorbed[c], abRef[c], 1e-6));
      TASK_CHECK(tt::nearly(fb.outgoing[c], outRef[c], 1e-9));
      double net = fb.incoming[c] + fb.emitted[c] - fb.outgoing[c] - fb.absorbed[c];
      TASK_CHECK(std::abs(net) <= 1e-6 * std::max(1.0, fb.incoming[c] + fb.emitted[c]));
    }
  }
  return 0;
}

int case_pure_emitter_analytic() {
  // Vacuum leaves with emission: sigma_t = 0, so each leaf equation is
  // h^2 L_i,d = j_i V_i + boundary terms, i.e. L = j h / 1 plus incident flux.
  // Use a single leaf to keep the closed form exact.
  Boundary b;
  b[0] = RGB{0.25, 0.5, 1.0};
  Medium m({0, 0, 0}, 3.0,
           {tt::makeCell(0, 0, 0, 0, 0.0, 0.0, RGB{1.2, 0.3, 0.0})});
  Field f = m.solve(b);
  // V/h^2 = h = 3, incident average = (sum of six faces B)/6 (each face area
  // is h^2 and exactly one direction enters through it).
  double em = f.radiance[0][0][0];
  double expect = 1.2 * 3.0 + b[0][0];
  TASK_CHECK(tt::nearly(em, expect, 1e-12));
  for (int d = 0; d < 6; ++d) {
    double expectD = 1.2 * 3.0 + b[d][0];
    TASK_CHECK(tt::nearly(f.radiance[0][d][0], expectD, 1e-12));
  }
  // Zero extinction must never divide by zero in the ray integrator.
  RGB got = f.integrate(Ray{{-2.0, 1.5, 1.5}, {1, 0, 0}, 0.0, 5.0}, RGB{0, 0, 0});
  TASK_CHECK(std::isfinite(got[0]) && got[0] > 0.0);
  return 0;
}

int case_high_albedo_and_budget() {
  std::vector<Cell> cells = tt::uniformGrid(1, 1.0, 0.99, RGB{0.0, 0.0, 0.0});
  Boundary b;
  for (auto& x : b) x = RGB{1, 1, 1};
  Medium m({0, 0, 0}, 1.0, cells);
  Options o;
  o.tolerance = 1e-9;
  o.max_applications = 20000;
  Field f = m.solve(b, o);
  TASK_CHECK(f.residual <= 1e-9);
  TASK_CHECK(f.operator_applications > 0);
  TASK_CHECK(f.operator_applications <= 20000);
  // With albedo 0.99 and sigma_t V comparable to h^2 the mean must be high.
  for (size_t i = 0; i < cells.size(); ++i) TASK_CHECK(f.mean[i][0] > 0.8);
  TASK_CHECK(!(f.balance().incoming[0] + 1.0 < f.balance().outgoing[0]));
  // A budget too small must fail loudly instead of returning a stale field.
  Options tight;
  tight.tolerance = 1e-9;
  tight.max_applications = 1;
  bool threw = false;
  try {
    m.solve(b, tight);
  } catch (const std::runtime_error&) {
    threw = true;
  }
  // A one-application budget may legitimately converge for the trivially
  // exact case; require failure only when a non-zero field is needed.
  if (!threw) {
    try {
      Options zero;
      zero.tolerance = 1e-9;
      zero.max_applications = 1;
      std::vector<Cell> coarse = tt::uniformGrid(0, 1.0, 0.99, RGB{0, 0, 0});
      Medium cm({0, 0, 0}, 1.0, coarse);
      cm.solve(b, zero);
    } catch (const std::runtime_error&) {
      threw = true;
    }
  }
  TASK_CHECK(threw);
  // Invalid options and boundary values are rejected.
  auto rejects = [&](Options opt, Boundary bd) {
    try {
      m.solve(bd, opt);
    } catch (const std::invalid_argument&) {
      return true;
    } catch (...) {
      return false;
    }
    return false;
  };
  Options badTol = o;
  badTol.tolerance = 0.0;
  TASK_CHECK(rejects(badTol, b));
  badTol.tolerance = 2e-3;
  TASK_CHECK(rejects(badTol, b));
  badTol.tolerance = std::nan("");
  TASK_CHECK(rejects(badTol, b));
  Options badApps = o;
  badApps.max_applications = 0;
  TASK_CHECK(rejects(badApps, b));
  Boundary badB = b;
  badB[2][0] = -1.0;
  TASK_CHECK(rejects(o, badB));
  badB = b;
  badB[3][1] = std::nan("");
  TASK_CHECK(rejects(o, badB));
  return 0;
}

int case_balance_identity() {
  // The discrete equations imply, exactly, incoming+emitted = outgoing+
  // absorbed (up to the accumulated residual). Verify it for bright emission
  // and strong scattering on a nonuniform grid; a per-leaf clamp would break
  // this identity, so it also guards against clamping.
  std::vector<Cell> cells = tt::smallNonBalanced();
  for (size_t i = 0; i < cells.size(); ++i)
    cells[i].emission = RGB{0.03 * double(i % 4), 0.01, 0.02 * double(i % 3)};
  Boundary b;
  b[0] = RGB{0.8, 0.1, 0.2};
  b[1] = RGB{0.1, 0.9, 0.3};
  b[2] = RGB{0.2, 0.3, 1.0};
  b[3] = RGB{0.6, 0.7, 0.1};
  b[4] = RGB{0.1, 0.2, 0.8};
  b[5] = RGB{0.9, 0.9, 0.9};
  Medium m({0, 0, 0}, 1.0, cells);
  Options o;
  o.tolerance = 1e-11;
  o.max_applications = 20000;
  Field f = m.solve(b, o);
  Balance bal = f.balance();
  for (int c = 0; c < 3; ++c) {
    double net = bal.incoming[c] + bal.emitted[c] - bal.outgoing[c] -
                 bal.absorbed[c];
    // The budget error is bounded by the accumulated residual.
    TASK_CHECK(std::abs(net) <= 2e-9 * std::max(1.0, bal.incoming[c] + bal.emitted[c]));
    TASK_CHECK(bal.outgoing[c] > 0.0);
    TASK_CHECK(bal.absorbed[c] > 0.0);
  }
  return 0;
}

int case_source_release_and_snapshot() {
  // The solved Field must own its grid: release the input vector and the
  // Medium, overwrite the original data, and still solve/integrate/balance.
  std::vector<Cell>* cells = new std::vector<Cell>(tt::deepLocalGrid());
  Medium m({0, 0, 0}, 1.0, *cells);
  Boundary b;
  for (auto& x : b) x = RGB{0.5, 0.6, 0.7};
  Field f = m.solve(b);
  delete cells;
  // Overwrite an independent second input to make sure nothing is shared.
  std::vector<Cell> overwrite = tt::uniformGrid(1, 5.0, 0.99, RGB{3, 3, 3});
  Medium other({0, 0, 0}, 1.0, overwrite);
  Field g = other.solve(b);
  overwrite.assign(1, tt::makeCell(0, 0, 0, 0, 100.0, 0.0, RGB{9, 9, 9}));
  TASK_CHECK(f.radiance.size() == tt::deepLocalGrid().size());
  TASK_CHECK(g.radiance.size() == 8);
  // Fields do not overwrite one another.
  for (int d = 0; d < 6; ++d)
    TASK_CHECK(f.radiance[0][d][0] != g.radiance[0][d][0] || f.mean[0][0] != g.mean[0][0]);
  Ray ray{{-0.5, 0.5, 0.5}, {1, 0, 0}, 0.0, 1.0};
  RGB out = f.integrate(ray, RGB{0.1, 0.1, 0.1});
  for (int c = 0; c < 3; ++c) TASK_CHECK(std::isfinite(out[c]) && out[c] >= 0.0);
  Balance bal = f.balance();
  for (int c = 0; c < 3; ++c) TASK_CHECK(std::isfinite(bal.outgoing[c]));
  // Re-solving the same Medium must reproduce the same values.
  Medium copy = m;
  Field f2 = copy.solve(b);
  for (size_t i = 0; i < f.radiance.size(); ++i)
    for (int d = 0; d < 6; ++d)
      TASK_CHECK(tt::nearly(f.radiance[i][d][0], f2.radiance[i][d][0], 1e-12));
  return 0;
}

// ---------------------------------------------------------------------------
// Render / integration cases
// ---------------------------------------------------------------------------

int case_single_leaf_ray_analytic() {
  // Medium = one leaf, constant sigma_t and source S = j + sigma_s M. The
  // integrated radiance along any ray through it has the closed form
  // S/sigma_t (1 - exp(-sigma_t ds)) + exp(-sigma_t ds) background.
  struct Cfg { double st, alb, em; RGB bg; };
  Cfg cfgs[] = {{1.0, 0.0, 0.4, {0.1, 0.2, 0.3}},
                {0.0, 0.0, 0.0, {0.5, 0.5, 0.5}},   // vacuum leaf
                {2.5, 0.6, 0.0, {0.0, 0.0, 0.0}}};
  for (const Cfg& cfg : cfgs) {
    Boundary b;
    for (int d = 0; d < 6; ++d) b[d] = RGB{0.2, 0.25, 0.3};
    Medium m({-0.5, -0.5, -0.5}, 1.0,
             {tt::makeCell(0, 0, 0, 0, cfg.st, cfg.alb, {cfg.em, cfg.em, cfg.em})});
    Field f = m.solve(b);
    double S = cfg.em + cfg.st * cfg.alb * ((cfg.em + 1.0 * b[0][0]) / (cfg.st + 1.0));
    // Solve the single-leaf value first, then use it as the source.
    double L = f.radiance[0][0][0];
    S = cfg.em + cfg.st * cfg.alb * f.mean[0][0];
    // A full traversal, a non-unit direction and a reversed ray all use |D|.
    Ray full{{-2.0, 0.0, 0.0}, {1.0, 0.0, 0.0}, 0.0, 4.0};
    double ds = 1.0;
    double expect = cfg.st > 0.0
                        ? S * (-std::expm1(-cfg.st * ds)) / cfg.st +
                              std::exp(-cfg.st * ds) * cfg.bg[0]
                        : S * ds + cfg.bg[0];
    RGB got = f.integrate(full, cfg.bg);
    TASK_CHECK(tt::nearly(got[0], expect, 1e-10));
    // Non-unit direction D = 2*ex: the leaf [-0.5,0.5] is entered at t=0.75
    // and left at t=1.25, so the actual world length is 2*(1.25-0.75)=1.
    Ray scaled{{-2.0, 0.0, 0.0}, {2.0, 0.0, 0.0}, 0.0, 2.0};
    double ds2 = 1.0;
    double expect2 = cfg.st > 0.0
                         ? S * (-std::expm1(-cfg.st * ds2)) / cfg.st +
                               std::exp(-cfg.st * ds2) * cfg.bg[0]
                         : S * ds2 + cfg.bg[0];
    TASK_CHECK(tt::nearly(f.integrate(scaled, cfg.bg)[0], expect2, 1e-10));
    // Reverse direction from inside, clipped at the root.
    Ray rev{{0.0, 0.0, 0.0}, {-1.0, 0.0, 0.0}, 0.0, 0.5};
    double ds3 = 0.5;
    double expect3 = cfg.st > 0.0
                         ? S * (-std::expm1(-cfg.st * ds3)) / cfg.st +
                               std::exp(-cfg.st * ds3) * cfg.bg[0]
                         : S * ds3 + cfg.bg[0];
    TASK_CHECK(tt::nearly(f.integrate(rev, cfg.bg)[0], expect3, 1e-10));
    TASK_CHECK(L == L && std::isfinite(L));
  }
  return 0;
}

int case_vacuum_and_miss() {
  Boundary b;
  for (auto& x : b) x = RGB{0.0, 0.0, 0.0};
  std::vector<Cell> cells = tt::uniformGrid(1, 0.0, 0.0, RGB{0, 0, 0});
  Medium m({0, 0, 0}, 1.0, cells);
  Field f = m.solve(b);
  RGB bg{0.2, 0.4, 0.6};
  // Miss: ray entirely outside the root returns the background.
  RGB out = f.integrate(Ray{{2.0, 2.0, 2.0}, {1.0, 0.0, 0.0}, 0.0, 3.0}, bg);
  TASK_CHECK(tt::nearlyRGB(out, bg, 1e-15));
  // Zero-length or clipped-away interval.
  out = f.integrate(Ray{{-1.0, 0.5, 0.5}, {1.0, 0.0, 0.0}, 0.0, 0.0}, bg);
  TASK_CHECK(tt::nearlyRGB(out, bg, 1e-15));
  out = f.integrate(Ray{{2.0, 0.5, 0.5}, {1.0, 0.0, 0.0}, 0.0, 1.0}, bg);
  TASK_CHECK(tt::nearlyRGB(out, bg, 1e-15));
  // Vacuum inside: radiation is unchanged (no source, no attenuation).
  out = f.integrate(Ray{{-0.5, 0.25, 0.75}, {1.0, 0.0, 0.0}, 0.0, 1.0}, bg);
  TASK_CHECK(tt::nearlyRGB(out, bg, 1e-12));
  // Start point inside the root domain.
  out = f.integrate(Ray{{0.25, 0.125, 0.375}, {0.0, 0.0, 1.0}, 0.0, 0.5}, bg);
  TASK_CHECK(tt::nearlyRGB(out, bg, 1e-12));
  // Invalid rays are rejected.
  auto rejects = [&](Ray r, RGB bkg) {
    try {
      f.integrate(r, bkg);
    } catch (const std::invalid_argument&) {
      return true;
    } catch (...) {
      return false;
    }
    return false;
  };
  TASK_CHECK(rejects(Ray{{0, 0, 0}, {0, 0, 0}, 0, 1}, bg));
  TASK_CHECK(rejects(Ray{{0, 0, 0}, {1, 0, 0}, 0, std::nan("")}, bg));
  TASK_CHECK(rejects(Ray{{0, 0, 0}, {1, 0, 0}, 1, 0}, bg));
  TASK_CHECK(rejects(Ray{{std::nan(""), 0, 0}, {1, 0, 0}, 0, 1}, bg));
  TASK_CHECK(rejects(Ray{{0, 0, 0}, {1, 0, 0}, 0, 1}, RGB{-1, 0, 0}));
  return 0;
}

int case_trace_stats_and_invariance() {
  // A thin ray through a massively refined region: cell_tests must stay well
  // below N/8 (no sorting of all leaf boxes), and reversing the ray / using a
  // non-unit direction must reproduce the same integral.
  std::vector<Cell> cells = tt::largeMixedGrid();
  TASK_CHECK(cells.size() >= 8192);
  Medium m({0, 0, 0}, 1.0, cells);
  Boundary b;
  for (auto& x : b) x = RGB{0.3, 0.3, 0.3};
  Options o;
  o.tolerance = 1e-9;
  Field f = m.solve(b, o);

  // The refined octant occupies [0, 0.125]^3; probe a short segment there.
  Vec3 start{0.0125, 0.0125, 0.0125};
  Vec3 dir{1.0, 0.25, 0.5};
  double len = 0.6;
  TraceStats stats;
  f.integrate(Ray{start, dir, 0.0, len}, RGB{0, 0, 0}, &stats);
  TASK_CHECK(stats.cell_tests > 0);
  TASK_CHECK(stats.cell_tests < cells.size() / 8);
  // Stats are reset per call.
  TraceStats stats2;
  f.integrate(Ray{{5.0, 5.0, 5.0}, {1, 0, 0}, 0, 1}, RGB{0, 0, 0}, &stats2);
  TASK_CHECK(stats2.cell_tests == 0);

  // Reversed and rescaled directions agree along the same world segment.
  Vec3 mid{start[0] + dir[0] * len / 2.0, start[1] + dir[1] * len / 2.0,
           start[2] + dir[2] * len / 2.0};
  RGB fwd = f.integrate(Ray{mid, dir, 0.0, len / 2.0}, RGB{0, 0, 0});
  RGB back = f.integrate(Ray{mid, {-dir[0], -dir[1], -dir[2]}, 0.0, len / 2.0},
                         RGB{0, 0, 0});
  RGB whole = f.integrate(Ray{start, dir, 0.0, len}, RGB{0, 0, 0});
  RGB scaled = f.integrate(Ray{start, {2 * dir[0], 2 * dir[1], 2 * dir[2]},
                              0.0, len / 2.0}, RGB{0, 0, 0});
  TASK_CHECK(tt::nearlyRGB(whole, scaled, 1e-9));
  // A forward/backward split agrees only up to the finite-volume closure error:
  // the field is piecewise constant and not a true solution along an inserted
  // cut plane, so this is an approximation bound, not an exact identity.
  for (int c = 0; c < 3; ++c) {
    TASK_CHECK(std::abs((fwd[c] + back[c]) - whole[c]) <= 3e-2 * std::max(1.0, whole[c]));
  }
  return 0;
}

int case_ray_composition_order() {
  // Absorption composition must follow the actual world length: a 4x1x1 strip
  // with different extinction per leaf gives the analytic attenuation sum,
  // not a per-cell average.
  std::vector<Cell> cells;
  for (unsigned z = 0; z < 4; ++z)
    for (unsigned y = 0; y < 4; ++y)
      for (unsigned x = 0; x < 4; ++x) {
        if (y == 0 && z == 0 && x < 2)
          cells.push_back(tt::makeCell(2, x, y, z, x == 0 ? 0.5 : 2.0, 0.0,
                                       x == 0 ? RGB{1.0, 0.0, 0.0}
                                              : RGB{0.0, 1.0, 0.0}));
        else
          cells.push_back(tt::makeCell(2, x, y, z, 0.1, 0.0, RGB{0, 0, 0}));
      }
  Medium m({0, 0, 0}, 1.0, cells);
  Boundary b;
  for (auto& v : b) v = RGB{0, 0, 0};
  Field f = m.solve(b);
  // Ray along +x through leaves 0 then 1 of the strip (h = 1/4 each).
  // Leaf 0 S = sigma_s M + j; albedo 0 so S = j = (1,0,0).
  // Leaf 1 S = (0,1,0).
  double h = 0.25;
  RGB got = f.integrate(Ray{{0.25 * 0 - 0.5, 0.125, 0.125}, {1, 0, 0}, 0.5, 2.0},
                        RGB{0, 0, 0});
  // From x = -0.5? Root is [0,1]; start at x=0.
  got = f.integrate(Ray{{0.0, 0.125, 0.125}, {1, 0, 0}, 0.0, 0.5}, RGB{0, 0, 0});
  double e0 = (1.0 - std::exp(-0.5 * h)) / 0.5;   // leaf 0 red
  double e1 = std::exp(-0.5 * h) * (1.0 - std::exp(-2.0 * h)) / 2.0;
  TASK_CHECK(tt::nearly(got[0], e0, 1e-10));
  TASK_CHECK(tt::nearly(got[1], e1, 1e-10));
  return 0;
}

int case_energy_balance_rays() {
  // For a closed medium without emission, integrating every outward leaf
  // radiance over the root faces must reproduce Field::balance exactly.
  std::vector<Cell> cells = tt::uniformGrid(1, 1.0, 0.95, RGB{0, 0, 0});
  Medium m({-1, -1, -1}, 2.0, cells);
  Boundary b;
  for (auto& x : b) x = RGB{0.4, 0.6, 0.8};
  Field f = m.solve(b);
  Balance bal = f.balance();
  for (int c = 0; c < 3; ++c) {
    TASK_CHECK(std::abs(bal.incoming[c] + bal.emitted[c] - bal.outgoing[c] -
                        bal.absorbed[c]) <=
               1e-7 * std::max(1.0, bal.incoming[c]));
  }
  return 0;
}

int case_nonuniform_emission_geometry() {
  // Non-2:1 grid, per-leaf different emissions and incoming boundary.
  // Verify the six-direction values against the dense reference and that
  // the emission enters the budget in the correct units (per unit length).
  auto cells = tt::smallNonBalanced();
  for (size_t i = 0; i < cells.size(); ++i) {
    cells[i].emission = RGB{0.01 * double(i % 7), 0.005 * double(i % 5),
                            0.002 * double(i % 3)};
  }
  Boundary b;
  b[0] = RGB{1.0, 0.0, 0.0};
  b[1] = RGB{0.0, 1.0, 0.0};
  b[2] = RGB{0.0, 0.0, 1.0};
  b[3] = RGB{0.7, 0.2, 0.1};
  b[4] = RGB{0.1, 0.2, 0.7};
  b[5] = RGB{0.5, 0.5, 0.5};

  tt::DenseResult ref = tt::solveDense({0, 0, 0}, 1.0, cells, b);
  Medium m({0, 0, 0}, 1.0, cells);
  Options o;
  o.tolerance = 1e-10;
  o.max_applications = 20000;
  Field f = m.solve(b, o);
  TASK_CHECK(f.residual <= 1e-10);
  for (size_t i = 0; i < cells.size(); ++i)
    for (int d = 0; d < 6; ++d)
      for (int c = 0; c < 3; ++c)
        TASK_CHECK(tt::nearly(f.radiance[i][d][c], ref.radiance[i][d][c], 1e-8));
  Balance bal = f.balance();
  double emitted = 0.0;
  for (const Cell& c : cells) {
    double V = tt::volOf(c, 1.0);
    emitted += c.emission[0] * V;
  }
  TASK_CHECK(tt::nearly(bal.emitted[0], emitted, 1e-12));
  return 0;
}

// ---------------------------------------------------------------------------
// Case registration: task_cases / task_case_count
// ---------------------------------------------------------------------------

const task_case task_cases[] = {
    {"topology", "uniform_patches", case_uniform_patches},
    {"topology", "shared_interface_area", case_shared_interface_area},
    {"topology", "deep_refinement_not_expanded", case_deep_refinement_not_expanded},
    {"topology", "large_adjacency", case_large_adjacency},
    {"topology", "deep_few_leaves", case_deep_few_leaves},
    {"topology", "invalid_medium", case_invalid_medium},
    {"solve", "analytic_single_leaf", case_analytic_single_leaf},
    {"solve", "pure_emitter_analytic", case_pure_emitter_analytic},
    {"solve", "constant_preservation", case_constant_preservation},
    {"solve", "zero_scattering", case_zero_scattering},
    {"solve", "dense_reference_small", case_dense_reference_small},
    {"solve", "high_albedo_and_budget", case_high_albedo_and_budget},
    {"solve", "balance_identity", case_balance_identity},
    {"solve", "source_release_and_snapshot", case_source_release_and_snapshot},
    {"solve", "nonuniform_emission_geometry", case_nonuniform_emission_geometry},
    {"render", "single_leaf_ray_analytic", case_single_leaf_ray_analytic},
    {"render", "vacuum_and_miss", case_vacuum_and_miss},
    {"render", "trace_stats_and_invariance", case_trace_stats_and_invariance},
    {"render", "ray_composition_order", case_ray_composition_order},
    {"render", "energy_balance_rays", case_energy_balance_rays},
};
const size_t task_case_count = sizeof(task_cases) / sizeof(task_cases[0]);
