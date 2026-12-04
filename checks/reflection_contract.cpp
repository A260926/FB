/*
// Copyright (c) 2012-2017 CICM - Universite Paris 8 - Labex Arts H2H.
// Authors :
// 2012: Pierre Guillot, Eliott Paris & Julien Colafrancesco.
// 2012-2015: Pierre Guillot & Eliott Paris & Thomas Le Meur (Light version)
// 2016-2017: Pierre Guillot.
// For information on usage and redistribution, and for a DISCLAIMER OF ALL
// WARRANTIES, see the file, "LICENSE.txt," in this distribution.
*/

// Numerical contract for the directional 3D reflection processor.
// Every spherical-harmonic evaluation and every reflection matrix used as a
// reference here is implemented independently of the production code (the
// production object is the only thing under test).

// driver.c is compiled as C++ by the build, so the harness symbols use C++
// linkage and the header must be included without an extern "C" wrapper.
#include "task_support/check.h"

#include "Sources/Hoa_Reflection.hpp"
#include "Sources/Hoa_Encoder.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <exception>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

namespace
{
    using std::size_t;

    // Named per-degree delay tables (compound literals are a C, not C++, feature).
    const size_t delay1[1] = {1};
    const size_t delay3[3] = {1, 1, 1};
    const size_t delay3_zero[3] = {1, 0, 1};
    const size_t delay4[4] = {1, 1, 1, 1};
    const size_t delay6[6] = {1, 1, 1, 1, 1, 1};
    const size_t delay7[7] = {1, 1, 1, 1, 1, 1, 1};

    // ----------------------------------------------------------------------------
    // Independent real SN3D spherical harmonics, ACN indexing, library frame.
    // The library basis equals (-1)^|m| times the Condon-Shortley real SH with
    // azimuth az = atan2(y, x) - pi/2 and t = z.
    // ----------------------------------------------------------------------------
    void independentSH(size_t L, double ux, double uy, double uz, double* y)
    {
        const double az = std::atan2(uy, ux) - HOA_PI2;
        const double t = uz;
        double P[7][7] = {};
        P[0][0] = 1.;
        for(size_t l = 1; l <= L; ++l)
        {
            const double s = std::sqrt(1. - t * t);
            P[l][l] = -(2. * static_cast<double>(l) - 1.) * s * P[l - 1][l - 1];
            P[l][l - 1] = (2. * static_cast<double>(l) - 1.) * t * P[l - 1][l - 1];
            for(size_t m = 0; m + 2 <= l; ++m)
                P[l][m] = ((2. * static_cast<double>(l) - 1.) * t * P[l - 1][m]
                           - static_cast<double>(l + m - 1) * P[l - 2][m])
                          / static_cast<double>(l - m);
        }
        for(size_t l = 0; l <= L; ++l)
        {
            for(long m = -static_cast<long>(l); m <= static_cast<long>(l); ++m)
            {
                const size_t am = static_cast<size_t>(std::abs(m));
                double f1 = 1., f2 = 1.;
                for(long k = 1; k <= static_cast<long>(l) - static_cast<long>(am); ++k) f1 *= k;
                for(long k = 1; k <= static_cast<long>(l) + static_cast<long>(am); ++k) f2 *= k;
                const double ksh = (m == 0 ? 1. : std::sqrt(2.)) * std::sqrt(f1 / f2);
                const double cs = (m == 0) ? 1.
                    : (m > 0 ? std::cos(static_cast<double>(am) * az)
                             : std::sin(static_cast<double>(am) * az));
                const double sgn = (am % 2u) ? -1. : 1.;
                y[l * (l + 1) + m] = sgn * ksh * P[l][am] * cs;
            }
        }
    }

    void gaussLegendre(size_t n, std::vector<double>& nodes, std::vector<double>& weights)
    {
        nodes.assign(n, 0.);
        weights.assign(n, 0.);
        for(size_t i = 0; i < n; ++i)
        {
            double x = std::cos(HOA_PI * (static_cast<double>(i) + 0.75)
                                / (static_cast<double>(n) + 0.5));
            for(int it = 0; it < 100; ++it)
            {
                double p0 = 1., p1 = 0.;
                for(size_t j = 1; j <= n; ++j)
                {
                    const double p2 = p1; p1 = p0;
                    p0 = ((2. * static_cast<double>(j) - 1.) * x * p1
                          - (static_cast<double>(j) - 1.) * p2) / static_cast<double>(j);
                }
                const double dp = static_cast<double>(n) * (x * p0 - p1) / (x * x - 1.);
                const double dx = p0 / dp;
                x -= dx;
                if(std::fabs(dx) < 1e-16) break;
            }
            double p0 = 1., p1 = 0.;
            for(size_t j = 1; j <= n; ++j)
            {
                const double p2 = p1; p1 = p0;
                p0 = ((2. * static_cast<double>(j) - 1.) * x * p1
                      - (static_cast<double>(j) - 1.) * p2) / static_cast<double>(j);
            }
            const double dp = static_cast<double>(n) * (x * p0 - p1) / (x * x - 1.);
            nodes[i] = x;
            weights[i] = 2. / ((1. - x * x) * dp * dp);
        }
    }

    void quatMatrix(const double q[4], double R[3][3])
    {
        const double w = q[0], x = q[1], y = q[2], z = q[3];
        R[0][0] = 1. - 2. * (y * y + z * z);
        R[0][1] = 2. * (x * y - z * w);
        R[0][2] = 2. * (x * z + y * w);
        R[1][0] = 2. * (x * y + z * w);
        R[1][1] = 1. - 2. * (x * x + z * z);
        R[1][2] = 2. * (y * z - x * w);
        R[2][0] = 2. * (x * z - y * w);
        R[2][1] = 2. * (y * z + x * w);
        R[2][2] = 1. - 2. * (x * x + y * y);
    }

    size_t degreeOf(size_t acn) { return static_cast<size_t>(std::sqrt(static_cast<double>(acn))); }

