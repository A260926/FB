/*############################################################################*/
/*#                                                                          #*/
/*#  translation_contract.cpp                                                #*/
/*#  Contract checks for spaudio::AmbisonicTranslator                        #*/
/*#                                                                          #*/
/*#  Registers the kernel / spatial / history / render task_cases used by    #*/
/*#  task_support/driver.c and task_support/check.h.                         #*/
/*#                                                                          #*/
/*############################################################################*/

#include "task_support/check.h"

#include "AmbisonicTranslator.h"
#include "AmbisonicRotator.h"
#include "AmbisonicDecoder.h"
#include "AmbisonicEncoder.h"
#include "BFormat.h"
#include "Coordinates.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <limits>
#include <string>
#include <vector>

namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr double kSoundSpeed = 343.0;

double delayFramesOf(unsigned sampleRate, double radiusR, double c = kSoundSpeed)
{
    return std::ceil(static_cast<double>(sampleRate) * radiusR / c) + 1.0;
}

// ---------------------------------------------------------------------------
// Independent real ACN/SN3D basis, written as Cartesian polynomials from the
// ACN/SN3D definition (the same normalization constants as the library's
// AmbisonicSource, but a separate code path from the production kernel).
// ---------------------------------------------------------------------------
void referenceSn3d(const double u[3], unsigned order, double y[16])
{
    const double x = u[0]; // front
    const double yv = u[1]; // left
    const double z = u[2]; // up

    const double sqrt3Over2 = std::sqrt(3.0) / 2.0;
    const double sqrt5Over8 = std::sqrt(5.0 / 8.0);
    const double sqrt15Over2 = std::sqrt(15.0) / 2.0;
    const double sqrt3Over8 = std::sqrt(3.0 / 8.0);

    y[0] = 1.0;
    if (order >= 1)
    {
        y[1] = yv;
        y[2] = z;
        y[3] = x;
    }
    if (order >= 2)
    {
        y[4] = sqrt3Over2 * 2.0 * x * yv;
        y[5] = sqrt3Over2 * 2.0 * yv * z;
        y[6] = (3.0 * z * z - 1.0) / 2.0;
        y[7] = sqrt3Over2 * 2.0 * x * z;
        y[8] = sqrt3Over2 * (x * x - yv * yv);
    }
    if (order >= 3)
    {
        y[9] = sqrt5Over8 * yv * (3.0 * x * x - yv * yv);
        y[10] = sqrt15Over2 * 2.0 * x * yv * z;
        y[11] = sqrt3Over8 * yv * (5.0 * z * z - 1.0);
        y[12] = 0.5 * z * (5.0 * z * z - 3.0);
        y[13] = sqrt3Over8 * x * (5.0 * z * z - 1.0);
        y[14] = sqrt15Over2 * (x * x - yv * yv) * z;
        y[15] = sqrt5Over8 * x * (x * x - 3.0 * yv * yv);
    }
}

struct RefGlNode { double x, w; };

std::vector<RefGlNode> referenceGl(unsigned n)
{
    std::vector<RefGlNode> nodes(n);
    for (unsigned i = 0; i < n; ++i)
    {
        double x = std::cos(kPi * (static_cast<double>(i) + 0.75) / (static_cast<double>(n) + 0.5));
        for (int it = 0; it < 200; ++it)
        {
            double p0 = 1.0, p1 = x;
            for (unsigned k = 1; k < n; ++k)
            {
                double p2 = ((2.0 * k + 1.0) * x * p1 - k * p0) / (k + 1.0);
                p0 = p1; p1 = p2;
            }
            double dp = static_cast<double>(n) * (x * p1 - p0) / (x * x - 1.0);
            double dx = -p1 / dp;
            x += dx;
            if (std::fabs(dx) < 1e-15) break;
        }
        double p0 = 1.0, p1 = x;
        for (unsigned k = 1; k < n; ++k)
        {
            double p2 = ((2.0 * k + 1.0) * x * p1 - k * p0) / (k + 1.0);
            p0 = p1; p1 = p2;
        }
        double dp = static_cast<double>(n) * (x * p1 - p0) / (x * x - 1.0);
        nodes[i].x = x;
        nodes[i].w = 2.0 / ((1.0 - x * x) * dp * dp);
    }
    return nodes;
}

unsigned refDegreeL(unsigned channel)
{
    unsigned l = static_cast<unsigned>(std::floor(std::sqrt(static_cast<double>(channel))));
    while ((l + 1) * (l + 1) <= channel) ++l;
    while (l * l > channel) --l;
    return l;
}

// Independent high-precision kernel integration. The integration frame is
// aligned to d (so the window depends only on mu), and for every tap k the mu
// interval is split at that tap's triangle kinks; Gauss-Legendre is used on
// each panel and periodic trapezoid quadrature in azimuth. The triangle is
// evaluated directly (not via the production two-tap bookkeeping).
std::vector<double> referenceKernelMatrix(unsigned order,
                                          unsigned sampleRate,
                                          double radiusR,
                                          const double d[3],
                                          unsigned glPerPanel,
                                          unsigned azimuthNodes)
{
    const unsigned C = (order + 1) * (order + 1);
    const unsigned D = static_cast<unsigned>(delayFramesOf(sampleRate, radiusR));
    const unsigned T = 2 * D + 1;
    std::vector<double> H(static_cast<size_t>(C) * C * T, 0.0);

    const double alpha = static_cast<double>(sampleRate) / kSoundSpeed;
    const double delta[3] = { alpha * d[0], alpha * d[1], alpha * d[2] };
    const double r = std::sqrt(delta[0] * delta[0] + delta[1] * delta[1] + delta[2] * delta[2]);
    if (r == 0.0)
    {
        for (unsigned a = 0; a < C; ++a)
            H[(static_cast<size_t>(a) * C + a) * T + D] = 1.0;
        return H;
    }

    const double e3[3] = { delta[0] / r, delta[1] / r, delta[2] / r };
    double ref[3];
    if (std::fabs(e3[2]) < 0.9) { ref[0] = 0; ref[1] = 0; ref[2] = 1; }
    else { ref[0] = 1; ref[1] = 0; ref[2] = 0; }
    double e1[3] = {
        ref[1] * e3[2] - ref[2] * e3[1],
        ref[2] * e3[0] - ref[0] * e3[2],
        ref[0] * e3[1] - ref[1] * e3[0]
    };
    double n1 = std::sqrt(e1[0]*e1[0] + e1[1]*e1[1] + e1[2]*e1[2]);
    for (int i = 0; i < 3; ++i) e1[i] /= n1;
    const double e2[3] = {
        e3[1] * e1[2] - e3[2] * e1[1],
        e3[2] * e1[0] - e3[0] * e1[2],
        e3[0] * e1[1] - e3[1] * e1[0]
    };

    const std::vector<RefGlNode> gl = referenceGl(glPerPanel);
    const double azStep = 2.0 * kPi / static_cast<double>(azimuthNodes);

    for (unsigned k = 0; k < T; ++k)
    {
        const double q = static_cast<double>(k) - static_cast<double>(D);
        std::vector<double> bounds;
        bounds.push_back(-1.0);
        bounds.push_back(1.0);
        for (int s = -1; s <= 1; ++s)
        {
            double mu = (static_cast<double>(s) - q) / r;
            if (mu >= -1.0 - 1e-12 && mu <= 1.0 + 1e-12)
                bounds.push_back(std::max(-1.0, std::min(1.0, mu)));
        }
        std::sort(bounds.begin(), bounds.end());
        std::vector<double> panels;
        for (size_t i = 0; i < bounds.size(); ++i)
            if (panels.empty() || std::fabs(bounds[i] - panels.back()) > 1e-12)
                panels.push_back(bounds[i]);

        for (size_t p = 0; p + 1 < panels.size(); ++p)
        {
            const double lo = panels[p], hi = panels[p + 1];
            if (hi - lo < 1e-15) continue;
            for (const RefGlNode& gn : gl)
            {
                const double mu = 0.5 * (lo + hi) + 0.5 * (hi - lo) * gn.x;
                const double muW = 0.5 * (hi - lo) * gn.w;
                const double rho = std::sqrt(std::max(0.0, 1.0 - mu * mu));
                const double window = std::max(0.0, 1.0 - std::fabs(q + r * mu));
                if (window == 0.0) continue;

                for (unsigned phiI = 0; phiI < azimuthNodes; ++phiI)
                {
                    const double phi = azStep * phiI;
                    const double cp = std::cos(phi), sp = std::sin(phi);
                    double u[3];
                    for (int ax = 0; ax < 3; ++ax)
                        u[ax] = e3[ax] * mu + e1[ax] * rho * cp + e2[ax] * rho * sp;
                    double y[16];
                    referenceSn3d(u, order, y);

                    const double w = muW * azStep * window;
                    for (unsigned a = 0; a < C; ++a)
                    {
                        for (unsigned b = 0; b < C; ++b)
                        {
                            H[(static_cast<size_t>(a) * C + b) * T + k] += w * y[a] * y[b];
                        }
                    }
                }
            }
        }
    }

    for (unsigned b = 0; b < C; ++b)
    {
        const double factor = (2.0 * static_cast<double>(refDegreeL(b)) + 1.0) / (4.0 * kPi);
        for (unsigned a = 0; a < C; ++a)
            for (unsigned k = 0; k < T; ++k)
                H[(static_cast<size_t>(a) * C + b) * T + k] *= factor;
    }
    return H;
}

