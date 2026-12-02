// Full 3x3 Linearly Transformed Cosine fitting for anisotropic GGX.
//
// Unit-magnitude LTC density (the convention shared by the C++ fitter, the
// JavaScript table upload and the GLSL decoder):
//
//   q = inverse(M) * L
//   p(L) = max(q.z, 0) / (pi * |det(M)| * length(q)^4)
//
// The same density has many matrix representatives:
//   * M and M * Rz(beta) produce the same density (rotating the base cosine
//     lobe about N leaves the clipped-cosine family unchanged),
//   * M and c * M with c > 0 produce the same density.
//
// Every matrix stored in the four dimensional table is put through a unique
// canonical representative so that neighbouring cells and equivalent fits can
// be linearly interpolated without gauge jumps or singular matrices:
//
//   1. beta = atan2(-M[2][0], M[2][1]); M <- M * Rz(beta) forces the
//      bottom-left entry M[2][0] to zero (beta = 0 when both entries vanish),
//   2. a residual Rz(pi) is the only angle keeping M[2][0] zero; the sign
//      convention M[0][0] > 0 removes it,
//   3. positive scaling is fixed by M <- M / M[2][2] so M[2][2] = 1.
//
// The gauge slice therefore has seven free entries and is unique for every
// density class. Rz(beta) has determinant one and the scale is positive, so a
// final density-invariant step is needed for one more equivalence: right
// multiplication by a horizontal reflection F = diag(-1, 1, 1) leaves
// q.z, |q| and |det| unchanged, hence represents the same density while
// flipping the determinant sign. We use it to force det > 0 so that every
// stored matrix keeps the orientation expected by the spherical polygon
// integral. After that, the M[0][0] > 0 convention (Rz(pi), det +1) restores
// uniqueness.
#ifndef ANISO_LTC_H
#define ANISO_LTC_H

#include <glm/glm.hpp>
#include <glm/gtc/type_ptr.hpp>
#include <cmath>
#include <cstring>
#include <algorithm>
#include "aniso_ggx.h"
#include "nelder_mead.h"

