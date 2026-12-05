#pragma once
/****************************************************************************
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
#include <array>
#include <cstddef>
#include <functional>

namespace yafaray
{

/*!
 * \file material_smith_conductor.h
 *
 * Continuous Smith height-field random walk on an anisotropic GGX conductor.
 *
 * Sampling contract (important):
 * - The old Material::sample()/eval()/pdf() contract returns a BSDF value and a
 *   marginal PDF that the integrator combines through an eval/pdf ratio (and MIS).
 *   That contract cannot represent this model: the walk produces an estimate of
 *   the whole hidden micro-path (multiple micro-reflections and continuous height
 *   propagation) as ONE escaped direction together with the FULL RGB transport
 *   weight. No single micro-normal PDF may be presented as the marginal PDF of
 *   the escaped macro direction, and the result must never enter eval/pdf ratios
 *   or MIS. SmithConductorMaterial::sampleSmithWalk() therefore returns a
 *   SmithWalkResult carrying the complete weight; the PathIntegrator in
 *   smith_walk mode multiplies that weight exactly once.
 * - The walk consumes a variable number of (0,1) uniform random numbers from the
 *   caller supplied stream (SmithRng). There is no shared/global RNG and no fixed
 *   number of randoms per call.
 */

namespace smith_walk
{

//! Status of an independently callable micro-path entry.
enum class SmithWalkStatus : unsigned char
{
	Escaped,         //!< The walk reached the top of the height field and escaped with a direction.
	Absorbed,        //!< Russian roulette terminated the path; the remaining energy is absorbed.
	BudgetExceeded   //!< The max_internal_events safety budget was exhausted.
};

//! Abstract single-sample random stream. Implementations draw (0,1) uniform numbers
//! on demand; the number consumed per walk is variable and reported in the result.
class SmithRng
{
	public:
		virtual ~SmithRng() = default;
		//! Must return a uniform number strictly inside (0,1).
		virtual float next() = 0;
};

//! Adapter that runs a callable (e.g. a lambda over the integrator's RandomGenerator).
class SmithFunctionRng final : public SmithRng
{
	public:
		explicit SmithFunctionRng(std::function<float()> function) : function_{std::move(function)} { }
		float next() override { return function_(); }
	private:
		std::function<float()> function_;
};

//! Validated physical parameters of the anisotropic GGX conductor.
struct SmithConductorParams final
{
	float alpha_x_ = 0.25f;                           //!< GGX width along the local tangent x axis, in [0.02, 1]
	float alpha_y_ = 0.25f;                           //!< GGX width along the local tangent y axis, in [0.02, 1]
	std::array<float, 3> eta_{{1.f, 1.f, 1.f}};       //!< Complex IOR real part (RGB), strictly positive and finite
	std::array<float, 3> k_{{0.f, 0.f, 0.f}};         //!< Complex IOR extinction part (RGB), non negative and finite
	bool unit_fresnel_ = false;                       //!< If true every micro-reflection has reflectance 1 (furnace test)
	int max_internal_events_ = 4096;                  //!< Safety budget of real micro collisions, in [1, 1000000]
};

//! One observed micro event (collision or escape), in the LOCAL tangent frame
//! (x = tangent, y = bitangent, z = geometric normal facing the incident hemisphere).
struct SmithEvent final
{
	int event_index_ = 0;             //!< 0 based index of the real micro collision, -1 for the escape record
	float q_before_ = 1.f;            //!< height CDF value at the start of this free segment
	float q_after_ = 1.f;             //!< height CDF value at the collision, or 1 when this record is the escape
	Vec3f w_before_{{0.f, 0.f, 1.f}}; //!< forward direction before the reflection (entry direction is -wo)
	Vec3f micro_normal_{{0.f, 0.f, 1.f}}; //!< sampled visible micro normal m (m.z > 0), undefined for escape
	Vec3f w_after_{{0.f, 0.f, 1.f}};  //!< forward direction after the reflection, or the escaped direction
	Rgb step_weight_{1.f};           //!< transport weight added by this single micro collision (one Fresnel)
	Rgb cumulative_weight_{1.f};      //!< accumulated RGB transport weight after this record
	bool escaped_ = false;            //!< true for the final escape record
};

//! Optional observer called after every real micro collision and once on escape/absorption.
class SmithObserver
{
	public:
		virtual ~SmithObserver() = default;
		virtual void onEvent(const SmithEvent &event) = 0;
};

//! Result of an independently callable micro-path entry.
struct SmithWalkResult final
{
	SmithWalkStatus status_ = SmithWalkStatus::Absorbed;
	//! Escaped direction. Local tangent frame for smith_walk::walk(); world frame when
	//! obtained through SmithConductorMaterial::sampleSmithWalk(). Valid only when status_ == Escaped.
	Vec3f escaped_dir_{{0.f, 0.f, 1.f}};
	Rgb transport_weight_{1.f};                 //!< FULL RGB transport weight of the hidden micro-path
	int micro_events_ = 0;                      //!< number of real micro collisions (Fresnel reflections)
	size_t random_consumed_ = 0;                //!< actual number of (0,1) uniform numbers consumed
};

//! GGX normal distribution function D(m), m.z > 0 required by callers.
float ndfGgx(const SmithConductorParams &params, const Vec3f &m);

/*! Smith projected (Lambda-related) term:
 * projected(v) = [v.z + sqrt(v.z^2 + ax^2 v.x^2 + ay^2 v.y^2)] / 2.
 * Defined for any unit v, including vectors in the lower macro hemisphere. */
float smithProjected(const SmithConductorParams &params, const Vec3f &v);

//! Sample the visible micro-normal density D(m) max(dot(-w,m),0) / projected(-w).
//! w is the current forward direction and may sit in the lower macro hemisphere.
//! Exact rejection in slope space; the number of (0,1) draws from rng is variable.
Vec3f sampleVisibleMicroNormal(const SmithConductorParams &params, const Vec3f &w, SmithRng &rng);

//! Evaluate the visible micro-normal density (solid angle measure) for independent quadrature checks.
float visibleMicroNormalPdf(const SmithConductorParams &params, const Vec3f &w, const Vec3f &m);

//! One continuous height-field free-flight transition.
struct HeightStep final
{
	float q_next_ = 1.f; //!< height CDF at the next collision, unchanged when escaped_ is true
	bool escaped_ = false; //!< true if the segment reaches q = 1 and leaves the height field
};

/*! Pure continuous height transition for one free segment starting at height CDF q with
 * forward direction w, driven by one uniform xi in (0,1).
 * Upward (w.z > 0): collision-free probability to q' is (q/q')^a; reaching 1 escapes.
 * Downward (w.z < 0): transition to q' <= q with law (q'/q)^(1+a).
 * Exact vertical upward (a == 0) always escapes; the exact horizontal limit keeps q.
 * No fixed height layers or angle buckets are involved. */
HeightStep sampleHeightStep(const SmithConductorParams &params, const Vec3f &w, float q, float xi);

//! Exact unpolarized complex Fresnel reflectance for one cosine, RGB channels.
Rgb fresnelConductor(const SmithConductorParams &params, float cos_incident);

/*!
 * Run one continuous Smith height-field random walk.
 *
 * \param params validated conductor parameters
 * \param wo_local unit observation direction in the local frame, finite with wo_local.z > 0.
 *                 The entry forward direction is w = -wo_local.
 * \param rng caller owned single-sample stream of (0,1) uniform numbers
 * \param observer optional event observer (nullptr disables observation)
 * \param rr_min_events number of real micro collisions before compensated Russian roulette starts
 *
 * The height is represented continuously by its uniform-height CDF value q in (0,1];
 * it is never reset to 1 after a turn, never bucketed and never clipped to fixed layers.
 */
SmithWalkResult walk(const SmithConductorParams &params, const Vec3f &wo_local, SmithRng &rng, SmithObserver *observer = nullptr, int rr_min_events = 8);

} // namespace smith_walk

