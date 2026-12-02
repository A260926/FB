/*############################################################################*/
/*#                                                                          #*/
/*#  Ambisonic C++ Library                                                   #*/
/*#  AmbisonicTranslator - finite-order Ambisonics origin translation        #*/
/*#                                                                          #*/
/*#  Filename:      AmbisonicTranslator.cpp                                   #*/
/*#  Version:       0.1                                                      #*/
/*#  Date:          2026-12-03                                               #*/
/*#  Author(s):     Task environment                                         #*/
/*#  Licence:       MIT                                                      #*/
/*#                                                                          #*/
/*############################################################################*/


#include "AmbisonicTranslator.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <vector>

namespace spaudio {

namespace {

    constexpr double kPi = 3.141592653589793238462643383279502884;
    constexpr double kDefaultSpeedOfSound = 343.0;
    constexpr unsigned kMinOrder = 0;
    constexpr unsigned kMaxOrder = 3;
    constexpr unsigned kMinSampleRate = 8000;
    constexpr unsigned kMaxSampleRate = 96000;

    // Quadrature resolution for the preparation-time spherical integral. The
    // mu (axis along the displacement) integration uses composite Gauss-
    // Legendre panels split at every kink of the triangular window, and the
    // azimuth integration uses periodic trapezoid nodes (the SN3D product is a
    // trigonometric polynomial of degree <= 6, so 96 azimuth nodes are far more
    // than enough).
    constexpr unsigned kGlNodesPerPanel = 40;
    constexpr unsigned kAzimuthNodes = 96;

    struct GlNode
    {
        double x;
        double w;
    };

    // Gauss-Legendre nodes and weights on [-1, 1] obtained with Newton
    // iterations on the Legendre polynomial.
    std::vector<GlNode> gaussLegendre(unsigned n)
    {
        std::vector<GlNode> nodes(n);
        for (unsigned i = 0; i < n; ++i)
        {
            double x = std::cos(kPi * static_cast<double>(i + 1) / (static_cast<double>(n) + 0.5));
            for (int iteration = 0; iteration < 200; ++iteration)
            {
                double p0 = 1.0;
                double p1 = x;
                for (unsigned k = 1; k < n; ++k)
                {
                    double p2 = ((2.0 * static_cast<double>(k) + 1.0) * x * p1
                                 - static_cast<double>(k) * p0) / static_cast<double>(k + 1);
                    p0 = p1;
                    p1 = p2;
                }
                double derivative = static_cast<double>(n) * (x * p1 - p0) / (x * x - 1.0);
                double dx = -p1 / derivative;
                x += dx;
                if (std::fabs(dx) < 1e-15)
                    break;
            }

            double p0 = 1.0;
            double p1 = x;
            for (unsigned k = 1; k < n; ++k)
            {
                double p2 = ((2.0 * static_cast<double>(k) + 1.0) * x * p1
                             - static_cast<double>(k) * p0) / static_cast<double>(k + 1);
                p0 = p1;
                p1 = p2;
            }
            double derivative = static_cast<double>(n) * (x * p1 - p0) / (x * x - 1.0);
            nodes[i].x = x;
            nodes[i].w = 2.0 / ((1.0 - x * x) * derivative * derivative);
        }
        return nodes;
    }

