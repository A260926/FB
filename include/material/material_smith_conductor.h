#pragma once
/****************************************************************************
 *      material_smith_conductor.h: anisotropic GGX random-walk conductor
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

#ifndef LIBYAFARAY_MATERIAL_SMITH_CONDUCTOR_H
#define LIBYAFARAY_MATERIAL_SMITH_CONDUCTOR_H

#include "common/logger.h"
#include "material/material.h"
#include "material/material_data.h"
#include "geometry/vector.h"
#include "color/color.h"

namespace yafaray {

/*!
 * Rough metal rendered as an ongoing random walk over a continuous Smith
 * height field with an anisotropic GGX micro-normal distribution.
 *
 * Conventions (all directions are expressed in the local tangent frame of the
 * surface point, built from the existing SurfacePoint tangent basis and the
 * geometric normal facing the incoming hemisphere):
 *  - The local frame axes are x = tangent u, y = tangent v, z = geometric
 *    normal (flipped on back faces so that a macro direction in the upper
 *    hemisphere always has z > 0).
 *  - A micro-normal m is restricted to m.z > 0.
 *  - The micro-surface height is a uniform random variable in (0,1]: q = 1 is
 *    the top of the field, q -> 0 is infinitely deep.
 *  - A macroscopic reflection enters the walk at q = 1 with w = -wo.
 *  - Micro-collisions use the visible-normal density
 *        D(m) * max(dot(-w,m), 0) / projected(-w)
 *    with D the anisotropic GGX distribution and
 *        projected(v) = (v.z + sqrt(v.z^2 + ax^2 v.x^2 + ay^2 v.y^2)) / 2.
 *  - The walk advances in height with the analytic no-collision CDFs and only
 *    escapes when q reaches 1. Each real micro-collision reflects w about m and
 *    multiplies an RGB weight by the exact unpolarised complex Fresnel
 *    reflectance (or by 1 when unit_fresnel is set).
 *  - A direction leaving into the lower hemisphere is a normal part of the
 *    micro-model (a shadowing ray) and simply continues the walk; it is not an
 *    absorption event.
 *
 * Sampling contract: SmithConductorMaterial::sampleMicroPath does NOT return
 * a BSDF value or a radiance/pdf ratio. It returns the complete RGB transport
 * weight of the hidden micro-path (the product of Fresnel terms along the
 * path). The macro integrator must multiply the returned direction once,
 * without any eval/pdf ratio and without MIS. SmithConductorMaterial::sample
 * (the regular Material interface) returns this same complete weight through
 * the caller-provided weight so that legacy integrators can never double-count
 * it.
 */
class SmithConductorMaterialData final : public MaterialData
{
	public:
		SmithConductorMaterialData(BsdfFlags bsdf_flags, size_t number_of_nodes) : MaterialData(bsdf_flags, number_of_nodes) { }
		std::unique_ptr<MaterialData> clone() const override { return std::make_unique<SmithConductorMaterialData>(*this); }
};

/*! Optional observer for micro-path events. All callbacks are invoked in order,
    once per real micro-collision (the incoming height transition itself is not
    an event). The observer never changes sampling decisions. */
class SmithWalkObserver
{
	public:
		virtual ~SmithWalkObserver() = default;
		/*! Called for every real micro-collision, after the height transition.
			\param event_index 0-based index of this collision
			\param height the uniform height CDF value q at which the collision happens
			\param incoming the incident (pre-reflection) direction w
			\param micro_normal the sampled visible micro-normal m
			\param outgoing the reflected direction, for the next event or escape
			\param weight the accumulated RGB transport weight including this event
			\param fresnel the RGB Fresnel reflectance applied at this event */
		virtual void microEvent(size_t event_index, float height, const Vec3f &incoming, const Vec3f &micro_normal, const Vec3f &outgoing, const Rgb &weight, const Rgb &fresnel) { }
};

/*! Supplied by the caller: produces uniformly distributed numbers in (0,1). */
class SmithWalkRandomStream
{
	public:
		virtual ~SmithWalkRandomStream() = default;
		virtual float next() = 0;
};

enum class SmithWalkStatus : unsigned char { Escaped, Absorbed, BudgetExceeded };

