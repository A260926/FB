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

// spectralmix.cpp*
//
// "spectralmix": a diffuse coating that transfers incident energy between
// discrete color channels.  It is described by a row-major
// COLOR_SAMPLES x COLOR_SAMPLES matrix _transfer_: entry (i, j) is the
// coefficient from incident channel j to outgoing channel i.  The transfer
// lobe's reflectance is _transfer_ / pi (cosine-weighted, same-hemisphere
// reflection).  An optional ordinary diffuse _Kd_ term (default zero)
// contributes a Lambertian lobe in the same BSDF.
//
// Energy convention: both _transfer_ and _Kd_ are non-negative and finite,
// and for every incident channel j the sum_i transfer(i, j) + Kd[j] is at
// most 1.  A material violating this (or whose _transfer_ does not have
// exactly COLOR_SAMPLES*COLOR_SAMPLES entries) fails to build: the factory
// returns NULL.
#include "pbrt.h"
#include "material.h"
// SpectralMix Class Declarations
class SpectralMixMaterial : public Material {
public:
	// SpectralMixMaterial Public Methods
	SpectralMixMaterial(const SpectralTransfer &transfer,
	                    const Spectrum &kd)
		: C(transfer), Kd(kd) {
	}
	BSDF *GetBSDF(const DifferentialGeometry &dgGeom,
	              const DifferentialGeometry &dgShading) const;
private:
	// SpectralMixMaterial Private Data
	SpectralTransfer C;
	Spectrum Kd;
};
// SpectralMixMaterial Method Definitions
BSDF *SpectralMixMaterial::GetBSDF(
		const DifferentialGeometry &dgGeom,
		const DifferentialGeometry &dgShading) const {
	BSDF *bsdf = BSDF_ALLOC(BSDF)(dgShading, dgGeom.nn);
	// The channel-transfer lobe, unless the matrix is all zero.
	if (!C.IsZero())
		bsdf->Add(BSDF_ALLOC(SpectralMix)(C));
	// The ordinary diffuse part, unless black.
	Spectrum kd = Kd.Clamp();
	if (!kd.Black())
		bsdf->Add(BSDF_ALLOC(Lambertian)(kd));
	return bsdf;
}
// Helper: look up a float array parameter through geometry then material
// params, matching TextureParams' lookup order.
static const float *FindTransfer(const TextureParams &mp, int *nItems) {
	const float *f = mp.GetGeomParams().FindFloat("transfer", nItems);
	if (f) return f;
	return mp.GetMaterialParams().FindFloat("transfer", nItems);
}
extern "C" DLLEXPORT Material *CreateSpectralMixMaterial(
		const Transform &xform, const TextureParams &mp) {
	// Parse the transfer matrix.  It must consist of exactly
	// COLOR_SAMPLES*COLOR_SAMPLES non-negative, finite values.
	int nTransfer = 0;
	const float *transfer = FindTransfer(mp, &nTransfer);
	if (!transfer || nTransfer != COLOR_SAMPLES*COLOR_SAMPLES)
		return NULL;
	SpectralTransfer C =
		SpectralTransfer::FromRowMajor(transfer);
	if (!C.IsFinite() || !C.IsNonNegative())
		return NULL;
	Spectrum kd = mp.FindSpectrum("Kd", Spectrum(0.f));
	if (!kd.IsFinite())
		return NULL;
	for (int i = 0; i < COLOR_SAMPLES; ++i)
		if (kd[i] < 0.f) return NULL;
	// Energy constraint: each incident column (plus the matching Kd
	// component) must transmit at most all of its energy.
	for (int j = 0; j < COLOR_SAMPLES; ++j) {
		float sum = kd[j];
		for (int i = 0; i < COLOR_SAMPLES; ++i)
			sum += C(i, j);
		if (sum > 1.f) return NULL;
	}
	return new SpectralMixMaterial(C, kd);
}