double maxMatrixDifference(const std::vector<double>& A, const std::vector<double>& B)
{
    double m = 0.0;
    for (size_t i = 0; i < A.size(); ++i)
        m = std::max(m, std::fabs(A[i] - B[i]));
    return m;
}

// Deterministic, non-periodic-ish per-channel test signal (float, as it would
// live in a BFormat buffer).
float testSignal(unsigned channel, unsigned frame)
{
    const double t = static_cast<double>(frame) / 48000.0;
    const double ch = static_cast<double>(channel);
    double v = 0.32 * std::sin(2.0 * kPi * (103.0 + 31.0 * ch) * t + 0.7 * ch);
    v += 0.21 * std::sin(2.0 * kPi * (171.7 + 17.3 * ch) * t + 1.3 * ch);
    v += 0.11 * std::sin(2.0 * kPi * (287.3 + 11.7 * ch) * t + 2.1 * ch);
    // Deterministic LCG noise, decorrelated per channel.
    unsigned long long state = 0x9e3779b97f4a7c15ULL + static_cast<unsigned long long>(channel) * 0xbf58476d1ce4e5b9ULL
                              + static_cast<unsigned long long>(frame) * 0x94d049bb133111ebULL;
    state ^= state >> 30; state *= 0xbf58476d1ce4e5b9ULL; state ^= state >> 27;
    const double noise = static_cast<double>((state >> 11) & 0xffffff) / static_cast<double>(0x1000000) - 0.5;
    v += 0.08 * noise;
    return static_cast<float>(0.55 * v);
}

void fillBlock(spaudio::BFormat& bf, const std::vector<std::vector<float>>& x,
               unsigned pos, unsigned frames)
{
    const unsigned C = bf.GetChannelCount();
    for (unsigned c = 0; c < C; ++c)
    {
        float* dst = bf.GetChannelPointer(c);
        for (unsigned j = 0; j < frames; ++j)
            dst[j] = x[c][pos + j];
    }
}

void collectBlock(spaudio::BFormat& bf, std::vector<std::vector<float>>& y,
                  unsigned pos, unsigned frames)
{
    const unsigned C = bf.GetChannelCount();
    for (unsigned c = 0; c < C; ++c)
    {
        const float* src = bf.GetChannelPointer(c);
        for (unsigned j = 0; j < frames; ++j)
            y[c][pos + j] = src[j];
    }
}

// ---------------------------------------------------------------------------
// Reference streaming implementation of the fixed convolution + fade clock.
// ---------------------------------------------------------------------------
struct RefSwitch
{
    unsigned atFrame;
    const spaudio::AmbisonicTranslationKernel* kernel;
    unsigned fadeFrames;
};

void referenceStream(const std::vector<std::vector<float>>& x,
                    unsigned N, unsigned C, unsigned T,
                    const spaudio::AmbisonicTranslationKernel* initial,
                    const std::vector<RefSwitch>& switches,
                    std::vector<std::vector<double>>& y)
{
    y.assign(C, std::vector<double>(N, 0.0));
    const spaudio::AmbisonicTranslationKernel* current = initial;
    const spaudio::AmbisonicTranslationKernel* pending = nullptr;
    unsigned fadeTotal = 0;
    unsigned fadePos = 0;
    bool fading = false;

    for (unsigned n = 0; n < N; ++n)
    {
        for (size_t s = 0; s < switches.size(); ++s)
        {
            if (switches[s].atFrame != n) continue;
            const RefSwitch& sw = switches[s];
            if (sw.fadeFrames == 0)
            {
                current = sw.kernel;
                pending = nullptr;
                fading = false;
                fadeTotal = fadePos = 0;
            }
            else
            {
                pending = sw.kernel;
                fadeTotal = sw.fadeFrames;
                fadePos = 0;
                fading = true;
            }
        }

        auto convolve = [&](const spaudio::AmbisonicTranslationKernel* K, unsigned a) {
            double acc = 0.0;
            for (unsigned b = 0; b < C; ++b)
            {
                for (unsigned k = 0; k < T; ++k)
                {
                    if (n >= k)
                    {
                        const unsigned src = n - k;
                        if (src < N)
                            acc += K->GetCoefficient(a, b, k) * static_cast<double>(x[b][src]);
                    }
                }
            }
            return acc;
        };

        for (unsigned a = 0; a < C; ++a)
        {
            double value = convolve(current, a);
            if (fading && pending != nullptr)
            {
                const double w = std::min(1.0, static_cast<double>(fadePos + 1)
                                                  / static_cast<double>(fadeTotal));
                const double newValue = convolve(pending, a);
                value = (1.0 - w) * value + w * newValue;
            }
            y[a][n] = value;
        }

        if (fading)
        {
            ++fadePos;
            if (fadePos >= fadeTotal)
            {
                current = pending;
                pending = nullptr;
                fading = false;
                fadeTotal = fadePos = 0;
            }
        }
    }
}

double compareFloatOutput(const std::vector<std::vector<float>>& got,
                         const std::vector<std::vector<double>>& expected,
                         unsigned N)
{
    double m = 0.0;
    for (size_t c = 0; c < got.size(); ++c)
        for (unsigned n = 0; n < N; ++n)
            m = std::max(m, std::fabs(static_cast<double>(got[c][n]) - expected[c][n]));
    return m;
}

// Drive a translator over a master signal with a fixed block size and an
// optional list of kernel switches at cumulative frame boundaries. Returns the
// maximum PCM difference against the reference stream.
double driveAndCompare(unsigned order, unsigned sampleRate, double R,
                       unsigned maxBlock, unsigned blockSize,
                       const std::vector<std::vector<float>>& x, unsigned N,
                       const spaudio::AmbisonicTranslationKernel& initial,
                       const std::vector<RefSwitch>& switches,
                       bool inPlace)
{
    spaudio::AmbisonicTranslator translator;
    if (!translator.Configure(order, true, maxBlock, sampleRate, R))
    {
        std::printf("driveAndCompare: Configure failed\n");
        return 1e9;
    }
    if (!translator.ReplaceKernel(initial, 0))
    {
        std::printf("driveAndCompare: initial ReplaceKernel failed\n");
        return 1e9;
    }

    spaudio::BFormat inBF;
    spaudio::BFormat outBF;
    if (!inBF.Configure(order, true, maxBlock) || !outBF.Configure(order, true, maxBlock))
        return 1e9;

    std::vector<std::vector<float>> got((order + 1) * (order + 1), std::vector<float>(N, 0.0f));

    size_t switchCursor = 0;
    unsigned pos = 0;
    while (pos < N)
    {
        const unsigned b = std::min(blockSize, N - pos);
        fillBlock(inBF, x, pos, b);

        // Apply switches whose boundary is this block's start.
        while (switchCursor < switches.size() && switches[switchCursor].atFrame == pos)
        {
            const RefSwitch& sw = switches[switchCursor];
            if (!translator.ReplaceKernel(*sw.kernel, sw.fadeFrames))
            {
                std::printf("driveAndCompare: scheduled ReplaceKernel at %u failed\n", pos);
                return 1e9;
            }
            ++switchCursor;
        }

        if (inPlace)
        {
            translator.Process(&inBF, b);
            collectBlock(inBF, got, pos, b);
        }
        else
        {
            translator.Process(&inBF, &outBF, b);
            collectBlock(outBF, got, pos, b);
        }
        pos += b;
    }

    const unsigned C = (order + 1) * (order + 1);
    const unsigned T = initial.GetTapCount();
    std::vector<std::vector<double>> expected;
    referenceStream(x, N, C, T, &initial, switches, expected);
    return compareFloatOutput(got, expected, N);
}