    // Independent spherical L2 projection of r(u) f(R^-1 u).
    std::vector<double> independentOperator(size_t L, const double qraw[4],
                                            const double vraw[3], const double b[3],
                                            size_t nt, size_t np)
    {
        double q[4], v[3];
        double qn = 0.;
        for(int i = 0; i < 4; ++i) qn += qraw[i] * qraw[i];
        qn = std::sqrt(qn);
        for(int i = 0; i < 4; ++i) q[i] = qraw[i] / qn;
        double vn = 0.;
        for(int i = 0; i < 3; ++i) vn += vraw[i] * vraw[i];
        vn = std::sqrt(vn);
        for(int i = 0; i < 3; ++i) v[i] = vraw[i] / vn;

        double R[3][3];
        quatMatrix(q, R);
        const size_t N = (L + 1) * (L + 1);
        std::vector<double> A(N * N, 0.), yu(N), yw(N);
        std::vector<double> nodes, weights;
        gaussLegendre(nt, nodes, weights);
        const double dphi = HOA_2PI / static_cast<double>(np);
        for(size_t it = 0; it < nt; ++it)
        {
            const double z = nodes[it];
            const double ring = std::sqrt(std::max(0., 1. - z * z));
            for(size_t jp = 0; jp < np; ++jp)
            {
                const double phi = dphi * static_cast<double>(jp);
                const double ux = ring * std::cos(phi);
                const double uy = ring * std::sin(phi);
                const double uz = z;
                const double wx = R[0][0] * ux + R[1][0] * uy + R[2][0] * uz;
                const double wy = R[0][1] * ux + R[1][1] * uy + R[2][1] * uz;
                const double wz = R[0][2] * ux + R[1][2] * uy + R[2][2] * uz;
                const double tt = v[0] * ux + v[1] * uy + v[2] * uz;
                const double r = b[0] + b[1] * tt + b[2] * tt * tt;
                const double wn = weights[it] * dphi / (4. * HOA_PI);
                independentSH(L, ux, uy, uz, yu.data());
                independentSH(L, wx, wy, wz, yw.data());
                for(size_t a = 0; a < N; ++a)
                {
                    const double rw = wn * static_cast<double>(2 * degreeOf(a) + 1) * yu[a] * r;
                    for(size_t bb = 0; bb < N; ++bb)
                        A[a * N + bb] += rw * yw[bb];
                }
            }
        }
        return A;
    }

    double maxAbsDiff(const std::vector<double>& a, const std::vector<double>& b)
    {
        double m = 0.;
        for(size_t i = 0; i < a.size(); ++i)
            m = std::max(m, std::fabs(a[i] - b[i]));
        return m;
    }

    double energySN3D(const std::vector<double>& c)
    {
        double e = 0.;
        for(size_t a = 0; a < c.size(); ++a)
            e += c[a] * c[a] / static_cast<double>(2 * degreeOf(a) + 1);
        return e;
    }

    void matVec(const std::vector<double>& A, size_t N,
                const std::vector<double>& x, std::vector<double>& y)
    {
        y.assign(N, 0.);
        for(size_t a = 0; a < N; ++a)
        {
            double s = 0.;
            for(size_t bb = 0; bb < N; ++bb) s += A[a * N + bb] * x[bb];
            y[a] = s;
        }
    }

    // Deterministic pseudo-random aperiodic samples.
    double lcgValue(unsigned long& state)
    {
        state = state * 6364136223846793005UL + 1442695040888963407UL;
        const double u = static_cast<double>(state >> 33) / static_cast<double>(1UL << 31);
        return 2. * u - 1.;
    }

    // Independent reference recursion for the per-degree delay feedback loop.
    // operators[n] selects the matrix for frame n (a time-varying blend is
    // supplied by the caller).
    void referenceLoop(size_t order, const size_t* delays, double g,
                       const std::vector<std::vector<double>>& operators,
                       const std::vector<double>& input, size_t frames,
                       std::vector<double>& wet)
    {
        const size_t N = (order + 1) * (order + 1);
        std::vector<std::vector<double>> ring(N);
        std::vector<size_t> pos(N, 0);
        for(size_t a = 0; a < N; ++a)
            ring[a].assign(delays[degreeOf(a)], 0.);
        wet.assign(frames * N, 0.);
        std::vector<double> z(N), az(N), s(N);
        for(size_t n = 0; n < frames; ++n)
        {
            const std::vector<double>& M = operators[n];
            for(size_t a = 0; a < N; ++a) z[a] = ring[a][pos[a]];
            matVec(M, N, z, az);
            for(size_t a = 0; a < N; ++a)
                s[a] = input[n * N + a] + g * az[a];
            for(size_t a = 0; a < N; ++a)
            {
                wet[n * N + a] = z[a];
                ring[a][pos[a]] = s[a];
                pos[a] = (pos[a] + 1) % ring[a].size();
            }
        }
    }

    hoa::ReflectionParameters makeParams(const double q[4], const double v[3],
                                         const double b[3])
    {
        hoa::ReflectionParameters p{};
        for(int i = 0; i < 4; ++i) p.rotation[i] = q[i];
        for(int i = 0; i < 3; ++i) { p.direction[i] = v[i]; p.mask[i] = b[i]; }
        return p;
    }
}

// ============================================================================
// PROJECTION
// ============================================================================
static int proj_analytic_coupling()
{
    const size_t L = 3, N = (L + 1) * (L + 1);
    const double qI[4] = {1, 0, 0, 0};
    const double vz[3] = {0, 0, 1};
    {
        // r = b0 + b1 t (v = z, in [0,1]): A_{l1m0, W} = b1, no degree-2 term.
        const double b[3] = {0.5, 0.3, 0.};
        hoa::Reflection3d p(L, delay4, 0.5);
        TASK_CHECK(p.submit(makeParams(qI, vz, b), 0));
        const double* A = p.getCurrentOperator();
        TASK_CHECK(std::fabs(A[2 * N + 0] - 0.3) < 1e-10);
        TASK_CHECK(std::fabs(A[6 * N + 0]) < 1e-10);
        // axial mask (v = z) preserves azimuthal order m: the m=0 row only
        // touches m=0 columns (ACN 0, 2, 6, 12); every other column vanishes.
        for(size_t bb = 0; bb < N; ++bb)
        {
            const long m = static_cast<long>(bb)
                - static_cast<long>(degreeOf(bb)) * static_cast<long>(degreeOf(bb) + 1);
            if(m != 0)
                TASK_CHECK(std::fabs(A[2 * N + bb]) < 1e-10);
        }
    }
    {
        // r = b0 + b2 t^2: A_{l2m0, W} = 2 b2 / 3, no degree-1 coupling.
        const double b[3] = {0.4, 0., 0.2};
        hoa::Reflection3d p(L, delay4, 0.5);
        TASK_CHECK(p.submit(makeParams(qI, vz, b), 0));
        const double* A = p.getCurrentOperator();
        TASK_CHECK(std::fabs(A[6 * N + 0] - (2. * 0.2 / 3.)) < 1e-10);
        TASK_CHECK(std::fabs(A[2 * N + 0]) < 1e-10);
    }
    {
        // constant r = b0 acts as b0 times identity.
        const double b[3] = {0.55, 0., 0.};
        hoa::Reflection3d p(L, delay4, 0.5);
        TASK_CHECK(p.submit(makeParams(qI, vz, b), 0));
        const double* A = p.getCurrentOperator();
        for(size_t a = 0; a < N; ++a)
            for(size_t bb = 0; bb < N; ++bb)
                TASK_CHECK(std::fabs(A[a * N + bb] - (a == bb ? 0.55 : 0.)) < 1e-10);
    }
    return 0;
}