namespace aniso {

using namespace glm;

static const int GAUGE_PARAMS = 7;

// ---------------------------------------------------------------------------
// basic 3x3 helpers (column-major glm::mat3 layout: m[column][row])
// ---------------------------------------------------------------------------

inline mat3 matTranspose(const mat3& m) { return glm::transpose(m); }

inline float matDet(const mat3& m) { return glm::determinant(m); }

inline mat3 matInv(const mat3& m) { return glm::inverse(m); }

// Unit-magnitude LTC density for direction L.
inline float ltcDensity(const mat3& M, const vec3& L)
{
    const float det = std::fabs(glm::determinant(M));
    if (!(det > 1e-12f))
        return 0.0f;
    const vec3 q = glm::inverse(M) * L;
    const float l2 = glm::dot(q, q);
    if (!(l2 > 1e-12f))
        return 0.0f;
    return std::max(q.z, 0.0f) / (PI * det * l2 * l2);
}

// Draw one unit LTC sample: cosine-distributed w, L = normalize(M * w).
inline vec3 ltcSample(const mat3& M, float u1, float u2)
{
    const float r = std::sqrt(u1);
    const float phi = 2.0f * PI * u2;
    const vec3 w(r * std::cos(phi), r * std::sin(phi), std::sqrt(1.0f - u1));
    return glm::normalize(M * w);
}

inline mat3 rotZ(float beta)
{
    const float c = std::cos(beta), s = std::sin(beta);
    return mat3(c, s, 0.0f,
               -s, c, 0.0f,
                0.0f, 0.0f, 1.0f);
}

// ---------------------------------------------------------------------------
// symmetric 3x3 eigen decomposition (Jacobi), used for condition numbers.
// Eigenvalues come out ascending; eigenvectors are columns of v.
// ---------------------------------------------------------------------------

inline void symEigen3(const float A_[9], float eig[3], float vec[9])
{
    float a[3][3], v[3][3];
    for (int r = 0; r < 3; ++r)
    for (int c = 0; c < 3; ++c)
    {
        a[r][c] = A_[c * 3 + r];
        v[r][c] = r == c ? 1.0f : 0.0f;
    }

    for (int sweep = 0; sweep < 12; ++sweep)
    {
        for (int p = 0; p < 3; ++p)
        for (int q = p + 1; q < 3; ++q)
        {
            if (std::fabs(a[p][q]) < 1e-14f)
                continue;
            const float tau = (a[q][q] - a[p][p]) / (2.0f * a[p][q]);
            const float t = (tau >= 0.0f ? 1.0f : -1.0f)
                / (std::fabs(tau) + std::sqrt(1.0f + tau * tau));
            const float c = 1.0f / std::sqrt(1.0f + t * t);
            const float s = t * c;
            for (int k = 0; k < 3; ++k)
            {
                const float apk = a[p][k], aqk = a[q][k];
                a[p][k] = c * apk - s * aqk;
                a[q][k] = s * apk + c * aqk;
            }
            for (int k = 0; k < 3; ++k)
            {
                const float akp = a[k][p], akq = a[k][q];
                a[k][p] = c * akp - s * akq;
                a[k][q] = s * akp + c * akq;
            }
            for (int k = 0; k < 3; ++k)
            {
                const float vkp = v[k][p], vkq = v[k][q];
                v[k][p] = c * vkp - s * vkq;
                v[k][q] = s * vkp + c * vkq;
            }
        }
    }

    int idx[3] = {0, 1, 2};
    float diag[3] = {a[0][0], a[1][1], a[2][2]};
    if (diag[idx[0]] > diag[idx[1]]) std::swap(idx[0], idx[1]);
    if (diag[idx[1]] > diag[idx[2]]) std::swap(idx[1], idx[2]);
    if (diag[idx[0]] > diag[idx[1]]) std::swap(idx[0], idx[1]);
    for (int k = 0; k < 3; ++k)
    {
        eig[k] = diag[idx[k]];
        for (int r = 0; r < 3; ++r)
            vec[k * 3 + r] = v[r][idx[k]]; // column k
    }
}

// Condition number sigma_max / sigma_min.
inline float matrixCondition(const mat3& M)
{
    const mat3 B = glm::transpose(M) * M;
    float eig[3], vec[9];
    symEigen3(glm::value_ptr(B), eig, vec);
    const float lo = std::sqrt(std::max(eig[0], 1e-20f));
    const float hi = std::sqrt(std::max(eig[2], 1e-20f));
    return hi / lo;
}

// ---------------------------------------------------------------------------
// canonical gauge
//
// gauge layout (M[2][0] = 0, M[2][2] = 1, M[0][0] > 0):
//
//   [ p0 p1 p2 ]
//   [ p3 p4 p5 ]
//   [  0 p6  1 ]
// ---------------------------------------------------------------------------

inline mat3 matrixFromGaugeParams(const float p[GAUGE_PARAMS])
{
    return mat3(p[0], p[3], 0.0f,
                p[1], p[4], p[6],
                p[2], p[5], 1.0f);
}

// Put an arbitrary invertible matrix into the canonical gauge. Returns false
// if the matrix is singular or the gauge is degenerate.
inline bool canonicalGauge(const mat3& M, mat3& out)
{
    if (!(std::fabs(glm::determinant(M)) > 1e-10f))
        return false;

    const float* m = glm::value_ptr(M);
    const float m20 = m[0 * 3 + 2]; // column 0, row 2
    const float m21 = m[1 * 3 + 2]; // column 1, row 2
    const float r = std::sqrt(m20 * m20 + m21 * m21);
    mat3 G = M;
    if (r > 1e-12f)
    {
        // beta with cos(beta) = m21/r, sin(beta) = -m20/r zeroes M[2][0]
        const float cb = m21 / r, sb = -m20 / r;
        G = M * mat3(cb, sb, 0.0f,
                    -sb, cb, 0.0f,
                     0.0f, 0.0f, 1.0f);
    }

    float* g = glm::value_ptr(G);
    const float m22 = g[2 * 3 + 2];
    if (!(m22 > 1e-9f))
        return false;
    G = G / m22;

    // force positive determinant with the density-invariant horizontal
    // reflection: (M F)^{-1} L = F q keeps q.z and |q|, flips only det
    if (glm::determinant(G) < 0.0f)
        G = G * mat3(-1.0f, 0.0f, 0.0f,
                      0.0f, 1.0f, 0.0f,
                      0.0f, 0.0f, 1.0f);

    g = glm::value_ptr(G);
    if (g[0] < 0.0f) // remove the residual Rz(pi) representative
        G = G * rotZ(PI);

    g = glm::value_ptr(G);
    if (!(g[2 * 3 + 2] > 1e-9f))
        return false;
    G = G / g[2 * 3 + 2];

    out = G;
    float* o = glm::value_ptr(out);
    o[0 * 3 + 2] = 0.0f; // enforce exactly
    o[2 * 3 + 2] = 1.0f;
    return glm::determinant(out) > 1e-9f;
}

inline bool canonicalParams(const mat3& M, float p[GAUGE_PARAMS])
{
    mat3 G;
    if (!canonicalGauge(M, G))
        return false;
    const float* g = glm::value_ptr(G);
    p[0] = g[0 * 3 + 0];
    p[1] = g[1 * 3 + 0];
    p[2] = g[2 * 3 + 0];
    p[3] = g[0 * 3 + 1];
    p[4] = g[1 * 3 + 1];
    p[5] = g[2 * 3 + 1];
    p[6] = g[1 * 3 + 2];
    return true;
}

// ---------------------------------------------------------------------------
// fitting
//
// Training objective: normalized L1 density error on a fixed cosine
// stratified grid. The production verification uses a separate, finer grid
// (independentL1) so training loss is never reported as the independent
// measurement.
// ---------------------------------------------------------------------------

// Normalized L1 density error on a fixed cosine stratified grid. The LTC is a
// unit-magnitude lobe (its density integrates to one), so the target is
// divided by its own hemisphere-integrated magnitude before comparison. The
// magnitude is stored separately in the table.
inline float fitErrorL1(const mat3& M, float ax, float ay, const vec3& V,
                        int n, float targetMag)
{
    if (!(std::fabs(glm::determinant(M)) > 1e-10f))
        return 1e9f;
    if (!(targetMag > 1e-8f))
        return 1e9f;
    double num = 0.0, den = 0.0;
    for (int j = 0; j < n; ++j)
    for (int i = 0; i < n; ++i)
    {
        const float u1 = (i + 0.5f) / n;
        const float u2 = (j + 0.5f) / n;
        const float r = std::sqrt(u1);
        const float phi = 2.0f * PI * u2;
        const vec3 L(r * std::cos(phi), r * std::sin(phi), std::sqrt(1.0f - u1));
        const float fNorm = targetEval(ax, ay, V, L) / targetMag;
        const float p = ltcDensity(M, L);
        num += std::fabs(double(fNorm) - p);
        den += fNorm;
    }
    if (!(den > 1e-8))
        return 1e9f;
    return float(num / den);
}

// Soft barrier keeping the gauge entries in a well-conditioned box: the
// positive-scale gauge freedom is fixed by M[2][2] = 1, so an unconstrained
// optimum can otherwise run off to huge matrices without changing the
// density much.
inline float gaugeBarrier(const float p[GAUGE_PARAMS])
{
    double pen = 0.0;
    for (int k = 0; k < GAUGE_PARAMS; ++k)
    {
        const float e = std::fabs(p[k]) - 8.0f;
        if (e > 0.0f)
            pen += double(e) * e;
    }
    return float(1e-4 * pen);
}

struct AnisoObjective
{
    float ax, ay;
    vec3 V;
    int samples;
    float targetMag;

