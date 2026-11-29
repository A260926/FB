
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
// A material combining an ordinary Lambertian diffuse term (Kd) with a
// discrete channel-transfer term (transfer).  See README-spectral-transfer
// for the channel ordering and energy conventions.  In short:
//
//   transfer is a COLOR_SAMPLES x COLOR_SAMPLES matrix C, row-major, where
//   C[i][j] is the coefficient taking incident channel j to outgoing
//   channel i.  The transfer lobe's BSDF is C / pi on the hemisphere and
//   is cosine-sampled.  Kd adds an ordinary Lambertian lobe.  Each column
//   of C, plus the corresponding channel of Kd, must sum to at most one so
//   that no incident channel reflects more energy than it carries.
#include "pbrt.h"
#include "material.h"
#include "reflection.h"
#include "spectral_transfer.h"
#include <cmath>
// SpectralMix Class Declarations
class SpectralMix : public Material {
public:
	// SpectralMix Public Methods
	SpectralMix(const Spectrum &kd, const SpectralTransfer &transfer)
		: Kd(kd), transfer(transfer) { }
	BSDF *GetBSDF(const DifferentialGeometry &dgGeom,
	              const DifferentialGeometry &dgShading) const;
private:
	// SpectralMix Private Data
	Spectrum Kd;
	SpectralTransfer transfer;
};
// SpectralMix Method Definitions
BSDF *SpectralMix::GetBSDF(const DifferentialGeometry &dgGeom,
		const DifferentialGeometry &dgShading) const {
	BSDF *bsdf = BSDF_ALLOC(BSDF)(dgShading, dgGeom.nn);
	// Ordinary Lambertian lobe, included only when it carries energy
	if (!Kd.Black())
		bsdf->Add(BSDF_ALLOC(Lambertian)(Kd));
	// Channel-transfer lobe.  A purely off-diagonal response is still a
	// non-zero radiator and must not be mistaken for absorption.
	if (!transfer.IsZero())
		bsdf->Add(BSDF_ALLOC(ChannelTransfer)(transfer));
	return bsdf;
}
// Extract the transfer matrix, which has exactly COLOR_SAMPLES*COLOR_SAMPLES
// elements.  pbrt can carry it either as one flat float array or as
// COLOR_SAMPLES per-row colors (each a Spectrum).  Anything else is rejected.
static bool ExtractTransfer(const ParamSet &geomp, const ParamSet &matp,
		SpectralTransfer *out) {
	int n = 0;
	const float *flat = geomp.FindFloat("transfer", &n);
	if (!flat) flat = matp.FindFloat("transfer", &n);
	if (flat) {
		if (n != COLOR_SAMPLES * COLOR_SAMPLES) {
			Error("spectralmix: \"transfer\" must have exactly %d "
				"elements, got %d.", COLOR_SAMPLES * COLOR_SAMPLES, n);
			return false;
		}
		float matrix[COLOR_SAMPLES][COLOR_SAMPLES];
		for (int i = 0; i < COLOR_SAMPLES; ++i)
			for (int j = 0; j < COLOR_SAMPLES; ++j)
				matrix[i][j] = flat[i * COLOR_SAMPLES + j];
		*out = SpectralTransfer(matrix);
		return true;
	}
	int nRows = 0;
	const Spectrum *rows = geomp.FindSpectrum("transfer", &nRows);
	if (!rows) rows = matp.FindSpectrum("transfer", &nRows);
	if (rows) {
		if (nRows != COLOR_SAMPLES) {
			Error("spectralmix: \"transfer\" must have exactly %d "
				"colors (%d elements), got %d colors (%d elements).",
				COLOR_SAMPLES, COLOR_SAMPLES * COLOR_SAMPLES,
				nRows, nRows * COLOR_SAMPLES);
			return false;
		}
		float matrix[COLOR_SAMPLES][COLOR_SAMPLES];
		for (int i = 0; i < COLOR_SAMPLES; ++i)
			for (int j = 0; j < COLOR_SAMPLES; ++j)
				matrix[i][j] = rows[i][j];
		*out = SpectralTransfer(matrix);
		return true;
	}
	Error("spectralmix: missing \"transfer\" parameter; it must have "
		"exactly %d elements.", COLOR_SAMPLES * COLOR_SAMPLES);
	return false;
}
// Extract Kd, an optional constant spectrum defaulting to zero.
static bool ExtractKd(const ParamSet &geomp, const ParamSet &matp,
		Spectrum *kd) {
	int n = 0;
	const Spectrum *s = geomp.FindSpectrum("Kd", &n);
	if (!s) s = matp.FindSpectrum("Kd", &n);
	if (!s) { *kd = Spectrum(0.f); return true; }
	if (n != 1) {
		Error("spectralmix: \"Kd\" must be a single color, got %d.", n);
		return false;
	}
	*kd = s[0];
	return true;
}
extern "C" DLLEXPORT Material *CreateSpectralMixMaterial(
		const Transform &xform, const TextureParams &mp) {
	const ParamSet &geomp = mp.GetGeomParams();
	const ParamSet &matp = mp.GetMaterialParams();
	SpectralTransfer transfer;
	Spectrum kd;
	if (!ExtractTransfer(geomp, matp, &transfer))
		return NULL;
	if (!ExtractKd(geomp, matp, &kd))
		return NULL;
	// Validate every coefficient: non-negative and finite
	bool valid = true;
	for (int i = 0; i < COLOR_SAMPLES; ++i)
		for (int j = 0; j < COLOR_SAMPLES; ++j) {
			float v = transfer(i, j);
			if (!std::isfinite(v) || v < 0.f) {
				Error("spectralmix: \"transfer\" entry (%d,%d) = %f is "
					"negative or non-finite.", i, j, v);
				valid = false;
			}
		}
	for (int i = 0; i < COLOR_SAMPLES; ++i) {
		float v = kd[i];
		if (!std::isfinite(v) || v < 0.f) {
			Error("spectralmix: \"Kd\" channel %d = %f is negative or "
				"non-finite.", i, v);
			valid = false;
		}
	}
	if (!valid) return NULL;
	// Energy: column j of C plus Kd[j] is the total reflectance of
	// incident channel j and must not exceed one.
	for (int j = 0; j < COLOR_SAMPLES; ++j) {
		double sum = double(kd[j]);
		for (int i = 0; i < COLOR_SAMPLES; ++i)
			sum += double(transfer(i, j));
		if (sum > 1.0 + 1e-6) {
			Error("spectralmix: incident channel %d reflects %f, "
				"exceeding unit energy.", j, sum);
			return NULL;
		}
	}
	return new SpectralMix(kd, transfer);
}
// pbrt loads a material plugin by looking up "CreateMaterial".  Expose that
// conventional entry point as well so the material can be selected by name
// from a scene description; the task-facing factory above is the primary
// public symbol.
extern "C" DLLEXPORT Material *CreateMaterial(const Transform &xform,
		const TextureParams &mp) {
	return CreateSpectralMixMaterial(xform, mp);
}
