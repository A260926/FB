/****************************************************************************
 *      material_smith_conductor.cc
 *
 *      Continuous Smith height-field random walk on an anisotropic GGX conductor.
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
#include "geometry/surface.h"
#include "material/sample.h"
#include "param/param.h"
#include "scene/scene.h"
#include <cmath>
#include <limits>

namespace yafaray
{

namespace
{

constexpr float k_horizontal_epsilon = 1e-8f;
constexpr float k_q_top = 0.99999994f;  // largest representable height CDF below 1, keeps q in (0,1)
constexpr float k_q_min = 1e-12f;      // continuous floor for descending segments

//! Random stream wrapper that counts every consumed (0,1) uniform number.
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

/*! Smith slope parameter a(w) = [sqrt(1 + (ax^2 wx^2 + ay^2 wy^2)/wz^2) - 1] / 2.
 *  Returned as a double because it diverges toward grazing angles and drives the
 *  continuous height exponents. */
double smithSlopeParameter(const smith_walk::SmithConductorParams &params, const Vec3f &w)
{
	const double mu = std::abs(static_cast<double>(w[Axis::Z]));
	const double slope = static_cast<double>(params.alpha_x_) * params.alpha_x_ * w[Axis::X] * w[Axis::X]
			+ static_cast<double>(params.alpha_y_) * params.alpha_y_ * w[Axis::Y] * w[Axis::Y];
	if(mu <= static_cast<double>(k_horizontal_epsilon)) return std::numeric_limits<double>::infinity();
	return 0.5 * (std::sqrt(1.0 + slope / (mu * mu)) - 1.0);
}

} // namespace

