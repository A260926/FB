// Four dimensional anisotropic LTC table.
//
// Axis order (everywhere: C++ export, JavaScript upload, GLSL decode):
//   0: alpha_x  (log-spaced knots in [0.2, 1])
//   1: alpha_y  (log-spaced knots in [0.2, 1])
//   2: mu = V.z (linear knots in [0.25, 1])
//   3: phi      (linear knots in [0, pi/2], first quadrant only)
//
// Cell index with N knots per axis:
//   id = (((ia*N + iy)*N + imu)*N + iphi)
// Each cell stores 10 floats: the nine entries of the fitted matrix M in
// column-major order (m00,m10,m20, m01,m11,m21, m02,m12,m22 -- matching the
// GLSL mat3 constructor convention) followed by the hemisphere-integrated
// magnitude of the target.
//
// Matrices are stored in the canonical gauge of aniso_ltc.h, so quadrilinear
// interpolation of the raw cell data never mixes different representatives of
// the same density. The inverse is taken only at the point of use.
#ifndef ANISO_TABLE_H
#define ANISO_TABLE_H

#include <cstdio>
#include <cstring>
#include <cmath>
#include <string>
#include <vector>
#include <fstream>
#include <sstream>
#include <iomanip>
#include <glm/glm.hpp>
#include "aniso_ggx.h"
#include "aniso_ltc.h"

namespace aniso {

static const int TABLE_N = 4;
static const float ALPHA_MIN = 0.2f;
static const float ALPHA_MAX = 1.0f;
static const float MU_MIN = 0.25f;
static const float MU_MAX = 1.0f;
static const float PHI_MAX = 0.5f * PI;
static const int CELL_FLOATS = 10;

struct AnisoTable
{
    int n;
    float axes[4][TABLE_N];
    std::vector<float> cells; // n^4 * CELL_FLOATS

    AnisoTable() : n(TABLE_N), cells(size_t(TABLE_N) * TABLE_N * TABLE_N * TABLE_N * CELL_FLOATS, 0.0f)
    {
        makeKnots(TABLE_N, axes);
    }

    static int cellCount(int n) { return n * n * n * n; }

    static int index(int ia, int iy, int imu, int iphi, int n)
    {
        return (((ia * n + iy) * n + imu) * n + iphi);
    }

    static void makeKnots(int n, float knots[4][TABLE_N])
    {
        const float la0 = std::log(ALPHA_MIN), la1 = std::log(ALPHA_MAX);
        for (int i = 0; i < n; ++i)
        {
            const float t = float(i) / (n - 1);
            knots[0][i] = std::exp(la0 + (la1 - la0) * t);
            knots[1][i] = knots[0][i];
            knots[2][i] = MU_MIN + (MU_MAX - MU_MIN) * t;
            knots[3][i] = PHI_MAX * t;
        }
    }

    const float* cell(int id) const { return &cells[size_t(id) * CELL_FLOATS]; }
    float* cell(int id) { return &cells[size_t(id) * CELL_FLOATS]; }

    mat3 matrix(int id) const
    {
        const float* c = cell(id);
        return mat3(c[0], c[1], c[2],
                    c[3], c[4], c[5],
                    c[6], c[7], c[8]);
    }

