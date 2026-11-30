/*
// Copyright (c) 2012-2017 CICM - Universite Paris 8 - Labex Arts H2H.
// Authors :
// 2012: Pierre Guillot, Eliott Paris & Julien Colafrancesco.
// 2012-2015: Pierre Guillot & Eliott Paris.
// 2015: Thomas Le Meur (Light version)
// 2016-2017: Pierre Guillot.
// For information on usage and redistribution, and for a DISCLAIMER OF ALL
// WARRANTIES, see the file, "LICENSE.txt" in this distribution.
*/

#include "Hoa_Reflection.hpp"
#include "Hoa_Encoder.hpp"

#include <cmath>
#include <stdexcept>

namespace hoa
{
    namespace
    {
        constexpr double kPi = 3.14159265358979323846264338327950288;

        bool allFinite(const double* v, size_t n)
        {
            for(size_t i = 0; i < n; ++i)
            {
                if(!std::isfinite(v[i])) { return false; }
            }
            return true;
        }

        // Evaluates the unit-radius real ACN/SN3D harmonics with the exact
        // convention, signs and ordering of Encoder<Hoa3d, double>.
        class HarmonicSampler
        {
        public:

            explicit HarmonicSampler(size_t order) : m_encoder(order) {}

            void sample(double x, double y, double z, double* values)
            {
                const double az = std::atan2(y, x) - kPi * 0.5;
                double el = std::asin(std::max(-1., std::min(1., z)));
                m_encoder.setCoordinates(1., az, el);
                double one = 1.;
                m_encoder.process(&one, values);
            }

        private:
            Encoder<Hoa3d, double> m_encoder;
        };

        // Gauss-Legendre nodes and weights on [-1, 1].
        void gaussLegendre(size_t n, std::vector<double>& nodes, std::vector<double>& weights)
        {
            nodes.resize(n);
            weights.resize(n);
            for(size_t i = 0; i < n; ++i)
            {
                double x = std::cos(kPi * (double(i) + 0.75) / (double(n) + 0.5));
                double p = 0., dp = 0.;
                for(int iter = 0; iter < 100; ++iter)
                {
                    double p0 = 1., p1 = x;
                    for(size_t k = 2; k <= n; ++k)
                    {
                        double p2 = ((2. * double(k) - 1.) * x * p1
                                     - (double(k) - 1.) * p0) / double(k);
                        p0 = p1;
                        p1 = p2;
                    }
                    p = p1;
                    dp = double(n) * (x * p - p0) / (x * x - 1.);
                    const double dx = -p / dp;
                    x += dx;
                    if(std::fabs(dx) < 1e-15) { break; }
                }
                nodes[i] = x;
                weights[i] = 2. / ((1. - x * x) * dp * dp);
            }
        }

        struct Vec3 { double x, y, z; };

        Vec3 cross(const Vec3& a, const Vec3& b)
        {
            return {a.y * b.z - a.z * b.y,
                    a.z * b.x - a.x * b.z,
                    a.x * b.y - a.y * b.x};
        }

        // Active rotation matrix of the unit quaternion (w, x, y, z), Hamilton
        // convention. The inverse rotation is its transpose.
        struct Rotation3
        {
            double m[9];

            static Rotation3 fromQuaternion(double w, double x, double y, double z)
            {
                Rotation3 r;
                const double n = std::sqrt(w*w + x*x + y*y + z*z);
                w /= n; x /= n; y /= n; z /= n;
                r.m[0] = 1. - 2. * (y*y + z*z);
                r.m[1] = 2. * (x*y - z*w);
                r.m[2] = 2. * (x*z + y*w);
                r.m[3] = 2. * (x*y + z*w);
                r.m[4] = 1. - 2. * (x*x + z*z);
                r.m[5] = 2. * (y*z - x*w);
                r.m[6] = 2. * (x*z - y*w);
                r.m[7] = 2. * (y*z + x*w);
                r.m[8] = 1. - 2. * (x*x + y*y);
                return r;
            }