// Build a multi-directional non-zero Ambisonic recording with production
// encoders: four sources at mutually non-collinear directions.
void buildRecording(spaudio::BFormat& recording, unsigned order, unsigned sampleRate,
                    unsigned frames)
{
    recording.Configure(order, true, frames);
    const struct SourceSpec { float azimuth; float elevation; double freq; float gain; } sources[] = {
        { 0.0f,              0.0f,        220.0, 0.30f }, // front
        { 1.5707963f,        0.0f,        330.0, 0.26f }, // left
        { -2.2f,             0.5f,        440.0, 0.22f }, // back-right/up
        { 2.0f,              0.9f,        550.0, 0.18f }  // upper-left
    };
    for (const SourceSpec& spec : sources)
    {
        std::vector<float> mono(frames);
        for (unsigned n = 0; n < frames; ++n)
        {
            const double t = static_cast<double>(n) / static_cast<double>(sampleRate);
            const double vibrato = 1.0 + 0.004 * std::sin(2.0 * kPi * 5.0 * t);
            mono[n] = spec.gain * static_cast<float>(
                std::sin(2.0 * kPi * spec.freq * vibrato * t)
                * (0.8 + 0.2 * std::sin(2.0 * kPi * 0.7 * t)));
        }
        spaudio::AmbisonicEncoder encoder;
        if (!encoder.Configure(order, true, sampleRate, 0.f))
            continue;
        spaudio::PolarPosition<float> position;
        position.azimuth = spec.azimuth;
        position.elevation = spec.elevation;
        position.distance = 1.0f;
        encoder.SetPosition(position);
        if (spec.freq == 220.0)
            encoder.Process(mono.data(), frames, &recording);
        else
            encoder.ProcessAccumul(mono.data(), frames, &recording);
    }
}

} // namespace

// ===========================================================================
// KERNEL group
// ===========================================================================

static int kernel_zero_identity_delay(void)
{
    const unsigned order = 3, sr = 48000;
    const double R = 0.2;
    const double zero[3] = { 0.0, 0.0, 0.0 };

    spaudio::AmbisonicTranslationKernel kernel;
    TASK_CHECK(spaudio::AmbisonicTranslationKernel::Prepare(order, sr, R, zero, kernel));
    TASK_CHECK(kernel.IsValid());
    const unsigned D = kernel.GetDelayFrames();
    TASK_CHECK(D == 29u); // ceil(48000*0.2/343)+1 = 29
    TASK_CHECK(kernel.GetTapCount() == 2 * D + 1);
    TASK_CHECK(kernel.GetChannelCount() == 16);

    // Exact identity matrix delayed by D, no normalization gain.
    double maxNonIdentity = 0.0;
    for (unsigned a = 0; a < 16; ++a)
    {
        for (unsigned b = 0; b < 16; ++b)
        {
            for (unsigned k = 0; k < 2 * D + 1; ++k)
            {
                const double v = kernel.GetCoefficient(a, b, k);
                const double expected = (a == b && k == D) ? 1.0 : 0.0;
                maxNonIdentity = std::max(maxNonIdentity, std::fabs(v - expected));
            }
        }
    }
    TASK_CHECK(maxNonIdentity == 0.0);

    // Signal-level: simultaneous per-channel impulses at frame 0 must come out
    // as exactly the same channels at frame D and nowhere else.
    spaudio::AmbisonicTranslator translator;
    TASK_CHECK(translator.Configure(order, true, 128, sr, R));
    TASK_CHECK(translator.GetDelayFrames() == D);
    TASK_CHECK(translator.ReplaceKernel(kernel, 0));

    spaudio::BFormat input;
    spaudio::BFormat output;
    TASK_CHECK(input.Configure(order, true, 128));
    TASK_CHECK(output.Configure(order, true, 128));
    for (unsigned c = 0; c < 16; ++c)
        input.GetChannelPointer(c)[0] = 1.0f;

    translator.Process(&input, &output, 128);

    for (unsigned a = 0; a < 16; ++a)
    {
        for (unsigned n = 0; n < 128; ++n)
        {
            const float expected = (n == D) ? 1.0f : 0.0f;
            TASK_CHECK(std::fabs(output.GetChannelPointer(a)[n] - expected) < 1e-7f);
        }
    }
    return 0;
}

static int kernel_axial_z_r1_analytic(void)
{
    const unsigned order = 3, sr = 48000;
    const double R = 0.2;
    // r = sr*|d|/343 = 1 with d along +Z (up).
    const double dz = kSoundSpeed / static_cast<double>(sr);
    const double d[3] = { 0.0, 0.0, dz };

    spaudio::AmbisonicTranslationKernel kernel;
    TASK_CHECK(spaudio::AmbisonicTranslationKernel::Prepare(order, sr, R, d, kernel));
    const unsigned D = kernel.GetDelayFrames();
    std::printf("axial r=1: D=%u\n", D);

    const double tol = 2e-6; // production quadrature is far tighter than this
    TASK_CHECK(std::fabs(kernel.GetCoefficient(0, 0, D - 1) - 0.25) < tol);
    TASK_CHECK(std::fabs(kernel.GetCoefficient(0, 0, D) - 0.5) < tol);
    TASK_CHECK(std::fabs(kernel.GetCoefficient(0, 0, D + 1) - 0.25) < tol);
    // Z is ACN channel 2; W is channel 0 (input order l_b = 0).
    TASK_CHECK(std::fabs(kernel.GetCoefficient(2, 0, D - 1) - (1.0 / 6.0)) < tol);
    TASK_CHECK(std::fabs(kernel.GetCoefficient(2, 0, D)) < 1e-9);
    TASK_CHECK(std::fabs(kernel.GetCoefficient(2, 0, D + 1) - (-1.0 / 6.0)) < tol);
    // Axial symmetry: X (ch3) and Y (ch1) must not couple from W.
    TASK_CHECK(std::fabs(kernel.GetCoefficient(1, 0, D - 1)) < tol);
    TASK_CHECK(std::fabs(kernel.GetCoefficient(1, 0, D)) < tol);
    TASK_CHECK(std::fabs(kernel.GetCoefficient(1, 0, D + 1)) < tol);
    TASK_CHECK(std::fabs(kernel.GetCoefficient(3, 0, D - 1)) < tol);
    TASK_CHECK(std::fabs(kernel.GetCoefficient(3, 0, D)) < tol);
    TASK_CHECK(std::fabs(kernel.GetCoefficient(3, 0, D + 1)) < tol);

    // End-to-end with a W impulse through the production processor.
    spaudio::AmbisonicTranslator translator;
    TASK_CHECK(translator.Configure(order, true, 64, sr, R));
    TASK_CHECK(translator.ReplaceKernel(kernel, 0));
    spaudio::BFormat input, output;
    TASK_CHECK(input.Configure(order, true, 64));
    TASK_CHECK(output.Configure(order, true, 64));
    input.GetChannelPointer(0)[0] = 1.0f;
    translator.Process(&input, &output, 64);

    const float ftol = 5e-6f;
    TASK_CHECK(std::fabs(output.GetChannelPointer(0)[D - 1] - 0.25f) < ftol);
    TASK_CHECK(std::fabs(output.GetChannelPointer(0)[D] - 0.5f) < ftol);
    TASK_CHECK(std::fabs(output.GetChannelPointer(0)[D + 1] - 0.25f) < ftol);
    TASK_CHECK(std::fabs(output.GetChannelPointer(2)[D - 1] - (1.0f / 6.0f)) < ftol);
    TASK_CHECK(std::fabs(output.GetChannelPointer(2)[D]) < 1e-6f);
    TASK_CHECK(std::fabs(output.GetChannelPointer(2)[D + 1] - (-1.0f / 6.0f)) < ftol);
    return 0;
}

