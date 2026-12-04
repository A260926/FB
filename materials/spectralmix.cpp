
/*
    spectralmix.cpp*
    spectralmix material: a discrete-channel linear transfer coating plus an
    ordinary Lambertian Kd component, mixed inside one real BSDF.

    Channel and energy convention (see core/spectral_transfer.h and README):
      * transfer is the row-major COLOR_SAMPLES x COLOR_SAMPLES matrix C with
        C[i][j] = coefficient taking incident channel j to outgoing channel i;
        the parameter array must contain exactly COLOR_SAMPLES^2 floats.
      * The transfer BxDF reflects C / pi with cosine-hemisphere sampling, the
        same sampling rule and pdf as Lambertian.  Its legacy Spectrum f()
        query is defined as the diagonal part of C/pi; the full off-diagonal
        response is carried by the SpectralTransfer operator path.
      * Kd is an ordinary constant (for this step) diffuse Spectrum added as a
        real Lambertian lobe.  Validation guarantees
        sum_i C[i][j] + Kd[j] <= 1 for every column j (energy budget).
*/

#include "pbrt.h"
#include "material.h"
#include "mc.h"
#include "spectral_transfer.h"

// SpectralTransferBxDF: channel-mixing diffuse reflection.
class SpectralTransferBxDF : public BxDF {
public:
	SpectralTransferBxDF(const SpectralTransfer &C)
		: BxDF(BxDFType(BSDF_REFLECTION | BSDF_DIFFUSE)),
		  transferOverPi(C * INV_PI) {
	}
	// Legacy Spectrum query: the diagonal part of the operator only.
	Spectrum f(const Vector &wo, const Vector &wi) const {
		return transferOverPi.DiagonalSpectrum();
	}
	// Full channel-mixing operator: F = C / pi, direction independent.
	SpectralTransfer fOp(const Vector &wo, const Vector &wi) const {
		return transferOverPi;
	}
	// Cosine-hemisphere sampling, identical to BxDF's default diffuse rule.
	SpectralTransfer Sample_fOp(const Vector &wo, Vector *wi,
			float u1, float u2, float *pdf) const {
		*wi = CosineSampleHemisphere(u1, u2);
		if (wo.z < 0.f) wi->z *= -1.f;
		*pdf = Pdf(wo, *wi);
		return transferOverPi;
	}
private:
	SpectralTransfer transferOverPi;
};

// SpectralMix Material Declarations
class SpectralMixMaterial : public Material {
public:
	SpectralMixMaterial(const SpectralTransfer &transfer,
	                    Reference<Texture<Spectrum> > kd)
		: C(transfer), Kd(kd) {
	}
	BSDF *GetBSDF(const DifferentialGeometry &dgGeom,
	              const DifferentialGeometry &dgShading) const;
private:
	// SpectralMix Private Data
	SpectralTransfer C;
	Reference<Texture<Spectrum> > Kd;
};

// SpectralMix Method Definitions
BSDF *SpectralMixMaterial::GetBSDF(const DifferentialGeometry &dgGeom,
		const DifferentialGeometry &dgShading) const {
	// Constant parameters only for this step; no bump mapping.
	BSDF *bsdf = BSDF_ALLOC(BSDF)(dgShading, dgGeom.nn);
	// Transfer component: C/pi with cosine sampling (always present; an
	// all-zero C is the "transfer off" case).
	bsdf->Add(BSDF_ALLOC(SpectralTransferBxDF)(C));
	// Ordinary diffuse Kd component using the original Lambertian BxDF.
	Spectrum kd = Kd->Evaluate(dgShading).Clamp();
	if (!kd.Black())
		bsdf->Add(BSDF_ALLOC(Lambertian)(kd));
	return bsdf;
}

extern "C" DLLEXPORT Material *CreateSpectralMixMaterial(
		const Transform &xform, const TextureParams &mp) {
	(void)xform;
	int nTransfer = 0;
	const float *values =
		mp.GetMaterialParams().FindFloat("transfer", &nTransfer);
	// Kd is a plain constant Spectrum for this step, defaulting to black.
	Spectrum kd = mp.FindSpectrum("Kd", Spectrum(0.f));
	SpectralTransfer C;
	if (!SpectralTransfer::MakeChecked(values, nTransfer, kd, &C)) {
		Warning("spectralmix: 'transfer' must have exactly %d finite "
			"non-negative entries and each column sum plus the matching "
			"Kd channel must be <= 1; refusing to create material.",
			COLOR_SAMPLES * COLOR_SAMPLES);
		return NULL;
	}
	Reference<Texture<Spectrum> > kdTexture =
		mp.GetSpectrumTexture("Kd", kd);
	return new SpectralMixMaterial(C, kdTexture);
}
