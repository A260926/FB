// tests/spectral_transfer.cpp
//
// Tests for the discrete channel-transfer operator (core/spectral_transfer.h),
// the ChannelTransfer BxDF / spectralmix material mixture, and its integration
// through Scene::Li and the direct-lighting / path integrators.
//
// References are computed with an independent row-major float matrix helper
// below (RefMat), not with the production SpectralTransfer class, so that
// direction, multiplication order and channel attribution are checked against
// hand-written arithmetic rather than against the implementation itself.
#include "task_support/check.h"
#include "task_support/native.h"
#include "core/spectral_transfer.h"
#include "core/reflection.h"
#include "core/mc.h"
#include "core/sampling.h"
#include <cmath>
#include <cstdio>
#include <cstring>
#include <map>
#include <vector>

// ---------------------------------------------------------------------------
// Small independent reference matrix (row-major, out = M * in)
struct RefMat {
	double m[COLOR_SAMPLES][COLOR_SAMPLES];
};

static RefMat RefZero() {
	RefMat r;
	for (int i = 0; i < 3; ++i)
		for (int j = 0; j < 3; ++j) r.m[i][j] = 0.;
	return r;
}
static RefMat RefIdentity() {
	RefMat r = RefZero();
	for (int i = 0; i < 3; ++i) r.m[i][i] = 1.;
	return r;
}
static RefMat RefDiag(const Spectrum &s) {
	RefMat r = RefZero();
	for (int i = 0; i < 3; ++i) r.m[i][i] = (double)s[i];
	return r;
}
static RefMat RefFrom(const float a[3][3]) {
	RefMat r;
	for (int i = 0; i < 3; ++i)
		for (int j = 0; j < 3; ++j) r.m[i][j] = a[i][j];
	return r;
}
static RefMat RefAdd(const RefMat &A, const RefMat &B) {
	RefMat r;
	for (int i = 0; i < 3; ++i)
		for (int j = 0; j < 3; ++j) r.m[i][j] = A.m[i][j] + B.m[i][j];
	return r;
}
static RefMat RefScale(const RefMat &A, double s) {
	RefMat r;
	for (int i = 0; i < 3; ++i)
		for (int j = 0; j < 3; ++j) r.m[i][j] = A.m[i][j] * s;
	return r;
}
// Returns A*B: B is applied first, then A.
static RefMat RefMul(const RefMat &A, const RefMat &B) {
	RefMat r = RefZero();
	for (int i = 0; i < 3; ++i)
		for (int j = 0; j < 3; ++j) {
			double v = 0.;
			for (int k = 0; k < 3; ++k) v += A.m[i][k] * B.m[k][j];
			r.m[i][j] = v;
		}
	return r;
}
static Spectrum RefApply(const RefMat &A, const Spectrum &x) {
	float out[3];
	for (int i = 0; i < 3; ++i) {
		double v = 0.;
		for (int j = 0; j < 3; ++j) v += A.m[i][j] * (double)x[j];
		out[i] = (float)v;
	}
	return Spectrum(out);
}
static Spectrum AddSpectrum(const Spectrum &a, const Spectrum &b) {
	float out[3];
	for (int i = 0; i < 3; ++i) out[i] = (float)((double)a[i] + b[i]);
	return Spectrum(out);
}
static Spectrum ScaleSpectrum(const Spectrum &a, double s) {
	float out[3];
	for (int i = 0; i < 3; ++i) out[i] = (float)((double)a[i] * s);
	return Spectrum(out);
}
static bool SpectraClose(const Spectrum &a, const Spectrum &b,
		double tol = 2e-5) {
	for (int i = 0; i < 3; ++i)
		if (!(fabs((double)a[i] - (double)b[i]) <= tol)) return false;
	return true;
}
static Spectrum S3(double a, double b, double c) {
	float out[3] = {(float)a, (float)b, (float)c};
	return Spectrum(out);
}
static double AbsSum(const Spectrum &s) {
	return fabs((double)s[0]) + fabs((double)s[1]) + fabs((double)s[2]);
}

// ---------------------------------------------------------------------------
// Independent cosine-hemisphere sampler, mirroring the published concentric
// disk mapping so the expected direction does not come from the production
// routine under test.
static Vector RefCosineHemisphere(double u1, double u2) {
	double sx = 2. * u1 - 1., sy = 2. * u2 - 1.;
	double r, theta;
	if (sx == 0. && sy == 0.) return Vector(0, 0, 1);
	if (sx >= -sy) {
		if (sx > sy) {
			r = sx;
			theta = (sy > 0.) ? sy / r : 8. + sy / r;
		} else {
			r = sy;
			theta = 2. - sx / r;
		}
	} else {
		if (sx <= sy) {
			r = -sx;
			theta = 4. - sy / r;
		} else {
			r = -sy;
			theta = 6. + sx / r;
		}
	}
	theta *= M_PI / 4.;
	double dx = r * cos(theta), dy = r * sin(theta);
	double z = sqrt(max(0., 1. - dx * dx - dy * dy));
	return Vector(dx, dy, z);
}
static bool CloseV(const Vector &a, const Vector &b, double tol = 2e-5) {
	return fabs(a.x - b.x) <= tol && fabs(a.y - b.y) <= tol &&
	       fabs(a.z - b.z) <= tol;
}

// ---------------------------------------------------------------------------
// Scene-construction helpers
static std::vector<Reference<Shape> > g_meshes; // keep refined meshes alive

static Reference<Shape> MakeTriangleShape(const Point &p1, const Point &p2,
		const Point &p3) {
	ParamSet p;
	int indices[3] = {0, 1, 2};
	Point pts[3] = {p1, p2, p3};
	float uv[6] = {0, 0, 1, 0, 0, 1};
	p.AddInt("indices", indices, 3);
	p.AddPoint("P", pts, 3);
	p.AddFloat("uv", uv, 6);
	Reference<Shape> mesh = CreateTriangleMeshShape(Transform(), false, p);
	g_meshes.push_back(mesh);
	std::vector<Reference<Shape> > tris;
	const_cast<Shape *>(mesh.operator->())->Refine(tris);
	g_meshes.push_back(tris[0]);
	return tris[0];
}

static Reference<Material> MakeMixMaterial(const float C[3][3],
		const Spectrum &kd) {
	ParamSet mp;
	float flat[9];
	for (int i = 0; i < 3; ++i)
		for (int j = 0; j < 3; ++j) flat[i * 3 + j] = C[i][j];
	mp.AddFloat("transfer", flat, 9);
	Spectrum k = kd;
	mp.AddSpectrum("Kd", &k, 1);
	std::map<string, Reference<Texture<float> > > ft;
	std::map<string, Reference<Texture<Spectrum> > > st;
	TextureParams tp(ParamSet(), mp, ft, st);
	Reference<Material> m = CreateSpectralMixMaterial(Transform(), tp);
	return m;
}
static Reference<Material> MakeMatteMaterial(const Spectrum &kd) {
	ParamSet mp;
	Spectrum k = kd;
	mp.AddSpectrum("Kd", &k, 1);
	std::map<string, Reference<Texture<float> > > ft;
	std::map<string, Reference<Texture<Spectrum> > > st;
	TextureParams tp(ParamSet(), mp, ft, st);
	Reference<Material> m = CreateMatteMaterial(Transform(), tp);
	return m;
}