static int kernel_reference_matrices(void)
{
    struct Case { unsigned order, sr; double R; double d[3]; };
    const Case cases[] = {
        { 2, 48000, 0.03, { 0.011, -0.006, 0.008 } },
        { 3, 48000, 0.05, { 0.013, -0.007, 0.009 } },
        { 3, 96000, 0.02, { 0.005, 0.003, -0.004 } },
    };

    for (const Case& tc : cases)
    {
        TASK_CHECK(std::sqrt(tc.d[0]*tc.d[0] + tc.d[1]*tc.d[1] + tc.d[2]*tc.d[2]) <= tc.R);

        spaudio::AmbisonicTranslationKernel production;
        TASK_CHECK(spaudio::AmbisonicTranslationKernel::Prepare(
            tc.order, tc.sr, tc.R, tc.d, production));

        // Converged independent reference (fine grid) and a coarser grid to
        // demonstrate convergence of the independent integration.
        std::vector<double> coarse = referenceKernelMatrix(tc.order, tc.sr, tc.R, tc.d, 16, 32);
        std::vector<double> fine = referenceKernelMatrix(tc.order, tc.sr, tc.R, tc.d, 48, 128);
        const double convergence = maxMatrixDifference(coarse, fine);
        std::printf("reference order=%u sr=%u D=%u convergence=%.3e\n",
                    tc.order, tc.sr, production.GetDelayFrames(), convergence);
        TASK_CHECK(convergence < 1e-6);

        const size_t expectedCount = static_cast<size_t>(production.GetChannelCount())
                                     * production.GetChannelCount()
                                     * production.GetTapCount();
        TASK_CHECK(fine.size() == expectedCount);

        double maxError = 0.0;
        for (unsigned a = 0; a < production.GetChannelCount(); ++a)
            for (unsigned b = 0; b < production.GetChannelCount(); ++b)
                for (unsigned k = 0; k < production.GetTapCount(); ++k)
                {
                    const double productionValue = production.GetCoefficient(a, b, k);
                    const double referenceValue =
                        fine[(static_cast<size_t>(a) * production.GetChannelCount() + b)
                             * production.GetTapCount() + k];
                    maxError = std::max(maxError, std::fabs(productionValue - referenceValue));
                }
        std::printf("production-vs-independent order=%u sr=%u max_abs_error=%.3e (limit 2e-5)\n",
                    tc.order, tc.sr, maxError);
        TASK_CHECK(maxError <= 2e-5);
    }
    return 0;
}

static int kernel_rejects_invalid(void)
{
    spaudio::AmbisonicTranslationKernel bad;
    const double goodD[3] = { 0.01, 0.0, 0.0 };

    // Non-finite displacements.
    const double nanD[3] = { std::numeric_limits<double>::quiet_NaN(), 0.0, 0.0 };
    const double infD[3] = { std::numeric_limits<double>::infinity(), 0.0, 0.0 };
    TASK_CHECK(!spaudio::AmbisonicTranslationKernel::Prepare(3, 48000, 0.05, nanD, bad));
    TASK_CHECK(!bad.IsValid());
    TASK_CHECK(!spaudio::AmbisonicTranslationKernel::Prepare(3, 48000, 0.05, infD, bad));
    TASK_CHECK(!bad.IsValid());

    // Displacement beyond R.
    const double tooFar[3] = { 0.06, 0.0, 0.0 };
    TASK_CHECK(!spaudio::AmbisonicTranslationKernel::Prepare(3, 48000, 0.05, tooFar, bad));
    TASK_CHECK(!bad.IsValid());

    // Bad order / sample rate / radius.
    TASK_CHECK(!spaudio::AmbisonicTranslationKernel::Prepare(4, 48000, 0.05, goodD, bad));
    TASK_CHECK(!spaudio::AmbisonicTranslationKernel::Prepare(3, 1000, 0.05, goodD, bad));
    TASK_CHECK(!spaudio::AmbisonicTranslationKernel::Prepare(3, 192000, 0.05, goodD, bad));
    TASK_CHECK(!spaudio::AmbisonicTranslationKernel::Prepare(3, 48000, 0.0, goodD, bad));
    TASK_CHECK(!spaudio::AmbisonicTranslationKernel::Prepare(3, 48000, -0.1, goodD, bad));
    TASK_CHECK(!bad.IsValid());

    // Processor rejects mismatched kernels and keeps running.
    spaudio::AmbisonicTranslator translator;
    TASK_CHECK(translator.Configure(3, true, 64, 48000, 0.05));
    spaudio::AmbisonicTranslationKernel kOrder2;
    spaudio::AmbisonicTranslationKernel kRate96;
    spaudio::AmbisonicTranslationKernel kOtherR;
    TASK_CHECK(spaudio::AmbisonicTranslationKernel::Prepare(2, 48000, 0.05, goodD, kOrder2));
    TASK_CHECK(spaudio::AmbisonicTranslationKernel::Prepare(3, 96000, 0.05, goodD, kRate96));
    TASK_CHECK(spaudio::AmbisonicTranslationKernel::Prepare(3, 48000, 0.2, goodD, kOtherR));
    TASK_CHECK(!translator.ReplaceKernel(kOrder2, 0));
    TASK_CHECK(!translator.ReplaceKernel(kRate96, 0));
    TASK_CHECK(!translator.ReplaceKernel(kOtherR, 0));
    TASK_CHECK(translator.HasKernel());

    // The built-in zero kernel still gives the configured D identity delay.
    spaudio::BFormat input, output;
    TASK_CHECK(input.Configure(3, true, 64));
    TASK_CHECK(output.Configure(3, true, 64));
    input.GetChannelPointer(0)[0] = 1.0f;
    translator.Process(&input, &output, 64);
    const unsigned D = translator.GetDelayFrames(); // R=0.05 -> D=8
    TASK_CHECK(D == 8u);
    TASK_CHECK(std::fabs(output.GetChannelPointer(0)[D] - 1.0f) < 1e-7f);
    TASK_CHECK(std::fabs(output.GetChannelPointer(0)[D - 1]) < 1e-7f);
    return 0;
}

// ===========================================================================
// SPATIAL group
// ===========================================================================

// Derive the rotated displacement vector Q*d induced by the library rotator
// convention: feed the SN3D direction vector of d_hat through a real
// AmbisonicRotator and read the rotated first-order (X,Y,Z) components.
static void deriveRotatedDisplacement(const spaudio::RotationOrientation& ori,
                                      unsigned order, unsigned sr, unsigned block,
                                      const double d[3], double dQ[3])
{
    const double len = std::sqrt(d[0]*d[0] + d[1]*d[1] + d[2]*d[2]);
    double dHat[3] = { d[0] / len, d[1] / len, d[2] / len };
    double y[16];
    referenceSn3d(dHat, order, y);

    spaudio::BFormat probe;
    probe.Configure(order, true, block);
    for (unsigned c = 0; c < (order + 1) * (order + 1); ++c)
        probe.GetChannelPointer(c)[0] = static_cast<float>(y[c]);

    spaudio::AmbisonicRotator rotator;
    rotator.Configure(order, true, block, sr, 0.f);
    rotator.SetOrientation(ori);
    rotator.Process(&probe, 1);

    // ACN first order: channel 1 = Y (left), 2 = Z (up), 3 = X (front).
    dQ[0] = len * probe.GetChannelPointer(3)[0];
    dQ[1] = len * probe.GetChannelPointer(1)[0];
    dQ[2] = len * probe.GetChannelPointer(2)[0];
}

