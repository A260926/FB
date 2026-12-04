
/*
    pbrt source code Copyright(c) 1998-2010 Matt Pharr and Greg Humphreys.

    This file is part of pbrt.

    pbrt is free software; you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation; either version 2 of the License, or
    (at your option) any later version.  Note that the text contents of
    the book "Physically Based Rendering" are *not* licensed under the
    GNU GPL.

    pbrt is distributed in the hope that it will be useful,
    but WITHOUT ANY WARRANTY; without even the implied warranty of
    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
    GNU General Public License for more details.

    You should have received a copy of the GNU General Public License
    along with this program.  If not, see <http://www.gnu.org/licenses/>.

 */

// path.cpp*
#include "pbrt.h"
#include "transport.h"
#include "scene.h"
// PathIntegrator Declarations
class PathIntegrator : public SurfaceIntegrator {
public:
	// PathIntegrator Public Methods
	Spectrum Li(const Scene *scene, const RayDifferential &ray, const Sample *sample, float *alpha) const;
	void RequestSamples(Sample *sample, const Scene *scene);
	PathIntegrator(int md) { maxDepth = md; }
private:
	// PathIntegrator Private Data
	int maxDepth;
	#define SAMPLE_DEPTH 3
	int lightPositionOffset[SAMPLE_DEPTH];
	int lightNumOffset[SAMPLE_DEPTH];
	int bsdfDirectionOffset[SAMPLE_DEPTH];
	int bsdfComponentOffset[SAMPLE_DEPTH];
	int outgoingDirectionOffset[SAMPLE_DEPTH];
	int outgoingComponentOffset[SAMPLE_DEPTH];
};
// PathIntegrator Method Definitions
void PathIntegrator::RequestSamples(Sample *sample,
		const Scene *scene) {
	for (int i = 0; i < SAMPLE_DEPTH; ++i) {
		lightPositionOffset[i] = sample->Add2D(1);
		lightNumOffset[i] = sample->Add1D(1);
		bsdfDirectionOffset[i] = sample->Add2D(1);
		bsdfComponentOffset[i] = sample->Add1D(1);
		outgoingDirectionOffset[i] = sample->Add2D(1);
		outgoingComponentOffset[i] = sample->Add1D(1);
	}
}
Spectrum PathIntegrator::Li(const Scene *scene,
		const RayDifferential &r, const Sample *sample,
		float *alpha) const {
	// Declare common path integration variables
	// The throughput is an operator T composed eye-end to light-end: after
	// each new scattering F at the current vertex T is updated as T = T*F
	// (the new scattering is the right factor, closest to the light).
	// Emission and direct lighting at the endpoint are applied through T;
	// Spectrum attenuation is inserted as a diagonal at its segment.
	SpectralTransfer pathThroughput = SpectralTransfer::Identity();
	Spectrum L = 0.;
	RayDifferential ray(r);
	bool specularBounce = false;
	for (int pathLength = 0; ; ++pathLength) {
		// Find next vertex of path
		Intersection isect;
		if (!scene->Intersect(ray, &isect)) {
			// Stop path sampling since no intersection was found
			if (pathLength == 0) {
			    for (u_int i = 0; i < scene->lights.size(); ++i)
			       L += scene->lights[i]->Le(ray);
			    if (alpha) {
			        if (L != 0.) *alpha = 1.;
			        else *alpha = 0.;
			    }
			}
			else if (pathLength > 0 && alpha && specularBounce) {
			    for (u_int i = 0; i < scene->lights.size(); ++i)
			       L += pathThroughput.Apply(scene->lights[i]->Le(ray));
			}
			break;
		}
		if (pathLength == 0) {
			r.maxt = ray.maxt;
			if (alpha) *alpha = 1.;
		}
		else
			// Insert this segment's Spectrum attenuation as a diagonal
			// operator at its actual position in the chain.
			pathThroughput = pathThroughput *
				SpectralTransfer::Diagonal(scene->Transmittance(ray));
		// Possibly add emitted light at path vertex
		if (pathLength == 0 || specularBounce)
			L += pathThroughput.Apply(isect.Le(-ray.d));
		// Evaluate BSDF at hit point
		BSDF *bsdf = isect.GetBSDF(ray);
		// Sample illumination from lights to find path contribution
		const Point &p = bsdf->dgShading.p;
		const Normal &n = bsdf->dgShading.nn;
		Vector wo = -ray.d;
		if (pathLength < SAMPLE_DEPTH)
			L += pathThroughput.Apply(
				UniformSampleOneLight(scene, p, n,
					wo, bsdf, sample,
					lightPositionOffset[pathLength],
					lightNumOffset[pathLength],
					bsdfDirectionOffset[pathLength],
					bsdfComponentOffset[pathLength]));
		else
			L += pathThroughput.Apply(
				UniformSampleOneLight(scene, p, n,
					wo, bsdf, sample));
		// Sample BSDF to get new path direction
		// Get random numbers for sampling new direction, _bs1_, _bs2_, and _bcs_
		float bs1, bs2, bcs;
		if (pathLength < SAMPLE_DEPTH) {
			bs1 = sample->twoD[outgoingDirectionOffset[pathLength]][0];
			bs2 = sample->twoD[outgoingDirectionOffset[pathLength]][1];
			bcs = sample->oneD[outgoingComponentOffset[pathLength]][0];
		}
		else {
			bs1 = RandomFloat();
			bs2 = RandomFloat();
			bcs = RandomFloat();
		}
		Vector wi;
		float pdf;
		BxDFType flags;
		SpectralTransfer f = bsdf->Sample_fOp(wo, &wi, bs1, bs2, bcs,
			&pdf, BSDF_ALL, &flags);
		if (f.IsZero() || pdf == 0.)
			break;
		specularBounce = (flags & BSDF_SPECULAR) != 0;
		// Fold the cosine/pdf scalar weight in the same operation order as
		// the legacy Spectrum update, then compose the new scattering F on
		// the right of the eye-to-light throughput operator.
		SpectralTransfer fw = f * AbsDot(wi, n);
		fw *= (1.f / pdf);
		pathThroughput = pathThroughput * fw;
		ray = RayDifferential(p, wi);
		// Possibly terminate the path
		if (pathLength > 3) {
			float continueProbability = .5f;
			if (RandomFloat() > continueProbability)
				break;
			pathThroughput *= (1.f / continueProbability);
		}
		if (pathLength == maxDepth)
			break;
	}
	return L;
}
extern "C" DLLEXPORT SurfaceIntegrator *CreateSurfaceIntegrator(const ParamSet &params) {
	int maxDepth = params.FindOneInt("maxdepth", 5);
	return new PathIntegrator(maxDepth);
}