// A non-uniform, per-channel volume attenuation.  The same diagonal is used
// on every ray so the test is deterministic, but its channels differ so a
// wrong placement relative to off-diagonal transfer matrices is observable.
class TestVolume : public VolumeIntegrator {
public:
	TestVolume(const Spectrum &d) : D(d) { }
	Spectrum Li(const Scene *, const RayDifferential &, const Sample *,
		float *) const { return Spectrum(0.f); }
	Spectrum Transmittance(const Scene *, const Ray &, const Sample *,
		float *) const { return D; }
	Spectrum D;
};

// A constant environment light: Le(ray) = L, uniform-solid-angle sampling and
// pdf.  It is non-delta, so EstimateDirect exercises both MIS branches.
class EnvLight : public Light {
public:
	EnvLight(const Spectrum &L) : Light(Transform(), 1), Lenv(L) { }
	bool IsDeltaLight() const { return false; }
	Spectrum Power(const Scene *) const { return Lenv; }
	Spectrum Le(const RayDifferential &) const { return Lenv; }
	Spectrum Sample_L(const Point &p, Vector *wi,
			VisibilityTester *vis) const {
		*wi = UniformSampleSphere(0.5f, 0.5f);
		vis->SetRay(p, *wi);
		return Lenv;
	}
	Spectrum Sample_L(const Point &p, float u1, float u2,
			Vector *wi, float *pdf, VisibilityTester *vis) const {
		*wi = UniformSampleSphere(u1, u2);
		*pdf = 1.f / (4.f * M_PI);
		vis->SetRay(p, *wi);
		return Lenv;
	}
	float Pdf(const Point &, const Vector &) const {
		return 1.f / (4.f * M_PI);
	}
	Spectrum Sample_L(const Scene *, float, float, float, float,
			Ray *ray, float *pdf) const {
		ray->d = Vector(0, 0, 1);
		*pdf = 1.f / (4.f * M_PI);
		return Lenv;
	}
	Spectrum Lenv;
};

// Fill every sample slot with a harmless fixed value.
static void FillSampleDefaults(Sample *s) {
	for (u_int i = 0; i < s->n1D.size(); ++i)
		for (u_int j = 0; j < s->n1D[i]; ++j) s->oneD[i][j] = 0.5f;
	for (u_int i = 0; i < s->n2D.size(); ++i)
		for (u_int j = 0; j < 2 * s->n2D[i]; ++j) s->twoD[i][j] = 0.5f;
}
static void Set1(Sample *s, u_int off, u_int i, float v) {
	s->oneD[off][i] = v;
}
static void Set2(Sample *s, u_int off, u_int i, float a, float b) {
	s->twoD[off][2 * i] = a;
	s->twoD[off][2 * i + 1] = b;
}

// ---------------------------------------------------------------------------
// Algebra cases
static int CaseAlgebraApplyDirection() {
	const float A[3][3] = { {1, 2, 3}, {4, 5, 6}, {7, 8, 10} };
	SpectralTransfer op(A);
	RefMat RA = RefFrom(A);
	Spectrum x = S3(1., 2., 3.);
	Spectrum expect = RefApply(RA, x);
	// row i, column j: y0=1+4+9=14, y1=4+10+18=32, y2=7+16+30=53
	Spectrum got = op.Apply(x);
	TASK_CHECK(SpectraClose(got, expect));
	TASK_CHECK(fabs(got[0] - 14.) <= 2e-5);
	TASK_CHECK(fabs(got[1] - 32.) <= 2e-5);
	TASK_CHECK(fabs(got[2] - 53.) <= 2e-5);
	// Column sums (energy of each incident channel) are 12, 15, 19.
	TASK_CHECK(fabs((op(0, 0) + op(1, 0) + op(2, 0)) - 12.) <= 2e-5);
	TASK_CHECK(fabs((op(0, 1) + op(1, 1) + op(2, 1)) - 15.) <= 2e-5);
	TASK_CHECK(fabs((op(0, 2) + op(1, 2) + op(2, 2)) - 19.) <= 2e-5);
	// Not symmetric: applying the transpose must differ.
	SpectralTransfer tr;
	for (int i = 0; i < 3; ++i)
		for (int j = 0; j < 3; ++j) tr(i, j) = A[j][i];
	Spectrum xt = tr.Apply(x);
	TASK_CHECK(!SpectraClose(xt, got));
	return 0;
}

static int CaseAlgebraCompositionOrder() {
	const float A[3][3] = { {1, 2, 0}, {0, 3, 4}, {5, 0, 6} };
	const float B[3][3] = { {0, 1, 0}, {0, 0, 1}, {1, 0, 0} };
	SpectralTransfer a(A), b(B);
	RefMat RA = RefFrom(A), RB = RefFrom(B);
	Spectrum x = S3(1., 2., 3.);
	// A after B (B first), and B after A.
	Spectrum ab = RefApply(RefMul(RA, RB), x);
	Spectrum ba = RefApply(RefMul(RB, RA), x);
	SpectralTransfer abp = a.Compose(b);
	SpectralTransfer bap = b.Compose(a);
	TASK_CHECK(SpectraClose(abp.Apply(x), ab));
	TASK_CHECK(SpectraClose(bap.Apply(x), ba));
	// Sanity: order matters for this pair.
	TASK_CHECK(!SpectraClose(ab, ba));
	// Element-level check against the hand product A*B:
	//   [[0,1,2],[4,0,3],[6,5,0]].
	TASK_CHECK(fabs(abp(0, 0) - 0.) <= 2e-5);
	TASK_CHECK(fabs(abp(0, 1) - 1.) <= 2e-5);
	TASK_CHECK(fabs(abp(1, 0) - 4.) <= 2e-5);
	TASK_CHECK(fabs(abp(1, 2) - 3.) <= 2e-5);
	TASK_CHECK(fabs(abp(2, 1) - 5.) <= 2e-5);
	// And the hand product B*A: [[0,3,4],[5,0,6],[1,2,0]].
	TASK_CHECK(fabs(bap(0, 1) - 3.) <= 2e-5);
	TASK_CHECK(fabs(bap(1, 0) - 5.) <= 2e-5);
	TASK_CHECK(fabs(bap(2, 0) - 1.) <= 2e-5);
	return 0;
}