class SmithConductorMaterialData final : public MaterialData
{
	public:
		SmithConductorMaterialData(BsdfFlags bsdf_flags, size_t number_of_nodes) : MaterialData(bsdf_flags, number_of_nodes) { }
		std::unique_ptr<MaterialData> clone() const override { return std::make_unique<SmithConductorMaterialData>(*this); }
};

/*!
 * Opaque conductor sampled through a continuous Smith/GGX micro-surface random walk.
 *
 * Parameters (no textures, see task scope):
 * - alpha_x / alpha_y : tangent-frame GGX widths, finite and in [0.02, 1]
 * - eta / k           : RGB complex index of refraction, eta > 0 and k >= 0, all finite
 * - unit_fresnel      : force every micro reflection reflectance to 1
 * - max_internal_events: safety budget in [1, 1000000]
 *
 * Back-side rule: the local frame is always built around the geometric normal flipped
 * with SurfacePoint::normalFaceForward() so that its +z hemisphere contains the
 * incoming observation direction wo. The tangent is the SurfacePoint uvn_.u_ axis
 * orthonormalized against that normal, and the bitangent is normal cross tangent,
 * giving a consistently right-handed frame on both sides of the surface.
 */
class SmithConductorMaterial final : public Material
{
		using ThisClassType_t = SmithConductorMaterial; using ParentClassType_t = Material; using MaterialData_t = SmithConductorMaterialData;