    float operator()(const float* params) const
    {
        const mat3 M = matrixFromGaugeParams(params);
        return fitErrorL1(M, ax, ay, V, samples, targetMag)
             + gaugeBarrier(params);
    }
};

// First-guess matrix: a lobe frame seeded from the GGX widths and the target
// mean direction, tilted toward the view ray. beta rotates the seed frame
// about N (used for multi-start runs from different initial bases).
inline mat3 seedMatrix(float ax, float ay, const vec3& V, float beta, int n = 16)
{
    vec3 avg(0.0f);
    double wsum = 0.0;
    for (int j = 0; j < n; ++j)
    for (int i = 0; i < n; ++i)
    {
        const float u1 = (i + 0.5f) / n;
        const float u2 = (j + 0.5f) / n;
        const float r = std::sqrt(u1);
        const float phi = 2.0f * PI * u2;
        const vec3 L(r * std::cos(phi), r * std::sin(phi), std::sqrt(1.0f - u1));
        const float f = targetEval(ax, ay, V, L);
        avg += f * L;
        wsum += f;
    }
    avg /= float(wsum);
    const vec3 Z = glm::normalize(avg);

    vec3 X = vec3(1.0f, 0.0f, 0.0f) - Z * Z.x;
    if (glm::dot(X, X) < 1e-8f)
        X = vec3(0.0f, 1.0f, 0.0f) - Z * Z.y;
    X = glm::normalize(X);
    const vec3 Y = glm::cross(Z, X); // right handed: X x Y = Z
    mat3 frame(X, Y, Z);
    frame = frame * rotZ(beta);

    const vec3 vf = glm::transpose(frame) * V;
    const float tilt = 0.35f;
    const mat3 S(ax, 0.0f, -tilt * vf.x,
                 0.0f, ay, -tilt * vf.y,
                 0.0f, 0.0f, 1.0f);
    return frame * S;
}

struct AnisoFitResult
{
    mat3 M;          // canonical gauge
    float trainError;
    int startsUsed;
    bool ok;
};

// Full-matrix fit from several initial bases rotated about N. The anchor fit
// starts from the material-aligned seed and is replaced by a rotated basin
// only when that basin is clearly (>10%) better, so rotating every seed by
// seedOffset does not change the answer. A failure
// is reported explicitly instead of yielding NaN or a singular matrix.
inline AnisoFitResult fitAnisoLTC(float ax, float ay, const vec3& V,
                                  const float* warmParams = 0,
                                  int coarseSamples = 12,
                                  int fineSamples = 28,
                                  float seedOffset = 0.0f)
{
    (void)warmParams; // deterministic seeds only; warm starts never pick a basin
    AnisoFitResult best;
    best.ok = false;
    best.trainError = 1e9f;
    best.startsUsed = 0;
    best.M = mat3(1.0f);

    const float targetMag = targetMagnitude(ax, ay, V, 32);
    if (!(targetMag > 1e-8f))
        return best;

    // The anchor fit always starts from the material-aligned seed (beta = 0).
    // A set of rotated initial bases explores the other basins; one of them
    // replaces the anchor only when it is clearly (>10%) better. Near-ties are
    // therefore always resolved toward the physically canonical anchor, which
    // makes the result independent of the rotated bases' seed offset.
    enum { N_SEEDS = 8 };
    struct Cand { float err; mat3 M; };
    Cand anchor;
    Cand cand[N_SEEDS];
    int nCand = 0;

    auto runFromBeta = [&](float beta) -> bool
    {
        const mat3 seed = seedMatrix(ax, ay, V, beta);
        float start[GAUGE_PARAMS];
        if (!canonicalParams(seed, start))
            return false;

        AnisoObjective coarse;
        coarse.ax = ax; coarse.ay = ay; coarse.V = V;
        coarse.samples = coarseSamples; coarse.targetMag = targetMag;
        float mid[GAUGE_PARAMS];
        if (!std::isfinite(NelderMead<GAUGE_PARAMS>(mid, start, 0.08f, 1e-6f, 200, coarse)))
            return false;

        AnisoObjective fine;
        fine.ax = ax; fine.ay = ay; fine.V = V;
        fine.samples = fineSamples; fine.targetMag = targetMag;
        float out[GAUGE_PARAMS];
        const float err = NelderMead<GAUGE_PARAMS>(out, mid, 0.03f, 1e-7f, 300, fine);
        if (!std::isfinite(err))
            return false;

        mat3 G;
        if (!canonicalGauge(matrixFromGaugeParams(out), G)
            || glm::determinant(G) < 1e-9f || matrixCondition(G) >= 1000.0f)
            return false;

        Cand r; r.err = err; r.M = G;
        if (beta == 0.0f) anchor = r;
        else cand[nCand++] = r;
        ++best.startsUsed;
        return true;
    };

    if (!runFromBeta(0.0f))
        return best;
    for (int s = 0; s < N_SEEDS; ++s)
        runFromBeta(2.0f * PI * (s + 1) / (N_SEEDS + 1) + seedOffset);
    if (nCand == 0)
    {
        best.M = anchor.M; best.trainError = anchor.err; best.ok = true;
        return best;
    }

    int rotatedBest = 0;
    for (int s = 1; s < nCand; ++s)
        if (cand[s].err < cand[rotatedBest].err)
            rotatedBest = s;

    const Cand& win = (cand[rotatedBest].err < 0.9f * anchor.err)
                    ? cand[rotatedBest] : anchor;
    best.M = win.M;
    best.trainError = win.err;
    best.ok = true;
    return best;
}

// Independent, deterministic normalized L1 density error on a cosine
// stratified hemisphere grid. The target is divided by its independently
// integrated magnitude, so this compares two unit-integral densities. The
// resolution differs from the training grids, making this a measurement
// rather than a training-loss value.
inline float independentL1(float ax, float ay, const vec3& V, const mat3& M,
                           int n, float* magnitudeOut = 0)
{
    const float mag = targetMagnitude(ax, ay, V, n);
    if (magnitudeOut)
        *magnitudeOut = mag;
    double num = 0.0, den = 0.0;
    for (int j = 0; j < n; ++j)
    for (int i = 0; i < n; ++i)
    {
        const float u1 = (i + 0.5f) / n;
        const float u2 = (j + 0.5f) / n;
        const float r = std::sqrt(u1);
        const float phi = 2.0f * PI * u2;
        const vec3 L(r * std::cos(phi), r * std::sin(phi), std::sqrt(1.0f - u1));
        const float fNorm = targetEval(ax, ay, V, L) / mag;
        const float p = ltcDensity(M, L);
        num += std::fabs(double(fNorm) - p);
        den += fNorm;
    }
    return float(num / den);
}

} // namespace aniso

#endif
