//****************************************************************************//
// volumeskin.cpp                                                             //
// Optional tetrahedral-cage volume correction for linear blend skinning.      //
//****************************************************************************//

#include "cal3d/volumeskin.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <string>
#include <vector>

#include "cal3d/bone.h"
#include "cal3d/physique.h"
#include "cal3d/skeleton.h"
#include "cal3d/submesh.h"

namespace {

struct Vec3 {
    double x;
    double y;
    double z;

    Vec3() : x(0.0), y(0.0), z(0.0) {}
    Vec3(double x_, double y_, double z_) : x(x_), y(y_), z(z_) {}
    explicit Vec3(const CalVector& v) : x(v.x), y(v.y), z(v.z) {}
};

inline Vec3 operator+(const Vec3& a, const Vec3& b) {
    return Vec3(a.x + b.x, a.y + b.y, a.z + b.z);
}
inline Vec3 operator-(const Vec3& a, const Vec3& b) {
    return Vec3(a.x - b.x, a.y - b.y, a.z - b.z);
}
inline Vec3 operator*(const Vec3& a, double s) {
    return Vec3(a.x * s, a.y * s, a.z * s);
}
inline Vec3 operator*(double s, const Vec3& a) {
    return Vec3(a.x * s, a.y * s, a.z * s);
}
inline Vec3 operator/(const Vec3& a, double s) {
    return Vec3(a.x / s, a.y / s, a.z / s);
}
inline Vec3& operator+=(Vec3& a, const Vec3& b) {
    a.x += b.x;
    a.y += b.y;
    a.z += b.z;
    return a;
}
inline double dot(const Vec3& a, const Vec3& b) {
    return a.x * b.x + a.y * b.y + a.z * b.z;
}
inline Vec3 cross(const Vec3& a, const Vec3& b) {
    return Vec3(
        a.y * b.z - a.z * b.y,
        a.z * b.x - a.x * b.z,
        a.x * b.y - a.y * b.x);
}
inline double lengthSquared(const Vec3& a) {
    return dot(a, a);
}
inline double length(const Vec3& a) {
    return std::sqrt(lengthSquared(a));
}
inline bool isFinite(const Vec3& a) {
    return std::isfinite(a.x) && std::isfinite(a.y) && std::isfinite(a.z);
}

// 3x3 matrix [a]_x with [a]_x * d == cross(a, d).
struct Mat3 {
    double m[3][3];

