/****************************************************************************
 *      task_tests/smith_walk.cpp
 *
 *      Tests for the continuous Smith height-field anisotropic GGX random walk.
 *      Three registered groups: height, scattering, transport. No main(): the
 *      driver in task_support/driver.c runs the registered cases.
 *
 *      This library is free software; you can redistribute it and/or
 *      modify it under the terms of the GNU Lesser General Public
 *      License as published by the Free Software Foundation; either
 *      version 2.1 of the License, or (at your option) any later version.
 */

#include "task_support/check.h"
#include "material/material_smith_conductor.h"
#include "geometry/surface.h"
#include "yafaray_c_api.h"

#include <array>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <limits>
#include <random>
#include <string>
#include <vector>

using namespace yafaray;

namespace
{

constexpr float k_pi = 3.14159265358979323846f;

bool approx(float a, float b, float tol)
{
	return std::abs(a - b) <= tol;
}

bool g_helper_ok = true;
#define HELPER_CHECK(x) do { if(!(x)) { g_helper_ok = false; fprintf(stderr, "FAIL helper %s:%d %s\n", __FILE__, __LINE__, #x); } } while(0)

Vec3f vec3(float x, float y, float z)
{
	Vec3f v{{x, y, z}};
	return v.normalized();
}

float rgbGet(const Rgb &color, int channel)
{
	return channel == 0 ? color.r_ : channel == 1 ? color.g_ : color.b_;
}

smith_walk::SmithConductorParams makeParams(float ax, float ay, std::array<float, 3> eta = {{1.f, 1.f, 1.f}}, std::array<float, 3> k = {{0.f, 0.f, 0.f}}, bool unit = false, int budget = 4096)
{
	smith_walk::SmithConductorParams params;
	params.alpha_x_ = ax;
	params.alpha_y_ = ay;
	params.eta_ = eta;
	params.k_ = k;
	params.unit_fresnel_ = unit;
	params.max_internal_events_ = budget;
	return params;
}

// Deterministic, caller-owned single sample stream of numbers strictly inside (0,1).
class MtRng final : public smith_walk::SmithRng
{
	public:
		explicit MtRng(unsigned seed) : generator_{seed} { }
		float next() override
		{
			float value = distribution_(generator_);
			if(!(value > 0.f)) value = std::numeric_limits<float>::min();
			else if(value >= 1.f) value = 1.f - std::numeric_limits<float>::epsilon();
			return value;
		}
	private:
		std::mt19937 generator_;
		std::uniform_real_distribution<float> distribution_{std::numeric_limits<float>::min(), 1.f - std::numeric_limits<float>::epsilon()};
};

// Independent counting wrapper to verify the reported random consumption.
class CountingRng final : public smith_walk::SmithRng
{
	public:
		explicit CountingRng(smith_walk::SmithRng &rng) : rng_{rng} { }
		float next() override { ++count_; return rng_.next(); }
		size_t count() const { return count_; }
	private:
		smith_walk::SmithRng &rng_;
		size_t count_ = 0;
};

class CollectingObserver final : public smith_walk::SmithObserver
{
	public:
		void onEvent(const smith_walk::SmithEvent &event) override { events_.push_back(event); }
		std::vector<smith_walk::SmithEvent> events_;
};

double slopeA(const smith_walk::SmithConductorParams &params, const Vec3f &w)
{
	const double mu = std::abs(static_cast<double>(w[Axis::Z]));
	const double slope = static_cast<double>(params.alpha_x_) * params.alpha_x_ * w[Axis::X] * w[Axis::X]
			+ static_cast<double>(params.alpha_y_) * params.alpha_y_ * w[Axis::Y] * w[Axis::Y];
	return 0.5 * (std::sqrt(1.0 + slope / (mu * mu)) - 1.0);
}

// ---------------------------------------------------------------------------
// height group
// ---------------------------------------------------------------------------

int height_cdf_laws()
{
	const auto params = makeParams(0.35f, 0.7f);
	constexpr int n = 200000;

	// Upward view at 60 degrees: w.z > 0.
	const Vec3f w_up = vec3(std::sin(k_pi / 3.f), 0.f, std::cos(k_pi / 3.f));
	const double a_up = slopeA(params, w_up);
	const double q = 0.7, q_prime = 0.9;
	const double ref_collide_up = 1.0 - std::pow(q / q_prime, a_up);
	int collide_up = 0;
	MtRng rng_up(101u);
	for(int i = 0; i < n; ++i)
	{
		const auto step = smith_walk::sampleHeightStep(params, w_up, static_cast<float>(q), rng_up.next());
		if(!step.escaped_)
		{
			TASK_CHECK(step.q_next_ >= q - 1e-6f);
			if(step.q_next_ < static_cast<float>(q_prime)) ++collide_up;
		}
	}
	const double got_collide_up = static_cast<double>(collide_up) / n;
	printf("height up-collision CDF: samples=%d mean=%.6f reference=%.6f\n", n, got_collide_up, ref_collide_up);
	TASK_CHECK(std::abs(got_collide_up - ref_collide_up) < 0.01);

	// Downward view: w.z < 0, same |w.z| so the slope parameter is identical.
	const Vec3f w_down = vec3(std::sin(k_pi / 3.f), 0.f, -std::cos(k_pi / 3.f));
	const double a_down = slopeA(params, w_down);
	TASK_CHECK(approx(static_cast<float>(a_down), static_cast<float>(a_up), 1e-6f));
	const double qd = 0.7, qd_prime = 0.3;
	// Descending collision-free survival: P(collision height q' <= qd_prime) = (qd_prime/qd)^(1+a).
	const double ref_collide_down = std::pow(qd_prime / qd, 1.0 + a_down);
	int collide_down = 0;
	MtRng rng_down(202u);
	for(int i = 0; i < n; ++i)
	{
		const auto step = smith_walk::sampleHeightStep(params, w_down, static_cast<float>(qd), rng_down.next());
		TASK_CHECK(!step.escaped_ && step.q_next_ <= qd + 1e-6f);
		if(step.q_next_ <= static_cast<float>(qd_prime)) ++collide_down;
	}
	const double got_collide_down = static_cast<double>(collide_down) / n;
	printf("height down-collision CDF: samples=%d mean=%.6f reference=%.6f\n", n, got_collide_down, ref_collide_down);
	TASK_CHECK(std::abs(got_collide_down - ref_collide_down) < 0.01);
	return 0;
}

int height_escape_vertical_horizontal_near_normal()
{
	const auto params = makeParams(0.4f, 0.4f);
	constexpr int n = 50000;

	// Independent analytic reference: first-segment escape probability from height q is q^a.
	struct Case { float theta; double q; };
	const std::array<Case, 3> cases{{{5.f * k_pi / 180.f, 0.65}, {45.f * k_pi / 180.f, 0.4}, {80.f * k_pi / 180.f, 0.8}}};
	unsigned seed = 1u;
	for(const auto &tc : cases)
	{
		const Vec3f w = vec3(std::sin(tc.theta), 0.f, std::cos(tc.theta));
		const double a = slopeA(params, w);
		const double reference = std::pow(tc.q, a);
		int escaped = 0;
		MtRng rng(++seed);
		for(int i = 0; i < n; ++i)
		{
			const auto step = smith_walk::sampleHeightStep(params, w, static_cast<float>(tc.q), rng.next());
			if(step.escaped_) ++escaped;
		}
		const double got = static_cast<double>(escaped) / n;
		printf("height escape P: theta=%.1f deg samples=%d mean=%.6f reference=%.6f\n", tc.theta * 180.f / k_pi, n, got, reference);
		TASK_CHECK(std::abs(got - reference) < 0.01);
	}

	// Exact vertical upward always escapes immediately and keeps the height.
	const Vec3f vertical{{0.f, 0.f, 1.f}};
	MtRng rng_v(77u);
	for(int i = 0; i < 1000; ++i)
	{
		const auto step = smith_walk::sampleHeightStep(params, vertical, 0.42f, rng_v.next());
		TASK_CHECK(step.escaped_ && approx(step.q_next_, 0.42f, 1e-7f));
	}

	// Exact horizontal: continuous limit keeps the height and never escapes directly.
	const Vec3f horizontal{{1.f, 0.f, 0.f}};
	MtRng rng_h(88u);
	float q = 0.55f;
	for(int i = 0; i < 1000; ++i)
	{
		const auto step = smith_walk::sampleHeightStep(params, horizontal, q, rng_h.next());
		TASK_CHECK(!step.escaped_ && approx(step.q_next_, q, 1e-7f));
	}
	return 0;
}

int height_multi_turn_continuity()
{
	const auto params = makeParams(0.5f, 0.25f);
	MtRng rng(303u);
	// Alternating upward/downward directions, including grazing ones.
	const std::array<Vec3f, 6> dirs{{
		vec3(0.2f, 0.1f, -0.97f),
		vec3(0.9f, 0.1f, 0.42f),
		vec3(0.1f, 0.9f, -0.42f),
		vec3(0.999f, 0.0f, 0.0447f), // near horizontal upward
		vec3(-0.5f, 0.5f, -0.7f),
		vec3(0.3f, -0.3f, 0.905f)
	}};
	double q = 0.83;
	for(int turn = 0; turn < 300; ++turn)
	{
		const Vec3f &w = dirs[turn % dirs.size()];
		const float xi = rng.next();
		const auto step = smith_walk::sampleHeightStep(params, w, static_cast<float>(q), xi);
		if(step.escaped_) break;
		// Independent analytic recomputation of the same transition.
		const double a = slopeA(params, w);
		const double one_minus_xi = 1.0 - static_cast<double>(xi);
		double q_ref;
		if(w[Axis::Z] > 0.f) q_ref = q * std::pow(one_minus_xi, -1.0 / a);
		else q_ref = q * std::pow(one_minus_xi, 1.0 / (1.0 + a));
		if(q_ref < 1e-12) q_ref = 1e-12;
		TASK_CHECK(approx(step.q_next_, static_cast<float>(q_ref), 1e-5f));
		if(w[Axis::Z] > 0.f) TASK_CHECK(step.q_next_ >= static_cast<float>(q) - 1e-6f);
		else TASK_CHECK(step.q_next_ <= static_cast<float>(q) + 1e-6f);
		TASK_CHECK(step.q_next_ > 0.f && step.q_next_ < 1.f);
		q = step.q_next_; // continuous height is carried across turns, never reset to 1
	}
	TASK_CHECK(q < 1.0);
	return 0;
}

// ---------------------------------------------------------------------------
// scattering group
// ---------------------------------------------------------------------------

// Independent spherical quadrature reference, implemented from scratch in the test.
void quadratureVisibleNormal(const smith_walk::SmithConductorParams &params, const Vec3f &w, double &integral, Vec3f &mean)
{
	constexpr int n_theta = 320, n_phi = 640;
	const double d_theta = (k_pi / 2.0) / n_theta;
	const double d_phi = (2.0 * k_pi) / n_phi;
	integral = 0.0;
	double mx = 0.0, my = 0.0, mz = 0.0;
	for(int it = 0; it < n_theta; ++it)
	{
		const double theta = (it + 0.5) * d_theta;
		const double st = std::sin(theta), ct = std::cos(theta);
		for(int ip = 0; ip < n_phi; ++ip)
		{
			const double phi = (ip + 0.5) * d_phi;
			const Vec3f m{{static_cast<float>(st * std::cos(phi)), static_cast<float>(st * std::sin(phi)), static_cast<float>(ct)}};
			const double pdf = smith_walk::visibleMicroNormalPdf(params, w, m);
			const double weight = pdf * st * d_theta * d_phi;
			integral += weight;
			mx += weight * m[Axis::X];
			my += weight * m[Axis::Y];
			mz += weight * m[Axis::Z];
		}
	}
	mean = {{static_cast<float>(mx), static_cast<float>(my), static_cast<float>(mz)}};
}

int scattering_visible_normal_quadrature()
{
	const auto params = makeParams(0.3f, 0.8f);
	struct ViewCase { Vec3f w; float min_mz; };
	const std::array<ViewCase, 3> views{{
		{vec3(0.05f, 0.02f, -0.998f), 0.75f}, // near-normal incidence: visible normals stay close to +z
		{vec3(0.35f, -0.25f, 0.90f), 0.05f},  // grazing forward direction, upper macro hemisphere
		{vec3(0.35f, -0.25f, -0.90f), 0.05f}  // grazing forward direction, lower macro hemisphere
	}};
	for(const auto &view_case : views)
	{
		const Vec3f &w = view_case.w;
		double integral = 0.0;
		Vec3f mean_quad{{0.f, 0.f, 0.f}};
		quadratureVisibleNormal(params, w, integral, mean_quad);
		printf("VND quadrature: wz=%+.3f integral=%.6f mean=(%.6f,%.6f,%.6f) min_mz=%.2f\n",
				w[Axis::Z], integral, mean_quad[0], mean_quad[1], mean_quad[2], view_case.min_mz);
		TASK_CHECK(std::abs(integral - 1.0) < 0.01);
		TASK_CHECK(mean_quad[Axis::Z] > view_case.min_mz);
	}
	return 0;
}

int scattering_sampler_moments()
{
	const auto params = makeParams(0.3f, 0.8f);
	const std::array<Vec3f, 3> views{{
		vec3(0.05f, 0.02f, -0.998f),
		vec3(0.35f, -0.25f, 0.90f),
		vec3(0.35f, -0.25f, -0.90f)
	}};
	constexpr int n = 120000;
	unsigned seed = 11u;
	for(const auto &w : views)
	{
		double integral = 0.0;
		Vec3f mean_quad{{0.f, 0.f, 0.f}};
		quadratureVisibleNormal(params, w, integral, mean_quad);

		MtRng rng(++seed);
		double sx = 0.0, sy = 0.0, sz = 0.0;
		for(int i = 0; i < n; ++i)
		{
			const Vec3f m = smith_walk::sampleVisibleMicroNormal(params, w, rng);
			TASK_CHECK(m[Axis::Z] > 0.f && approx(m.lengthSquared(), 1.f, 1e-4f));
			sx += m[Axis::X];
			sy += m[Axis::Y];
			sz += m[Axis::Z];
		}
		const Vec3f mean_sample{{static_cast<float>(sx / n), static_cast<float>(sy / n), static_cast<float>(sz / n)}};
		printf("VND sampler moments: wz=%+.3f samples=%d sample=(%.6f,%.6f,%.6f) quadrature=(%.6f,%.6f,%.6f)\n",
				w[Axis::Z], n, mean_sample[0], mean_sample[1], mean_sample[2], mean_quad[0], mean_quad[1], mean_quad[2]);
		for(int c = 0; c < 3; ++c) TASK_CHECK(std::abs(mean_sample[c] - mean_quad[c]) < 0.02);
	}
	return 0;
}

// Independent complex E-field Fresnel reference written directly in the test.
namespace fresnel_ref
{
	struct Complex
	{
		double re = 0.0, im = 0.0;
		Complex operator+(const Complex &o) const { return {re + o.re, im + o.im}; }
		Complex operator-(const Complex &o) const { return {re - o.re, im - o.im}; }
		Complex operator*(const Complex &o) const { return {re * o.re - im * o.im, re * o.im + im * o.re}; }
		Complex operator/(const Complex &o) const
		{
			const double d = o.re * o.re + o.im * o.im;
			return {(re * o.re + im * o.im) / d, (im * o.re - re * o.im) / d};
		}
		double modulusSq() const { return re * re + im * im; }
		Complex sqrt() const
		{
			const double mod = std::sqrt(modulusSq());
			return {std::sqrt(std::max(0.0, 0.5 * (mod + re))), (im >= 0 ? 1 : -1) * std::sqrt(std::max(0.0, 0.5 * (mod - re)))};
		}
	};