namespace smith_walk
{

float ndfGgx(const SmithConductorParams &params, const Vec3f &m)
{
	if(m[Axis::Z] <= 0.f) return 0.f;
	const float mx = m[Axis::X] / params.alpha_x_;
	const float my = m[Axis::Y] / params.alpha_y_;
	const float t = mx * mx + my * my + m[Axis::Z] * m[Axis::Z];
	const float denominator = math::num_pi<> * params.alpha_x_ * params.alpha_y_ * t * t;
	return 1.f / denominator;
}

float smithProjected(const SmithConductorParams &params, const Vec3f &v)
{
	const float inside = params.alpha_x_ * params.alpha_x_ * v[Axis::X] * v[Axis::X]
			+ params.alpha_y_ * params.alpha_y_ * v[Axis::Y] * v[Axis::Y]
			+ v[Axis::Z] * v[Axis::Z];
	return 0.5f * (v[Axis::Z] + math::sqrt(inside));
}

Vec3f sampleVisibleMicroNormal(const SmithConductorParams &params, const Vec3f &w, smith_walk::SmithRng &rng)
{
	// Heitz (2018) "Sampling the GGX Distribution of Visible Normals", Listing 1.
	// The collision density D(m) max(-w.m,0)/projected(-w) is the standard VNDF for the
	// view vector v = -w; the listing is driven by v and remains valid for either sign of w.z.
	const Vec3f view = -w;
	// Step 1: view direction in the hemisphere (stretched) configuration, multiplying by alpha.
	Vec3f v_hemi{{view[Axis::X] * params.alpha_x_, view[Axis::Y] * params.alpha_y_, view[Axis::Z]}};
	v_hemi.normalize();

	// Step 2: orthonormal basis around the stretched view direction (never a global-z frame).
	Vec3f t_1;
	const float tangent_length_sq = v_hemi[Axis::X] * v_hemi[Axis::X] + v_hemi[Axis::Y] * v_hemi[Axis::Y];
	if(tangent_length_sq > 1e-12f)
	{
		t_1 = {{-v_hemi[Axis::Y], v_hemi[Axis::X], 0.f}};
		t_1 /= math::sqrt(tangent_length_sq);
	}
	else t_1 = {{1.f, 0.f, 0.f}};
	const Vec3f t_2{v_hemi ^ t_1};

	// Step 3: uniform point on the unit disk, then the stereographic hemisphere correction.
	const float radius = math::sqrt(std::max(0.f, std::min(1.f, rng.next())));
	const float phi = math::mult_pi_by_2<> * rng.next();
	float p_1 = radius * math::cos(phi);
	float p_2 = radius * math::sin(phi);
	const float hemisphere_mix = 0.5f * (1.f + v_hemi[Axis::Z]);
	p_2 = (1.f - hemisphere_mix) * math::sqrt(std::max(0.f, 1.f - p_1 * p_1)) + hemisphere_mix * p_2;
	const float n_z = math::sqrt(std::max(0.f, 1.f - p_1 * p_1 - p_2 * p_2));
	const Vec3f n_hemi = p_1 * t_1 + p_2 * t_2 + n_z * v_hemi;

	// Step 4: back to the ellipsoid configuration; visible normals always face +z.
	Vec3f m{{
		n_hemi[Axis::X] * params.alpha_x_,
		n_hemi[Axis::Y] * params.alpha_y_,
		n_hemi[Axis::Z]
	}};
	m.normalize();
	if(m[Axis::Z] <= 0.f) m[Axis::Z] = std::abs(m[Axis::Z]);
	return m;
}

float visibleMicroNormalPdf(const SmithConductorParams &params, const Vec3f &w, const Vec3f &m)
{
	if(m[Axis::Z] <= 0.f) return 0.f;
	// The collision density for forward direction w is D(m) max(-w.m,0) / projected(-w).
	const float projection = smithProjected(params, -w);
	if(projection <= 0.f) return 0.f;
	const float cos_w_m = std::max(0.f, -(w * m));
	return ndfGgx(params, m) * cos_w_m / projection;
}

Rgb fresnelConductor(const SmithConductorParams &params, float cos_incident)
{
	if(params.unit_fresnel_) return Rgb{1.f};
	const float c = std::max(0.f, std::min(1.f, cos_incident));
	std::array<float, 3> result{{1.f, 1.f, 1.f}};
	for(int channel = 0; channel < 3; ++channel)
	{
		const double eta = params.eta_[channel];
		const double k = params.k_[channel];
		const double eta_sq = eta * eta - k * k;
		const double two_eta_k = 2.0 * eta * k;
		// z = eta_complex^2 + c^2 - 1, take its complex square root g = a + i b
		const double z_real = eta_sq + static_cast<double>(c) * c - 1.0;
		const double z_imag = two_eta_k;
		const double z_modulus = std::sqrt(z_real * z_real + z_imag * z_imag);
		const double a = std::sqrt(std::max(0.0, 0.5 * (z_modulus + z_real)));
		const double b = std::sqrt(std::max(0.0, 0.5 * (z_modulus - z_real)));
		// s polarization: r_s = (c - g) / (c + g)
		const double r_s = ((c - a) * (c - a) + b * b) / ((c + a) * (c + a) + b * b);
		// p polarization: r_p = (g - c*eta^2) / (g + c*eta^2)
		const double num_real = a - c * eta_sq;
		const double num_imag = b - c * two_eta_k;
		const double den_real = a + c * eta_sq;
		const double den_imag = b + c * two_eta_k;
		const double r_p = (num_real * num_real + num_imag * num_imag) / (den_real * den_real + den_imag * den_imag);
		result[channel] = static_cast<float>(std::max(0.0, std::min(1.0, 0.5 * (r_s + r_p))));
	}
	return {result[0], result[1], result[2]};
}

HeightStep sampleHeightStep(const SmithConductorParams &params, const Vec3f &w, float q_in, float xi)
{
	HeightStep step;
	const double q = static_cast<double>(q_in);
	const double one_minus_xi = 1.0 - static_cast<double>(xi);
	const double a = smithSlopeParameter(params, w);
	if(w[Axis::Z] > 0.f)
	{
		// Upward collision CDF: xi = 1 - (q/q')^a, hence q' = q * (1-xi)^(-1/a).
		// Exact vertical upward: a == 0, every free segment escapes immediately.
		if(a == 0.0)
		{
			step.escaped_ = true;
			step.q_next_ = q_in;
			return step;
		}
		if(std::isinf(a))
		{
			// Horizontal continuous limit: stay at the same height and keep colliding.
			step.escaped_ = false;
			step.q_next_ = q_in;
			return step;
		}
		const double q_next = q * std::pow(one_minus_xi, -1.0 / a);
		if(q_next >= static_cast<double>(k_q_top))
		{
			step.escaped_ = true;
			step.q_next_ = q_in;
			return step;
		}
		step.escaped_ = false;
		step.q_next_ = static_cast<float>(q_next);
		return step;
	}
	else
	{
		if(std::isinf(a))
		{
			step.escaped_ = false;
			step.q_next_ = q_in;
			return step;
		}
		// Downward collision CDF: xi = 1 - (q'/q)^(1+a), hence q' = q * (1-xi)^(1/(1+a)).
		double q_next = q * std::pow(one_minus_xi, 1.0 / (1.0 + a));
		if(q_next < static_cast<double>(k_q_min)) q_next = static_cast<double>(k_q_min);
		step.escaped_ = false;
		step.q_next_ = static_cast<float>(q_next);
		return step;
	}
}

SmithWalkResult walk(const SmithConductorParams &params, const Vec3f &wo_local, SmithRng &rng, SmithObserver *observer, int rr_min_events)
{
	CountingRng counting_rng{rng};
	SmithWalkResult result;
	if(!(wo_local[Axis::Z] > 0.f) || !std::isfinite(wo_local[Axis::X]) || !std::isfinite(wo_local[Axis::Y]) || !std::isfinite(wo_local[Axis::Z]))
	{
		result.status_ = SmithWalkStatus::Absorbed;
		return result;
	}

	double q = 1.0;                       // continuous height CDF, entry at the top of the height field
	Vec3f w = -wo_local;                  // forward direction, starts into the surface
	w.normalize();
	Rgb weight{1.f};
	int events = 0;

	while(true)
	{
		// ---- continuous height propagation (no fixed layers, no angle buckets) ----
		const float random_height = counting_rng.next();
		const HeightStep step = sampleHeightStep(params, w, static_cast<float>(q), random_height);
		if(step.escaped_)
		{
			result.status_ = SmithWalkStatus::Escaped;
			result.escaped_dir_ = w;
			result.transport_weight_ = weight;
			result.micro_events_ = events;
			result.random_consumed_ = counting_rng.count();
			if(observer)
			{
				SmithEvent escape_event;
				escape_event.event_index_ = -1;
				escape_event.q_before_ = static_cast<float>(q);
				escape_event.q_after_ = 1.f;
				escape_event.w_before_ = w;
				escape_event.w_after_ = w;
				escape_event.cumulative_weight_ = weight;
				escape_event.escaped_ = true;
				observer->onEvent(escape_event);
			}
			return result;
		}
		q = static_cast<double>(step.q_next_);

		// ---- safety budget: a real micro collision is about to happen ----
		if(events >= params.max_internal_events_)
		{
			// The standalone entry only reports the failure; the PathIntegrator turns it
			// into an Error log and a RenderControl cancellation so the render stops.
			result.status_ = SmithWalkStatus::BudgetExceeded;
			result.transport_weight_ = weight;
			result.micro_events_ = events;
			result.random_consumed_ = counting_rng.count();
			return result;
		}

		// ---- visible micro normal collision (w may be in the lower macro hemisphere) ----
		const Vec3f m = sampleVisibleMicroNormal(params, w, counting_rng);
		const Vec3f w_before = w;
		const float q_before = static_cast<float>(q);
		// specular reflection of the forward direction about m: w' = w - 2 (w.m) m
		Vec3f w_after = w - 2.f * (w * m) * m;
		w_after.normalize();
		const float cos_incident = std::max(0.f, -(w_before * m));
		const Rgb step_weight = fresnelConductor(params, cos_incident);
		weight *= step_weight;
		++events;
		if(observer)
		{
			SmithEvent event;
			event.event_index_ = events - 1;
			event.q_before_ = q_before;
			event.q_after_ = static_cast<float>(q);
			event.w_before_ = w_before;
			event.micro_normal_ = m;
			event.w_after_ = w_after;
			event.step_weight_ = step_weight;
			event.cumulative_weight_ = weight;
			event.escaped_ = false;
			observer->onEvent(event);
		}
		w = w_after;

		// ---- compensated Russian roulette (never truncates the walk, only absorbs) ----
		if(events >= rr_min_events)
		{
			const float random_rr = counting_rng.next();
			float survival = weight.maximum();
			if(!(survival > 0.f)) survival = 1e-6f;
			survival = std::max(1e-6f, std::min(1.f, survival));
			if(random_rr >= survival)
			{
				result.status_ = SmithWalkStatus::Absorbed;
				result.transport_weight_ = Rgb{0.f};
				result.micro_events_ = events;
				result.random_consumed_ = counting_rng.count();
				return result;
			}
			weight *= 1.f / survival;
		}
	}
}

} // namespace smith_walk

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
	auto param_result{class_meta::check<Params>(param_map, {"type"}, {})};
	auto material{std::make_unique<SmithConductorMaterial>(logger, param_result, param_map, scene.getMaterials())};

	const auto valid_float = [](float value) { return std::isfinite(value); };
	const auto valid_rgb = [&](const Rgb &color, bool require_positive) {
		const std::array<float, 3> values{{color.r_, color.g_, color.b_}};
		for(const float value : values)
		{
			if(!valid_float(value)) return false;
			if(require_positive && !(value > 0.f)) return false;
			if(!require_positive && value < 0.f) return false;
		}
		return true;
	};
	bool valid = true;
	if(!valid_float(material->params_.alpha_x_) || material->params_.alpha_x_ < 0.02f || material->params_.alpha_x_ > 1.f) valid = false;
	if(!valid_float(material->params_.alpha_y_) || material->params_.alpha_y_ < 0.02f || material->params_.alpha_y_ > 1.f) valid = false;
	if(!valid_rgb(material->params_.eta_, true)) valid = false;
	if(!valid_rgb(material->params_.k_, false)) valid = false;
	if(material->params_.max_internal_events_ < 1 || material->params_.max_internal_events_ > 1000000) valid = false;
	if(!valid)
	{
		param_result.flags_ |= ResultFlags{YAFARAY_RESULT_ERROR_WHILE_CREATING};
		logger.logError(getClassName(), " '", name, "': invalid parameters. alpha_x/alpha_y must be finite in [0.02, 1], eta (RGB) finite and strictly positive, k (RGB) finite and non negative, max_internal_events an integer in [1, 1000000]. Material creation rejected.");
	}
	if(logger.isDebug()) logger.logDebug("**" + getClassName() + " params_:\n" + material->getAsParamMap(true).print());
	if(param_result.notOk()) logger.logWarning(param_result.print<ThisClassType_t>(name, {"type"}));
	return {std::move(material), param_result};
}