    // Real ACN/SN3D coefficients of AmbisonicSource at a unit direction u,
    // evaluated in double precision with the same azimuth/elevation formulas
    // and normalization constants as AmbisonicSource::Refresh(). The library
    // axes are x = front, y = left, z = up; azimuth and elevation are radians.
    void evaluateSn3d(const double u[3], unsigned order, double y[16])
    {
        const double azimuth = std::atan2(u[1], u[0]);
        const double elevation = std::asin(std::max(-1.0, std::min(1.0, u[2])));

        const double cosAzim = std::cos(azimuth);
        const double sinAzim = std::sin(azimuth);
        const double cosElev = std::cos(elevation);
        const double sinElev = std::sin(elevation);
        const double cos2Azim = std::cos(2.0 * azimuth);
        const double sin2Azim = std::sin(2.0 * azimuth);
        const double sin2Elev = std::sin(2.0 * elevation);

        y[0] = 1.0; // W

        if (order >= 1)
        {
            y[1] = sinAzim * cosElev;       // Y
            y[2] = sinElev;                 // Z
            y[3] = cosAzim * cosElev;       // X
        }
        if (order >= 2)
        {
            const double sqrt3Over2 = std::sqrt(3.0) / 2.0; // fSqrt32
            y[4] = sqrt3Over2 * sin2Azim * cosElev * cosElev;             // V
            y[5] = sqrt3Over2 * sinAzim * sin2Elev;                        // T
            y[6] = 1.5 * sinElev * sinElev - 0.5;                          // R
            y[7] = sqrt3Over2 * cosAzim * sin2Elev;                       // S
            y[8] = sqrt3Over2 * cos2Azim * cosElev * cosElev;              // U
        }
        if (order >= 3)
        {
            const double sqrt5Over8 = std::sqrt(5.0 / 8.0);   // fSqrt58
            const double sqrt15Over2 = std::sqrt(15.0) / 2.0; // fSqrt152
            const double sqrt3Over8 = std::sqrt(3.0 / 8.0);    // fSqrt38
            y[9]  = sqrt5Over8 * std::sin(3.0 * azimuth) * std::pow(cosElev, 3.0); // Q
            y[10] = sqrt15Over2 * sin2Azim * sinElev * cosElev * cosElev;         // O
            y[11] = sqrt3Over8 * sinAzim * cosElev * (5.0 * sinElev * sinElev - 1.0); // M
            y[12] = 0.5 * sinElev * (5.0 * sinElev * sinElev - 3.0);              // K
            y[13] = sqrt3Over8 * cosAzim * cosElev * (5.0 * sinElev * sinElev - 1.0); // L
            y[14] = sqrt15Over2 * cos2Azim * sinElev * cosElev * cosElev;         // N
            y[15] = sqrt5Over8 * std::cos(3.0 * azimuth) * std::pow(cosElev, 3.0); // P
        }
    }

    unsigned orderToDegreeL(unsigned channelIndex)
    {
        // ACN index a = l(l+1) + m with -l <= m <= l, so l = floor(sqrt(a)).
        unsigned l = static_cast<unsigned>(std::floor(std::sqrt(static_cast<double>(channelIndex))));
        while ((l + 1) * (l + 1) <= channelIndex)
            ++l;
        while (l * l > channelIndex)
            --l;
        return l;
    }

    bool finiteVector3(const double v[3])
    {
        return std::isfinite(v[0]) && std::isfinite(v[1]) && std::isfinite(v[2]);
    }