/*! Independent result of one micro-path. */
struct SmithWalkResult
{
	SmithWalkStatus status_{SmithWalkStatus::Escaped};
	Vec3f direction_{0.f}; //!< local-frame escape direction, only meaningful when Escaped
	Rgb weight_{0.f}; //!< complete RGB transport weight, only meaningful when Escaped
	int micro_events_{0}; //!< number of real micro-collisions performed
	unsigned long long random_draws_{0}; //!< number of uniforms consumed from the stream
};

/*! Local tangent frame shared by the material and by the standalone micro-path entry.
    \a normal_geometry / \a normal are the SurfacePoint normals; \a tangent_u / \a tangent_v
    are SurfacePoint::uvn_ axes. The frame is built from the geometric normal oriented
    toward the incoming hemisphere and the tangent axes re-orthogonalised against it.
    On back faces (wo * normal_geometry < 0) all three axes are flipped consistently,
    so a macro direction in the incoming hemisphere always maps to +z. */
struct SmithConductorFrame
{
	static SmithConductorFrame build(const Vec3f &normal_geometry, const Vec3f &normal, const Vec3f &tangent_u, const Vec3f &tangent_v, const Vec3f &wo);
	Vec3f n_{{0.f, 0.f, 1.f}}; //!< z axis, always facing the incoming hemisphere
	Vec3f u_{{1.f, 0.f, 0.f}}; //!< x axis (alpha_x), from SurfacePoint::uvn_.u_
	Vec3f v_{{0.f, 1.f, 0.f}}; //!< y axis (alpha_y), from SurfacePoint::uvn_.v_
	bool back_facing_{false};
};

/*! Standalone, caller-driven anisotropic Smith conductor micro-path.
    All directions (wo and result.direction_) are in local frame coordinates.
    \return false only if the parameters are invalid (never silently clamps them). */
bool smithWalkRun(const Vec3f &wo, float alpha_x, float alpha_y, const Rgb &eta, const Rgb &extinction, bool unit_fresnel,
		SmithWalkRandomStream &random_stream, int max_internal_events, SmithWalkResult &result, SmithWalkObserver *observer);

/*! Validate the numeric parameter ranges shared by the material factory and the
    standalone entry. Returns true when everything is finite and in range. */
bool smithConductorParametersValid(float alpha_x, float alpha_y, const Rgb &eta, const Rgb &extinction, const Rgb &weight_limit);

/*! Exact unpolarised Fresnel reflectance of a complex conductor at real incidence cosine.
    The result holds one reflectance per RGB channel, each using its own complex IOR. */
Rgb smithConductorFresnel(float cos_incident, const Rgb &eta, const Rgb &extinction);

class SmithConductorMaterial final : public Material
{
		using ThisClassType_t = SmithConductorMaterial; using ParentClassType_t = Material; using MaterialData_t = SmithConductorMaterialData;

	public:
		inline static std::string getClassName() { return "SmithConductorMaterial"; }
		/*! Upper safe bound for the internal-event budget parameter. */
		static constexpr inline int max_internal_events_limit_ = 1000000;
		static constexpr inline int max_internal_events_default_ = 4096;
		/*! Smallest accepted GGX width on either axis. */
		static constexpr inline float alpha_min_ = 0.02f;
		static constexpr inline float alpha_max_ = 1.f;
		static std::pair<std::unique_ptr<Material>, ParamResult> factory(Logger &logger, const Scene &scene, const std::string &name, const ParamMap &param_map, const std::list<ParamMap> &nodes_param_maps);
		[[nodiscard]] std::map<std::string, const ParamMeta *> getParamMetaMap() const override { return params_.getParamMetaMap(); }
		static std::string printMeta(const std::vector<std::string> &excluded_params) { return class_meta::print<Params>(excluded_params); }
		[[nodiscard]] ParamMap getAsParamMap(bool only_non_default) const override;
		SmithConductorMaterial(Logger &logger, ParamResult &param_result, const ParamMap &param_map, const Items<Material> &materials);