static int spatial_yaw_covariance(void)
{
    const unsigned order = 3, sr = 48000, block = 64, N = 4096;
    const double R = 0.05;
    const double d[3] = { 0.03, 0.02, 0.01 };
    TASK_CHECK(std::sqrt(d[0]*d[0] + d[1]*d[1] + d[2]*d[2]) <= R);

    spaudio::RotationOrientation ori;
    ori.yaw = 0.7f;
    ori.pitch = 0.0f;
    ori.roll = 0.0f;
    double dQ[3];
    deriveRotatedDisplacement(ori, order, sr, block, d, dQ);
    std::printf("yaw covariance dQ=(%.6f, %.6f, %.6f)\n", dQ[0], dQ[1], dQ[2]);

    spaudio::AmbisonicTranslationKernel kD, kDQ;
    TASK_CHECK(spaudio::AmbisonicTranslationKernel::Prepare(order, sr, R, d, kD));
    TASK_CHECK(spaudio::AmbisonicTranslationKernel::Prepare(order, sr, R, dQ, kDQ));

    std::vector<std::vector<float>> signal(16, std::vector<float>(N));
    for (unsigned c = 0; c < 16; ++c)
        for (unsigned n = 0; n < N; ++n)
            signal[c][n] = testSignal(c, n);

    // Chain A: rotate the track first, then translate by the rotated vector Qd.
    spaudio::AmbisonicRotator rotA;
    TASK_CHECK(rotA.Configure(order, true, block, sr, 0.f));
    rotA.SetOrientation(ori);
    spaudio::AmbisonicTranslator trA;
    TASK_CHECK(trA.Configure(order, true, block, sr, R));
    TASK_CHECK(trA.ReplaceKernel(kDQ, 0));
    spaudio::BFormat bfA, bfAOut;
    TASK_CHECK(bfA.Configure(order, true, block));
    TASK_CHECK(bfAOut.Configure(order, true, block));
    std::vector<std::vector<float>> yA(16, std::vector<float>(N, 0.f));
    for (unsigned pos = 0; pos < N; pos += block)
    {
        fillBlock(bfA, signal, pos, block);
        rotA.Process(&bfA, block);
        trA.Process(&bfA, &bfAOut, block);
        collectBlock(bfAOut, yA, pos, block);
    }

    // Chain B: translate by d first, then rotate the track.
    spaudio::AmbisonicRotator rotB;
    TASK_CHECK(rotB.Configure(order, true, block, sr, 0.f));
    rotB.SetOrientation(ori);
    spaudio::AmbisonicTranslator trB;
    TASK_CHECK(trB.Configure(order, true, block, sr, R));
    TASK_CHECK(trB.ReplaceKernel(kD, 0));
    spaudio::BFormat bfB, bfBOut;
    TASK_CHECK(bfB.Configure(order, true, block));
    TASK_CHECK(bfBOut.Configure(order, true, block));
    std::vector<std::vector<float>> yB(16, std::vector<float>(N, 0.f));
    for (unsigned pos = 0; pos < N; pos += block)
    {
        fillBlock(bfB, signal, pos, block);
        trB.Process(&bfB, &bfBOut, block);
        rotB.Process(&bfBOut, block);
        collectBlock(bfBOut, yB, pos, block);
    }

    double covError = 0.0, energy = 0.0;
    for (unsigned c = 0; c < 16; ++c)
        for (unsigned n = 0; n < N; ++n)
        {
            covError = std::max(covError, static_cast<double>(std::fabs(yA[c][n] - yB[c][n])));
            energy = std::max(energy, static_cast<double>(std::fabs(yB[c][n])));
        }
    std::printf("yaw covariance max diff=%.3e signal peak=%.3f\n", covError, energy);
    TASK_CHECK(energy > 0.05f);
    TASK_CHECK(covError < 5e-4);

    // Negative control: rotating and then translating with the UNROTATED d is
    // generally not equal to translate-then-rotate for a non-axial d.
    spaudio::AmbisonicTranslator trC;
    TASK_CHECK(trC.Configure(order, true, block, sr, R));
    TASK_CHECK(trC.ReplaceKernel(kD, 0));
    spaudio::BFormat bfC, bfCOut;
    TASK_CHECK(bfC.Configure(order, true, block));
    TASK_CHECK(bfCOut.Configure(order, true, block));
    std::vector<std::vector<float>> yC(16, std::vector<float>(N, 0.f));
    for (unsigned pos = 0; pos < N; pos += block)
    {
        fillBlock(bfC, signal, pos, block);
        rotA.Process(&bfC, block); // same orientation as chain A
        trC.Process(&bfC, &bfCOut, block);
        collectBlock(bfCOut, yC, pos, block);
    }
    double naiveError = 0.0;
    for (unsigned c = 0; c < 16; ++c)
        for (unsigned n = 0; n < N; ++n)
            naiveError = std::max(naiveError, static_cast<double>(std::fabs(yC[c][n] - yB[c][n])));
    std::printf("naive unrotated-d ordering max diff=%.3e (must be large)\n", naiveError);
    TASK_CHECK(naiveError > 1e-3);

    // For a displacement along the yaw axis (+Z/up) the two orderings commute.
    const double dZ[3] = { 0.0, 0.0, 0.02 };
    spaudio::AmbisonicTranslationKernel kZ;
    TASK_CHECK(spaudio::AmbisonicTranslationKernel::Prepare(order, sr, R, dZ, kZ));
    double errZ1 = driveAndCompare(order, sr, R, block, block, signal, N, kZ,
                                   std::vector<RefSwitch>(), false);
    TASK_CHECK(errZ1 < 5e-5); // reference consistency of the Z kernel stream

    // Explicit order swap for the axial case.
    spaudio::AmbisonicTranslator trZ1;
    TASK_CHECK(trZ1.Configure(order, true, block, sr, R));
    TASK_CHECK(trZ1.ReplaceKernel(kZ, 0));
    spaudio::AmbisonicRotator rotZ;
    TASK_CHECK(rotZ.Configure(order, true, block, sr, 0.f));
    rotZ.SetOrientation(ori);
    spaudio::BFormat bfZ, bfZOut;
    TASK_CHECK(bfZ.Configure(order, true, block));
    TASK_CHECK(bfZOut.Configure(order, true, block));
    std::vector<std::vector<float>> yZ1(16, std::vector<float>(N, 0.f));
    std::vector<std::vector<float>> yZ2(16, std::vector<float>(N, 0.f));
    spaudio::BFormat bfZ2, bfZ2Out;
    TASK_CHECK(bfZ2.Configure(order, true, block));
    TASK_CHECK(bfZ2Out.Configure(order, true, block));
    spaudio::AmbisonicTranslator trZ2;
    TASK_CHECK(trZ2.Configure(order, true, block, sr, R));
    TASK_CHECK(trZ2.ReplaceKernel(kZ, 0));
    spaudio::AmbisonicRotator rotZ2;
    TASK_CHECK(rotZ2.Configure(order, true, block, sr, 0.f));
    rotZ2.SetOrientation(ori);
    for (unsigned pos = 0; pos < N; pos += block)
    {
        fillBlock(bfZ, signal, pos, block);
        rotZ.Process(&bfZ, block);
        trZ1.Process(&bfZ, &bfZOut, block);
        collectBlock(bfZOut, yZ1, pos, block);

        fillBlock(bfZ2, signal, pos, block);
        trZ2.Process(&bfZ2, &bfZ2Out, block);
        rotZ2.Process(&bfZ2Out, block);
        collectBlock(bfZ2Out, yZ2, pos, block);
    }
    double axialCommute = 0.0;
    for (unsigned c = 0; c < 16; ++c)
        for (unsigned n = 0; n < N; ++n)
            axialCommute = std::max(axialCommute, static_cast<double>(std::fabs(yZ1[c][n] - yZ2[c][n])));
    std::printf("axial-Z rotate/translate commute max diff=%.3e\n", axialCommute);
    TASK_CHECK(axialCommute < 5e-4);
    return 0;
}

static int spatial_combined_orientation_covariance(void)
{
    const unsigned order = 3, sr = 48000, block = 64, N = 2048;
    const double R = 0.06;
    const double d[3] = { 0.025, -0.018, 0.014 };

    spaudio::RotationOrientation ori;
    ori.yaw = 0.6f;
    ori.pitch = 0.35f;
    ori.roll = -0.25f;
    double dQ[3];
    deriveRotatedDisplacement(ori, order, sr, block, d, dQ);

    spaudio::AmbisonicTranslationKernel kD, kDQ;
    TASK_CHECK(spaudio::AmbisonicTranslationKernel::Prepare(order, sr, R, d, kD));
    TASK_CHECK(spaudio::AmbisonicTranslationKernel::Prepare(order, sr, R, dQ, kDQ));

    std::vector<std::vector<float>> signal(16, std::vector<float>(N));
    for (unsigned c = 0; c < 16; ++c)
        for (unsigned n = 0; n < N; ++n)
            signal[c][n] = testSignal(c + 3, n + 17);

    spaudio::AmbisonicRotator rotA, rotB;
    TASK_CHECK(rotA.Configure(order, true, block, sr, 0.f));
    TASK_CHECK(rotB.Configure(order, true, block, sr, 0.f));
    rotA.SetOrientation(ori);
    rotB.SetOrientation(ori);
    spaudio::AmbisonicTranslator trA, trB;
    TASK_CHECK(trA.Configure(order, true, block, sr, R));
    TASK_CHECK(trB.Configure(order, true, block, sr, R));
    TASK_CHECK(trA.ReplaceKernel(kDQ, 0));
    TASK_CHECK(trB.ReplaceKernel(kD, 0));

    spaudio::BFormat bfA, outA, bfB, outB;
    TASK_CHECK(bfA.Configure(order, true, block));
    TASK_CHECK(outA.Configure(order, true, block));
    TASK_CHECK(bfB.Configure(order, true, block));
    TASK_CHECK(outB.Configure(order, true, block));
    std::vector<std::vector<float>> yA(16, std::vector<float>(N, 0.f));
    std::vector<std::vector<float>> yB(16, std::vector<float>(N, 0.f));
    for (unsigned pos = 0; pos < N; pos += block)
    {
        fillBlock(bfA, signal, pos, block);
        rotA.Process(&bfA, block);
        trA.Process(&bfA, &outA, block);
        collectBlock(outA, yA, pos, block);

        fillBlock(bfB, signal, pos, block);
        trB.Process(&bfB, &outB, block);
        rotB.Process(&outB, block);
        collectBlock(outB, yB, pos, block);
    }
    double err = 0.0;
    for (unsigned c = 0; c < 16; ++c)
        for (unsigned n = 0; n < N; ++n)
            err = std::max(err, static_cast<double>(std::fabs(yA[c][n] - yB[c][n])));
    std::printf("combined-orientation covariance max diff=%.3e\n", err);
    TASK_CHECK(err < 5e-4);
    return 0;
}