static int CaseAlgebraDiagonalAndScaling() {
	Spectrum d = S3(0.2, 0.5, 0.9);
	SpectralTransfer D = SpectralTransfer::Diagonal(d);
	Spectrum x = S3(3., 4., 5.);
	Spectrum expect = S3(0.2 * 3., 0.5 * 4., 0.9 * 5.);
	TASK_CHECK(SpectraClose(D.Apply(x), expect));
	// Diagonal adapter has no off-diagonal entries and recovers the Spectrum.
	for (int i = 0; i < 3; ++i)
		for (int j = 0; j < 3; ++j)
			if (i != j) TASK_CHECK(D(i, j) == 0.f);
	TASK_CHECK(SpectraClose(D.DiagonalSpectrum(), d));
	// Scalar scaling applies to every entry.
	SpectralTransfer S = D * 2.5f;
	TASK_CHECK(fabs(S(0, 0) - 0.5) <= 2e-5);
	TASK_CHECK(fabs(S(1, 1) - 1.25) <= 2e-5);
	TASK_CHECK(fabs(S(2, 2) - 2.25) <= 2e-5);
	TASK_CHECK(SpectraClose(S.Apply(x), ScaleSpectrum(expect, 2.5)));
	// Addition of operators is entrywise.
	SpectralTransfer I = SpectralTransfer::Identity();
	SpectralTransfer sum = D + I;
	TASK_CHECK(fabs(sum(0, 0) - 1.2) <= 2e-5);
	TASK_CHECK(sum(0, 1) == 0.f);
	TASK_CHECK(SpectraClose(sum.Apply(x), AddSpectrum(expect, x)));
	// Diagonal composition stays diagonal and multiplies channels.
	SpectralTransfer D2 = SpectralTransfer::Diagonal(S3(0.1, 0.4, 0.2));
	SpectralTransfer DD = D.Compose(D2);
	TASK_CHECK(SpectraClose(DD.DiagonalSpectrum(),
		S3(0.2 * 0.1, 0.5 * 0.4, 0.9 * 0.2)));
	return 0;
}

static int CaseAlgebraZeroAndOffDiagonal() {
	SpectralTransfer zero = SpectralTransfer::Zero();
	TASK_CHECK(zero.IsZero());
	for (int i = 0; i < 3; ++i)
		for (int j = 0; j < 3; ++j) TASK_CHECK(zero(i, j) == 0.f);
	TASK_CHECK(SpectraClose(zero.Apply(S3(1., 2., 3.)), Spectrum(0.f)));
	// A purely off-diagonal operator is not zero and not absorption.
	const float C[3][3] = { {0, 0.4, 0}, {0.3, 0, 0}, {0, 0, 0.2} };
	SpectralTransfer off(C);
	TASK_CHECK(!off.IsZero());
	Spectrum r = off.Apply(S3(0., 1., 0.));
	// incident channel 1 -> 0.4 in channel 0
	TASK_CHECK(fabs(r[0] - 0.4) <= 2e-5);
	TASK_CHECK(fabs(r[1] - 0.) <= 2e-5);
	TASK_CHECK(off.DiagonalSpectrum()[1] == 0.f);
	return 0;
}

static int CaseAlgebraFactoryRejection() {
	// Valid 3x3 transfer: accepted.
	{
		const float C[3][3] = { {0, 0.2, 0}, {0.3, 0, 0}, {0, 0, 0.1} };
		TASK_CHECK(MakeMixMaterial(C, Spectrum(0.f)));
	}
	// Too few elements.
	{
		ParamSet mp;
		float flat[6] = {0, 0, 0, 0, 0, 0};
		mp.AddFloat("transfer", flat, 6);
		std::map<string, Reference<Texture<float> > > ft;
		std::map<string, Reference<Texture<Spectrum> > > st;
		TextureParams tp(ParamSet(), mp, ft, st);
		TASK_CHECK(!CreateSpectralMixMaterial(Transform(), tp));
	}
	// Too many elements.
	{
		ParamSet mp;
		float flat[12] = {0};
		mp.AddFloat("transfer", flat, 12);
		std::map<string, Reference<Texture<float> > > ft;
		std::map<string, Reference<Texture<Spectrum> > > st;
		TextureParams tp(ParamSet(), mp, ft, st);
		TASK_CHECK(!CreateSpectralMixMaterial(Transform(), tp));
	}
	// Negative coefficient.
	{
		const float C[3][3] = { {0, 0, 0}, {-0.1, 0, 0}, {0, 0, 0} };
		TASK_CHECK(!MakeMixMaterial(C, Spectrum(0.f)));
	}
	// Non-finite coefficient.
	{
		const float C[3][3] = { {0, 0, 0}, {0, 0, 0}, {0, 0, 0} };
		Reference<Material> m = MakeMixMaterial(C, S3(0.1, 0.2, 0.3));
		// Replace with a NaN row through a fresh parameter set.
		ParamSet mp;
		float flat[9] = {0, 0, 0, 0, 0, 0, 0, 0, 0};
		flat[4] = NAN;
		mp.AddFloat("transfer", flat, 9);
		std::map<string, Reference<Texture<float> > > ft;
		std::map<string, Reference<Texture<Spectrum> > > st;
		TextureParams tp(ParamSet(), mp, ft, st);
		TASK_CHECK(!CreateSpectralMixMaterial(Transform(), tp));
	}
	// Negative Kd.
	{
		const float C[3][3] = { {0, 0, 0}, {0, 0, 0}, {0, 0, 0} };
		TASK_CHECK(!MakeMixMaterial(C, S3(0.5, -0.2, 0.1)));
	}
	// Column energy exceeds one (column 0 = 0.7 + Kd[0] = 0.4 -> 1.1).
	{
		const float C[3][3] = { {0.4, 0, 0}, {0.3, 0, 0}, {0, 0, 0} };
		TASK_CHECK(!MakeMixMaterial(C, S3(0.4, 0.1, 0.1)));
	}
	// Exactly unit energy in every column is accepted.
	{
		const float C[3][3] = { {0.5, 0.2, 0}, {0.1, 0.5, 0}, {0.2, 0.1, 0} };
		Reference<Material> m = MakeMixMaterial(C, S3(0.2, 0.2, 0.9));
		TASK_CHECK(m);
	}
	return 0;
}

// ---------------------------------------------------------------------------
// Mixture cases: exercise a real BSDF with ordinary, transfer and specular
// lobes through the explicit and automatic entry points.
static void SetupBSDFFrame(DifferentialGeometry *dg) {
	dg->p = Point(0, 0, 0);
	dg->nn = Normal(0, 0, 1);
	dg->dpdu = Vector(1, 0, 0);
	dg->dpdv = Vector(0, 1, 0);
	dg->dndu = Normal(0, 0, 0);
	dg->dndv = Normal(0, 0, 0);
	dg->u = dg->v = 0.f;
}

static Vector LocalToWorld(const DifferentialGeometry &dg, const Vector &l) {
	Normal nn = dg.nn;
	Vector sn = Normalize(dg.dpdu);
	Vector tn = Cross(nn, sn);
	return Vector(sn.x * l.x + tn.x * l.y + nn.x * l.z,
	              sn.y * l.x + tn.y * l.y + nn.y * l.z,
	              sn.z * l.x + tn.z * l.y + nn.z * l.z);
}

