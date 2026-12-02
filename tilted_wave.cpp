#include "tilted_wave.hpp"
#include "wave_fft.hpp"
#include <algorithm>
#include <cmath>
#include <limits>

namespace {
constexpr double kPi = 3.141592653589793238462643383279502884;
constexpr double kTol = 1e-10;

bool finite_vec(const Vec3& v) {
    return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
}

bool pow2_grid(std::size_t n) {
    return n >= 4 && n <= 256 && (n & (n - 1)) == 0;
}

bool finite_complex(std::complex<double> c) {
    return std::isfinite(c.real()) && std::isfinite(c.imag());
}

void check_grid(const WaveGrid& grid) {
    if (!pow2_grid(grid.nx) || !pow2_grid(grid.ny))
        throw std::invalid_argument("TiltedWavePlan: grid axes must be powers of two in [4,256]");
    for (double pitch : {grid.dx, grid.dy})
        if (!std::isfinite(pitch) || pitch < 1e-4 || pitch > 10.0)
            throw std::invalid_argument("TiltedWavePlan: grid pitch must be finite in [1e-4,10]");
}
} // namespace

TiltedWavePlan::TiltedWavePlan(const WaveGeometry& geometry) : geometry_(geometry) {
    check_grid(geometry_.source);
    check_grid(geometry_.target);
    if (!std::isfinite(geometry_.wavelength) || geometry_.wavelength < 1e-4 ||
        geometry_.wavelength > 10.0)
        throw std::invalid_argument("TiltedWavePlan: wavelength must be finite in [1e-4,10]");
    if (!finite_vec(geometry_.translation))
        throw std::invalid_argument("TiltedWavePlan: non-finite translation");
    if (std::abs(geometry_.translation.x) > 100.0 ||
        std::abs(geometry_.translation.y) > 100.0 ||
        std::abs(geometry_.translation.z) > 100.0)
        throw std::invalid_argument("TiltedWavePlan: translation components must be within +/-100");
    if (!(geometry_.translation.z > 0.0))
        throw std::invalid_argument("TiltedWavePlan: translation.z must be positive");

    // Right-handed orthonormal receiver basis, expressed in the source frame.
    const auto& r = geometry_.rotation;
    for (const auto& axis : r)
        if (!finite_vec(axis))
            throw std::invalid_argument("TiltedWavePlan: non-finite rotation axis");
    for (int a = 0; a < 3; ++a) {
        if (std::abs(r[a].dot(r[a]) - 1.0) > kTol)
            throw std::invalid_argument("TiltedWavePlan: rotation axis is not unit length");
        for (int b = a + 1; b < 3; ++b)
            if (std::abs(r[a].dot(r[b])) > kTol)
                throw std::invalid_argument("TiltedWavePlan: rotation axes are not orthogonal");
    }
    const Vec3 crossed = r[0].cross(r[1]);
    if (std::abs(crossed.x - r[2].x) > kTol || std::abs(crossed.y - r[2].y) > kTol ||
        std::abs(crossed.z - r[2].z) > kTol)
        throw std::invalid_argument("TiltedWavePlan: rotation is not right-handed");
    const double cos35 = std::cos(35.0 * kPi / 180.0);
    if (r[2].z < cos35 - kTol)
        throw std::invalid_argument("TiltedWavePlan: receiver normal tilts more than 35 degrees");

    const WaveGrid& src = geometry_.source;
    const WaveGrid& dst = geometry_.target;
    source_count_ = src.nx * src.ny;
    target_count_ = dst.nx * dst.ny;

    // Every receiver sample must sit at a strictly positive source-frame z.
    for (std::size_t j = 0; j < dst.ny; ++j)
        for (std::size_t i = 0; i < dst.nx; ++i) {
            const double xp = static_cast<double>(static_cast<long long>(i) -
                                                  static_cast<long long>(dst.nx / 2)) * dst.dx;
            const double yp = static_cast<double>(static_cast<long long>(j) -
                                                  static_cast<long long>(dst.ny / 2)) * dst.dy;
            const Vec3 p = geometry_.translation + r[0] * xp + r[1] * yp;
            if (!(p.z > 0.0))
                throw std::invalid_argument("TiltedWavePlan: receiver sample outside the forward half-space");
        }

    // Fixed per-slot spectral map: masks and coefficients depend only on geometry.
    slots_.resize(target_count_);
    const double k0 = 2.0 * kPi / geometry_.wavelength;
    const double c_factor = src.dx * src.dy * std::sqrt(static_cast<double>(source_count_)) /
                            (dst.dx * dst.dy * std::sqrt(static_cast<double>(target_count_)));
    const double df_x = 1.0 / (static_cast<double>(src.nx) * src.dx);
    const double df_y = 1.0 / (static_cast<double>(src.ny) * src.dy);

    for (std::size_t j = 0; j < dst.ny; ++j) {
        const double gp = static_cast<double>(static_cast<long long>(j) -
                                              static_cast<long long>(dst.ny / 2)) /
                          (static_cast<double>(dst.ny) * dst.dy);
        for (std::size_t i = 0; i < dst.nx; ++i) {
            Slot& slot = slots_[j * dst.nx + i];
            slot.active = false;
            const double fp = static_cast<double>(static_cast<long long>(i) -
                                                  static_cast<long long>(dst.nx / 2)) /
                              (static_cast<double>(dst.nx) * dst.dx);
            const double qpx = 2.0 * kPi * fp;
            const double qpy = 2.0 * kPi * gp;
            const double radicand = k0 * k0 - qpx * qpx - qpy * qpy;
            if (!(radicand > 0.0)) continue;                  // cropped (evanescent) slot stays zero
            const double qpz = std::sqrt(radicand);
            const Vec3 q = r[0] * qpx + r[1] * qpy + r[2] * qpz;
            if (!(q.z > 1e-8 * k0)) continue;                 // backward component stays zero

            // Continuous storage coordinates on the centered source frequency lattice.
            const double px = q.x / (2.0 * kPi) / df_x + static_cast<double>(src.nx / 2);
            const double py = q.y / (2.0 * kPi) / df_y + static_cast<double>(src.ny / 2);
            if (px < 0.0 || px > static_cast<double>(src.nx - 1) ||
                py < 0.0 || py > static_cast<double>(src.ny - 1))
                continue;                                     // no wrap beyond the frequency border
            const auto ix = static_cast<std::size_t>(std::floor(px));
            const auto iy = static_cast<std::size_t>(std::floor(py));
            slot.i0 = ix;
            slot.i1 = std::min(ix + 1, src.nx - 1);
            slot.j0 = iy;
            slot.j1 = std::min(iy + 1, src.ny - 1);
            slot.wx = px - static_cast<double>(ix);
            slot.wy = py - static_cast<double>(iy);

            const double jacobian = q.z / qpz;
            const double phase = q.dot(geometry_.translation);
            slot.coeff = c_factor * jacobian *
                         std::complex<double>(std::cos(phase), std::sin(phase));
            slot.active = true;
        }
    }
}