// ===========================================================================
// HISTORY group
// ===========================================================================

static int history_block_sizes_and_ring(void)
{
    const unsigned order = 3, sr = 48000, maxBlock = 64, N = 220;
    const double R = 0.02; // D = 4, T = 9 -> ring wraps well within N
    const double d[3] = { 0.012, -0.008, 0.005 };

    spaudio::AmbisonicTranslationKernel kernel;
    TASK_CHECK(spaudio::AmbisonicTranslationKernel::Prepare(order, sr, R, d, kernel));
    const unsigned D = kernel.GetDelayFrames();
    TASK_CHECK(D == 4u);
    TASK_CHECK(kernel.GetTapCount() == 9u);

    const unsigned blockSizes[] = { 1, 7, 31, 64 };
    for (unsigned bs : blockSizes)
    {
        std::vector<std::vector<float>> x(16, std::vector<float>(N));
        for (unsigned c = 0; c < 16; ++c)
            for (unsigned n = 0; n < N; ++n)
                x[c][n] = testSignal(c, n);
        const double err = driveAndCompare(order, sr, R, maxBlock, bs, x, N,
                                           kernel, std::vector<RefSwitch>(), false);
        std::printf("block size %u: PCM max error vs reference = %.3e\n", bs, err);
        TASK_CHECK(err <= 5e-5);
    }

    // Late pulses after many ring wrap-around cycles; compare against the
    // kernel taps directly to prove the circular history survives wrapping.
    {
        std::vector<std::vector<float>> x(16, std::vector<float>(N, 0.0f));
        x[0][100] = 1.0f; // W pulse at frame 100 (100 mod 9 = 1)
        x[5][137] = 0.8f; // channel V? no: channel 5 = T; pulse at 137
        const double err = driveAndCompare(order, sr, R, maxBlock, 7, x, N,
                                           kernel, std::vector<RefSwitch>(), false);
        TASK_CHECK(err <= 5e-5);

        spaudio::AmbisonicTranslator tr;
        TASK_CHECK(tr.Configure(order, true, maxBlock, sr, R));
        TASK_CHECK(tr.ReplaceKernel(kernel, 0));
        spaudio::BFormat inBF, outBF;
        TASK_CHECK(inBF.Configure(order, true, maxBlock));
        TASK_CHECK(outBF.Configure(order, true, maxBlock));
        std::vector<std::vector<float>> y(16, std::vector<float>(N, 0.f));
        unsigned pos = 0;
        while (pos < N)
        {
            const unsigned b = std::min(7u, N - pos);
            fillBlock(inBF, x, pos, b);
            tr.Process(&inBF, &outBF, b);
            collectBlock(outBF, y, pos, b);
            pos += b;
        }
        // W pulse at p=100: y_a[100+k] = H[a][0][k].
        for (unsigned k = 0; k < 9; ++k)
        {
            const double expected = kernel.GetCoefficient(2, 0, k); // Z output
            TASK_CHECK(std::fabs(static_cast<double>(y[2][100 + k]) - expected) < 2e-5);
        }
        // Ch5 pulse at p=137: output channel 5 itself.
        for (unsigned k = 0; k < 9; ++k)
        {
            const double expected = 0.8 * kernel.GetCoefficient(5, 5, k);
            TASK_CHECK(std::fabs(static_cast<double>(y[5][137 + k]) - expected) < 2e-5);
        }
    }

    // In-place processing must match the separate input/output path.
    {
        std::vector<std::vector<float>> x(16, std::vector<float>(N));
        for (unsigned c = 0; c < 16; ++c)
            for (unsigned n = 0; n < N; ++n)
                x[c][n] = testSignal(c + 5, n + 3);
        const double errInPlace = driveAndCompare(order, sr, R, maxBlock, 31, x, N,
                                                  kernel, std::vector<RefSwitch>(), true);
        std::printf("in-place block 31: PCM max error = %.3e\n", errInPlace);
        TASK_CHECK(errInPlace <= 5e-5);
    }
    return 0;
}

static int history_distant_pulse_and_f0_switch(void)
{
    const unsigned order = 3, sr = 48000, maxBlock = 32, N = 160;
    const double R = 0.05; // D = 8, T = 17
    const double dA[3] = { 0.01, 0.0, 0.0 };
    const double dB[3] = { 0.0, 0.02, 0.0 };
    spaudio::AmbisonicTranslationKernel kA, kB;
    TASK_CHECK(spaudio::AmbisonicTranslationKernel::Prepare(order, sr, R, dA, kA));
    TASK_CHECK(spaudio::AmbisonicTranslationKernel::Prepare(order, sr, R, dB, kB));

    std::vector<std::vector<float>> x(16, std::vector<float>(N, 0.0f));
    for (unsigned c = 0; c < 16; ++c)
        for (unsigned n = 0; n < N; ++n)
            x[c][n] = 0.25f * testSignal(c, n);
    x[0][12] = 1.0f; // distant pulse long before the switch at frame 64

    std::vector<RefSwitch> switches;
    switches.push_back({ 64, &kB, 0 }); // F=0 immediate kernel swap

    const double err = driveAndCompare(order, sr, R, maxBlock, 16, x, N, kA, switches, false);
    std::printf("distant-pulse F=0 switch: PCM max error = %.3e\n", err);
    TASK_CHECK(err <= 5e-5);

    // The pulse response must have appeared before the switch.
    spaudio::AmbisonicTranslator tr;
    TASK_CHECK(tr.Configure(order, true, maxBlock, sr, R));
    TASK_CHECK(tr.ReplaceKernel(kA, 0));
    spaudio::BFormat inBF, outBF;
    TASK_CHECK(inBF.Configure(order, true, maxBlock));
    TASK_CHECK(outBF.Configure(order, true, maxBlock));
    std::vector<std::vector<float>> y(16, std::vector<float>(N, 0.f));
    unsigned pos = 0;
    bool switched = false;
    while (pos < N)
    {
        const unsigned b = std::min(16u, N - pos);
        fillBlock(inBF, x, pos, b);
        if (pos == 64)
        {
            TASK_CHECK(tr.ReplaceKernel(kB, 0));
            switched = true;
        }
        tr.Process(&inBF, &outBF, b);
        collectBlock(outBF, y, pos, b);
        pos += b;
    }
    TASK_CHECK(switched);
    double pulsePeak = 0.0;
    for (unsigned n = 12; n < 45; ++n)
        for (unsigned c = 0; c < 16; ++c)
            pulsePeak = std::max(pulsePeak, static_cast<double>(std::fabs(y[c][n])));
    TASK_CHECK(pulsePeak > 0.05);
    return 0;
}

