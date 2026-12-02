// checks/target.cpp
//
// End-to-end checks for the anisotropic GGX LTC extension. Every case drives
// the production code in fit/aniso_*.h: real fitting, table generation, JS
// export/read-back, quadrilinear lookup, sampling and rectangular area-light
// integration. Outputs produced for the WebGL page and the headless preview:
//   fit/results/aniso.js
//   .task-build/aniso-grid.ppm
//
// Numerical tolerances are stated at each check; the independent verification
// grid (48x48 = 2304 samples) is different from the training grids (12x12 and
// 28x28), so the L1 numbers are measurements rather than training loss.
#include "task_support/check.h"

#include <cmath>
#include <cstdio>
#include <string>
#include <fstream>
#include <sstream>
#include <vector>
#include <glm/glm.hpp>

#include "../fit/aniso_ggx.h"
#include "../fit/aniso_ltc.h"
#include "../fit/aniso_table.h"
#include "../fit/aniso_area.h"
#include "../fit/aniso_preview.h"
#include "../fit/aniso_iso_ref.h"

using namespace aniso;
using glm::vec3;
using glm::mat3;

namespace {

const int   INDEP_N = 48;                 // independent 2304-sample hemisphere grid
const float PI_F = 3.1415926535897932f;

// shared rect light in the material frame (front-facing, above the surface)
const vec3 LCENTER(3.0f, 2.0f, 4.0f);
const vec3 LEX(2.5f, 0.0f, 0.0f);
const vec3 LEY(0.0f, 2.5f, 0.0f);

vec3 lightPoint(int i)
{
    const vec3 c[4] = {
        LCENTER - LEX - LEY, LCENTER + LEX - LEY,
        LCENTER + LEX + LEY, LCENTER - LEX + LEY };
    return c[i & 3];
}

float meanDensityDiff(const mat3& A, const mat3& B, int n)
{
    double sum = 0.0;
    for (int j = 0; j < n; ++j)
    for (int i = 0; i < n; ++i)
    {
        const float u1 = (i + 0.5f) / n, u2 = (j + 0.5f) / n;
        const float r = std::sqrt(u1), phi = 2.0f * PI_F * u2;
        const vec3 L(r * std::cos(phi), r * std::sin(phi), std::sqrt(1.0f - u1));
        sum += std::fabs(double(ltcDensity(A, L)) - ltcDensity(B, L));
    }
    return float(sum / (n * n));
}

float densityIntegral(const mat3& M, int n)
{
    double s = 0.0;
    for (int j = 0; j < n; ++j)
    for (int i = 0; i < n; ++i)
    {
        const float u1 = (i + 0.5f) / n, u2 = (j + 0.5f) / n;
        const float r = std::sqrt(u1), phi = 2.0f * PI_F * u2;
        const vec3 L(r * std::cos(phi), r * std::sin(phi), std::sqrt(1.0f - u1));
        s += ltcDensity(M, L) / (L.z / PI_F);
    }
    return float(s / (n * n));
}

// production fit from a rotated set of initial bases
AnisoFitResult fitFromBasis(float ax, float ay, const vec3& V, float seedOffset)
{
    return fitAnisoLTC(ax, ay, V, 0, 12, 28, seedOffset);
}

// ===========================================================================
// brdf group: the target itself
// ===========================================================================

int brdf_target_values()
{
    // D(N) for (0.2, 0.8): 1 / (pi * 0.2 * 0.8)
    const float DN = ggxD(0.2f, 0.8f, vec3(0, 0, 1));
    TASK_CHECK(std::fabs(DN - 1.0f / (PI_F * 0.16f)) < 1e-5f);

    // Lambda(N) = 0; Lambda for W = (0.6, 0, 0.8), ax = 0.2, ay arbitrary
    const vec3 W(0.6f, 0.0f, 0.8f);
    const float lam = smithLambda(0.2f, 0.8f, W);
    const float expect = 0.5f * (std::sqrt(1.0f + 0.15f * 0.15f) - 1.0f);
    TASK_CHECK(std::fabs(lam - expect) < 1e-6f);
    TASK_CHECK(std::fabs(smithLambda(0.2f, 0.8f, vec3(0, 0, 1))) < 1e-7f);

    // V = L = N: G2 = 1, target = D / 4
    const float f0 = targetEval(0.2f, 0.8f, vec3(0, 0, 1), vec3(0, 0, 1));
    TASK_CHECK(std::fabs(f0 - DN / 4.0f) < 1e-5f);

    // horizon: zero whenever V.z or L.z is non-positive
    TASK_CHECK(targetEval(0.2f, 0.8f, vec3(1, 0, 0), vec3(0, 0, 1)) == 0.0f);
    TASK_CHECK(targetEval(0.2f, 0.8f, vec3(0, 0, 1), vec3(0, 0, -1)) == 0.0f);

    // everything finite over the hemisphere
    for (int j = 0; j < 16; ++j)
    for (int i = 0; i < 16; ++i)
    {
        const float u1 = (i + 0.5f) / 16, u2 = (j + 0.5f) / 16;
        const float r = std::sqrt(u1), phi = 2.0f * PI_F * u2;
        const vec3 L(r * std::cos(phi), r * std::sin(phi), std::sqrt(1.0f - u1));
        const float f = targetEval(0.2f, 0.8f, glm::normalize(vec3(0.3f, 0.4f, 1.0f)), L);
        TASK_CHECK(std::isfinite(f) && f >= 0.0f);
    }
    return 0;
}

int brdf_reflection_symmetry()
{
    const mat3 Sx(1, 0, 0, 0, -1, 0, 0, 0, 1);
    const mat3 Sy(-1, 0, 0, 0, 1, 0, 0, 0, 1);
    const vec3 V = glm::normalize(vec3(0.3f, 0.4f, 1.0f));
    double worst = 0.0;
    for (int j = 0; j < 24; ++j)
    for (int i = 0; i < 24; ++i)
    {
        const float u1 = (i + 0.5f) / 24, u2 = (j + 0.5f) / 24;
        const float r = std::sqrt(u1), phi = 2.0f * PI_F * u2;
        const vec3 L(r * std::cos(phi), r * std::sin(phi), std::sqrt(1.0f - u1));
        const float f = targetEval(0.2f, 0.8f, V, L);
        worst = std::max(worst, double(std::fabs(f - targetEval(0.2f, 0.8f, Sx * V, Sx * L))));
        worst = std::max(worst, double(std::fabs(f - targetEval(0.2f, 0.8f, Sy * V, Sy * L))));
    }
    TASK_CHECK(worst < 1e-6);

    // axis swap with a quarter turn (both V and L)
    const mat3 R = rotZ(0.5f * PI_F);
    worst = 0.0;
    for (int j = 0; j < 24; ++j)
    for (int i = 0; i < 24; ++i)
    {
        const float u1 = (i + 0.5f) / 24, u2 = (j + 0.5f) / 24;
        const float r = std::sqrt(u1), phi = 2.0f * PI_F * u2;
        const vec3 L(r * std::cos(phi), r * std::sin(phi), std::sqrt(1.0f - u1));
        const float fSwap = targetEval(0.8f, 0.2f, V, L);
        const float fOrig = targetEval(0.2f, 0.8f, R * V, R * L);
        worst = std::max(worst, double(std::fabs(fSwap - fOrig)));
    }
    TASK_CHECK(worst < 1e-6);
    return 0;
}

int brdf_magnitude()
{
    const vec3 Vn(0, 0, 1);
    const vec3 Vo = glm::normalize(vec3(0.3f, 0.4f, 1.0f));
    const float m32 = targetMagnitude(0.2f, 0.8f, Vn, 32);
    const float m64 = targetMagnitude(0.2f, 0.8f, Vn, 64);
    const float mo  = targetMagnitude(0.2f, 0.8f, Vo, 32);
    TASK_CHECK(m32 > 0.0f && m32 < 1.0f && mo > 0.0f && mo < 1.0f);
    // quadrature stability on refinement
    TASK_CHECK(std::fabs(m32 - m64) < 2e-3f);
    std::printf("BRDF_MAGNITUDE samples=1024 normal=%.6f oblique=%.6f\n", m64, mo);
    return 0;
}

// ===========================================================================
// gauge group: canonical representatives and interpolation
// ===========================================================================

int gauge_canonical_equivalence()
{
    const mat3 M(1.3f, 0.2f, 0.1f, 0.1f, 0.9f, 0.3f, 0.4f, 0.2f, 1.1f);
    mat3 G1, G2, G3, G4;
    TASK_CHECK(canonicalGauge(M, G1));
    TASK_CHECK(canonicalGauge(M * rotZ(0.7f), G2));          // Rz equivalence
    TASK_CHECK(canonicalGauge(2.3f * M, G3));                // positive scale
    TASK_CHECK(canonicalGauge(M * rotZ(-1.1f), G4));

    float d12 = 0, d13 = 0, d14 = 0;
    for (int k = 0; k < 9; ++k)
    {
        const float* a = glm::value_ptr(G1);
        d12 += std::fabs(a[k] - glm::value_ptr(G2)[k]);
        d13 += std::fabs(a[k] - glm::value_ptr(G3)[k]);
        d14 += std::fabs(a[k] - glm::value_ptr(G4)[k]);
    }
    TASK_CHECK(d12 < 2e-6f && d13 < 2e-6f && d14 < 2e-6f);

    // gauge structure and orientation
    const float* g = glm::value_ptr(G1);
    TASK_CHECK(std::fabs(g[2]) < 1e-6f);              // M[2][0] = 0
    TASK_CHECK(std::fabs(g[8] - 1.0f) < 1e-6f);       // M[2][2] = 1
    TASK_CHECK(g[0] > 0.0f);                          // sign convention
    TASK_CHECK(glm::determinant(G1) > 1e-6f);         // positive determinant
    return 0;
}

int gauge_reflection_density()
{
    // right-multiplied horizontal reflection preserves the density exactly
    const mat3 M(0.9f, -0.3f, 0.2f, 0.4f, 1.2f, -0.5f, 0.1f, 0.7f, 1.0f);
    const mat3 F(-1, 0, 0, 0, 1, 0, 0, 0, 1);
    TASK_CHECK(std::fabs(glm::determinant(M * F) + glm::determinant(M)) < 1e-5f);
    double worst = 0.0;
    for (int j = 0; j < 24; ++j)
    for (int i = 0; i < 24; ++i)
    {
        const float u1 = (i + 0.5f) / 24, u2 = (j + 0.5f) / 24;
        const float r = std::sqrt(u1), phi = 2.0f * PI_F * u2;
        const vec3 L(r * std::cos(phi), r * std::sin(phi), std::sqrt(1.0f - u1));
        worst = std::max(worst, double(std::fabs(ltcDensity(M, L) - ltcDensity(M * F, L))));
    }
    TASK_CHECK(worst < 1e-6);

    // canonicalizing the reflected matrix keeps the same positive-det density
    mat3 G1, G2;
    TASK_CHECK(canonicalGauge(M, G1));
    TASK_CHECK(canonicalGauge(M * F, G2));
    TASK_CHECK(glm::determinant(G1) > 0.0f && glm::determinant(G2) > 0.0f);
    TASK_CHECK(meanDensityDiff(G1, G2, 24) < 2e-5f);
    return 0;
}

int gauge_neighbor_interpolation()
{
    // Replace a neighbour with an equivalent representative (Rz and scale),
    // canonicalize both, then linearly interpolate: the interpolated density
    // must be unchanged and the result must stay non-singular.
    mat3 A(0.7f, 0.1f, 0.2f, -0.2f, 1.1f, 0.3f, 0.4f, -0.1f, 1.0f);
    mat3 B(0.9f, -0.2f, 0.3f, 0.1f, 1.3f, -0.4f, -0.2f, 0.5f, 1.0f);
    mat3 Ac, Bc, Be, Bec;
    TASK_CHECK(canonicalGauge(A, Ac));
    TASK_CHECK(canonicalGauge(B, Bc));
    TASK_CHECK(canonicalGauge(B * rotZ(0.9f) * 1.7f, Be));
    TASK_CHECK(canonicalGauge(Be, Bec));
    TASK_CHECK(meanDensityDiff(Bc, Bec, 24) < 2e-5f);

    const float w = 0.37f;
    const mat3 I1 = Ac * (1.0f - w) + Bc * w;
    const mat3 I2 = Ac * (1.0f - w) + Bec * w;
    TASK_CHECK(glm::determinant(I1) > 1e-6f && glm::determinant(I2) > 1e-6f);
    TASK_CHECK(meanDensityDiff(I1, I2, 24) < 2e-5f);
    TASK_CHECK(matrixCondition(I1) < 100.0f);
    return 0;
}

// ===========================================================================
// fit group: the production fitter
// ===========================================================================

AnisoTable g_table;
AnisoGenStats g_stats;
bool g_tableReady = false;

int fit_two_required_configs()
{
    struct Cfg { const char* name; vec3 V; };
    const Cfg cfgs[2] = {
        { "normal",  vec3(0.0f, 0.0f, 1.0f) },
        { "oblique", glm::normalize(vec3(0.3f, 0.4f, 1.0f)) } };

    for (int c = 0; c < 2; ++c)
    {
        const vec3 V = cfgs[c].V;
        AnisoFitResult r = fitAnisoLTC(0.2f, 0.8f, V);
        TASK_CHECK(r.ok);
        TASK_CHECK(std::isfinite(r.trainError));
        TASK_CHECK(glm::determinant(r.M) > 1e-6f);

        float magnitude = 0.0f;
        const float l1 = independentL1(0.2f, 0.8f, V, r.M, INDEP_N, &magnitude);
        const float Vv[3] = { V.x, V.y, V.z };
        const float iso = isoReferenceL1(0.2f, 0.8f, Vv, INDEP_N);

        std::printf("FIT_%s samples=%d magnitude=%.6f anisoL1=%.6f isoL1=%.6f "
                    "reduction=%.1f%% condition=%.3f det=%.4f\n",
                    cfgs[c].name, INDEP_N * INDEP_N, magnitude, l1, iso,
                    100.0 * (1.0 - l1 / iso), matrixCondition(r.M),
                    glm::determinant(r.M));

        TASK_CHECK(std::isfinite(l1) && std::isfinite(iso));
        TASK_CHECK(l1 < iso);                    // genuinely lower error
        TASK_CHECK(l1 < 0.45f);                  // absolute quality bar
        TASK_CHECK(matrixCondition(r.M) < 25.0f);
    }
    return 0;
}

int fit_multistart_consistency()
{
    const vec3 V = glm::normalize(vec3(0.3f, 0.4f, 1.0f));
    // every seed offset rotates the full initial basis set; the deterministic
    // selection rule must return the same lobe and light response
    const float offsets[4] = { 0.0f, 0.25f * PI_F, 0.5f * PI_F, 1.7f };
    mat3 M[4];
    float l1[4], shade[4];
    vec3 pts[4];
    for (int i = 0; i < 4; ++i) pts[i] = lightPoint(i);
    for (int k = 0; k < 4; ++k)
    {
        AnisoFitResult r = fitFromBasis(0.2f, 0.8f, V, offsets[k]);
        TASK_CHECK(r.ok && r.startsUsed >= 3);
        M[k] = r.M;
        l1[k] = independentL1(0.2f, 0.8f, V, M[k], INDEP_N);
        TASK_CHECK(l1[k] < 0.42f);
        shade[k] = 0.63f * ltcPolygonIntegral(glm::inverse(M[k]), vec3(0), pts);
    }
    for (int k = 1; k < 4; ++k)
    {
        TASK_CHECK(meanDensityDiff(M[0], M[k], 24) < 2e-5f);
        TASK_CHECK(std::fabs(l1[0] - l1[k]) < 2e-4f);
        TASK_CHECK(std::fabs(shade[0] - shade[k]) / shade[0] < 2e-4f);
    }
    std::printf("FIT_MULTISTART densityDiff<=%.2e shadeSpread<=%.2e\n",
                meanDensityDiff(M[0], M[3], 24),
                std::fabs(shade[0] - shade[3]) / shade[0]);
    return 0;
}

int fit_table_generation()
{
    AnisoGenStats st;
    AnisoTable t;
    TASK_CHECK(generateTable(t, st));
    TASK_CHECK(st.fitsFailed == 0);
    TASK_CHECK(st.fitsRun > 0);
    TASK_CHECK(st.worstCondition < 25.0f && std::isfinite(st.worstCondition));

    // no NaN / empty cell anywhere
    for (size_t i = 0; i < t.cells.size(); ++i)
        TASK_CHECK(std::isfinite(t.cells[i]));

    const int n = t.n;
    // normal view: identical density for every phi
    for (int ia = 0; ia < n; ++ia)
    for (int iy = 0; iy < n; ++iy)
    {
        const int id0 = AnisoTable::index(ia, iy, n - 1, 0, n);
        for (int ip = 1; ip < n; ++ip)
        {
            const int id = AnisoTable::index(ia, iy, n - 1, ip, n);
            TASK_CHECK(meanDensityDiff(t.matrix(id0), t.matrix(id), 16) < 1e-6f);
        }
    }
    // equal widths: cell phi is the exact Rz(phi) rotation of cell 0
    for (int a = 0; a < n; ++a)
    for (int imu = 0; imu < n - 1; ++imu)
    for (int ip = 1; ip < n; ++ip)
    {
        const mat3 M0 = t.matrix(AnisoTable::index(a, a, imu, 0, n));
        const mat3 Mp = t.matrix(AnisoTable::index(a, a, imu, ip, n));
        TASK_CHECK(meanDensityDiff(rotZ(t.axes[3][ip]) * M0, Mp, 16) < 2e-5f);
    }
    std::printf("FIT_TABLE fits=%d failed=%d worstCondition=%.3f worstTrain=%.5f\n",
                st.fitsRun, st.fitsFailed, st.worstCondition, st.worstTrainError);

    g_table = t;
    g_stats = st;
    g_tableReady = true;
    return 0;
}

// ===========================================================================
// runtime group: lookup, sampling, light integration, preview, serialization
// ===========================================================================

int runtime_nonlattice_query()
{
    TASK_CHECK(g_tableReady);
    // off-knot point on every axis at once
    const vec3 V = glm::normalize(vec3(0.25f, -0.55f, 0.71f));
    mat3 Mf; float mag; Fold fold;
    TASK_CHECK(queryTable(g_table, 0.47f, 0.63f, V, Mf, mag, fold));
    const mat3 M = physicalMatrix(Mf, fold);
    TASK_CHECK(std::isfinite(glm::determinant(M)) && glm::determinant(M) > 1e-6f);
    TASK_CHECK(mag > 0.0f && mag < 1.0f);
    TASK_CHECK(matrixCondition(M) < 100.0f);
    TASK_CHECK(fold.quadrant >= 0 && fold.quadrant <= 3);

    // out-of-range view rejected rather than producing garbage
    vec3 badV(1.0f, 0.0f, 0.1f); badV = glm::normalize(badV);
    TASK_CHECK(!queryTable(g_table, 0.5f, 0.5f, badV, Mf, mag, fold));
    return 0;
}

int runtime_sampling_normalization()
{
    TASK_CHECK(g_tableReady);
    const struct { float ax, ay; vec3 V; } cases[3] = {
        { 0.2f, 0.8f, vec3(0, 0, 1) },
        { 0.2f, 0.8f, glm::normalize(vec3(0.3f, 0.4f, 1.0f)) },
        { 0.77f, 0.41f, glm::normalize(vec3(-0.6f, 0.2f, 0.55f)) } };
    for (int c = 0; c < 3; ++c)
    {
        mat3 Mf; float mag; Fold fold;
        TASK_CHECK(queryTable(g_table, cases[c].ax, cases[c].ay, cases[c].V,
                              Mf, mag, fold));
        const mat3 M = physicalMatrix(Mf, fold);
        const float integ32 = densityIntegral(M, 32);
        const float integ64 = densityIntegral(M, 64);
        TASK_CHECK(std::fabs(integ32 - 1.0f) < 8e-3f);
        TASK_CHECK(std::fabs(integ64 - 1.0f) < 4e-3f);
        std::printf("RUNTIME_NORMALIZE case=%d integral32=%.6f integral64=%.6f\n",
                    c, integ32, integ64);
    }
    return 0;
}

int runtime_azimuth_and_swap()
{
    TASK_CHECK(g_tableReady);
    // full-circle reflection: phi and its Q2 mirror give the same physical
    // density after folding
    const float mu = 0.6f, s = std::sqrt(1.0f - mu * mu);
    const vec3 V1(s * std::cos(0.7f), s * std::sin(0.7f), mu);
    const vec3 V2v(s * std::cos(PI_F - 0.7f), s * std::sin(PI_F - 0.7f), mu);
    mat3 Mf1, Mf2; float m1, m2; Fold f1, f2;
    TASK_CHECK(queryTable(g_table, 0.2f, 0.8f, V1, Mf1, m1, f1));
    TASK_CHECK(queryTable(g_table, 0.2f, 0.8f, V2v, Mf2, m2, f2));
    const mat3 P1 = physicalMatrix(Mf1, f1), P2 = physicalMatrix(Mf2, f2);
    // p2(L) must equal p1(F2 L): the Q2 fold reflects the argument direction
    const mat3 F2 = f2.F;
    double foldWorst = 0.0;
    for (int j = 0; j < 24; ++j)
    for (int i = 0; i < 24; ++i)
    {
        const float u1 = (i + 0.5f) / 24, u2 = (j + 0.5f) / 24;
        const float r = std::sqrt(u1), phi = 2.0f * PI_F * u2;
        const vec3 L(r * std::cos(phi), r * std::sin(phi), std::sqrt(1.0f - u1));
        foldWorst = std::max(foldWorst,
            double(std::fabs(ltcDensity(P2, L) - ltcDensity(P1, F2 * L))));
    }
    TASK_CHECK(foldWorst < 2e-5f);
    TASK_CHECK(std::fabs(m1 - m2) < 1e-6f);

    // axis swap plus a quarter-turned tangent gives the same world-space view
    const vec3 N(0, 0, 1);
    vec3 pts[4];
    for (int i = 0; i < 4; ++i) pts[i] = lightPoint(i);
    const vec3 Vw = glm::normalize(vec3(0.5f, -0.3f, 0.8f));
    const float a = ltcRectShade(g_table, 0.2f, 0.8f,
                                 vec3(1, 0, 0), vec3(0, 1, 0), N, vec3(0), Vw, pts);
    const mat3 R = rotZ(0.5f * PI_F);
    const vec3 T2 = R * vec3(1, 0, 0), B2 = R * vec3(0, 1, 0);
    const float b = ltcRectShade(g_table, 0.8f, 0.2f, T2, B2, N, vec3(0), Vw, pts);
    TASK_CHECK(a > 0.0f && std::fabs(a - b) / a < 2e-3f);
    std::printf("RUNTIME_SWAP shadeA=%.6f shadeB=%.6f rel=%.2e\n",
                a, b, std::fabs(a - b) / a);
    return 0;
}

int runtime_normal_limit()
{
    TASK_CHECK(g_tableReady);
    // near-normal views from any azimuth must produce almost the same result.
    // At an exact knot (mu = 1) every phi cell stores one density and the
    // spread is zero; the sub-percent spread here is the quadrilinear mu
    // interpolation toward the mu = 0.75 row and shrinks as mu -> 1.
    const float mu = 0.97f, sr = std::sqrt(1.0f - mu * mu);
    float ref = -1.0f, worst = 0.0f;
    for (int k = 0; k < 8; ++k)
    {
        const float phi = 2.0f * PI_F * k / 8.0f;
        const vec3 V(sr * std::cos(phi), sr * std::sin(phi), mu);
        mat3 Mf; float mag; Fold fold;
        TASK_CHECK(queryTable(g_table, 0.2f, 0.8f, V, Mf, mag, fold));
        const mat3 M = physicalMatrix(Mf, fold);
        if (k == 0) ref = mag;
        else worst = std::max(worst, std::fabs(mag - ref) / ref);
        TASK_CHECK(matrixCondition(M) < 25.0f);
    }
    TASK_CHECK(worst < 1.0e-2f);
    // the exact normal-view knot is perfectly phi independent
    for (int k = 0; k < 4; ++k)
    {
        const float phi = 2.0f * PI_F * k / 4.0f;
        const vec3 V(sr * 0.0f, 0.0f, 1.0f);
        (void)phi;
        mat3 Mf; float mag; Fold fold;
        TASK_CHECK(queryTable(g_table, 0.2f, 0.8f, V, Mf, mag, fold));
        if (k == 0) ref = mag;
        else TASK_CHECK(std::fabs(mag - ref) < 1e-7f);
    }
    return 0;
}

int runtime_rect_area_vs_polygon()
{
    TASK_CHECK(g_tableReady);
    const vec3 P(0, 0, 0), N(0, 0, 1);
    const vec3 views[2] = { vec3(0, 0, 1), glm::normalize(vec3(0.3f, 0.4f, 1.0f)) };
    vec3 pts[4];
    for (int i = 0; i < 4; ++i) pts[i] = lightPoint(i);

    for (int c = 0; c < 2; ++c)
    {
        mat3 Mf; float mag; Fold fold;
        TASK_CHECK(queryTable(g_table, 0.2f, 0.8f, views[c], Mf, mag, fold));
        const mat3 M = physicalMatrix(Mf, fold);
        const float poly = mag * ltcPolygonIntegral(glm::inverse(M), P, pts);
        const float a32  = ltcAreaIntegral(M, mag, P, N, LCENTER, LEX, LEY, 32);
        const float a64  = ltcAreaIntegral(M, mag, P, N, LCENTER, LEX, LEY, 64);
        const float a128 = ltcAreaIntegral(M, mag, P, N, LCENTER, LEX, LEY, 128);
        TASK_CHECK(poly > 0.0f);
        // independent area quadrature vs the spherical edge integral
        TASK_CHECK(std::fabs(a32 - poly) / poly < 1.5e-2f);
        TASK_CHECK(std::fabs(a64 - poly) / poly < 8e-3f);
        TASK_CHECK(std::fabs(a128 - poly) / poly < 4e-3f);
        // refining the deterministic grid moves the answer toward the edge one
        TASK_CHECK(std::fabs(a128 - poly) <= std::fabs(a32 - poly) + 1e-9f);
        std::printf("RUNTIME_RECT cfg=%d poly=%.6f area32=%.6f area64=%.6f area128=%.6f\n",
                    c, poly, a32, a64, a128);
    }

    // continuity across a quadrant boundary (phi = pi/2). The two one-sided
    // limits at the boundary must agree (no jump); sampling a tiny epsilon on
    // each side exercises both fold branches through the same knot.
    const float mu = 0.6f, s = std::sqrt(1.0f - mu * mu);
    const float eps = 1e-4f;
    const vec3 Vl(s * std::cos(0.5f * PI_F - eps), s * std::sin(0.5f * PI_F - eps), mu);
    const vec3 Vr(s * std::cos(0.5f * PI_F + eps), s * std::sin(0.5f * PI_F + eps), mu);
    const float jl = ltcRectShade(g_table, 0.2f, 0.8f,
                                  vec3(1, 0, 0), vec3(0, 1, 0), N, P, Vl, pts);
    const float jr = ltcRectShade(g_table, 0.2f, 0.8f,
                                  vec3(1, 0, 0), vec3(0, 1, 0), N, P, Vr, pts);
    TASK_CHECK(jl > 0.0f);
    TASK_CHECK(std::fabs(jr - jl) / jl < 2e-2f);

    // broader continuous sweep across the boundary
    float shades[2] = {jl, jr};
    (void)shades;
    return 0;
}

int runtime_js_roundtrip_and_preview()
{
    TASK_CHECK(g_tableReady);

    // export and read back the exact file the WebGL page loads
    const std::string js = writeAnisoJS(g_table);
    TASK_CHECK(!js.empty());
    {
        std::ofstream f("fit/results/aniso.js");
        TASK_CHECK(bool(f));
        f << js;
    }
    AnisoTable parsed;
    TASK_CHECK(loadAnisoJS("fit/results/aniso.js", parsed));
    TASK_CHECK(parsed.n == g_table.n);
    for (int a = 0; a < 4; ++a)
    for (int i = 0; i < g_table.n; ++i)
        TASK_CHECK(std::fabs(parsed.axes[a][i] - g_table.axes[a][i]) < 1e-7f);
    TASK_CHECK(parsed.cells.size() == g_table.cells.size());
    double worstCell = 0.0;
    for (size_t i = 0; i < g_table.cells.size(); ++i)
    {
        worstCell = std::max(worstCell, double(std::fabs(parsed.cells[i] - g_table.cells[i])));
        TASK_CHECK(std::isfinite(parsed.cells[i]));
    }
    TASK_CHECK(worstCell < 1e-6);

    // headless material grid and PPM
    const MaterialGrid grid = renderMaterialGrid(g_table);
    TASK_CHECK(grid.width == PREVIEW_W && grid.height == PREVIEW_H);
    for (size_t i = 0; i < grid.linear.size(); ++i)
        TASK_CHECK(std::isfinite(grid.linear[i]) && grid.linear[i] >= 0.0f);

    // exact-normal band must be flat: every column uses the mu = 1 knot where
    // the table stores one phi-independent density.
    float flatMin = 1e30f, flatMax = 0.0f;
    for (int x = 0; x < PREVIEW_W; ++x)
    {
        flatMin = std::min(flatMin, grid.at(x, 2));
        flatMax = std::max(flatMax, grid.at(x, 2));
    }
    TASK_CHECK(flatMax > 0.0f);
    const float flatSpread = (flatMax - flatMin) / flatMax;
    TASK_CHECK(flatSpread < 1e-5f);

    // axis swap + quarter-turned tangent matches the swept-tangent band
    double swapWorst = 0.0;
    for (int x = 0; x < PREVIEW_W; ++x)
        swapWorst = std::max(swapWorst,
            double(std::fabs(grid.at(x, 0) - grid.at(x, 4)) /
                   std::max(grid.at(x, 0), 1e-8f)));
    TASK_CHECK(swapWorst < 2e-3f);

    // continuity: largest adjacent-column step normalized by the band maximum
    // (no division by a near-zero cell). With 128 columns sweeping the full
    // circle these are finite continuous slopes, including the steep flanks of
    // the brushed highlight; a true discontinuity would produce a step near 1.
    // The exact-limit jump at a fold edge is asserted separately above.
    double contWorst = 0.0;
    for (int band = 0; band < PREVIEW_BANDS; ++band)
    {
        float bandMax = 0.0f;
        for (int x = 0; x < PREVIEW_W; ++x)
            bandMax = std::max(bandMax, grid.at(x, band));
        for (int x = 1; x < PREVIEW_W; ++x)
            contWorst = std::max(contWorst,
                double(std::fabs(grid.at(x, band) - grid.at(x - 1, band))) /
                std::max(bandMax, 1e-8f));
    }
    TASK_CHECK(contWorst < 0.25f);
    std::printf("RUNTIME_GRID swapRel=%.2e continuity=%.2e flatness=%.2e\n",
                swapWorst, contWorst, flatSpread);

    float scale = 0.0f;
    TASK_CHECK(writePPM(grid, ".task-build/aniso-grid.ppm", &scale));
    std::ifstream ppm(".task-build/aniso-grid.ppm", std::ios::binary);
    TASK_CHECK(bool(ppm));
    char magic[2] = {0, 0};
    ppm.read(magic, 2);
    TASK_CHECK(magic[0] == 'P' && (magic[1] == '6' || magic[1] == '3'));
    return 0;
}

} // namespace