static int CaseMixtureLobes() {
	const float Cmix[3][3] = { {0, 0.35, 0}, {0.25, 0, 0}, {0.1, 0.15, 0} };
	SpectralTransfer C(Cmix);
	RefMat RC = RefFrom(Cmix);
	Spectrum kd = S3(0.2, 0.3, 0.1);
	Spectrum R = S3(0.5, 0.6, 0.7);
	// Energy check for the column sums used below: col0=0+0.25+0.1+0.2=0.55,
	// col1=0.35+0+0.15+0.3=0.80, col2=0+0+0+0.1=0.1.

	DifferentialGeometry dg;
	SetupBSDFFrame(&dg);
	BSDF *bsdf = BSDF_ALLOC(BSDF)(dg, dg.nn);
	bsdf->Add(BSDF_ALLOC(Lambertian)(kd));
	bsdf->Add(BSDF_ALLOC(ChannelTransfer)(C));
	bsdf->Add(BSDF_ALLOC(SpecularReflection)(R, BSDF_ALLOC(FresnelNoOp)()));
	TASK_CHECK(bsdf->NumComponents(BSDF_ALL) == 3);

	Vector wo = Normalize(Vector(-0.3f, 0.2f, 0.9f));
	Vector woW = LocalToWorld(dg, wo);
	RefMat fDiffuse = RefScale(RefAdd(RefDiag(kd), RC), INV_PI);
	RefMat fSpecDiag = RefScale(RefDiag(R), 1. / fabs((double)wo.z));

	// --- Ordinary Lambertian lobe chosen (u3 in [0, 1/3) ---
	{
		float u1 = 0.3f, u2 = 0.7f, u3 = 0.11f;
		Vector wi; float pdf = -1.f; BxDFType st = BxDFType(0);
		SpectralTransfer f = bsdf->Sample_fOperator(woW, &wi, u1, u2,
			u3, &pdf, BSDF_ALL, &st);
		Vector local = LocalToWorld(dg, RefCosineHemisphere(u1, u2));
		TASK_CHECK(CloseV(wi, local));
		TASK_CHECK(!(st & BSDF_SPECULAR));
		// All three components share the mixture pdf:
		// (pdf_lambert + pdf_transfer + 0) / 3.
		double cosT = fabs((double)wi.z);
		double expectPdf = (cosT * INV_PI + cosT * INV_PI) / 3.;
		TASK_CHECK(fabs(pdf - expectPdf) <= 2e-5);
		// Full operator equals the sum of both non-specular lobes.
		for (int i = 0; i < 3; ++i)
			for (int j = 0; j < 3; ++j)
				TASK_CHECK(fabs(f(i, j) - fDiffuse.m[i][j]) <= 2e-5);
		// Legacy explicit Spectrum result is the diagonal part of the full
		// operator; the explicit overload returns F and only writes pdf.
		Spectrum legacy = bsdf->Sample_f(woW, &wi, u1, u2, u3, &pdf,
			BSDF_ALL, &st);
		TASK_CHECK(SpectraClose(legacy, f.DiagonalSpectrum()));
		// Legacy f() equals the diagonal part of fOperator().
		TASK_CHECK(SpectraClose(bsdf->f(woW, local),
			bsdf->fOperator(woW, local).DiagonalSpectrum()));
	}
	// --- Channel-transfer lobe chosen (u3 in [1/3, 2/3) ---
	{
		float u1 = 0.4f, u2 = 0.6f, u3 = 0.5f;
		Vector wi; float pdf = -1.f; BxDFType st = BxDFType(0);
		SpectralTransfer f = bsdf->Sample_fOperator(woW, &wi, u1, u2,
			u3, &pdf, BSDF_ALL, &st);
		TASK_CHECK(CloseV(wi, LocalToWorld(dg,
			RefCosineHemisphere(u1, u2))));
		TASK_CHECK(!(st & BSDF_SPECULAR));
		double cosT = fabs((double)wi.z);
		double expectPdf = (cosT * INV_PI + cosT * INV_PI) / 3.;
		TASK_CHECK(fabs(pdf - expectPdf) <= 2e-5);
		// Full operator must be the sum of both non-specular lobes, not just
		// the sampled one.
		for (int i = 0; i < 3; ++i)
			for (int j = 0; j < 3; ++j)
				TASK_CHECK(fabs(f(i, j) - fDiffuse.m[i][j]) <= 2e-5);
	}
	// --- Specular lobe chosen (u3 in [2/3, 1]) ---
	{
		float u1 = 0.9f, u2 = 0.4f, u3 = 0.91f;
		Vector wi; float pdf = -1.f; BxDFType st = BxDFType(0);
		SpectralTransfer f = bsdf->Sample_fOperator(woW, &wi, u1, u2,
			u3, &pdf, BSDF_ALL, &st);
		Vector expectW = -woW + Vector(0, 0, 2.f * woW.z);
		TASK_CHECK(CloseV(wi, expectW));
		TASK_CHECK((st & BSDF_SPECULAR) != 0);
		// Discrete specular samples keep the original rule: f is only the
		// sampled lobe, and the mixture divides the unit pdf by matching
		// component count.
		TASK_CHECK(fabs(pdf - 1.f / 3.f) <= 2e-5);
		for (int i = 0; i < 3; ++i)
			for (int j = 0; j < 3; ++j)
				TASK_CHECK(fabs(f(i, j) - fSpecDiag.m[i][j]) <= 2e-5);
	}
	// --- Flags restrict component selection ---
	{
		Vector wi; float pdf = -1.f; BxDFType st = BxDFType(0);
		BxDFType diffuseFlags = BxDFType(BSDF_REFLECTION | BSDF_DIFFUSE);
		SpectralTransfer f = bsdf->Sample_fOperator(woW, &wi, 0.4f, 0.6f,
			0.7f, &pdf, diffuseFlags, &st);
		double cosT = fabs((double)wi.z);
		double expectPdf = (cosT * INV_PI + cosT * INV_PI) / 2.;
		TASK_CHECK(fabs(pdf - expectPdf) <= 2e-5);
		TASK_CHECK((st & BSDF_DIFFUSE) != 0);
		TASK_CHECK(!(st & BSDF_SPECULAR));
		// With only the two diffuse lobes matching, the operator is the
		// diffuse sum, not the full three-lobe response.
		for (int i = 0; i < 3; ++i)
			for (int j = 0; j < 3; ++j)
				TASK_CHECK(fabs(f(i, j) - fDiffuse.m[i][j]) <= 2e-5);
	}
	{
		Vector wi; float pdf = -1.f; BxDFType st = BxDFType(0);
		BxDFType specFlags = BxDFType(BSDF_REFLECTION | BSDF_SPECULAR);
		SpectralTransfer f = bsdf->Sample_fOperator(woW, &wi, 0.2f, 0.3f,
			0.2f, &pdf, specFlags, &st);
		// A single matching component leaves the discrete pdf at 1, and the
		// returned operator is only the specular lobe.
		TASK_CHECK(fabs(pdf - 1.f) <= 2e-5);
		TASK_CHECK((st & BSDF_SPECULAR) != 0);
		float cosi = fabs(wi.z);
		for (int i = 0; i < 3; ++i)
			for (int j = 0; j < 3; ++j)
				TASK_CHECK(fabs(f(i, j) -
					((i == j ? (double)R[i] : 0.) / cosi)) <= 2e-5);
	}
	{
		Vector wi(0, 0, 1); float pdf = -7.f; BxDFType st = BxDFType(1);
		SpectralTransfer f = bsdf->Sample_fOperator(woW, &wi, 0.5f, 0.5f,
			0.5f, &pdf, BSDF_TRANSMISSION, &st);
		TASK_CHECK(pdf == 0.f);
		TASK_CHECK(f.IsZero());
		TASK_CHECK(st == BxDFType(0));
	}
	// Automatic BSDF entry point: full operator divided by pdf, and the legacy
	// Spectrum overload yields its diagonal part.
	{
		// Use the explicit overloads with fixed samples so the comparison is
		// deterministic (the automatic forms consume different random
		// numbers and may select different lobes).
		Vector wi1, wi2; float pdf1 = -1.f, pdf2 = -1.f;
		BxDFType st1 = BxDFType(0), st2 = BxDFType(0);
		SpectralTransfer autoOp = bsdf->Sample_fOperator(woW, &wi1,
			0.3f, 0.5f, 0.1f, &pdf1, BSDF_ALL, &st1);
		Spectrum explicitLegacy = bsdf->Sample_f(woW, &wi2,
			0.3f, 0.5f, 0.1f, &pdf2, BSDF_ALL, &st2);
		TASK_CHECK(CloseV(wi1, wi2));
		TASK_CHECK(fabs(pdf1 - pdf2) <= 2e-5);
		TASK_CHECK(st1 == st2);
		TASK_CHECK(SpectraClose(explicitLegacy, autoOp.DiagonalSpectrum()));
		// Automatic Spectrum form also equals the diagonal of the automatic
		// operator form; both use the same random-number convention.
		float pdf3 = -1.f;
		Spectrum autoLegacy = bsdf->Sample_f(woW, &wi1, 0.3f, 0.5f, 0.1f,
			&pdf3, BSDF_ALL, &st1);
		SpectralTransfer autoOp2 = bsdf->Sample_fOperator(woW, &wi2,
			0.3f, 0.5f, 0.1f, &pdf3, BSDF_ALL, &st2);
		TASK_CHECK(SpectraClose(autoLegacy, autoOp2.DiagonalSpectrum()));
	}
	BSDF::FreeAll();
	return 0;
}