    Mat3() {
        for (int r = 0; r < 3; ++r) {
            for (int c = 0; c < 3; ++c) {
                m[r][c] = 0.0;
            }
        }
    }
};

Mat3 crossMatrix(const Vec3& a) {
    Mat3 r;
    r.m[0][1] = -a.z;
    r.m[0][2] = a.y;
    r.m[1][0] = a.z;
    r.m[1][2] = -a.x;
    r.m[2][0] = -a.y;
    r.m[2][1] = a.x;
    return r;
}

Mat3 addMat(const Mat3& a, const Mat3& b, double bScale = 1.0) {
    Mat3 r;
    for (int i = 0; i < 3; ++i) {
        for (int j = 0; j < 3; ++j) {
            r.m[i][j] = a.m[i][j] + bScale * b.m[i][j];
        }
    }
    return r;
}

Mat3 scaleMat(const Mat3& a, double s) {
    Mat3 r;
    for (int i = 0; i < 3; ++i) {
        for (int j = 0; j < 3; ++j) {
            r.m[i][j] = a.m[i][j] * s;
        }
    }
    return r;
}

double tetraVolume(const Vec3& a, const Vec3& b, const Vec3& c, const Vec3& d) {
    return dot(b - a, cross(c - a, d - a)) / 6.0;
}

// Gradients of the signed tetrahedron volume with respect to its four corners.
void tetraVolumeGradients(const Vec3 q[4], Vec3 g[4]) {
    const Vec3 u = q[1] - q[0];
    const Vec3 v = q[2] - q[0];
    const Vec3 w = q[3] - q[0];
    g[1] = cross(v, w) / 6.0;
    g[2] = cross(w, u) / 6.0;
    g[3] = cross(u, v) / 6.0;
    g[0] = Vec3() - (g[1] + g[2] + g[3]);
}

// Second derivatives of the signed tetrahedron volume.  Block (k,l) maps a
// perturbation of corner l to the change of the gradient at corner k.
void tetraVolumeHessian(const Vec3 q[4], Mat3 h[4][4]) {
    const Vec3 u = q[1] - q[0];
    const Vec3 v = q[2] - q[0];
    const Vec3 w = q[3] - q[0];

    const Mat3 zero;
    const Mat3 mu = crossMatrix(u);
    const Mat3 mv = crossMatrix(v);
    const Mat3 mw = crossMatrix(w);

    h[0][0] = zero;
    h[0][1] = scaleMat(addMat(mv, mw, -1.0), 1.0 / 6.0); // ([v]-[w])/6
    h[0][2] = scaleMat(addMat(mw, mu, -1.0), 1.0 / 6.0); // ([w]-[u])/6
    h[0][3] = scaleMat(addMat(mu, mv, -1.0), 1.0 / 6.0); // ([u]-[v])/6

    h[1][0] = scaleMat(addMat(mw, mv, -1.0), 1.0 / 6.0); // ([w]-[v])/6
    h[1][1] = zero;
    h[1][2] = scaleMat(mw, -1.0 / 6.0);                   // -[w]/6
    h[1][3] = scaleMat(mv, 1.0 / 6.0);                    //  [v]/6

    h[2][0] = scaleMat(addMat(mu, mw, -1.0), 1.0 / 6.0); // ([u]-[w])/6
    h[2][1] = scaleMat(mw, 1.0 / 6.0);                    //  [w]/6
    h[2][2] = zero;
    h[2][3] = scaleMat(mu, -1.0 / 6.0);                   // -[u]/6

    h[3][0] = scaleMat(addMat(mv, mu, -1.0), 1.0 / 6.0); // ([v]-[u])/6
    h[3][1] = scaleMat(mv, -1.0 / 6.0);                   // -[v]/6
    h[3][2] = scaleMat(mu, 1.0 / 6.0);                    //  [u]/6
    h[3][3] = zero;
}

bool finiteOptions(const CalVolumeOptions& options) {
    return std::isfinite(options.stiffness) && options.stiffness >= 0.0
        && std::isfinite(options.tolerance) && options.tolerance > 0.0
        && options.max_iterations >= 1;
}

bool finiteFloat(float v) {
    return std::isfinite(static_cast<double>(v));
}

bool validateCellCorners(const std::array<size_t, 4>& cell, size_t pointCount) {
    for (int i = 0; i < 4; ++i) {
        if (cell[i] >= pointCount) {
            return false;
        }
    }
    for (int i = 0; i < 4; ++i) {
        for (int j = i + 1; j < 4; ++j) {
            if (cell[i] == cell[j]) {
                return false;
            }
        }
    }
    return true;
}

void evaluateCellPositions(
    const CalVolumeCage& cage,
    const std::vector<Vec3>& x,
    std::vector<double>& volumes) {
    volumes.resize(cage.cells.size());
    for (size_t t = 0; t < cage.cells.size(); ++t) {
        const std::array<size_t, 4>& c = cage.cells[t];
        volumes[t] = tetraVolume(x[c[0]], x[c[1]], x[c[2]], x[c[3]]);
    }
}

double computeEnergy(
    const std::vector<Vec3>& x,
    const std::vector<Vec3>& y,
    const CalVolumeCage& cage,
    const std::vector<double>& restVolume,
    double volumeWeight) {
    double energy = 0.0;
    for (size_t i = 0; i < x.size(); ++i) {
        energy += 0.5 * lengthSquared(x[i] - y[i]);
    }
    for (size_t t = 0; t < cage.cells.size(); ++t) {
        const std::array<size_t, 4>& c = cage.cells[t];
        const double v = tetraVolume(x[c[0]], x[c[1]], x[c[2]], x[c[3]]);
        const double r = v / restVolume[t] - 1.0;
        energy += 0.5 * volumeWeight * r * r;
    }
    return energy;
}

// Linear blend skinning of one cage point with double precision accumulation.
bool skinCagePoint(
    const CalSkeleton& skeleton,
    const CalCoreSubmesh::InfluenceVector& influences,
    const CalVector& rest,
    Vec3& out,
    std::string& error) {
    // Weighted sum of the bone transforms, followed by a point transform.
    double m00 = 0.0, m01 = 0.0, m02 = 0.0;
    double m10 = 0.0, m11 = 0.0, m12 = 0.0;
    double m20 = 0.0, m21 = 0.0, m22 = 0.0;
    double t0 = 0.0, t1 = 0.0, t2 = 0.0;
    for (size_t i = 0; i < influences.size(); ++i) {
        const CalCoreSubmesh::Influence& inf = influences[i];
        const BoneTransform& bt = skeleton.boneTransforms[inf.boneId];
        const double w = inf.weight;
        m00 += w * bt.rowx.x;
        m01 += w * bt.rowx.y;
        m02 += w * bt.rowx.z;
        m10 += w * bt.rowy.x;
        m11 += w * bt.rowy.y;
        m12 += w * bt.rowy.z;
        m20 += w * bt.rowz.x;
        m21 += w * bt.rowz.y;
        m22 += w * bt.rowz.z;
        t0 += w * bt.rowx.w;
        t1 += w * bt.rowy.w;
        t2 += w * bt.rowz.w;
    }
    out = Vec3(
        m00 * rest.x + m01 * rest.y + m02 * rest.z + t0,
        m10 * rest.x + m11 * rest.y + m12 * rest.z + t1,
        m20 * rest.x + m21 * rest.y + m22 * rest.z + t2);
    if (!isFinite(out)) {
        error = "volume skin: non-finite linear blend skinning result";
        return false;
    }
    return true;
}

bool solveDense(std::vector<double>& a, std::vector<double>& b, size_t n) {
    for (size_t col = 0; col < n; ++col) {
        size_t pivot = col;
        double best = std::fabs(a[col * n + col]);
        for (size_t row = col + 1; row < n; ++row) {
            const double v = std::fabs(a[row * n + col]);
            if (v > best) {
                best = v;
                pivot = row;
            }
        }
        if (!(best > 0.0) || !std::isfinite(best)) {
            return false;
        }
        if (pivot != col) {
            for (size_t k = 0; k < n; ++k) {
                std::swap(a[col * n + k], a[pivot * n + k]);
            }
            std::swap(b[col], b[pivot]);
        }
        const double diag = a[col * n + col];
        for (size_t row = col + 1; row < n; ++row) {
            const double factor = a[row * n + col] / diag;
            if (factor == 0.0) {
                continue;
            }
            a[row * n + col] = 0.0;
            for (size_t k = col + 1; k < n; ++k) {
                a[row * n + k] -= factor * a[col * n + k];
            }
            b[row] -= factor * b[col];
        }
    }
    for (size_t i = n; i-- > 0;) {
        double sum = b[i];
        for (size_t j = i + 1; j < n; ++j) {
            sum -= a[i * n + j] * b[j];
        }
        const double diag = a[i * n + i];
        if (!std::isfinite(diag) || diag == 0.0) {
            return false;
        }
        b[i] = sum / diag;
        if (!std::isfinite(b[i])) {
            return false;
        }
    }
    return true;
}

bool computeGradient(
    const std::vector<Vec3>& x,
    const std::vector<Vec3>& y,
    const CalVolumeCage& cage,
    const std::vector<double>& restVolume,
    double volumeWeight,
    const std::vector<int>& freeIndex,
    std::vector<Vec3>& gradient,
    double* freeNorm) {
    const size_t pointCount = x.size();
    gradient.assign(pointCount, Vec3());
    for (size_t i = 0; i < pointCount; ++i) {
        if (freeIndex[i] >= 0) {
            gradient[i] = x[i] - y[i];
        }
    }
    for (size_t t = 0; t < cage.cells.size(); ++t) {
        const std::array<size_t, 4>& c = cage.cells[t];
        Vec3 q[4] = { x[c[0]], x[c[1]], x[c[2]], x[c[3]] };
        const double v = tetraVolume(q[0], q[1], q[2], q[3]);
        const double rest = restVolume[t];
        const double coeff = volumeWeight * (v / rest - 1.0) / rest;
        Vec3 g[4];
        tetraVolumeGradients(q, g);
        for (int k = 0; k < 4; ++k) {
            if (freeIndex[c[k]] >= 0) {
                gradient[c[k]] += coeff * g[k];
            }
        }
    }
    double sum = 0.0;
    for (size_t i = 0; i < pointCount; ++i) {
        if (freeIndex[i] >= 0) {
            sum += lengthSquared(gradient[i]);
        }
    }
    *freeNorm = std::sqrt(sum);
    return std::isfinite(*freeNorm);
}

// Free-part gradient norm only, using double cage coordinates rather than
// published floats.  Used as an internal cross-check of the solve.
double computeFreeGradientNorm(
    const std::vector<Vec3>& x,
    const std::vector<Vec3>& y,
    const CalVolumeCage& cage,
    const std::vector<double>& restVolume,
    double volumeWeight,
    const std::vector<int>& freeIndex) {
    std::vector<Vec3> gradient;
    double norm = 0.0;
    if (!computeGradient(
            x, y, cage, restVolume, volumeWeight, freeIndex, gradient, &norm)) {
        return std::numeric_limits<double>::infinity();
    }
    return norm;
}

// Builds (and solves) the Newton system for the free cage points.  Returns
// false when a usable descent direction could not be obtained.
bool newtonDirection(
    const std::vector<Vec3>& x,
    const CalVolumeCage& cage,
    const std::vector<double>& restVolume,
    double volumeWeight,
    const std::vector<int>& freeIndex,
    size_t freeCount,
    const std::vector<Vec3>& gradient,
    std::vector<Vec3>& direction,
    std::vector<double>& gFlat,
    std::vector<double>& scratchA,
    std::vector<double>& scratchB) {
    const size_t n = 3 * freeCount;
    if (n == 0) {
        direction.assign(x.size(), Vec3());
        return true;
    }

    gFlat.assign(n, 0.0);
    for (size_t i = 0; i < x.size(); ++i) {
        const int fi = freeIndex[i];
        if (fi >= 0) {
            gFlat[3 * fi + 0] = gradient[i].x;
            gFlat[3 * fi + 1] = gradient[i].y;
            gFlat[3 * fi + 2] = gradient[i].z;
        }
    }

    // Dense Newton for modest problems; a scaled steepest-descent direction
    // for very large ones keeps memory use bounded.
    const size_t denseLimit = 300;
    if (n > denseLimit) {
        direction.assign(x.size(), Vec3());
        for (size_t i = 0; i < x.size(); ++i) {
            if (freeIndex[i] >= 0) {
                direction[i] = Vec3() - gradient[i];
            }
        }
        return true;
    }

    std::vector<double>& a = scratchA;
    a.assign(n * n, 0.0);
    std::vector<double>& b = scratchB;
    b.assign(n, 0.0);

    // Data term contribution: identity.
    for (size_t i = 0; i < n; ++i) {
        a[i * n + i] += 1.0;
        b[i] = -gFlat[i];
    }

    for (size_t t = 0; t < cage.cells.size(); ++t) {
        const std::array<size_t, 4>& c = cage.cells[t];
        int fi[4];
        bool anyFree = false;
        for (int k = 0; k < 4; ++k) {
            fi[k] = freeIndex[c[k]];
            if (fi[k] >= 0) {
                anyFree = true;
            }
        }
        if (!anyFree) {
            continue;
        }
        Vec3 q[4] = { x[c[0]], x[c[1]], x[c[2]], x[c[3]] };
        const double v = tetraVolume(q[0], q[1], q[2], q[3]);
        const double rest = restVolume[t];
        const double r = v / rest;
        Vec3 g[4];
        tetraVolumeGradients(q, g);
        Mat3 h[4][4];
        tetraVolumeHessian(q, h);

        const double gradGradWeight = volumeWeight / (rest * rest);
        const double hessWeight = volumeWeight * (r - 1.0) / rest;

        for (int k = 0; k < 4; ++k) {
            if (fi[k] < 0) {
                continue;
            }
            for (int l = 0; l < 4; ++l) {
                if (fi[l] < 0) {
                    continue;
                }
                const size_t rowBase = 3 * static_cast<size_t>(fi[k]);
                const size_t colBase = 3 * static_cast<size_t>(fi[l]);
                // Gradient outer product plus the volume Hessian term.
                const double gk[3] = { g[k].x, g[k].y, g[k].z };
                const double gl[3] = { g[l].x, g[l].y, g[l].z };
                for (int rr = 0; rr < 3; ++rr) {
                    for (int cc = 0; cc < 3; ++cc) {
                        a[(rowBase + rr) * n + (colBase + cc)] +=
                            gradGradWeight * gk[rr] * gl[cc]
                            + hessWeight * h[k][l].m[rr][cc];
                    }
                }
            }
        }
    }

    // The assembled Hessian should be symmetric; make it exactly so against
    // accumulated round-off before solving.
    for (size_t i = 0; i < n; ++i) {
        for (size_t j = i + 1; j < n; ++j) {
            const double avg = 0.5 * (a[i * n + j] + a[j * n + i]);
            a[i * n + j] = avg;
            a[j * n + i] = avg;
        }
    }

    const bool solved = solveDense(a, b, n);
    if (!solved) {
        // The Newton matrix was singular or numerically unusable; fall back to
        // a scaled steepest-descent direction, which the line search can use.
        direction.assign(x.size(), Vec3());
        for (size_t i = 0; i < x.size(); ++i) {
            if (freeIndex[i] >= 0) {
                direction[i] = Vec3() - gradient[i];
            }
        }
        return true;
    }

    // Reject a non-descent Newton direction.
    double gd = 0.0;
    for (size_t i = 0; i < n; ++i) {
        gd += gFlat[i] * b[i];
    }
    if (!(gd < 0.0) || !std::isfinite(gd)) {
        direction.assign(x.size(), Vec3());
        for (size_t i = 0; i < x.size(); ++i) {
            if (freeIndex[i] >= 0) {
                direction[i] = Vec3() - gradient[i];
            }
        }
        return true;
    }

    direction.assign(x.size(), Vec3());
    for (size_t i = 0; i < x.size(); ++i) {
        const int fi = freeIndex[i];
        if (fi >= 0) {
            direction[i] = Vec3(
                b[3 * fi + 0],
                b[3 * fi + 1],
                b[3 * fi + 2]);
        }
    }
    return true;
}

} // namespace