static int proj_constant_mask_is_rotation()
{
    for(size_t L = 1; L <= 5; ++L)
    {
        const size_t N = (L + 1) * (L + 1);
        // combined rotation quaternion (non-axis-aligned)
        double q[4] = {0.31, -0.52, 0.77, 0.41};
        double qn = 0.;
        for(int i = 0; i < 4; ++i) qn += q[i] * q[i];
        qn = std::sqrt(qn);
        for(int i = 0; i < 4; ++i) q[i] /= qn;
        const double v[3] = {0.6, -0.3, 0.7};
        const double b[3] = {1., 0., 0.};
        hoa::Reflection3d p(L, delay6, 0.5);
        TASK_CHECK(p.submit(makeParams(q, v, b), 0));
        const double* A = p.getCurrentOperator();

        double R[3][3];
        quatMatrix(q, R);

        for(size_t l = 0; l <= L; ++l)
        {
            const size_t s = l * l, sz = 2 * l + 1;
            // no cross-degree leakage
            for(size_t a = s; a < s + sz; ++a)
                for(size_t bb = 0; bb < N; ++bb)
                    if(degreeOf(bb) != l)
                        TASK_CHECK(std::fabs(A[a * N + bb]) < 1e-11);
            // each degree block is an orthogonal matrix
            for(size_t i = 0; i < sz; ++i)
                for(size_t j = 0; j < sz; ++j)
                {
                    double dot = 0.;
                    for(size_t k = 0; k < sz; ++k)
                        dot += A[(s + i) * N + (s + k)] * A[(s + j) * N + (s + k)];
                    TASK_CHECK(std::fabs(dot - (i == j ? 1. : 0.)) < 1e-10);
                }
        }

        // action on a plane wave equals rotating its direction
        hoa::Encoder<hoa::Hoa3d, double> enc(L);
        std::vector<double> c(N), rotated(N), expected(N);
        double one = 1.;
        const double az = 0.43, el = -0.27;
        enc.setCoordinates(1., az, el);
        enc.process(&one, c.data());
        matVec(std::vector<double>(A, A + N * N), N, c, rotated);
        double ux = std::cos(az + HOA_PI2) * std::cos(el);
        double uy = std::sin(az + HOA_PI2) * std::cos(el);
        double uz = std::sin(el);
        double rx = R[0][0] * ux + R[0][1] * uy + R[0][2] * uz;
        double ry = R[1][0] * ux + R[1][1] * uy + R[1][2] * uz;
        double rz = R[2][0] * ux + R[2][1] * uy + R[2][2] * uz;
        enc.setCoordinates(1., std::atan2(ry, rx) - HOA_PI2, std::asin(rz));
        enc.process(&one, expected.data());
        for(size_t a = 0; a < N; ++a)
            TASK_CHECK(std::fabs(rotated[a] - expected[a]) < 1e-9);

        // per-degree energy is preserved
        for(size_t l = 0; l <= L; ++l)
        {
            double ein = 0., eout = 0.;
            for(size_t a = l * l; a < (l + 1) * (l + 1); ++a)
            { ein += c[a] * c[a]; eout += rotated[a] * rotated[a]; }
            TASK_CHECK(std::fabs(ein - eout) < 1e-11);
        }
    }
    return 0;
}

static int proj_w_input_cross_order()
{
    const size_t L = 3, N = (L + 1) * (L + 1);
    const double qI[4] = {1, 0, 0, 0};
    const double v[3] = {0.3, 0.5, 0.814}; // non-axial, unit after normalization
    const double b[3] = {0.4, 0.3, 0.2};
    hoa::Reflection3d p(L, delay4, 0.5);
    TASK_CHECK(p.submit(makeParams(qI, v, b), 0));
    const double* A = p.getCurrentOperator();

    std::vector<double> c(N, 0.), out(N);
    c[0] = 1.; // W-only field
    matVec(std::vector<double>(A, A + N * N), N, c, out);

    // W must fan out into degree 1 and degree 2 (a genuine cross-order operator).
    double l1 = 0., l2 = 0.;
    for(size_t a = 1; a <= 3; ++a) l1 += std::fabs(out[a]);
    for(size_t a = 4; a <= 8; ++a) l2 += std::fabs(out[a]);
    TASK_CHECK(l1 > 1e-4);
    TASK_CHECK(l2 > 1e-4);

    // and it must match the independent integration, not a per-degree scalar
    const std::vector<double> ref = independentOperator(L, qI, v, b, 2 * L + 24, 4 * L + 28);
    for(size_t a = 0; a < N; ++a)
        TASK_CHECK(std::fabs(A[a * N + 0] - ref[a * N + 0]) < 2e-8);

    // prove it is not a block-diagonal per-degree weighting: W fans out into
    // higher degrees while A[W,W] is the spherical mean b0 + b2/3 (the linear
    // term averages to zero over the sphere).
    TASK_CHECK(std::fabs(A[0] - (b[0] + b[2] / 3.)) < 2e-8);
    return 0;
}

