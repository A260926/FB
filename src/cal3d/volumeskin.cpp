//****************************************************************************//
// volumeskin.cpp                                                            //
// Tetrahedral-cage volume-corrected skinning path (see volumeskin.h and      //
// task_support/volume-contract.md).  C++17 + standard library only.         //
//****************************************************************************//

#include "cal3d/volumeskin.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <stdexcept>
#include <utility>
#include <vector>

#include "cal3d/bonetransform.h"
#include "cal3d/physique.h"
#include "cal3d/skeleton.h"
#include "cal3d/submesh.h"

namespace {

// ---------------------------------------------------------------------------
// Small double-precision vector math used by the cage solver and oracles.
// ---------------------------------------------------------------------------

struct D3 {
    double x = 0.0;
    double y = 0.0;
    double z = 0.0;

    D3() = default;
    D3(double x_, double y_, double z_) : x(x_), y(y_), z(z_) {}

    D3 operator+(const D3& o) const { return D3(x + o.x, y + o.y, z + o.z); }
    D3 operator-(const D3& o) const { return D3(x - o.x, y - o.y, z - o.z); }
    D3 operator*(double s) const { return D3(x * s, y * s, z * s); }
    D3& operator+=(const D3& o) { x += o.x; y += o.y; z += o.z; return *this; }
    D3& operator-=(const D3& o) { x -= o.x; y -= o.y; z -= o.z; return *this; }
};

inline double dot3(const D3& a, const D3& b) {
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

inline D3 cross3(const D3& a, const D3& b) {
    return D3(
        a.y * b.z - a.z * b.y,
        a.z * b.x - a.x * b.z,
        a.x * b.y - a.y * b.x);
}

inline double norm3(const D3& a) { return std::sqrt(dot3(a, a)); }

inline bool finite3(const D3& a) {
    return std::isfinite(a.x) && std::isfinite(a.y) && std::isfinite(a.z);
}

inline D3 d3(const CalVector& v) { return D3(static_cast<double>(v.x),
                                              static_cast<double>(v.y),
                                              static_cast<double>(v.z)); }

// Signed directed tetrahedron volume for corner ordering (a,b,c,d):
// V = det(b-a, c-a, d-a) / 6.  The sign follows the stored cell ordering.
inline double tetraVolume(const D3& a, const D3& b, const D3& c, const D3& d) {
    return dot3(b - a, cross3(c - a, d - a)) / 6.0;
}

inline D3 transformPointPalette(const BoneTransform& m, const D3& p) {
    // BoneTransform stores the 3x4 skinning matrix: rows hold the basis rows
    // and the translation in the w component.
    return D3(
        static_cast<double>(m.rowx.x) * p.x + static_cast<double>(m.rowx.y) * p.y
            + static_cast<double>(m.rowx.z) * p.z + static_cast<double>(m.rowx.w),
        static_cast<double>(m.rowy.x) * p.x + static_cast<double>(m.rowy.y) * p.y
            + static_cast<double>(m.rowy.z) * p.z + static_cast<double>(m.rowy.w),
        static_cast<double>(m.rowz.x) * p.x + static_cast<double>(m.rowz.y) * p.y
            + static_cast<double>(m.rowz.z) * p.z + static_cast<double>(m.rowz.w));
}

struct CageEnergyProblem {
    const std::vector<std::array<size_t, 4>>& cells;
    const std::vector<double>& restVolume;
    double volumeWeight; // lambda * L^2
};

double cageEnergy(const std::vector<D3>& x, const std::vector<D3>& y,
                  const CageEnergyProblem& problem) {
    double energy = 0.0;
    for (size_t i = 0; i < x.size(); ++i) {
        D3 d = x[i] - y[i];
        energy += 0.5 * dot3(d, d);
    }
    for (size_t t = 0; t < problem.cells.size(); ++t) {
        const auto& c = problem.cells[t];
        const double v = tetraVolume(x[c[0]], x[c[1]], x[c[2]], x[c[3]]);
        const double r = v / problem.restVolume[t] - 1.0;
        energy += 0.5 * problem.volumeWeight * r * r;
    }
    return energy;
}

// Full gradient of E with respect to every cage point.  Pinned entries are
// still computed here; the optimizer simply never updates those coordinates.
void cageGradient(const std::vector<D3>& x, const std::vector<D3>& y,
                  const CageEnergyProblem& problem, std::vector<D3>& gradient) {
    const size_t n = x.size();
    gradient.assign(n, D3(0.0, 0.0, 0.0));

    for (size_t i = 0; i < n; ++i) {
        gradient[i] = x[i] - y[i];
    }

    for (size_t t = 0; t < problem.cells.size(); ++t) {
        const auto& c = problem.cells[t];
        const D3& a = x[c[0]];
        const D3& b = x[c[1]];
        const D3& cc = x[c[2]];
        const D3& d = x[c[3]];

        const D3 u = b - a;
        const D3 v = cc - a;
        const D3 w = d - a;
        const double volume = dot3(u, cross3(v, w)) / 6.0;
        const double relative = volume / problem.restVolume[t] - 1.0;

        // dE_vol/d(corner) = volumeWeight * r / Vrest * dV/d(corner)
        const double k = problem.volumeWeight * relative / problem.restVolume[t];

        // Gradients of the directed volume V = det(u,v,w)/6 with respect to
        // the four corners (translation invariance gives the a corner as the
        // negative sum of the other three).
        const D3 gB = cross3(v, w) * (1.0 / 6.0);
        const D3 gC = cross3(w, u) * (1.0 / 6.0);
        const D3 gD = cross3(u, v) * (1.0 / 6.0);
        const D3 gA = (gB + gC + gD) * (-1.0);

        gradient[c[0]] += gA * k;
        gradient[c[1]] += gB * k;
        gradient[c[2]] += gC * k;
        gradient[c[3]] += gD * k;
    }
}

bool everyCellPositiveVolume(const std::vector<D3>& x,
                             const std::vector<std::array<size_t, 4>>& cells) {
    for (const auto& c : cells) {
        const double v = tetraVolume(x[c[0]], x[c[1]], x[c[2]], x[c[3]]);
        if (!(v > 0.0) || !std::isfinite(v)) {
            return false;
        }
    }
    return true;
}

bool allFinitePositions(const std::vector<D3>& x) {
    for (const D3& p : x) {
        if (!finite3(p)) return false;
    }
    return true;
}

std::vector<D3> lbsCagePoints(const CalVolumeBinding& binding,
                             const CalSkeleton& skeleton) {
    const size_t n = binding.cage.rest.size();
    std::vector<D3> y(n, D3(0.0, 0.0, 0.0));
    for (size_t i = 0; i < n; ++i) {
        const D3 rest = d3(binding.cage.rest[i]);
        for (const CalCoreSubmesh::Influence& influence : binding.cage.weights[i]) {
            const BoneTransform& transform = skeleton.boneTransforms[influence.boneId];
            y[i] += transformPointPalette(transform, rest)
                    * static_cast<double>(influence.weight);
        }
    }
    return y;
}

// ---------------------------------------------------------------------------
// L-BFGS solver over the free (non-pinned) coordinates with backtracking
// line search.  Every accepted step is required to keep every tetrahedron
// strictly positively oriented and to decrease the energy (Armijo).  The
// initial point is y and is never used as the next frame's starting value.
// ---------------------------------------------------------------------------

struct SolverResult {
    bool ok = false;
    bool converged = false;
    size_t iterations = 0;
    std::vector<double> acceptedEnergy;
    std::vector<D3> x;
    std::string error;
};

double reducedGradientNorm(const std::vector<D3>& fullGradient,
                          const std::vector<size_t>& freePoints) {
    double sumSquared = 0.0;
    for (size_t index : freePoints) {
        sumSquared += dot3(fullGradient[index], fullGradient[index]);
    }
    return std::sqrt(sumSquared);
}

std::vector<double> toReduced(const std::vector<D3>& x,
                             const std::vector<size_t>& freePoints) {
    std::vector<double> z(freePoints.size() * 3, 0.0);
    for (size_t f = 0; f < freePoints.size(); ++f) {
        const D3& p = x[freePoints[f]];
        z[3 * f + 0] = p.x;
        z[3 * f + 1] = p.y;
        z[3 * f + 2] = p.z;
    }
    return z;
}

std::vector<D3> unpackReduced(const std::vector<double>& z,
                              const std::vector<D3>& y,
                              const std::vector<size_t>& freePoints) {
    std::vector<D3> x = y; // pinned points stay exactly at their LBS targets
    for (size_t f = 0; f < freePoints.size(); ++f) {
        x[freePoints[f]] = D3(z[3 * f + 0], z[3 * f + 1], z[3 * f + 2]);
    }
    return x;
}

double reducedDot(const std::vector<double>& a, const std::vector<double>& b) {
    double s = 0.0;
    for (size_t k = 0; k < a.size(); ++k) s += a[k] * b[k];
    return s;
}

void reducedAxpy(std::vector<double>& out, const std::vector<double>& a,
                 double scale, const std::vector<double>& b) {
    for (size_t k = 0; k < out.size(); ++k) out[k] = a[k] + scale * b[k];
}

// Backtracking line search for direction d from z.  Returns the accepted new
// reduced state and energy; false if no admissible step exists.
bool lineSearch(const std::vector<double>& z, const std::vector<double>& d,
                double directionalDerivative, double currentEnergy,
                const std::vector<D3>& y, const std::vector<size_t>& freePoints,
                const CageEnergyProblem& problem,
                std::vector<double>& zNew, std::vector<D3>& xNew,
                double& energyNew) {
    zNew.assign(z.size(), 0.0);
    double alpha = 1.0;
    const double armijoC = 1.0e-4;

    for (int backtrack = 0; backtrack < 96; ++backtrack) {
        reducedAxpy(zNew, z, alpha, d);
        xNew = unpackReduced(zNew, y, freePoints);

        if (allFinitePositions(xNew) && everyCellPositiveVolume(xNew, problem.cells)) {
            energyNew = cageEnergy(xNew, y, problem);
            if (std::isfinite(energyNew)
                && energyNew <= currentEnergy + armijoC * alpha * directionalDerivative) {
                return true;
            }
        }

        alpha *= 0.5;
        if (!std::isfinite(alpha) || alpha < 1.0e-20) break;
    }
    return false;
}

SolverResult solveCage(const std::vector<D3>& y,
                       const CalVolumeBinding& binding,
                       const CalVolumeOptions& options,
                       double gradientTolerance) {
    SolverResult result;
    result.x = y;

    const CageEnergyProblem problem{
        binding.cage.cells, binding.cell_rest_volume,
        options.stiffness * binding.max_edge_length * binding.max_edge_length};

    if (!allFinitePositions(y)) {
        result.error = "non-finite LBS cage positions";
        return result;
    }

    // The initial point is y: a flipped (or degenerate) starting cage is a
    // hard failure, never something the solver silently drags back.
    if (!everyCellPositiveVolume(y, binding.cage.cells)) {
        result.error = "initial LBS cage has a non-positive directed tetrahedron volume";
        return result;
    }

    const double initialEnergy = cageEnergy(y, y, problem);
    if (!std::isfinite(initialEnergy)) {
        result.error = "non-finite initial cage energy";
        return result;
    }
    result.acceptedEnergy.push_back(initialEnergy);

    const std::vector<size_t>& freePoints = binding.free_points;
    const size_t freeCount = freePoints.size();

    std::vector<D3> fullGradient;
    cageGradient(result.x, y, problem, fullGradient);
    double gradientNorm = reducedGradientNorm(fullGradient, freePoints);
    if (!std::isfinite(gradientNorm)) {
        result.error = "non-finite initial gradient";
        return result;
    }

    if (gradientNorm <= gradientTolerance) {
        result.ok = true;
        result.converged = true;
        result.iterations = 0;
        return result;
    }

    if (freeCount == 0) {
        // Every cage point is pinned: the only feasible state is y and the
        // reduced gradient is empty (norm zero, checked above).
        result.ok = true;
        result.converged = true;
        result.iterations = 0;
        return result;
    }

    std::vector<double> z = toReduced(result.x, freePoints);
    std::vector<double> gRed(freeCount * 3);
    for (size_t f = 0; f < freeCount; ++f) {
        const D3& g = fullGradient[freePoints[f]];
        gRed[3 * f + 0] = g.x;
        gRed[3 * f + 1] = g.y;
        gRed[3 * f + 2] = g.z;
    }

    const size_t historyLimit = 12;
    std::vector<std::vector<double>> historyS;
    std::vector<std::vector<double>> historyY;
    std::vector<double> historyRho;

    for (size_t iteration = 0; iteration < options.max_iterations; ++iteration) {
        std::vector<double> direction(gRed.size(), 0.0);
        double directionalDerivative = 0.0;

        bool haveLbfgsDirection = false;
        if (!historyS.empty()) {
            // Two-loop L-BFGS recursion.
            std::vector<double> q = gRed;
            std::vector<double> alpha(historyS.size(), 0.0);
            for (size_t i = historyS.size(); i-- > 0;) {
                const double sy = reducedDot(historyS[i], historyY[i]);
                historyRho[i] = (sy != 0.0 && std::isfinite(sy)) ? 1.0 / sy : 0.0;
                alpha[i] = historyRho[i] * reducedDot(historyS[i], q);
                for (size_t k = 0; k < q.size(); ++k) {
                    q[k] -= alpha[i] * historyY[i][k];
                }
            }

            double gamma = 1.0;
            const std::vector<double>& lastS = historyS.back();
            const std::vector<double>& lastY = historyY.back();
            const double syLast = reducedDot(lastS, lastY);
            const double yyLast = reducedDot(lastY, lastY);
            if (syLast > 0.0 && yyLast > 0.0) gamma = syLast / yyLast;

            std::vector<double> r = q;
            for (double& v : r) v *= gamma;
            for (size_t i = 0; i < historyS.size(); ++i) {
                const double beta = historyRho[i] * reducedDot(historyY[i], r);
                for (size_t k = 0; k < r.size(); ++k) {
                    r[k] += (alpha[i] - beta) * historyS[i][k];
                }
            }

            for (size_t k = 0; k < direction.size(); ++k) direction[k] = -r[k];
            directionalDerivative = reducedDot(direction, gRed);
            if (std::isfinite(directionalDerivative) && directionalDerivative < 0.0) {
                haveLbfgsDirection = true;
            }
        }

        if (!haveLbfgsDirection) {
            // Steepest descent fallback (also used when L-BFGS loses descent).
            for (size_t k = 0; k < direction.size(); ++k) direction[k] = -gRed[k];
            directionalDerivative = reducedDot(direction, gRed);
            historyS.clear();
            historyY.clear();
            historyRho.clear();
            if (!(directionalDerivative < 0.0) || !std::isfinite(directionalDerivative)) {
                result.error = "solver could not build a descent direction";
                return result;
            }
        }

        const double currentEnergy = result.acceptedEnergy.back();
        std::vector<double> zNew;
        std::vector<D3> xNew;
        double energyNew = 0.0;

        if (!lineSearch(z, direction, directionalDerivative, currentEnergy,
                        y, freePoints, problem, zNew, xNew, energyNew)) {
            // One last attempt with plain steepest descent and fresh history.
            std::vector<double> steepest(gRed.size());
            for (size_t k = 0; k < steepest.size(); ++k) steepest[k] = -gRed[k];
            const double steepDeriv = reducedDot(steepest, gRed);
            if (!(steepDeriv < 0.0)
                || !lineSearch(z, steepest, steepDeriv, currentEnergy, y,
                               freePoints, problem, zNew, xNew, energyNew)) {
                result.error = "solver line search failed to keep positive volumes";
                return result;
            }
        }

        std::vector<D3> gradientNewFull;
        cageGradient(xNew, y, problem, gradientNewFull);
        const double gradientNewNorm = reducedGradientNorm(gradientNewFull, freePoints);
        if (!std::isfinite(gradientNewNorm)) {
            result.error = "non-finite gradient after accepted step";
            return result;
        }

        // Update L-BFGS history with the (s, y) pair when curvature is positive.
        std::vector<double> s(z.size());
        std::vector<double> yDelta(gRed.size());
        for (size_t k = 0; k < z.size(); ++k) {
            s[k] = zNew[k] - z[k];
        }
        for (size_t f = 0; f < freeCount; ++f) {
            const D3& gNew = gradientNewFull[freePoints[f]];
            yDelta[3 * f + 0] = gNew.x - gRed[3 * f + 0];
            yDelta[3 * f + 1] = gNew.y - gRed[3 * f + 1];
            yDelta[3 * f + 2] = gNew.z - gRed[3 * f + 2];
        }
        const double curvature = reducedDot(s, yDelta);
        const double sNorm2 = reducedDot(s, s);
        const double yNorm2 = reducedDot(yDelta, yDelta);
        if (curvature > 1.0e-18 * std::max(1.0, std::sqrt(sNorm2 * yNorm2))) {
            historyS.push_back(std::move(s));
            historyY.push_back(std::move(yDelta));
            historyRho.push_back(0.0);
            if (historyS.size() > historyLimit) {
                historyS.erase(historyS.begin());
                historyY.erase(historyY.begin());
                historyRho.erase(historyRho.begin());
            }
        }

        z = std::move(zNew);
        result.x = std::move(xNew);
        gRed.resize(freeCount * 3);
        for (size_t f = 0; f < freeCount; ++f) {
            const D3& g = gradientNewFull[freePoints[f]];
            gRed[3 * f + 0] = g.x;
            gRed[3 * f + 1] = g.y;
            gRed[3 * f + 2] = g.z;
        }

        result.iterations = iteration + 1;
        result.acceptedEnergy.push_back(energyNew);

        if (gradientNewNorm <= gradientTolerance) {
            result.ok = true;
            result.converged = true;
            return result;
        }
    }

    result.error = "iteration budget exhausted before gradient tolerance";
    return result;
}

// Recompute energy and worst relative volume error from float-published cage.
void evaluatePublishedCage(const std::vector<D3>& published,
                           const std::vector<D3>& y,
                           const CalVolumeBinding& binding,
                           double stiffness,
                           double& finalEnergy,
                           double& maxRelativeVolumeError) {
    const CageEnergyProblem problem{binding.cage.cells, binding.cell_rest_volume,
                                    stiffness * binding.max_edge_length
                                        * binding.max_edge_length};
    finalEnergy = cageEnergy(published, y, problem);
    maxRelativeVolumeError = 0.0;
    for (size_t t = 0; t < binding.cage.cells.size(); ++t) {
        const auto& c = binding.cage.cells[t];
        const double v = tetraVolume(published[c[0]], published[c[1]],
                                     published[c[2]], published[c[3]]);
        const double relative = std::fabs(v / binding.cell_rest_volume[t] - 1.0);
        maxRelativeVolumeError = std::max(maxRelativeVolumeError, relative);
    }
}

} // namespace

// ---------------------------------------------------------------------------
// CalVolumeBinding::bind
// ---------------------------------------------------------------------------

bool CalVolumeBinding::bind(const std::shared_ptr<CalCoreSubmesh>& mesh,
                            size_t bone_count,
                            const CalVolumeCage& cage,
                            std::string& error) {
    auto fail = [&](const char* message) -> bool {
        error = message;
        return false;
    };

    if (!mesh) return fail("volume binding: null core submesh");
    if (cage.rest.empty()) return fail("volume binding: cage rest list is empty");
    if (cage.weights.size() != cage.rest.size())
        return fail("volume binding: weights count does not match cage points");
    if (cage.cells.empty()) return fail("volume binding: cage has no tetrahedra");
    if (cage.surface_cells.size() != mesh->getVertexCount()
        || cage.barycentric.size() != mesh->getVertexCount())
        return fail("volume binding: surface embedding arrays do not match mesh vertex count");

    const size_t n = cage.rest.size();

    // Rest positions must be finite.
    for (size_t i = 0; i < n; ++i) {
        const CalVector& p = cage.rest[i];
        if (!std::isfinite(p.x) || !std::isfinite(p.y) || !std::isfinite(p.z))
            return fail("volume binding: non-finite cage rest position");
    }

    // Per-cage-point bone influences: finite non-negative weights summing to
    // one, valid bone ids, and correct terminal-flag marking.
    for (size_t i = 0; i < n; ++i) {
        const CalCoreSubmesh::InfluenceVector& influences = cage.weights[i];
        if (influences.empty())
            return fail("volume binding: cage point has no bone influences");

        double weightSum = 0.0;
        for (size_t k = 0; k < influences.size(); ++k) {
            const CalCoreSubmesh::Influence& inf = influences[k];
            const double w = static_cast<double>(inf.weight);
            if (!std::isfinite(w) || w < 0.0)
                return fail("volume binding: cage bone weight must be finite and non-negative");
            if (static_cast<size_t>(inf.boneId) >= bone_count)
                return fail("volume binding: cage influence references unknown bone id");
            if (k + 1 < influences.size() && inf.lastInfluenceForThisVertex != 0)
                return fail("volume binding: last-influence flag set before the final entry");
            weightSum += w;
        }
        if (influences.back().lastInfluenceForThisVertex == 0)
            return fail("volume binding: final cage influence lacks the last flag");
        if (std::fabs(weightSum - 1.0) > 1.0e-6)
            return fail("volume binding: cage bone weights must sum to one");
    }

    // Tetrahedra: distinct corners in range, strictly positive directed rest
    // volume, and L = longest edge over all cell edges.
    std::vector<double> restVolume(cage.cells.size(), 0.0);
    double longestEdge = 0.0;
    for (size_t t = 0; t < cage.cells.size(); ++t) {
        const std::array<size_t, 4>& cell = cage.cells[t];
        for (size_t k = 0; k < 4; ++k) {
            if (cell[k] >= n) return fail("volume binding: tetrahedron corner index out of range");
            for (size_t j = k + 1; j < 4; ++j) {
                if (cell[k] == cell[j])
                    return fail("volume binding: tetrahedron has repeated corner indices");
            }
        }

        const D3 a = d3(cage.rest[cell[0]]);
        const D3 b = d3(cage.rest[cell[1]]);
        const D3 c = d3(cage.rest[cell[2]]);
        const D3 d = d3(cage.rest[cell[3]]);
        const double volume = tetraVolume(a, b, c, d);
        if (!std::isfinite(volume) || !(volume > 0.0))
            return fail("volume binding: tetrahedron directed rest volume must be strictly positive");
        restVolume[t] = volume;

        const D3 corners[4] = {a, b, c, d};
        for (int k = 0; k < 4; ++k) {
            for (int j = k + 1; j < 4; ++j) {
                longestEdge = std::max(longestEdge, norm3(corners[k] - corners[j]));
            }
        }
    }
    if (!std::isfinite(longestEdge) || !(longestEdge > 0.0))
        return fail("volume binding: invalid cage edge length scale L");

    // Surface embedding: non-negative barycentric coordinates summing to one
    // and reconstructing the core vertex rest position within 1e-5*L.
    const double reconstructionTolerance = 1.0e-5 * longestEdge;
    const CalCoreSubmesh::VectorVertex& vertices = mesh->getVectorVertex();
    for (size_t v = 0; v < mesh->getVertexCount(); ++v) {
        const size_t cellId = cage.surface_cells[v];
        if (cellId >= cage.cells.size())
            return fail("volume binding: surface vertex references unknown cell");

        const std::array<double, 4>& bary = cage.barycentric[v];
        double barySum = 0.0;
        for (double coordinate : bary) {
            if (!std::isfinite(coordinate) || coordinate < 0.0)
                return fail("volume binding: barycentric coordinates must be finite and non-negative");
            barySum += coordinate;
        }
        if (std::fabs(barySum - 1.0) > 1.0e-6)
            return fail("volume binding: barycentric coordinates must sum to one");

        const std::array<size_t, 4>& cell = cage.cells[cellId];
        D3 reconstructed(0.0, 0.0, 0.0);
        for (size_t k = 0; k < 4; ++k) {
            reconstructed += d3(cage.rest[cell[k]]) * bary[k];
        }

        const CalCoreSubmesh::Vertex& vertex = vertices[v];
        const D3 original(static_cast<double>(vertex.position.x),
                         static_cast<double>(vertex.position.y),
                         static_cast<double>(vertex.position.z));
        if (norm3(reconstructed - original) > reconstructionTolerance)
            return fail("volume binding: barycentric embedding does not rebuild the surface vertex");
    }

    // Pinned list: in range and without duplicates.
    std::vector<size_t> pinnedSorted;
    pinnedSorted.reserve(cage.pinned.size());
    for (size_t index : cage.pinned) {
        if (index >= n) return fail("volume binding: pinned cage point index out of range");
        if (std::binary_search(pinnedSorted.begin(), pinnedSorted.end(), index))
            return fail("volume binding: pinned point list contains duplicates");
        pinnedSorted.insert(std::upper_bound(pinnedSorted.begin(), pinnedSorted.end(), index), index);
    }

    std::vector<size_t> freePoints;
    freePoints.reserve(n - cage.pinned.size());
    size_t pinnedCursor = 0;
    for (size_t i = 0; i < n; ++i) {
        if (pinnedCursor < pinnedSorted.size() && pinnedSorted[pinnedCursor] == i) {
            ++pinnedCursor;
        } else {
            freePoints.push_back(i);
        }
    }

    // All validation passed: commit.  On any failure above *this was untouched,
    // so a failed rebind preserves the previous binding.  The parameter names
    // shadow the members, hence the explicit this-> qualifications.
    this->mesh = mesh; // keep shared ownership of the core mesh
    this->bone_count = bone_count;
    this->cage = cage;
    max_edge_length = longestEdge;
    cell_rest_volume = std::move(restVolume);
    this->free_points = std::move(freePoints);
    bound = true;
    error.clear();
    return true;
}

// ---------------------------------------------------------------------------
// CalPhysique::calculateVolumeVerticesAndNormals
// ---------------------------------------------------------------------------

namespace CalPhysique {

bool calculateVolumeVerticesAndNormals(
    const CalSkeleton& skeleton,
    const CalSubmesh& submesh,
    const CalVolumeBinding& binding,
    const CalVolumeOptions& options,
    float* output,
    size_t output_floats,
    CalVolumeReport& report,
    std::string& error) {

    error.clear();
    auto fail = [&](const char* message) -> bool {
        error = message;
        return false; // output and report are never touched on this path
    };

    try {
        if (!binding.bound || !binding.mesh)
            return fail("volume skin: binding is not successfully bound");

        const std::shared_ptr<CalCoreSubmesh> core = submesh.coreSubmesh;
        if (!core) return fail("volume skin: submesh has no core mesh");
        if (core.get() != binding.mesh.get())
            return fail("volume skin: submesh core mesh identity does not match binding");

        const size_t vertexCount = core->getVertexCount();
        const size_t requiredFloats = vertexCount * 8u;
        if (output == nullptr || output_floats < requiredFloats)
            return fail("volume skin: output buffer capacity is smaller than 8 floats per vertex");

        if (!std::isfinite(options.stiffness) || options.stiffness < 0.0)
            return fail("volume skin: stiffness must be a finite non-negative number");
        if (!std::isfinite(options.tolerance) || options.tolerance <= 0.0)
            return fail("volume skin: tolerance must be a finite positive number");
        if (options.max_iterations == 0)
            return fail("volume skin: max_iterations must be at least one");

        if (skeleton.boneTransforms.size() != binding.bone_count)
            return fail("volume skin: skeleton bone count does not match the binding");

        // 1) Production morph-aware LBS skinning into a private staging buffer.
        //    This is the existing production path (morph weights live on the
        //    CalSubmesh and may have changed since binding).
        std::vector<float> production(requiredFloats, 0.0f);
        CalPhysique::calculateVerticesAndNormals(
            skeleton.boneTransforms.data(), &submesh, production.data());

        // 2) Cage LBS targets y from the current palette, in double.
        const std::vector<D3> y = lbsCagePoints(binding, skeleton);
        if (y.size() != binding.cage.rest.size())
            return fail("volume skin: internal cage size mismatch");

        // Convergence scale: max(L, sqrt(sum_i ||y_i||^2)) over all cage points.
        double yNormSquared = 0.0;
        for (const D3& p : y) yNormSquared += dot3(p, p);
        const double scale = std::max(binding.max_edge_length, std::sqrt(yNormSquared));
        const double gradientTolerance = options.tolerance * scale;

        // 3) Joint double optimization.
        SolverResult solved = solveCage(y, binding, options, gradientTolerance);
        if (!solved.ok || !solved.converged) {
            if (solved.error.empty()) solved.error = "volume cage solver failed";
            return fail(solved.error.c_str());
        }

        // 4) Publish the solved cage as float (the values used by the surface
        //    embedding and by the recomputed report metrics).
        const size_t cageCount = solved.x.size();
        std::vector<CalVector> publishedFloat(cageCount);
        std::vector<D3> publishedDouble(cageCount);
        for (size_t i = 0; i < cageCount; ++i) {
            publishedFloat[i] = CalVector(
                static_cast<float>(solved.x[i].x),
                static_cast<float>(solved.x[i].y),
                static_cast<float>(solved.x[i].z));
            publishedDouble[i] = D3(
                static_cast<double>(publishedFloat[i].x),
                static_cast<double>(publishedFloat[i].y),
                static_cast<double>(publishedFloat[i].z));
        }

        double finalEnergy = 0.0;
        double maxRelativeVolumeError = 0.0;
        evaluatePublishedCage(publishedDouble, y, binding, options.stiffness,
                               finalEnergy, maxRelativeVolumeError);
        if (!std::isfinite(finalEnergy) || !std::isfinite(maxRelativeVolumeError))
            return fail("volume skin: non-finite published cage metrics");

        // 5) Surface positions: start from the production morphed/skinned p and
        //    add the single-cell barycentric cage correction
        //    sum_j b_j (x_j - y_j).
        std::vector<float> staged(requiredFloats, 0.0f);
        for (size_t v = 0; v < vertexCount; ++v) {
            const size_t cellId = binding.cage.surface_cells[v];
            const std::array<double, 4>& bary = binding.cage.barycentric[v];
            const std::array<size_t, 4>& cell = binding.cage.cells[cellId];

            D3 correction(0.0, 0.0, 0.0);
            for (size_t k = 0; k < 4; ++k) {
                correction += (publishedDouble[cell[k]] - y[cell[k]]) * bary[k];
            }

            const size_t base = v * 8;
            const double px = static_cast<double>(production[base + 0]) + correction.x;
            const double py = static_cast<double>(production[base + 1]) + correction.y;
            const double pz = static_cast<double>(production[base + 2]) + correction.z;
            if (!std::isfinite(px) || !std::isfinite(py) || !std::isfinite(pz))
                return fail("volume skin: non-finite corrected surface position");

            staged[base + 0] = static_cast<float>(px);
            staged[base + 1] = static_cast<float>(py);
            staged[base + 2] = static_cast<float>(pz);
            staged[base + 3] = 1.0f; // position w, native layout
        }

        // 6) Normals rebuilt last from the output triangles' directed area
        //    vectors, accumulated by original core vertex id (UV-seam duplicates
        //    are distinct vertices and are never welded) then normalized.
        std::vector<D3> areaAccumulator(vertexCount, D3(0.0, 0.0, 0.0));
        const CalCoreSubmesh::VectorFace& faces = core->getFaces();
        for (const CalCoreSubmesh::Face& face : faces) {
            const size_t i0 = static_cast<size_t>(face.vertexId[0]);
            const size_t i1 = static_cast<size_t>(face.vertexId[1]);
            const size_t i2 = static_cast<size_t>(face.vertexId[2]);
            if (i0 >= vertexCount || i1 >= vertexCount || i2 >= vertexCount)
                continue; // defensive: core topology is validated at bind time

            const size_t b0 = i0 * 8;
            const size_t b1 = i1 * 8;
            const size_t b2 = i2 * 8;
            const D3 p0(staged[b0 + 0], staged[b0 + 1], staged[b0 + 2]);
            const D3 p1(staged[b1 + 0], staged[b1 + 1], staged[b1 + 2]);
            const D3 p2(staged[b2 + 0], staged[b2 + 1], staged[b2 + 2]);
            const D3 area = cross3(p1 - p0, p2 - p0);
            areaAccumulator[i0] += area;
            areaAccumulator[i1] += area;
            areaAccumulator[i2] += area;
        }

        // Scale-aware zero threshold for accumulated area vectors.
        const double areaZeroEpsilon = 1.0e-12 * std::max(1.0,
            binding.max_edge_length * binding.max_edge_length);

        for (size_t v = 0; v < vertexCount; ++v) {
            const size_t base = v * 8;
            D3 normal(0.0, 0.0, 0.0);
            const double areaLength = norm3(areaAccumulator[v]);
            if (std::isfinite(areaLength) && areaLength > areaZeroEpsilon) {
                normal = areaAccumulator[v] * (1.0 / areaLength);
            } else {
                // Isolated vertex / zero total area: fall back to the production
                // normal (morph-aware, skin-transformed) normalized.
                const D3 productionNormal(
                    static_cast<double>(production[base + 4]),
                    static_cast<double>(production[base + 5]),
                    static_cast<double>(production[base + 6]));
                const double productionLength = norm3(productionNormal);
                if (std::isfinite(productionLength) && productionLength > 1.0e-12) {
                    normal = productionNormal * (1.0 / productionLength);
                }
                // Otherwise keep the zero normal.
            }

            staged[base + 4] = static_cast<float>(normal.x);
            staged[base + 5] = static_cast<float>(normal.y);
            staged[base + 6] = static_cast<float>(normal.z);
            staged[base + 7] = 0.0f; // normal w, native layout
        }

        // 7) Commit only now: the caller buffer and report stay untouched on
        //    every failure path above.
        for (size_t k = 0; k < requiredFloats; ++k) output[k] = staged[k];

        CalVolumeReport committed;
        committed.initial_energy = solved.acceptedEnergy.front();
        committed.final_energy = finalEnergy;
        committed.max_relative_volume_error = maxRelativeVolumeError;
        committed.iterations = solved.iterations;
        committed.cage_positions = std::move(publishedFloat);
        committed.accepted_energies = std::move(solved.acceptedEnergy);
        report = std::move(committed);

        error.clear();
        return true;
    } catch (const std::exception& e) {
        error = std::string("volume skin: internal failure: ") + e.what();
        return false;
    } catch (...) {
        error = "volume skin: internal unknown failure";
        return false;
    }
}

} // namespace CalPhysique