CalVolumeBinding::CalVolumeBinding()
    : bound_(false)
    , boneCount_(0)
    , lengthScale_(0.0)
{}

bool CalVolumeBinding::bind(
    const ISTD::shared_ptr<CalCoreSubmesh>& mesh,
    size_t bone_count,
    const CalVolumeCage& cage,
    std::string& error) {
    if (!mesh) {
        error = "volume bind: null core submesh";
        return false;
    }
    if (bone_count == 0) {
        error = "volume bind: bone count must be positive";
        return false;
    }
    if (cage.rest.empty()) {
        error = "volume bind: cage has no rest points";
        return false;
    }
    if (cage.rest.size() != cage.weights.size()) {
        error = "volume bind: weights length does not match rest points";
        return false;
    }
    if (cage.cells.empty()) {
        error = "volume bind: cage has no tetrahedral cells";
        return false;
    }

    const size_t pointCount = cage.rest.size();
    const size_t vertexCount = mesh->getVertexCount();

    // Rest positions must be finite.
    for (size_t i = 0; i < pointCount; ++i) {
        const CalVector& p = cage.rest[i];
        if (!finiteFloat(p.x) || !finiteFloat(p.y) || !finiteFloat(p.z)) {
            error = "volume bind: non-finite rest cage position";
            return false;
        }
    }

    // Bone influences.
    for (size_t i = 0; i < pointCount; ++i) {
        const CalCoreSubmesh::InfluenceVector& inf = cage.weights[i];
        if (inf.empty()) {
            error = "volume bind: cage point has no bone influences";
            return false;
        }
        double sum = 0.0;
        for (size_t k = 0; k < inf.size(); ++k) {
            const CalCoreSubmesh::Influence& in = inf[k];
            if (!finiteFloat(in.weight)) {
                error = "volume bind: non-finite bone weight";
                return false;
            }
            if (!(in.weight >= 0.0f)) {
                error = "volume bind: negative bone weight";
                return false;
            }
            if (static_cast<size_t>(in.boneId) >= bone_count) {
                error = "volume bind: bone index out of range";
                return false;
            }
            const bool isLast = (k + 1 == inf.size());
            if (isLast) {
                if (!in.lastInfluenceForThisVertex) {
                    error = "volume bind: last influence flag not set";
                    return false;
                }
            } else if (in.lastInfluenceForThisVertex) {
                error = "volume bind: influence flagged last before end of list";
                return false;
            }
            sum += in.weight;
        }
        if (std::fabs(sum - 1.0) > 1e-6) {
            error = "volume bind: bone weights do not sum to one";
            return false;
        }
    }

    // Cells: distinct corners with strictly positive rest volume.
    std::vector<double> restVolume(cage.cells.size(), 0.0);
    double maxEdgeLength = 0.0;
    for (size_t t = 0; t < cage.cells.size(); ++t) {
        const std::array<size_t, 4>& c = cage.cells[t];
        if (!validateCellCorners(c, pointCount)) {
            error = "volume bind: invalid tetrahedron corners";
            return false;
        }
        Vec3 q[4] = {
            Vec3(cage.rest[c[0]]),
            Vec3(cage.rest[c[1]]),
            Vec3(cage.rest[c[2]]),
            Vec3(cage.rest[c[3]]),
        };
        const double v = tetraVolume(q[0], q[1], q[2], q[3]);
        if (!std::isfinite(v) || !(v > 0.0)) {
            error = "volume bind: non-positive rest tetrahedron volume";
            return false;
        }
        restVolume[t] = v;
        for (int i = 0; i < 4; ++i) {
            for (int j = i + 1; j < 4; ++j) {
                const double e = length(q[i] - q[j]);
                if (e > maxEdgeLength) {
                    maxEdgeLength = e;
                }
            }
        }
    }
    if (!std::isfinite(maxEdgeLength) || !(maxEdgeLength > 0.0)) {
        error = "volume bind: degenerate cage length scale";
        return false;
    }

    // Pinned indices: unique and in range.
    {
        std::vector<unsigned char> seen(pointCount, 0);
        for (size_t i = 0; i < cage.pinned.size(); ++i) {
            const size_t p = cage.pinned[i];
            if (p >= pointCount) {
                error = "volume bind: pinned index out of range";
                return false;
            }
            if (seen[p]) {
                error = "volume bind: duplicate pinned index";
                return false;
            }
            seen[p] = 1;
        }
    }

    // Surface embedding.
    if (cage.surface_cells.size() != vertexCount
        || cage.barycentric.size() != vertexCount) {
        error = "volume bind: surface embedding length does not match core mesh";
        return false;
    }
    for (size_t s = 0; s < vertexCount; ++s) {
        const size_t cell = cage.surface_cells[s];
        if (cell >= cage.cells.size()) {
            error = "volume bind: surface cell index out of range";
            return false;
        }
        const std::array<double, 4>& b = cage.barycentric[s];
        double sum = 0.0;
        Vec3 reconstructed;
        const std::array<size_t, 4>& corners = cage.cells[cell];
        for (int k = 0; k < 4; ++k) {
            if (!std::isfinite(b[k])) {
                error = "volume bind: non-finite barycentric coordinate";
                return false;
            }
            if (!(b[k] >= 0.0)) {
                error = "volume bind: negative barycentric coordinate";
                return false;
            }
            sum += b[k];
            reconstructed += Vec3(cage.rest[corners[k]]) * b[k];
        }
        if (std::fabs(sum - 1.0) > 1e-6) {
            error = "volume bind: barycentric coordinates do not sum to one";
            return false;
        }
        const CalCoreSubmesh::Vertex& vertex = mesh->getVectorVertex()[s];
        const Vec3 original(
            vertex.position.x,
            vertex.position.y,
            vertex.position.z);
        if (!isFinite(original)) {
            error = "volume bind: non-finite core surface position";
            return false;
        }
        if (length(reconstructed - original) > 1e-5 * maxEdgeLength) {
            error = "volume bind: barycentric embedding does not reconstruct surface";
            return false;
        }
    }

    // All validation passed; commit without touching the previous binding.
    bound_ = true;
    coreMesh_ = mesh;
    boneCount_ = bone_count;
    cage_ = cage;
    lengthScale_ = maxEdgeLength;
    restVolume_.swap(restVolume);
    return true;
}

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
    if (!binding.bound_ || !binding.coreMesh_) {
        error = "volume skin: binding is not bound";
        return false;
    }
    if (!submesh.coreSubmesh
        || submesh.coreSubmesh.get() != binding.coreMesh_.get()) {
        error = "volume skin: submesh does not match the bound core mesh";
        return false;
    }
    if (skeleton.boneTransforms.size() < binding.boneCount_) {
        error = "volume skin: skeleton has fewer bones than the binding";
        return false;
    }
    if (skeleton.bones.size() < binding.boneCount_) {
        error = "volume skin: skeleton bone count is too small";
        return false;
    }
    if (!finiteOptions(options)) {
        error = "volume skin: invalid solver options";
        return false;
    }

    const CalCoreSubmesh& core = *binding.coreMesh_;
    const size_t vertexCount = core.getVertexCount();
    if (vertexCount > (std::numeric_limits<size_t>::max() / 8)) {
        error = "volume skin: vertex count overflow";
        return false;
    }
    const size_t requiredFloats = 8 * vertexCount;
    if (output_floats < requiredFloats) {
        error = "volume skin: output buffer is too small";
        return false;
    }
    if (vertexCount != 0 && output == 0) {
        error = "volume skin: null output buffer";
        return false;
    }
    if (binding.cage_.surface_cells.size() != vertexCount
        || binding.cage_.barycentric.size() != vertexCount) {
        error = "volume skin: surface embedding does not match the core mesh";
        return false;
    }

    const CalVolumeCage& cage = binding.cage_;
    const size_t pointCount = cage.rest.size();
    const double volumeWeight = options.stiffness
        * binding.lengthScale_ * binding.lengthScale_;

    // Linear blend skinning of the cage at the current pose.
    std::vector<Vec3> y(pointCount);
    for (size_t i = 0; i < pointCount; ++i) {
        if (!skinCagePoint(skeleton, cage.weights[i], cage.rest[i], y[i], error)) {
            return false;
        }
    }

    // Initial configuration is exactly y.
    std::vector<Vec3> x = y;
    std::vector<double> volumes;
    evaluateCellPositions(cage, x, volumes);
    for (size_t t = 0; t < volumes.size(); ++t) {
        if (!std::isfinite(volumes[t]) || !(volumes[t] > 0.0)) {
            error = "volume skin: initial cage configuration has non-positive volume";
            return false;
        }
    }

    std::vector<int> freeIndex(pointCount, -1);
    for (size_t i = 0; i < cage.pinned.size(); ++i) {
        freeIndex[cage.pinned[i]] = -2; // mark pinned
    }
    size_t freeCount = 0;
    for (size_t i = 0; i < pointCount; ++i) {
        if (freeIndex[i] != -2) {
            freeIndex[i] = static_cast<int>(freeCount++);
        }
    }

    double yNormSquared = 0.0;
    for (size_t i = 0; i < pointCount; ++i) {
        yNormSquared += lengthSquared(y[i]);
    }
    const double convergenceScale = std::max(
        binding.lengthScale_,
        std::sqrt(yNormSquared));

    const double initialEnergy = computeEnergy(
        x, y, cage, binding.restVolume_, volumeWeight);
    if (!std::isfinite(initialEnergy)) {
        error = "volume skin: initial energy is not finite";
        return false;
    }

    CalVolumeReport result;
    result.initial_energy = initialEnergy;
    result.accepted_energies.push_back(initialEnergy);

    std::vector<Vec3> gradient;
    double gradientNorm = 0.0;
    if (!computeGradient(
            x, y, cage, binding.restVolume_, volumeWeight,
            freeIndex, gradient, &gradientNorm)) {
        error = "volume skin: non-finite gradient";
        return false;
    }

    const double gradientTolerance = options.tolerance * convergenceScale;
    if (!(gradientNorm <= gradientTolerance)) {
        // With zero stiffness y is already the minimizer; return it directly.
        if (!(options.stiffness == 0.0)) {
            std::vector<Vec3> direction;
            std::vector<double> gFlat;
            std::vector<double> scratchA;
            std::vector<double> scratchB;

            const double initialFreeNorm = gradientNorm;
            (void)initialFreeNorm;

            while (result.iterations < options.max_iterations) {
                if (!newtonDirection(
                        x, cage, binding.restVolume_, volumeWeight,
                        freeIndex, freeCount, gradient, direction,
                        gFlat, scratchA, scratchB)) {
                    error = "volume skin: failed to compute a search direction";
                    return false;
                }

                // Directional derivative (only meaningful for free points).
                double gd = 0.0;
                for (size_t i = 0; i < pointCount; ++i) {
                    if (freeIndex[i] >= 0) {
                        gd += dot(gradient[i], direction[i]);
                    }
                }
                if (!(gd < 0.0) || !std::isfinite(gd)) {
                    direction.assign(pointCount, Vec3());
                    for (size_t i = 0; i < pointCount; ++i) {
                        if (freeIndex[i] >= 0) {
                            direction[i] = Vec3() - gradient[i];
                        }
                    }
                    gd = 0.0;
                    for (size_t i = 0; i < pointCount; ++i) {
                        if (freeIndex[i] >= 0) {
                            gd += dot(gradient[i], direction[i]);
                        }
                    }
                }

                const double currentEnergy = computeEnergy(
                    x, y, cage, binding.restVolume_, volumeWeight);
                double alpha = 1.0;
                bool accepted = false;
                std::vector<Vec3> candidate(pointCount);
                std::vector<double> candidateVolumes;

                for (int ls = 0; ls < 64; ++ls) {
                    for (size_t i = 0; i < pointCount; ++i) {
                        candidate[i] = (freeIndex[i] >= 0)
                            ? x[i] + direction[i] * alpha
                            : x[i];
                    }
                    evaluateCellPositions(cage, candidate, candidateVolumes);
                    bool positive = true;
                    for (size_t t = 0; t < candidateVolumes.size(); ++t) {
                        if (!std::isfinite(candidateVolumes[t])
                            || !(candidateVolumes[t] > 0.0)) {
                            positive = false;
                            break;
                        }
                    }
                    if (positive) {
                        const double candidateEnergy = computeEnergy(
                            candidate, y, cage, binding.restVolume_, volumeWeight);
                        if (std::isfinite(candidateEnergy)
                            && candidateEnergy <= currentEnergy
                            && candidateEnergy <= currentEnergy + 1e-4 * alpha * gd) {
                            accepted = true;
                            break;
                        }
                    }
                    alpha *= 0.5;
                }

                if (!accepted) {
                    error = "volume skin: line search failed to find a valid step";
                    return false;
                }

                x.swap(candidate);
                volumes.swap(candidateVolumes);
                const double acceptedEnergy = computeEnergy(
                    x, y, cage, binding.restVolume_, volumeWeight);
                if (!std::isfinite(acceptedEnergy)) {
                    error = "volume skin: non-finite energy after accepted step";
                    return false;
                }
                ++result.iterations;
                result.accepted_energies.push_back(acceptedEnergy);

                if (!computeGradient(
                        x, y, cage, binding.restVolume_, volumeWeight,
                        freeIndex, gradient, &gradientNorm)) {
                    error = "volume skin: non-finite gradient after accepted step";
                    return false;
                }
                if (gradientNorm <= gradientTolerance) {
                    break;
                }
            }

            if (!(gradientNorm <= gradientTolerance)) {
                error = "volume skin: iteration budget exhausted before convergence";
                return false;
            }
        }
    }

    // Publish cage positions as floats, then derive the report's energy and
    // volume error from those published values.
    std::vector<CalVector> published(pointCount);
    std::vector<Vec3> publishedDouble(pointCount);
    for (size_t i = 0; i < pointCount; ++i) {
        published[i] = CalVector(
            static_cast<float>(x[i].x),
            static_cast<float>(x[i].y),
            static_cast<float>(x[i].z));
        if (!finiteFloat(published[i].x)
            || !finiteFloat(published[i].y)
            || !finiteFloat(published[i].z)) {
            error = "volume skin: cage position is not representable as float";
            return false;
        }
        publishedDouble[i] = Vec3(published[i]);
    }

    double maxRelativeVolumeError = 0.0;
    for (size_t t = 0; t < cage.cells.size(); ++t) {
        const std::array<size_t, 4>& c = cage.cells[t];
        const double v = tetraVolume(
            publishedDouble[c[0]],
            publishedDouble[c[1]],
            publishedDouble[c[2]],
            publishedDouble[c[3]]);
        const double rel = std::fabs(v / binding.restVolume_[t] - 1.0);
        if (!std::isfinite(rel)) {
            error = "volume skin: non-finite published volume";
            return false;
        }
        if (rel > maxRelativeVolumeError) {
            maxRelativeVolumeError = rel;
        }
    }

    const double finalEnergy = volumeWeight == 0.0
        ? 0.0
        : computeEnergy(publishedDouble, y, cage, binding.restVolume_, volumeWeight);

    // Re-verify convergence on the actual double solution (the published floats
    // can only add rounding) before writing anything to the caller.
    if (volumeWeight != 0.0) {
        const double doubleFreeNorm = computeFreeGradientNorm(
            x, y, cage, binding.restVolume_, volumeWeight, freeIndex);
        if (!(doubleFreeNorm <= gradientTolerance)) {
            error = "volume skin: internal convergence check failed";
            return false;
        }
    }

    // Existing production skinning (including morph targets) supplies the
    // uncorrected surface positions, which are then displaced by the cage.
    std::vector<CalVector4> skinned(vertexCount * 2);
    if (vertexCount != 0) {
        CalPhysique::calculateVerticesAndNormals(
            cal3d::pointerFromVector(skeleton.boneTransforms),
            &submesh,
            reinterpret_cast<float*>(cal3d::pointerFromVector(skinned)));
    }

    std::vector<Vec3> positions(vertexCount);
    std::vector<Vec3> fallbackNormals(vertexCount);
    for (size_t s = 0; s < vertexCount; ++s) {
        const CalVector4& p = skinned[2 * s];
        const CalVector4& n = skinned[2 * s + 1];
        if (!isFinite(Vec3(p.x, p.y, p.z))) {
            error = "volume skin: production skinning produced a non-finite position";
            return false;
        }
        Vec3 displacement;
        const size_t cell = cage.surface_cells[s];
        const std::array<double, 4>& b = cage.barycentric[s];
        const std::array<size_t, 4>& corners = cage.cells[cell];
        for (int k = 0; k < 4; ++k) {
            displacement += (publishedDouble[corners[k]] - y[corners[k]]) * b[k];
        }
        positions[s] = Vec3(p.x, p.y, p.z) + displacement;
        if (!isFinite(positions[s])) {
            error = "volume skin: non-finite corrected surface position";
            return false;
        }
        fallbackNormals[s] = Vec3(n.x, n.y, n.z);
    }

    // Recompute normals from the corrected output triangles.  Each vertex
    // index accumulates its incident oriented area vectors; this deliberately
    // does not weld duplicate positions along UV seams.
    std::vector<Vec3> accumulated(vertexCount);
    const CalCoreSubmesh::VectorFace& faces = core.getFaces();
    for (size_t f = 0; f < faces.size(); ++f) {
        const CalCoreSubmesh::Face& face = faces[f];
        const size_t i0 = face.vertexId[0];
        const size_t i1 = face.vertexId[1];
        const size_t i2 = face.vertexId[2];
        if (i0 >= vertexCount || i1 >= vertexCount || i2 >= vertexCount) {
            continue;
        }
        const Vec3 areaVector = cross(
            positions[i1] - positions[i0],
            positions[i2] - positions[i0]);
        accumulated[i0] += areaVector;
        accumulated[i1] += areaVector;
        accumulated[i2] += areaVector;
    }

    std::vector<CalVector4> normals(vertexCount);
    for (size_t s = 0; s < vertexCount; ++s) {
        Vec3 n = accumulated[s];
        double len = length(n);
        if (!(len > 0.0) || !std::isfinite(len)) {
            n = fallbackNormals[s];
            len = length(n);
        }
        if (len > 0.0 && std::isfinite(len)) {
            n = n / len;
        } else {
            n = Vec3();
        }
        normals[s] = CalVector4(
            static_cast<float>(n.x),
            static_cast<float>(n.y),
            static_cast<float>(n.z),
            0.0f);
    }

    // Commit output and report only on success.
    for (size_t s = 0; s < vertexCount; ++s) {
        output[8 * s + 0] = static_cast<float>(positions[s].x);
        output[8 * s + 1] = static_cast<float>(positions[s].y);
        output[8 * s + 2] = static_cast<float>(positions[s].z);
        output[8 * s + 3] = 1.0f;
        output[8 * s + 4] = normals[s].x;
        output[8 * s + 5] = normals[s].y;
        output[8 * s + 6] = normals[s].z;
        output[8 * s + 7] = 0.0f;
    }

    result.final_energy = finalEnergy;
    result.max_relative_volume_error = maxRelativeVolumeError;
    result.cage_positions.swap(published);
    report = result;
    return true;
}

} // namespace CalPhysique
