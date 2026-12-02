#pragma once
// A finite, two-sided, opaque receiver sheet that displays the intensity
// measured by a TiltedWavePlan. It only shades itself; legacy sphere/ground
// shading stays in the original get_color path.
#include "cpptracer_core.hpp"
#include "tilted_wave.hpp"
#include <array>
#include <complex>
#include <cstddef>
#include <vector>

class WaveReceiver {
public:
    WaveReceiver(const TiltedWavePlan& plan,
                 const std::vector<std::complex<double>>& source,
                 const Vec3& source_origin,
                 const std::array<Vec3, 3>& source_axes);

    // Ray test against the finite rectangle. On a hit t is the strictly
    // positive distance and x/y are the target-grid local coordinates.
    bool hit(const Ray& ray, double& t, double& local_x, double& local_y) const;

    // Stored target intensity (modulus squared of the propagated field),
    // bilinearly sampled in space; zero outside the sample-node rectangle.
    double sample_intensity(double local_x, double local_y) const;

    const Vec3& origin() const { return origin_; }
    const Vec3& axis_x() const { return axis_x_; }
    const Vec3& axis_y() const { return axis_y_; }
    const Vec3& normal() const { return normal_; }

private:
    Vec3 origin_;
    Vec3 axis_x_;
    Vec3 axis_y_;
    Vec3 normal_;
    std::size_t nx_, ny_;
    double dx_, dy_;
    double x_min_, x_max_, y_min_, y_max_;
    std::vector<double> intensity_;
};

// Compares the receiver against the legacy sphere/ground winner. The receiver
// only replaces the legacy color at a strictly closer hit; an exact tie keeps
// the legacy object. Reflective spheres and non-point lights are rejected.
Vec3 get_wave_color(const Ray& ray, const std::vector<Sphere>& spheres,
                    const std::vector<Light>& lights, const WaveReceiver& receiver);