static int proj_full_matrix_matches_independent_integration()
{
    for(size_t L = 1; L <= 5; ++L)
    {
        const size_t N = (L + 1) * (L + 1);
        double q[4] = {0.55, 0.4, -0.62, 0.33}; // combined, non-axial rotation
        const double v[3] = {-0.4, 0.71, 0.58}; // non-axial direction
        const double b[3] = {0.45, 0.22, 0.18};
        hoa::Reflection3d p(L, delay6, 0.5);
        TASK_CHECK(p.submit(makeParams(q, v, b), 0));
        const std::vector<double> got(p.getCurrentOperator(),
                                      p.getCurrentOperator() + N * N);
        // independent, finer grid integration
        const std::vector<double> ref = independentOperator(L, q, v, b, 2 * L + 24, 4 * L + 28);
        TASK_CHECK(got.size() == ref.size());
        TASK_CHECK(maxAbsDiff(got, ref) < 2e-8);

        // a second, deliberately different grid must agree just as well
        const std::vector<double> ref2 = independentOperator(L, q, v, b, 2 * L + 40, 4 * L + 44);
        TASK_CHECK(maxAbsDiff(got, ref2) < 2e-8);
    }
    return 0;
}

static int proj_rotation_absorption_do_not_commute()
{
    const size_t L = 3, N = (L + 1) * (L + 1);
    double q[4] = {0.3, 0.5, 0.7, 0.4};
    const double v[3] = {0.6, -0.3, 0.7};
    const double b[3] = {0.5, 0.25, 0.2};
    const double qI[4] = {1, 0, 0, 0};
    const double bconst[3] = {1., 0., 0.};

    const std::vector<double> MR = independentOperator(L, q, v, b, 2 * L + 24, 4 * L + 28);
    const std::vector<double> M  = independentOperator(L, qI, v, b, 2 * L + 24, 4 * L + 28);
    const std::vector<double> Rm = independentOperator(L, q, v, bconst, 2 * L + 24, 4 * L + 28);

    // R M (rotation applied after the absorption) differs from M R (full operator)
    std::vector<double> RM(N * N, 0.);
    for(size_t i = 0; i < N; ++i)
        for(size_t j = 0; j < N; ++j)
        {
            double s = 0.;
            for(size_t k = 0; k < N; ++k) s += Rm[i * N + k] * M[k * N + j];
            RM[i * N + j] = s;
        }
    TASK_CHECK(maxAbsDiff(MR, RM) > 1e-3);

    // and the production operator is the in-loop M R form
    hoa::Reflection3d p(L, delay4, 0.5);
    TASK_CHECK(p.submit(makeParams(q, v, b), 0));
    const std::vector<double> got(p.getCurrentOperator(),
                                  p.getCurrentOperator() + N * N);
    TASK_CHECK(maxAbsDiff(got, MR) < 2e-8);
    TASK_CHECK(maxAbsDiff(got, RM) > 1e-3);
    return 0;
}

static int proj_energy_contraction()
{
    for(size_t L = 1; L <= 5; ++L)
    {
        const size_t N = (L + 1) * (L + 1);
        double q[4] = {0.2, -0.8, 0.4, 0.5};
        const double v[3] = {0.33, 0.66, 0.7};
        const double b[3] = {0.25, 0., 0.5}; // 0.25 .. 0.75 on the sphere
        hoa::Reflection3d p(L, delay6, 0.5);
        TASK_CHECK(p.submit(makeParams(q, v, b), 0));
        const std::vector<double> A(p.getCurrentOperator(),
                                    p.getCurrentOperator() + N * N);
        unsigned long seed = 12345 + L;
        for(int trial = 0; trial < 25; ++trial)
        {
            std::vector<double> x(N), y(N);
            for(size_t a = 0; a < N; ++a) x[a] = lcgValue(seed);
            matVec(A, N, x, y);
            TASK_CHECK(energySN3D(y) <= energySN3D(x) + 1e-12);
        }
    }
    return 0;
}

// ============================================================================
// FEEDBACK
// ============================================================================
static int fb_pulse_unequal_delays()
{
    const size_t L = 2, N = (L + 1) * (L + 1), frames = 30;
    const size_t delays[3] = {1, 2, 4};
    const double g = 0.45;
    const double qI[4] = {1, 0, 0, 0};
    const double v[3] = {0.3, 0.5, 0.814};
    const double b[3] = {0.6, 0.2, 0.15};

    hoa::Reflection3d p(L, delays, g);
    TASK_CHECK(p.submit(makeParams(qI, v, b), 0));
    const std::vector<double> M(p.getCurrentOperator(),
                                p.getCurrentOperator() + N * N);

    std::vector<double> input(frames * N, 0.), wet(frames * N, 0.);
    // one W impulse and one degree-2 impulse at frame 0
    input[0] = 1.0;
    input[0 * N + 8] = 0.7;

    p.process(input.data(), wet.data(), frames);

    std::vector<std::vector<double>> ops(frames, M);
    std::vector<double> ref;
    referenceLoop(L, delays, g, ops, input, frames, ref);
    for(size_t i = 0; i < frames * N; ++i)
        TASK_CHECK(std::fabs(wet[i] - ref[i]) < 1e-11);

    // first wet arrival timing follows each degree's own delay, for the degrees
    // that carry an impulse directly at frame 0 (degrees 0 and 2 here).
    const bool degreeImpulse[3] = {true, false, true};
    for(size_t l = 0; l <= L; ++l)
    {
        for(size_t n = 0; n < delays[l]; ++n)
            for(size_t a = l * l; a < (l + 1) * (l + 1); ++a)
                TASK_CHECK(wet[n * N + a] == 0.);
        if(degreeImpulse[l])
        {
            bool any = false;
            for(size_t a = l * l; a < (l + 1) * (l + 1); ++a)
                any = any || wet[delays[l] * N + a] != 0.;
            TASK_CHECK(any);
        }
    }
    return 0;
}

static int fb_aperiodic_multichannel()
{
    const size_t L = 2, N = (L + 1) * (L + 1), frames = 37;
    const size_t delays[3] = {2, 3, 5};
    const double g = 0.62;
    double q[4] = {0.4, 0.1, -0.8, 0.3};
    const double v[3] = {-0.5, 0.4, 0.77};
    const double b[3] = {0.5, 0.3, 0.12};

    hoa::Reflection3d p(L, delays, g);
    TASK_CHECK(p.submit(makeParams(q, v, b), 0));
    const std::vector<double> M(p.getCurrentOperator(),
                                p.getCurrentOperator() + N * N);

    unsigned long seed = 987654321UL;
    std::vector<double> input(frames * N, 0.), wet(frames * N, 0.);
    for(size_t i = 0; i < frames * N; ++i) input[i] = lcgValue(seed);

    p.process(input.data(), wet.data(), frames);

    std::vector<std::vector<double>> ops(frames, M);
    std::vector<double> ref;
    referenceLoop(L, delays, g, ops, input, frames, ref);
    for(size_t i = 0; i < frames * N; ++i)
        TASK_CHECK(std::fabs(wet[i] - ref[i]) < 1e-10);
    return 0;
}

