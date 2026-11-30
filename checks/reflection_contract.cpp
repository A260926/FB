/*
// Numerical contract checks for the directional 3D reflection processor.
//
// The checks deliberately do not reuse the production integration code:
//  - the real spherical harmonics are evaluated from their direct
//    associated-Legendre definition (then cross-checked against the library
//    Encoder convention, signs and ACN/SN3D ordering);
//  - the spherical integrals use an independent Gauss-Legendre grid whose
//    polar axis is z (the preparation grid is built around the mask axis v);
//  - the feedback network is re-derived with its own per-channel ring buffers.
*/

#include "task_support/check.h"
#include "Sources/Hoa_Reflection.hpp"
#include "Sources/Hoa_Encoder.hpp"

#include <cmath>
#include <cstdio>
#include <cstdint>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace
{
    constexpr double kPi = 3.14159265358979323846264338327950288;
    constexpr double kTol = 2e-8;

    using std::size_t;

    struct V3 { double x, y, z; };

    // ------------------------------------------------------------------ //
    // Independent real spherical harmonics (Encoder<Hoa3d, double> style) //
    // ------------------------------------------------------------------ //

    double semiNorm(size_t l, long m)
    {
        const size_t am = size_t(std::labs(m));
        double ratio = 1.;
        for(size_t k = l - am + 1; k <= l + am; ++k) { ratio /= double(k); }
        return std::sqrt((m == 0 ? 1. : 2.) * ratio);
    }

    // Associated Legendre P_l^m(x), m >= 0, unnormalized (Condon-Shortley).
    double legendre(size_t l, size_t m, double x)
    {
        double pmm = 1.;
        for(size_t k = 1; k <= m; ++k)
        {
            pmm *= -(2. * double(k) - 1.) * std::sqrt(std::max(0., 1. - x * x));
        }
        if(l == m) { return pmm; }
        double pmp1 = x * double(2 * m + 1) * pmm;
        if(l == m + 1) { return pmp1; }
        double pll = 0.;
        for(size_t ll = m + 2; ll <= l; ++ll)
        {
            pll = (double(2 * ll - 1) * x * pmp1
                   - double(ll + m - 1) * pmm) / double(ll - m);
            pmm = pmp1;
            pmp1 = pll;
        }
        return pll;
    }

    // Y_l^m at Cartesian unit point (x, y, z), ACN index a = l(l+1) + m.
    // The encoder multiplies the Condon-Shortley associated Legendre function
    // by an additional (-1)^m normalization factor, so the signs cancel: the
    // library convention is the associated Legendre function WITHOUT the CS
    // sign. Strip it here to match exactly.
    double shDirect(size_t l, long m, double x, double y, double z)
    {
        const double az = std::atan2(y, x) - kPi * 0.5;
        const double el = std::asin(std::max(-1., std::min(1., z)));
        double pv = legendre(l, size_t(std::labs(m)), std::sin(el));
        if(std::labs(m) % 2) { pv = -pv; }
        const double angular = (m == 0) ? 1.
            : (m > 0 ? std::cos(double(m) * az)
                     : std::sin(double(-m) * az));
        return semiNorm(l, m) * pv * angular;
    }

    double shDirectIndex(size_t a, double x, double y, double z)
    {
        const size_t l = size_t(std::sqrt(double(a)));
        const long m = long(a) - long(l * (l + 1));
        return shDirect(l, m, x, y, z);
    }

    void encoderSh(size_t order, double x, double y, double z,
                   std::vector<double>& values)
    {
        hoa::Encoder<hoa::Hoa3d, double> enc(order);
        const double az = std::atan2(y, x) - kPi * 0.5;
        const double el = std::asin(std::max(-1., std::min(1., z)));
        enc.setCoordinates(1., az, el);
        double one = 1.;
        values.resize((order + 1) * (order + 1));
        enc.process(&one, values.data());
    }

    // --------------------------------------------------------------- //
    // Independent Gauss-Legendre grid (polar axis z) and matrix build //
    // --------------------------------------------------------------- //

    void gaussLegendre(size_t n, std::vector<double>& nodes,
                       std::vector<double>& weights)
    {
        nodes.resize(n);
        weights.resize(n);
        for(size_t i = 0; i < n; ++i)
        {
            double x = std::cos(kPi * (double(i) + 0.75) / (double(n) + 0.5));
            double dp = 0.;
            for(int iter = 0; iter < 100; ++iter)
            {
                double p0 = 1., p1 = x;
                for(size_t k = 2; k <= n; ++k)
                {
                    const double p2 = ((2. * double(k) - 1.) * x * p1
                                       - (double(k) - 1.) * p0) / double(k);
                    p0 = p1;
                    p1 = p2;
                }
                dp = double(n) * (x * p1 - p0) / (x * x - 1.);
                const double dx = -p1 / dp;
                x += dx;
                if(std::fabs(dx) < 1e-15) { break; }
            }
            nodes[i] = x;
            weights[i] = 2. / ((1. - x * x) * dp * dp);
        }
    }

    struct Quat { double w, x, y, z; };

    V3 rotateInverse(const Quat& q, V3 u)
    {
        const double n = std::sqrt(q.w*q.w + q.x*q.x + q.y*q.y + q.z*q.z);
        const double w = q.w / n, x = q.x / n, y = q.y / n, z = q.z / n;
        const double r[9] = {
            1. - 2.*(y*y + z*z), 2.*(x*y - z*w),       2.*(x*z + y*w),
            2.*(x*y + z*w),       1. - 2.*(x*x + z*z), 2.*(y*z - x*w),
            2.*(x*z - y*w),       2.*(y*z + x*w),       1. - 2.*(x*x + y*y)};
        // R^T u
        return {r[0]*u.x + r[3]*u.y + r[6]*u.z,
                r[1]*u.x + r[4]*u.y + r[7]*u.z,
                r[2]*u.x + r[5]*u.y + r[8]*u.z};
    }

    Quat quatMul(const Quat& a, const Quat& b)
    {
        return {a.w*b.w - a.x*b.x - a.y*b.y - a.z*b.z,
                a.w*b.x + a.x*b.w + a.y*b.z - a.z*b.y,
                a.w*b.y - a.x*b.z + a.y*b.w + a.z*b.x,
                a.w*b.z + a.x*b.y - a.y*b.x + a.z*b.w};
    }

    Quat axisAngle(V3 axis, double angle)
    {
        const double n = std::sqrt(axis.x*axis.x + axis.y*axis.y + axis.z*axis.z);
        const double h = std::sin(angle * 0.5);
        return {std::cos(angle * 0.5),
                axis.x / n * h, axis.y / n * h, axis.z / n * h};
    }

    double maskEval(const double mask[3], double t)
    {
        return mask[0] + mask[1] * t + mask[2] * t * t;
    }

    // Independent projection matrix. When swapped is true, the absorption is
    // evaluated at R^-1 u to build the reversed composition Q o M instead of
    // the production M o Q.
    std::vector<double> independentMatrix(size_t order,
                                          const Quat& quat,
                                          V3 direction,
                                          const double mask[3],
                                          bool swapped,
                                          size_t gauss_count = 40,
                                          size_t theta_count = 48)
    {
        const size_t channels = (order + 1) * (order + 1);
        const double vn = std::sqrt(direction.x*direction.x
                                    + direction.y*direction.y
                                    + direction.z*direction.z);
        direction = {direction.x / vn, direction.y / vn, direction.z / vn};

        std::vector<double> nodes, weights;
        gaussLegendre(gauss_count, nodes, weights);
        std::vector<double> yu(channels), yw(channels);
        std::vector<double> matrix(channels * channels, 0.);
        const double dtheta = 2. * kPi / double(theta_count);

        for(size_t i = 0; i < gauss_count; ++i)
        {
            const double t = nodes[i];
            const double ring = std::sqrt(std::max(0., 1. - t * t));
            for(size_t k = 0; k < theta_count; ++k)
            {
                const double theta = dtheta * double(k);
                const V3 u = {ring * std::cos(theta),
                              ring * std::sin(theta), t};
                const V3 w = rotateInverse(quat, u);
                for(size_t a = 0; a < channels; ++a)
                {
                    yu[a] = shDirectIndex(a, u.x, u.y, u.z);
                    yw[a] = shDirectIndex(a, w.x, w.y, w.z);
                }
                const double tv = swapped
                    ? (direction.x * w.x + direction.y * w.y + direction.z * w.z)
                    : (direction.x * u.x + direction.y * u.y + direction.z * u.z);
                const double r = maskEval(mask, tv);
                const double weight = weights[i] * dtheta;
                for(size_t a = 0; a < channels; ++a)
                {
                    double* row = matrix.data() + a * channels;
                    for(size_t b = 0; b < channels; ++b)
                    {
                        row[b] += weight * yu[a] * r * yw[b];
                    }
                }
            }
        }
        for(size_t a = 0; a < channels; ++a)
        {
            const size_t degree = size_t(std::sqrt(double(a)));
            // Library harmonics carry the sqrt(4 pi) scaling: use the
            // normalized measure dOmega/(4 pi), under which
            // int Y_a Y_b = delta_ab/(2l+1).
            const double factor = double(2 * degree + 1) / (4. * kPi);
            double* row = matrix.data() + a * channels;
            for(size_t b = 0; b < channels; ++b) { row[b] *= factor; }
        }
        return matrix;
    }

    // Extracts the full production operator by feeding one-frame basis
    // impulses. With one common delay d for every degree, the wet frame at
    // time 2d is g A e_b (the frame at time d is the delayed input itself):
    // s_0 = e_b, s_d = g A e_b, z_{2d} = s_d.
    std::vector<double> extractOperator(size_t order, double g,
                                        const hoa::ReflectionParameters& p)
    {
        const size_t channels = (order + 1) * (order + 1);
        const size_t delay = 2;
        std::vector<size_t> delays(order + 1, delay);
        std::vector<double> matrix(channels * channels, 0.);
        for(size_t b = 0; b < channels; ++b)
        {
            hoa::Reflection3d proc(order, delays.data(), g);
            if(!proc.submit(p, 0)) { throw std::runtime_error("submit failed"); }
            std::vector<double> in(5 * channels, 0.);
            std::vector<double> wet(5 * channels, 0.);
            in[b] = 1.;
            proc.process(in.data(), wet.data(), 5);
            for(size_t a = 0; a < channels; ++a)
            {
                matrix[a * channels + b] = wet[2 * delay * channels + a] / g;
            }
        }
        return matrix;
    }

    double maxAbsDiff(const std::vector<double>& a,
                      const std::vector<double>& b)
    {
        double worst = 0.;
        for(size_t i = 0; i < a.size(); ++i)
        {
            worst = std::max(worst, std::fabs(a[i] - b[i]));
        }
        return worst;
    }

    size_t degreeOf(size_t a) { return size_t(std::sqrt(double(a))); }

    // Weighted energy E = sum c_a^2 / (2 l_a + 1).
    double weightedEnergy(const std::vector<double>& c)
    {
        double e = 0.;
        for(size_t a = 0; a < c.size(); ++a)
        {
            e += c[a] * c[a] / double(2 * degreeOf(a) + 1);
        }
        return e;
    }

    // Independent sample-by-sample feedback simulation. matrices[n] is the
    // operator applied at frame n (the caller owns the cross-fade).
    void simulate(size_t order,
                  const std::vector<size_t>& delays,
                  double g,
                  const std::vector<const std::vector<double>*>& matrices,
                  const std::vector<double>& input,
                  std::vector<double>& wet)
    {
        const size_t channels = (order + 1) * (order + 1);
        const size_t frames = input.size() / channels;
        std::vector<size_t> offset(channels), pos(channels, 0);
        size_t historySize = 0;
        for(size_t a = 0; a < channels; ++a)
        {
            offset[a] = historySize;
            historySize += delays[degreeOf(a)];
        }
        std::vector<double> history(historySize, 0.);
        wet.assign(input.size(), 0.);
        std::vector<double> z(channels), az(channels);

        for(size_t n = 0; n < frames; ++n)
        {
            const double* x = input.data() + n * channels;
            double* out = wet.data() + n * channels;
            const double* a = matrices[n]->data();
            for(size_t c = 0; c < channels; ++c)
            {
                z[c] = history[offset[c] + pos[c]];
                out[c] = z[c];
            }
            for(size_t row = 0; row < channels; ++row)
            {
                double acc = 0.;
                for(size_t col = 0; col < channels; ++col)
                {
                    acc += a[row * channels + col] * z[col];
                }
                az[row] = acc;
            }
            for(size_t c = 0; c < channels; ++c)
            {
                history[offset[c] + pos[c]] = x[c] + g * az[c];
                pos[c] = (pos[c] + 1) % delays[degreeOf(c)];
            }
        }
    }

    // Same simulation, but it also reports the weighted energy stored in the
    // delay lines after every frame.
    void simulateWithEnergy(size_t order,
                            const std::vector<size_t>& delays,
                            double g,
                            const std::vector<const std::vector<double>*>& matrices,
                            const std::vector<double>& input,
                            std::vector<double>& wet,
                            std::vector<double>& energyAfter)
    {
        const size_t channels = (order + 1) * (order + 1);
        const size_t frames = input.size() / channels;
        std::vector<size_t> offset(channels), pos(channels, 0);
        size_t historySize = 0;
        for(size_t a = 0; a < channels; ++a)
        {
            offset[a] = historySize;
            historySize += delays[degreeOf(a)];
        }
        std::vector<double> history(historySize, 0.);
        wet.assign(input.size(), 0.);
        energyAfter.assign(frames, 0.);
        std::vector<double> z(channels), az(channels);

        for(size_t n = 0; n < frames; ++n)
        {
            const double* x = input.data() + n * channels;
            double* out = wet.data() + n * channels;
            const double* a = matrices[n]->data();
            for(size_t c = 0; c < channels; ++c)
            {
                z[c] = history[offset[c] + pos[c]];
                out[c] = z[c];
            }
            for(size_t row = 0; row < channels; ++row)
            {
                double acc = 0.;
                for(size_t col = 0; col < channels; ++col)
                {
                    acc += a[row * channels + col] * z[col];
                }
                az[row] = acc;
            }
            for(size_t c = 0; c < channels; ++c)
            {
                history[offset[c] + pos[c]] = x[c] + g * az[c];
                pos[c] = (pos[c] + 1) % delays[degreeOf(c)];
            }
            double e = 0.;
            for(size_t c = 0; c < channels; ++c)
            {
                for(size_t s = 0; s < delays[degreeOf(c)]; ++s)
                {
                    const double v = history[offset[c] + s];
                    e += v * v / double(2 * degreeOf(c) + 1);
                }
            }
            energyAfter[n] = e;
        }
    }

    uint32_t lcgState = 0x12345678u;
    double randUnit()
    {
        lcgState = lcgState * 1103515245u + 12345u;
        return double(lcgState & 0x7fffffffu) / double(0x7fffffff) * 2. - 1.;
    }

    // --------------------------------------------------------------- //
    // PROJECTION group                                                //
    // --------------------------------------------------------------- //

    int caseShConvention()
    {
        for(size_t order = 1; order <= 3; ++order)
        {
            const size_t channels = (order + 1) * (order + 1);
            const double dirs[][3] = {
                {1., 0., 0.}, {0., 1., 0.}, {0., 0., 1.},
                {0.3, -0.5, 0.8124}, {-0.61, 0.22, -0.762}};
            for(const auto& d : dirs)
            {
                const double n = std::sqrt(d[0]*d[0] + d[1]*d[1] + d[2]*d[2]);
                const double x = d[0] / n, y = d[1] / n, z = d[2] / n;
                std::vector<double> enc;
                encoderSh(order, x, y, z, enc);
                for(size_t a = 0; a < channels; ++a)
                {
                    const double direct = shDirectIndex(a, x, y, z);
                    TASK_CHECK(std::fabs(direct - enc[a]) < 1e-12);
                }
            }
        }
        // Independent orthonormality: int Y_a Y_b = delta_ab / (2l+1).
        std::vector<double> nodes, weights;
        gaussLegendre(40, nodes, weights);
        const size_t order = 3, channels = (order + 1) * (order + 1);
        const size_t thetaCount = 48;
        const double dtheta = 2. * kPi / double(thetaCount);
        for(size_t a = 0; a < channels; ++a)
        {
            for(size_t b = a; b < channels; ++b)
            {
                double integral = 0.;
                for(size_t i = 0; i < nodes.size(); ++i)
                {
                    const double ring = std::sqrt(std::max(0., 1. - nodes[i]*nodes[i]));
                    for(size_t k = 0; k < thetaCount; ++k)
                    {
                        const double th = dtheta * double(k);
                        const V3 u = {ring * std::cos(th), ring * std::sin(th), nodes[i]};
                        integral += weights[i] * dtheta
                                    * shDirectIndex(a, u.x, u.y, u.z)
                                    * shDirectIndex(b, u.x, u.y, u.z);
                    }
                }
                const double expected = (a == b)
                    ? 4. * kPi / double(2 * degreeOf(a) + 1) : 0.;
                TASK_CHECK(std::fabs(integral - expected) < 1e-9);
            }
        }
        return 0;
    }

    int caseConstantMask()
    {
        const size_t order = 2, channels = (order + 1) * (order + 1);
        const std::vector<size_t> delays(order + 1, 2);

        // r = 1, identity rotation: operator must be the identity.
        hoa::ReflectionParameters identity = {
            {1., 0., 0., 0.}, {0., 0., 1.}, {1., 0., 0.}};
        std::vector<double> aOne = extractOperator(order, 0.5, identity);
        for(size_t i = 0; i < channels; ++i)
        {
            for(size_t j = 0; j < channels; ++j)
            {
                TASK_CHECK(std::fabs(aOne[i * channels + j] - (i == j ? 1. : 0.)) < 1e-11);
            }
        }
        // Non-unit finite quaternion/direction normalize to the same thing.
        hoa::ReflectionParameters scaled = {
            {3., 0., 0., 0.}, {0., 0., -7.}, {1., 0., 0.}};
        std::vector<double> aScaled = extractOperator(order, 0.5, scaled);
        TASK_CHECK(maxAbsDiff(aOne, aScaled) < 1e-11);

        // Constant r = c: the operator is c times the identity, no coupling.
        hoa::ReflectionParameters constant = {
            {1., 0., 0., 0.}, {1., 0., 0.}, {0.7, 0., 0.}};
        std::vector<double> aC = extractOperator(order, 0.5, constant);
        std::vector<double> refC = independentMatrix(
            order, {1., 0., 0., 0.}, {1., 0., 0.}, constant.mask, false);
        TASK_CHECK(maxAbsDiff(aC, refC) < kTol);
        for(size_t i = 0; i < channels; ++i)
        {
            for(size_t j = 0; j < channels; ++j)
            {
                TASK_CHECK(std::fabs(aC[i * channels + j] - (i == j ? 0.7 : 0.)) < 1e-10);
            }
        }
        return 0;
    }

    int caseRotatedConstantMask()
    {
        const size_t order = 3, channels = (order + 1) * (order + 1);
        // Combined rotation around a tilted axis, constant mask r = 1.
        const Quat q = quatMul(quatMul(axisAngle({0., 0., 1.}, 0.7),
                                       axisAngle({1., 0., 0.}, 0.4)),
                               axisAngle({0., 1., 0.}, -0.3));
        hoa::ReflectionParameters params = {
            {q.w, q.x, q.y, q.z}, {0.3, 0.5, -0.6}, {1., 0., 0.}};
        std::vector<double> a = extractOperator(order, 0.6, params);
        std::vector<double> ref = independentMatrix(
            order, q, {0.3, 0.5, -0.6}, params.mask, false);
        TASK_CHECK(maxAbsDiff(a, ref) < kTol);

        // Block diagonal per degree, each block orthogonal (SN3D), and the W
        // coefficient is untouched: pure 3D rotation preserves degree energy.
        for(size_t i = 0; i < channels; ++i)
        {
            for(size_t j = 0; j < channels; ++j)
            {
                if(degreeOf(i) != degreeOf(j))
                {
                    TASK_CHECK(std::fabs(a[i * channels + j]) < 1e-9);
                }
            }
        }
        TASK_CHECK(std::fabs(a[0] - 1.) < 1e-10);
        for(size_t l = 0; l <= order; ++l)
        {
            const size_t first = l * l, count = 2 * l + 1;
            for(size_t i = 0; i < count; ++i)
            {
                for(size_t j = 0; j < count; ++j)
                {
                    double dot = 0.;
                    for(size_t k = 0; k < count; ++k)
                    {
                        dot += a[(first + k) * channels + first + i]
                               * a[(first + k) * channels + first + j];
                    }
                    TASK_CHECK(std::fabs(dot - (i == j ? 1. : 0.)) < 1e-9);
                }
            }
        }
        // Energy preservation on random degree-isolated and mixed vectors.
        for(int trial = 0; trial < 8; ++trial)
        {
            std::vector<double> v(channels, 0.), out(channels, 0.);
            for(size_t i = 0; i < channels; ++i) { v[i] = randUnit(); }
            for(size_t i = 0; i < channels; ++i)
            {
                double acc = 0.;
                for(size_t j = 0; j < channels; ++j)
                {
                    acc += a[i * channels + j] * v[j];
                }
                out[i] = acc;
            }
            TASK_CHECK(std::fabs(weightedEnergy(out) - weightedEnergy(v)) < 1e-9);
        }
        return 0;
    }

    int caseWCrossDegree()
    {
        const size_t order = 2, channels = (order + 1) * (order + 1);
        const V3 v = {0.3, 0.5, -0.8124};
        const double mask[3] = {0.55, 0.2, 0.15};
        hoa::ReflectionParameters params = {
            {1., 0., 0., 0.}, {v.x, v.y, v.z}, {mask[0], mask[1], mask[2]}};
        std::vector<double> a = extractOperator(order, 0.5, params);
        std::vector<double> ref = independentMatrix(
            order, {1., 0., 0., 0.}, v, mask, false);
        TASK_CHECK(maxAbsDiff(a, ref) < kTol);

        // W input (only Y_00) must produce genuine degree 1 and degree 2
        // components, matching the direct integrals (2l+1) int Y_a r.
        std::vector<double> nodes, weights;
        gaussLegendre(40, nodes, weights);
        const size_t thetaCount = 48;
        const double dtheta = 2. * kPi / double(thetaCount);
        const double vn = std::sqrt(v.x*v.x + v.y*v.y + v.z*v.z);
        const V3 vu = {v.x / vn, v.y / vn, v.z / vn};
        double l1norm = 0., l2norm = 0.;
        for(size_t target = 0; target < channels; ++target)
        {
            const size_t l = degreeOf(target);
            double integral = 0.;
            for(size_t i = 0; i < nodes.size(); ++i)
            {
                const double ring = std::sqrt(std::max(0., 1. - nodes[i]*nodes[i]));
                for(size_t k = 0; k < thetaCount; ++k)
                {
                    const double th = dtheta * double(k);
                    const V3 u = {ring * std::cos(th), ring * std::sin(th), nodes[i]};
                    const double t = vu.x*u.x + vu.y*u.y + vu.z*u.z;
                    integral += weights[i] * dtheta
                                * shDirectIndex(target, u.x, u.y, u.z)
                                * maskEval(mask, t);
                }
            }
            const double expected = double(2 * l + 1) / (4. * kPi) * integral;
            TASK_CHECK(std::fabs(a[target * channels] - expected) < kTol);
            if(l == 1) { l1norm += expected * expected; }
            if(l == 2) { l2norm += expected * expected; }
        }
        TASK_CHECK(l1norm > 1e-6 && l2norm > 1e-6);
        return 0;
    }

    int caseNonCommutation()
    {
        const size_t order = 2, channels = (order + 1) * (order + 1);
        const Quat q = quatMul(axisAngle({0., 0., 1.}, 0.9),
                               axisAngle({0.4, 0.8, 0.3}, 0.55));
        const V3 v = {-0.4, 0.7, 0.59};
        const double mask[3] = {0.6, 0.25, 0.1};

        // Production order: r(u) f(R^-1 u), i.e. M o Q.
        hoa::ReflectionParameters params = {
            {q.w, q.x, q.y, q.z}, {v.x, v.y, v.z}, {mask[0], mask[1], mask[2]}};
        std::vector<double> production = extractOperator(order, 0.5, params);
        std::vector<double> moq = independentMatrix(order, q, v, mask, false);
        TASK_CHECK(maxAbsDiff(production, moq) < kTol);

        // Reversed order: r(R^-1 u) f(R^-1 u), i.e. Q o M, independently built.
        std::vector<double> qom = independentMatrix(order, q, v, mask, true);
        double gap = maxAbsDiff(moq, qom);
        TASK_CHECK(gap > 1e-3);

        // The reversed composition is not a per-degree scalar weighting either.
        double offDiagonal = 0.;
        for(size_t i = 0; i < channels; ++i)
        {
            for(size_t j = 0; j < channels; ++j)
            {
                if(degreeOf(i) == degreeOf(j) && i != j)
                {
                    offDiagonal = std::max(offDiagonal, std::fabs(qom[i * channels + j]));
                }
            }
        }
        TASK_CHECK(offDiagonal > 1e-4);
        return 0;
    }

    int caseFullMatrix()
    {
        const size_t order = 3, channels = (order + 1) * (order + 1);
        const Quat q = quatMul(quatMul(axisAngle({0.2, -0.7, 0.5}, 1.1),
                                       axisAngle({0., 0., 1.}, -0.6)),
                               axisAngle({1., 0., 0.}, 0.33));
        const V3 v = {0.31, -0.62, 0.72};
        const double mask[3] = {0.5, 0.3, 0.2};
        hoa::ReflectionParameters params = {
            {q.w, q.x, q.y, q.z}, {v.x, v.y, v.z}, {mask[0], mask[1], mask[2]}};
        std::vector<double> production = extractOperator(order, 0.5, params);
        std::vector<double> ref = independentMatrix(
            order, q, v, mask, false, 48, 64);
        TASK_CHECK(maxAbsDiff(production, ref) < kTol);

        // Real cross-degree coupling must be present, and it must not collapse
        // to one scalar gain per degree.
        size_t crossDegree = 0;
        double crossMax = 0.;
        for(size_t i = 0; i < channels; ++i)
        {
            for(size_t j = 0; j < channels; ++j)
            {
                if(degreeOf(i) != degreeOf(j)
                   && std::fabs(production[i * channels + j]) > 1e-6)
                {
                    ++crossDegree;
                    crossMax = std::max(crossMax,
                                        std::fabs(production[i * channels + j]));
                }
            }
        }
        TASK_CHECK(crossDegree >= 4 && crossMax > 1e-4);
        size_t blockOffDiagonal = 0;
        for(size_t i = 0; i < channels; ++i)
        {
            for(size_t j = 0; j < channels; ++j)
            {
                if(degreeOf(i) == degreeOf(j) && i != j
                   && std::fabs(production[i * channels + j]) > 1e-6)
                {
                    ++blockOffDiagonal;
                }
            }
        }
        TASK_CHECK(blockOffDiagonal >= 2);

        // Dense whole-sphere scan of the accepted mask range.
        for(size_t i = 0; i < 40; ++i)
        {
            const double t = -1. + 2. * double(i) / 39.;
            const double r = maskEval(mask, t);
            TASK_CHECK(r >= -1e-12 && r <= 1. + 1e-12);
        }
        return 0;
    }

    int caseContraction()
    {
        const size_t order = 2, channels = (order + 1) * (order + 1);
        const V3 v = {0.15, 0.8, -0.58};
        const double mask[3] = {0.5, 0.25, 0.25};
        hoa::ReflectionParameters params = {
            {0.8, 0.2, 0.3, -0.47}, {v.x, v.y, v.z},
            {mask[0], mask[1], mask[2]}};
        std::vector<double> a = extractOperator(order, 0.5, params);
        for(int trial = 0; trial < 12; ++trial)
        {
            std::vector<double> x(channels), y(channels, 0.);
            for(size_t i = 0; i < channels; ++i) { x[i] = randUnit(); }
            const double before = weightedEnergy(x);
            for(size_t i = 0; i < channels; ++i)
            {
                double acc = 0.;
                for(size_t j = 0; j < channels; ++j)
                {
                    acc += a[i * channels + j] * x[j];
                }
                y[i] = acc;
            }
            TASK_CHECK(weightedEnergy(y) <= before + 1e-12);
        }
        return 0;
    }

    // --------------------------------------------------------------- //
    // FEEDBACK group                                                  //
    // --------------------------------------------------------------- //

    std::vector<double> makeInput(size_t channels, size_t frames, uint32_t seed)
    {
        uint32_t state = seed;
        std::vector<double> input(channels * frames, 0.);
        for(size_t n = 0; n < frames; ++n)
        {
            for(size_t c = 0; c < channels; ++c)
            {
                state = state * 1103515245u + 12345u;
                input[n * channels + c] =
                    double(state & 0x7fffffffu) / double(0x7fffffff) - 0.5;
            }
        }
        return input;
    }

    int caseImpulseReference()
    {
        const size_t order = 1, channels = (order + 1) * (order + 1);
        const std::vector<size_t> delays = {2, 3};
        const double g = 0.6;
        const V3 v = {0.3, 0.5, -0.8124};
        const double mask[3] = {0.55, 0.2, 0.15};
        const Quat q = quatMul(axisAngle({0., 0., 1.}, 0.7),
                               axisAngle({1., 0., 0.}, 0.4));
        hoa::ReflectionParameters params = {
            {q.w, q.x, q.y, q.z}, {v.x, v.y, v.z},
            {mask[0], mask[1], mask[2]}};
        std::vector<double> matrix = independentMatrix(order, q, v, mask, false);

        for(size_t impulse = 0; impulse < channels; ++impulse)
        {
            std::vector<double> input(channels * 20, 0.);
            input[impulse] = 1.;
            std::vector<const std::vector<double>*> matrices(20, &matrix);
            std::vector<double> reference;
            simulate(order, delays, g, matrices, input, reference);

            hoa::Reflection3d proc(order, delays.data(), g);
            TASK_CHECK(proc.submit(params, 0));
            std::vector<double> wet(input.size(), 0.);
            proc.process(input.data(), wet.data(), 20);
            TASK_CHECK(maxAbsDiff(wet, reference) < 1e-11);

            // Before the shortest delay the history is zero.
            for(size_t n = 0; n < delays[0]; ++n)
            {
                for(size_t c = 0; c < channels; ++c)
                {
                    TASK_CHECK(wet[n * channels + c] == 0.);
                }
            }
        }
        return 0;
    }

    int caseAperiodicReference()
    {
        const size_t order = 2, channels = (order + 1) * (order + 1);
        const std::vector<size_t> delays = {2, 3, 4};
        const double g = 0.45;
        const Quat q = quatMul(axisAngle({0.4, 0.1, -0.9}, 0.8),
                               axisAngle({0., 1., 0.}, 0.25));
        const V3 v = {-0.6, 0.3, 0.742};
        const double mask[3] = {0.65, -0.15, 0.2};
        hoa::ReflectionParameters params = {
            {q.w, q.x, q.y, q.z}, {v.x, v.y, v.z},
            {mask[0], mask[1], mask[2]}};
        std::vector<double> matrix = independentMatrix(order, q, v, mask, false);

        const size_t frames = 37;
        std::vector<double> input = makeInput(channels, frames, 0xabcdefu);
        std::vector<const std::vector<double>*> matrices(frames, &matrix);
        std::vector<double> reference;
        simulate(order, delays, g, matrices, input, reference);

        hoa::Reflection3d proc(order, delays.data(), g);
        TASK_CHECK(proc.submit(params, 0));
        std::vector<double> wet(input.size(), 0.);
        proc.process(input.data(), wet.data(), frames);
        TASK_CHECK(maxAbsDiff(wet, reference) < 1e-10);
        return 0;
    }

    int caseInLoopRotation()
    {
        const size_t order = 1, channels = (order + 1) * (order + 1);
        const std::vector<size_t> delays = {2, 3};
        const double g = 0.7;
        const Quat q = quatMul(axisAngle({0., 0., 1.}, 1.1),
                               axisAngle({0.3, 0.5, 0.8}, 0.6));
        hoa::ReflectionParameters params = {
            {q.w, q.x, q.y, q.z}, {1., 0., 0.}, {1., 0., 0.}};
        std::vector<double> rotation = independentMatrix(
            order, q, {1., 0., 0.}, params.mask, false);
        std::vector<double> identity(channels * channels, 0.);
        for(size_t i = 0; i < channels; ++i) { identity[i * channels + i] = 1.; }

        const size_t frames = 25;
        std::vector<double> input = makeInput(channels, frames, 0x77u);

        std::vector<const std::vector<double>*> loopMats(frames, &rotation);
        std::vector<double> loopWet;
        simulate(order, delays, g, loopMats, input, loopWet);

        std::vector<const std::vector<double>*> idMats(frames, &identity);
        std::vector<double> plainWet;
        simulate(order, delays, g, idMats, input, plainWet);
        std::vector<double> outputOnly(plainWet.size(), 0.);
        for(size_t n = 0; n < frames; ++n)
        {
            for(size_t i = 0; i < channels; ++i)
            {
                double acc = 0.;
                for(size_t j = 0; j < channels; ++j)
                {
                    acc += rotation[i * channels + j]
                           * plainWet[n * channels + j];
                }
                outputOnly[n * channels + i] = acc;
            }
        }

        hoa::Reflection3d proc(order, delays.data(), g);
        TASK_CHECK(proc.submit(params, 0));
        std::vector<double> wet(input.size(), 0.);
        proc.process(input.data(), wet.data(), frames);

        TASK_CHECK(maxAbsDiff(wet, loopWet) < 1e-11);
        TASK_CHECK(maxAbsDiff(wet, outputOnly) > 1e-6);
        return 0;
    }

    int caseChunking()
    {
        const size_t order = 2, channels = (order + 1) * (order + 1);
        const std::vector<size_t> delays = {1, 2, 3};
        const double g = 0.55;
        hoa::ReflectionParameters params = {
            {0.7, 0.4, -0.2, 0.55}, {0.2, -0.6, 0.77},
            {0.5, 0.3, 0.15}};
        const size_t frames = 40;
        std::vector<double> input = makeInput(channels, frames, 0x9911u);

        hoa::Reflection3d whole(order, delays.data(), g);
        TASK_CHECK(whole.submit(params, 0));
        std::vector<double> full(input.size(), 0.);
        whole.process(input.data(), full.data(), frames);

        const size_t chunks[][4] = {
            {1, 1, 1, 37}, {7, 7, 7, 19}, {31, 9, 0, 0}, {13, 13, 13, 1}};
        for(const auto& pattern : chunks)
        {
            hoa::Reflection3d proc(order, delays.data(), g);
            TASK_CHECK(proc.submit(params, 0));
            std::vector<double> wet(input.size(), 0.);
            size_t done = 0;
            for(size_t part : pattern)
            {
                if(part == 0) { continue; }
                proc.process(input.data() + done * channels,
                             wet.data() + done * channels, part);
                done += part;
            }
            TASK_CHECK(done == frames);
            TASK_CHECK(maxAbsDiff(wet, full) == 0.);
        }
        return 0;
    }

    int caseInPlace()
    {
        const size_t order = 2, channels = (order + 1) * (order + 1);
        const std::vector<size_t> delays = {2, 2, 3};
        const double g = 0.5;
        hoa::ReflectionParameters params = {
            {1., 0.2, 0.4, 0.}, {-0.5, 0.5, 0.707}, {0.7, -0.1, 0.2}};
        const size_t frames = 30;
        std::vector<double> input = makeInput(channels, frames, 0x5151u);

        hoa::Reflection3d ref(order, delays.data(), g);
        TASK_CHECK(ref.submit(params, 0));
        std::vector<double> separate(input.size(), 0.);
        ref.process(input.data(), separate.data(), frames);

        hoa::Reflection3d proc(order, delays.data(), g);
        TASK_CHECK(proc.submit(params, 0));
        std::vector<double> aliased = input;
        proc.process(aliased.data(), aliased.data(), frames);
        TASK_CHECK(maxAbsDiff(aliased, separate) < 1e-13);
        return 0;
    }

    int caseZeroGain()
    {
        const size_t order = 1, channels = (order + 1) * (order + 1);
        const std::vector<size_t> delays = {2, 3};
        hoa::ReflectionParameters params = {
            {0.6, 0.3, 0.7, 0.}, {0., 1., 0.}, {0.3, 0.4, 0.2}};
        const size_t frames = 12;
        std::vector<double> input = makeInput(channels, frames, 0x1u);
        hoa::Reflection3d proc(order, delays.data(), 0.);
        TASK_CHECK(proc.submit(params, 0));
        std::vector<double> wet(input.size(), 0.);
        proc.process(input.data(), wet.data(), frames);
        for(size_t n = 0; n < frames; ++n)
        {
            for(size_t c = 0; c < channels; ++c)
            {
                const size_t d = delays[degreeOf(c)];
                const double expected = (n >= d) ? input[(n - d) * channels + c] : 0.;
                TASK_CHECK(std::fabs(wet[n * channels + c] - expected) < 1e-14);
            }
        }
        return 0;
    }

    int caseTailEnergy()
    {
        const size_t order = 2, channels = (order + 1) * (order + 1);
        const std::vector<size_t> delays = {2, 3, 4};
        const double g = 0.8;
        const Quat q = quatMul(axisAngle({0.1, 0.9, 0.4}, 0.95),
                               axisAngle({0., 0., 1.}, 0.4));
        const V3 v = {0.55, -0.45, 0.703};
        const double mask[3] = {0.6, 0.2, 0.2};
        hoa::ReflectionParameters params = {
            {q.w, q.x, q.y, q.z}, {v.x, v.y, v.z},
            {mask[0], mask[1], mask[2]}};
        std::vector<double> matrix = independentMatrix(order, q, v, mask, false);

        const size_t driven = 15, tail = 40, frames = driven + tail;
        std::vector<double> input(channels * frames, 0.);
        std::vector<double> seedInput = makeInput(channels, driven, 0xfeedu);
        for(size_t i = 0; i < seedInput.size(); ++i) { input[i] = seedInput[i]; }

        std::vector<const std::vector<double>*> matrices(frames, &matrix);
        std::vector<double> reference, energyAfter;
        simulateWithEnergy(order, delays, g, matrices, input,
                           reference, energyAfter);

        hoa::Reflection3d proc(order, delays.data(), g);
        TASK_CHECK(proc.submit(params, 0));
        std::vector<double> wet(input.size(), 0.);
        proc.process(input.data(), wet.data(), frames);
        TASK_CHECK(maxAbsDiff(wet, reference) < 1e-10);

        // During the zero-input tail, the weighted delay-line energy never
        // increases. Individual wet sample amplitudes are not required to be
        // monotonic, only the total weighted history energy.
        for(size_t n = driven; n + 1 < frames; ++n)
        {
            TASK_CHECK(energyAfter[n + 1] <= energyAfter[n] + 1e-14);
        }
        TASK_CHECK(energyAfter.back() < energyAfter[driven - 1]);
        return 0;
    }

    int caseTailEnergyAcrossTransition()
    {
        // Changing the reflection direction must not break the contraction:
        // a zero-input tail crossing a full cross-fade keeps the total
        // weighted delay-line history energy non-increasing at every step.
        const size_t order = 2, channels = (order + 1) * (order + 1);
        const std::vector<size_t> delays = {2, 3, 4};
        const double g = 0.85;
        const Quat q0 = {1., 0., 0., 0.};
        const V3 v0 = {1., 0., 0.};
        const double mask0[3] = {0.7, 0., 0.};
        const Quat q1 = quatMul(axisAngle({0.2, 0.9, 0.4}, 0.9),
                                axisAngle({0., 0., 1.}, 0.5));
        const V3 v1 = {-0.5, 0.4, 0.768};
        const double mask1[3] = {0.5, 0.3, 0.2};

        std::vector<double> m0 = independentMatrix(order, q0, v0, mask0, false);
        std::vector<double> m1 = independentMatrix(order, q1, v1, mask1, false);

        const size_t driven = 12, F = 6, frames = 60;
        std::vector<double> input(channels * frames, 0.);
        std::vector<double> seed = makeInput(channels, driven, 0x5151a5u);
        for(size_t i = 0; i < seed.size(); ++i) { input[i] = seed[i]; }

        std::vector<std::vector<double>> frameMatrices(frames);
        std::vector<const std::vector<double>*> matrices(frames);
        for(size_t n = 0; n < frames; ++n)
        {
            frameMatrices[n] = m0;
            // The submission happens after `driven` frames, so the cross-fade
            // only covers global frames driven .. driven+F-1.
            if(n >= driven && n < driven + F)
            {
                const double alpha = double(n - driven + 1) / double(F);
                for(size_t i = 0; i < m0.size(); ++i)
                {
                    frameMatrices[n][i] = (1. - alpha) * m0[i] + alpha * m1[i];
                }
            }
            else if(n >= driven + F)
            {
                frameMatrices[n] = m1;
            }
            matrices[n] = &frameMatrices[n];
        }
        std::vector<double> reference, energyAfter;
        simulateWithEnergy(order, delays, g, matrices, input,
                           reference, energyAfter);

        hoa::ReflectionParameters p0 = {
            {q0.w, q0.x, q0.y, q0.z}, {v0.x, v0.y, v0.z},
            {mask0[0], mask0[1], mask0[2]}};
        hoa::ReflectionParameters p1 = {
            {q1.w, q1.x, q1.y, q1.z}, {v1.x, v1.y, v1.z},
            {mask1[0], mask1[1], mask1[2]}};
        hoa::Reflection3d proc(order, delays.data(), g);
        TASK_CHECK(proc.submit(p0, 0));
        std::vector<double> wet(input.size(), 0.);
        proc.process(input.data(), wet.data(), driven);
        TASK_CHECK(proc.submit(p1, F));   // direction change during the tail
        proc.process(input.data() + driven * channels,
                     wet.data() + driven * channels, frames - driven);
        TASK_CHECK(maxAbsDiff(wet, reference) < 1e-10);

        for(size_t n = driven; n + 1 < frames; ++n)
        {
            TASK_CHECK(energyAfter[n + 1] <= energyAfter[n] + 1e-14);
        }
        TASK_CHECK(energyAfter.back() < energyAfter[driven - 1]);
        return 0;
    }

    // --------------------------------------------------------------- //
    // STATE group                                                     //
    // --------------------------------------------------------------- //

    int caseConstructorValidation()
    {
        const size_t delaysOk[3] = {1, 2, 3};
        bool threw = false;
        try { hoa::Reflection3d p(0, delaysOk, 0.5); }
        catch(const std::exception&) { threw = true; }
        TASK_CHECK(threw);

        threw = false;
        try { hoa::Reflection3d p(6, delaysOk, 0.5); }
        catch(const std::exception&) { threw = true; }
        TASK_CHECK(threw);

        threw = false;
        const size_t zeroDelay[3] = {1, 0, 3};
        try { hoa::Reflection3d p(2, zeroDelay, 0.5); }
        catch(const std::exception&) { threw = true; }
        TASK_CHECK(threw);

        threw = false;
        try { hoa::Reflection3d p(2, delaysOk, 1.); }
        catch(const std::exception&) { threw = true; }
        TASK_CHECK(threw);

        threw = false;
        try { hoa::Reflection3d p(2, delaysOk, -0.1); }
        catch(const std::exception&) { threw = true; }
        TASK_CHECK(threw);

        threw = false;
        try { hoa::Reflection3d p(2, nullptr, 0.5); }
        catch(const std::exception&) { threw = true; }
        TASK_CHECK(threw);

        hoa::Reflection3d ok(2, delaysOk, 0.);
        TASK_CHECK(true);
        return 0;
    }

    int caseInvalidSubmissions()
    {
        const size_t order = 2, channels = (order + 1) * (order + 1);
        const std::vector<size_t> delays = {2, 3, 4};
        hoa::ReflectionParameters good = {
            {1., 0., 0., 0.}, {1., 0., 0.}, {0.5, 0., 0.}};

        hoa::ReflectionParameters badQuat = good;
        badQuat.rotation[0] = badQuat.rotation[1] =
            badQuat.rotation[2] = badQuat.rotation[3] = 0.;
        hoa::ReflectionParameters badDir = good;
        badDir.direction[0] = badDir.direction[1] = badDir.direction[2] = 0.;
        hoa::ReflectionParameters badMask1 = good; // negative somewhere
        badMask1.mask[0] = 0.5; badMask1.mask[1] = 0.; badMask1.mask[2] = -1.;
        hoa::ReflectionParameters badMask2 = good; // above one somewhere
        badMask2.mask[0] = 1.; badMask2.mask[1] = 0.5; badMask2.mask[2] = 0.;
        hoa::ReflectionParameters nanMask = good;
        nanMask.mask[0] = std::nan("");

        hoa::Reflection3d proc(order, delays.data(), 0.5);
        TASK_CHECK(proc.submit(good, 0));
        TASK_CHECK(!proc.submit(badQuat, 0));
        TASK_CHECK(!proc.submit(badDir, 0));
        TASK_CHECK(!proc.submit(badMask1, 0));
        TASK_CHECK(!proc.submit(badMask2, 0));
        TASK_CHECK(!proc.submit(nanMask, 0));

        // The playing state is untouched: outputs match a clean reference.
        hoa::Reflection3d ref(order, delays.data(), 0.5);
        TASK_CHECK(ref.submit(good, 0));
        const size_t frames = 20;
        std::vector<double> input = makeInput(channels, frames, 0x33u);
        std::vector<double> wet(input.size(), 0.), refWet(input.size(), 0.);
        proc.process(input.data(), wet.data(), frames);
        ref.process(input.data(), refWet.data(), frames);
        TASK_CHECK(maxAbsDiff(wet, refWet) == 0.);
        return 0;
    }

    int caseTransition()
    {
        const size_t order = 2, channels = (order + 1) * (order + 1);
        const std::vector<size_t> delays = {2, 3, 4};
        const double g = 0.5;
        const size_t F = 5;

        hoa::ReflectionParameters oldP = {
            {1., 0., 0., 0.}, {1., 0., 0.}, {0.5, 0., 0.}};
        const Quat q = quatMul(axisAngle({0., 0., 1.}, 0.8),
                               axisAngle({0.5, 0.2, 0.8}, 0.4));
        const V3 v = {0.3, 0.5, -0.8124};
        hoa::ReflectionParameters newP = {
            {q.w, q.x, q.y, q.z}, {v.x, v.y, v.z}, {0.55, 0.2, 0.15}};

        std::vector<double> oldM = independentMatrix(
            order, {1., 0., 0., 0.}, {1., 0., 0.}, oldP.mask, false);
        std::vector<double> newM = independentMatrix(order, q, v, newP.mask, false);
        const size_t frames = 14;
        std::vector<double> input = makeInput(channels, frames, 0x2024u);
        std::vector<std::vector<double>> frameMatrices(frames);
        std::vector<const std::vector<double>*> matrices(frames);
        for(size_t n = 0; n < frames; ++n)
        {
            if(n < F)
            {
                const double alpha = double(n + 1) / double(F);
                frameMatrices[n].resize(channels * channels);
                for(size_t i = 0; i < channels * channels; ++i)
                {
                    frameMatrices[n][i] = (1. - alpha) * oldM[i] + alpha * newM[i];
                }
            }
            else
            {
                frameMatrices[n] = newM;
            }
            matrices[n] = &frameMatrices[n];
        }
        std::vector<double> reference;
        simulate(order, delays, g, matrices, input, reference);

        hoa::Reflection3d proc(order, delays.data(), g);
        TASK_CHECK(proc.submit(oldP, 0));
        TASK_CHECK(proc.submit(newP, F));
        std::vector<double> wet(input.size(), 0.);
        proc.process(input.data(), wet.data(), frames);
        TASK_CHECK(maxAbsDiff(wet, reference) < 1e-11);
        return 0;
    }

    int caseTransitionRejection()
    {
        const size_t order = 1, channels = (order + 1) * (order + 1);
        const std::vector<size_t> delays = {2, 3};
        hoa::ReflectionParameters first = {
            {1., 0., 0., 0.}, {1., 0., 0.}, {0.5, 0., 0.}};
        hoa::ReflectionParameters second = {
            {0.8, 0.2, 0.3, 0.47}, {0., 1., 0.}, {0.6, 0.1, 0.1}};
        hoa::ReflectionParameters third = {
            {1., 0., 0., 0.}, {0., 0., 1.}, {0.4, 0., 0.}};

        hoa::Reflection3d proc(order, delays.data(), 0.4);
        TASK_CHECK(proc.submit(first, 0));
        TASK_CHECK(proc.submit(second, 4));
        TASK_CHECK(!proc.submit(third, 0));   // rejected while cross-fading
        TASK_CHECK(!proc.submit(third, 2));

        const size_t frames = 10;
        std::vector<double> input = makeInput(channels, frames, 0x808u);
        std::vector<double> wet(input.size(), 0.);
        proc.process(input.data(), wet.data(), 3);
        TASK_CHECK(!proc.submit(third, 0));   // still cross-fading after 3 frames
        TASK_CHECK(!proc.submit(third, 2));
        proc.process(input.data() + 3 * channels,
                     wet.data() + 3 * channels, 1);
        TASK_CHECK(proc.submit(third, 0));    // 4 frames done: transition finished

        // A parallel processor with no rejected submissions gives identical
        // audio up to the end of the transition.
        const Quat q = {0.8, 0.2, 0.3, 0.47};
        std::vector<double> oldM = independentMatrix(
            order, {1., 0., 0., 0.}, {1., 0., 0.}, first.mask, false);
        std::vector<double> newM = independentMatrix(
            order, q, {0., 1., 0.}, second.mask, false);
        std::vector<std::vector<double>> frameMatrices(4);
        std::vector<const std::vector<double>*> matrices(4);
        for(size_t n = 0; n < 4; ++n)
        {
            const double alpha = double(n + 1) / 4.;
            frameMatrices[n].resize(channels * channels);
            for(size_t i = 0; i < channels * channels; ++i)
            {
                frameMatrices[n][i] = (1. - alpha) * oldM[i] + alpha * newM[i];
            }
            matrices[n] = &frameMatrices[n];
        }
        std::vector<double> reference;
        std::vector<double> shortInput(input.begin(),
                                       input.begin() + 4 * channels);
        simulate(order, delays, 0.4, matrices, shortInput, reference);
        TASK_CHECK(maxAbsDiff(reference, std::vector<double>(
            wet.begin(), wet.begin() + 4 * channels)) < 1e-11);
        return 0;
    }

    int caseReset()
    {
        const size_t order = 2, channels = (order + 1) * (order + 1);
        const std::vector<size_t> delays = {2, 3, 4};
        hoa::ReflectionParameters first = {
            {1., 0., 0., 0.}, {1., 0., 0.}, {0.5, 0., 0.}};
        hoa::ReflectionParameters target = {
            {0.7, 0.4, -0.2, 0.55}, {0.2, -0.6, 0.77}, {0.5, 0.3, 0.15}};

        hoa::Reflection3d proc(order, delays.data(), 0.5);
        TASK_CHECK(proc.submit(first, 0));
        TASK_CHECK(proc.submit(target, 6));
        const size_t frames = 12;
        std::vector<double> input = makeInput(channels, frames, 0x4242u);
        std::vector<double> wet(input.size(), 0.);
        proc.process(input.data(), wet.data(), 2);
        proc.reset(); // clears history, keeps the target operator

        std::vector<double> zeros(channels * 8, 0.);
        std::vector<double> silent(zeros.size(), 7.);
        proc.process(zeros.data(), silent.data(), 8);
        for(double v : silent) { TASK_CHECK(v == 0.); }

        // Compare against a fresh processor submitted directly with the target
        // and reset: identical zero-history impulse response.
        hoa::Reflection3d fresh(order, delays.data(), 0.5);
        TASK_CHECK(fresh.submit(target, 0));
        fresh.reset();
        std::vector<double> impulse(channels * 10, 0.);
        for(size_t c = 0; c < channels; ++c) { impulse[c] = 0.7 + 0.1 * double(c); }
        std::vector<double> outA(impulse.size(), 0.), outB(impulse.size(), 0.);
        proc.process(impulse.data(), outA.data(), 10);
        fresh.process(impulse.data(), outB.data(), 10);
        TASK_CHECK(maxAbsDiff(outA, outB) == 0.);
        return 0;
    }

    int caseZeroFrame()
    {
        const size_t order = 1, channels = (order + 1) * (order + 1);
        const size_t delays[2] = {2, 3};
        hoa::Reflection3d proc(order, delays, 0.4);
        hoa::ReflectionParameters params = {
            {1., 0., 0., 0.}, {1., 0., 0.}, {0.5, 0., 0.}};
        TASK_CHECK(proc.submit(params, 0));
        proc.process(nullptr, nullptr, 0); // must not advance or crash

        const size_t frames = 9;
        std::vector<double> input = makeInput(channels, frames, 0x909u);
        std::vector<double> wet(input.size(), 0.), refWet(input.size(), 0.);
        hoa::Reflection3d ref(order, delays, 0.4);
        TASK_CHECK(ref.submit(params, 0));
        proc.process(input.data(), wet.data(), frames);
        ref.process(input.data(), refWet.data(), frames);
        TASK_CHECK(maxAbsDiff(wet, refWet) == 0.);
        return 0;
    }

    // --------------------------------------------------------------- //
    // RENDER group                                                    //
    // --------------------------------------------------------------- //

    int caseRenderPipeline()
    {
        const size_t order = 2, channels = (order + 1) * (order + 1);
        const std::vector<size_t> delays = {2, 3, 4};
        const double g = 0.5;
        const Quat q = quatMul(quatMul(axisAngle({0., 0., 1.}, 0.55),
                                       axisAngle({1., 0., 0.}, 0.35)),
                               axisAngle({0., 1., 0.}, -0.2));
        const V3 v = {0.35, -0.55, 0.756};
        const double mask[3] = {0.55, 0.2, 0.15};
        hoa::ReflectionParameters params = {
            {q.w, q.x, q.y, q.z}, {v.x, v.y, v.z},
            {mask[0], mask[1], mask[2]}};

        const size_t frames = 48;
        std::vector<double> field(channels * frames, 0.);
        hoa::Encoder<hoa::Hoa3d, double> enc(order);
        const double sources[][3] = {
            {1.0, 0.2, 0.3}, {0.5, -0.7, -0.2},
            {0.7, 0.9, 0.4}, {0.4, 2.1, -0.5}};
        const size_t sourceFrame[4] = {0, 1, 10, 11};
        for(size_t s = 0; s < 4; ++s)
        {
            double amp = sources[s][0];
            enc.setCoordinates(1., sources[s][1], sources[s][2]);
            enc.process(&amp, field.data() + sourceFrame[s] * channels);
        }

        hoa::Reflection3d proc(order, delays.data(), g);
        TASK_CHECK(proc.submit(params, 0));
        std::vector<double> wet(field.size(), 0.);
        // Exercise the history across uneven blocks, not one big call.
        proc.process(field.data(), wet.data(), 13);
        proc.process(field.data() + 13 * channels,
                     wet.data() + 13 * channels, 13);
        proc.process(field.data() + 26 * channels,
                     wet.data() + 26 * channels, frames - 26);

        // Virtual microphones f(u) = sum c_a Y_a(u), two directions.
        const double micDirs[][2] = {{-0.4, 0.6}, {1.8, -0.35}};
        double mics[2][channels];
        for(size_t c = 0; c < 2; ++c)
        {
            double one = 1.;
            enc.setCoordinates(1., micDirs[c][0], micDirs[c][1]);
            enc.process(&one, mics[c]);
        }
        std::vector<double> pcm(frames * 2, 0.);
        double energy[2] = {0., 0.};
        for(size_t n = 0; n < frames; ++n)
        {
            for(size_t c = 0; c < 2; ++c)
            {
                double acc = 0.;
                for(size_t a = 0; a < channels; ++a)
                {
                    acc += wet[n * channels + a] * mics[c][a];
                }
                pcm[n * 2 + c] = acc;
                energy[c] += acc * acc;
            }
        }
        TASK_CHECK(energy[0] > 1e-4 && energy[1] > 1e-4);

        std::FILE* file = std::fopen(".task-build/reflection.csv", "w");
        TASK_CHECK(file != nullptr);
        for(size_t n = 0; n < frames; ++n)
        {
            std::fprintf(file, "%.17g,%.17g\n",
                         pcm[n * 2], pcm[n * 2 + 1]);
        }
        std::fclose(file);

        // Read the CSV back and cross-check against an independent
        // sample-level simulation of the whole audio chain.
        std::vector<double> matrix = independentMatrix(order, q, v, mask, false);
        std::vector<const std::vector<double>*> matrices(frames, &matrix);
        std::vector<double> referenceWet;
        simulate(order, delays, g, matrices, field, referenceWet);
        std::vector<double> referencePcm(frames * 2, 0.);
        for(size_t n = 0; n < frames; ++n)
        {
            for(size_t c = 0; c < 2; ++c)
            {
                double acc = 0.;
                for(size_t a = 0; a < channels; ++a)
                {
                    acc += referenceWet[n * channels + a] * mics[c][a];
                }
                referencePcm[n * 2 + c] = acc;
            }
        }

        std::ifstream in(".task-build/reflection.csv");
        TASK_CHECK(bool(in));
        std::string line;
        size_t rows = 0;
        while(std::getline(in, line))
        {
            std::istringstream parser(line);
            double left = 0., right = 0.;
            char comma = 0;
            TASK_CHECK(bool(parser >> left >> comma) && comma == ',');
            parser >> right;
            TASK_CHECK(std::isfinite(left) && std::isfinite(right));
            TASK_CHECK(std::fabs(left - referencePcm[rows * 2]) < kTol);
            TASK_CHECK(std::fabs(right - referencePcm[rows * 2 + 1]) < kTol);
            ++rows;
        }
        TASK_CHECK(rows == frames);
        return 0;
    }
}

