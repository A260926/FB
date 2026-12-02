#include "wave_renderer.hpp"
#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>

namespace {
constexpr double kFrameTol = 1e-10;

bool finite_vec(const Vec3& v) {
    return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
}

Vec3 to_world(const std::array<Vec3, 3>& axes, const Vec3& local) {
    return axes[0] * local.x + axes[1] * local.y + axes[2] * local.z;
}
} // namespace

WaveReceiver::WaveReceiver(const TiltedWavePlan& plan,
                           const std::vector<std::complex<double>>& source,
                           const Vec3& source_origin,
                           const std::array<Vec3, 3>& source_axes) {
    if (!finite_vec(source_origin))
        throw std::invalid_argument("WaveReceiver: non-finite source origin");
    for (const auto& axis : source_axes)
        if (!finite_vec(axis))
            throw std::invalid_argument("WaveReceiver: non-finite source axis");
    for (int a = 0; a < 3; ++a) {
        if (std::abs(source_axes[a].dot(source_axes[a]) - 1.0) > kFrameTol)
            throw std::invalid_argument("WaveReceiver: source axis is not unit length");
        for (int b = a + 1; b < 3; ++b)
            if (std::abs(source_axes[a].dot(source_axes[b])) > kFrameTol)
                throw std::invalid_argument("WaveReceiver: source axes are not orthogonal");
    }
    const Vec3 handed = source_axes[0].cross(source_axes[1]);
    if (std::abs(handed.x - source_axes[2].x) > kFrameTol ||
        std::abs(handed.y - source_axes[2].y) > kFrameTol ||
        std::abs(handed.z - source_axes[2].z) > kFrameTol)
        throw std::invalid_argument("WaveReceiver: source frame is not right-handed");

    const WaveGeometry& geometry = plan.geometry();
    axis_x_ = to_world(source_axes, geometry.rotation[0]);
    axis_y_ = to_world(source_axes, geometry.rotation[1]);
    normal_ = to_world(source_axes, geometry.rotation[2]);
    origin_ = source_origin + to_world(source_axes, geometry.translation);
    if (!finite_vec(origin_) || !finite_vec(axis_x_) || !finite_vec(axis_y_) ||
        !finite_vec(normal_))
        throw std::invalid_argument("WaveReceiver: non-finite receiver world frame");

    const WaveGrid& target = geometry.target;
    nx_ = target.nx;
    ny_ = target.ny;
    dx_ = target.dx;
    dy_ = target.dy;
    x_min_ = -static_cast<double>(nx_ / 2) * dx_;
    x_max_ = static_cast<double>(nx_ / 2 - 1) * dx_;
    y_min_ = -static_cast<double>(ny_ / 2) * dy_;
    y_max_ = static_cast<double>(ny_ / 2 - 1) * dy_;

    // Measure once: intensities, never complex amplitudes, are stored.
    const std::vector<std::complex<double>> field = plan.forward(source);
    intensity_.resize(field.size());
    for (std::size_t j = 0; j < field.size(); ++j)
        intensity_[j] = std::norm(field[j]);
}

bool WaveReceiver::hit(const Ray& ray, double& t, double& local_x,
                       double& local_y) const {
    const double denom = ray.direction.dot(normal_);
    if (std::abs(denom) < 1e-12) return false;              // parallel to the sheet
    t = (origin_ - ray.origin).dot(normal_) / denom;
    if (!(t > 0.0)) return false;                           // strictly positive distance
    const Vec3 point = ray.origin + ray.direction * t;
    const Vec3 offset = point - origin_;
    local_x = offset.dot(axis_x_);
    local_y = offset.dot(axis_y_);
    if (local_x < x_min_ || local_x > x_max_ ||
        local_y < y_min_ || local_y > y_max_)
        return false;                                       // finite rectangle only
    return true;
}

double WaveReceiver::sample_intensity(double local_x, double local_y) const {
    const double fx = (local_x - x_min_) / dx_;
    const double fy = (local_y - y_min_) / dy_;
    if (fx < 0.0 || fx > static_cast<double>(nx_ - 1) ||
        fy < 0.0 || fy > static_cast<double>(ny_ - 1))
        return 0.0;
    const auto ix = static_cast<std::size_t>(std::floor(fx));
    const auto iy = static_cast<std::size_t>(std::floor(fy));
    const std::size_t i1 = std::min(ix + 1, nx_ - 1);
    const std::size_t j1 = std::min(iy + 1, ny_ - 1);
    const double wx = fx - static_cast<double>(ix);
    const double wy = fy - static_cast<double>(iy);
    const double i00 = intensity_[iy * nx_ + ix];
    const double i10 = intensity_[iy * nx_ + i1];
    const double i01 = intensity_[j1 * nx_ + ix];
    const double i11 = intensity_[j1 * nx_ + i1];
    return i00 * ((1.0 - wx) * (1.0 - wy)) + i10 * (wx * (1.0 - wy)) +
           i01 * ((1.0 - wx) * wy) + i11 * (wx * wy);
}

Vec3 get_wave_color(const Ray& ray, const std::vector<Sphere>& spheres,
                    const std::vector<Light>& lights, const WaveReceiver& receiver) {
    for (const auto& light : lights) {
        if (light.radius != 0.0)
            throw std::invalid_argument("get_wave_color: lights must be point lights (radius 0)");
        if (!finite_vec(light.position) || !finite_vec(light.color) ||
            !std::isfinite(light.intensity))
            throw std::invalid_argument("get_wave_color: non-finite light parameter");
    }
    for (const auto& sphere : spheres)
        if (sphere.material.reflectivity != 0.0)
            throw std::invalid_argument("get_wave_color: reflective spheres are not supported");

    // Reproduce the legacy winner selection exactly: strict sphere_t < ground_t,
    // so an exact tie is shaded as ground.
    double sphere_t = std::numeric_limits<double>::infinity();
    const Sphere* hit_sphere = nullptr;
    for (const auto& sphere : spheres) {
        double t;
        if (sphere.intersect(ray, t) && t < sphere_t) {
            sphere_t = t;
            hit_sphere = &sphere;
        }
    }
    double ground_t = 0.0;
    const bool hit_ground = check_ground_intersection(ray, ground_t);
    const bool sphere_wins = hit_sphere && (!hit_ground || sphere_t < ground_t);
    const bool legacy_hit = sphere_wins || hit_ground;
    const double legacy_t = sphere_wins ? sphere_t : ground_t;

    double receiver_t = 0.0, local_x = 0.0, local_y = 0.0;
    const bool receiver_hit = receiver.hit(ray, receiver_t, local_x, local_y);

    // The receiver only overrides the legacy winner at a strictly nearer hit.
    if (receiver_hit && (!legacy_hit || receiver_t < legacy_t)) {
        const double intensity = receiver.sample_intensity(local_x, local_y);
        const double gray = intensity / (1.0 + intensity);
        return Vec3(gray, gray, gray);
    }

    // Unmodified original scene path (no reflective spheres remain to recurse).
    return get_color(ray, spheres, lights, 1);
}