static int fb_in_loop_rotation_vs_output_only()
{
    const size_t L = 1, N = (L + 1) * (L + 1), frames = 12;
    const size_t delays[2] = {1, 2};
    const double g = 0.5;
    double q[4] = {0.2, 0.3, 0.7, 0.6};
    const double v[3] = {0.5, -0.6, 0.62};
    const double b[3] = {0.55, 0.25, 0.15};
    const double qI[4] = {1, 0, 0, 0};
    const double bconst[3] = {1., 0., 0.};

    // in-loop operator (rotation + absorption)
    hoa::Reflection3d loop(L, delays, g);
    TASK_CHECK(loop.submit(makeParams(q, v, b), 0));
    const std::vector<double> MR(loop.getCurrentOperator(),
                                 loop.getCurrentOperator() + N * N);
    // absorption-only loop, rotation deferred to the output
    hoa::Reflection3d absorb(L, delays, g);
    TASK_CHECK(absorb.submit(makeParams(qI, v, b), 0));
    const std::vector<double> M(absorb.getCurrentOperator(),
                                absorb.getCurrentOperator() + N * N);
    const std::vector<double> Rm = independentOperator(L, q, v, bconst, 26, 30);

    std::vector<double> input(frames * N, 0.);
    input[0] = 1.;
    input[N + 2] = 0.8;
    std::vector<double> wetLoop(frames * N, 0.), wetAbsorb(frames * N, 0.);
    loop.process(input.data(), wetLoop.data(), frames);
    absorb.process(input.data(), wetAbsorb.data(), frames);

    std::vector<double> outputOnly(frames * N, 0.), tmp(N);
    for(size_t n = 0; n < frames; ++n)
    {
        matVec(Rm, N, std::vector<double>(wetAbsorb.begin() + n * N,
                                          wetAbsorb.begin() + (n + 1) * N), tmp);
        for(size_t a = 0; a < N; ++a) outputOnly[n * N + a] = tmp[a];
    }

    // they must be distinguishable, and the divergence is already present on the
    // first feedback return (an output-only rotation cannot alter the loop state)
    bool differs_early = false;
    size_t earliest = frames;
    for(size_t n = 0; n < frames; ++n)
    {
        bool frame_differs = false;
        for(size_t a = 0; a < N; ++a)
            if(std::fabs(wetLoop[n * N + a] - outputOnly[n * N + a]) > 1e-9)
                frame_differs = true;
        if(frame_differs)
        {
            differs_early = true;
            earliest = std::min(earliest, n);
        }
    }
    TASK_CHECK(differs_early);
    // first feedback round completes at the largest per-degree delay
    TASK_CHECK(earliest <= delays[L] + 1);

    // the in-loop processor still matches its own exact recursion
    std::vector<std::vector<double>> ops(frames, MR);
    std::vector<double> ref;
    referenceLoop(L, delays, g, ops, input, frames, ref);
    for(size_t i = 0; i < frames * N; ++i)
        TASK_CHECK(std::fabs(wetLoop[i] - ref[i]) < 1e-11);
    return 0;
}

static int fb_chunking_and_in_place()
{
    const size_t L = 2, N = (L + 1) * (L + 1), frames = 31;
    const size_t delays[3] = {2, 4, 7};
    const double g = 0.55;
    double q[4] = {0.7, 0.2, -0.4, 0.5};
    const double v[3] = {0.2, 0.8, 0.56};
    const double b[3] = {0.4, 0.3, 0.2};

    unsigned long seed = 555UL;
    std::vector<double> input(frames * N);
    for(double& x : input) x = lcgValue(seed);

    hoa::Reflection3d whole(L, delays, g);
    TASK_CHECK(whole.submit(makeParams(q, v, b), 0));
    std::vector<double> ref(frames * N, 0.);
    whole.process(input.data(), ref.data(), frames);

    const size_t chunks[] = {1, 7, 31};
    for(size_t ci = 0; ci < 3; ++ci)
    {
        const size_t chunk = chunks[ci];
        hoa::Reflection3d p(L, delays, g);
        TASK_CHECK(p.submit(makeParams(q, v, b), 0));
        std::vector<double> out(frames * N, 0.);
        for(size_t start = 0; start < frames; start += chunk)
        {
            const size_t len = std::min(chunk, frames - start);
            p.process(input.data() + start * N, out.data() + start * N, len);
        }
        for(size_t i = 0; i < frames * N; ++i)
            TASK_CHECK(std::fabs(out[i] - ref[i]) < 1e-12);
    }

    // in-place processing
    hoa::Reflection3d inplace(L, delays, g);
    TASK_CHECK(inplace.submit(makeParams(q, v, b), 0));
    std::vector<double> buffer = input;
    inplace.process(buffer.data(), buffer.data(), frames);
    for(size_t i = 0; i < frames * N; ++i)
        TASK_CHECK(std::fabs(buffer[i] - ref[i]) < 1e-12);
    return 0;
}

static int fb_transition_across_blocks()
{
    const size_t L = 1, N = (L + 1) * (L + 1), frames = 16, F = 6;
    const size_t delays[2] = {2, 3};
    const double g = 0.5;
    double q1[4] = {1., 0., 0., 0.}, q2[4] = {0.4, 0.5, 0.6, 0.5};
    const double v1[3] = {1., 0., 0.}, v2[3] = {0., 1., 0.};
    const double b1[3] = {0.7, 0.1, 0.1}, b2[3] = {0.45, 0.3, 0.2};

    const std::vector<double> oldM = independentOperator(L, q1, v1, b1, 26, 30);
    const std::vector<double> newM = independentOperator(L, q2, v2, b2, 26, 30);

    hoa::Reflection3d p(L, delays, g);
    TASK_CHECK(p.submit(makeParams(q1, v1, b1), 0));
    std::vector<double> input(frames * N, 0.);
    unsigned long seed = 4242UL;
    for(double& x : input) x = lcgValue(seed);

    // transition starts before the first frame
    TASK_CHECK(p.submit(makeParams(q2, v2, b2), F));

    std::vector<double> wet(frames * N, 0.);
    // feed in irregular block sizes spanning the transition
    const size_t cuts[] = {3, 1, 5, 2, 5};
    size_t done = 0;
    for(size_t ci = 0; ci < 5; ++ci)
    {
        const size_t len = std::min(cuts[ci], frames - done);
        p.process(input.data() + done * N, wet.data() + done * N, len);
        done += len;
    }
    TASK_CHECK(done == frames);

    // independent time-varying reference: j/F blend, j counted from 1
    std::vector<std::vector<double>> ops(frames);
    for(size_t n = 0; n < frames; ++n)
    {
        ops[n] = oldM;
        if(n < F)
        {
            const double alpha = static_cast<double>(n + 1) / static_cast<double>(F);
            for(size_t k = 0; k < N * N; ++k)
                ops[n][k] = (1. - alpha) * oldM[k] + alpha * newM[k];
        }
        else
        {
            ops[n] = newM;
        }
    }
    std::vector<double> ref;
    referenceLoop(L, delays, g, ops, input, frames, ref);
    for(size_t i = 0; i < frames * N; ++i)
        TASK_CHECK(std::fabs(wet[i] - ref[i]) < 1e-11);
    return 0;
}