    // Compute H[a][b][k] for the fixed common delay D. Coefficients are stored
    // row-major as [(a * C + b) * T + k].
    bool integrateKernel(unsigned order,
                         unsigned sampleRate,
                         double maxRadiusR,
                         const double displacement[3],
                         double speedOfSound,
                         unsigned D,
                         std::vector<double>& coefficients)
    {
        const unsigned C = (order + 1) * (order + 1);
        const unsigned T = 2 * D + 1;
        const size_t total = static_cast<size_t>(C) * C * T;
        coefficients.assign(total, 0.0);

        const double alpha = static_cast<double>(sampleRate) / speedOfSound;
        const double delta[3] = {
            alpha * displacement[0],
            alpha * displacement[1],
            alpha * displacement[2]
        };
        const double r = std::sqrt(delta[0] * delta[0] + delta[1] * delta[1] + delta[2] * delta[2]);

        // Zero displacement: the defining integral reduces to the identity
        // delayed by D for the library's SN3D Gram normalization. Set it
        // exactly so the zero-shift path has neither rounding nor gain.
        if (r == 0.0)
        {
            for (unsigned a = 0; a < C; ++a)
                coefficients[(static_cast<size_t>(a) * C + a) * T + D] = 1.0;
            return true;
        }

        // Rotate the integration frame so its polar axis e3 points along the
        // displacement. In this frame the delay argument only depends on the
        // polar coordinate mu = e3 . u.
        const double e3[3] = { delta[0] / r, delta[1] / r, delta[2] / r };
        double reference[3];
        if (std::fabs(e3[2]) < 0.9)
        {
            reference[0] = 0.0; reference[1] = 0.0; reference[2] = 1.0;
        }
        else
        {
            reference[0] = 1.0; reference[1] = 0.0; reference[2] = 0.0;
        }
        double e1[3] = {
            reference[1] * e3[2] - reference[2] * e3[1],
            reference[2] * e3[0] - reference[0] * e3[2],
            reference[0] * e3[1] - reference[1] * e3[0]
        };
        const double e1Norm = std::sqrt(e1[0] * e1[0] + e1[1] * e1[1] + e1[2] * e1[2]);
        e1[0] /= e1Norm;
        e1[1] /= e1Norm;
        e1[2] /= e1Norm;
        const double e2[3] = {
            e3[1] * e1[2] - e3[2] * e1[1],
            e3[2] * e1[0] - e3[0] * e1[2],
            e3[0] * e1[1] - e3[1] * e1[0]
        };

        // Collect every mu location where any triangular window changes slope
        // for k = 0..2D, plus the poles. Splitting the mu quadrature at these
        // points makes every window affine on each panel.
        std::vector<double> kinks;
        kinks.reserve(3 * T + 2);
        kinks.push_back(-1.0);
        kinks.push_back(1.0);
        for (unsigned k = 0; k < T; ++k)
        {
            const double q = static_cast<double>(k) - static_cast<double>(D);
            for (int slopePoint = -1; slopePoint <= 1; ++slopePoint)
            {
                // k - D + r*mu = slopePoint  ->  mu = (slopePoint - q) / r
                const double mu = (static_cast<double>(slopePoint) - q) / r;
                if (mu >= -1.0 - 1e-12 && mu <= 1.0 + 1e-12)
                    kinks.push_back(std::max(-1.0, std::min(1.0, mu)));
            }
        }
        std::sort(kinks.begin(), kinks.end());
        std::vector<double> panels;
        for (size_t i = 0; i < kinks.size(); ++i)
        {
            if (panels.empty() || std::fabs(kinks[i] - panels.back()) > 1e-12)
                panels.push_back(kinks[i]);
        }

        const std::vector<GlNode> gl = gaussLegendre(kGlNodesPerPanel);
        const double azimuthStep = 2.0 * kPi / static_cast<double>(kAzimuthNodes);

        // For each sphere node the integer-k triangle samples are exactly the
        // linear interpolation between the two neighbouring taps around
        // z = D - r*mu, so a node contributes only to taps k0 = floor(z) and
        // k1 = k0 + 1 with weights (1 - f) and f. This is an exact identity
        // for integer k, not an approximation of the window.
        for (size_t panel = 0; panel + 1 < panels.size(); ++panel)
        {
            const double muLo = panels[panel];
            const double muHi = panels[panel + 1];
            if (muHi - muLo < 1e-15)
                continue;
            for (const GlNode& node : gl)
            {
                const double mu = 0.5 * (muLo + muHi) + 0.5 * (muHi - muLo) * node.x;
                const double muWeight = 0.5 * (muHi - muLo) * node.w;
                const double rho = std::sqrt(std::max(0.0, 1.0 - mu * mu));

                for (unsigned phiIndex = 0; phiIndex < kAzimuthNodes; ++phiIndex)
                {
                    const double phi = azimuthStep * static_cast<double>(phiIndex);
                    const double cosPhi = std::cos(phi);
                    const double sinPhi = std::sin(phi);

                    double u[3];
                    for (int axis = 0; axis < 3; ++axis)
                    {
                        u[axis] = e3[axis] * mu
                                 + e1[axis] * rho * cosPhi
                                 + e2[axis] * rho * sinPhi;
                    }

                    double y[16];
                    evaluateSn3d(u, order, y);

                    const double z = static_cast<double>(D) - r * mu;
                    const double zFloor = std::floor(z);
                    const long long k0 = static_cast<long long>(zFloor);
                    const double f = z - zFloor;
                    const long long k1 = k0 + 1;

                    const double sphereWeight = muWeight * azimuthStep;
                    const double weight0 = sphereWeight * (1.0 - f);
                    const double weight1 = sphereWeight * f;

                    for (unsigned a = 0; a < C; ++a)
                    {
                        const double ya = y[a];
                        double* rowA = coefficients.data() + static_cast<size_t>(a) * C * T;
                        for (unsigned b = 0; b < C; ++b)
                        {
                            const double product = ya * y[b];
                            double* column = rowA + static_cast<size_t>(b) * T;
                            if (k0 >= 0 && k0 < static_cast<long long>(T))
                                column[k0] += weight0 * product;
                            if (k1 >= 0 && k1 < static_cast<long long>(T))
                                column[k1] += weight1 * product;
                        }
                    }
                }
            }
        }

        // Apply the input-order normalization factor (2*l_b + 1)/(4*pi).
        for (unsigned b = 0; b < C; ++b)
        {
            const double factor = (2.0 * static_cast<double>(orderToDegreeL(b)) + 1.0) / (4.0 * kPi);
            for (unsigned a = 0; a < C; ++a)
            {
                double* column = coefficients.data() + (static_cast<size_t>(a) * C + b) * T;
                for (unsigned k = 0; k < T; ++k)
                    column[k] *= factor;
            }
        }

        return true;
    }

} // namespace