const task_case task_cases[] = {
    {"projection", "sh_convention", caseShConvention},
    {"projection", "constant_mask", caseConstantMask},
    {"projection", "rotated_constant_mask", caseRotatedConstantMask},
    {"projection", "w_cross_degree", caseWCrossDegree},
    {"projection", "noncommuting_mask_rotation", caseNonCommutation},
    {"projection", "full_matrix", caseFullMatrix},
    {"projection", "contraction", caseContraction},
    {"feedback", "short_pulse_unequal_delays", caseImpulseReference},
    {"feedback", "aperiodic_multichannel", caseAperiodicReference},
    {"feedback", "in_loop_vs_output_rotation", caseInLoopRotation},
    {"feedback", "chunking_1_7_31", caseChunking},
    {"feedback", "in_place", caseInPlace},
    {"feedback", "zero_gain", caseZeroGain},
    {"feedback", "zero_input_tail_energy", caseTailEnergy},
    {"feedback", "tail_energy_across_direction_change", caseTailEnergyAcrossTransition},
    {"state", "constructor_validation", caseConstructorValidation},
    {"state", "invalid_submit_keeps_state", caseInvalidSubmissions},
    {"state", "transition_crossfade", caseTransition},
    {"state", "transition_reject_then_accept", caseTransitionRejection},
    {"state", "reset_clears_keeps_target", caseReset},
    {"state", "zero_frame_no_advance", caseZeroFrame},
    {"render", "two_direction_pcm_csv", caseRenderPipeline},
};
const size_t task_case_count =
    sizeof(task_cases) / sizeof(task_cases[0]);