static int fb_reject_during_transition_then_continue()
{
    const size_t L = 1, N = (L + 1) * (L + 1), frames = 12, F = 5;
    const size_t delays[2] = {1, 2};
    const double g = 0.4;
    const double qI[4] = {1, 0, 0, 0};
    const double v[3] = {1, 0, 0};
    const double b1[3] = {0.6, 0.2, 0.1}, b2[3] = {0.3, 0.4, 0.2}, b3[3] = {0.5, 0., 0.};

    const std::vector<double> M1 = independentOperator(L, qI, v, b1, 26, 30);
    const std::vector<double> M2 = independentOperator(L, qI, v, b2, 26, 30);

    hoa::Reflection3d p(L, delays, g);
    TASK_CHECK(p.submit(makeParams(qI, v, b1), 0));
    std::vector<double> input(frames * N, 0.);
    input[0] = 1.;
    TASK_CHECK(p.submit(makeParams(qI, v, b2), F));

    // a submission while fading is rejected and leaves the state untouched
    TASK_CHECK(!p.submit(makeParams(qI, v, b3), 0));

    std::vector<double> wet(frames * N, 0.);
    p.process(input.data(), wet.data(), 3);
    TASK_CHECK(!p.submit(makeParams(qI, v, b3), 0)); // still fading
    p.process(input.data() + 3 * N, wet.data() + 3 * N, frames - 3);

    // reference uses the original blend only; the rejected b3 never appears
    std::vector<std::vector<double>> ops(frames);
    for(size_t n = 0; n < frames; ++n)
    {
        ops[n] = M1;
        if(n < F)
        {
            const double alpha = static_cast<double>(n + 1) / static_cast<double>(F);
            for(size_t k = 0; k < N * N; ++k)
                ops[n][k] = (1. - alpha) * M1[k] + alpha * M2[k];
        }
        else ops[n] = M2;
    }
    std::vector<double> ref;
    referenceLoop(L, delays, g, ops, input, frames, ref);
    for(size_t i = 0; i < frames * N; ++i)
        TASK_CHECK(std::fabs(wet[i] - ref[i]) < 1e-11);

    // once the transition completed, a new submission is accepted
    TASK_CHECK(p.submit(makeParams(qI, v, b3), 0));
    return 0;
}

static int fb_tail_energy_non_increasing()
{
    const size_t L = 2, N = (L + 1) * (L + 1);
    const size_t delays[3] = {3, 5, 8};
    const double g = 0.7;
    double q[4] = {0.5, 0.2, -0.7, 0.4};
    const double v[3] = {0.4, 0.4, 0.82};
    const double b[3] = {0.3, 0.3, 0.3}; // stays within [0,1]

    const size_t drive = 10, tail = 60, total = drive + tail;
    std::vector<double> input(total * N, 0.);
    unsigned long seed = 31337UL;
    for(size_t n = 0; n < drive; ++n)
        for(size_t a = 0; a < N; ++a)
            input[n * N + a] = lcgValue(seed);

    // Drive the real processor and inspect its full delay-line weighted energy.
    hoa::Reflection3d p(L, delays, g);
    TASK_CHECK(p.submit(makeParams(q, v, b), 0));

    std::vector<double> frame(N), out(N);
    double previous = p.getHistoryEnergy();
    TASK_CHECK(previous == 0.);
    for(size_t n = 0; n < total; ++n)
    {
        for(size_t a = 0; a < N; ++a) frame[a] = input[n * N + a];
        p.process(frame.data(), out.data(), 1);
        const double energy = p.getHistoryEnergy();
        TASK_CHECK(std::isfinite(energy) && energy >= 0.);
        if(n >= drive)
        {
            // zero-input tail: the total delay-line weighted energy never grows;
            // no per-sample wet amplitude monotonicity is assumed.
            TASK_CHECK(energy <= previous + 1e-12);
        }
        previous = energy;
    }
    // a decaying tail must still hold residual energy (loop genuinely engaged)
    TASK_CHECK(p.getHistoryEnergy() > 0.);

    // cross-check the very same property against an independent reference ring
    const std::vector<double> M(p.getCurrentOperator(),
                                p.getCurrentOperator() + N * N);
    std::vector<std::vector<double>> ring(N);
    std::vector<size_t> pos(N, 0);
    for(size_t a = 0; a < N; ++a) ring[a].assign(delays[degreeOf(a)], 0.);
    auto ringEnergy = [&]() {
        double e = 0.;
        for(size_t a = 0; a < N; ++a)
        {
            const double w = 1. / static_cast<double>(2 * degreeOf(a) + 1);
            for(double s : ring[a]) e += w * s * s;
        }
        return e;
    };
    std::vector<double> z(N), az(N), s(N);
    double prevEnergy = 0.;
    for(size_t n = 0; n < total; ++n)
    {
        for(size_t a = 0; a < N; ++a) z[a] = ring[a][pos[a]];
        matVec(M, N, z, az);
        for(size_t a = 0; a < N; ++a)
            s[a] = input[n * N + a] + g * az[a];
        for(size_t a = 0; a < N; ++a)
        {
            ring[a][pos[a]] = s[a];
            pos[a] = (pos[a] + 1) % ring[a].size();
        }
        if(n >= drive)
        {
            const double e = ringEnergy();
            TASK_CHECK(e <= prevEnergy + 1e-14);
            prevEnergy = e;
        }
        else
        {
            prevEnergy = ringEnergy();
        }
    }
    return 0;
}