    float magnitude(int id) const { return cell(id)[9]; }
};

// View direction for a grid cell (table frame, first-quadrant azimuth).
inline vec3 gridView(const AnisoTable& t, int imu, int iphi)
{
    const float mu = t.axes[2][imu];
    const float phi = t.axes[3][iphi];
    const float s = std::sqrt(std::max(0.0f, 1.0f - mu * mu));
    return vec3(s * std::cos(phi), s * std::sin(phi), mu);
}

// ---------------------------------------------------------------------------
// table generation (production fitting entry point)
// ---------------------------------------------------------------------------

// Discrete reflection fold of an azimuth into the first quadrant. The
// anisotropic GGX target has reflection (sign-flip) rather than continuous
// rotational symmetry, so the fold is an orthogonal sign matrix F with
// V_folded = F * V. When det(F) < 0 a right-multiplied copy H = F restores a
// positive-determinant physical representative M_phys = F * M_fold * H that
// represents exactly the same density.
struct Fold
{
    mat3 F;
    mat3 H;
    float phiFolded;
    int quadrant;
};

inline Fold foldAzimuth(float phi)
{
    const float twoPi = 2.0f * PI;
    while (phi < 0.0f) phi += twoPi;
    while (phi >= twoPi) phi -= twoPi;

    Fold f;
    float sx = 1.0f, sy = 1.0f;
    if (phi <= 0.5f * PI)
    {
        f.quadrant = 0;
        f.phiFolded = phi;
    }
    else if (phi <= PI)
    {
        f.quadrant = 1;
        sx = -1.0f;                 // flip x: alpha -> pi - alpha
        f.phiFolded = PI - phi;
    }
    else if (phi <= 1.5f * PI)
    {
        f.quadrant = 2;
        sx = sy = -1.0f;            // half turn: alpha -> alpha - pi
        f.phiFolded = phi - PI;
    }
    else
    {
        f.quadrant = 3;
        sy = -1.0f;                 // flip y: alpha -> 2pi - alpha
        f.phiFolded = twoPi - phi;
    }
    f.F = mat3(sx, 0.0f, 0.0f,
               0.0f, sy, 0.0f,
               0.0f, 0.0f, 1.0f);
    // det(F) = sx*sy; for the two single-flip quadrants use H = F so that
    // det(F M H) stays positive; otherwise H is the identity.
    const float hx = (sx * sy < 0.0f) ? sx : 1.0f;
    const float hy = (sx * sy < 0.0f) ? sy : 1.0f;
    f.H = mat3(hx, 0.0f, 0.0f,
               0.0f, hy, 0.0f,
               0.0f, 0.0f, 1.0f);
    return f;
}

// Positive-determinant physical matrix for a folded table matrix.
inline mat3 physicalMatrix(const mat3& Mfold, const Fold& f)
{
    return f.F * Mfold * f.H;
}

struct AnisoGenStats
{
    int fitsRun;
    int fitsFailed;
    float worstCondition;
    float worstTrainError;
};

// defined below; used by ... (queryTable follows its fold helpers)

// Fit the primary (alpha_x >= alpha_y) pairs and derive the rest through the
// exact GGX symmetries. Every exported matrix is in the det-positive
// canonical gauge of aniso_ltc.h.
inline bool generateTable(AnisoTable& t, AnisoGenStats& stats,
                          int coarseSamples = 12, int fineSamples = 28)
{
    stats = AnisoGenStats();
    stats.worstCondition = 0.0f;
    stats.worstTrainError = 0.0f;
    const int n = t.n;

    auto store = [&](int ia, int iy, int imu, int iphi, const mat3& Mraw,
                     float ax, float ay, const vec3& V) -> bool
    {
        mat3 Mc;
        if (!canonicalGauge(Mraw, Mc))
        {
            ++stats.fitsFailed;
            return false;
        }
        if (glm::determinant(Mc) < 1e-9f)
        {
            ++stats.fitsFailed;
            return false;
        }
        stats.worstCondition = std::max(stats.worstCondition, matrixCondition(Mc));
        const float mag = targetMagnitude(ax, ay, V, 32);
        float* c = t.cell(AnisoTable::index(ia, iy, imu, iphi, n));
        std::memcpy(c, glm::value_ptr(Mc), 9 * sizeof(float));
        c[9] = mag;
        return true;
    };

    for (int ia = n - 1; ia >= 0; --ia)
    for (int iy = n - 1; iy >= 0; --iy)
    {
        if (ia < iy)
            continue; // swapped pairs are derived below
        const float ax = t.axes[0][ia];
        const float ay = t.axes[1][iy];
        const bool diagonal = (ia == iy);

        for (int imu = 0; imu < n; ++imu)
        {
            const bool normalView = (imu == n - 1);
            const int phiCount = normalView ? 1 : n;

            for (int iphi = 0; iphi < phiCount; ++iphi)
            {
                const vec3 V = gridView(t, imu, iphi);
                ++stats.fitsRun;

                if (diagonal && iphi > 0)
                {
                    // Exact azimuthal symmetry of equal widths: the fit at
                    // azimuth phi is Rz(phi) times the phi = 0 fit. This is
                    // exact rather than another optimization, so no local
                    // minimum can appear at a quadrant boundary.
                    const int id0 = AnisoTable::index(ia, iy, imu, 0, n);
                    const mat3 M0 = t.matrix(id0);
                    if (!store(ia, iy, imu, iphi, rotZ(t.axes[3][iphi]) * M0,
                               ax, ay, V))
                        return false;
                    continue;
                }

                AnisoFitResult r = fitAnisoLTC(ax, ay, V, 0,
                                               coarseSamples, fineSamples);
                if (!r.ok || !std::isfinite(r.trainError))
                {
                    ++stats.fitsFailed;
                    return false;
                }
                stats.worstTrainError = std::max(stats.worstTrainError,
                                                 r.trainError);
                if (!store(ia, iy, imu, iphi, r.M, ax, ay, V))
                    return false;
            }

            // Normal view: phi is meaningless, all cells hold one density.
            if (normalView)
            {
                const int id0 = AnisoTable::index(ia, iy, imu, 0, n);
                for (int iphi = 1; iphi < n; ++iphi)
                {
                    const int id = AnisoTable::index(ia, iy, imu, iphi, n);
                    std::memcpy(t.cell(id), t.cell(id0),
                                CELL_FLOATS * sizeof(float));
                }
            }
        }
    }

    // Enforce the exact reflection symmetry on the phi = pi/2 fold edge of the
    // primary cells so the two sides of a quadrant boundary meet with the same
    // limit. The anisotropic target at phi = pi/2 is invariant under an x flip
    // (Sy); averaging a boundary matrix with its reflected representative
    // converges to a fixed point of that symmetry. Swapped cells are derived
    // afterwards and inherit the symmetry by construction. Equal-width cells
    // are exact Rz rotations and already satisfy it, so they are skipped.
    {
        const mat3 Sy(-1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f);
        for (int ia = 0; ia < n; ++ia)
        for (int iy = 0; iy <= ia; ++iy)
        for (int imu = 0; imu < n - 1; ++imu)
        {
            if (ia == iy)
                continue;
            const int iphi = n - 1;
            const int id = AnisoTable::index(ia, iy, imu, iphi, n);
            const mat3 Morig = t.matrix(id);
            mat3 M = Morig;
            bool valid = true;
            for (int it = 0; it < 6; ++it)
            {
                mat3 Ms;
                if (!canonicalGauge(0.5f * (M + Sy * M * Sy), Ms)
                    || glm::determinant(Ms) < 1e-6f
                    || matrixCondition(Ms) > 100.0f)
                {
                    // keep the fitted matrix rather than emit a singular cell
                    valid = false;
                    break;
                }
                M = Ms;
            }
            if (valid)
            {
                std::memcpy(&t.cells[size_t(id) * CELL_FLOATS],
                            glm::value_ptr(M), 9 * sizeof(float));
                stats.worstCondition = std::max(
                    stats.worstCondition, matrixCondition(M));
            }
        }
    }

    // Derive alpha_x < alpha_y cells from the swapped primary pair.
    // Exact target identity (verified numerically):
    //   f_{ay,ax}(L; Vt) = f_{ax,ay}(Rz(+pi/2) L; Vs), Vs = Rz(+pi/2) Vt.
    // The folded source matrix is turned into a det-positive physical
    // representative via physicalMatrix(); M_t = Rz(-pi/2) M_s keeps det > 0.
    for (int ia = 0; ia < n; ++ia)
    for (int iy = 0; iy < n; ++iy)
    {
        if (ia >= iy)
            continue;
        for (int imu = 0; imu < n; ++imu)
        for (int iphi = 0; iphi < n; ++iphi)
        {
            const vec3 Vt = gridView(t, imu, iphi);
            const vec3 Vs = rotZ(0.5f * PI) * Vt;
            const Fold fs = foldAzimuth(std::atan2(Vs.y, Vs.x));

            // the folded source azimuth lands exactly on a table knot
            int sph = -1;
            for (int k = 0; k < n; ++k)
                if (std::fabs(t.axes[3][k] - fs.phiFolded) < 1e-5f)
                    sph = k;
            if (sph < 0)
            {
                ++stats.fitsFailed;
                return false;
            }

            const mat3 MfoldSrc = t.matrix(
                AnisoTable::index(iy, ia, imu, sph, n));
            const mat3 MsPhys = physicalMatrix(MfoldSrc, fs);
            const mat3 MtPhys = rotZ(-0.5f * PI) * MsPhys;

            mat3 Mt;
            if (!canonicalGauge(MtPhys, Mt))
            {
                ++stats.fitsFailed;
                return false;
            }
            if (glm::determinant(Mt) < 1e-9f)
            {
                ++stats.fitsFailed;
                return false;
            }
            stats.worstCondition = std::max(
                stats.worstCondition, matrixCondition(Mt));
            const int id = AnisoTable::index(ia, iy, imu, iphi, n);
            float* c = t.cell(id);
            std::memcpy(c, glm::value_ptr(Mt), 9 * sizeof(float));
            // the hemisphere magnitude is invariant under the swap+rotation;
            // copy the source cell's value rather than re-integrating, which
            // would add deterministic-grid quadrature noise to an exact symmetry
            c[9] = t.cell(AnisoTable::index(iy, ia, imu, sph, n))[9];
        }
    }

    for (size_t i = 0; i < t.cells.size(); ++i)
        if (!std::isfinite(t.cells[i]))
        {
            ++stats.fitsFailed;
            return false;
        }
    return true;
}

// ---------------------------------------------------------------------------
// quadrilinear query with full-circle azimuth folding
// ---------------------------------------------------------------------------

// Find knot interval and interpolation fraction for a monotone axis.
inline bool locateKnots(const float* knots, int n, float x, int& lo, float& frac)
{
    if (x < knots[0] - 1e-6f || x > knots[n - 1] + 1e-6f)
        return false;
    x = clampf(x, knots[0], knots[n - 1]);
    lo = 0;
    for (int i = 0; i < n - 1; ++i)
    {
        if (x <= knots[i + 1])
        {
            lo = i;
            frac = (x - knots[i]) / (knots[i + 1] - knots[i]);
            return true;
        }
    }
    lo = n - 2;
    frac = 1.0f;
    return true;
}

// Query the table at an arbitrary material-frame view direction. V.z must be
// inside the table range; the azimuth covers the full circle. Returns the
// interpolated folded matrix and the fold descriptor; the positive
// determinant physical matrix is physicalMatrix(Mfold, fold).
inline bool queryTable(const AnisoTable& t, float ax, float ay,
                       const vec3& V, mat3& MfoldOut, float& magnitudeOut,
                       Fold& foldOut)
{
    if (V.z < MU_MIN - 1e-6f || V.z > MU_MAX + 1e-6f)
        return false;
    const int n = t.n;
    int ia, iy, imu, ip;
    float fa, fy, fm, fp;
    if (!locateKnots(t.axes[0], n, clampf(ax, ALPHA_MIN, ALPHA_MAX), ia, fa)) return false;
    if (!locateKnots(t.axes[1], n, clampf(ay, ALPHA_MIN, ALPHA_MAX), iy, fy)) return false;
    if (!locateKnots(t.axes[2], n, V.z, imu, fm)) return false;

    const Fold fold = foldAzimuth(std::atan2(V.y, V.x));
    if (!locateKnots(t.axes[3], n, fold.phiFolded, ip, fp)) return false;

    float acc[CELL_FLOATS];
    std::memset(acc, 0, sizeof(acc));
    for (int da = 0; da < 2; ++da)
    for (int dy = 0; dy < 2; ++dy)
    for (int dm = 0; dm < 2; ++dm)
    for (int dp = 0; dp < 2; ++dp)
    {
        const float w = (da ? fa : 1.0f - fa)
                      * (dy ? fy : 1.0f - fy)
                      * (dm ? fm : 1.0f - fm)
                      * (dp ? fp : 1.0f - fp);
        const int id = AnisoTable::index(ia + da, iy + dy, imu + dm, ip + dp, n);
        const float* c = t.cell(id);
        for (int k = 0; k < CELL_FLOATS; ++k)
            acc[k] += w * c[k];
    }

    MfoldOut = mat3(acc[0], acc[1], acc[2],
                    acc[3], acc[4], acc[5],
                    acc[6], acc[7], acc[8]);
    magnitudeOut = acc[9];
    foldOut = fold;
    if (!std::isfinite(glm::determinant(MfoldOut)) ||
        glm::determinant(MfoldOut) < 1e-9f)
        return false;
    return true;
}

// ---------------------------------------------------------------------------
// serialization: the single file shared by the WebGL page and the headless
// C++ preview.
// ---------------------------------------------------------------------------

inline std::string writeAnisoJS(const AnisoTable& t)
{
    std::ostringstream o;
    o << "// Anisotropic GGX LTC table, generated by fit/aniso_table.h.\n";
    o << "// Axis order: [alpha_x, alpha_y, mu=V.z, phi(first quadrant)].\n";
    o << "// Cell id = (((ia*n+iy)*n+imu)*n+iphi); each cell holds 10 floats:\n";
    o << "// 9 matrix entries of M, column major (m00,m10,m20,m01,m11,m21,\n";
    o << "// m02,m12,m22 -- identical to the GLSL mat3 column order), then the\n";
    o << "// hemisphere-integrated target magnitude. Invert M at use time.\n";
    o << "var g_aniso = {\n";
    o << "  n: " << t.n << ",\n";
    const char* names[4] = {"alphaX", "alphaY", "mu", "phi"};
    for (int a = 0; a < 4; ++a)
    {
        o << "  " << names[a] << ": [";
        for (int i = 0; i < t.n; ++i)
            o << std::setprecision(9) << t.axes[a][i] << (i + 1 < t.n ? ", " : "");
        o << "],\n";
    }
    o << "  cellFloats: " << CELL_FLOATS << ",\n";
    o << "  cells: [\n";
    const int count = AnisoTable::cellCount(t.n);
    for (int id = 0; id < count; ++id)
    {
        const float* c = t.cell(id);
        o << "    ";
        for (int k = 0; k < CELL_FLOATS; ++k)
            o << std::setprecision(9) << c[k] << (k + 1 < CELL_FLOATS ? ", " : "");
        o << (id + 1 < count ? "," : "") << "\n";
    }
    o << "  ]\n};\n";
    return o.str();
}

inline bool exportAnisoJS(const AnisoTable& t, const std::string& path)
{
    std::ofstream f(path.c_str());
    if (!f)
        return false;
    f << writeAnisoJS(t);
    return bool(f);
}

// Minimal deterministic reader for the file above: pulls the knot arrays and
// the flat cell array back out. This is what the headless preview uses, so
// the C++ and WebGL sides genuinely consume the same data.
inline bool parseAnisoJS(const std::string& text, AnisoTable& t)
{
    size_t pos = 0;
    const char* names[4] = {"alphaX", "alphaY", "mu", "phi"};
    for (int a = 0; a < 4; ++a)
    {
        size_t key = text.find(names[a], pos);
        size_t lb = text.find('[', key);
        size_t rb = text.find(']', lb);
        if (key == std::string::npos || lb == std::string::npos || rb == std::string::npos)
            return false;
        std::string block = text.substr(lb + 1, rb - lb - 1);
        std::istringstream ss(block);
        for (int i = 0; i < t.n; ++i)
        {
            float v;
            ss >> v;
            if (ss.fail())
                return false;
            t.axes[a][i] = v;
            ss.ignore(1, ',');
        }
        pos = rb;
    }
    size_t key = text.find("cells", pos);
    size_t lb = text.find('[', key);
    size_t rb = text.find(']', lb);
    if (key == std::string::npos || lb == std::string::npos || rb == std::string::npos)
        return false;
    std::istringstream ss(text.substr(lb + 1, rb - lb - 1));
    const size_t expected = size_t(AnisoTable::cellCount(t.n)) * CELL_FLOATS;
    t.cells.resize(expected);
    for (size_t i = 0; i < expected; ++i)
    {
        float v;
        ss >> v;
        if (ss.fail())
            return false;
        t.cells[i] = v;
        ss.ignore(1, ',');
    }
    return true;
}

inline bool loadAnisoJS(const std::string& path, AnisoTable& t)
{
    std::ifstream f(path.c_str());
    if (!f)
        return false;
    std::ostringstream ss;
    ss << f.rdbuf();
    return parseAnisoJS(ss.str(), t);
}

} // namespace aniso

#endif