static int history_fade_clock_and_rejection(void)
{
    const unsigned order = 3, sr = 48000, maxBlock = 64, N = 256;
    const double R = 0.05; // D = 8, T = 17
    const double dA[3] = { 0.01, 0.0, 0.0 };
    const double dB[3] = { 0.0, 0.02, 0.01 };
    const double dC[3] = { -0.015, 0.01, 0.0 };
    spaudio::AmbisonicTranslationKernel kA, kB, kC;
    TASK_CHECK(spaudio::AmbisonicTranslationKernel::Prepare(order, sr, R, dA, kA));
    TASK_CHECK(spaudio::AmbisonicTranslationKernel::Prepare(order, sr, R, dB, kB));
    TASK_CHECK(spaudio::AmbisonicTranslationKernel::Prepare(order, sr, R, dC, kC));

    std::vector<std::vector<float>> x(16, std::vector<float>(N));
    for (unsigned c = 0; c < 16; ++c)
        for (unsigned n = 0; n < N; ++n)
            x[c][n] = testSignal(c + 2, n + 11);

    // F=1: the very next frame is fully on the new kernel (weight 1).
    {
        std::vector<RefSwitch> sw;
        sw.push_back({ 32, &kB, 1 });
        const double err = driveAndCompare(order, sr, R, maxBlock, 32, x, N, kA, sw, false);
        std::printf("F=1 block32 fade: PCM max error = %.3e\n", err);
        TASK_CHECK(err <= 5e-5);
    }

    // F=31 inside one 31-frame block.
    {
        std::vector<RefSwitch> sw;
        sw.push_back({ 31, &kB, 31 });
        const double err = driveAndCompare(order, sr, R, maxBlock, 31, x, N, kA, sw, false);
        std::printf("F=31 block31 fade: PCM max error = %.3e\n", err);
        TASK_CHECK(err <= 5e-5);
    }

    // Cross-block fade F=10 with 7-frame blocks; a replacement during the fade
    // must fail and leave the A->B fade and its progress untouched.
    {
        spaudio::AmbisonicTranslator tr;
        TASK_CHECK(tr.Configure(order, true, maxBlock, sr, R));
        TASK_CHECK(tr.ReplaceKernel(kA, 0));
        spaudio::BFormat inBF, outBF;
        TASK_CHECK(inBF.Configure(order, true, maxBlock));
        TASK_CHECK(outBF.Configure(order, true, maxBlock));
        std::vector<std::vector<float>> got(16, std::vector<float>(N, 0.f));

        constexpr unsigned bs = 7;
        unsigned pos = 0;
        bool rejected = false;
        while (pos < N)
        {
            const unsigned b = std::min(bs, N - pos);
            fillBlock(inBF, x, pos, b);

            if (pos == 28)
                TASK_CHECK(tr.ReplaceKernel(kB, 10)); // start cross-block fade
            if (pos == 35)
            {
                // 7 frames of the 10-frame fade have rendered.
                TASK_CHECK(tr.IsFading());
                TASK_CHECK(tr.GetFadeFramesRemaining() == 3u);
                // Second replacement while fading -> failure, state preserved.
                TASK_CHECK(!tr.ReplaceKernel(kC, 4));
                TASK_CHECK(tr.IsFading());
                TASK_CHECK(tr.GetFadeFramesRemaining() == 3u);
                // A mismatched kernel is also rejected.
                spaudio::AmbisonicTranslationKernel kOrder2;
                const double tmpD[3] = { 0.01, 0, 0 };
                TASK_CHECK(spaudio::AmbisonicTranslationKernel::Prepare(2, sr, R, tmpD, kOrder2));
                TASK_CHECK(!tr.ReplaceKernel(kOrder2, 0));
                rejected = true;
            }

            // Empty call must not advance anything.
            if (pos == 42)
            {
                const unsigned remainingBefore = tr.GetFadeFramesRemaining();
                tr.Process(&inBF, &outBF, 0);
                TASK_CHECK(tr.GetFadeFramesRemaining() == remainingBefore);
            }

            tr.Process(&inBF, &outBF, b);
            collectBlock(outBF, got, pos, b);
            pos += b;
        }
        TASK_CHECK(rejected);
        TASK_CHECK(!tr.IsFading()); // fade completed during the stream

        std::vector<RefSwitch> sw;
        sw.push_back({ 28, &kB, 10 }); // no C event: rejected call had no effect
        std::vector<std::vector<double>> expected;
        referenceStream(x, N, 16, kA.GetTapCount(), &kA, sw, expected);
        const double err = compareFloatOutput(got, expected, N);
        std::printf("cross-block F=10 with rejected replacement: PCM max error = %.3e\n", err);
        TASK_CHECK(err <= 5e-5);

        // After the fade the processor is settled on kB; a later F=0 swap to kC
        // succeeds and streams match.
        TASK_CHECK(tr.ReplaceKernel(kC, 0));
        std::vector<std::vector<float>> tail(16, std::vector<float>(64, 0.f));
        for (unsigned c = 0; c < 16; ++c)
            for (unsigned n = 0; n < 64; ++n)
                tail[c][n] = testSignal(c + 9, n + 101);
        const double errC = driveAndCompare(order, sr, R, maxBlock, 16, tail, 64, kC,
                                            std::vector<RefSwitch>(), false);
        TASK_CHECK(errC <= 5e-5);
    }
    return 0;
}

static int history_reset_and_rejection_continue(void)
{
    const unsigned order = 3, sr = 48000, maxBlock = 32, N = 128;
    const double R = 0.03; // D = 6, T = 13
    const double dA[3] = { 0.01, 0.0, 0.0 };
    const double dB[3] = { 0.0, 0.015, 0.01 };
    spaudio::AmbisonicTranslationKernel kA, kB;
    TASK_CHECK(spaudio::AmbisonicTranslationKernel::Prepare(order, sr, R, dA, kA));
    TASK_CHECK(spaudio::AmbisonicTranslationKernel::Prepare(order, sr, R, dB, kB));

    std::vector<std::vector<float>> x(16, std::vector<float>(N));
    for (unsigned c = 0; c < 16; ++c)
        for (unsigned n = 0; n < N; ++n)
            x[c][n] = testSignal(c, n);

    spaudio::AmbisonicTranslator tr;
    TASK_CHECK(tr.Configure(order, true, maxBlock, sr, R));
    TASK_CHECK(tr.ReplaceKernel(kA, 0));
    spaudio::BFormat inBF, outBF;
    TASK_CHECK(inBF.Configure(order, true, maxBlock));
    TASK_CHECK(outBF.Configure(order, true, maxBlock));

    unsigned pos = 0;
    while (pos < 32) // feed two blocks (frames 0..31) with kA
    {
        const unsigned b = 16;
        fillBlock(inBF, x, pos, b);
        tr.Process(&inBF, &outBF, b);
        pos += b;
    }
    // Start a long fade A->B at frame 32, render one block (32..47), then
    // Reset in the middle of the fade.
    TASK_CHECK(tr.ReplaceKernel(kB, 24));
    fillBlock(inBF, x, 32, 16);
    tr.Process(&inBF, &outBF, 16);
    TASK_CHECK(tr.IsFading());
    TASK_CHECK(tr.GetFadeFramesRemaining() == 8u); // 24 - 16
    tr.Reset();
    TASK_CHECK(!tr.IsFading());
    TASK_CHECK(tr.GetFadeFramesRemaining() == 0u);
    // Configuration and final target displacement retained.
    TASK_CHECK(tr.GetOrder() == 3);
    TASK_CHECK(tr.GetChannelCount() == 16);
    TASK_CHECK(tr.GetSampleRate() == sr);
    TASK_CHECK(tr.GetMaxBlockSize() == maxBlock);
    TASK_CHECK(std::fabs(tr.GetMaxRadius() - R) < 1e-12);
    TASK_CHECK(tr.GetDelayFrames() == 6u);

    // After Reset the history starts at zero and the active kernel is kB;
    // the impulse at fresh frame 0 therefore appears as the raw kernel taps.
    std::vector<std::vector<float>> fresh(16, std::vector<float>(32, 0.0f));
    fresh[0][0] = 1.0f; // W impulse at the new frame 0
    std::vector<std::vector<float>> got(16, std::vector<float>(32, 0.f));
    fillBlock(inBF, fresh, 0, 32);
    tr.Process(&inBF, &outBF, 32);
    collectBlock(outBF, got, 0, 32);
    for (unsigned k = 0; k < 13; ++k)
    {
        TASK_CHECK(std::fabs(static_cast<double>(got[2][k]) - kB.GetCoefficient(2, 0, k)) < 2e-5);
        TASK_CHECK(std::fabs(static_cast<double>(got[0][k]) - kB.GetCoefficient(0, 0, k)) < 2e-5);
    }
    return 0;
}