            // R^{-1} u = R^T u
            Vec3 inverseApply(const Vec3& u) const
            {
                return {m[0] * u.x + m[3] * u.y + m[6] * u.z,
                        m[1] * u.x + m[4] * u.y + m[7] * u.z,
                        m[2] * u.x + m[5] * u.y + m[8] * u.z};
            }
        };

        // Whole-sphere check of r(u) = b0 + b1 t + b2 t^2. With v a unit
        // direction, t = v.u spans the whole interval [-1, 1], so the range of
        // the quadratic on that interval is checked exactly: extrema can only
        // occur at the endpoints or at the vertex.
        bool maskValidOnSphere(const double mask[3])
        {
            if(!allFinite(mask, 3)) { return false; }
            const double b0 = mask[0], b1 = mask[1], b2 = mask[2];
            double candidates[3] = {-1., 1., 0.};
            size_t count = 2;
            if(b2 != 0.)
            {
                const double vertex = -b1 / (2. * b2);
                if(std::isfinite(vertex) && vertex >= -1. && vertex <= 1.)
                {
                    candidates[count++] = vertex;
                }
            }
            const double tol = 1e-12;
            for(size_t i = 0; i < count; ++i)
            {
                const double t = candidates[i];
                const double r = b0 + b1 * t + b2 * t * t;
                if(!std::isfinite(r) || r < -tol || r > 1. + tol) { return false; }
            }
            return true;
        }

        // Builds the projected reflection operator
        // A[a][b] = (2 l_a + 1) integral Y_a(u) r(u) Y_b(R^{-1}u) du.
        // The grid is a Gauss-Legendre grid in t = v.u combined with a uniform
        // azimuth grid around v: dOmega = dt dtheta. On the sphere the integrand
        // is a polynomial of degree at most 2L+2, so this quadrature converges
        // to machine precision (the azimuth part is exact for the trig
        // polynomial, Gauss-Legendre is exact for the remaining t polynomial).
        bool buildOperator(size_t order,
                           const Rotation3& rotation,
                           const Vec3& direction,
                           const double mask[3],
                           size_t gauss_count,
                           size_t theta_count,
                           std::vector<double>& matrix)
        {
            const size_t channels = (order + 1) * (order + 1);
            std::vector<double> nodes, weights;
            gaussLegendre(gauss_count, nodes, weights);

            Vec3 ref = (std::fabs(direction.z) < 0.9) ? Vec3{0., 0., 1.} : Vec3{1., 0., 0.};
            Vec3 e1 = cross(ref, direction);
            const double e1n = std::sqrt(e1.x*e1.x + e1.y*e1.y + e1.z*e1.z);
            e1 = {e1.x / e1n, e1.y / e1n, e1.z / e1n};
            const Vec3 e2 = cross(direction, e1);

            HarmonicSampler sampler(order);
            std::vector<double> yu(channels), yw(channels);
            matrix.assign(channels * channels, 0.);

            const double dtheta = 2. * kPi / double(theta_count);
            for(size_t i = 0; i < gauss_count; ++i)
            {
                const double t = nodes[i];
                const double ring = std::sqrt(std::max(0., 1. - t * t));
                const double r = mask[0] + mask[1] * t + mask[2] * t * t;
                for(size_t k = 0; k < theta_count; ++k)
                {
                    const double theta = dtheta * double(k);
                    const double ct = std::cos(theta), st = std::sin(theta);
                    const Vec3 u = {
                        ring * (ct * e1.x + st * e2.x) + t * direction.x,
                        ring * (ct * e1.y + st * e2.y) + t * direction.y,
                        ring * (ct * e1.z + st * e2.z) + t * direction.z};
                    const Vec3 w = rotation.inverseApply(u);
                    sampler.sample(u.x, u.y, u.z, yu.data());
                    sampler.sample(w.x, w.y, w.z, yw.data());
                    const double weight = weights[i] * dtheta;
                    for(size_t a = 0; a < channels; ++a)
                    {
                        const double ya = yu[a] * r * weight;
                        double* row = matrix.data() + a * channels;
                        for(size_t b = 0; b < channels; ++b)
                        {
                            row[b] += ya * yw[b];
                        }
                    }
                }
            }
            for(size_t a = 0; a < channels; ++a)
            {
                const size_t degree = size_t(std::sqrt(double(a)));
                // The library real harmonics carry the sqrt(4 pi) scaling, so
                // the spherical L2 projection uses the normalized measure
                // dOmega/(4 pi) under which int Y_a Y_b = delta_ab/(2l+1).
                const double orthoFactor = double(2 * degree + 1) / (4. * kPi);
                double* row = matrix.data() + a * channels;
                for(size_t b = 0; b < channels; ++b)
                {
                    row[b] *= orthoFactor;
                    if(!std::isfinite(row[b])) { return false; }
                }
            }
            return true;
        }
    }