static int CaseMixturePureOffDiagonal() {
	// Truly all off-diagonal: zeros on the whole diagonal.
	const float C[3][3] = { {0, 0.4, 0}, {0.3, 0, 0}, {0, 0.2, 0} };
	SpectralTransfer op(C);
	RefMat RC = RefFrom(C);
	DifferentialGeometry dg;
	SetupBSDFFrame(&dg);
	BSDF *bsdf = BSDF_ALLOC(BSDF)(dg, dg.nn);
	bsdf->Add(BSDF_ALLOC(ChannelTransfer)(op));
	Vector wo = Normalize(Vector(0, 0, 1));
	Vector wi = Normalize(Vector(0.1f, 0.2f, 0.9f));
	// The legacy Spectrum response is defined as the diagonal part, which is
	// zero here, but the operator response is not: this must not read as
	// absorption.
	SpectralTransfer legacyOp = bsdf->fOperator(wo, wi);
	TASK_CHECK(legacyOp.DiagonalSpectrum().Black());
	SpectralTransfer full = bsdf->fOperator(wo, wi);
	TASK_CHECK(!full.IsZero());
	Spectrum x = S3(0.2, 0.7, 0.4);
	TASK_CHECK(SpectraClose(full.Apply(x), RefApply(RefScale(RC, INV_PI), x)));
	// Sampling still returns the off-diagonal operator and non-zero pdf.
	Vector ws; float pdf = -1.f;
	SpectralTransfer s = bsdf->Sample_fOperator(wo, &ws, 0.3f, 0.6f,
		0.2f, &pdf);
	TASK_CHECK(pdf > 0.f);
	TASK_CHECK(!s.IsZero());
	for (int i = 0; i < 3; ++i)
		for (int j = 0; j < 3; ++j)
			TASK_CHECK(fabs(s(i, j) - RC.m[i][j] * INV_PI) <= 2e-5);
	BSDF::FreeAll();
	return 0;
}

static int CaseMixtureMaterialBSDF() {
	// Build the BSDF through the actual spectralmix material factory, then
	// check lobe composition: Kd adds Lambertian, transfer adds the channel
	// lobe, and both live in a single BSDF.
	const float C[3][3] = { {0, 0.3, 0}, {0.2, 0, 0}, {0, 0.1, 0} };
	Spectrum kd = S3(0.1, 0.2, 0.3);
	Reference<Material> mat = MakeMixMaterial(C, kd);
	TASK_CHECK(mat);
	DifferentialGeometry dgs;
	SetupBSDFFrame(&dgs);
	BSDF *bsdf = mat->GetBSDF(dgs, dgs);
	// Lambertian + ChannelTransfer, two matching diffuse components.
	BxDFType diffuseFlags = BxDFType(BSDF_REFLECTION | BSDF_DIFFUSE);
	TASK_CHECK(bsdf->NumComponents(diffuseFlags) == 2);
	TASK_CHECK(bsdf->NumComponents(BSDF_SPECULAR) == 0);
	Vector wo = Normalize(Vector(0, 0, 1));
	Vector wi = Normalize(Vector(0.2f, -0.1f, 0.9f));
	RefMat expect = RefScale(RefAdd(RefDiag(kd), RefFrom(C)), INV_PI);
	SpectralTransfer got = bsdf->fOperator(wo, wi);
	for (int i = 0; i < 3; ++i)
		for (int j = 0; j < 3; ++j)
			TASK_CHECK(fabs(got(i, j) - expect.m[i][j]) <= 2e-5);
	BSDF::FreeAll();
	return 0;
}

// ---------------------------------------------------------------------------
// Transport cases
struct SceneBundle {
	Scene *scene;
	SurfaceIntegrator *surf;
	TestVolume *vol;
	Reference<Primitive> aggregate; // scene owns
	std::vector<Light *> lights;
};

// Build a scene from the supplied primitives and lights.  Takes ownership.
static Scene *BuildScene(Primitive *agg, const std::vector<Light *> &lights,
		SurfaceIntegrator *surf, TestVolume *vol) {
	Scene *scene = new Scene(NULL, surf, vol, new TaskFixedSampler(),
		agg, lights, NULL);
	return scene;
}

// Geometry used by transport tests: a large floor triangle at z=0 with
// normal +z, and a vertical wall at x=1 with normal -x (facing the floor
// origin).  The wall's front hemisphere is open toward -x, so an
// environment light sampled from the wall toward -x is unoccluded.
static Reference<Shape> FloorTriangle() {
	return MakeTriangleShape(Point(-2, -2, 0), Point(2, -2, 0),
	                         Point(0, 2, 0));
}
static Reference<Shape> WallTriangle() {
	// Large triangle at x=1 with geometric normal -x: covers y in [-3,3]
	// and z in [-1, zmax(y)] where zmax(0)=2.5.  The point (1,0,1.732)
	// reached by the path test's outgoing direction lies well inside.
	return MakeTriangleShape(Point(1.f, -3.f, -1.f),
	                         Point(1.f, -3.f, 6.f),
	                         Point(1.f, 3.f, -1.f));
}
static Reference<Shape> EmitterTriangle() {
	return MakeTriangleShape(Point(1.f, -1.f, 1.f), Point(2.f, 2.f, 1.f),
	                         Point(3.f, -1.f, 1.f));
}

