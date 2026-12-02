#pragma once
// Centered unitary 2-D DFT built from an in-place radix-2 Cooley-Tukey FFT.
// Storage is row-major j*nx+i. Both dimensions must be powers of two.
#include <complex>
#include <cstddef>
#include <vector>

namespace wave_fft {

// Sign convention: inverse=false uses exp(-2*pi*i...) (analysis),
//                  inverse=true  uses exp(+2*pi*i...) (synthesis).
// The 1/sqrt(N) unitary factor is split across the two 1-D passes.
// Frequency output is centered (DC at nx/2, ny/2) and spatial input is
// centered, matching the contract's ((i-nx/2)*dx,...) sample convention.
std::vector<std::complex<double>> transform_2d(
    const std::vector<std::complex<double>>& data,
    std::size_t nx, std::size_t ny, bool inverse);

} // namespace wave_fft