    Reflection3d::Reflection3d(size_t order, const size_t* degree_delays, double feedback)
    {
        if(order < 1 || order > 5)
        {
            throw std::invalid_argument("Reflection3d: order must be between 1 and 5");
        }
        if(degree_delays == nullptr)
        {
            throw std::invalid_argument("Reflection3d: null delay array");
        }
        if(!std::isfinite(feedback) || feedback < 0. || feedback >= 1.)
        {
            throw std::invalid_argument("Reflection3d: feedback must satisfy 0 <= g < 1");
        }
        m_order = order;
        m_channels = (order + 1) * (order + 1);
        m_feedback = feedback;
        m_delays.reserve(order + 1);
        for(size_t l = 0; l <= order; ++l)
        {
            if(degree_delays[l] == 0)
            {
                throw std::invalid_argument("Reflection3d: degree delays must be positive");
            }
            m_delays.push_back(degree_delays[l]);
        }

        m_channel_degree.resize(m_channels);
        m_ring_offset.resize(m_channels);
        m_ring_position.resize(m_channels, 0);
        size_t historySize = 0;
        for(size_t a = 0; a < m_channels; ++a)
        {
            const size_t degree = size_t(std::sqrt(double(a)));
            m_channel_degree[a] = degree;
            m_ring_offset[a] = historySize;
            historySize += m_delays[degree];
        }
        m_history.assign(historySize, 0.);

        m_op_current.assign(m_channels * m_channels, 0.);
        m_op_target.assign(m_channels * m_channels, 0.);
        m_op_blend.assign(m_channels * m_channels, 0.);
        for(size_t a = 0; a < m_channels; ++a)
        {
            m_op_current[a * m_channels + a] = 1.;
            m_op_target[a * m_channels + a] = 1.;
        }
        m_input_frame.resize(m_channels);
        m_delayed_frame.resize(m_channels);
    }

    Reflection3d::~Reflection3d() = default;

