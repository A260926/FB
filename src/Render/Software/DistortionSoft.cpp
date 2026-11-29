/*
 * SoftGLRender
 * @author 	: keith@robot9.me
 *
 */

#include "DistortionSoft.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <vector>

namespace SoftGL {
namespace {

constexpr double kWeightSumLimit = 0.95;
constexpr double kWeightSlack = 1e-5;      // tolerates float rounding in shader output
constexpr double kColorSlack = 1e-5;
constexpr double kTargetErrorBound = 5e-7; // certified bound, safely below the required 1e-6
constexpr int kMaxIterations = 200000;

inline bool isFinite(float v) {
  return std::isfinite(v);
}

bool validateCapture(const DistortionCaptureSoft &capture) {
  if (capture.width <= 0 || capture.height <= 0 || capture.sampleCount <= 0) {
    return false;
  }
  const uint64_t planeSize = (uint64_t) capture.width * (uint64_t) capture.height * (uint64_t) capture.sampleCount;
  if (capture.background.size() != planeSize || capture.backgroundDepth.size() != planeSize) {
    return false;
  }
  for (float d : capture.backgroundDepth) {
    if (!isFinite(d)) {
      return false;
    }
  }
  for (const auto &f : capture.fragments) {
    if (f.x < 0 || f.y < 0 || f.x >= capture.width || f.y >= capture.height) {
      return false;
    }
    if (f.sample < 0 || f.sample >= capture.sampleCount) {
      return false;
    }
    if (!isFinite(f.depth)) {
      return false;
    }
    if (!isFinite(f.transmissionOffset.x) || !isFinite(f.transmissionOffset.y) ||
        !isFinite(f.reflectionOffset.x) || !isFinite(f.reflectionOffset.y)) {
      return false;
    }
    for (int c = 0; c < 3; c++) {
      float l = f.localColor[c];
      float t = f.transmissionWeight[c];
      float r = f.reflectionWeight[c];
      if (!isFinite(l) || l < -kColorSlack || l > 1.f + kColorSlack) {
        return false;
      }
      if (!isFinite(t) || !isFinite(r)) {
        return false;
      }
      if (t < -kWeightSlack || r < -kWeightSlack) {
        return false;
      }
      if ((double) t + (double) r > kWeightSumLimit + kWeightSlack) {
        return false;
      }
    }
  }
  return true;
}

struct LayerEntry {
  float depth = 0.f;
  uint64_t surfaceId = 0;
  int record = -1;
};

struct RawEdge {
  int node = -1;
  double c[3] = {0.0, 0.0, 0.0};
};

struct SolverRow {
  std::vector<RawEdge> edges; // sorted by node, zero coefficients removed
  double b[3] = {0.0, 0.0, 0.0};
};

// First index with entries[idx].depth > depth.
inline int firstGreater(const std::vector<LayerEntry> &entries, float depth) {
  int lo = 0;
  int hi = (int) entries.size();
  while (lo < hi) {
    int mid = (lo + hi) >> 1;
    if (entries[mid].depth <= depth) {
      lo = mid + 1;
    } else {
      hi = mid;
    }
  }
  return lo;
}

// First index with entries[idx].depth >= depth.
inline int firstNotLess(const std::vector<LayerEntry> &entries, float depth) {
  int lo = 0;
  int hi = (int) entries.size();
  while (lo < hi) {
    int mid = (lo + hi) >> 1;
    if (entries[mid].depth < depth) {
      lo = mid + 1;
    } else {
      hi = mid;
    }
  }
  return lo;
}

// Transmission: nearest strictly deeper slice, only if it is in front of the
// tap's opaque surface.  Ties are resolved by the (depth, surfaceId) ordering,
// i.e. the smallest surfaceId wins.
const LayerEntry *findTransmission(const std::vector<LayerEntry> &entries, float refDepth, float opaqueDepth) {
  if (!(opaqueDepth > refDepth)) {
    return nullptr;
  }
  int idx = firstGreater(entries, refDepth);
  if (idx >= (int) entries.size()) {
    return nullptr;
  }
  if (!(entries[idx].depth < opaqueDepth)) {
    return nullptr;
  }
  return &entries[idx];
}

// Reflection: nearest strictly nearer slice, only if it is in front of the
// tap's opaque surface.  Ties choose the smallest surfaceId.
const LayerEntry *findReflection(const std::vector<LayerEntry> &entries, float refDepth, float opaqueDepth) {
  float limit = std::min(refDepth, opaqueDepth);
  int idx = firstNotLess(entries, limit) - 1;
  if (idx < 0) {
    return nullptr;
  }
  float bestDepth = entries[idx].depth;
  int first = firstNotLess(entries, bestDepth);
  return &entries[first];
}

} // namespace

bool validateDistortionCapture(const DistortionCaptureSoft &capture) {
  return validateCapture(capture);
}

DistortionImageSoft resolveDistortion(const DistortionCaptureSoft &capture) {
  DistortionImageSoft out;
  out.residual = std::numeric_limits<double>::infinity();
  out.errorBound = std::numeric_limits<double>::infinity();

  if (!validateCapture(capture)) {
    return out;
  }

  const int width = capture.width;
  const int height = capture.height;
  const int samples = capture.sampleCount;
  const uint64_t planeSize = (uint64_t) width * (uint64_t) height * (uint64_t) samples;
  const int recordCount = (int) capture.fragments.size();

  // ---------------------------------------------------------------------
  // 1. Build the per-target-sample layer index exactly once.
  // ---------------------------------------------------------------------
  std::vector<std::vector<LayerEntry>> layerLists(planeSize);
  for (int r = 0; r < recordCount; r++) {
    const auto &f = capture.fragments[r];
    uint64_t plane = ((uint64_t) f.y * width + f.x) * samples + f.sample;
    layerLists[plane].push_back(LayerEntry{f.depth, f.surfaceId, r});
  }
  for (auto &list : layerLists) {
    std::sort(list.begin(), list.end(), [](const LayerEntry &a, const LayerEntry &b) {
      if (a.depth != b.depth) {
        return a.depth < b.depth;
      }
      return a.surfaceId < b.surfaceId;
    });
  }

  // ---------------------------------------------------------------------
  // 2. Fix the sparse dependency graph before any solving happens.
  // ---------------------------------------------------------------------
  std::vector<SolverRow> rows(recordCount);
  size_t successorQueries = 0;

  for (int r = 0; r < recordCount; r++) {
    const auto &f = capture.fragments[r];
    SolverRow &row = rows[r];

    const float opaqueDepth = capture.backgroundDepth[((uint64_t) f.y * width + f.x) * samples + f.sample];
    const glm::vec2 center((float) f.x + 0.5f, (float) f.y + 0.5f);

    double fallbackT[3] = {0.0, 0.0, 0.0};
    double fallbackR[3] = {0.0, 0.0, 0.0};

    struct BranchSpec {
      glm::vec2 offset;
      bool transmission;
      double *fallback;
    };
    BranchSpec branches[2] = {
        {f.transmissionOffset, true, fallbackT},
        {f.reflectionOffset, false, fallbackR},
    };

    for (const auto &branch : branches) {
      const glm::vec2 coord = center + branch.offset;
      const float gx = coord.x - 0.5f;
      const float gy = coord.y - 0.5f;

      // Guard against overflowing the integer floor for extreme (but finite)
      // offsets: such taps are simply outside the attachment.
      if (!(std::abs(gx) < 1e9f) || !(std::abs(gy) < 1e9f)) {
        successorQueries += 4; // every tap contributes black
        continue;
      }

      const int baseX = (int) std::floor(gx);
      const int baseY = (int) std::floor(gy);
      const float fx = gx - (float) baseX;
      const float fy = gy - (float) baseY;

      const float tapW[4] = {
          (1.f - fx) * (1.f - fy),
          fx * (1.f - fy),
          (1.f - fx) * fy,
          fx * fy,
      };
      const int tapX[4] = {baseX, baseX + 1, baseX, baseX + 1};
      const int tapY[4] = {baseY, baseY, baseY + 1, baseY + 1};

      for (int t = 0; t < 4; t++) {
        successorQueries++;
        const int tx = tapX[t];
        const int ty = tapY[t];
        const double w = tapW[t];

        if (tx < 0 || ty < 0 || tx >= width || ty >= height) {
          // Out-of-bounds taps are black and are not renormalized.
          continue;
        }

        const uint64_t plane = ((uint64_t) ty * width + tx) * samples + f.sample;
        const auto &list = layerLists[plane];
        const float tapOpaque = capture.backgroundDepth[plane];

        const LayerEntry *hit = branch.transmission
            ? findTransmission(list, f.depth, tapOpaque)
            : findReflection(list, f.depth, tapOpaque);

        if (hit) {
          RawEdge edge;
          edge.node = hit->record;
          if (branch.transmission) {
            for (int c = 0; c < 3; c++) {
              edge.c[c] = (double) f.transmissionWeight[c] * w;
            }
          } else {
            for (int c = 0; c < 3; c++) {
              edge.c[c] = (double) f.reflectionWeight[c] * w;
            }
          }
          if (edge.c[0] != 0.0 || edge.c[1] != 0.0 || edge.c[2] != 0.0) {
            row.edges.push_back(edge);
          }
        } else {
          const bool opaqueInDirection = branch.transmission ? (tapOpaque > f.depth) : (tapOpaque < f.depth);
          if (opaqueInDirection) {
            // The branch looks at the frozen background and is scaled by the
            // branch weight, exactly like a sampled layer color.
            const glm::vec3 &bg = capture.background[plane];
            if (branch.transmission) {
              for (int c = 0; c < 3; c++) {
                branch.fallback[c] += w * (double) f.transmissionWeight[c] * (double) bg[c];
              }
            } else {
              for (int c = 0; c < 3; c++) {
                branch.fallback[c] += w * (double) f.reflectionWeight[c] * (double) bg[c];
              }
            }
          }
          // otherwise the tap contributes black (also scaled by the branch
          // weight, which is zero for the black contribution)
        }
      }
    }

    // Merge edges that share a node so the graph has one entry per dependency.
    std::sort(row.edges.begin(), row.edges.end(),
              [](const RawEdge &a, const RawEdge &b) { return a.node < b.node; });
    std::vector<RawEdge> merged;
    merged.reserve(row.edges.size());
    for (const auto &e : row.edges) {
      if (!merged.empty() && merged.back().node == e.node) {
        for (int c = 0; c < 3; c++) {
          merged.back().c[c] += e.c[c];
        }
      } else {
        merged.push_back(e);
      }
    }
    // Drop dependencies whose merged coefficients vanish in every channel.
    merged.erase(std::remove_if(merged.begin(), merged.end(),
                                [](const RawEdge &e) {
                                  return e.c[0] == 0.0 && e.c[1] == 0.0 && e.c[2] == 0.0;
                                }),
                 merged.end());
    row.edges.swap(merged);

    for (int c = 0; c < 3; c++) {
      row.b[c] = (1.0 - (double) f.transmissionWeight[c] - (double) f.reflectionWeight[c]) *
                     (double) f.localColor[c] +
                 fallbackT[c] + fallbackR[c];
    }
  }

  // Matrix structural non-zeros: diagonal plus distinct non-zero off-diagonals.
  size_t matrixNonZeros = (size_t) recordCount;
  double maxRowSum = 0.0;
  bool validGraph = true;
  std::array<double, 3> channelMax = {0.0, 0.0, 0.0};
  for (const auto &row : rows) {
    std::array<double, 3> sum = {0.0, 0.0, 0.0};
    for (const auto &e : row.edges) {
      bool any = false;
      for (int c = 0; c < 3; c++) {
        sum[c] += std::fabs(e.c[c]);
        if (e.c[c] != 0.0) {
          any = true;
        }
      }
      if (any) {
        matrixNonZeros++;
      }
    }
    for (int c = 0; c < 3; c++) {
      channelMax[c] = std::max(channelMax[c], sum[c]);
    }
  }
  maxRowSum = std::max(channelMax[0], std::max(channelMax[1], channelMax[2]));
  if (!(maxRowSum < 1.0)) {
    validGraph = false;
  }

  out.width = width;
  out.height = height;
  out.recordCount = (size_t) recordCount;
  out.successorQueries = successorQueries;
  out.matrixNonZeros = matrixNonZeros;

  // ---------------------------------------------------------------------
  // 3. Solve the fixed sparse system to its unique fixed point.
  //    Every row sums to at most 0.95, so A = I - M is strictly row
  //    diagonally dominant and Gauss-Seidel converges for any start.
  // ---------------------------------------------------------------------
  if (!validGraph) {
    return out;
  }

  std::vector<std::array<double, 3>> solution((size_t) recordCount);
  for (int r = 0; r < recordCount; r++) {
    for (int c = 0; c < 3; c++) {
      solution[r][c] = rows[r].b[c];
    }
  }

  const double denom = 1.0 - maxRowSum;
  double residual = 0.0;
  int iterations = 0;
  bool converged = (recordCount == 0);

  if (recordCount == 0) {
    residual = 0.0;
  } else {
    for (int iter = 1; iter <= kMaxIterations; iter++) {
      for (int r = 0; r < recordCount; r++) {
        const SolverRow &row = rows[r];
        for (int c = 0; c < 3; c++) {
          double val = row.b[c];
          for (const auto &e : row.edges) {
            val += e.c[c] * solution[e.node][c];
          }
          solution[r][c] = val;
        }
      }

      double maxRes = 0.0;
      for (int r = 0; r < recordCount; r++) {
        const SolverRow &row = rows[r];
        for (int c = 0; c < 3; c++) {
          double applied = solution[r][c];
          for (const auto &e : row.edges) {
            applied -= e.c[c] * solution[e.node][c];
          }
          double res = std::fabs(row.b[c] - applied);
          maxRes = std::max(maxRes, res);
        }
      }
      residual = maxRes;
      iterations = iter;
      if (residual / denom <= kTargetErrorBound) {
        converged = true;
        break;
      }
      if (!std::isfinite(residual)) {
        break;
      }
    }
  }

  if (!converged) {
    out.iterations = iterations;
    out.residual = residual;
    out.errorBound = std::numeric_limits<double>::infinity();
    return out; // no partial image is published
  }

  out.residual = residual;
  out.errorBound = residual / denom;
  out.iterations = iterations;

  // ---------------------------------------------------------------------
  // 4. Composite the final image: per sample take the frontmost layer (or
  //    the frozen background), then average over the samples.
  // ---------------------------------------------------------------------
  out.pixels.resize((size_t) width * (size_t) height);
  for (int y = 0; y < height; y++) {
    for (int x = 0; x < width; x++) {
      double accum[3] = {0.0, 0.0, 0.0};
      for (int s = 0; s < samples; s++) {
        const uint64_t plane = ((uint64_t) y * width + x) * samples + s;
        const auto &list = layerLists[plane];
        if (!list.empty()) {
          const auto &front = list.front(); // sorted by (depth, surfaceId)
          for (int c = 0; c < 3; c++) {
            accum[c] += solution[front.record][c];
          }
        } else {
          const glm::vec3 &bg = capture.background[plane];
          for (int c = 0; c < 3; c++) {
            accum[c] += (double) bg[c];
          }
        }
      }
      glm::vec3 color((float) (accum[0] / samples),
                      (float) (accum[1] / samples),
                      (float) (accum[2] / samples));
      out.pixels[(size_t) y * width + x] = color;
    }
  }

  return out;
}

} // namespace SoftGL