static int history_zero_tail_flush(void)
{
    const unsigned order = 3, sr = 48000, maxBlock = 64;
    const double R = 0.05; // D = 8, T = 17, 2D = 16
    const double d[3] = { R, 0.0, 0.0 }; // displacement exactly at R
    spaudio::AmbisonicTranslationKernel kernel;
    TASK_CHECK(spaudio::AmbisonicTranslationKernel::Prepare(order, sr, R, d, kernel));
    const unsigned D = kernel.GetDelayFrames();
    TASK_CHECK(D == 8u);
    const unsigned tailFrames = 2 * D; // caller-supplied zero tail

    const unsigned signalFrames = 64; // one full block
    const unsigned N = signalFrames + tailFrames; // 80
    std::vector<std::vector<float>> x(16, std::vector<float>(N, 0.0f));
    x[0][signalFrames - 1] = 1.0f; // pulse at the last signal frame

    spaudio::AmbisonicTranslator tr;
    TASK_CHECK(tr.Configure(order, true, maxBlock, sr, R));
    TASK_CHECK(tr.ReplaceKernel(kernel, 0));
    spaudio::BFormat inBF, outBF;
    TASK_CHECK(inBF.Configure(order, true, maxBlock));
    TASK_CHECK(outBF.Configure(order, true, maxBlock));
    std::vector<std::vector<float>> got(16, std::vector<float>(N, 0.f));

    // Signal block.
    fillBlock(inBF, x, 0, signalFrames);
    tr.Process(&inBF, &outBF, signalFrames);
    collectBlock(outBF, got, 0, signalFrames);

    // Exactly 2D zero input frames to flush the FIR tail.
    for (unsigned t = 0; t < tailFrames; )
    {
        const unsigned b = std::min(maxBlock, tailFrames - t);
        for (unsigned c = 0; c < 16; ++c)
            for (unsigned j = 0; j < b; ++j)
                inBF.GetChannelPointer(c)[j] = 0.0f;
        tr.Process(&inBF, &outBF, b);
        collectBlock(outBF, got, signalFrames + t, b);
        t += b;
    }

    std::vector<std::vector<double>> expected;
    referenceStream(x, N, 16, kernel.GetTapCount(), &kernel,
                    std::vector<RefSwitch>(), expected);
    const double err = compareFloatOutput(got, expected, N);
    std::printf("zero-tail flush: N=%u PCM max error = %.3e\n", N, err);
    TASK_CHECK(err <= 5e-5);

    // The tail must carry the late part of the pulse response (history end not
    // dropped).
    double tailPeak = 0.0;
    for (unsigned n = signalFrames; n < N; ++n)
        for (unsigned c = 0; c < 16; ++c)
            tailPeak = std::max(tailPeak, static_cast<double>(std::fabs(got[c][n])));
    std::printf("zero-tail late response peak=%.3e\n", tailPeak);
    TASK_CHECK(tailPeak > 1e-3f);
    return 0;
}

// ===========================================================================
// RENDER group
// ===========================================================================

static int render_translator_decoder_stereo(void)
{
    const unsigned order = 3, sr = 48000, block = 512;
    const unsigned recordingFrames = 49152; // 96 blocks of 512
    const double R = 0.1; // D = 15, T = 31

    spaudio::BFormat recording;
    buildRecording(recording, order, sr, recordingFrames);

    auto renderStereo = [&](const double d[3], std::vector<float>& left,
                            std::vector<float>& right, unsigned& frameCount) -> bool {
        spaudio::AmbisonicTranslationKernel kernel;
        if (!spaudio::AmbisonicTranslationKernel::Prepare(order, sr, R, d, kernel))
            return false;
        const unsigned D = kernel.GetDelayFrames();
        const unsigned flushBlocks = (2 * D + block - 1) / block;
        const unsigned streamFrames = recordingFrames + flushBlocks * block;
        frameCount = streamFrames;

        spaudio::AmbisonicTranslator translator;
        if (!translator.Configure(order, true, block, sr, R)) return false;
        if (!translator.ReplaceKernel(kernel, 0)) return false;

        spaudio::AmbisonicDecoder decoder;
        if (!decoder.Configure(order, true, block, sr,
                               spaudio::Amblib_SpeakerSetUps::kAmblib_Stereo))
            return false;
        if (decoder.GetSpeakerCount() != 2u)
            return false;

        spaudio::BFormat inBF, trOut;
        if (!inBF.Configure(order, true, block)) return false;
        if (!trOut.Configure(order, true, block)) return false;

        left.assign(streamFrames, 0.0f);
        right.assign(streamFrames, 0.0f);

        const unsigned totalBlocks = streamFrames / block;
        for (unsigned bi = 0; bi < totalBlocks; ++bi)
        {
            const unsigned pos = bi * block;
            if (pos < recordingFrames)
            {
                for (unsigned c = 0; c < 16; ++c)
                {
                    const float* src = recording.GetChannelPointer(c);
                    float* dstCh = inBF.GetChannelPointer(c);
                    for (unsigned j = 0; j < block; ++j)
                        dstCh[j] = src[pos + j];
                }
            }
            else
            {
                for (unsigned c = 0; c < 16; ++c)
                    std::memset(inBF.GetChannelPointer(c), 0, block * sizeof(float));
            }
            translator.Process(&inBF, &trOut, block);
            float* decDst[2] = { left.data() + pos, right.data() + pos };
            decoder.Process(&trOut, block, decDst);
        }
        return true;
    };

    const double dZero[3] = { 0.0, 0.0, 0.0 };
    const double dLateral[3] = { 0.0, 0.06, 0.0 };          // sideways (+Y = left)
    const double dDiagonal[3] = { 0.03, 0.04, 0.02 };       // non-collinear with lateral/front

    std::vector<float> l0, r0, lL, rL, lD, rD;
    unsigned f0 = 0, fL = 0, fD = 0;
    TASK_CHECK(renderStereo(dZero, l0, r0, f0));
    TASK_CHECK(renderStereo(dLateral, lL, rL, fL));
    TASK_CHECK(renderStereo(dDiagonal, lD, rD, fD));
    TASK_CHECK(f0 == fL && fL == fD);
    TASK_CHECK(f0 > 0);
    std::printf("render stereo frames=%u\n", f0);

    auto peakAndRms = [](const std::vector<float>& p, double& peak, double& rms) -> bool {
        double sumSq = 0.0;
        peak = 0.0;
        bool finite = true;
        for (float v : p)
        {
            if (!std::isfinite(static_cast<double>(v))) finite = false;
            peak = std::max(peak, std::fabs(static_cast<double>(v)));
            sumSq += static_cast<double>(v) * v;
        }
        rms = std::sqrt(sumSq / static_cast<double>(p.size()));
        return finite;
    };
    double p0l, r0l, p0r, r0r, pLl, rLl, pLr, rLr, pDl, rDl, pDr, rDr;
    TASK_CHECK(peakAndRms(l0, p0l, r0l));
    TASK_CHECK(peakAndRms(r0, p0r, r0r));
    TASK_CHECK(peakAndRms(lL, pLl, rLl));
    TASK_CHECK(peakAndRms(rL, pLr, rLr));
    TASK_CHECK(peakAndRms(lD, pDl, rDl));
    TASK_CHECK(peakAndRms(rD, pDr, rDr));
    std::printf("stereo peaks zero L/R=%.3f/%.3f lateral L/R=%.3f/%.3f diag L/R=%.3f/%.3f\n",
                p0l, p0r, pLl, pLr, pDl, pDr);
    TASK_CHECK(p0l > 1e-3 && p0r > 1e-3);
    TASK_CHECK(pLl > 1e-3 && pLr > 1e-3);
    TASK_CHECK(pDl > 1e-3 && pDr > 1e-3);
    TASK_CHECK(r0l > 1e-4 && r0r > 1e-4);

    // The translation must actually change the decoded stereo PCM.
    double diffLateral = 0.0, diffDiag = 0.0;
    for (unsigned n = 0; n < f0; ++n)
    {
        diffLateral = std::max(diffLateral, static_cast<double>(std::fabs(lL[n] - l0[n])));
        diffLateral = std::max(diffLateral, static_cast<double>(std::fabs(rL[n] - r0[n])));
        diffDiag = std::max(diffDiag, static_cast<double>(std::fabs(lD[n] - l0[n])));
        diffDiag = std::max(diffDiag, static_cast<double>(std::fabs(rD[n] - r0[n])));
    }
    std::printf("decoded PCM change lateral=%.3e diagonal=%.3e\n", diffLateral, diffDiag);
    TASK_CHECK(diffLateral > 1e-4);
    TASK_CHECK(diffDiag > 1e-4);
    return 0;
}

// ===========================================================================
// Task case registration
// ===========================================================================

const struct task_case task_cases[] = {
    { "kernel",   "zero_identity_delay",        kernel_zero_identity_delay },
    { "kernel",   "axial_z_r1_analytic",        kernel_axial_z_r1_analytic },
    { "kernel",   "reference_full_matrices",     kernel_reference_matrices },
    { "kernel",   "invalid_rejection",          kernel_rejects_invalid },

    { "spatial",  "yaw_covariance_and_negative", spatial_yaw_covariance },
    { "spatial",  "combined_orientation_covariance", spatial_combined_orientation_covariance },

    { "history",  "block_sizes_ring_inplace",   history_block_sizes_and_ring },
    { "history",  "distant_pulse_f0_switch",    history_distant_pulse_and_f0_switch },
    { "history",  "fade_clock_rejection",        history_fade_clock_and_rejection },
    { "history",  "reset_retain_target",         history_reset_and_rejection_continue },
    { "history",  "zero_tail_flush",             history_zero_tail_flush },

    { "render",   "translator_decoder_stereo",   render_translator_decoder_stereo },
};

const size_t task_case_count = sizeof(task_cases) / sizeof(task_cases[0]);