    AmbisonicTranslationKernel::AmbisonicTranslationKernel() = default;

    bool AmbisonicTranslationKernel::Prepare(unsigned nOrder,
                                             unsigned sampleRate,
                                             double maxRadiusR,
                                             const double displacement[3],
                                             AmbisonicTranslationKernel& kernel,
                                             double speedOfSound)
    {
        // Reset the output object first so a failed preparation leaves it empty.
        kernel = AmbisonicTranslationKernel();

        if (displacement == nullptr)
            return false;
        if (nOrder > kMaxOrder || nOrder < kMinOrder)
            return false;
        if (sampleRate < kMinSampleRate || sampleRate > kMaxSampleRate)
            return false;
        if (!std::isfinite(maxRadiusR) || maxRadiusR <= 0.0)
            return false;
        if (!std::isfinite(speedOfSound) || speedOfSound <= 0.0)
            return false;
        if (!finiteVector3(displacement))
            return false;

        const double displacementSquared = displacement[0] * displacement[0]
                                         + displacement[1] * displacement[1]
                                         + displacement[2] * displacement[2];
        if (!std::isfinite(displacementSquared) || displacementSquared > maxRadiusR * maxRadiusR)
            return false;

        const double delayQuotient = static_cast<double>(sampleRate) * maxRadiusR / speedOfSound;
        if (!std::isfinite(delayQuotient) || delayQuotient > 1.0e7)
            return false;
        const unsigned D = static_cast<unsigned>(std::ceil(delayQuotient)) + 1u;
        const unsigned C = (nOrder + 1) * (nOrder + 1);
        const unsigned T = 2 * D + 1;
        const size_t coefficientCount = static_cast<size_t>(C) * C * T;
        // Guard against absurd configuration sizes; the task envelope
        // (order <= 3, R <= 0.2 m, sr <= 96 kHz) yields D <= 58.
        if (coefficientCount > 8000000u)
            return false;

        std::vector<double> coefficients;
        if (!integrateKernel(nOrder, sampleRate, maxRadiusR, displacement,
                             speedOfSound, D, coefficients))
            return false;

        kernel.m_nOrder = nOrder;
        kernel.m_nChannelCount = C;
        kernel.m_sampleRate = sampleRate;
        kernel.m_maxRadiusR = maxRadiusR;
        kernel.m_speedOfSound = speedOfSound;
        kernel.m_displacement[0] = displacement[0];
        kernel.m_displacement[1] = displacement[1];
        kernel.m_displacement[2] = displacement[2];
        kernel.m_nDelay = D;
        kernel.m_nTapCount = T;
        kernel.m_coefficients = std::move(coefficients);
        kernel.m_bValid = true;
        return true;
    }

    bool AmbisonicTranslationKernel::IsValid() const
    {
        return m_bValid && !m_coefficients.empty();
    }