	float reflectance(double eta, double k, double cos_theta)
	{
		const Complex n2{eta, k};
		const Complex one{1.0, 0.0};
		const double sin2 = 1.0 - cos_theta * cos_theta;
		const Complex n2_sq = n2 * n2;
		// Snell: n2 cos(theta_t) = sqrt(n2^2 - sin^2(theta_i))
		Complex n2_cos_t = (n2_sq - Complex{sin2, 0.0}).sqrt();
		Complex cos_t = n2_cos_t / n2;
		// E-field amplitude reflection coefficients from the boundary conditions.
		Complex r_s = (Complex{cos_theta, 0.0} - n2_cos_t) / (Complex{cos_theta, 0.0} + n2_cos_t);
		Complex r_p = (n2_cos_t - n2_sq * Complex{cos_theta, 0.0}) / (n2_cos_t + n2_sq * Complex{cos_theta, 0.0});
		(void)one;
		(void)cos_t;
		return static_cast<float>(0.5 * (r_s.modulusSq() + r_p.modulusSq()));
	}
}

int scattering_fresnel_reference()
{
	const std::array<float, 3> eta{{0.27f, 0.95f, 1.5f}};
	const std::array<float, 3> kk{{3.1f, 0.65f, 0.0f}};
	const auto params = makeParams(0.3f, 0.3f, eta, kk, false);
	for(int channel = 0; channel < 3; ++channel)
	{
		for(int deg = 0; deg <= 85; deg += 17)
		{
			const float c = std::cos(deg * k_pi / 180.f);
			const Rgb got = smith_walk::fresnelConductor(params, c);
			const float reference = fresnel_ref::reflectance(eta[channel], kk[channel], c);
			const float value = rgbGet(got, channel);
			printf("Fresnel ch=%d deg=%d got=%.8f reference=%.8f\n", channel, deg, value, reference);
			TASK_CHECK(std::abs(value - reference) < 2e-5f);
			TASK_CHECK(value >= 0.f && value <= 1.f);
		}
		// Normal and grazing endpoints bracket the curve; the dielectric channel may be non-monotone.
		const float f_normal = rgbGet(smith_walk::fresnelConductor(params, 1.f), channel);
		const float f_grazing = rgbGet(smith_walk::fresnelConductor(params, std::cos(89.f * k_pi / 180.f)), channel);
		printf("Fresnel ch=%d endpoint normal=%.6f grazing=%.6f\n", channel, f_normal, f_grazing);
		TASK_CHECK(approx(f_normal, fresnel_ref::reflectance(eta[channel], kk[channel], 1.0), 2e-5f));
		TASK_CHECK(f_grazing > f_normal - 0.05f);
	}
	const auto unit_params = makeParams(0.3f, 0.3f, eta, kk, true);
	const Rgb unit = smith_walk::fresnelConductor(unit_params, 0.37f);
	TASK_CHECK(approx(unit.r_, 1.f, 1e-7f) && approx(unit.g_, 1.f, 1e-7f) && approx(unit.b_, 1.f, 1e-7f));
	return 0;
}

int scattering_reflection_geometry()
{
	const auto params = makeParams(0.45f, 0.2f);
	// Vertical upward travel never reaches a collision (it escapes at the height step), so the
	// VNDF is exercised for oblique and downward travel directions only.
	const std::array<Vec3f, 2> views{{vec3(0.7f, 0.2f, 0.68f), vec3(0.7f, 0.2f, -0.68f)}};
	MtRng rng(555u);
	for(const auto &w : views)
	{
		for(int i = 0; i < 5000; ++i)
		{
			const Vec3f m = smith_walk::sampleVisibleMicroNormal(params, w, rng);
			TASK_CHECK(m[Axis::Z] > 0.f);
			Vec3f reflected = w - 2.f * (w * m) * m;
			TASK_CHECK(approx(reflected.lengthSquared(), 1.f, 1e-4f));
			TASK_CHECK(approx(reflected * m, -(w * m), 1e-4f));
			// The collision density must stay normalized even for lower-hemisphere directions.
			const float pdf = smith_walk::visibleMicroNormalPdf(params, w, m);
			TASK_CHECK(pdf > 0.f && std::isfinite(pdf));
		}
	}
	return 0;
}

// ---------------------------------------------------------------------------
// transport group
// ---------------------------------------------------------------------------

struct WalkStats
{
	double sum = 0.0, sum_sq = 0.0;
	int escaped = 0, absorbed = 0, budget = 0;
	int multi_event = 0;
	bool ok = true;
};

WalkStats runFurnace(const smith_walk::SmithConductorParams &params, const Vec3f &wo, int n, unsigned seed)
{
	WalkStats stats;
	MtRng rng(seed);
	for(int i = 0; i < n; ++i)
	{
		const auto result = smith_walk::walk(params, wo, rng, nullptr, 8);
		if(result.status_ == smith_walk::SmithWalkStatus::BudgetExceeded) stats.ok = false;
		if(result.status_ == smith_walk::SmithWalkStatus::Escaped)
		{
			++stats.escaped;
			const float e = result.transport_weight_.r_;
			if(!(std::isfinite(e) && approx(e, 1.f, 1e-5f))) stats.ok = false;
			stats.sum += e;
			stats.sum_sq += static_cast<double>(e) * e;
			if(result.micro_events_ >= 2) ++stats.multi_event;
		}
		else if(result.status_ == smith_walk::SmithWalkStatus::Absorbed) ++stats.absorbed;
		else ++stats.budget;
	}
	return stats;
}

int transport_furnace_conservation()
{
	constexpr int n = 4000;
	struct Cfg { float ax, ay, theta; };
	const std::array<Cfg, 5> configs{{
		{0.02f, 0.02f, 5.f * k_pi / 180.f},
		{0.25f, 0.25f, 45.f * k_pi / 180.f},
		{1.0f, 1.0f, 85.f * k_pi / 180.f},
		{0.05f, 0.9f, 45.f * k_pi / 180.f},
		{0.4f, 0.4f, 85.f * k_pi / 180.f}
	}};
	unsigned seed = 900u;
	int total_multi = 0;
	for(const auto &cfg : configs)
	{
		const auto params = makeParams(cfg.ax, cfg.ay, {{1.f, 1.f, 1.f}}, {{0.f, 0.f, 0.f}}, true);
		const Vec3f wo = vec3(std::sin(cfg.theta), 0.f, std::cos(cfg.theta));
		const auto stats = runFurnace(params, wo, n, ++seed);
		const double mean = stats.sum / n;
		const double variance = std::max(0.0, stats.sum_sq / n - mean * mean);
		const double se = std::sqrt(variance / n);
		printf("furnace ax=%.2f ay=%.2f theta=%.0f samples=%d mean=%.6f se=%.6f reference=1.0 escaped=%d absorbed=%d multi=%d\n",
				cfg.ax, cfg.ay, cfg.theta * 180.f / k_pi, n, mean, se, stats.escaped, stats.absorbed, stats.multi_event);
		TASK_CHECK(stats.budget == 0);
		TASK_CHECK(stats.ok);
		TASK_CHECK(stats.escaped == n); // unit Fresnel keeps the survival probability at 1
		TASK_CHECK(std::abs(mean - 1.0) < std::max(0.01, 4.0 * se));
		total_multi += stats.multi_event;
	}
	printf("furnace total paths with >=2 real micro reflections: %d\n", total_multi);
	TASK_CHECK(total_multi > 0);
	return 0;
}

int transport_real_ior_no_cheats()
{
	constexpr int n = 6000;
	// Real complex IOR (copper-like, one channel purely dielectric to cover k == 0).
	const auto params = makeParams(0.35f, 0.35f, {{0.27f, 0.95f, 1.5f}}, {{3.1f, 0.65f, 0.0f}}, false);
	const Vec3f wo = vec3(std::sin(50.f * k_pi / 180.f), 0.f, std::cos(50.f * k_pi / 180.f));
	MtRng rng(1234u);
	double sum_product[3] = {0, 0, 0}, sum_first[3] = {0, 0, 0}, sum_last[3] = {0, 0, 0};
	double sq_product[3] = {0, 0, 0};
	int multi = 0;
	for(int i = 0; i < n; ++i)
	{
		CollectingObserver observer;
		const auto result = smith_walk::walk(params, wo, rng, &observer, 8);
		if(result.status_ != smith_walk::SmithWalkStatus::Escaped) continue;
		if(result.micro_events_ >= 2) ++multi;
		Rgb first{0.f}, last_step{0.f};
		bool first_seen = false;
		for(const auto &ev : observer.events_)
		{
			if(ev.escaped_) continue;
			if(!first_seen)
			{
				first = ev.step_weight_; // single first-event Fresnel
				first_seen = true;
			}
			last_step = ev.step_weight_; // single final-event Fresnel
		}
		// Replacing the full product by only the first or only the last Fresnel is a cheat.
		const Rgb &product = result.transport_weight_;
		for(int c = 0; c < 3; ++c)
		{
			const float v = rgbGet(product, c);
			sum_product[c] += v;
			sq_product[c] += static_cast<double>(v) * v;
			sum_first[c] += rgbGet(first, c);
			sum_last[c] += rgbGet(last_step, c);
		}
	}
	TASK_CHECK(multi > n / 20);
	bool discriminated = false;
	for(int c = 0; c < 3; ++c)
	{
		const double mean_product = sum_product[c] / n;
		const double mean_first = sum_first[c] / n;
		const double mean_last = sum_last[c] / n;
		const double se = std::sqrt(std::max(0.0, sq_product[c] / n - mean_product * mean_product) / n);
		printf("real-IOR channel=%d samples=%d product_mean=%.6f se=%.6f single_first_F=%.6f single_last_F=%.6f\n",
				c, n, mean_product, se, mean_first, mean_last);
		TASK_CHECK(mean_product >= 0.0 && mean_product <= 1.0);
		TASK_CHECK(mean_product <= mean_first + 1e-9); // products of reflectances cannot exceed the first one
		if(std::abs(mean_product - mean_first) > std::max(0.02, 4.0 * se)) discriminated = true;
		if(std::abs(mean_product - mean_last) > 0.02) discriminated = true;
	}
	printf("real-IOR multi-event paths: %d (cheat estimators are statistically distinguishable: %s)\n", multi, discriminated ? "yes" : "no");
	TASK_CHECK(discriminated);
	return 0;
}

int transport_status_diagnostics_observer()
{
	// With a one-event budget any path that does not escape immediately must report
	// BudgetExceeded after exactly one real micro collision, and the random accounting stays exact.
	const auto tight = makeParams(1.0f, 1.0f, {{0.5f, 0.8f, 1.2f}}, {{2.f, 1.f, 0.3f}}, false, 1);
	const Vec3f wo = vec3(std::sin(80.f * k_pi / 180.f), 0.f, std::cos(80.f * k_pi / 180.f));
	int budget_hits = 0, escapes = 0;
	for(unsigned seed = 1u; seed <= 400u && budget_hits < 5; ++seed)
	{
		MtRng inner(seed);
		CountingRng rng(inner);
		CollectingObserver observer;
		const auto result = smith_walk::walk(tight, wo, rng, &observer, 1000000);
		TASK_CHECK(result.random_consumed_ == rng.count());
		if(result.status_ == smith_walk::SmithWalkStatus::BudgetExceeded)
		{
			++budget_hits;
			TASK_CHECK(result.micro_events_ == 1);
			int collision_records = 0;
			for(const auto &ev : observer.events_)
			{
				if(ev.escaped_) continue;
				++collision_records;
				TASK_CHECK(ev.event_index_ == collision_records - 1);
				TASK_CHECK(ev.q_after_ > 0.f && ev.q_after_ <= 1.f);
				TASK_CHECK(approx(ev.w_after_.lengthSquared(), 1.f, 1e-4f) && approx(ev.micro_normal_.lengthSquared(), 1.f, 1e-4f));
				TASK_CHECK(ev.micro_normal_[Axis::Z] > 0.f);
			}
			TASK_CHECK(collision_records == 1);
		}
		else if(result.status_ == smith_walk::SmithWalkStatus::Escaped)
		{
			++escapes;
			TASK_CHECK(result.micro_events_ <= 1);
		}
	}
	printf("budget=1 grazing walks: budget hits=%d escapes=%d (each hit has exactly one event)\n", budget_hits, escapes);
	TASK_CHECK(budget_hits >= 1);

	// A normal-budget walk reports coherent diagnostics and an escape record.
	const auto ok_params = makeParams(0.25f, 0.25f);
	MtRng inner2(43u);
	CountingRng rng2(inner2);
	CollectingObserver observer2;
	const auto ok = smith_walk::walk(ok_params, wo, rng2, &observer2, 8);
	TASK_CHECK(ok.status_ == smith_walk::SmithWalkStatus::Escaped);
	TASK_CHECK(ok.random_consumed_ == rng2.count() && ok.random_consumed_ > 0);
	TASK_CHECK(!observer2.events_.empty() && observer2.events_.back().escaped_);
	TASK_CHECK(approx(observer2.events_.back().cumulative_weight_.r_, ok.transport_weight_.r_, 1e-6f));

	// Invalid entry direction is rejected as absorption, not a half-built result.
	MtRng rng3(44u);
	const auto bad = smith_walk::walk(ok_params, vec3(0.f, 0.f, -1.f), rng3, nullptr);
	TASK_CHECK(bad.status_ == smith_walk::SmithWalkStatus::Absorbed && bad.micro_events_ == 0);

	// Two independent caller streams with the same seed must produce identical traces:
	// there is no hidden global/shared RNG, and consumption stays reproducible.
	CollectingObserver det_a, det_b;
	MtRng mt_a(99u), mt_b(99u);
	CountingRng ra(mt_a);
	CountingRng rb(mt_b);
	const auto det_wo = vec3(0.3f, 0.2f, 0.93f);
	const auto det_params = makeParams(0.3f, 0.6f, {{1.f, 1.f, 1.f}}, {{0.f, 0.f, 0.f}}, true);
	const auto det_result_a = smith_walk::walk(det_params, det_wo, ra, &det_a, 8);
	const auto det_result_b = smith_walk::walk(det_params, det_wo, rb, &det_b, 8);
	TASK_CHECK(det_result_a.status_ == det_result_b.status_);
	TASK_CHECK(det_result_a.micro_events_ == det_result_b.micro_events_);
	TASK_CHECK(det_result_a.random_consumed_ == det_result_b.random_consumed_);
	TASK_CHECK(det_a.events_.size() == det_b.events_.size());
	for(size_t i = 0; i < det_a.events_.size(); ++i)
	{
		TASK_CHECK(approx(det_a.events_[i].q_after_, det_b.events_[i].q_after_, 1e-9f));
		for(int c = 0; c < 3; ++c)
		{
			TASK_CHECK(approx(det_a.events_[i].w_after_[c], det_b.events_[i].w_after_[c], 1e-9f));
			TASK_CHECK(approx(det_a.events_[i].micro_normal_[c], det_b.events_[i].micro_normal_[c], 1e-9f));
		}
	}

	// The number of consumed randoms is variable across paths (not a fixed per-call count).
	bool variable = false;
	size_t previous = 0;
	bool have_previous = false;
	for(unsigned seed = 1u; seed <= 40u; ++seed)
	{
		MtRng loop_rng(seed);
		const auto loop_result = smith_walk::walk(makeParams(0.5f, 0.5f, {{1.f, 1.f, 1.f}}, {{0.f, 0.f, 0.f}}, true),
				vec3(std::sin(60.f * k_pi / 180.f), 0.f, std::cos(60.f * k_pi / 180.f)), loop_rng, nullptr);
		if(loop_result.status_ == smith_walk::SmithWalkStatus::Escaped)
		{
			if(have_previous && loop_result.random_consumed_ != previous) variable = true;
			previous = loop_result.random_consumed_;
			have_previous = true;
		}
	}
	printf("RNG diagnostics: deterministic=%s variable-consumption=%s\n", "yes", variable ? "yes" : "no");
	TASK_CHECK(variable);
	return 0;
}

// ---------------------------------------------------------------------------
// C API / production chain tests
// ---------------------------------------------------------------------------

struct ApiCtx
{
	std::vector<std::string> errors;
	std::vector<float> pixels;
	int width = 0, height = 0;
};

void apiLogCallback(yafaray_LogLevel level, size_t, const char *, const char *description, void *data)
{
	auto *ctx = static_cast<ApiCtx *>(data);
	if(level == YAFARAY_LOG_LEVEL_ERROR && description) ctx->errors.emplace_back(description);
}

void apiPixelCallback(const char *layer, int x, int y, float r, float g, float b, float, void *data)
{
	auto *ctx = static_cast<ApiCtx *>(data);
	if(std::strcmp(layer, "Combined") && std::strcmp(layer, "combined")) return;
	if(x < 0 || y < 0 || x >= ctx->width || y >= ctx->height) return;
	const int i = 3 * (y * ctx->width + x);
	ctx->pixels[i] = r;
	ctx->pixels[i + 1] = g;
	ctx->pixels[i + 2] = b;
}

struct SceneKit
{
	yafaray_Logger *logger = nullptr;
	yafaray_Scene *scene = nullptr;
	yafaray_ParamMap *pm = nullptr;
	yafaray_ParamMapList *nodes = nullptr;
	ApiCtx ctx;
};

size_t addSmith(SceneKit &kit, const char *name, float ax, float ay, float eta, float k, bool unit, int budget)
{
	yafaray_clearParamMap(kit.pm);
	yafaray_setParamMapString(kit.pm, "type", "smith_conductor");
	yafaray_setParamMapFloat(kit.pm, "alpha_x", ax);
	yafaray_setParamMapFloat(kit.pm, "alpha_y", ay);
	yafaray_setParamMapColor(kit.pm, "eta", eta, eta, eta, 1.0);
	yafaray_setParamMapColor(kit.pm, "k", k, k, k, 1.0);
	yafaray_setParamMapBool(kit.pm, "unit_fresnel", unit ? YAFARAY_BOOL_TRUE : YAFARAY_BOOL_FALSE);
	yafaray_setParamMapInt(kit.pm, "max_internal_events", budget);
	size_t id = 0;
	const auto flags = yafaray_createMaterial(kit.scene, &id, name, kit.pm, kit.nodes);
	HELPER_CHECK((flags & (YAFARAY_RESULT_ERROR_TYPE_UNKNOWN_PARAM | YAFARAY_RESULT_ERROR_WRONG_PARAM_TYPE | YAFARAY_RESULT_ERROR_WHILE_CREATING)) == 0);
	return id;
}

size_t addDiffuse(SceneKit &kit, const char *name, float r, float g, float b)
{
	yafaray_clearParamMap(kit.pm);
	yafaray_setParamMapString(kit.pm, "type", "shinydiffusemat");
	yafaray_setParamMapColor(kit.pm, "color", r, g, b, 1.0);
	size_t id = 0;
	const auto flags = yafaray_createMaterial(kit.scene, &id, name, kit.pm, kit.nodes);
	HELPER_CHECK((flags & YAFARAY_RESULT_ERROR_WHILE_CREATING) == 0);
	return id;
}

size_t addLight(SceneKit &kit, const char *name, float r, float g, float b)
{
	yafaray_clearParamMap(kit.pm);
	yafaray_setParamMapString(kit.pm, "type", "light_mat");
	yafaray_setParamMapColor(kit.pm, "color", r, g, b, 1.0);
	yafaray_setParamMapFloat(kit.pm, "power", 1.0);
	yafaray_setParamMapBool(kit.pm, "double_sided", YAFARAY_BOOL_TRUE);
	size_t id = 0;
	const auto flags = yafaray_createMaterial(kit.scene, &id, name, kit.pm, kit.nodes);
	HELPER_CHECK((flags & YAFARAY_RESULT_ERROR_WHILE_CREATING) == 0);
	return id;
}

size_t addTriangle(SceneKit &kit, const char *name, std::array<std::array<double, 3>, 3> vertices, size_t material)
{
	yafaray_clearParamMap(kit.pm);
	yafaray_setParamMapString(kit.pm, "type", "mesh");
	size_t object = 0;
	HELPER_CHECK((yafaray_createObject(kit.scene, &object, name, kit.pm) & YAFARAY_RESULT_ERROR_WHILE_CREATING) == 0);
	for(const auto &v : vertices) yafaray_addVertex(kit.scene, object, v[0], v[1], v[2]);
	HELPER_CHECK(yafaray_addTriangle(kit.scene, object, 0, 1, 2, material) == YAFARAY_BOOL_TRUE);
	HELPER_CHECK(yafaray_initObject(kit.scene, object, material) == YAFARAY_BOOL_TRUE);
	return object;
}

void setBackground(SceneKit &kit, float r, float g, float b)
{
	yafaray_clearParamMap(kit.pm);
	yafaray_setParamMapString(kit.pm, "type", "constant");
	yafaray_setParamMapColor(kit.pm, "color", r, g, b, 1.0);
	HELPER_CHECK((yafaray_defineBackground(kit.scene, kit.pm) & YAFARAY_RESULT_ERROR_WHILE_CREATING) == 0);
}

ApiCtx renderKit(SceneKit &kit, int res, int samples, int bounces, bool smith,
		std::array<double, 3> from, std::array<double, 3> to, std::array<double, 3> up)
{
	ApiCtx ctx;
	ctx.width = res;
	ctx.height = res;
	ctx.pixels.assign(3 * res * res, 0.f);

	yafaray_ParamMap *p = yafaray_createParamMap();
	yafaray_setParamMapString(p, "type", "pathtracing");
	yafaray_setParamMapInt(p, "threads", 1);
	yafaray_setParamMapInt(p, "path_samples", samples);
	yafaray_setParamMapInt(p, "bounces", bounces);
	yafaray_setParamMapBool(p, "smith_walk", smith ? YAFARAY_BOOL_TRUE : YAFARAY_BOOL_FALSE);
	yafaray_SurfaceIntegrator *it = yafaray_createSurfaceIntegrator(kit.logger, "it", p);
	HELPER_CHECK(it != nullptr);

	yafaray_clearParamMap(p);
	yafaray_setParamMapInt(p, "width", res);
	yafaray_setParamMapInt(p, "height", res);
	yafaray_setParamMapInt(p, "AA_passes", 1);
	yafaray_setParamMapInt(p, "AA_minsamples", 1);
	yafaray_setParamMapString(p, "filter_type", "box");
	yafaray_Film *film = yafaray_createFilm(kit.logger, it, "film", p);
	HELPER_CHECK(film != nullptr);
	yafaray_setPutPixelCallback(film, apiPixelCallback, &ctx);

	yafaray_clearParamMap(p);
	yafaray_setParamMapString(p, "type", "perspective");
	yafaray_setParamMapInt(p, "resx", res);
	yafaray_setParamMapInt(p, "resy", res);
	yafaray_setParamMapFloat(p, "focal", 1.0);
	yafaray_setParamMapVector(p, "from", from[0], from[1], from[2]);
	yafaray_setParamMapVector(p, "to", to[0], to[1], to[2]);
	yafaray_setParamMapVector(p, "up", up[0], up[1], up[2]);
	HELPER_CHECK((yafaray_defineCamera(film, p) & YAFARAY_RESULT_ERROR_WHILE_CREATING) == 0);

	yafaray_RenderControl *rc = yafaray_createRenderControl();
	yafaray_RenderMonitor *rm = yafaray_createRenderMonitor(nullptr, nullptr, YAFARAY_DISPLAY_CONSOLE_HIDDEN);
	yafaray_setRenderControlForNormalStart(rc);
	HELPER_CHECK(yafaray_preprocessScene(kit.scene, rc, yafaray_checkAndClearSceneModifiedFlags(kit.scene)) == YAFARAY_BOOL_TRUE);
	yafaray_preprocessSurfaceIntegrator(rm, it, rc, kit.scene);
	yafaray_render(rc, rm, it, film);

	yafaray_destroyRenderMonitor(rm);
	yafaray_destroyRenderControl(rc);
	yafaray_destroyFilm(film);
	yafaray_destroySurfaceIntegrator(it);
	yafaray_destroyParamMap(p);
	ctx.errors = kit.ctx.errors;
	return ctx;
}

SceneKit makeKit()
{
	SceneKit kit;
	kit.logger = yafaray_createLogger("smith-test", apiLogCallback, &kit.ctx, YAFARAY_DISPLAY_CONSOLE_HIDDEN);
	kit.scene = yafaray_createScene(kit.logger, "smith scene");
	kit.pm = yafaray_createParamMap();
	kit.nodes = yafaray_createParamMapList();
	return kit;
}

void destroyKit(SceneKit &kit)
{
	yafaray_destroyParamMapList(kit.nodes);
	yafaray_destroyParamMap(kit.pm);
	yafaray_destroyScene(kit.scene);
	yafaray_destroyLogger(kit.logger);
}

bool hasErrorContaining(const ApiCtx &ctx, const char *needle)
{
	for(const auto &message : ctx.errors) if(message.find(needle) != std::string::npos) return true;
	return false;
}

int transport_capi_background_emitter_occluder()
{
	g_helper_ok = true;
	SceneKit kit = makeKit();
	const size_t emitter = addLight(kit, "emitter", 0.3f, 0.6f, 0.9f);
	const size_t black = addDiffuse(kit, "black", 0.0f, 0.0f, 0.0f);
	setBackground(kit, 0.05f, 0.07f, 0.09f);
	// Emitter directly in front of the camera.
	addTriangle(kit, "emit tri", {{ {{-1.0, -1.0, -2.0}}, {{1.0, -1.0, -2.0}}, {{0.0, 1.0, -2.0}} }}, emitter);
	// Black diffuse panel blocking the lower part of the view (no NEE: it must absorb).
	addTriangle(kit, "blocker a", {{ {{-8.0, -8.0, -1.0}}, {{8.0, -8.0, -1.0}}, {{8.0, -0.8, -1.0}} }}, black);
	addTriangle(kit, "blocker b", {{ {{-8.0, -8.0, -1.0}}, {{8.0, -0.8, -1.0}}, {{-8.0, -0.8, -1.0}} }}, black);
	ApiCtx ctx = renderKit(kit, 24, 4, 3, true, {{0, 0, 3}}, {{0, 0, 0}}, {{0, 1, 0}});
	destroyKit(kit);

	const int center = 3 * (12 * 24 + 12);
	const int corner = 0;
	const int bottom = 3 * (21 * 24 + 12);
	printf("CAPI emitter center=(%.4f,%.4f,%.4f) ref=(0.3,0.6,0.9)\n", ctx.pixels[center], ctx.pixels[center + 1], ctx.pixels[center + 2]);
	printf("CAPI background corner=(%.4f,%.4f,%.4f) ref=(0.05,0.07,0.09)\n", ctx.pixels[corner], ctx.pixels[corner + 1], ctx.pixels[corner + 2]);
	printf("CAPI black occluder=(%.6f,%.6f,%.6f)\n", ctx.pixels[bottom], ctx.pixels[bottom + 1], ctx.pixels[bottom + 2]);
	TASK_CHECK(approx(ctx.pixels[center], 0.3f, 0.02f) && approx(ctx.pixels[center + 1], 0.6f, 0.02f) && approx(ctx.pixels[center + 2], 0.9f, 0.02f));
	TASK_CHECK(approx(ctx.pixels[corner], 0.05f, 1e-4f) && approx(ctx.pixels[corner + 1], 0.07f, 1e-4f) && approx(ctx.pixels[corner + 2], 0.09f, 1e-4f));
	TASK_CHECK(ctx.pixels[bottom] < 0.01f && ctx.pixels[bottom + 1] < 0.01f && ctx.pixels[bottom + 2] < 0.01f);
	TASK_CHECK(ctx.errors.empty());
	TASK_CHECK(g_helper_ok);
	return 0;
}

int transport_capi_non_coplanar_macro_bounces()
{
	g_helper_ok = true;
	// Two perpendicular (non-coplanar) unit-Fresnel smith walls forming a corner, plus an
	// emitter panel and a constant background. Rays must continue through real macro events.
	SceneKit kit = makeKit();
	const size_t wall = addSmith(kit, "wall", 0.25f, 0.25f, 1.0f, 0.0f, true, 4096);
	const size_t emitter = addLight(kit, "emitter", 0.8f, 0.2f, 0.1f);
	setBackground(kit, 0.1f, 0.1f, 0.1f);
	// Wall on the y = -1 plane and wall on the x = -1 plane: perpendicular normals.
	addTriangle(kit, "wall y", {{ {{-3.0, -1.0, -3.0}}, {{3.0, -1.0, -3.0}}, {{3.0, -1.0, 3.0}} }}, wall);
	addTriangle(kit, "wall x", {{ {{-1.0, -3.0, -3.0}}, {{-1.0, -3.0, 3.0}}, {{-1.0, 3.0, -3.0}} }}, wall);
	addTriangle(kit, "emitter", {{ {{2.0, 2.0, -3.0}}, {{3.0, 2.0, -3.0}}, {{3.0, 3.0, -3.0}} }}, emitter);

	ApiCtx shallow = renderKit(kit, 24, 4, 1, true, {{0, 0, 2.5}}, {{-0.8, -0.8, 0}}, {{0, 1, 0}});
	ApiCtx deep = renderKit(kit, 24, 4, 4, true, {{0, 0, 2.5}}, {{-0.8, -0.8, 0}}, {{0, 1, 0}});
	destroyKit(kit);

	double mean_shallow = 0.0, mean_deep = 0.0;
	int finite_count = 0;
	for(size_t i = 0; i < shallow.pixels.size(); ++i)
	{
		TASK_CHECK(std::isfinite(deep.pixels[i]));
		mean_shallow += shallow.pixels[i];
		mean_deep += deep.pixels[i];
		if(std::abs(deep.pixels[i] - shallow.pixels[i]) > 1e-5f) ++finite_count;
	}
	mean_shallow /= shallow.pixels.size();
	mean_deep /= deep.pixels.size();
	printf("CAPI non-coplanar corner: shallow mean=%.6f deep mean=%.6f changed-pixels=%d\n", mean_shallow, mean_deep, finite_count);
	// With more macro bounces, unit-Fresnel walls keep transporting energy instead of dropping it.
	TASK_CHECK(mean_deep >= mean_shallow - 1e-6f);
	TASK_CHECK(finite_count > 24); // real continuation changes a substantial part of the image
	TASK_CHECK(deep.errors.empty());
	TASK_CHECK(g_helper_ok);
	return 0;
}

int transport_tangent_covariance()
{
	// Frame covariance at the material/SurfacePoint contract level (no primitive needed).
	const auto frame_check = [](Vec3f n_world, Vec3f wo_world, unsigned seed)
	{
		SurfacePoint sp;
		sp.ng_ = n_world;
		sp.n_ = n_world;
		sp.uvn_ = Vec3f::createCoordsSystem(n_world);
		const auto frame = SmithConductorMaterial::localFrame(sp, wo_world);
		TASK_CHECK(approx(frame[0].lengthSquared(), 1.f, 1e-5f) && approx(frame[1].lengthSquared(), 1.f, 1e-5f) && approx(frame[2].lengthSquared(), 1.f, 1e-5f));
		TASK_CHECK(approx(frame[0] * frame[1], 0.f, 1e-5f) && approx(frame[0] * frame[2], 0.f, 1e-5f) && approx(frame[1] * frame[2], 0.f, 1e-5f));
		const Vec3f cross = frame[0] ^ frame[1];
		TASK_CHECK(approx(cross * frame[2], 1.f, 1e-5f)); // right handed on both sides
		// Local z is the view-normal cosine and is strictly positive on both sides; the frame
		// is an orthonormal rotation, so local and world norms agree.
		const Vec3f wo_local_check = SmithConductorMaterial::toLocal(frame, wo_world);
		TASK_CHECK(wo_local_check[Axis::Z] > 0.f);
		TASK_CHECK(approx(wo_local_check.lengthSquared(), 1.f, 1e-5f));
		TASK_CHECK(approx(wo_local_check[Axis::Z], std::abs(wo_world * n_world), 1e-5f));
		const Vec3f wo_roundtrip = SmithConductorMaterial::toWorld(frame, wo_local_check);
		TASK_CHECK(approx(wo_roundtrip * wo_world, 1.f, 1e-5f));

		const auto params = makeParams(0.15f, 0.6f, {{1.f, 1.f, 1.f}}, {{0.f, 0.f, 0.f}}, true);
		const Vec3f wo_local = SmithConductorMaterial::toLocal(frame, wo_world);
		MtRng rng(seed);
		Vec3f sum_local{{0.f, 0.f, 0.f}};
		Vec3f sum_world{{0.f, 0.f, 0.f}};
		constexpr int n = 8000;
		for(int i = 0; i < n; ++i)
		{
			const auto result = smith_walk::walk(params, wo_local, rng, nullptr);
			TASK_CHECK(result.status_ == smith_walk::SmithWalkStatus::Escaped);
			sum_local = sum_local + result.escaped_dir_;
			sum_world = sum_world + SmithConductorMaterial::toWorld(frame, result.escaped_dir_);
		}
		sum_local /= static_cast<float>(n);
		sum_world /= static_cast<float>(n);
		const Vec3f rotated = SmithConductorMaterial::toWorld(frame, sum_local);
		printf("covariance mean local=(%.5f,%.5f,%.5f) world=(%.5f,%.5f,%.5f) rotated=(%.5f,%.5f,%.5f)\n",
				sum_local[0], sum_local[1], sum_local[2], sum_world[0], sum_world[1], sum_world[2], rotated[0], rotated[1], rotated[2]);
		for(int c = 0; c < 3; ++c) TASK_CHECK(approx(sum_world[c], rotated[c], 0.03f));
		return 0;
	};
	TASK_CHECK(frame_check(vec3(0.f, 0.f, 1.f), vec3(0.2f, 0.1f, 0.97f), 701u) == 0);
	// Back side: incoming direction in the lower hemisphere, the frame normal flips consistently.
	TASK_CHECK(frame_check(vec3(0.f, 0.f, 1.f), vec3(0.2f, 0.1f, -0.97f), 702u) == 0);
	return 0;
}

int transport_budget_failure_and_rejection()
{
	g_helper_ok = true;
	// Budget exceeded through the real C API production chain: the render is canceled and an Error is logged.
	{
		SceneKit kit = makeKit();
		const size_t metal = addSmith(kit, "tight", 0.9f, 0.9f, 1.0f, 0.0f, true, 1);
		setBackground(kit, 0.2f, 0.2f, 0.2f);
		addTriangle(kit, "fill", {{ {{-2.0, -2.0, -1.5}}, {{2.0, -2.0, -1.5}}, {{0.0, 2.0, -1.5}} }}, metal);
		ApiCtx ctx = renderKit(kit, 16, 2, 3, true, {{0, 0, 2}}, {{0, 0, 0}}, {{0, 1, 0}});
		destroyKit(kit);
		printf("CAPI budget errors captured: %zu\n", ctx.errors.size());
		TASK_CHECK(hasErrorContaining(ctx, "max_internal_events"));
	}

	// Invalid material parameters cannot create a half-built material.
	{
		SceneKit kit = makeKit();
		yafaray_clearParamMap(kit.pm);
		yafaray_setParamMapString(kit.pm, "type", "smith_conductor");
		yafaray_setParamMapFloat(kit.pm, "alpha_x", 0.001f);
		yafaray_setParamMapFloat(kit.pm, "alpha_y", 0.5f);
		size_t id = 0;
		const auto flags = yafaray_createMaterial(kit.scene, &id, "bad", kit.pm, kit.nodes);
		TASK_CHECK((flags & YAFARAY_RESULT_ERROR_WHILE_CREATING) != 0);
		TASK_CHECK(hasErrorContaining(kit.ctx, "invalid parameters"));
		destroyKit(kit);
	}

	// Preprocessing explicitly rejects an unsupported material instead of silently going black.
	{
		SceneKit kit = makeKit();
		yafaray_clearParamMap(kit.pm);
		yafaray_setParamMapString(kit.pm, "type", "mirror");
		yafaray_setParamMapColor(kit.pm, "color", 1.0, 1.0, 1.0, 1.0);
		size_t mirror_id = 0;
		TASK_CHECK((yafaray_createMaterial(kit.scene, &mirror_id, "mirror", kit.pm, kit.nodes) & YAFARAY_RESULT_ERROR_WHILE_CREATING) == 0);
		setBackground(kit, 0.1f, 0.1f, 0.1f);
		addTriangle(kit, "mirror tri", {{ {{-1.0, -1.0, -1.5}}, {{1.0, -1.0, -1.5}}, {{0.0, 1.0, -1.5}} }}, mirror_id);
		ApiCtx ctx = renderKit(kit, 12, 1, 2, true, {{0, 0, 2}}, {{0, 0, 0}}, {{0, 1, 0}});
		destroyKit(kit);
		printf("CAPI preprocess rejection errors: %zu\n", ctx.errors.size());
		TASK_CHECK(hasErrorContaining(ctx, "smith_walk"));
	}
	TASK_CHECK(g_helper_ok);
	return 0;
}

int transport_legacy_mode_unchanged()
{
	g_helper_ok = true;
	// smith_walk disabled: the old material values, random flow and path stay in effect.
	SceneKit kit = makeKit();
	const size_t diffuse = addDiffuse(kit, "diffuse", 0.7f, 0.7f, 0.7f);
	const size_t emitter = addLight(kit, "emitter", 0.4f, 0.5f, 0.6f);
	setBackground(kit, 0.03f, 0.03f, 0.03f);
	addTriangle(kit, "emit", {{ {{-1.0, -1.0, -2.0}}, {{1.0, -1.0, -2.0}}, {{0.0, 1.0, -2.0}} }}, emitter);
	addTriangle(kit, "floor", {{ {{-4.0, -4.0, -1.0}}, {{4.0, -4.0, -1.0}}, {{4.0, -0.5, -1.0}} }}, diffuse);
	ApiCtx ctx = renderKit(kit, 24, 4, 3, false, {{0, 0, 3}}, {{0, 0, 0}}, {{0, 1, 0}});
	destroyKit(kit);

	const int center = 3 * (12 * 24 + 12);
	const int corner = 0;
	int finite = 0;
	for(float v : ctx.pixels)
	{
		TASK_CHECK(std::isfinite(v));
		if(v > 0.f) ++finite;
	}
	printf("CAPI legacy mode: emitter center=(%.4f,%.4f,%.4f) bg corner=(%.4f,%.4f,%.4f) non-zero-components=%d\n",
			ctx.pixels[center], ctx.pixels[center + 1], ctx.pixels[center + 2], ctx.pixels[corner], ctx.pixels[corner + 1], ctx.pixels[corner + 2], finite);
	TASK_CHECK(approx(ctx.pixels[center], 0.4f, 0.02f) && approx(ctx.pixels[center + 1], 0.5f, 0.02f) && approx(ctx.pixels[center + 2], 0.6f, 0.02f));
	TASK_CHECK(approx(ctx.pixels[corner], 0.03f, 1e-4f));
	TASK_CHECK(finite > 0);
	TASK_CHECK(ctx.errors.empty());
	TASK_CHECK(g_helper_ok);
	return 0;
}

} // namespace