void TiltedWavePlan::validate_source(
    const std::vector<std::complex<double>>& source) const {
    if (source.size() != source_count_)
        throw std::invalid_argument("TiltedWavePlan: source array size does not match the source grid");
    for (auto c : source) {
        if (!finite_complex(c))
            throw std::invalid_argument("TiltedWavePlan: non-finite source complex value");
        if (std::abs(c.real()) > 1000.0 || std::abs(c.imag()) > 1000.0)
            throw std::invalid_argument("TiltedWavePlan: source complex component exceeds 1000");
    }
}

void TiltedWavePlan::validate_target(
    const std::vector<std::complex<double>>& target) const {
    if (target.size() != target_count_)
        throw std::invalid_argument("TiltedWavePlan: target array size does not match the target grid");
    for (auto c : target) {
        if (!finite_complex(c))
            throw std::invalid_argument("TiltedWavePlan: non-finite target complex value");
        if (std::abs(c.real()) > 1000.0 || std::abs(c.imag()) > 1000.0)
            throw std::invalid_argument("TiltedWavePlan: target complex component exceeds 1000");
    }
}

std::vector<std::complex<double>> TiltedWavePlan::apply_slots_forward(
    const std::vector<std::complex<double>>& source_spectrum) const {
    const WaveGrid& src = geometry_.source;
    std::vector<std::complex<double>> mapped(target_count_, std::complex<double>(0.0, 0.0));
    for (std::size_t m = 0; m < target_count_; ++m) {
        const Slot& slot = slots_[m];
        if (!slot.active) continue;
        const auto a00 = source_spectrum[slot.j0 * src.nx + slot.i0];
        const auto a10 = source_spectrum[slot.j0 * src.nx + slot.i1];
        const auto a01 = source_spectrum[slot.j1 * src.nx + slot.i0];
        const auto a11 = source_spectrum[slot.j1 * src.nx + slot.i1];
        const auto interp =
            a00 * ((1.0 - slot.wx) * (1.0 - slot.wy)) +
            a10 * (slot.wx * (1.0 - slot.wy)) +
            a01 * ((1.0 - slot.wx) * slot.wy) +
            a11 * (slot.wx * slot.wy);
        mapped[m] = slot.coeff * interp;
    }
    return mapped;
}