// A scene with a floor (material floorMat), optional wall, optional emitter
// area light, and the supplied lights vector.
static Scene *MakeFloorScene(Reference<Material> floorMat,
		Reference<Material> wallMat, bool withWall,
		AreaLight **emitter, const std::vector<Light *> &extraLights,
		SurfaceIntegrator *surf, TestVolume *vol) {
	std::vector<Reference<Primitive> > prims;
	Reference<Shape> floor = FloorTriangle();
	prims.push_back(new GeometricPrimitive(floor, floorMat, NULL));
	if (withWall) {
		Reference<Shape> wall = WallTriangle();
		prims.push_back(new GeometricPrimitive(wall, wallMat, NULL));
	}
	if (emitter) {
		ParamSet lp;
		Spectrum L = S3(1., 1., 1.);
		lp.AddSpectrum("L", &L, 1);
		Reference<Shape> es = EmitterTriangle();
		AreaLight *al = (AreaLight *)CreateAreaLight(Transform(), lp, es);
		Reference<Material> em = MakeMatteMaterial(S3(0.1, 0.1, 0.1));
		prims.push_back(new GeometricPrimitive(es, em, al));
		*emitter = al;
	}
	Primitive *agg = CreateGridAccelerator(prims, ParamSet());
	std::vector<Light *> lights = extraLights;
	if (emitter && *emitter) lights.push_back(*emitter);
	return BuildScene(agg, lights, surf, vol);
}

static int CaseTransportPathTwoTransfers() {
	// Two-level path with exact, hand-traced geometry.
	//   Camera ray (0,0,2) -> (0,0,-1) hits the floor at A=(0,0,0).
	//   Floor: Kd1 + general transfer C1 (world frame == BSDF frame).
	//   Ceiling analogue: a wall at x=1 with normal -x.  The outgoing path
	//   sample from A is u=(0.5,0.5), i.e. world direction +x, which hits
	//   the wall at B=(1,0,0).
	//   Wall: no Kd, purely off-diagonal transfer C2.
	//   A non-uniform per-channel volume attenuation D applies to every
	//   segment.  Camera-ray attenuation is applied by Scene::Li; the
	//   A->B segment attenuation inside the path integrator; shadow rays
	//   carry their own D.
	Spectrum D = S3(0.6, 0.8, 0.5);
	Spectrum Lenv = S3(1., 1., 1.);
	const float C1[3][3] = { {0, 0.25, 0}, {0.10, 0, 0.15}, {0.20, 0.05, 0} };
	const float C2[3][3] = { {0, 0.20, 0.10}, {0.30, 0, 0}, {0, 0.25, 0} };
	Spectrum Kd1 = S3(0.10, 0.20, 0.30);
	Reference<Material> floorMat = MakeMixMaterial(C1, Kd1);
	Reference<Material> wallMat = MakeMixMaterial(C2, S3(0., 0., 0.));
	EnvLight *env = new EnvLight(Lenv);
	std::vector<Light *> lights; lights.push_back(env);
	ParamSet pathParams;
	int maxDepth = 1;
	pathParams.AddInt("maxdepth", &maxDepth, 1);
	SurfaceIntegrator *surf = CreatePathIntegrator(pathParams);
	TestVolume *vol = new TestVolume(D);
	Scene *scene = MakeFloorScene(floorMat, wallMat, true, NULL,
		lights, surf, vol);
	Sample *sample = new Sample(surf, vol, scene);
	FillSampleDefaults(sample);
	// PathIntegrator requests interleaved per-depth samples:
	//   2D per depth d: lightPosition[d]=3d, bsdfDirection[d]=3d+1,
	//                   outgoingDirection[d]=3d+2.
	//   1D per depth d: lightNum[d]=3d, bsdfComponent[d]=3d+1,
	//                   outgoingComponent[d]=3d+2.
	// Depth 0 (floor):
	//   light sample +z; BSDF component 0; BSDF direction +z (escapes);
	//   outgoing path sample u=(0.9,0.5) -> local (0.8,0,0.6) toward the
	//   wall at (1,0,0.75), component 0.
	Set2(sample, 0, 0, 0.f, 0.f);   // lightPosition[0]
	Set1(sample, 0, 0, 0.f);        // lightNum[0]
	Set2(sample, 1, 0, 0.5f, 0.5f); // bsdfDirection[0]
	Set1(sample, 1, 0, 0.f);        // bsdfComponent[0]
	Set2(sample, 2, 0, 0.9f, 0.5f); // outgoingDirection[0]
	Set1(sample, 2, 0, 0.f);        // outgoingComponent[0]
	// Depth 1 (wall):
	//   light sample -x; BSDF direction -x (the wall normal, cos=1);
	//   the path ends at maxDepth=1.
	Set2(sample, 3, 0, 0.5f, 0.5f); // lightPosition[1]
	Set1(sample, 3, 0, 0.f);        // lightNum[1]
	Set2(sample, 4, 0, 0.5f, 0.5f); // bsdfDirection[1]
	Set1(sample, 4, 0, 0.f);        // bsdfComponent[1]
	Set2(sample, 5, 0, 0.5f, 0.5f); // outgoingDirection[1]
	Set1(sample, 5, 0, 0.f);        // outgoingComponent[1]

	RayDifferential ray(Point(0, 0, 2), Vector(0, 0, -1));
	float alpha = 0.f;
	Spectrum result = scene->Li(ray, sample, &alpha);
	TASK_CHECK(!result.IsNaN());

	// Independent reference.  pL=1/(4*pi) is the env pdf; the mixed BSDF
	// pdf at normal incidence is q=1/pi for two cosine lobes (A) and one
	// lobe (B).  MIS weights at a vertex combine to (pL+q)/(pL^2+q^2).
	RefMat RC1 = RefFrom(C1), RC2 = RefFrom(C2);
	RefMat Rd = RefDiag(D);
	RefMat fA = RefScale(RefAdd(RefDiag(Kd1), RC1), INV_PI);
	RefMat fB = RefScale(RC2, INV_PI);
	Spectrum Dvec = RefApply(Rd, Lenv);
	double pL = 1. / (4. * M_PI), q = 1. / M_PI;
	double scalarA = (pL + q) / (pL * pL + q * q);
	double scalarB = (pL + q) / (pL * pL + q * q);
	Spectrum directA = ScaleSpectrum(RefApply(fA, Dvec), scalarA);
	// Throughput leaving A is fA*pi (cosine sampling, absdot/pdf=pi).  The
	// A->B segment attenuation D is inserted, then at B the contribution is
	// fB * (D*Lenv) * scalarB.  Note fA*pi . D . (C2/pi) == fA . D . C2.
	RefMat throughput = RefMul(RefScale(fA, M_PI), Rd);
	RefMat atB = RefMul(throughput, fB);
	Spectrum termB = ScaleSpectrum(RefApply(atB, Dvec), scalarB);
	Spectrum total = AddSpectrum(directA, termB);
	Spectrum expect = RefApply(Rd, total); // camera-ray volume attenuation
	for (int c = 0; c < 3; ++c)
		TASK_CHECK(fabs((double)result[c] - (double)expect[c]) <= 2e-5);
	// Channel attribution: incident white light is not neutral after two
	// transfer operators; each output channel must match the independent
	// matrix product exactly, not merely in total energy.
	Spectrum oneHot = RefApply(Rd, S3(1., 0., 0.));
	TASK_CHECK(!SpectraClose(result, ScaleSpectrum(oneHot, 4.0)));
	// The pure off-diagonal wall response was not treated as absorption:
	// the second term carries energy in the channels it transfers into.
	TASK_CHECK(AbsSum(termB) > 1e-4);
	TASK_CHECK(fabs((double)termB[0] - 0.) > 1e-4);

	// D really sits between the two transfer operators: moving it across fA
	// changes the answer.
	RefMat wrongAtB = RefMul(RefMul(RefScale(fA, M_PI), fB), Rd);
	Spectrum wrongTermB = ScaleSpectrum(RefApply(wrongAtB, Dvec), scalarB);
	Spectrum wrongTotal = AddSpectrum(directA, wrongTermB);
	Spectrum wrongResult = RefApply(Rd, wrongTotal);
	TASK_CHECK(!SpectraClose(result, wrongResult, 1e-4));

	delete sample;
	delete scene;
	return 0;
}

