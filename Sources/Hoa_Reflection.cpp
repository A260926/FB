/*
// Copyright (c) 2012-2017 CICM - Universite Paris 8 - Labex Arts H2H.
// Authors :
// 2012: Pierre Guillot, Eliott Paris & Julien Colafrancesco.
// 2012-2015: Pierre Guillot & Eliott Paris.
// 2015: Pierre Guillot & Thomas Le Meur (Light version)
// 2016-2017: Pierre Guillot.
// For information on usage and redistribution, and for a DISCLAIMER OF ALL
// WARRANTIES, see the file, "LICENSE.txt" in this distribution.
*/

#include "Hoa_Reflection.hpp"
#include "Hoa_Encoder.hpp"

#include <cmath>
#include <stdexcept>
#include <vector>

namespace hoa
{
    namespace
    {
        //! @brief Degree (l) of an ACN index a = l(l+1) + m.
        static inline size_t acnDegree(size_t a)
        {
            return static_cast<size_t>(std::sqrt(static_cast<double>(a)));
        }

        //! @brief Gauss-Legendre nodes and weights on [-1, 1].
        static void gaussLegendre(size_t n, std::vector<double>& nodes,
                                  std::vector<double>& weights)
        {
            nodes.resize(n);
            weights.resize(n);
            for(size_t i = 0; i < n; ++i)
            {
                // Initial guess of the i-th root (descending order).
                double x = std::cos(HOA_PI * (static_cast<double>(i) + 0.75)
                                    / (static_cast<double>(n) + 0.5));
                double dp = 0.;
                for(int it = 0; it < 100; ++it)
                {
                    double p0 = 1., p1 = 0.;
                    for(size_t j = 1; j <= n; ++j)
                    {
                        const double p2 = p1;
                        p1 = p0;
                        p0 = ((2. * static_cast<double>(j) - 1.) * x * p1
                              - (static_cast<double>(j) - 1.) * p2)
                             / static_cast<double>(j);
                    }
                    dp = static_cast<double>(n) * (x * p0 - p1) / (x * x - 1.);
                    const double dx = p0 / dp;
                    x -= dx;
                    if(std::fabs(dx) < 1e-16)
                        break;
                }
                double p0 = 1., p1 = 0.;
                for(size_t j = 1; j <= n; ++j)
                {
                    const double p2 = p1;
                    p1 = p0;
                    p0 = ((2. * static_cast<double>(j) - 1.) * x * p1
                          - (static_cast<double>(j) - 1.) * p2)
                         / static_cast<double>(j);
                }
                dp = static_cast<double>(n) * (x * p0 - p1) / (x * x - 1.);
                nodes[i] = x;
                weights[i] = 2. / ((1. - x * x) * dp * dp);
            }
        }

        //! @brief Active 3x3 rotation matrix of a unit quaternion (w, x, y, z).
        static void quaternionMatrix(const double q[4], double R[3][3])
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
    }

    //! @brief Private implementation of the directional reflection processor.
    struct Reflection3d::Impl
    {
        size_t order = 0;
        size_t channels = 0;
        double feedback = 0.;

        std::vector<size_t> channel_delay{};   //!< delay of every ACN channel
        std::vector<std::vector<double>> hist{}; //!< one ring buffer per channel
        std::vector<size_t> write_pos{};       //!< next write slot per channel

        std::vector<double> from{};            //!< operator at the start of a fade
        std::vector<double> target{};          //!< final operator of the current submit
        std::vector<double> current{};         //!< effective operator this frame
        std::vector<double> zframe{};          //!< delayed wet frame
        std::vector<double> azframe{};         //!< A z
        std::vector<double> sframe{};          //!< new history frame

        size_t fade_total = 0;                 //!< F in frames
        size_t fade_pos = 0;                   //!< number of faded frames (0..F)

        ReflectionParameters target_params{};

        bool fading() const noexcept { return fade_pos < fade_total; }

        //! @brief Validates 0 <= r(u) <= 1 over the whole sphere.
        //! @details r only depends on t = dot(v, u), and every t in [-1, 1] is
        //! reached on the unit sphere, so the spherical range of r is exactly the
        //! range of the quadratic q(t) = b0 + b1 t + b2 t^2 on [-1, 1]. Analysing
        //! that quadratic checks the whole sphere rather than a few directions.
        static bool maskInUnitRange(const double b[3])
        {
            const double b0 = b[0], b1 = b[1], b2 = b[2];
            if(!(std::isfinite(b0) && std::isfinite(b1) && std::isfinite(b2)))
                return false;
            double lo = std::min(b0 - b1 + b2, b0 + b1 + b2); // q(-1), q(1)
            double hi = std::max(b0 - b1 + b2, b0 + b1 + b2);
            if(b2 != 0.)
            {
                const double tv = -b1 / (2. * b2);
                if(tv >= -1. && tv <= 1.)
                {
                    const double qv = b0 + b1 * tv + b2 * tv * tv;
                    lo = std::min(lo, qv);
                    hi = std::max(hi, qv);
                }
            }
            static const double tol = 1e-12;
            return lo >= -tol && hi <= 1. + tol;
        }

