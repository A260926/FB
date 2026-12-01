/****************************************************************************
 *      material_smith_conductor.cc: anisotropic GGX random-walk conductor
 *      with a continuous Smith height field.
 *
 *      This is part of the libYafaRay package
 *
 *      This library is free software; you can redistribute it and/or
 *      modify it under the terms of the GNU Lesser General Public
 *      License as published by the Free Software Foundation; either
 *      version 2.1 of the License, or (at your option) any later version.
 *
 *      This library is distributed in the hope that it will be useful,
 *      but WITHOUT ANY WARRANTY; without even the implied warranty of
 *      MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 *      Lesser General Public License for more details.
 *
 *      You should have received a copy of the GNU Lesser General Public
 *      License along with this library; if not, write to the Free Software
 *      Foundation,Inc., 59 Temple Place, Suite 330, Boston, MA 02111-1307 USA
 */

#include "material/material_smith_conductor.h"
#include "scene/scene.h"
#include "geometry/surface.h"
#include "geometry/ray.h"
#include "param/param.h"
#include "param/param_result.h"
#include "sampler/sample.h"
#include "math/random.h"
#include "common/logger.h"
#include "material/sample.h"

#include <algorithm>
#include <limits>

namespace yafaray {

namespace {

constexpr float min_positive = 1.0e-30f;

/*! GGX micro-normal distribution, evaluated at a local micro-normal with m.z > 0. */
inline float ggxDistribution(const Vec3f &m, float alpha_x, float alpha_y)
{
	if(m[Axis::Z] <= 0.f) return 0.f;
	const float x{ m[Axis::X] / alpha_x };
	const float y{ m[Axis::Y] / alpha_y };
	const float w{ x * x + y * y + m[Axis::Z] * m[Axis::Z] };
	return 1.f / (math::num_pi<> * alpha_x * alpha_y * w * w);
}

/*! projected(v) = (v.z + sqrt(v.z^2 + ax^2 v.x^2 + ay^2 v.y^2)) / 2 */
inline float projected(const Vec3f &v, float alpha_x, float alpha_y)
{
	const float root{ math::sqrt(std::max(0.f, v[Axis::Z] * v[Axis::Z] + alpha_x * alpha_x * v[Axis::X] * v[Axis::X] + alpha_y * alpha_y * v[Axis::Y] * v[Axis::Y])) };
	return 0.5f * (v[Axis::Z] + root);
}

/*! Visible-normal density D(m) * max(-w.m, 0) / projected(-w), normalised over the +z hemisphere. */
inline float visibleNormalDensity(const Vec3f &m, const Vec3f &w_incoming, float alpha_x, float alpha_y)
{
	const float cos_incoming{ -(w_incoming * m) };
	if(cos_incoming <= 0.f || m[Axis::Z] <= 0.f) return 0.f;
	return ggxDistribution(m, alpha_x, alpha_y) * cos_incoming / projected(-w_incoming, alpha_x, alpha_y);
}

/*! Sample the visible-normal density with the generalized GGX visible-normal sampler.
    This is Heitz's orthonormal-frame construction applied to the anisotropic visible slope
    space, then mapped back to the local +z hemisphere. */
Vec3f sampleVisibleNormal(const Vec3f &w_incoming, float alpha_x, float alpha_y, float u_1, float u_2)
{
	Vec3f visible{{ alpha_x * (-w_incoming[Axis::X]), alpha_y * (-w_incoming[Axis::Y]), -w_incoming[Axis::Z] }};
	const float length_squared{ visible.lengthSquared() };
	if(length_squared > 0.f)
	{
		visible *= 1.f / math::sqrt(length_squared);
	}
	else
	{
		// Degenerate: fall back to the +z axis as the incident hemisphere.
		visible = Vec3f{{0.f, 0.f, 1.f}};
	}
	Vec3f tangent_1;
	if(visible[Axis::X] * visible[Axis::X] + visible[Axis::Y] * visible[Axis::Y] > 0.f)
	{
		const float inv_root{ 1.f / math::sqrt(visible[Axis::X] * visible[Axis::X] + visible[Axis::Y] * visible[Axis::Y]) };
		tangent_1 = Vec3f{{ -visible[Axis::Y] * inv_root, visible[Axis::X] * inv_root, 0.f }};
	}
	else tangent_1 = Vec3f{{1.f, 0.f, 0.f}};
	const Vec3f tangent_2{ visible ^ tangent_1 };

	const float r{ math::sqrt(std::min(1.f, std::max(0.f, u_1))) };
	const float phi{ math::mult_pi_by_2<> * u_2 };
	const float t_1{ r * math::cos(phi) };
	float t_2{ r * math::sin(phi) };
	const float s{ 0.5f * (1.f + visible[Axis::Z]) };
	t_2 = (1.f - s) * math::sqrt(std::max(0.f, 1.f - t_1 * t_1)) + s * t_2;
	const float z_squared{ std::max(0.f, 1.f - t_1 * t_1 - t_2 * t_2) };
	const float z{ math::sqrt(z_squared) };
	const Vec3f normal{ t_1 * tangent_1 + t_2 * tangent_2 + z * visible };
	Vec3f micro_normal{{ alpha_x * normal[Axis::X], alpha_y * normal[Axis::Y], std::max(0.f, normal[Axis::Z]) }};
	const float micro_length{ micro_normal.length() };
	if(micro_length > 0.f) micro_normal *= 1.f / micro_length;
	else micro_normal = Vec3f{{0.f, 0.f, 1.f}};
	return micro_normal;
}

/*! Exact unpolarised Fresnel reflectance of a complex conductor, per channel. */
inline float fresnelReflectanceChannel(float cos_incident, float eta, float extinction)
{
	const float cos_1{ std::max(0.f, std::min(1.f, cos_incident)) };
	const float eta_squared{ eta * eta };
	const float k_squared{ extinction * extinction };
	const float t_0{ eta_squared - k_squared - (1.f - cos_1 * cos_1) };
	const float a_squared_plus_b_squared{ math::sqrt(t_0 * t_0 + 4.f * eta_squared * k_squared) };
	const float t_1{ a_squared_plus_b_squared + cos_1 * cos_1 };
	const float a{ math::sqrt(std::max(0.f, 0.5f * (a_squared_plus_b_squared + t_0))) };
	const float t_2{ 2.f * cos_1 * a };
	const float den_s{ t_1 + t_2 };
	const float r_s{ den_s > 0.f ? (t_1 - t_2) / den_s : 0.f };
	const float t_3{ cos_1 * cos_1 * a_squared_plus_b_squared + (1.f - cos_1 * cos_1) * (1.f - cos_1 * cos_1) };
	const float t_4{ t_2 * (1.f - cos_1 * cos_1) };
	const float den_p{ t_3 + t_4 };
	const float r_p{ den_p > 0.f ? r_s * (t_3 - t_4) / den_p : 0.f };
	const float reflectance{ 0.5f * (r_s + r_p) };
	return std::max(0.f, std::min(1.f, reflectance));
}

inline bool finiteRgb(const Rgb &color)
{
	return std::isfinite(color.r_) && std::isfinite(color.g_) && std::isfinite(color.b_);
}

/*! Uniform stream that walks a caller-supplied stream. It rejects exact 0 and 1 so the
    analytic height transitions never see log(0) or a degenerate uniform. */
class StrictUnitStream final
{
	public:
		explicit StrictUnitStream(SmithWalkRandomStream &stream) : stream_(stream) { }
		float next()
		{
			float value{ stream_.next() };
			if(!(value > 0.f) || !(value < 1.f)) value = 0.5f;
			++draws_;
			return value;
		}
		unsigned long long draws() const { return draws_; }
	private:
		SmithWalkRandomStream &stream_;
		unsigned long long draws_{0};
};

/*! Advance the height coordinate. Returns true when the walk escapes the field.
    - w.z > 0: no-collision probability from q to q' >= q is (q/q')^a, escape at q' = 1.
    - w.z < 0: no-collision probability to q' <= q is (q'/q)^(1+a), never escapes.
    - w.z = 0: continuous limit; height is unchanged and a collision happens at that height.
    Exact vertical-up (w.x = w.y = 0, w.z > 0) escapes immediately. */
bool advanceHeight(float &height, const Vec3f &w, float alpha_x, float alpha_y, float uniform, SmithWalkStatus &status)
{
	const float w_z{ w[Axis::Z] };
	const float w_x{ w[Axis::X] };
	const float w_y{ w[Axis::Y] };
	if(w_z > 0.f)
	{
		if(w_x == 0.f && w_y == 0.f) return true; // Exact vertical up: cross to q = 1.
		const float root{ math::sqrt(1.f + (alpha_x * alpha_x * w_x * w_x + alpha_y * alpha_y * w_y * w_y) / (w_z * w_z)) };
		const float a{ 0.5f * (root - 1.f) };
		if(!(a > 0.f)) return (uniform >= height); // Numerically degenerate (alpha -> 0); treat as deterministic.
		if(!(height > 0.f)) return false;
		// q' = q / u^(1/a); escapes when q' >= 1, i.e. log(q) - log(u)/a >= 0.
		const float log_height{ std::log(height) - std::log(uniform) / a };
		if(log_height >= 0.f) return true;
		height = std::exp(log_height);
		return false;
	}
	else if(w_z < 0.f)
	{
		const float root{ math::sqrt(1.f + (alpha_x * alpha_x * w_x * w_x + alpha_y * alpha_y * w_y * w_y) / (w_z * w_z)) };
		const float b{ 0.5f * (root - 1.f) };
		const float log_height{ std::log(std::max(height, min_positive)) + std::log(uniform) / (1.f + b) };
		if(log_height < std::log(min_positive)) height = min_positive;
		else height = std::exp(log_height);
		return false;
	}
	else
	{
		// Exactly horizontal: same process in the limit, keep the height and collide there.
		(void)uniform;
		(void)status;
		return false;
	}
}

} //namespace

bool smithConductorParametersValid(float alpha_x, float alpha_y, const Rgb &eta, const Rgb &extinction, const Rgb &weight_limit)
{
	const bool alpha_ok{ std::isfinite(alpha_x) && std::isfinite(alpha_y) && alpha_x >= SmithConductorMaterial::alpha_min_ && alpha_x <= SmithConductorMaterial::alpha_max_ && alpha_y >= SmithConductorMaterial::alpha_min_ && alpha_y <= SmithConductorMaterial::alpha_max_ };
	if(!alpha_ok) return false;
	const auto channel_ok_eta{[](float value) { return std::isfinite(value) && value > 0.f; }};
	const auto channel_ok_k{[](float value) { return std::isfinite(value) && value >= 0.f; }};
	if(!channel_ok_eta(eta.r_) || !channel_ok_eta(eta.g_) || !channel_ok_eta(eta.b_)) return false;
	if(!channel_ok_k(extinction.r_) || !channel_ok_k(extinction.g_) || !channel_ok_k(extinction.b_)) return false;
	(void)weight_limit;
	return true;
}

Rgb smithConductorFresnel(float cos_incident, const Rgb &eta, const Rgb &extinction)
{
	return Rgb{
		fresnelReflectanceChannel(cos_incident, eta.r_, extinction.r_),
		fresnelReflectanceChannel(cos_incident, eta.g_, extinction.g_),
		fresnelReflectanceChannel(cos_incident, eta.b_, extinction.b_) };
}

SmithConductorFrame SmithConductorFrame::build(const Vec3f &normal_geometry, const Vec3f &normal, const Vec3f &tangent_u, const Vec3f &tangent_v, const Vec3f &wo)
{
	SmithConductorFrame frame;
	frame.back_facing_ = normal_geometry * wo < 0.f;
	// Consistent back-face rule: orient the geometric normal toward the incoming macro
	// hemisphere and negate one tangent axis together with it. The triple (u, v, n) then
	// stays right handed, each anisotropy axis remains on the same physical surface line,
	// and a macro direction in the incoming hemisphere always maps to +z in local space.
	Vec3f n{ frame.back_facing_ ? -normal_geometry : normal_geometry };
	const float n_length{ n.length() };
	if(n_length > 0.f) n *= 1.f / n_length;
	else n = Vec3f{{0.f, 0.f, 1.f}};
	frame.n_ = n;
	const float orientation{ frame.back_facing_ ? -1.f : 1.f };
	Vec3f u{ tangent_u * orientation };
	u = u - n * (u * n);
	const float u_length{ u.length() };
	if(u_length > 1.f / 1024.f && u_length > 0.f) frame.u_ = u * (1.f / u_length);
	else frame.u_ = Vec3f::createCoordsSystem(n).u_;
	Vec3f v{ tangent_v };
	v = v - n * (v * n);
	const float v_length{ v.length() };
	if(v_length > 1.f / 1024.f && v_length > 0.f) frame.v_ = v * (1.f / v_length);
	else frame.v_ = n ^ frame.u_;
	// Enforce exact orthonormality while keeping the caller's v tangent direction sign.
	Vec3f v_ortho{ n ^ frame.u_ };
	const float v_ortho_length{ v_ortho.length() };
	if(v_ortho_length > 0.f) v_ortho *= 1.f / v_ortho_length;
	else v_ortho = Vec3f{{0.f, 1.f, 0.f}};
	if(frame.v_ * v_ortho < 0.f) v_ortho = -v_ortho;
	frame.v_ = v_ortho;
	// Same for u against the v-derived orthogonal direction.
	Vec3f u_ortho{ frame.v_ ^ n };
	const float u_ortho_length{ u_ortho.length() };
	if(u_ortho_length > 0.f) u_ortho *= 1.f / u_ortho_length;
	else u_ortho = frame.u_;
	if(frame.u_ * u_ortho < 0.f) u_ortho = -u_ortho;
	frame.u_ = u_ortho;
	return frame;
}

bool smithWalkRun(const Vec3f &wo_local, float alpha_x, float alpha_y, const Rgb &eta, const Rgb &extinction, bool unit_fresnel,
		SmithWalkRandomStream &random_stream, int max_internal_events, SmithWalkResult &result, SmithWalkObserver *observer)
{
	result = SmithWalkResult{};
	Rgb weight_limit{1.f};
	if(!smithConductorParametersValid(alpha_x, alpha_y, eta, extinction, weight_limit)) return false;
	if(max_internal_events < 1 || max_internal_events > SmithConductorMaterial::max_internal_events_limit_)
	{
		result.status_ = SmithWalkStatus::BudgetExceeded;
		return false;
	}
	const float wo_length_squared{ wo_local.lengthSquared() };
	if(!(wo_length_squared > 0.f) || !std::isfinite(wo_length_squared)) return false;
	const Vec3f wo{ wo_local * (1.f / math::sqrt(wo_length_squared)) };
	// The walk entry is defined only for a macro direction in the oriented upper hemisphere.
	if(!(wo[Axis::Z] > 0.f))
	{
		result.status_ = SmithWalkStatus::Absorbed;
		return false;
	}

	StrictUnitStream stream{ random_stream };
	float height{ 1.f };
	Vec3f w{ -wo };
	Rgb weight{ 1.f };
	int events{ 0 };
	while(true)
	{
		SmithWalkStatus status{ SmithWalkStatus::Escaped };
		const float uniform{ stream.next() };
		if(advanceHeight(height, w, alpha_x, alpha_y, uniform, status))
		{
			result.status_ = SmithWalkStatus::Escaped;
			result.direction_ = w;
			result.weight_ = weight;
			result.micro_events_ = events;
			result.random_draws_ = stream.draws();
			return !weight.isBlack() && finiteRgb(weight);
		}
		if(status == SmithWalkStatus::Absorbed)
		{
			result.status_ = SmithWalkStatus::Absorbed;
			result.micro_events_ = events;
			result.random_draws_ = stream.draws();
			return false;
		}
		if(events >= max_internal_events)
		{
			result.status_ = SmithWalkStatus::BudgetExceeded;
			result.micro_events_ = events;
			result.random_draws_ = stream.draws();
			return false;
		}
		const float u_1{ stream.next() };
		const float u_2{ stream.next() };
		const Vec3f incoming{ w };
		const Vec3f micro_normal{ sampleVisibleNormal(w, alpha_x, alpha_y, u_1, u_2) };
		const float cos_incident{ std::max(0.f, -(w * micro_normal)) };
		Rgb fresnel{ 1.f };
		if(!unit_fresnel) fresnel = smithConductorFresnel(cos_incident, eta, extinction);
		weight *= fresnel;
		Vec3f outgoing{ w - micro_normal * (2.f * (w * micro_normal)) };
		const float outgoing_length_squared{ outgoing.lengthSquared() };
		if(!(outgoing_length_squared > 0.f) || !std::isfinite(outgoing_length_squared))
		{
			result.status_ = SmithWalkStatus::Absorbed;
			result.micro_events_ = events;
			result.random_draws_ = stream.draws();
			return false;
		}
		outgoing *= 1.f / math::sqrt(outgoing_length_squared);
		w = outgoing;
		++events;
		if(observer) observer->microEvent(static_cast<size_t>(events - 1), height, incoming, micro_normal, w, weight, fresnel);
		// The path continues even into the lower macro hemisphere: that is a shadowing
		// ray in the micro-model, not absorption.
	}
}

std::map<std::string, const ParamMeta *> SmithConductorMaterial::Params::getParamMetaMap()
{
	auto param_meta_map{ParentClassType_t::Params::getParamMetaMap()};
	PARAM_META(alpha_x_);
	PARAM_META(alpha_y_);
	PARAM_META(eta_);
	PARAM_META(k_);
	PARAM_META(unit_fresnel_);
	PARAM_META(max_internal_events_);
	return param_meta_map;
}

SmithConductorMaterial::Params::Params(ParamResult &param_result, const ParamMap &param_map)
{
	PARAM_LOAD(alpha_x_);
	PARAM_LOAD(alpha_y_);
	PARAM_LOAD(eta_);
	PARAM_LOAD(k_);
	PARAM_LOAD(unit_fresnel_);
	PARAM_LOAD(max_internal_events_);
	if(!smithConductorParametersValid(alpha_x_, alpha_y_, eta_, k_, Rgb{1.f}))
	{
		param_result.flags_ |= ResultFlags{YAFARAY_RESULT_ERROR_WRONG_PARAM_TYPE};
		param_result.wrong_type_params_.emplace_back(std::string{"smith_conductor alpha/eta/k out of range or non-finite"});
	}
	if(max_internal_events_ < 1 || max_internal_events_ > SmithConductorMaterial::max_internal_events_limit_)
	{
		param_result.flags_ |= ResultFlags{YAFARAY_RESULT_ERROR_WRONG_PARAM_TYPE};
		param_result.wrong_type_params_.emplace_back(std::string{"smith_conductor max_internal_events out of range [1,1000000]"});
	}
}

ParamMap SmithConductorMaterial::getAsParamMap(bool only_non_default) const
{
	auto param_map{ParentClassType_t::getAsParamMap(only_non_default)};
	param_map.setParam("type", type().print());
	PARAM_SAVE(alpha_x_);
	PARAM_SAVE(alpha_y_);
	PARAM_SAVE(eta_);
	PARAM_SAVE(k_);
	PARAM_SAVE(unit_fresnel_);
	PARAM_SAVE(max_internal_events_);
	return param_map;
}

std::pair<std::unique_ptr<Material>, ParamResult> SmithConductorMaterial::factory(Logger &logger, const Scene &scene, const std::string &name, const ParamMap &param_map, const std::list<ParamMap> &nodes_param_maps)
{
	(void)nodes_param_maps; // This scope deliberately has no texture/shader nodes.
	auto param_result{class_meta::check<Params>(param_map, {"type"}, {})};
	// Reject any texture/shader node list outright: only the texture-free configuration is supported.
	if(!nodes_param_maps.empty())
	{
		logger.logError(getClassName(), " '", name, "': shader node lists are not supported by this material in this scope.");
		return {nullptr, ParamResult{YAFARAY_RESULT_ERROR_WHILE_CREATING}};
	}
	// Reject unknown parameters loudly instead of silently keeping defaults.
	if(!param_result.unknown_params_.empty())
	{
		logger.logError(getClassName(), " '", name, "': unknown parameters are not accepted for this material in this scope.");
		return {nullptr, ParamResult{ResultFlags{YAFARAY_RESULT_ERROR_WHILE_CREATING | YAFARAY_RESULT_WARNING_UNKNOWN_PARAM}}};
	}
	if(param_result.hasError())
	{
		logger.logError(getClassName(), " '", name, "': invalid parameter types.");
		return {nullptr, ParamResult{ResultFlags{param_result.flags_.value() | YAFARAY_RESULT_ERROR_WHILE_CREATING}}};
	}
	auto material{std::make_unique<SmithConductorMaterial>(logger, param_result, param_map, scene.getMaterials())};
	if(param_result.hasError())
	{
		logger.logError(getClassName(), " '", name, "': invalid numeric parameter range; refusing to create a half-built material.");
		return {nullptr, ParamResult{ResultFlags{param_result.flags_.value() | YAFARAY_RESULT_ERROR_WHILE_CREATING}}};
	}
	if(logger.isDebug()) logger.logDebug("**" + getClassName() + " params_:\n" + material->getAsParamMap(true).print());
	if(param_result.notOk()) logger.logWarning(param_result.print<ThisClassType_t>(name, {"type"}));
	return {std::move(material), param_result};
}

SmithConductorMaterial::SmithConductorMaterial(Logger &logger, ParamResult &param_result, const ParamMap &param_map, const Items <Material> &materials) :
		ParentClassType_t{logger, param_result, param_map, materials}, params_{param_result, param_map}
{
	bsdf_flags_ = BsdfFlags::Glossy | BsdfFlags::Reflect;
}

std::unique_ptr<const MaterialData> SmithConductorMaterial::initBsdf(SurfacePoint &sp, const Camera *camera) const
{
	(void)sp; (void)camera;
	return std::make_unique<MaterialData_t>(bsdf_flags_, 0);
}

Rgb SmithConductorMaterial::eval(const MaterialData *mat_data, const SurfacePoint &sp, const Vec3f &wo, const Vec3f &wl, BsdfFlags bsdfs, bool force_eval) const
{
	(void)mat_data; (void)sp; (void)wo; (void)wl; (void)bsdfs; (void)force_eval;
	// The random-walk transport weight is not a BSDF value; evaluation is intentionally empty.
	return Rgb{0.f};
}

/*! Legacy Material interface adapter. The complete micro-path transport weight is returned
    through \a w and the returned BSDF colour is the flat transport color, so a legacy caller
    multiplies the direction once by \a w and never by eval/pdf. Only the explicit
    smith_walk PathIntegrator mode uses sampleMicroPath directly. */
Rgb SmithConductorMaterial::sample(const MaterialData *mat_data, const SurfacePoint &sp, const Vec3f &wo, Vec3f &wi, Sample &s, float &w, bool chromatic, float wavelength, const Camera *camera) const
{
	(void)mat_data; (void)chromatic; (void)wavelength; (void)camera;
	const SmithConductorFrame frame{ SmithConductorFrame::build(sp.ng_, sp.n_, sp.uvn_.u_, sp.uvn_.v_, wo) };
	const Vec3f wo_local{{ (wo * frame.u_), (wo * frame.v_), (wo * frame.n_) }};
	// The two legacy uniforms are already in (0,1); the rest of the stream is a deterministic
	// Sobol-like extension through a small linear-congruential generator seeded only by them,
	// so no global RNG is touched.
	struct LegacyStream final : public SmithWalkRandomStream
	{
		LegacyStream(float s_1, float s_2) : state_{ static_cast<unsigned long long>(s_1 * 4294967295.0f) ^ (static_cast<unsigned long long>(s_2 * 4294967295.0f) << 32) } { }
		float next() override
		{
			state_ = state_ * 6364136223846793005ull + 1442695040888963407ull;
			const unsigned int bits{ static_cast<unsigned int>(state_ >> 33) };
			return static_cast<float>(bits) / 4294967296.0f;
		}
		unsigned long long state_;
	} stream{ s.s_1_, s.s_2_ };
	SmithWalkResult result;
	w = 0.f;
	s.pdf_ = 0.f;
	s.sampled_flags_ = BsdfFlags::None;
	const bool escaped{ sampleMicroPath(wo_local, stream, nullptr, result) };
	if(!escaped || result.status_ != SmithWalkStatus::Escaped)
	{
		wi = Vec3f{0.f};
		return Rgb{0.f};
	}
	wi = frame.u_ * result.direction_[Axis::X] + frame.v_ * result.direction_[Axis::Y] + frame.n_ * result.direction_[Axis::Z];
	wi.normalize();
	w = 1.f; // Legacy callers multiply by w; the returned colour already carries the full weight.
	s.sampled_flags_ = BsdfFlags::Glossy | BsdfFlags::Reflect;
	return result.weight_;
}

float SmithConductorMaterial::pdf(const MaterialData *mat_data, const SurfacePoint &sp, const Vec3f &wo, const Vec3f &wi, BsdfFlags bsdfs) const
{
	(void)mat_data; (void)sp; (void)wo; (void)wi; (void)bsdfs;
	// There is no marginal macro-direction pdf for the hidden micro-path; must not be used.
	return 0.f;
}

bool SmithConductorMaterial::sampleMicroPath(const Vec3f &wo_local, SmithWalkRandomStream &random_stream, SmithWalkObserver *observer, SmithWalkResult &result) const
{
	return smithWalkRun(wo_local, params_.alpha_x_, params_.alpha_y_, params_.eta_, params_.k_, params_.unit_fresnel_, random_stream, params_.max_internal_events_, result, observer);
}

Rgb SmithConductorMaterial::getReflectivity(FastRandom &fast_random, const MaterialData *mat_data, const SurfacePoint &sp, BsdfFlags flags, bool chromatic, float wavelength, const Camera *camera) const
{
	(void)fast_random; (void)mat_data; (void)sp; (void)flags; (void)chromatic; (void)wavelength; (void)camera;
	// Used only for radiance-map construction; use unit-weight reflectivity preview.
	if(params_.unit_fresnel_) return Rgb{1.f};
	return smithConductorFresnel(0.5f, params_.eta_, params_.k_);
}

} //namespace yafaray