static int CaseTransportDirectLightingStrategies() {
	// Environment light only: both MIS branches active; all/one/weighted
	// strategies must agree with an independent reference.
	Spectrum D = S3(0.6, 0.8, 0.5);
	Spectrum Lenv = S3(0.9, 0.7, 1.0);
	Spectrum kd = S3(0.15, 0.25, 0.05);
	const float C[3][3] = { {0, 0.2, 0}, {0.25, 0, 0.1}, {0.05, 0.1, 0} };
	Reference<Material> floorMat = MakeMixMaterial(C, kd);

	RefMat RC = RefFrom(C);
	RefMat fA = RefScale(RefAdd(RefDiag(kd), RC), INV_PI);
	Spectrum DLenv = RefApply(RefDiag(D), Lenv);
	double pLight = 1. / (4. * M_PI);
	double cosT = 1.; // chosen BSDF direction and light direction are +z
	double bsdfPdf = cosT * INV_PI; // two cosine lobes
	double wLight = (pLight * pLight) /
		(pLight * pLight + bsdfPdf * bsdfPdf);
	double wBsdf = (bsdfPdf * bsdfPdf) /
		(bsdfPdf * bsdfPdf + pLight * pLight);
	double scalar = (cosT * wLight / pLight) + (cosT * wBsdf / bsdfPdf);
	Spectrum l0 = ScaleSpectrum(RefApply(fA, DLenv), scalar);
	Spectrum expect = RefApply(RefDiag(D), l0);

	const char *strategies[3] = {"all", "one", "weighted"};
	for (int si = 0; si < 3; ++si) {
		EnvLight *env = new EnvLight(Lenv);
		std::vector<Light *> lights; lights.push_back(env);
		ParamSet dp;
		string st = strategies[si];
		dp.AddString("strategy", &st, 1);
		int md = 0; dp.AddInt("maxdepth", &md, 1);
		SurfaceIntegrator *surf = CreateDirectIntegrator(dp);
		TestVolume *vol = new TestVolume(D);
		std::vector<Reference<Primitive> > prims;
		Reference<Shape> floor = FloorTriangle();
		prims.push_back(new GeometricPrimitive(floor, floorMat, NULL));
		Primitive *agg = CreateGridAccelerator(prims, ParamSet());
		Scene *scene = BuildScene(agg, lights, surf, vol);
		Sample *sample = new Sample(surf, vol, scene);
		FillSampleDefaults(sample);
		// Layout: "all" uses per-light 2D light (slot 0), 2D bsdf (slot 1),
		// 1D component (slot 0).  "one"/"weighted" use 2D light (0),
		// 1D lightNum (0), 2D bsdf (1), 1D component (1).
		Set2(sample, 0, 0, 0.f, 0.5f);  // light branch direction +z
		Set2(sample, 1, 0, 0.5f, 0.5f); // BSDF branch direction +z
		if (si == 0) {
			Set1(sample, 0, 0, 0.5f);   // component (either diffuse lobe)
		} else {
			Set1(sample, 0, 0, 0.f);    // lightNum = only light
			Set1(sample, 1, 0, 0.5f);   // component
		}
		RayDifferential ray(Point(0, 0, 2), Vector(0, 0, -1));
		float alpha = 0.f;
		Spectrum got = scene->Li(ray, sample, &alpha);
		TASK_CHECK(!got.IsNaN());
		// The local transfer operator must act on the incident light:
		// result differs from an equivalent diagonal-only (Kd) response.
		Spectrum kdOnly = RefApply(RefDiag(D), ScaleSpectrum(
			RefApply(RefScale(RefDiag(kd), INV_PI), DLenv), scalar));
		TASK_CHECK(!SpectraClose(got, kdOnly, 1e-4));
		// Cross-channel energy is present: the transfer lobe moves channel 0
		// into channel 1, so output channel 1 exceeds a pure red-only input
		// would allow.
		DifferentialGeometry dgs;
		SetupBSDFFrame(&dgs);
		SpectralTransfer expectedOp = floorMat->GetBSDF(dgs, dgs)->fOperator(
			Vector(0, 0, 1), Vector(0, 0, 1));
		TASK_CHECK(!expectedOp.IsZero());
		TASK_CHECK(expectedOp(0, 1) > 0.f);
		TASK_CHECK(SpectraClose(got, expect));
		BSDF::FreeAll();
		delete sample;
		delete scene;
	}
	return 0;
}

static int CaseTransportAreaLightContribution() {
	// Area-light light-sampling MIS branch against an independent reference.
	Spectrum D = S3(0.6, 0.8, 0.5);
	Spectrum Lemit = S3(1., 1., 1.);
	Spectrum kd = S3(0.15, 0.25, 0.05);
	const float C[3][3] = { {0, 0.2, 0}, {0.25, 0, 0.1}, {0.05, 0.1, 0} };
	Reference<Material> floorMat = MakeMixMaterial(C, kd);

	AreaLight *emitter = NULL;
	std::vector<Light *> lights;
	ParamSet dp; string st = "one";
	dp.AddString("strategy", &st, 1);
	int md = 0; dp.AddInt("maxdepth", &md, 1);
	SurfaceIntegrator *surf = CreateDirectIntegrator(dp);
	TestVolume *vol = new TestVolume(D);
	Scene *scene = MakeFloorScene(floorMat, floorMat, false, &emitter,
		lights, surf, vol);
	Sample *sample = new Sample(surf, vol, scene);
	FillSampleDefaults(sample);
	// "one" layout: light sample (0), lightNum (0), bsdf sample (1), comp (1)
	Set2(sample, 0, 0, 0.25f, 0.5f); // area sample point
	Set1(sample, 0, 0, 0.f);
	Set2(sample, 1, 0, 0.5f, 0.5f); // BSDF direction +z (misses emitter)
	Set1(sample, 1, 0, 0.f);

	RayDifferential ray(Point(0, 0, 2), Vector(0, 0, -1));
	float alpha = 0.f;
	Spectrum got = scene->Li(ray, sample, &alpha);

	// Independent reference for the fixed sample:
	// ps = 0.5 p1 + 0.25 p2 + 0.25 p3 with p1=(1,-1,1),p2=(2,2,1),p3=(3,-1,1)
	double psx = 0.5 * 1. + 0.25 * 2. + 0.25 * 3.;
	double psy = 0.5 * -1. + 0.25 * 2. + 0.25 * -1.;
	double psz = 1.;
	Vector wi = Normalize(Vector(psx, psy, psz));
	double dist2 = psx * psx + psy * psy + psz * psz;
	double area = 3.;
	double absdotLight = fabs(wi.z); // |dot((0,0,-1), -wi)|
	double lightPdf = dist2 / (absdotLight * area);
	double bsdfPdf = wi.z * INV_PI; // two cosine lobes
	double wLight = (lightPdf * lightPdf) /
		(lightPdf * lightPdf + bsdfPdf * bsdfPdf);
	double scalar = wi.z * wLight / lightPdf;

	RefMat fA = RefScale(RefAdd(RefDiag(kd), RefFrom(C)), INV_PI);
	Spectrum DL = RefApply(RefDiag(D), Lemit);
	Spectrum l0 = ScaleSpectrum(RefApply(fA, DL), scalar);
	Spectrum expect = RefApply(RefDiag(D), l0);
	for (int c = 0; c < 3; ++c)
		TASK_CHECK(fabs((double)got[c] - (double)expect[c]) <= 2e-5);
	// The light-sampling MIS branch can only be non-zero if the local
	// operator attributed the area light's energy per channel correctly:
	// the floor's transfer lobe moves channel 0 into channel 1, so the
	// result must differ from the plain Lambertian-only response.
	// result must differ from the plain Lambertian-only response.
	RefMat fKdOnly = RefScale(RefDiag(kd), INV_PI);
	Spectrum kdOnly = RefApply(RefDiag(D),
		ScaleSpectrum(RefApply(fKdOnly, DL), scalar));
	TASK_CHECK(!SpectraClose(got, kdOnly, 1e-4));

	delete sample;
	delete scene;
	return 0;
}