        //! @brief Prepares the reflection matrix by spherical L2 projection.
        //! @details Returns false (without touching any playing state) when the
        //! parameters are invalid. The basis functions are evaluated through the
        //! library Encoder so that harmonics, signs and directions match the
        //! ACN/SN3D signals it produces exactly. Integration uses Gauss-Legendre
        //! nodes in cos(elevation) and a uniform azimuthal rule.
        bool prepare(const ReflectionParameters& params,
                     std::vector<double>& matrix)
        {
            for(int i = 0; i < 4; ++i)
                if(!std::isfinite(params.rotation[i]))
                    return false;
            for(int i = 0; i < 3; ++i)
                if(!std::isfinite(params.direction[i]) || !std::isfinite(params.mask[i]))
                    return false;

            double q[4];
            double qn = 0.;
            for(int i = 0; i < 4; ++i)
                qn += params.rotation[i] * params.rotation[i];
            qn = std::sqrt(qn);
            if(!(qn > 0.))
                return false;
            for(int i = 0; i < 4; ++i)
                q[i] = params.rotation[i] / qn;

            double v[3];
            double vn = 0.;
            for(int i = 0; i < 3; ++i)
                vn += params.direction[i] * params.direction[i];
            vn = std::sqrt(vn);
            if(!(vn > 0.))
                return false;
            for(int i = 0; i < 3; ++i)
                v[i] = params.direction[i] / vn;

            if(!maskInUnitRange(params.mask))
                return false;

            double R[3][3];
            quaternionMatrix(q, R);

            const size_t N = channels;
            const size_t nt = 2 * order + 16;
            const size_t np = 4 * order + 20;
            std::vector<double> nodes, weights;
            gaussLegendre(nt, nodes, weights);

            Encoder<Hoa3d, double> encoder(order);
            std::vector<double> yu(N), yw(N);
            matrix.assign(N * N, 0.);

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

                    // w = R^-1 u = R^T u
                    const double wx = R[0][0] * ux + R[1][0] * uy + R[2][0] * uz;
                    const double wy = R[0][1] * ux + R[1][1] * uy + R[2][1] * uz;
                    const double wz = R[0][2] * ux + R[1][2] * uy + R[2][2] * uz;

                    const double t = v[0] * ux + v[1] * uy + v[2] * uz;
                    const double r = params.mask[0] + params.mask[1] * t
                                     + params.mask[2] * t * t;

                    // Solid-angle weight normalized by 4 pi (unit sphere area).
                    const double wnode = weights[it] * dphi / (4. * HOA_PI);

                    double one = 1.;
                    encoder.setCoordinates(1., std::atan2(uy, ux) - HOA_PI2,
                                           std::asin(std::max(-1., std::min(1., uz))));
                    encoder.process(&one, yu.data());
                    encoder.setCoordinates(1., std::atan2(wy, wx) - HOA_PI2,
                                           std::asin(std::max(-1., std::min(1., wz))));
                    encoder.process(&one, yw.data());

                    // SN3D basis: integral Y_a Y_b = 4 pi/(2 l_a + 1) delta_ab,
                    // hence the (2 l_a + 1) projection factor on row a.
                    for(size_t a = 0; a < N; ++a)
                    {
                        const double row_weight = wnode
                            * static_cast<double>(2 * acnDegree(a) + 1);
                        const double ya = row_weight * yu[a] * r;
                        double* row = matrix.data() + a * N;
                        for(size_t bb = 0; bb < N; ++bb)
                            row[bb] += ya * yw[bb];
                    }
                }
            }
            return true;
        }
    };

    Reflection3d::Reflection3d(size_t order, const size_t* degree_delays,
                               double feedback)
    {
        if(order < 1 || order > 5)
            throw std::invalid_argument("Reflection3d: order must be between 1 and 5");
        if(degree_delays == nullptr)
            throw std::invalid_argument("Reflection3d: null degree delays");
        if(!std::isfinite(feedback) || feedback < 0. || feedback >= 1.)
            throw std::invalid_argument("Reflection3d: feedback must satisfy 0 <= g < 1");

        m_impl = new Impl();
        m_impl->order = order;
        m_impl->channels = (order + 1) * (order + 1);
        m_impl->feedback = feedback;

        const size_t N = m_impl->channels;
        m_impl->channel_delay.resize(N);
        m_impl->hist.resize(N);
        m_impl->write_pos.assign(N, 0);
        for(size_t l = 0; l <= order; ++l)
        {
            if(degree_delays[l] == 0)
            {
                delete m_impl;
                m_impl = nullptr;
                throw std::invalid_argument("Reflection3d: delays must be positive");
            }
            for(size_t a = l * l; a < (l + 1) * (l + 1); ++a)
            {
                m_impl->channel_delay[a] = degree_delays[l];
                m_impl->hist[a].assign(degree_delays[l], 0.);
            }
        }

        m_impl->from.assign(N * N, 0.);
        m_impl->target.assign(N * N, 0.);
        m_impl->current.assign(N * N, 0.);
        m_impl->zframe.assign(N, 0.);
        m_impl->azframe.assign(N, 0.);
        m_impl->sframe.assign(N, 0.);

        // Initial parameters: identity rotation, constant unit mask.
        ReflectionParameters initial{};
        initial.rotation[0] = 1.;
        initial.direction[0] = 1.;
        initial.mask[0] = 1.;
        std::vector<double> identity;
        if(!m_impl->prepare(initial, identity))
        {
            delete m_impl;
            m_impl = nullptr;
            throw std::runtime_error("Reflection3d: failed to build initial operator");
        }
        m_impl->from = identity;
        m_impl->target = identity;
        m_impl->current = identity;
        m_impl->target_params = initial;
    }

    Reflection3d::~Reflection3d()
    {
        delete m_impl;
        m_impl = nullptr;
    }

    bool Reflection3d::submit(const ReflectionParameters& params,
                              size_t transition_frames)
    {
        if(m_impl->fading())
            return false;

        std::vector<double> prepared;
        if(!m_impl->prepare(params, prepared))
            return false;

        // Commit only after the full preparation succeeded.
        m_impl->target_params = params;
        m_impl->target = prepared;
        if(transition_frames == 0)
        {
            m_impl->from = prepared;
            m_impl->current = prepared;
            m_impl->fade_total = 0;
            m_impl->fade_pos = 0;
        }
        else
        {
            m_impl->from = m_impl->current; // snapshot of the effective operator
            m_impl->fade_total = transition_frames;
            m_impl->fade_pos = 0;           // next frame uses j = 1
        }
        return true;
    }

    void Reflection3d::process(const double* interleaved_input,
                               double* interleaved_wet,
                               size_t frames)
    {
        if(frames == 0)
            return;

        Impl& impl = *m_impl;
        const size_t N = impl.channels;
        const double g = impl.feedback;

        for(size_t n = 0; n < frames; ++n)
        {
            // Resolve the effective operator for this frame (j counted from 1).
            if(impl.fading())
            {
                const size_t j = impl.fade_pos + 1;
                const double alpha = static_cast<double>(j)
                                     / static_cast<double>(impl.fade_total);
                const double one_minus = 1. - alpha;
                for(size_t k = 0; k < N * N; ++k)
                    impl.current[k] = one_minus * impl.from[k] + alpha * impl.target[k];
            }

            const double* in = interleaved_input + n * N;
            double* out = interleaved_wet + n * N;

            // 1) Read the delayed history z (pure wet output).
            for(size_t a = 0; a < N; ++a)
                impl.zframe[a] = impl.hist[a][impl.write_pos[a]];

            // 2) A z computed before any output write so in/out may alias.
            for(size_t a = 0; a < N; ++a)
            {
                const double* row = impl.current.data() + a * N;
                double acc = 0.;
                for(size_t bb = 0; bb < N; ++bb)
                    acc += row[bb] * impl.zframe[bb];
                impl.azframe[a] = acc;
            }

            // 3) New history written exactly once: s = x + g A z.
            for(size_t a = 0; a < N; ++a)
                impl.sframe[a] = in[a] + g * impl.azframe[a];

            // 4) Emit the pure wet signal and commit the history ring buffers.
            for(size_t a = 0; a < N; ++a)
            {
                out[a] = impl.zframe[a];
                impl.hist[a][impl.write_pos[a]] = impl.sframe[a];
                impl.write_pos[a] = (impl.write_pos[a] + 1) % impl.channel_delay[a];
            }

            // 5) Advance the transition after the frame was processed.
            if(impl.fading())
            {
                ++impl.fade_pos;
                if(!impl.fading())
                {
                    impl.current = impl.target;
                    impl.from = impl.target;
                }
            }
        }
    }

    void Reflection3d::reset()
    {
        Impl& impl = *m_impl;
        for(size_t a = 0; a < impl.channels; ++a)
        {
            std::fill(impl.hist[a].begin(), impl.hist[a].end(), 0.);
            impl.write_pos[a] = 0;
        }
        // Keep the final target parameters; settle any pending transition there.
        impl.fade_total = 0;
        impl.fade_pos = 0;
        impl.from = impl.target;
        impl.current = impl.target;
    }

    double Reflection3d::getHistoryEnergy() const noexcept
    {
        const Impl& impl = *m_impl;
        double energy = 0.;
        for(size_t a = 0; a < impl.channels; ++a)
        {
            const double weight = 1.
                / static_cast<double>(2 * acnDegree(a) + 1);
            for(double value : impl.hist[a])
                energy += weight * value * value;
        }
        return energy;
    }

    const double* Reflection3d::getCurrentOperator() const noexcept
    {
        return m_impl->current.data();
    }
}
