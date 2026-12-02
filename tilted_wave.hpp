#pragma once
// Finite-grid scalar angular-spectrum propagation onto a tilted receiver,
// per task_support/tilted_contract.md. Lengths are millimetres; arrays are
// row-major j*nx+i of std::complex<double>.
#include "cpptracer_core.hpp"
#include <complex>
#include <cstddef>
#include <stdexcept>
#include <vector>

struct WaveGrid {
    std::size_t nx, ny;
    double dx, dy;
};

struct WaveGeometry {
    WaveGrid source;
    WaveGrid target;
    double wavelength;
    Vec3 translation;                       // receiver origin - source origin (source frame)
    std::array<Vec3, 3> rotation;           // receiver x/y/normal axes in the source frame
};

class TiltedWavePlan {
public:
    struct PhaseResult {
        double loss;
        std::vector<double> gradient;
    };

    explicit TiltedWavePlan(const WaveGeometry& geometry);

    // Target complex field from a source complex field.
    std::vector<std::complex<double>> forward(
        const std::vector<std::complex<double>>& source) const;
    // Source-space adjoint of forward, sharing the exact stored coefficients.
    std::vector<std::complex<double>> adjoint(
        const std::vector<std::complex<double>>& target) const;
    // Discrete phase loss 0.5*sum(|y|^2 - t)^2 and its exact phase derivative.
    PhaseResult phase_gradient(const std::vector<double>& amplitude,
                               const std::vector<double>& phase,
                               const std::vector<double>& target_intensity) const;

    const WaveGeometry& geometry() const { return geometry_; }

private:
    struct Slot {
        bool active;
        // Bilinear weights into the centered source spectrum storage.
        std::size_t i0, i1, j0, j1;
        double wx, wy;
        std::complex<double> coeff;         // C * J * exp(i q.translation)
    };

    std::vector<std::complex<double>> apply_slots_forward(
        const std::vector<std::complex<double>>& source_spectrum) const;
    std::vector<std::complex<double>> apply_slots_adjoint(
        const std::vector<std::complex<double>>& target_spectrum) const;
    void validate_source(const std::vector<std::complex<double>>& source) const;
    void validate_target(const std::vector<std::complex<double>>& target) const;

    WaveGeometry geometry_;
    std::size_t source_count_;
    std::size_t target_count_;
    std::vector<Slot> slots_;               // one entry per target spectral slot
};