    unsigned AmbisonicTranslationKernel::GetOrder() const { return m_nOrder; }
    unsigned AmbisonicTranslationKernel::GetChannelCount() const { return m_nChannelCount; }
    unsigned AmbisonicTranslationKernel::GetSampleRate() const { return m_sampleRate; }
    double AmbisonicTranslationKernel::GetMaxRadius() const { return m_maxRadiusR; }
    double AmbisonicTranslationKernel::GetSpeedOfSound() const { return m_speedOfSound; }
    unsigned AmbisonicTranslationKernel::GetDelayFrames() const { return m_nDelay; }
    unsigned AmbisonicTranslationKernel::GetTapCount() const { return m_nTapCount; }

    double AmbisonicTranslationKernel::GetDisplacementAxis(unsigned axis) const
    {
        return axis < 3 ? m_displacement[axis] : 0.0;
    }

    const double* AmbisonicTranslationKernel::GetCoefficients() const
    {
        return m_coefficients.data();
    }

    size_t AmbisonicTranslationKernel::GetCoefficientCount() const
    {
        return m_coefficients.size();
    }

    double AmbisonicTranslationKernel::GetCoefficient(unsigned outChannel,
                                                      unsigned inChannel,
                                                      unsigned tap) const
    {
        const size_t index = (static_cast<size_t>(outChannel) * m_nChannelCount + inChannel)
                             * m_nTapCount + tap;
        return m_coefficients[index];
    }

    AmbisonicTranslator::AmbisonicTranslator() = default;

    AmbisonicTranslator::~AmbisonicTranslator() = default;

    bool AmbisonicTranslator::Configure(unsigned nOrder,
                                        bool b3D,
                                        unsigned nMaxBlockSize,
                                        unsigned sampleRate,
                                        double maxRadiusR,
                                        double speedOfSound)
    {
        if (nOrder > kMaxOrder)
            return false;
        if (!b3D)
            return false;
        if (nMaxBlockSize == 0)
            return false;
        if (sampleRate < kMinSampleRate || sampleRate > kMaxSampleRate)
            return false;
        if (!std::isfinite(maxRadiusR) || maxRadiusR <= 0.0)
            return false;
        if (!std::isfinite(speedOfSound) || speedOfSound <= 0.0)
            return false;

        if (!AmbisonicBase::Configure(nOrder, b3D, nMaxBlockSize))
            return false;

        const double delayQuotient = static_cast<double>(sampleRate) * maxRadiusR / speedOfSound;
        if (!std::isfinite(delayQuotient) || delayQuotient > 1.0e7)
            return false;

        m_sampleRate = sampleRate;
        m_maxBlockSize = nMaxBlockSize;
        m_maxRadiusR = maxRadiusR;
        m_speedOfSound = speedOfSound;
        m_nDelay = static_cast<unsigned>(std::ceil(delayQuotient)) + 1u;
        m_nTapCount = 2 * m_nDelay + 1;

        m_history.assign(static_cast<size_t>(m_nChannelCount) * m_nTapCount, 0.0f);
        m_inputBlock.assign(static_cast<size_t>(m_nChannelCount) * m_maxBlockSize, 0.0f);
        m_frameAccum.assign(m_nChannelCount, 0.0);

        m_frameCount = 0;
        m_bFadeActive = false;
        m_fadeTotalFrames = 0;
        m_fadePosition = 0;
        m_pendingKernel = AmbisonicTranslationKernel();

        // Start from the exact zero-displacement identity kernel for this D.
        const double zeroDisplacement[3] = { 0.0, 0.0, 0.0 };
        AmbisonicTranslationKernel identityKernel;
        if (!AmbisonicTranslationKernel::Prepare(nOrder, sampleRate, maxRadiusR,
                                                 zeroDisplacement, identityKernel, speedOfSound))
            return false;
        m_kernel = std::move(identityKernel);

        return true;
    }

    void AmbisonicTranslator::Reset()
    {
        std::fill(m_history.begin(), m_history.end(), 0.0f);
        std::fill(m_inputBlock.begin(), m_inputBlock.end(), 0.0f);
        std::fill(m_frameAccum.begin(), m_frameAccum.end(), 0.0);
        m_frameCount = 0;

        if (m_bFadeActive)
        {
            // End the fade and keep the final target displacement.
            m_kernel = std::move(m_pendingKernel);
            m_pendingKernel = AmbisonicTranslationKernel();
            m_bFadeActive = false;
            m_fadeTotalFrames = 0;
            m_fadePosition = 0;
        }
    }

