/****************************************************************************
 *      integrator_path_tracer.cc: A rather simple MC path integrator
 *      This is part of the libYafaRay package
 *      Copyright (C) 2006  Mathias Wein (Lynx)
 *      Copyright (C) 2009  Rodrigo Placencia (DarkTide)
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

#include "integrator/surface/integrator_path_tracer.h"
#include "color/color_layers.h"
#include "sampler/sample.h"
#include "sampler/halton.h"
#include "render/render_data.h"
#include "common/timer.h"
#include "material/sample.h"
#include "material/material_smith_conductor.h"
#include "volume/handler/volume_handler.h"
#include "integrator/volume/integrator_volume.h"
#include "render/imagefilm.h"
#include "render/render_monitor.h"
#include "geometry/ray.h"
#include "geometry/surface.h"
#include "scene/scene.h"
#include "background/background.h"
#include "accelerator/accelerator.h"
#include "render/render_control.h"
#include <random>

namespace yafaray {

class Pdf1D;

namespace {

/*! Caller-owned uniform stream for the Smith walk. It is seeded from the per-sample
    correlative offset and pixel sampling data; there is no global RNG. */
class SmithWalkIntegratorStream final : public SmithWalkRandomStream
{
	public:
		SmithWalkIntegratorStream(RandomGenerator &random_generator, unsigned int seed) : random_generator_(random_generator), sequence_{ static_cast<unsigned long long>(seed) * 0x9E3779B97F4A7C15ull + 0xD1B54A32D192ED03ull } { }
		float next() override
		{
			sequence_ = sequence_ * 6364136223846793005ull + 1442695040888963407ull;
			const unsigned int bits{ static_cast<unsigned int>(sequence_ >> 33) };
			float value{ static_cast<float>(bits) * (1.0f / 4294967296.0f) };
			if(!(value > 0.f) || !(value < 1.f)) value = 0.5f;
			return value;
		}
		unsigned long long draws() const { return draws_; }
	private:
		RandomGenerator &random_generator_;
		unsigned long long sequence_;
		unsigned long long draws_{0};
};

} //namespace

std::map<std::string, const ParamMeta *> PathIntegrator::Params::getParamMetaMap()
{
	auto param_meta_map{ParentClassType_t::Params::getParamMetaMap()};
	PARAM_META(path_samples_);
	PARAM_META(bounces_);
	PARAM_META(russian_roulette_min_bounces_);
	PARAM_META(no_recursive_);
	PARAM_META(smith_walk_);
	PARAM_META(caustic_type_);
	return param_meta_map;
}

PathIntegrator::Params::Params(ParamResult &param_result, const ParamMap &param_map)
{
	PARAM_LOAD(path_samples_);
	PARAM_LOAD(bounces_);
	PARAM_LOAD(russian_roulette_min_bounces_);
	PARAM_LOAD(no_recursive_);
	PARAM_LOAD(smith_walk_);
	PARAM_ENUM_LOAD(caustic_type_);
}

ParamMap PathIntegrator::getAsParamMap(bool only_non_default) const
{
	auto param_map{ParentClassType_t::getAsParamMap(only_non_default)};
	param_map.setParam("type", type().print());
	PARAM_SAVE(path_samples_);
	PARAM_SAVE(bounces_);
	PARAM_SAVE(russian_roulette_min_bounces_);
	PARAM_SAVE(no_recursive_);
	PARAM_SAVE(smith_walk_);
	PARAM_ENUM_SAVE(caustic_type_);
	return param_map;
}

std::pair<std::unique_ptr<SurfaceIntegrator>, ParamResult> PathIntegrator::factory(Logger &logger, const std::string &name, const ParamMap &param_map)
{
	auto param_result{class_meta::check<Params>(param_map, {"type"}, {})};
	auto integrator {std::make_unique<PathIntegrator>(logger, param_result, name, param_map)};
	if(param_result.notOk()) logger.logWarning(param_result.print<ThisClassType_t>(getClassName(), {"type"}));
	return {std::move(integrator), param_result};
}