SmithConductorMaterial::SmithConductorMaterial(Logger &logger, ParamResult &param_result, const ParamMap &param_map, const Items<Material> &materials) :
		ParentClassType_t{logger, param_result, param_map, materials}, params_{param_result, param_map}
{
	bsdf_flags_ = BsdfFlags::Specular | BsdfFlags::Reflect;
	smith_params_.alpha_x_ = params_.alpha_x_;
	smith_params_.alpha_y_ = params_.alpha_y_;
	smith_params_.eta_ = {{params_.eta_.r_, params_.eta_.g_, params_.eta_.b_}};
	smith_params_.k_ = {{params_.k_.r_, params_.k_.g_, params_.k_.b_}};
	smith_params_.unit_fresnel_ = params_.unit_fresnel_;
	smith_params_.max_internal_events_ = params_.max_internal_events_;
}

std::array<Vec3f, 3> SmithConductorMaterial::localFrame(const SurfacePoint &sp, const Vec3f &wo)
{
	// Normal always faces the macro hemisphere that contains the incoming observation ray.
	const Vec3f normal{SurfacePoint::normalFaceForward(sp.ng_, sp.n_, wo)};
	Vec3f tangent{sp.uvn_.u_ - normal * (sp.uvn_.u_ * normal)};
	if(tangent.lengthSquared() < 1e-20f)
	{
		// Degenerate tangent (normal parallel to the stored basis): rebuild an arbitrary perpendicular pair.
		const auto coords{Vec3f::createCoordsSystem(normal)};
		tangent = coords.u_;
	}
	tangent.normalize();
	const Vec3f bitangent{normal ^ tangent}; // right handed: tangent x bitangent == normal
	return {tangent, bitangent, normal};
}

