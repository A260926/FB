#include "wave_fft.hpp"
#include <cmath>
#include <stdexcept>

namespace wave_fft {

namespace {
constexpr double kPi = 3.141592653589793238462643383279502884;

bool is_pow2(std::size_t n) { return n >= 2 && (n & (n - 1)) == 0; }

// In-place iterative radix-2 FFT on n contiguous elements.
// sign = -1.0 -> forward (exp(-2 pi i ...)), sign = +1.0 -> inverse.
// No normalization is applied here; callers apply the unitary factor.
void fft1(std::complex<double>* a, std::size_t n, double sign) {
    for (std::size_t i = 1, j = 0; i < n; ++i) {
        std::size_t bit = n >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) std::swap(a[i], a[j]);
    }
    for (std::size_t len = 2; len <= n; len <<= 1) {
        const double angle = sign * 2.0 * kPi / static_cast<double>(len);
        const std::complex<double> wlen(std::cos(angle), std::sin(angle));
        for (std::size_t start = 0; start < n; start += len) {
            std::complex<double> w(1.0, 0.0);
            const std::size_t half = len >> 1;
            for (std::size_t m = 0; m < half; ++m) {
                const std::complex<double> u = a[start + m];
                const std::complex<double> v = a[start + m + half] * w;
                a[start + m] = u + v;
                a[start + m + half] = u - v;
                w *= wlen;
            }
        }
    }
}
} // namespace

std::vector<std::complex<double>> transform_2d(
    const std::vector<std::complex<double>>& data,
    std::size_t nx, std::size_t ny, bool inverse) {
    if (!is_pow2(nx) || !is_pow2(ny))
        throw std::invalid_argument("wave_fft: grid dimensions must be powers of two");
    if (data.size() != nx * ny)
        throw std::invalid_argument("wave_fft: array size does not match grid");

    const double sign = inverse ? 1.0 : -1.0;
    const double norm = 1.0 / std::sqrt(static_cast<double>(nx * ny));

    // Centered unitary DFT from the plain in-order FFT. With even N/2:
    //   A_storage[s] = (-1)^s * FFT{ (-1)^i U[i] }[s] / sqrt(N)
    // since (-1)^(N/2)=+1 for every allowed axis (N in {4,...,256}).
    // The same modulation on both sides inverts with the opposite exponent.
    std::vector<std::complex<double>> work(data.size());
    for (std::size_t j = 0; j < ny; ++j)
        for (std::size_t i = 0; i < nx; ++i) {
            const std::size_t idx = j * nx + i;
            work[idx] = ((i + j) & 1u) ? -data[idx] : data[idx];
        }

    std::vector<std::complex<double>> line;
    line.reserve(std::max(nx, ny));

    // Rows (x axis).
    for (std::size_t j = 0; j < ny; ++j) {
        line.assign(work.begin() + static_cast<std::ptrdiff_t>(j * nx),
                    work.begin() + static_cast<std::ptrdiff_t>((j + 1) * nx));
        fft1(line.data(), nx, sign);
        for (std::size_t i = 0; i < nx; ++i) work[j * nx + i] = line[i];
    }
    // Columns (y axis).
    line.assign(std::max(nx, ny), std::complex<double>(0.0, 0.0));
    for (std::size_t i = 0; i < nx; ++i) {
        for (std::size_t j = 0; j < ny; ++j) line[j] = work[j * nx + i];
        fft1(line.data(), ny, sign);
        for (std::size_t j = 0; j < ny; ++j) work[j * nx + i] = line[j];
    }

    for (std::size_t j = 0; j < ny; ++j)
        for (std::size_t i = 0; i < nx; ++i) {
            std::complex<double>& v = work[j * nx + i];
            if ((i + j) & 1u) v = -v;
            v *= norm;
        }
    return work;
}

} // namespace wave_fft