		[[nodiscard]] bool hasAnisotropicMicrofacetWalk() const { return true; }
		[[nodiscard]] bool requiresExplicitSmithWalk() const override { return true; }
		[[nodiscard]] bool supportsSmithWalkMacro() const override { return true; }
		[[nodiscard]] float getAlphaX() const { return params_.alpha_x_; }
		[[nodiscard]] float getAlphaY() const { return params_.alpha_y_; }
		[[nodiscard]] Rgb getEta() const { return params_.eta_; }
		[[nodiscard]] Rgb getExtinction() const { return params_.k_; }
		[[nodiscard]] bool isUnitFresnel() const { return params_.unit_fresnel_; }
		[[nodiscard]] int getMaxInternalEvents() const { return params_.max_internal_events_; }

		/*! Run the micro-path for a surface point in local frame coordinates.
		    \param wo_local unit observation direction in the local frame; its z must be > 0
		    \param random_stream caller-owned uniform stream in (0,1)
		    \param observer optional event observer
		    \param result returns escape/absorb/budget status, direction and complete weight
		    \return true if a valid (non-black) escape is available; false on internal
		            failure (Absorbed or BudgetExceeded) */
		bool sampleMicroPath(const Vec3f &wo_local, SmithWalkRandomStream &random_stream, SmithWalkObserver *observer, SmithWalkResult &result) const;
		/*! smith_walk macro continuation: runs the micro-path in the SurfacePoint frame and
		    returns the complete RGB transport weight in \a weight. */
		SmithWalkSampleStatus sampleSmithWalkContinuation(const MaterialData *mat_data, const SurfacePoint &sp, const Vec3f &wo, SmithWalkRandomStream &random_stream, Vec3f &direction, Rgb &weight) const override;

	private:
		[[nodiscard]] Type type() const override { return Type::SmithConductor; }
		const struct Params
		{
			Params(ParamResult &param_result, const ParamMap &param_map);
			static std::map<std::string, const ParamMeta *> getParamMetaMap();
			PARAM_DECL(float, alpha_x_, 0.2f, "alpha_x", "GGX width along the SurfacePoint u tangent. Finite, in [0.02, 1].");
			PARAM_DECL(float, alpha_y_, 0.2f, "alpha_y", "GGX width along the SurfacePoint v tangent. Finite, in [0.02, 1].");
			PARAM_DECL(Rgb, eta_, Rgb{1.5f}, "eta", "Real part of the complex index of refraction, per RGB channel. Each channel must be finite and > 0.");
			PARAM_DECL(Rgb, k_, Rgb{0.f}, "k", "Extinction coefficient (imaginary part) of the complex index of refraction, per RGB channel. Each channel must be finite and >= 0.");
			PARAM_DECL(bool, unit_fresnel_, false, "unit_fresnel", "If true, every micro-reflection has reflectance exactly 1 (ideal reflector furnace test)");
			PARAM_DECL(int, max_internal_events_, SmithConductorMaterial::max_internal_events_default_, "max_internal_events", "Safety budget for real internal micro-events, from 1 to 1000000; exceeding it is a hard render failure, not a black sample");
		} params_;
		std::unique_ptr<const MaterialData> initBsdf(SurfacePoint &sp, const Camera *camera) const override;
		Rgb eval(const MaterialData *mat_data, const SurfacePoint &sp, const Vec3f &wo, const Vec3f &wl, BsdfFlags bsdfs, bool force_eval) const override;
		Rgb sample(const MaterialData *mat_data, const SurfacePoint &sp, const Vec3f &wo, Vec3f &wi, Sample &s, float &w, bool chromatic, float wavelength, const Camera *camera) const override;
		float pdf(const MaterialData *mat_data, const SurfacePoint &sp, const Vec3f &wo, const Vec3f &wi, BsdfFlags bsdfs) const override;
		Rgb emit(const MaterialData *mat_data, const SurfacePoint &sp, const Vec3f &wo) const override { return Rgb{0.f}; }
		Rgb getReflectivity(FastRandom &fast_random, const MaterialData *mat_data, const SurfacePoint &sp, BsdfFlags flags, bool chromatic, float wavelength, const Camera *camera) const override;
		[[nodiscard]] std::string exportToString(size_t indent_level, yafaray_ContainerExportType container_export_type, bool only_export_non_default_parameters) const override;
};

} //namespace yafaray

#endif // LIBYAFARAY_MATERIAL_SMITH_CONDUCTOR_H
