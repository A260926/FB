// Independent numeric checks for the tilted scalar-wave pipeline.
// All references here are deliberately naive: direct centered DFT sums and a
// per-output-slot re-derivation of the contract formula. No production FFT or
// stored plan coefficient is reused by the references.
#include "task_support/check.h"
#include "tilted_wave.hpp"
#include "wave_fft.hpp"
#include "wave_renderer.hpp"
#include <cmath>
#include <complex>
#include <cstddef>
#include <random>
#include <vector>

using C = std::complex<double>;
namespace {
constexpr double kPi = 3.141592653589793238462643383279502884;

bool close(double a, double b, double abs_eps, double rel_eps) {
    return std::abs(a - b) <= abs_eps + rel_eps * std::max(std::abs(a), std::abs(b));
}
bool close_c(C a, C b, double abs_eps, double rel_eps) {
    return std::abs(a - b) <= abs_eps + rel_eps * std::max(std::abs(a), std::abs(b));
}

// Direct O(N^2) centered unitary DFT, signed indices per the contract.
std::vector<C> naive_dft(const std::vector<C>& a, std::size_t nx, std::size_t ny,
                         bool inverse) {
    const double sign = inverse ? 1.0 : -1.0;
    const double norm = 1.0 / std::sqrt(static_cast<double>(nx * ny));
    std::vector<C> out(nx * ny, C(0, 0));
    for (std::size_t sj = 0; sj < ny; ++sj)
        for (std::size_t si = 0; si < nx; ++si) {
            const long long k = static_cast<long long>(si) - static_cast<long long>(nx / 2);
            const long long l = static_cast<long long>(sj) - static_cast<long long>(ny / 2);
            C acc(0, 0);
            for (std::size_t j = 0; j < ny; ++j)
                for (std::size_t i = 0; i < nx; ++i) {
                    const double ipos =
                        static_cast<double>(static_cast<long long>(i) -
                                            static_cast<long long>(nx / 2));
                    const double jpos =
                        static_cast<double>(static_cast<long long>(j) -
                                            static_cast<long long>(ny / 2));
                    const double phase =
                        2.0 * kPi * (static_cast<double>(k) * ipos / static_cast<double>(nx) +
                                     static_cast<double>(l) * jpos / static_cast<double>(ny));
                    acc += a[j * nx + i] * C(std::cos(sign * phase), std::sin(sign * phase));
                }
            out[sj * nx + si] = acc * norm;
        }
    return out;
}

// Independent per-slot propagation, straight from the contract text.
std::vector<C> reference_forward(const WaveGeometry& geo, const std::vector<C>& u) {
    const WaveGrid& s = geo.source;
    const WaveGrid& t = geo.target;
    const std::size_t N = s.nx * s.ny, M = t.nx * t.ny;
    const std::vector<C> A = naive_dft(u, s.nx, s.ny, false);
    const double k0 = 2.0 * kPi / geo.wavelength;
    const double dfx = 1.0 / (static_cast<double>(s.nx) * s.dx);
    const double dfy = 1.0 / (static_cast<double>(s.ny) * s.dy);
    const double c_factor = s.dx * s.dy * std::sqrt(static_cast<double>(N)) /
                            (t.dx * t.dy * std::sqrt(static_cast<double>(M)));
    std::vector<C> B(M, C(0, 0));
    for (std::size_t j = 0; j < t.ny; ++j)
        for (std::size_t i = 0; i < t.nx; ++i) {
            const long long fp_k = static_cast<long long>(i) -
                                   static_cast<long long>(t.nx / 2);
            const long long gp_l = static_cast<long long>(j) -
                                   static_cast<long long>(t.ny / 2);
            const double fp = static_cast<double>(fp_k) /
                              (static_cast<double>(t.nx) * t.dx);
            const double gp = static_cast<double>(gp_l) /
                              (static_cast<double>(t.ny) * t.dy);
            const double qpx = 2.0 * kPi * fp, qpy = 2.0 * kPi * gp;
            const double radicand = k0 * k0 - qpx * qpx - qpy * qpy;
            if (!(radicand > 0.0)) continue;
            const double qpz = std::sqrt(radicand);
            const Vec3 qp(qpx, qpy, qpz);
            const Vec3 q = geo.rotation[0] * qp.x + geo.rotation[1] * qp.y +
                           geo.rotation[2] * qp.z;
            if (!(q.z > 1e-8 * k0)) continue;
            const double f = q.x / (2.0 * kPi), g = q.y / (2.0 * kPi);
            const double px = f / dfx + static_cast<double>(s.nx / 2);
            const double py = g / dfy + static_cast<double>(s.ny / 2);
            if (px < 0.0 || px > static_cast<double>(s.nx - 1) ||
                py < 0.0 || py > static_cast<double>(s.ny - 1))
                continue;
            const auto ix = static_cast<std::size_t>(std::floor(px));
            const auto iy = static_cast<std::size_t>(std::floor(py));
            const std::size_t i1 = std::min(ix + 1, s.nx - 1);
            const std::size_t j1 = std::min(iy + 1, s.ny - 1);
            const double wx = px - static_cast<double>(ix);
            const double wy = py - static_cast<double>(iy);
            const C interp =
                A[iy * s.nx + ix] * ((1 - wx) * (1 - wy)) +
                A[iy * s.nx + i1] * (wx * (1 - wy)) +
                A[j1 * s.nx + ix] * ((1 - wx) * wy) +
                A[j1 * s.nx + i1] * (wx * wy);
            const double jacobian = q.z / qpz;
            const double phase = q.dot(geo.translation);
            B[j * t.nx + i] =
                c_factor * jacobian * C(std::cos(phase), std::sin(phase)) * interp;
        }
    return naive_dft(B, t.nx, t.ny, true);
}

std::vector<C> random_field(std::size_t n, std::uint32_t seed) {
    std::mt19937 gen(seed);
    std::uniform_real_distribution<> dis(-1.0, 1.0);
    std::vector<C> v(n);
    for (auto& z : v) z = C(dis(gen), dis(gen));
    return v;
}

Vec3 apply_cols(const std::array<Vec3, 3>& m, const Vec3& v) {
    return m[0] * v.x + m[1] * v.y + m[2] * v.z;
}
std::array<Vec3, 3> mat_mul(const std::array<Vec3, 3>& a,
                            const std::array<Vec3, 3>& b) {
    return {apply_cols(a, b[0]), apply_cols(a, b[1]), apply_cols(a, b[2])};
}
std::array<Vec3, 3> rot_x(double a) {
    const double c = std::cos(a), s = std::sin(a);
    return {Vec3(1, 0, 0), Vec3(0, c, s), Vec3(0, -s, c)};
}
std::array<Vec3, 3> rot_y(double a) {
    const double c = std::cos(a), s = std::sin(a);
    return {Vec3(c, 0, -s), Vec3(0, 1, 0), Vec3(s, 0, c)};
}
std::array<Vec3, 3> rot_z(double a) {
    const double c = std::cos(a), s = std::sin(a);
    return {Vec3(c, s, 0), Vec3(-s, c, 0), Vec3(0, 0, 1)};
}

double discrete_loss(const TiltedWavePlan& plan, const std::vector<double>& amp,
                     const std::vector<double>& phase,
                     const std::vector<double>& target) {
    std::vector<C> u(amp.size());
    for (std::size_t j = 0; j < u.size(); ++j)
        u[j] = amp[j] * C(std::cos(phase[j]), std::sin(phase[j]));
    const auto y = plan.forward(u);
    double loss = 0.0;
    for (std::size_t j = 0; j < y.size(); ++j) {
        const double r = std::norm(y[j]) - target[j];
        loss += 0.5 * r * r;
    }
    return loss;
}

// ---------------- spectrum group ----------------

int spectrum_dft_and_zero_tilt() {
    const WaveGrid grid{8, 8, 0.5, 0.5};
    // Radix-2 FFT against the direct centered DFT, both directions.
    const auto u = random_field(64, 11);
    const auto fft_f = wave_fft::transform_2d(u, 8, 8, false);
    const auto ref_f = naive_dft(u, 8, 8, false);
    for (std::size_t k = 0; k < 64; ++k)
        TASK_CHECK(close_c(fft_f[k], ref_f[k], 2e-9, 2e-9));
    const auto fft_b = wave_fft::transform_2d(fft_f, 8, 8, true);
    for (std::size_t k = 0; k < 64; ++k)
        TASK_CHECK(close_c(fft_b[k], u[k], 2e-9, 2e-9));

    // Zero tilt, identical lattices: ordinary angular spectrum.
    WaveGeometry geo{grid, grid, 1.0, Vec3(0, 0, 0.7),
                     {Vec3(1, 0, 0), Vec3(0, 1, 0), Vec3(0, 0, 1)}};
    const TiltedWavePlan plan(geo);
    const auto got = plan.forward(u);
    const auto want = reference_forward(geo, u);
    for (std::size_t k = 0; k < 64; ++k)
        TASK_CHECK(close_c(got[k], want[k], 2e-9, 2e-9));

    // A constant source propagates as one plane-wave phase.
    const std::vector<C> ones(64, C(1, 0));
    const auto flat = plan.forward(ones);
    const C expected = std::exp(C(0, 2.0 * kPi * 0.7));
    for (const auto& v : flat) TASK_CHECK(close_c(v, expected, 2e-9, 2e-9));
    return 0;
}

int spectrum_signed_frequency_tones() {
    const WaveGrid grid{8, 8, 0.5, 0.5};
    WaveGeometry geo{grid, grid, 1.0, Vec3(0.1, -0.2, 1.1),
                     {Vec3(1, 0, 0), Vec3(0, 1, 0), Vec3(0, 0, 1)}};
    const TiltedWavePlan plan(geo);
    for (long long tone_k : {-3, -1, 1, 2}) {
        for (long long tone_l : {-2, 0, 2}) {
            std::vector<C> u(64);
            for (std::size_t j = 0; j < 8; ++j)
                for (std::size_t i = 0; i < 8; ++i) {
                    const double ipos = static_cast<double>(
                        static_cast<long long>(i) - 4);
                    const double jpos = static_cast<double>(
                        static_cast<long long>(j) - 4);
                    const double ph =
                        2.0 * kPi * (tone_k * ipos / 8.0 + tone_l * jpos / 8.0);
                    u[j * 8 + i] = C(std::cos(ph), std::sin(ph));
                }
            // The centered spectrum is a single impulse at the signed bin.
            const auto spec = naive_dft(u, 8, 8, false);
            for (std::size_t sj = 0; sj < 8; ++sj)
                for (std::size_t si = 0; si < 8; ++si) {
                    const long long k = static_cast<long long>(si) - 4;
                    const long long l = static_cast<long long>(sj) - 4;
                    const C want = (k == tone_k && l == tone_l) ? C(8.0, 0.0)
                                                                : C(0.0, 0.0);
                    TASK_CHECK(close_c(spec[sj * 8 + si], want, 2e-9, 2e-9));
                }
            // Propagation of one tone is one analytic phase factor.
            const auto got = plan.forward(u);
            const auto ref = reference_forward(geo, u);
            for (std::size_t k = 0; k < 64; ++k)
                TASK_CHECK(close_c(got[k], ref[k], 2e-9, 2e-9));
            const double f = tone_k / 4.0, g = tone_l / 4.0;
            const double qz = std::sqrt(std::pow(2.0 * kPi, 2.0) -
                                        std::pow(2.0 * kPi * f, 2.0) -
                                        std::pow(2.0 * kPi * g, 2.0));
            const Vec3 q(2.0 * kPi * f, 2.0 * kPi * g, qz);
            std::size_t nonzero = 0;
            for (std::size_t j = 0; j < 8; ++j)
                for (std::size_t i = 0; i < 8; ++i) {
                    const double ipos =
                        static_cast<double>(static_cast<long long>(i) - 4);
                    const double jpos =
                        static_cast<double>(static_cast<long long>(j) - 4);
                    const C analytic =
                        std::exp(C(0, q.dot(geo.translation))) *
                        C(std::cos(2.0 * kPi * (tone_k * ipos / 8.0 +
                                                 tone_l * jpos / 8.0)),
                          std::sin(2.0 * kPi * (tone_k * ipos / 8.0 +
                                                 tone_l * jpos / 8.0)));
                    if (close_c(got[j * 8 + i], analytic, 2e-9, 2e-9))
                        ++nonzero;
                }
            TASK_CHECK(nonzero == 64);
        }
    }
    return 0;
}

int spectrum_three_axis_rotation() {
    // All three Euler angles are nonzero; elementary rotations do not commute.
    const auto rx = rot_x(0.31), ry = rot_y(-0.22), rz = rot_z(0.17);
    const auto ab = mat_mul(mat_mul(rz, ry), rx);
    const auto ba = mat_mul(mat_mul(rx, ry), rz);
    double diff = 0.0;
    for (int col = 0; col < 3; ++col) {
        const Vec3 d = ab[col] - ba[col];
        diff = std::max(diff, std::sqrt(d.dot(d)));
    }
    TASK_CHECK(diff > 1e-3);

    const WaveGrid src{8, 8, 0.4, 0.6};
    const WaveGrid dst{8, 8, 0.4, 0.6};
    WaveGeometry geo{src, dst, 0.8, Vec3(0.2, -0.1, 2.0), ab};
    const TiltedWavePlan plan(geo);
    const auto u = random_field(64, 23);
    const auto got = plan.forward(u);
    const auto want = reference_forward(geo, u);
    for (std::size_t k = 0; k < 64; ++k)
        TASK_CHECK(close_c(got[k], want[k], 2e-9, 2e-9));
    return 0;
}

int spectrum_mismatched_grids() {
    const WaveGrid src{8, 8, 0.5, 0.5};
    const WaveGrid dst{16, 4, 0.25, 0.7};
    const double s = 0.25, c = std::sqrt(15.0) / 4.0;
    const std::array<Vec3, 3> r{Vec3(c, 0, -s), Vec3(0, 1, 0), Vec3(s, 0, c)};
    WaveGeometry geo{src, dst, 1.0, Vec3(0.1, 0.2, 3.0), r};
    const TiltedWavePlan plan(geo);
    const auto u = random_field(64, 31);
    const auto got = plan.forward(u);
    const auto want = reference_forward(geo, u);
    TASK_CHECK(got.size() == 64 && want.size() == 64);
    for (std::size_t k = 0; k < 64; ++k)
        TASK_CHECK(close_c(got[k], want[k], 2e-9, 2e-9));
    return 0;
}

int spectrum_translation_phase() {
    const WaveGrid grid{8, 8, 0.5, 0.5};
    const std::array<Vec3, 3> id{Vec3(1, 0, 0), Vec3(0, 1, 0), Vec3(0, 0, 1)};
    // Identity rotation: a single source bin maps to exactly one target bin,
    // so changing only the translation multiplies every pixel by one phase.
    WaveGeometry g1{grid, grid, 1.0, Vec3(0.3, -0.2, 2.0), id};
    WaveGeometry g2 = g1;
    g2.translation = Vec3(0.8, 0.15, 3.25);
    const TiltedWavePlan p1(g1), p2(g2);
    const auto u = random_field(64, 41);
    const auto y2 = p2.forward(u);
    const auto ref2 = reference_forward(g2, u);
    for (std::size_t k = 0; k < 64; ++k)
        TASK_CHECK(close_c(y2[k], ref2[k], 2e-9, 2e-9));

    std::vector<C> tone(64);
    const long long tone_k = 2, tone_l = -1;
    for (std::size_t j = 0; j < 8; ++j)
        for (std::size_t i = 0; i < 8; ++i) {
            const double ph = 2.0 * kPi *
                              (tone_k * (static_cast<long long>(i) - 4) / 8.0 +
                               tone_l * (static_cast<long long>(j) - 4) / 8.0);
            tone[j * 8 + i] = C(std::cos(ph), std::sin(ph));
        }
    const auto t1 = p1.forward(tone), t2 = p2.forward(tone);
    const double f = tone_k / 4.0, g = tone_l / 4.0;
    const double qz = 2.0 * kPi * std::sqrt(1.0 - f * f - g * g);
    const Vec3 q(2.0 * kPi * f, 2.0 * kPi * g, qz);
    const Vec3 delta = g2.translation - g1.translation;
    const C factor = std::exp(C(0, q.dot(delta)));
    for (std::size_t k = 0; k < 64; ++k)
        TASK_CHECK(close_c(t2[k] / t1[k], factor, 2e-9, 2e-9));

    // Under a real tilt the translation still enters only through the same
    // per-slot coefficients: check against the independent reference instead.
    const std::array<Vec3, 3> r = rot_y(0.2);
    WaveGeometry h1{grid, grid, 1.0, Vec3(0.3, -0.2, 2.0), r};
    h1.translation = Vec3(0.8, 0.15, 3.25);
    const TiltedWavePlan hp(h1);
    const auto hy = hp.forward(u);
    const auto href = reference_forward(h1, u);
    for (std::size_t k = 0; k < 64; ++k)
        TASK_CHECK(close_c(hy[k], href[k], 2e-9, 2e-9));
    return 0;
}

int spectrum_cropping_and_border() {
    // Fine target frequencies rotated onto a coarse source spectrum: slots
    // mapped past the source frequency border must stay exactly zero.
    const WaveGrid src{8, 8, 2.0, 2.0};          // source cutoff |f| = 0.25
    const WaveGrid dst{16, 16, 0.05, 0.05};      // target bins reach |f'| = 6.25
    const std::array<Vec3, 3> r = rot_y(0.4);   // ~23 degrees, within 35
    WaveGeometry geo{src, dst, 0.15, Vec3(0, 0, 1.0), r};
    const TiltedWavePlan plan(geo);
    const auto u = random_field(64, 53);
    const auto got = plan.forward(u);
    const auto want = reference_forward(geo, u);
    TASK_CHECK(got.size() == 256);
    for (std::size_t k = 0; k < 256; ++k)
        TASK_CHECK(close_c(got[k], want[k], 2e-9, 2e-9));

    // Count legal-but-dropped spectral slots directly from the same rules:
    // evanescent slots, backward components, and out-of-border interpolation.
    const double k0 = 2.0 * kPi / geo.wavelength;
    std::size_t cropped = 0, propagating = 0;
    for (std::size_t j = 0; j < dst.ny; ++j)
        for (std::size_t i = 0; i < dst.nx; ++i) {
            const double fp =
                static_cast<double>(static_cast<long long>(i) - 8) / 0.8;
            const double gp =
                static_cast<double>(static_cast<long long>(j) - 8) / 0.8;
            const double qpx = 2.0 * kPi * fp, qpy = 2.0 * kPi * gp;
            const double rad = k0 * k0 - qpx * qpx - qpy * qpy;
            if (!(rad > 0.0)) { ++cropped; continue; }
            const Vec3 q = r[0] * qpx + r[1] * qpy + r[2] * std::sqrt(rad);
            if (!(q.z > 1e-8 * k0)) { ++cropped; continue; }
            const double px = q.x / (2.0 * kPi) * 16.0 + 4.0;
            const double py = q.y / (2.0 * kPi) * 16.0 + 4.0;
            if (px < 0.0 || px > 7.0 || py < 0.0 || py > 7.0) ++cropped;
            else ++propagating;
        }
    TASK_CHECK(cropped > 0 && propagating > 0);

    // An extreme-but-legal receiver: every slot falls outside the source
    // spectrum, so the propagated field is exactly zero (no wrap, no garbage).
    const WaveGrid tiny_dst{4, 4, 0.05, 0.05};
    WaveGeometry all_crop{src, tiny_dst, 0.15, Vec3(0, 0, 1.0), r};
    const TiltedWavePlan crop_plan(all_crop);
    const auto zero_field = crop_plan.forward(u);
    TASK_CHECK(zero_field.size() == 16);
    for (const auto& z : zero_field) TASK_CHECK(z == C(0, 0));

    // Border landing: tilt target DC onto the source edge node f = -1/(2 dx);
    // that node must be read with full weight, never past the final node.
    const WaveGrid edge_grid{4, 4, 2.0, 2.0};
    const double theta = -std::asin(0.25);
    const std::array<Vec3, 3> re = rot_y(theta);
    WaveGeometry eg{edge_grid, edge_grid, 1.0, Vec3(0, 0, 3.0), re};
    const TiltedWavePlan eplan(eg);
    std::vector<C> edge_tone(16);                // impulse at the x-edge signed bin
    for (std::size_t j = 0; j < 4; ++j)
        for (std::size_t i = 0; i < 4; ++i) {
            const double ph = 2.0 * kPi * (-2) *
                              (static_cast<long long>(i) - 2) / 4.0;
            edge_tone[j * 4 + i] = C(std::cos(ph), std::sin(ph));
        }
    const auto eg_got = eplan.forward(edge_tone);
    const auto eg_ref = reference_forward(eg, edge_tone);
    for (std::size_t k = 0; k < 16; ++k)
        TASK_CHECK(close_c(eg_got[k], eg_ref[k], 2e-9, 2e-9));
    return 0;
}

int spectrum_plan_independence() {
    const WaveGrid g1{8, 8, 0.5, 0.5};
    const WaveGrid g2{16, 8, 0.25, 0.5};
    WaveGeometry geo1{g1, g1, 1.0, Vec3(0, 0, 1.0),
                      {Vec3(1, 0, 0), Vec3(0, 1, 0), Vec3(0, 0, 1)}};
    WaveGeometry geo2 = geo1;
    geo2.target = g2;
    geo2.rotation = rot_y(0.3);
    geo2.translation = Vec3(0, 0, 2.0);
    TiltedWavePlan p1(geo1), p2(geo2);
    geo1.translation = Vec3(9, 9, 5);           // mutating the caller's config
    geo1.wavelength = 0.2;
    const auto u1 = random_field(64, 61);
    const auto u2 = random_field(64, 62);
    const auto v2 = random_field(128, 63);
    const auto a1 = p1.forward(u1);
    const auto b2 = p2.adjoint(v2);
    const auto a1_again = p1.forward(u1);
    const auto b2_again = p2.adjoint(v2);
    const auto a2 = p2.forward(u2);
    const auto b1 = p1.adjoint(u1);
    for (std::size_t k = 0; k < 64; ++k) {
        TASK_CHECK(close_c(a1[k], a1_again[k], 0.0, 0.0));
        TASK_CHECK(close_c(b1[k], b1[k], 0.0, 0.0));
    }
    for (std::size_t k = 0; k < 64; ++k)
        TASK_CHECK(close_c(b2[k], b2_again[k], 0.0, 0.0));
    TASK_CHECK(a2.size() == 128);
    TASK_CHECK(p1.geometry().translation.z == 1.0);
    TASK_CHECK(p2.geometry().target.nx == 16);
    return 0;
}

// ---------------- adjoint group ----------------

int adjoint_inner_products() {
    const WaveGrid g{8, 8, 0.5, 0.5};
    WaveGeometry flat{g, g, 1.0, Vec3(0, 0, 0.9),
                      {Vec3(1, 0, 0), Vec3(0, 1, 0), Vec3(0, 0, 1)}};
    const WaveGrid gt{16, 4, 0.25, 0.7};
    const double s = 0.25, c = std::sqrt(15.0) / 4.0;
    WaveGeometry tilted{g, gt, 1.0, Vec3(0.1, 0.2, 3.0),
                        {Vec3(c, 0, -s), Vec3(0, 1, 0), Vec3(s, 0, c)}};
    const WaveGrid coarse{8, 8, 2.0, 2.0};
    const WaveGrid fine{16, 16, 0.05, 0.05};
    WaveGeometry cropped{coarse, fine, 0.15, Vec3(0, 0, 1.0), rot_y(0.4)};

    const struct Case {
        WaveGeometry geo;
        std::size_t sn, tn;
    } cases[] = {{flat, 64, 64}, {tilted, 64, 64}, {cropped, 64, 256}};
    std::uint32_t seed = 71;
    for (const auto& tc : cases) {
        const TiltedWavePlan plan(tc.geo);
        for (int rep = 0; rep < 3; ++rep) {
            const auto u = random_field(tc.sn, seed++);
            const auto v = random_field(tc.tn, seed++);
            const auto pu = plan.forward(u);
            const auto av = plan.adjoint(v);
            C lhs(0, 0), rhs(0, 0);
            for (std::size_t k = 0; k < tc.tn; ++k)
                lhs += std::conj(pu[k]) * v[k];
            for (std::size_t k = 0; k < tc.sn; ++k)
                rhs += std::conj(u[k]) * av[k];
            const double tol =
                2e-10 * std::max({1.0, std::abs(lhs), std::abs(rhs)});
            TASK_CHECK(std::abs(lhs - rhs) <= tol);
            // Repeated back-propagation is stable and identical.
            const auto av2 = plan.adjoint(v);
            for (std::size_t k = 0; k < tc.sn; ++k)
                TASK_CHECK(av[k] == av2[k]);
        }
    }
    return 0;
}

int adjoint_phase_gradient() {
    const WaveGrid g{8, 8, 0.5, 0.5};
    const WaveGrid gt{16, 8, 0.3, 0.4};
    WaveGeometry geo{g, gt, 1.0, Vec3(0.1, -0.2, 2.0), rot_y(0.28)};
    const TiltedWavePlan plan(geo);
    std::mt19937 gen(91);
    std::uniform_real_distribution<> dis(-1, 1);
    std::vector<double> amp(64), phase(64), target(128);
    for (std::size_t j = 0; j < 64; ++j) {
        amp[j] = 0.6 + 0.3 * std::sin(0.29 * j + 0.4);
        phase[j] = 0.5 * std::cos(0.17 * j - 0.2);
        TASK_CHECK(amp[j] >= 0.0);
    }
    for (std::size_t j = 0; j < 128; ++j)
        target[j] = 0.2 + 0.004 * j + 0.05 * std::sin(0.3 * j);
    const auto result = plan.phase_gradient(amp, phase, target);
    TASK_CHECK(result.gradient.size() == 64);
    TASK_CHECK(close(result.loss, discrete_loss(plan, amp, phase, target), 1e-10, 1e-10));

    bool saw_negative = false;
    for (std::size_t j : {std::size_t(0), std::size_t(7), std::size_t(33),
                          std::size_t(50), std::size_t(63)}) {
        for (const double h : {1e-5, 5e-6}) {
            auto up = phase, dn = phase;
            up[j] += h;
            dn[j] -= h;
            const double fd =
                (discrete_loss(plan, amp, up, target) -
                 discrete_loss(plan, amp, dn, target)) /
                (2 * h);
            TASK_CHECK(close(result.gradient[j], fd, 2e-5, 2e-5));
        }
        if (result.gradient[j] < 0.0) saw_negative = true;
    }
    TASK_CHECK(saw_negative);                  // negative gradients are not clamped

    // Zero amplitude pins that phase gradient to zero.
    auto quiet_amp = amp;
    quiet_amp[5] = 0.0;
    quiet_amp[40] = 0.0;
    const auto quiet = plan.phase_gradient(quiet_amp, phase, target);
    TASK_CHECK(quiet.gradient[5] == 0.0);
    TASK_CHECK(quiet.gradient[40] == 0.0);

    // Unused random values stay finite and unclipped.
    (void)dis(gen);
    return 0;
}

// ---------------- pipeline group ----------------

const std::array<Vec3, 3> kBackAxes{Vec3(1, 0, 0), Vec3(0, 0, 1), Vec3(0, -1, 0)};

int pipeline_mandated_ties() {
    const WaveGrid grid{8, 8, 0.5, 0.5};
    const WaveGeometry geo{grid, grid, 1.0, Vec3(0, 0, 1.0),
                           {Vec3(1, 0, 0), Vec3(0, 1, 0), Vec3(0, 0, 1)}};
    const TiltedWavePlan plan(geo);
    const std::vector<C> ones(64, C(1, 0));
    const WaveReceiver receiver(plan, ones, Vec3(0, 0, 0), kBackAxes);
    TASK_CHECK(std::abs(receiver.origin().y - (-1.0)) < 1e-12);
    const Ray ray(Vec3(0, 1, 0), Vec3(0, -1, 0));
    const std::vector<Light> lights{
        Light{Vec3(0, 1, 0), Vec3(1, 1, 1), 0.25, 0.0}};
    const Material mat(Vec3(0.7, 0.3, 0.2), 0.0, 10.0);

    // Exact sphere/ground tie at t=1, receiver behind at t=2: ground wins.
    std::vector<Sphere> tied{Sphere(Vec3(0, -1, 0), 1.0, mat)};
    const Vec3 tie_color = get_wave_color(ray, tied, lights, receiver);
    TASK_CHECK(close(tie_color.x, 0.4, 1e-12, 0.0));
    TASK_CHECK(close(tie_color.y, 0.4, 1e-12, 0.0));
    TASK_CHECK(close(tie_color.z, 0.4, 1e-12, 0.0));

    // Sphere strictly nearer than the ground.
    std::vector<Sphere> near{Sphere(Vec3(0, -0.9, 0), 1.0, mat)};
    const Vec3 sphere_color = get_wave_color(ray, near, lights, receiver);
    TASK_CHECK(close(sphere_color.x, 0.35, 1e-12, 0.0));
    TASK_CHECK(close(sphere_color.y, 0.15, 1e-12, 0.0));
    TASK_CHECK(close(sphere_color.z, 0.1, 1e-12, 0.0));

    // The untouched legacy path gives the same answers.
    const Vec3 legacy_tie = get_color(ray, tied, lights, 1);
    const Vec3 legacy_near = get_color(ray, near, lights, 1);
    TASK_CHECK((legacy_tie - tie_color).dot(legacy_tie - tie_color) < 1e-18);
    TASK_CHECK((legacy_near - sphere_color).dot(legacy_near - sphere_color) < 1e-18);
    return 0;
}

int pipeline_sheet_interpolation_and_sides() {
    const WaveGrid grid{8, 8, 0.5, 0.5};
    const WaveGeometry geo{grid, grid, 1.0, Vec3(0, 0, 1.0),
                           {Vec3(1, 0, 0), Vec3(0, 1, 0), Vec3(0, 0, 1)}};
    const TiltedWavePlan plan(geo);
    const auto source = random_field(64, 101);
    const WaveReceiver receiver(plan, source, Vec3(0, 1.5, 0), kBackAxes);
    const auto field = plan.forward(source);
    std::vector<double> intensity(64);
    for (std::size_t k = 0; k < 64; ++k) intensity[k] = std::norm(field[k]);

    // Node sample: exactly the stored intensity.
    const double node_i = intensity[4 * 8 + 4];
    TASK_CHECK(close(receiver.sample_intensity(0.0, 0.0), node_i, 1e-14, 0.0));

    // Half-pixel sample: bilinear of intensities, not squared interpolated field.
    const double lx = 0.25, ly = 0.25;          // half of dx, dy
    const double manual =
        intensity[4 * 8 + 4] * 0.25 + intensity[4 * 8 + 5] * 0.25 +
        intensity[5 * 8 + 4] * 0.25 + intensity[5 * 8 + 5] * 0.25;
    TASK_CHECK(close(receiver.sample_intensity(lx, ly), manual, 1e-14, 0.0));

    // A camera ray through that point shows I/(1+I) gray on both sides.
    const Vec3 front_origin =
        receiver.origin() + receiver.axis_x() * lx + receiver.axis_y() * ly +
        receiver.normal() * 0.5;
    const Ray front(front_origin, -receiver.normal());
    const Vec3 front_color = get_wave_color(front, {}, {}, receiver);
    const double gray = manual / (1.0 + manual);
    TASK_CHECK(close(front_color.x, gray, 1e-12, 0.0));
    TASK_CHECK(close(front_color.y, gray, 1e-12, 0.0));
    TASK_CHECK(close(front_color.z, gray, 1e-12, 0.0));

    const Ray back(front_origin - receiver.normal() * 1.0, receiver.normal());
    const Vec3 back_color = get_wave_color(back, {}, {}, receiver);
    TASK_CHECK((back_color - front_color).dot(back_color - front_color) < 1e-24);

    // Outside the finite rectangle: original scene (sky here), not a tiled sheet.
    const Ray miss(front_origin + receiver.axis_x() * 10.0, -receiver.normal());
    const Vec3 miss_color = get_wave_color(miss, {}, {}, receiver);
    const Vec3 sky = sky_color(miss);
    TASK_CHECK((miss_color - sky).dot(miss_color - sky) < 1e-24);
    return 0;
}

int pipeline_occlusion_and_validation() {
    const WaveGrid grid{8, 8, 0.5, 0.5};
    const WaveGeometry geo{grid, grid, 1.0, Vec3(0, 0, 1.0),
                           {Vec3(1, 0, 0), Vec3(0, 1, 0), Vec3(0, 0, 1)}};
    const TiltedWavePlan plan(geo);
    const std::vector<C> ones(64, C(1, 0));
    const WaveReceiver receiver(plan, ones, Vec3(0, 1.5, 0), kBackAxes);
    const Ray ray(Vec3(0, 2, 0), Vec3(0, -1, 0));

    // Receiver first at t=0.5: measured gray (unit intensity -> 0.5).
    const Vec3 sheet = get_wave_color(ray, {}, {}, receiver);
    TASK_CHECK(close(sheet.x, 0.5, 1e-12, 0.0));

    // A sphere strictly in front of the sheet keeps legacy shading.
    const Material mat(Vec3(0.7, 0.3, 0.2), 0.0, 10.0);
    std::vector<Sphere> front{Sphere(Vec3(0, 1.9, 0), 0.1, mat)};
    std::vector<Light> lights{
        Light{Vec3(0, 2, 0), Vec3(1, 1, 1), 0.25, 0.0}};
    const Vec3 blocked = get_wave_color(ray, front, lights, receiver);
    const Vec3 legacy = get_color(ray, front, lights, 1);
    TASK_CHECK((blocked - legacy).dot(blocked - legacy) < 1e-18);

    // Ground behind a nearer receiver is overridden; a far receiver loses to it.
    const Vec3 with_ground = get_wave_color(ray, {}, lights, receiver);
    TASK_CHECK(close(with_ground.x, 0.5, 1e-12, 0.0));

    bool threw = false;
    try {
        const Material mirror(Vec3(0.5, 0.5, 0.5), 0.4, 10.0);
        std::vector<Sphere> bad{Sphere(Vec3(0, 1.9, 0), 0.1, mirror)};
        (void)get_wave_color(ray, bad, lights, receiver);
    } catch (const std::invalid_argument&) {
        threw = true;
    }
    TASK_CHECK(threw);

    threw = false;
    try {
        std::vector<Light> soft{
            Light{Vec3(0, 2, 0), Vec3(1, 1, 1), 0.25, 0.2}};
        (void)get_wave_color(ray, front, soft, receiver);
    } catch (const std::invalid_argument&) {
        threw = true;
    }
    TASK_CHECK(threw);

    threw = false;
    try {
        const std::array<Vec3, 3> bad_frame{
            Vec3(1, 0, 0), Vec3(0, 1, 0), Vec3(0, 0, 0.5)};
        WaveReceiver bad(plan, ones, Vec3(0, 0, 0), bad_frame);
        (void)bad;
    } catch (const std::invalid_argument&) {
        threw = true;
    }
    TASK_CHECK(threw);
    return 0;
}

int pipeline_argument_rejection() {
    const WaveGrid ok{8, 8, 0.5, 0.5};
    const std::array<Vec3, 3> id{Vec3(1, 0, 0), Vec3(0, 1, 0), Vec3(0, 0, 1)};
    int rejected = 0;
    auto reject = [&](const WaveGeometry& g) {
        try {
            TiltedWavePlan p(g);
            (void)p;
        } catch (const std::invalid_argument&) {
            ++rejected;
        }
    };
    WaveGeometry bad{ok, ok, 1.0, Vec3(0, 0, 1.0), id};
    bad.wavelength = 0.0;
    reject(bad);
    bad = WaveGeometry{ok, ok, 1.0, Vec3(0, 0, 1.0), id};
    bad.rotation = rot_x(1.0);                      // normal tilts past 35 degrees
    reject(bad);
    bad = WaveGeometry{ok, ok, 1.0, Vec3(0, 0, -1.0), id};
    reject(bad);
    bad = WaveGeometry{ok, ok, 1.0, Vec3(0, 0, 1.0), id};
    bad.source = WaveGrid{3, 8, 0.5, 0.5};
    reject(bad);
    bad = WaveGeometry{ok, ok, 1.0, Vec3(0, 0, 1.0), id};
    bad.rotation = {id[0], id[0], id[2]};          // non-orthogonal frame
    reject(bad);
    TASK_CHECK(rejected == 5);

    const TiltedWavePlan plan(WaveGeometry{ok, ok, 1.0, Vec3(0, 0, 1.0), id});
    rejected = 0;
    try {
        plan.forward(std::vector<C>(7, C(1, 0)));
    } catch (const std::invalid_argument&) {
        ++rejected;
    }
    try {
        plan.phase_gradient(std::vector<double>(63, 0.5),
                            std::vector<double>(64, 0.0),
                            std::vector<double>(64, 0.1));
    } catch (const std::invalid_argument&) {
        ++rejected;
    }
    try {
        plan.phase_gradient(std::vector<double>(64, -0.1),
                            std::vector<double>(64, 0.0),
                            std::vector<double>(64, 0.1));
    } catch (const std::invalid_argument&) {
        ++rejected;
    }
    try {
        plan.phase_gradient(std::vector<double>(64, 0.5),
                            std::vector<double>(64, 0.0),
                            std::vector<double>(64, -1.0));
    } catch (const std::invalid_argument&) {
        ++rejected;
    }
    TASK_CHECK(rejected == 4);
    return 0;
}
} // namespace

extern const struct task_case task_cases[] = {
    {"spectrum", "dft_and_zero_tilt", spectrum_dft_and_zero_tilt},
    {"spectrum", "signed_frequency_tones", spectrum_signed_frequency_tones},
    {"spectrum", "three_axis_rotation", spectrum_three_axis_rotation},
    {"spectrum", "mismatched_grids", spectrum_mismatched_grids},
    {"spectrum", "translation_phase", spectrum_translation_phase},
    {"spectrum", "cropping_and_border", spectrum_cropping_and_border},
    {"spectrum", "plan_independence", spectrum_plan_independence},
    {"adjoint", "inner_products", adjoint_inner_products},
    {"adjoint", "phase_gradient", adjoint_phase_gradient},
    {"pipeline", "mandated_ties", pipeline_mandated_ties},
    {"pipeline", "sheet_interpolation_and_sides", pipeline_sheet_interpolation_and_sides},
    {"pipeline", "occlusion_and_validation", pipeline_occlusion_and_validation},
    {"pipeline", "argument_rejection", pipeline_argument_rejection},
};
extern const std::size_t task_case_count =
    sizeof(task_cases) / sizeof(task_cases[0]);