// ============================================================================
// STATE
// ============================================================================
static int st_construction_and_invalid_submit()
{
    // invalid construction arguments throw
    bool threw = false;
    try { hoa::Reflection3d bad(0, delay1, 0.5); }
    catch(const std::exception&) { threw = true; }
    TASK_CHECK(threw);

    threw = false;
    try { hoa::Reflection3d bad(6, delay7, 0.5); }
    catch(const std::exception&) { threw = true; }
    TASK_CHECK(threw);

    threw = false;
    try { hoa::Reflection3d bad(2, delay3_zero, 0.5); }
    catch(const std::exception&) { threw = true; }
    TASK_CHECK(threw);

    threw = false;
    try { hoa::Reflection3d bad(2, delay3, 1.0); }
    catch(const std::exception&) { threw = true; }
    TASK_CHECK(threw);

    threw = false;
    try { hoa::Reflection3d bad(2, delay3, -0.1); }
    catch(const std::exception&) { threw = true; }
    TASK_CHECK(threw);

    threw = false;
    try { hoa::Reflection3d bad(2, nullptr, 0.5); }
    catch(const std::exception&) { threw = true; }
    TASK_CHECK(threw);

    // invalid submissions return false and never alter the playing operator
    const size_t L = 2, N = (L + 1) * (L + 1);
    const size_t delays[3] = {1, 2, 3};
    hoa::Reflection3d p(L, delays, 0.5);
    const double qI[4] = {1, 0, 0, 0}, v[3] = {1, 0, 0};
    const double good[3] = {0.5, 0.1, 0.1};
    TASK_CHECK(p.submit(makeParams(qI, v, good), 0));
    std::vector<double> before(p.getCurrentOperator(),
                               p.getCurrentOperator() + N * N);

    const double zeroq[4] = {0, 0, 0, 0};
    const double zerov[3] = {0, 0, 0};
    TASK_CHECK(!p.submit(makeParams(zeroq, v, good), 0));
    TASK_CHECK(!p.submit(makeParams(qI, zerov, good), 0));
    // mask that is valid at t in {-1,0,1} but exceeds 1 at an interior point
    const double interiorHigh[3] = {0.97, 0.222, -0.3};
    TASK_CHECK(!p.submit(makeParams(qI, v, interiorHigh), 0));
    // mask dipping below zero at an interior point only
    const double interiorLow[3] = {0.02, -0.222, 0.3};
    TASK_CHECK(!p.submit(makeParams(qI, v, interiorLow), 0));
    // mask out of range at the poles
    const double poleHigh[3] = {0.9, 0., 0.3};
    TASK_CHECK(!p.submit(makeParams(qI, v, poleHigh), 0));

    const std::vector<double> after(p.getCurrentOperator(),
                                    p.getCurrentOperator() + N * N);
    TASK_CHECK(maxAbsDiff(before, after) == 0.);
    return 0;
}

static int st_normalization_and_ownership()
{
    const size_t L = 2, N = (L + 1) * (L + 1);
    const size_t delays[3] = {1, 2, 3};
    // finite non-unit quaternion and direction
    double qraw[4] = {2.4, 0., 0., 0.};
    double vraw[3] = {0., 0., 5.};
    const double b[3] = {0.6, 0.2, 0.1};
    hoa::Reflection3d p(L, delays, 0.5);
    TASK_CHECK(p.submit(makeParams(qraw, vraw, b), 0));
    const std::vector<double> got(p.getCurrentOperator(),
                                  p.getCurrentOperator() + N * N);

    const double qunit[4] = {1., 0., 0., 0.};
    const double vunit[3] = {0., 0., 1.};
    const std::vector<double> ref = independentOperator(L, qunit, vunit, b, 26, 30);
    TASK_CHECK(maxAbsDiff(got, ref) < 2e-8);

    // mutating the caller's parameters after submit must not reach the processor
    hoa::ReflectionParameters params = makeParams(qunit, vunit, b);
    TASK_CHECK(p.submit(params, 0));
    const std::vector<double> snapshot(p.getCurrentOperator(),
                                       p.getCurrentOperator() + N * N);
    params.mask[0] = 0.01;
    params.rotation[1] = 9.;
    const std::vector<double> unchanged(p.getCurrentOperator(),
                                        p.getCurrentOperator() + N * N);
    TASK_CHECK(maxAbsDiff(snapshot, unchanged) == 0.);
    (void)N;
    return 0;
}

static int st_zero_frames_and_reset()
{
    const size_t L = 1, N = (L + 1) * (L + 1), frames = 8;
    const size_t delays[2] = {2, 3};
    hoa::Reflection3d p(L, delays, 0.4);
    const double qI[4] = {1, 0, 0, 0}, v[3] = {1, 0, 0};
    const double b[3] = {0.5, 0., 0.};
    TASK_CHECK(p.submit(makeParams(qI, v, b), 0));

    std::vector<double> input(frames * N, 0.), a(frames * N, 0.), c(frames * N, 0.);
    input[0] = 1.;

    // zero-frame call with null pointers must not advance anything
    p.process(nullptr, nullptr, 0);
    p.process(input.data(), a.data(), frames);

    hoa::Reflection3d ref(L, delays, 0.4);
    ref.submit(makeParams(qI, v, b), 0);
    ref.process(input.data(), c.data(), frames);
    for(size_t i = 0; i < frames * N; ++i)
        TASK_CHECK(std::fabs(a[i] - c[i]) < 1e-13);

    // reset clears history: silence in, silence out
    p.reset();
    std::vector<double> zeros(frames * N, 0.), out(frames * N, 0.);
    p.process(zeros.data(), out.data(), frames);
    for(double x : out) TASK_CHECK(x == 0.);

    // reset keeps the final target operator
    const std::vector<double> kept(p.getCurrentOperator(),
                                   p.getCurrentOperator() + N * N);
    for(size_t i = 0; i < N * N; ++i)
        TASK_CHECK(std::fabs(kept[i] - (i % (N + 1) == 0 ? 0.5 : 0.)) < 1e-12);
    return 0;
}