    bool Reflection3d::submit(const ReflectionParameters& params, size_t transition_frames)
    {
        if(m_transition_position < m_transition_total) { return false; }
        if(!allFinite(params.rotation, 4) || !allFinite(params.direction, 3)) { return false; }

        const double qn = std::sqrt(params.rotation[0] * params.rotation[0]
                                    + params.rotation[1] * params.rotation[1]
                                    + params.rotation[2] * params.rotation[2]
                                    + params.rotation[3] * params.rotation[3]);
        const double vn = std::sqrt(params.direction[0] * params.direction[0]
                                    + params.direction[1] * params.direction[1]
                                    + params.direction[2] * params.direction[2]);
        if(qn == 0. || !std::isfinite(qn) || vn == 0. || !std::isfinite(vn)) { return false; }
        if(!maskValidOnSphere(params.mask)) { return false; }

        const Rotation3 rotation = Rotation3::fromQuaternion(
            params.rotation[0], params.rotation[1], params.rotation[2], params.rotation[3]);
        const Vec3 direction = {params.direction[0] / vn,
                                params.direction[1] / vn,
                                params.direction[2] / vn};

        // All preparation lives in local, independently owned storage until the
        // operator is fully validated; the playing state is never touched.
        std::vector<double> prepared, reference;
        const size_t gaussCount = 2 * m_order + 8;
        const size_t thetaCount = 4 * m_order + 12;
        if(!buildOperator(m_order, rotation, direction, params.mask,
                          gaussCount, thetaCount, prepared)) { return false; }
        if(!buildOperator(m_order, rotation, direction, params.mask,
                          gaussCount + 12, thetaCount + 20, reference)) { return false; }

        double worst = 0.;
        for(size_t i = 0; i < prepared.size(); ++i)
        {
            worst = std::max(worst, std::fabs(prepared[i] - reference[i]));
        }
        if(worst >= 2e-8) { return false; }

        m_op_target.swap(prepared);
        if(transition_frames == 0)
        {
            std::copy(m_op_target.begin(), m_op_target.end(),
                      m_op_current.begin());
            m_transition_total = 0;
            m_transition_position = 0;
        }
        else
        {
            m_transition_total = transition_frames;
            m_transition_position = 0;
        }
        return true;
    }

    void Reflection3d::process(const double* interleaved_input,
                               double* interleaved_wet,
                               size_t frames)
    {
        if(frames == 0) { return; }

        const size_t k = m_channels;
        for(size_t n = 0; n < frames; ++n)
        {
            const double* input = interleaved_input + n * k;
            double* wet = interleaved_wet + n * k;

            const double* active = m_op_current.data();
            if(m_transition_position < m_transition_total)
            {
                const double alpha = double(m_transition_position + 1)
                                     / double(m_transition_total);
                for(size_t i = 0; i < k * k; ++i)
                {
                    m_op_blend[i] = (1. - alpha) * m_op_current[i] + alpha * m_op_target[i];
                }
                active = m_op_blend.data();
            }

            // Snapshot the input first so input and output may alias.
            for(size_t a = 0; a < k; ++a)
            {
                m_input_frame[a] = input[a];
            }
            // Read every delayed history sample first; the pure wet signal is z.
            for(size_t a = 0; a < k; ++a)
            {
                const size_t slot = m_ring_offset[a] + m_ring_position[a];
                m_delayed_frame[a] = m_history[slot];
                wet[a] = m_delayed_frame[a];
            }
            // Write the feedback state s = x + g A z exactly once per channel.
            for(size_t a = 0; a < k; ++a)
            {
                double reflected = 0.;
                const double* row = active + a * k;
                for(size_t b = 0; b < k; ++b)
                {
                    reflected += row[b] * m_delayed_frame[b];
                }
                const double state = m_input_frame[a] + m_feedback * reflected;
                const size_t slot = m_ring_offset[a] + m_ring_position[a];
                m_history[slot] = state;
                m_ring_position[a] = (m_ring_position[a] + 1) % m_delays[m_channel_degree[a]];
            }

            if(m_transition_position < m_transition_total)
            {
                ++m_transition_position;
                if(m_transition_position == m_transition_total)
                {
                    // Equal-size copy reuses the existing allocation, so the
                    // processing path never reallocates.
                    std::copy(m_op_target.begin(), m_op_target.end(),
                              m_op_current.begin());
                }
            }
        }
    }

    void Reflection3d::reset()
    {
        std::fill(m_history.begin(), m_history.end(), 0.);
        std::fill(m_ring_position.begin(), m_ring_position.end(), 0);
        // Retain the final target parameters, dropping any pending cross-fade.
        std::copy(m_op_target.begin(), m_op_target.end(), m_op_current.begin());
        m_transition_total = 0;
        m_transition_position = 0;
    }
}