Vec3f SmithConductorMaterial::toLocal(const std::array<Vec3f, 3> &frame, const Vec3f &world_dir)
{
	return {{world_dir * frame[0], world_dir * frame[1], world_dir * frame[2]}};
}

Vec3f SmithConductorMaterial::toWorld(const std::array<Vec3f, 3> &frame, const Vec3f &local_dir)
{
	return local_dir[Axis::X] * frame[0] + local_dir[Axis::Y] * frame[1] + local_dir[Axis::Z] * frame[2];
}

smith_walk::SmithWalkResult SmithConductorMaterial::sampleSmithWalk(const SurfacePoint &sp, const Vec3f &wo, smith_walk::SmithRng &rng, smith_walk::SmithObserver *observer) const
{
	const auto frame{localFrame(sp, wo)};
	const Vec3f wo_local{toLocal(frame, wo)};
	auto result = smith_walk::walk(smith_params_, wo_local, rng, observer);
	if(result.status_ == smith_walk::SmithWalkStatus::Escaped) result.escaped_dir_ = toWorld(frame, result.escaped_dir_);
	return result;
}

std::unique_ptr<const MaterialData> SmithConductorMaterial::initBsdf(SurfacePoint &sp, const Camera *camera) const
{
	return std::make_unique<MaterialData_t>(bsdf_flags_, 0);
}