static int st_illegal_submit_keeps_playing()
{
    const size_t L = 1, N = (L + 1) * (L + 1), frames = 10;
    const size_t delays[2] = {1, 2};
    hoa::Reflection3d p(L, delays, 0.5);
    const double qI[4] = {1, 0, 0, 0}, v[3] = {1, 0, 0};
    const double good[3] = {0.6, 0.2, 0.1}, bad[3] = {0.5, 0., 0.9};
    TASK_CHECK(p.submit(makeParams(qI, v, good), 0));

    std::vector<double> input(frames * N, 0.);
    input[0] = 1.;
    std::vector<double> goodWet(frames * N, 0.);
    p.process(input.data(), goodWet.data(), frames);

    // failing submit on a fresh processor, then identical processing matches
    hoa::Reflection3d q(L, delays, 0.5);
    TASK_CHECK(q.submit(makeParams(qI, v, good), 0));
    TASK_CHECK(!q.submit(makeParams(qI, v, bad), 0));
    std::vector<double> qWet(frames * N, 0.);
    q.process(input.data(), qWet.data(), frames);
    for(size_t i = 0; i < frames * N; ++i)
        TASK_CHECK(std::fabs(goodWet[i] - qWet[i]) < 1e-13);
    (void)N;
    return 0;
}

// ============================================================================
// RENDER
// ============================================================================
static int render_synthetic_two_mic_csv()
{
    const size_t L = 2, N = (L + 1) * (L + 1), frames = 48;
    const size_t delays[3] = {1, 2, 3};
    const double g = 0.5;
    double q[4] = {0.44, 0.2, -0.7, 0.52};
    const double v[3] = {0.35, 0.55, 0.76};
    const double b[3] = {0.5, 0.25, 0.15};

    hoa::Reflection3d p(L, delays, g);
    TASK_CHECK(p.submit(makeParams(q, v, b), 0));

    hoa::Encoder<hoa::Hoa3d, double> enc(L);
    std::vector<double> input(frames * N, 0.);
    // synthetic content arriving from two distinct directions
    double amp = 1.;
    enc.setCoordinates(1., 0.2, 0.3);
    enc.process(&amp, input.data() + 0 * N);
    amp = 0.6;
    enc.setCoordinates(1., -0.9, -0.4);
    enc.process(&amp, input.data() + 2 * N);
    for(size_t n = 4; n < frames; n += 7)
    {
        amp = 0.3 * std::sin(static_cast<double>(n));
        enc.setCoordinates(1., 0.1 * static_cast<double>(n), 0.3);
        enc.process(&amp, input.data() + n * N);
    }

    std::vector<double> wet(frames * N, 0.);
    p.process(input.data(), wet.data(), frames);

    // two virtual microphones in distinct directions, sampled with the
    // independent spherical harmonics, f(u) = sum_a c_a Y_a(u)
    const double micU[2][3] = {{0.1, 0.2, 0.97}, {-0.7, 0.5, -0.51}};
    double micY[2][36];
    for(int c = 0; c < 2; ++c)
    {
        double nrm = std::sqrt(micU[c][0] * micU[c][0]
                               + micU[c][1] * micU[c][1]
                               + micU[c][2] * micU[c][2]);
        independentSH(L, micU[c][0] / nrm, micU[c][1] / nrm,
                      micU[c][2] / nrm, micY[c]);
    }

    std::ofstream file(".task-build/reflection_contract_render.csv");
    TASK_CHECK(bool(file));
    file << std::setprecision(17);
    double energy[2] = {0., 0.};
    for(size_t n = 0; n < frames; ++n)
    {
        double pcm[2] = {0., 0.};
        for(int c = 0; c < 2; ++c)
            for(size_t a = 0; a < N; ++a)
                pcm[c] += wet[n * N + a] * micY[c][a];
        TASK_CHECK(std::isfinite(pcm[0]) && std::isfinite(pcm[1]));
        energy[0] += pcm[0] * pcm[0];
        energy[1] += pcm[1] * pcm[1];
        file << pcm[0] << ',' << pcm[1] << '\n';
    }
    file.close();
    TASK_CHECK(energy[0] > 1e-6 && energy[1] > 1e-6);

    // re-read the file and validate its shape and contents
    std::ifstream check(".task-build/reflection_contract_render.csv");
    TASK_CHECK(bool(check));
    std::string line;
    size_t rows = 0;
    while(std::getline(check, line))
    {
        std::istringstream in(line);
        double l = 0., r = 0.;
        char comma = 0;
        TASK_CHECK(bool(in >> l >> comma >> r));
        TASK_CHECK(comma == ',');
        TASK_CHECK(std::isfinite(l) && std::isfinite(r));
        in >> std::ws;
        TASK_CHECK(in.eof());
        ++rows;
    }
    TASK_CHECK(rows == frames);
    return 0;
}

// ============================================================================
// Registration
// ============================================================================
extern const task_case task_cases[] = {
    {"projection", "analytic_coupling",            proj_analytic_coupling},
    {"projection", "constant_mask_is_rotation",    proj_constant_mask_is_rotation},
    {"projection", "w_input_cross_order",          proj_w_input_cross_order},
    {"projection", "full_matrix_independent",      proj_full_matrix_matches_independent_integration},
    {"projection", "rotation_absorption_noncommute", proj_rotation_absorption_do_not_commute},
    {"projection", "energy_contraction",           proj_energy_contraction},

    {"feedback", "pulse_unequal_degree_delays",    fb_pulse_unequal_delays},
    {"feedback", "aperiodic_multichannel",         fb_aperiodic_multichannel},
    {"feedback", "in_loop_vs_output_only_rotation", fb_in_loop_rotation_vs_output_only},
    {"feedback", "chunking_and_in_place",          fb_chunking_and_in_place},
    {"feedback", "transition_across_blocks",       fb_transition_across_blocks},
    {"feedback", "reject_during_transition",       fb_reject_during_transition_then_continue},
    {"feedback", "tail_energy_non_increasing",     fb_tail_energy_non_increasing},

    {"state", "construction_and_invalid_submit",   st_construction_and_invalid_submit},
    {"state", "normalization_and_ownership",       st_normalization_and_ownership},
    {"state", "zero_frames_and_reset",             st_zero_frames_and_reset},
    {"state", "illegal_submit_keeps_playing",      st_illegal_submit_keeps_playing},

    {"render", "synthetic_two_mic_csv",            render_synthetic_two_mic_csv},
};

extern const size_t task_case_count = sizeof(task_cases) / sizeof(task_cases[0]);