PathIntegrator::PathIntegrator(Logger &logger, ParamResult &param_result, const std::string &name, const ParamMap &param_map) : ParentClassType_t(logger, param_result, name, param_map), params_{param_result, param_map}
{
	if(logger.isDebug()) logger.logDebug("**" + getClassName() + " params_:\n" + getAsParamMap(true).print());
}

/*! Records a hard render failure for a smith_walk budget overrun. Not a black sample. */
std::string PathIntegrator::smithWalkFailureDetail() const
{
	std::unique_lock<std::mutex> lock{smith_walk_mutex_};
	return smith_walk_failure_detail_;
}

void PathIntegrator::markSmithWalkBudgetFailure(const std::string &detail) const
{
	std::unique_lock<std::mutex> lock{smith_walk_mutex_};
	if(!smith_walk_budget_failed_.exchange(true))
	{
		smith_walk_failure_detail_ = detail;
		logger_.logError(getClassName(), " '", getName(), "': smith_walk micro-event budget exceeded: ", detail, ". Stopping the render as a hard failure (not a black sample).");
	}
}

//! smith_walk mode disallows the legacy recursive/mirror paths; run the real successor-ray walk only.
bool PathIntegrator::render(RenderControl &render_control, RenderMonitor &render_monitor)
{
	if(!params_.smith_walk_) return ParentClassType_t::render(render_control, render_monitor);
	const bool render_result{ParentClassType_t::render(render_control, render_monitor)};
	if(smithWalkBudgetFailed())
	{
		logger_.logError(getClassName(), " '", getName(), "': smith_walk failed: ", smithWalkFailureDetail(), ". Render output discarded as a hard failure.");
		render_control.setCanceled();
		return false;
	}
	return render_result;
}

bool PathIntegrator::preprocess(RenderMonitor &render_monitor, const RenderControl &render_control, const Scene &scene)
{
	bool success = SurfaceIntegrator::preprocess(render_monitor, render_control, scene);
	std::stringstream set;

	render_monitor.addTimerEvent("prepass");
	render_monitor.startTimer("prepass");

	set << "Path Tracing  ";

	if(MonteCarloIntegrator::params_.transparent_shadows_)
	{
		set << "ShadowDepth=" << MonteCarloIntegrator::params_.shadow_depth_ << "  ";
	}
	set << "RayDepth=" << MonteCarloIntegrator::params_.r_depth_ << " npaths=" << params_.path_samples_ << " bounces=" << params_.bounces_ << " min_bounces=" << params_.russian_roulette_min_bounces_ << " ";

	if(params_.smith_walk_)
	{
		// Explicit Smith walk mode: no NEE, no photon maps and no legacy mirror/glossy splitting.
		if(params_.caustic_type_.has(CausticType::Photon))
		{
			logger_.logError(getClassName(), " '", getName(), "': smith_walk does not support photon map caustics. Refusing to preprocess.");
			return false;
		}
		if(params_.caustic_type_ == CausticType::Photon)
		{
			logger_.logError(getClassName(), " '", getName(), "': smith_walk does not support caustic_type 'photon'. Refusing to preprocess.");
			return false;
		}
		// Only the texture-free smith_conductor, pure-diffuse shinydiffusemat, light_mat and a
		// constant background are supported. Reject anything else explicitly instead of
		// silently rendering black in a legacy path.
		if(!scene.getBackground())
		{
			logger_.logError(getClassName(), " '", getName(), "': smith_walk requires an explicit constant background. Refusing to preprocess.");
			return false;
		}
		if(scene.getBackground()->type() != Background::Type::Constant)
		{
			logger_.logError(getClassName(), " '", getName(), "': smith_walk supports only a constant background. Refusing to preprocess.");
			return false;
		}
		for(size_t material_id = 0; material_id < scene.getMaterials().size(); ++material_id)
		{
			const Material *material{scene.getMaterials().getById(material_id).first};
			if(!material) continue;
			const bool supported{ material->supportsSmithWalkMacro() || material->isPureDiffuseForSmithWalk() || material->type() == Material::Type::Light };
			if(!supported)
			{
				logger_.logError(getClassName(), " '", getName(), "': smith_walk supports only smith_conductor, pure-diffuse shinydiffusemat, light_mat and constant background. Material '", material->getName(), "' of type '", material->type().print(), "' is not supported. Refusing to preprocess.");
				return false;
			}
		}
		if(!scene.getVolumeRegions().empty())
		{
			logger_.logError(getClassName(), " '", getName(), "': smith_walk does not support volume regions. Refusing to preprocess.");
			return false;
		}
		if(params_.bounces_ < 1)
		{
			logger_.logError(getClassName(), " '", getName(), "': smith_walk requires bounces >= 1. Refusing to preprocess.");
			return false;
		}
		set << "smith_walk=on  ";
		// Set up the indirect layer / no direct split
		success = success;
	}
	else
	{
		if(params_.caustic_type_.has(CausticType::Photon))
		{
			success = success && createCausticMap(render_monitor, render_control);
		}
		if(params_.caustic_type_ == CausticType::Path)
		{
			set << "\nCaustics: Path" << " ";
		}
		else if(params_.caustic_type_ == CausticType::Photon)
		{
			set << "\nCaustics: Photons=";
		}
		else if(params_.caustic_type_ == CausticType::Both)
		{
			set << "\nCaustics: Path + Photons=";
		}
		if(params_.caustic_type_.has(CausticType::Photon))
		{
			set << n_caus_photons_ << " search=" << CausticPhotonIntegrator::params_.n_caus_search_ << " radius=" << CausticPhotonIntegrator::params_.caus_radius_ << " depth=" << CausticPhotonIntegrator::params_.caus_depth_ << "  ";
		}
	}

	render_monitor.stopTimer("prepass");
	logger_.logInfo(getName(), ": Photonmap building time: ", std::fixed, std::setprecision(1), render_monitor.getTimerTime("prepass"), "s", " (", num_threads_photons_, " thread(s))");

	set << "| photon maps: " << std::fixed << std::setprecision(1) << render_monitor.getTimerTime("prepass") << "s" << " [" << num_threads_photons_ << " thread(s)]";

	render_monitor.setRenderInfo(render_monitor.getRenderInfo() + set.str());

	if(logger_.isVerbose())
	{
		for(std::string line; std::getline(set, line, '\n');) logger_.logVerbose(line);
	}

	return success;
}