Rgb SmithConductorMaterial::eval(const MaterialData *mat_data, const SurfacePoint &sp, const Vec3f &wo, const Vec3f &wl, BsdfFlags bsdfs, bool force_eval) const
{
	// The random walk has no eval/pdf BSDF representation: only the full-weight sampleSmithWalk() contract exists.
	return Rgb{0.f};
}

Rgb SmithConductorMaterial::sample(const MaterialData *mat_data, const SurfacePoint &sp, const Vec3f &wo, Vec3f &wi, Sample &s, float &w, bool chromatic, float wavelength, const Camera *camera) const
{
	// Legacy entry points must not mix the full-weight walk into eval/pdf ratios or MIS.
	// PathIntegrator in smith_walk mode calls sampleSmithWalk() directly after supportsSmithWalk().
	s.pdf_ = 0.f;
	s.sampled_flags_ = BsdfFlags::None;
	w = 0.f;
	return Rgb{0.f};
}

float SmithConductorMaterial::pdf(const MaterialData *mat_data, const SurfacePoint &sp, const Vec3f &wo, const Vec3f &wi, BsdfFlags bsdfs) const
{
	return 0.f;
}

std::string SmithConductorMaterial::exportToString(size_t indent_level, yafaray_ContainerExportType container_export_type, bool only_non_default_parameters) const
{
	std::stringstream ss;
	const auto param_map{getAsParamMap(only_non_default_parameters)};
	ss << std::string(indent_level, '\t') << "<material name=\"" << getName() << "\">" << std::endl;
	ss << param_map.exportMap(indent_level + 1, container_export_type, only_non_default_parameters, getParamMetaMap(), {"type"});
	ss << std::string(indent_level, '\t') << "</material>" << std::endl;
	return ss.str();
}

} // namespace yafaray