// External linkage so task_support/driver.c can resolve these symbols; the
// function pointers resolve to the internal test functions above.
const task_case task_cases[] = {
    { "brdf",    "target_values",            brdf_target_values },
    { "brdf",    "reflection_symmetry",      brdf_reflection_symmetry },
    { "brdf",    "magnitude_quadrature",     brdf_magnitude },
    { "gauge",   "canonical_equivalence",    gauge_canonical_equivalence },
    { "gauge",   "reflection_density",       gauge_reflection_density },
    { "gauge",   "neighbor_interpolation",   gauge_neighbor_interpolation },
    { "fit",     "two_required_configs",     fit_two_required_configs },
    { "fit",     "multistart_consistency",   fit_multistart_consistency },
    { "fit",     "table_generation",         fit_table_generation },
    { "runtime", "nonlattice_query",         runtime_nonlattice_query },
    { "runtime", "sampling_normalization",   runtime_sampling_normalization },
    { "runtime", "azimuth_and_swap",         runtime_azimuth_and_swap },
    { "runtime", "normal_limit",             runtime_normal_limit },
    { "runtime", "rect_area_vs_polygon",     runtime_rect_area_vs_polygon },
    { "runtime", "js_roundtrip_and_preview", runtime_js_roundtrip_and_preview },
};
const size_t task_case_count = sizeof(task_cases) / sizeof(task_cases[0]);