/*! Explicit smith_walk macro continuation: light is carried only by real successor rays
    hitting emissive surfaces, or by escaping into the (constant) background. There is no
    NEE, no photon map and no legacy mirror/glossy recursive split. Macro bounces count
    real surface events (not internal micro-collisions). */
std::pair<Rgb, float> PathIntegrator::integrateSmithWalk(Ray &ray, RandomGenerator &random_generator, ColorLayers *color_layers, bool chromatic_enabled, float wavelength) const
{
	(void)chromatic_enabled; (void)wavelength;
	Rgb radiance{0.f};
	Rgb throughput{1.f};
	float alpha{1.f};
	int bounces{0};
	bool exhausted{false};
	for(;;)
	{
		const auto [sp, tmax] = accelerator_->intersect(ray, image_film_->getCamera());
		ray.tmax_ = tmax;
		if(!sp)
		{
			// No hit: background escape. Background radiance is taken once, on the actual ray.
			const Rgb background_color{background_->eval(ray.dir_)};
			radiance += throughput * background_color;
			if(color_layers && color_layers->getFlags().has(LayerDef::Flags::BasicLayers))
			{
				if(Rgba *color_layer = color_layers->find(LayerDef::Env)) *color_layer += Rgba{throughput * background_color};
			}
			break;
		}
		const Vec3f wo{-ray.dir_};
		const Material *material{sp->getMaterial()};
		const BsdfFlags material_flags{sp->mat_data_->bsdf_flags_};
		// Visible emission from an emissive surface is added exactly once on the real hit.
		if(material_flags.has(BsdfFlags::Emit))
		{
			const Rgb emitted{sp->emit(wo)};
			radiance += throughput * emitted;
			if(color_layers && color_layers->getFlags().has(LayerDef::Flags::BasicLayers))
			{
				if(Rgba *color_layer = color_layers->find(LayerDef::Emit)) *color_layer += Rgba{throughput * emitted};
			}
		}
		if(bounces >= params_.bounces_)
		{
			// Macro depth exhausted: no further scattering, current emission already counted.
			exhausted = true;
			break;
		}
		// Russian roulette is explicitly allowed as a correct compensation, but only after the
		// first macro bounce. The throughput is unbiased because of the survival division.
		if(bounces >= std::max(1, params_.russian_roulette_min_bounces_))
		{
			const float survival{ throughput.maximum() };
			if(!(survival > 0.f)) break;
			const double random_value{ random_generator() };
			if(random_value >= static_cast<double>(std::min(1.f, survival))) break;
			throughput *= 1.f / std::min(1.f, survival);
		}
		// Material continuation. Only smith_conductor and pure-diffuse shinydiffusemat are accepted.
		SmithWalkIntegratorStream stream{ random_generator, static_cast<unsigned int>(ray.from_[Axis::X] * 1000.f) ^ static_cast<unsigned int>(ray.from_[Axis::Y] * 1000.f) ^ static_cast<unsigned int>(bounces * 2654435761u) };
		Vec3f direction;
		Rgb weight;
		SmithWalkSampleStatus status{ material->sampleSmithWalkContinuation(sp->mat_data_.get(), *sp, wo, stream, direction, weight) };
		if(status == SmithWalkSampleStatus::NotApplicable)
		{
			logger_.logError(getClassName(), " '", getName(), "': smith_walk hit a material without a continuation hook ('", material->getName(), "'). This is a configuration failure.");
			markSmithWalkBudgetFailure(std::string{"material without smith_walk continuation: "} + material->getName());
			return {Rgb{0.f}, alpha};
		}
		if(status == SmithWalkSampleStatus::BudgetExceeded)
		{
			markSmithWalkBudgetFailure(std::string{"micro-event budget on material '"} + material->getName() + "'");
			return {Rgb{0.f}, alpha};
		}
		if(status == SmithWalkSampleStatus::Absorbed) break;
		if(!(direction.lengthSquared() > 0.f)) break;
		throughput *= weight;
		if(throughput.isBlack()) break;
		const float cos_theta{ std::abs(direction * sp->n_) };
		if(!(cos_theta > 0.f)) break;
		Ray next_ray{sp->p_, direction, ray.time_, ray_min_dist_, -1.f};
		next_ray.differentials_ = sp->reflectedRay(ray.differentials_.get(), ray.dir_, direction);
		ray = std::move(next_ray);
		++bounces;
	}
	(void)exhausted;
	return {radiance, alpha};
}