std::vector<std::complex<double>> TiltedWavePlan::apply_slots_adjoint(
    const std::vector<std::complex<double>>& target_spectrum) const {
    const WaveGrid& src = geometry_.source;
    std::vector<std::complex<double>> accumulated(source_count_,
                                                  std::complex<double>(0.0, 0.0));
    for (std::size_t m = 0; m < target_count_; ++m) {
        const Slot& slot = slots_[m];
        if (!slot.active) continue;
        // Conjugate coefficient and transposed bilinear weights: repeated
        // references to the same source bin accumulate here.
        const auto value = std::conj(slot.coeff) * target_spectrum[m];
        accumulated[slot.j0 * src.nx + slot.i0] += value * ((1.0 - slot.wx) * (1.0 - slot.wy));
        accumulated[slot.j0 * src.nx + slot.i1] += value * (slot.wx * (1.0 - slot.wy));
        accumulated[slot.j1 * src.nx + slot.i0] += value * ((1.0 - slot.wx) * slot.wy);
        accumulated[slot.j1 * src.nx + slot.i1] += value * (slot.wx * slot.wy);
    }
    return accumulated;
}

std::vector<std::complex<double>> TiltedWavePlan::forward(
    const std::vector<std::complex<double>>& source) const {
    validate_source(source);
    const WaveGrid& src = geometry_.source;
    const WaveGrid& dst = geometry_.target;
    const auto spectrum = wave_fft::transform_2d(source, src.nx, src.ny, false);
    const auto mapped = apply_slots_forward(spectrum);
    return wave_fft::transform_2d(mapped, dst.nx, dst.ny, true);
}

std::vector<std::complex<double>> TiltedWavePlan::adjoint(
    const std::vector<std::complex<double>>& target) const {
    validate_target(target);
    const WaveGrid& src = geometry_.source;
    const WaveGrid& dst = geometry_.target;
    const auto spectrum = wave_fft::transform_2d(target, dst.nx, dst.ny, false);
    const auto accumulated = apply_slots_adjoint(spectrum);
    return wave_fft::transform_2d(accumulated, src.nx, src.ny, true);
}

TiltedWavePlan::PhaseResult TiltedWavePlan::phase_gradient(
    const std::vector<double>& amplitude, const std::vector<double>& phase,
    const std::vector<double>& target_intensity) const {
    if (amplitude.size() != source_count_ || phase.size() != source_count_)
        throw std::invalid_argument("TiltedWavePlan: amplitude/phase size does not match the source grid");
    if (target_intensity.size() != target_count_)
        throw std::invalid_argument("TiltedWavePlan: target intensity size does not match the target grid");
    for (double a : amplitude)
        if (!std::isfinite(a) || a < 0.0 || a > 10.0)
            throw std::invalid_argument("TiltedWavePlan: amplitude must be finite in [0,10]");
    for (double p : phase)
        if (!std::isfinite(p) || std::abs(p) > 1e6)
            throw std::invalid_argument("TiltedWavePlan: phase must be finite within +/-1e6");
    for (double t : target_intensity)
        if (!std::isfinite(t) || t < 0.0 || t > 1e4)
            throw std::invalid_argument("TiltedWavePlan: target intensity must be finite in [0,1e4]");

    std::vector<std::complex<double>> u(source_count_);
    for (std::size_t j = 0; j < source_count_; ++j)
        u[j] = amplitude[j] *
               std::complex<double>(std::cos(phase[j]), std::sin(phase[j]));
    const auto y = forward(u);

    PhaseResult result;
    result.gradient.assign(source_count_, 0.0);
    result.loss = 0.0;
    std::vector<std::complex<double>> delta(target_count_);
    for (std::size_t r = 0; r < target_count_; ++r) {
        const double residual = std::norm(y[r]) - target_intensity[r];
        result.loss += 0.5 * residual * residual;
        delta[r] = residual * y[r];
    }

    // Exact discrete gradient: pull the residual field back through the same
    // stored operator (adjoint of the same forward propagation), then project
    // onto the phase tangent i*u. No finite differences are used.
    const auto z = adjoint(delta);
    for (std::size_t j = 0; j < source_count_; ++j)
        result.gradient[j] = 2.0 * std::imag(std::conj(u[j]) * z[j]);
    return result;
}