    void AmbisonicTranslator::Refresh()
    {
        // Kernel coefficients are computed when the kernel is prepared and
        // handed over; nothing to refresh here.
    }

    bool AmbisonicTranslator::ConfigurationMatches(const AmbisonicTranslationKernel& kernel) const
    {
        return kernel.IsValid()
            && kernel.GetOrder() == m_nOrder
            && kernel.GetChannelCount() == m_nChannelCount
            && kernel.GetSampleRate() == m_sampleRate
            && kernel.GetDelayFrames() == m_nDelay
            && kernel.GetTapCount() == m_nTapCount;
    }

    bool AmbisonicTranslator::ReplaceKernel(const AmbisonicTranslationKernel& kernel,
                                            unsigned fadeFrames)
    {
        if (!ConfigurationMatches(kernel))
            return false;
        // A replacement during an active fade is rejected; the running fade
        // (old -> current target) and its progress are preserved.
        if (m_bFadeActive)
            return false;

        if (fadeFrames == 0)
        {
            m_kernel = kernel;
            m_pendingKernel = AmbisonicTranslationKernel();
            m_bFadeActive = false;
            m_fadeTotalFrames = 0;
            m_fadePosition = 0;
            return true;
        }

        m_pendingKernel = kernel;
        m_bFadeActive = true;
        m_fadeTotalFrames = fadeFrames;
        m_fadePosition = 0;
        return true;
    }

    bool AmbisonicTranslator::SetDisplacement(const double displacement[3], unsigned fadeFrames)
    {
        if (m_nChannelCount == 0)
            return false;
        AmbisonicTranslationKernel kernel;
        if (!AmbisonicTranslationKernel::Prepare(m_nOrder, m_sampleRate, m_maxRadiusR,
                                                 displacement, kernel, m_speedOfSound))
            return false;
        return ReplaceKernel(kernel, fadeFrames);
    }

    bool AmbisonicTranslator::IsFading() const
    {
        return m_bFadeActive;
    }

    unsigned AmbisonicTranslator::GetFadeFramesRemaining() const
    {
        if (!m_bFadeActive || m_fadePosition >= m_fadeTotalFrames)
            return 0;
        return m_fadeTotalFrames - m_fadePosition;
    }

    unsigned AmbisonicTranslator::GetDelayFrames() const { return m_nDelay; }
    unsigned AmbisonicTranslator::GetMaxBlockSize() const { return m_maxBlockSize; }
    unsigned AmbisonicTranslator::GetSampleRate() const { return m_sampleRate; }
    double AmbisonicTranslator::GetMaxRadius() const { return m_maxRadiusR; }
    double AmbisonicTranslator::GetSpeedOfSound() const { return m_speedOfSound; }
    bool AmbisonicTranslator::HasKernel() const { return m_kernel.IsValid(); }

    void AmbisonicTranslator::convolveFrame(const AmbisonicTranslationKernel& kernel,
                                            unsigned long long globalFrame,
                                            unsigned outputChannel,
                                            double& accum) const
    {
        const unsigned C = m_nChannelCount;
        const unsigned T = m_nTapCount;
        const double* coefficients = kernel.GetCoefficients();
        const unsigned slot = static_cast<unsigned>(globalFrame % static_cast<unsigned long long>(T));

        for (unsigned inputChannel = 0; inputChannel < C; ++inputChannel)
        {
            const double* tapRow = coefficients
                + (static_cast<size_t>(outputChannel) * C + inputChannel) * T;
            unsigned historySlot = slot;
            const float* historyPlane = m_history.data()
                + static_cast<size_t>(inputChannel) * T;
            for (unsigned k = 0; k < T; ++k)
            {
                accum += tapRow[k] * static_cast<double>(historyPlane[historySlot]);
                if (historySlot == 0)
                    historySlot = T - 1;
                else
                    --historySlot;
            }
        }
    }