	public:
		inline static std::string getClassName() { return "SmithConductorMaterial"; }
		static std::pair<std::unique_ptr<Material>, ParamResult> factory(Logger &logger, const Scene &scene, const std::string &name, const ParamMap &param_map, const std::list<ParamMap> &nodes_param_maps);
		[[nodiscard]] std::string exportToString(size_t indent_level, yafaray_ContainerExportType container_export_type, bool only_non_default_parameters) const override;
		[[nodiscard]] std::map<std::string, const ParamMeta *> getParamMetaMap() const override { return params_.getParamMetaMap(); }
		static std::string printMeta(const std::vector<std::string> &excluded_params) { return class_meta::print<Params>(excluded_params); }
		[[nodiscard]] ParamMap getAsParamMap(bool only_non_default) const override;
		SmithConductorMaterial(Logger &logger, ParamResult &param_result, const ParamMap &param_map, const Items<Material> &materials);

		//! This material only supports the full-weight Smith walk contract, never eval/pdf or MIS.
		[[nodiscard]] bool supportsSmithWalk() const override { return true; }
		[[nodiscard]] bool isSmithWalkCompatible() const override { return true; }
		[[nodiscard]] const smith_walk::SmithConductorParams &getSmithParams() const { return smith_params_; }

		/*!
		 * Full-weight micro-path entry at a surface point.
		 * \param wo world-space unit observation direction pointing away from the surface
		 * \param rng caller owned single-sample random stream
		 * \param observer optional event observer
		 * \param wi_world output: world-space escaped macro continuation direction
		 */
		[[nodiscard]] smith_walk::SmithWalkResult sampleSmithWalk(const SurfacePoint &sp, const Vec3f &wo, smith_walk::SmithRng &rng, smith_walk::SmithObserver *observer = nullptr) const;

		//! Build the local tangent frame {tangent, bitangent, normal} for a surface point and view direction.
		static std::array<Vec3f, 3> localFrame(const SurfacePoint &sp, const Vec3f &wo);
		static Vec3f toLocal(const std::array<Vec3f, 3> &frame, const Vec3f &world_dir);
		static Vec3f toWorld(const std::array<Vec3f, 3> &frame, const Vec3f &local_dir);

	private:
		[[nodiscard]] Type type() const override { return Type::SmithConductor; }
		const struct Params
		{
			Params(ParamResult &param_result, const ParamMap &param_map);
			static std::map<std::string, const ParamMeta *> getParamMetaMap();
			PARAM_DECL(float, alpha_x_, 0.25f, "alpha_x", "GGX microfacet width along the tangent x axis, finite and in [0.02, 1]");
			PARAM_DECL(float, alpha_y_, 0.25f, "alpha_y", "GGX microfacet width along the tangent y axis, finite and in [0.02, 1]");
			PARAM_DECL(Rgb, eta_, Rgb{1.f}, "eta", "Complex index of refraction real part (RGB), strictly positive and finite");
			PARAM_DECL(Rgb, k_, Rgb{0.f}, "k", "Complex index of refraction extinction coefficient (RGB), non negative and finite");
			PARAM_DECL(bool, unit_fresnel_, false, "unit_fresnel", "Force every micro reflection reflectance to 1 for ideal reflector furnace tests");
			PARAM_DECL(int, max_internal_events_, 4096, "max_internal_events", "Safety budget of real micro collisions, integer in [1, 1000000]; exceeding it fails the render");
		} params_;
		std::unique_ptr<const MaterialData> initBsdf(SurfacePoint &sp, const Camera *camera) const override;
		// Legacy BSDF contract. The Smith walk is NOT expressible as BSDF value + PDF,
		// so eval()/pdf() return zero and sample() runs the walk as a full-weight sample
		// with pdf_ set to 0 (no eval/pdf ratio, no MIS).
		Rgb eval(const MaterialData *mat_data, const SurfacePoint &sp, const Vec3f &wo, const Vec3f &wl, BsdfFlags bsdfs, bool force_eval) const override;
		Rgb sample(const MaterialData *mat_data, const SurfacePoint &sp, const Vec3f &wo, Vec3f &wi, Sample &s, float &w, bool chromatic, float wavelength, const Camera *camera) const override;
		float pdf(const MaterialData *mat_data, const SurfacePoint &sp, const Vec3f &wo, const Vec3f &wi, BsdfFlags bsdfs) const override;

		smith_walk::SmithConductorParams smith_params_;
};

} // namespace yafaray

#endif // LIBYAFARAY_MATERIAL_SMITH_CONDUCTOR_H