const struct task_case task_cases[] = {
	{"height", "cdf_laws", height_cdf_laws},
	{"height", "escape_vertical_horizontal_near_normal", height_escape_vertical_horizontal_near_normal},
	{"height", "multi_turn_continuity", height_multi_turn_continuity},
	{"scattering", "visible_normal_quadrature", scattering_visible_normal_quadrature},
	{"scattering", "sampler_moments", scattering_sampler_moments},
	{"scattering", "fresnel_complex_reference", scattering_fresnel_reference},
	{"scattering", "reflection_geometry", scattering_reflection_geometry},
	{"transport", "furnace_conservation", transport_furnace_conservation},
	{"transport", "real_ior_no_cheats", transport_real_ior_no_cheats},
	{"transport", "status_diagnostics_observer", transport_status_diagnostics_observer},
	{"transport", "capi_background_emitter_occluder", transport_capi_background_emitter_occluder},
	{"transport", "capi_non_coplanar_macro_bounces", transport_capi_non_coplanar_macro_bounces},
	{"transport", "tangent_rotation_covariance", transport_tangent_covariance},
	{"transport", "budget_failure_and_rejection", transport_budget_failure_and_rejection},
	{"transport", "legacy_mode_unchanged", transport_legacy_mode_unchanged},
};
const size_t task_case_count = sizeof(task_cases) / sizeof(task_cases[0]);