std::pair<Rgb, float> PathIntegrator::integrate(Ray &ray, RandomGenerator &random_generator, std::vector<int> &correlative_sample_number, ColorLayers *color_layers, int ray_level, bool chromatic_enabled, float wavelength, int additional_depth, const RayDivision &ray_division, const PixelSamplingData &pixel_sampling_data)
{
	if(params_.smith_walk_) return integrateSmithWalk(ray, random_generator, color_layers, chromatic_enabled, wavelength);
	static int calls = 0;
	++calls;
	Rgb col {0.f};
	float alpha = 1.f;
	float w = 0.f;
	const auto [sp, tmax] = accelerator_->intersect(ray, image_film_->getCamera());
	ray.tmax_ = tmax;
	if(sp)
	{
		const BsdfFlags mat_bsdfs = sp->mat_data_->bsdf_flags_;
		const Vec3f wo{-ray.dir_};
		additional_depth = std::max(additional_depth, sp->getMaterial()->getAdditionalDepth());

		// contribution of light emitting surfaces
		if(mat_bsdfs.has(BsdfFlags::Emit))
		{
			const Rgb col_emit = sp->emit(wo);
			col += col_emit;
			if(color_layers && color_layers->getFlags().has(LayerDef::Flags::BasicLayers))
			{
				if(Rgba *color_layer = color_layers->find(LayerDef::Emit)) *color_layer += col_emit;
			}
		}

		if(mat_bsdfs.has(BsdfFlags::Diffuse))
		{
			col += estimateAllDirectLight(random_generator, color_layers, chromatic_enabled, wavelength, *sp, wo, ray_division, pixel_sampling_data);
			if(params_.caustic_type_.has(CausticType::Photon))
			{
				col += causticPhotons(color_layers, ray, *sp, wo, aa_noise_params_->clamp_indirect_, caustic_map_.get(), CausticPhotonIntegrator::params_.caus_radius_, CausticPhotonIntegrator::params_.n_caus_search_);
			}
		}
		// path tracing:
		// the first path segment is "unrolled" from the loop because for the spot the camera hit
		// we do things slightly differently (e.g. may not sample specular, need not to init BSDF anymore,
		// have more efficient ways to compute samples...)

		BsdfFlags path_flags = params_.no_recursive_ ? BsdfFlags::All : (BsdfFlags::Diffuse);

		if(mat_bsdfs.has(path_flags))
		{
			Rgb path_col(0.0);
			path_flags |= BsdfFlags{BsdfFlags::Diffuse | BsdfFlags::Reflect | BsdfFlags::Transmit};
			int n_samples = std::max(1, params_.path_samples_ / ray_division.division_);
			for(int i = 0; i < n_samples; ++i)
			{
				unsigned int offs = params_.path_samples_ * pixel_sampling_data.sample_ + pixel_sampling_data.offset_ + i; // some redunancy here...
				Rgb throughput(1.0);
				Rgb lcol, scol;
				auto hit = std::make_unique<const SurfacePoint>(*sp);
				Vec3f pwo{wo};
				Ray p_ray;

				const float wavelength_dispersive = chromatic_enabled ? sample::riS(offs) : 0.f;
				//this mat already is initialized, just sample (diffuse...non-specular?)
				float s_1 = sample::riVdC(offs);
				float s_2 = Halton::lowDiscrepancySampling(fast_random_, 2, offs);
				if(ray_division.division_ > 1)
				{
					s_1 = math::addMod1(s_1, ray_division.decorrelation_1_);
					s_2 = math::addMod1(s_2, ray_division.decorrelation_2_);
				}
				// do proper sampling now...
				Sample s(s_1, s_2, path_flags);
				scol = sp->sample(pwo, p_ray.dir_, s, w, chromatic_enabled, wavelength_dispersive, image_film_->getCamera());
				scol *= w;
				throughput = scol;
				p_ray.tmin_ = ray_min_dist_;
				p_ray.tmax_ = -1.f;
				p_ray.from_ = sp->p_;
				std::tie(hit, p_ray.tmax_) = accelerator_->intersect(p_ray, image_film_->getCamera());
				if(!hit) continue; //hit background
				if(s.sampled_flags_ != BsdfFlags::None) pwo = -p_ray.dir_; //Fix for white dots in path tracing with shiny diffuse with transparent PNG texture and transparent shadows, especially in Win32, (precision?). Sometimes the first sampling does not take place and pRay.dir is not initialized, so before this change when that happened pwo = -pRay.dir was getting a random_generator non-initialized value! This fix makes that, if the first sample fails for some reason, pwo is not modified and the rest of the sampling continues with the same pwo value. FIXME: Question: if the first sample fails, should we continue as now or should we exit the loop with the "continue" command?
				lcol = estimateOneDirectLight(random_generator, correlative_sample_number, chromatic_enabled, wavelength_dispersive, *hit, pwo, offs, ray_division, pixel_sampling_data);
				const BsdfFlags mat_bsd_fs = hit->mat_data_->bsdf_flags_;
				if(mat_bsd_fs.has(BsdfFlags::Emit))
				{
					const Rgb col_emit = hit->emit(pwo);
					lcol += col_emit;
					if(color_layers && color_layers->getFlags().has(LayerDef::Flags::BasicLayers))
					{
						if(Rgba *color_layer = color_layers->find(LayerDef::Emit)) *color_layer += col_emit;
					}
				}

				path_col += lcol * throughput;

				bool caustic = false;

				for(int depth = 1; depth < params_.bounces_; ++depth)
				{
					int d_4 = 4 * depth;
					s.s_1_ = Halton::lowDiscrepancySampling(fast_random_, d_4 + 3, offs); //ourRandom();//
					s.s_2_ = Halton::lowDiscrepancySampling(fast_random_, d_4 + 4, offs); //ourRandom();//

					if(ray_division.division_ > 1)
					{
						s_1 = math::addMod1(s_1, ray_division.decorrelation_1_);
						s_2 = math::addMod1(s_2, ray_division.decorrelation_2_);
					}

					s.flags_ = BsdfFlags::All;

					scol = hit->sample(pwo, p_ray.dir_, s, w, chromatic_enabled, wavelength_dispersive, image_film_->getCamera());
					scol *= w;
					if(scol.isBlack()) break;
					throughput *= scol;
					caustic = params_.caustic_type_.has(CausticType::Path) && s.sampled_flags_.has(BsdfFlags::Specular | BsdfFlags::Glossy | BsdfFlags::Filter);
					p_ray.tmin_ = ray_min_dist_;
					p_ray.tmax_ = -1.f;
					p_ray.from_ = hit->p_;
					auto [intersect_sp, intersect_tmax] = accelerator_->intersect(p_ray, image_film_->getCamera());
					if(!intersect_sp) break; //hit background
					std::swap(hit, intersect_sp);
					pwo = -p_ray.dir_;

					if(mat_bsd_fs.has(BsdfFlags::Diffuse)) lcol = estimateOneDirectLight(random_generator, correlative_sample_number, chromatic_enabled, wavelength_dispersive, *hit, pwo, offs, ray_division, pixel_sampling_data);
					else lcol = Rgb(0.f);

					if(mat_bsd_fs.has(BsdfFlags::Volumetric))
					{
						if(const VolumeHandler *vol = hit->getMaterial()->getVolumeHandler(hit->n_ * pwo < 0))
						{
							throughput *= vol->transmittance(p_ray);
						}
					}
					// Russian roulette for terminating paths with low probability
					if(depth > params_.russian_roulette_min_bounces_)
					{
						const float random_value = random_generator();
						const float probability = throughput.maximum();
						if(probability <= 0.f || probability < random_value) break;
						throughput *= 1.f / probability;
					}

					if(mat_bsd_fs.has(BsdfFlags::Emit) && caustic)
					{
						const Rgb col_tmp = hit->emit(pwo);
						lcol += col_tmp;
						if(color_layers && color_layers->getFlags().has(LayerDef::Flags::BasicLayers))
						{
							if(Rgba *color_layer = color_layers->find(LayerDef::Emit)) *color_layer += col_tmp;
						}
					}
					path_col += lcol * throughput;
				}
			}
			col += path_col / n_samples;
		}
		const auto [raytrace_col, raytrace_alpha]{recursiveRaytrace(random_generator, correlative_sample_number, color_layers, ray_level + 1, chromatic_enabled, wavelength, ray, mat_bsdfs, *sp, wo, additional_depth, ray_division, pixel_sampling_data)};
		col += raytrace_col;
		alpha = raytrace_alpha;
		if(color_layers)
		{
			generateCommonLayers(color_layers, *sp, *image_film_->getMaskParams(), object_index_highest_, material_index_highest_);
			generateOcclusionLayers(color_layers, *accelerator_, chromatic_enabled, wavelength, ray_division, image_film_->getCamera(), pixel_sampling_data, *sp, wo, MonteCarloIntegrator::params_.ao_samples_, SurfaceIntegrator::params_.shadow_bias_auto_, shadow_bias_, MonteCarloIntegrator::params_.ao_distance_, MonteCarloIntegrator::params_.ao_color_, MonteCarloIntegrator::params_.shadow_depth_);
			if(Rgba *color_layer = color_layers->find(LayerDef::DebugObjectTime))
			{
				const float col_combined_gray = col.col2Bri();
				if(sp->hasMotionBlur()) *color_layer += {col_combined_gray * ray.time_, 0.f, col_combined_gray * (1.f - ray.time_), 1.f};
				else *color_layer += {0.f, col_combined_gray, 0.f, 1.f};
			}
		}
	}
	else //nothing hit, return background
	{
		std::tie(col, alpha) = background(ray, color_layers, MonteCarloIntegrator::params_.transparent_background_, MonteCarloIntegrator::params_.transparent_background_refraction_, background_, ray_level);
	}

	if(vol_integrator_)
	{
		applyVolumetricEffects(col, alpha, color_layers, ray, random_generator, *vol_integrator_, MonteCarloIntegrator::params_.transparent_background_);
	}
	return {std::move(col), alpha};
}

} //namespace yafaray