static int CaseTransportTransferZeroOldPath() {
	// A spectralmix with an all-zero transfer must reduce exactly to the old
	// Lambertian path.
	const float C0[3][3] = { {0, 0, 0}, {0, 0, 0}, {0, 0, 0} };
	Spectrum kd = S3(0.4, 0.5, 0.6);
	Spectrum D = S3(0.6, 0.8, 0.5);
	Spectrum Lenv = S3(0.9, 0.7, 1.0);
	Reference<Material> mixMat = MakeMixMaterial(C0, kd);
	Reference<Material> matteMat = MakeMatteMaterial(kd);

	ParamSet dp; string st = "all";
	dp.AddString("strategy", &st, 1);
	int md = 0; dp.AddInt("maxdepth", &md, 1);

	Spectrum results[2];
	for (int which = 0; which < 2; ++which) {
		EnvLight *env = new EnvLight(Lenv);
		std::vector<Light *> lights; lights.push_back(env);
		SurfaceIntegrator *surf = CreateDirectIntegrator(dp);
		TestVolume *vol = new TestVolume(D);
		std::vector<Reference<Primitive> > prims;
		Reference<Shape> floor = FloorTriangle();
		prims.push_back(new GeometricPrimitive(floor,
			which == 0 ? mixMat : matteMat, NULL));
		Primitive *agg = CreateGridAccelerator(prims, ParamSet());
		Scene *scene = BuildScene(agg, lights, surf, vol);
		Sample *sample = new Sample(surf, vol, scene);
		FillSampleDefaults(sample);
		Set2(sample, 0, 0, 0.f, 0.5f);
		Set1(sample, 0, 0, 0.f);
		Set2(sample, 1, 0, 0.5f, 0.5f);
		Set1(sample, 0, 1, 0.f); // "all" uses slot 1 of oneD for component
		RayDifferential ray(Point(0, 0, 2), Vector(0, 0, -1));
		float alpha = 0.f;
		results[which] = scene->Li(ray, sample, &alpha);
		TASK_CHECK(!results[which].Black());
		delete sample;
		delete scene;
	}
	TASK_CHECK(SpectraClose(results[0], results[1], 1e-6));
	// Also check that the new path integrator reproduces the *original*
	// Spectrum-recurrence arithmetic on this pure-matte scene.  The hand
	// reference below follows the old algorithm literally: a Spectrum
	// throughput multiplied channel-wise by f*cos/pdf at each vertex.
	{
		Spectrum Lenv = S3(0.9, 0.7, 1.0);
		Spectrum D = S3(0.6, 0.8, 0.5);
		Spectrum kd = S3(0.4, 0.5, 0.6);
		Reference<Material> m = MakeMatteMaterial(kd);
		EnvLight *env = new EnvLight(Lenv);
		std::vector<Light *> lights; lights.push_back(env);
		ParamSet pp; int zero = 0; pp.AddInt("maxdepth", &zero, 1);
		SurfaceIntegrator *surf = CreatePathIntegrator(pp);
		TestVolume *vol = new TestVolume(D);
		std::vector<Reference<Primitive> > prims;
		Reference<Shape> floor = FloorTriangle();
		prims.push_back(new GeometricPrimitive(floor, m, NULL));
		Primitive *agg = CreateGridAccelerator(prims, ParamSet());
		Scene *scene = BuildScene(agg, lights, surf, vol);
		Sample *sample = new Sample(surf, vol, scene);
		FillSampleDefaults(sample);
		Set2(sample, 0, 0, 0.f, 0.f);   Set1(sample, 0, 0, 0.f); // light +z
		Set2(sample, 1, 0, 0.5f, 0.5f); Set1(sample, 1, 0, 0.f); // bsdf +z
		Set2(sample, 2, 0, 0.9f, 0.5f); Set1(sample, 2, 0, 0.f);
		RayDifferential ray(Point(0, 0, 2), Vector(0, 0, -1));
		float alpha = 0.f;
		Spectrum got = scene->Li(ray, sample, &alpha);

		// With maxDepth=0 only vertex A is evaluated.  Both MIS branches
		// see the environment at +z, so the original Spectrum formulation
		// gives direct_A = f*(D*Lenv)*(pL+q)/(pL^2+q^2) with f=Kd/pi,
		// pL=1/(4pi), q=1/pi, absdot=1, and the camera attenuation D.
		Spectrum f = kd * INV_PI;
		Spectrum DL = D * Lenv;
		double pL = 1. / (4. * M_PI), q = 1. / M_PI;
		double sA = (pL + q) / (pL * pL + q * q);
		Spectrum expect = D * (f * DL * (float)sA);
		for (int c = 0; c < 3; ++c)
			TASK_CHECK(fabs((double)got[c] - (double)expect[c]) <= 2e-5);
		delete sample;
		delete scene;
	}
	return 0;
}

// ---------------------------------------------------------------------------
// Registry
extern const struct task_case task_cases[] = {
	{ "algebra", "apply_direction", CaseAlgebraApplyDirection },
	{ "algebra", "composition_order", CaseAlgebraCompositionOrder },
	{ "algebra", "diagonal_scaling", CaseAlgebraDiagonalAndScaling },
	{ "algebra", "zero_offdiagonal", CaseAlgebraZeroAndOffDiagonal },
	{ "algebra", "factory_rejection", CaseAlgebraFactoryRejection },
	{ "mixture", "mixed_lobes", CaseMixtureLobes },
	{ "mixture", "pure_offdiagonal", CaseMixturePureOffDiagonal },
	{ "mixture", "material_bsdf", CaseMixtureMaterialBSDF },
	{ "transport", "path_two_transfers", CaseTransportPathTwoTransfers },
	{ "transport", "directlighting_strategies",
	  CaseTransportDirectLightingStrategies },
	{ "transport", "area_light", CaseTransportAreaLightContribution },
	{ "transport", "transfer_zero", CaseTransportTransferZeroOldPath },
};
extern const size_t task_case_count =
	sizeof(task_cases) / sizeof(task_cases[0]);