    void AmbisonicTranslator::Process(BFormat* pBFSrc, BFormat* pBFDst, unsigned nSamples)
    {
        // An empty call advances neither history nor the fade clock.
        if (nSamples == 0)
            return;
        if (pBFSrc == nullptr || pBFDst == nullptr)
            return;
        if (m_nChannelCount == 0 || m_history.empty() || m_inputBlock.empty())
            return;
        if (nSamples > m_maxBlockSize)
            return;
        if (pBFSrc->GetChannelCount() != m_nChannelCount
            || pBFDst->GetChannelCount() != m_nChannelCount)
            return;
        if (pBFSrc->GetSampleCount() < nSamples || pBFDst->GetSampleCount() < nSamples)
            return;
        if (!m_kernel.IsValid())
            return;

        const unsigned C = m_nChannelCount;
        const unsigned T = m_nTapCount;

        // Snapshot the whole input block first. This decouples the convolution
        // from the caller buffers and makes in-place (src == dst) processing
        // safe: output writes can never overwrite samples still needed.
        for (unsigned channel = 0; channel < C; ++channel)
        {
            const float* source = pBFSrc->GetChannelPointer(channel);
            float* snapshot = m_inputBlock.data() + static_cast<size_t>(channel) * m_maxBlockSize;
            for (unsigned frame = 0; frame < nSamples; ++frame)
                snapshot[frame] = source[frame];
        }

        const AmbisonicTranslationKernel* oldKernel = &m_kernel;
        const AmbisonicTranslationKernel* newKernel = m_bFadeActive ? &m_pendingKernel : nullptr;

        for (unsigned frameInBlock = 0; frameInBlock < nSamples; ++frameInBlock)
        {
            const unsigned long long globalFrame = m_frameCount + frameInBlock;
            const unsigned slot = static_cast<unsigned>(globalFrame % static_cast<unsigned long long>(T));

            // Store the current input samples in the per-channel ring. Slot
            // globalFrame mod T now holds x[globalFrame]; x[n-k] is reached by
            // walking k slots backwards. Slots for never-written negative
            // indices stay zero, giving the required zero padding.
            for (unsigned channel = 0; channel < C; ++channel)
            {
                m_history[static_cast<size_t>(channel) * T + slot] =
                    m_inputBlock[static_cast<size_t>(channel) * m_maxBlockSize + frameInBlock];
            }

            for (unsigned outputChannel = 0; outputChannel < C; ++outputChannel)
            {
                m_frameAccum[outputChannel] = 0.0;
                convolveFrame(*oldKernel, globalFrame, outputChannel, m_frameAccum[outputChannel]);
                double outputValue = m_frameAccum[outputChannel];

                if (newKernel != nullptr)
                {
                    m_frameAccum[outputChannel] = 0.0;
                    convolveFrame(*newKernel, globalFrame, outputChannel, m_frameAccum[outputChannel]);
                    const double newContribution = m_frameAccum[outputChannel];

                    // Fade frame index j is counted from the first frame of the
                    // first Process after the replacement (across block calls).
                    const unsigned fadeFrameIndex = m_fadePosition + frameInBlock;
                    const double newWeight = std::min(
                        1.0,
                        static_cast<double>(fadeFrameIndex + 1)
                        / static_cast<double>(m_fadeTotalFrames));
                    outputValue = (1.0 - newWeight) * outputValue
                                + newWeight * newContribution;
                }

                pBFDst->GetChannelPointer(outputChannel)[frameInBlock] =
                    static_cast<float>(outputValue);
            }
        }

        m_frameCount += static_cast<unsigned long long>(nSamples);

        if (m_bFadeActive)
        {
            m_fadePosition += nSamples;
            if (m_fadePosition >= m_fadeTotalFrames)
            {
                // Fade finished: the target kernel becomes the settled kernel.
                m_kernel = std::move(m_pendingKernel);
                m_pendingKernel = AmbisonicTranslationKernel();
                m_bFadeActive = false;
                m_fadeTotalFrames = 0;
                m_fadePosition = 0;
            }
        }
    }

} // namespace spaudio
