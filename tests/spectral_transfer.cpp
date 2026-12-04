
/*
    tests/spectral_transfer.cpp

    Tests for the discrete-channel linear transfer material "spectralmix".

    Three registered groups (driven by task_support/driver.c via
    task_support/check.h):
      algebra   - SpectralTransfer matrix algebra, order, diagonal adaption,
                  parameter validation and factory rejection;
      mixture   - fixed samples driven through a real BSDF containing the
                  real spectralmix transfer lobe plus Lambertian and a
                  specular lobe, with hand-checked direction / flags / pdf /
                  full operator;
      transport - real Scene::Li through both integrators and the MIS
                  branches, including a two-transfer path with non-uniform
                  channel attenuation checked against an independent matrix
                  product, pure off-diagonal transfer, direct/area/environment
                  contributions and the C=0 legacy path.

    All numeric comparisons use an absolute tolerance of 2e-5.  Deterministic
    fixed samples are used everywhere a reference is compared; no random
    quadrature is used for the asserted transport values.
*/

#include "task_support/check.h"
#include "task_support/native.h"
#include "mc.h"

#include <cmath>
#include <cstdio>
#include <limits>
#include <map>
#include <string>
#include <vector>

using std::map;
using std::string;
using std::vector;

namespace {

constexpr float TASK_TOL = 2e-5f;

Spectrum Spec(float r, float g, float b) {
	float c[COLOR_SAMPLES] = { r, g, b };
	return Spectrum(c);
}

DifferentialGeometry FlatDG() {
	DifferentialGeometry dg;
	dg.p = Point(0.f, 0.f, 0.f);
	dg.nn = Normal(0.f, 0.f, 1.f);
	dg.dpdu = Vector(1.f, 0.f, 0.f);
	dg.dpdv = Vector(0.f, 1.f, 0.f);
	dg.dndu = Normal(0.f, 0.f, 0.f);
	dg.dndv = Normal(0.f, 0.f, 0.f);
	dg.u = dg.v = 0.f;
	dg.shape = NULL;
	return dg;
}

bool CloseF(float a, float b, float tol = TASK_TOL) {
	return std::isfinite(a) && std::isfinite(b) && fabsf(a - b) <= tol;
}
bool CloseSpec(const Spectrum &a, const Spectrum &b, float tol = TASK_TOL) {
	for (int i = 0; i < COLOR_SAMPLES; ++i)
		if (!CloseF(a.Channel(i), b.Channel(i), tol))
			return false;
	return true;
}
bool CloseOp(const SpectralTransfer &a, const SpectralTransfer &b,
             float tol = TASK_TOL) {
	for (int i = 0; i < COLOR_SAMPLES; ++i)
		for (int j = 0; j < COLOR_SAMPLES; ++j)
			if (!CloseF(a(i, j), b(i, j), tol))
				return false;
	return true;
}

// Independent tiny 3x3 matrix arithmetic used by the transport oracle.
struct Mat3 {
	float a[3][3];
	Mat3() { for (int i=0;i<3;++i) for (int j=0;j<3;++j) a[i][j]=0.f; }
};
void MatMul(const Mat3 &A, const Mat3 &B, Mat3 &R) {
	for (int i = 0; i < 3; ++i)
		for (int j = 0; j < 3; ++j) {
			float s = 0.f;
			for (int k = 0; k < 3; ++k) s += A.a[i][k] * B.a[k][j];
			R.a[i][j] = s;
		}
}
void MatVec(const Mat3 &M, const float x[3], float y[3]) {
	for (int i = 0; i < 3; ++i) {
		float s = 0.f;
		for (int j = 0; j < 3; ++j) s += M.a[i][j] * x[j];
		y[i] = s;
	}
}
Mat3 DiagMat(const float d[3]) {
	Mat3 M;
	for (int i = 0; i < 3; ++i) M.a[i][i] = d[i];
	return M;
}
Mat3 FromRowMajor(const float v[9]) {
	Mat3 M;
	for (int i = 0; i < 3; ++i)
		for (int j = 0; j < 3; ++j)
			M.a[i][j] = v[i*3+j];
	return M;
}

void FillUniformSample(Sample *s) {
	// Every requested dimension has size one in the scenes below, so a
	// uniform table makes every deterministic read identical and lets the
	// hand reference ignore offset indices.
	for (u_int i = 0; i < s->n1D.size(); ++i) s->oneD[i][0] = 0.25f;
	for (u_int i = 0; i < s->n2D.size(); ++i) {
		s->twoD[i][0] = 0.5f;
		s->twoD[i][1] = 0.5f;
	}
}

// Test-only non-delta/delta light with a fixed sampled direction and spectrum;
// all sampling random numbers are ignored so the reference is hand-computable.
class STFixedLight : public Light {
public:
	STFixedLight(const Spectrum &le, const Vector &wi, float pdf, bool delta)
		: Light(Transform(), 1), Le0(le), Wi(wi), Pdf0(pdf), Delta(delta) {
	}
	Spectrum Sample_L(const Point &p, Vector *wi,
	                  VisibilityTester *vis) const override {
		*wi = Wi;
		vis->SetSegment(p, p + Wi * 20.f);
		return Le0;
	}
	Spectrum Sample_L(const Point &p, float u1, float u2, Vector *wi,
	                 float *pdf, VisibilityTester *vis) const override {
		(void)u1; (void)u2;
		*wi = Wi;
		*pdf = Pdf0;
		vis->SetSegment(p, p + Wi * 20.f);
		return Le0;
	}
	Spectrum Sample_L(const Scene *, float, float, float, float,
	                  Ray *ray, float *pdf) const override {
		ray->o = Point(0.f, 0.f, 0.f);
		ray->d = Wi;
		*pdf = Pdf0;
		return Le0;
	}
	Spectrum Le(const RayDifferential &) const override { return Le0; }
	Spectrum Power(const Scene *) const override { return Le0 * 10.f; }
	bool IsDeltaLight() const override { return Delta; }
	float Pdf(const Point &, const Vector &) const override { return Pdf0; }
private:
	Spectrum Le0;
	Vector Wi;
	float Pdf0;
	bool Delta;
};

// Test volume with a constant, explicitly non-uniform channel transmittance.
class STColoredVolume : public VolumeIntegrator {
public:
	explicit STColoredVolume(const Spectrum &t) : T(t) {}
	Spectrum Li(const Scene *, const RayDifferential &, const Sample *,
	            float *) const override {
		return Spectrum(0.f);
	}
	Spectrum Transmittance(const Scene *, const Ray &, const Sample *,
	                       float *) const override {
		return T;
	}
private:
	Spectrum T;
};

Reference<Material> MakeSpectralMix(const float C[9], const Spectrum &kd) {
	ParamSet mp;
	mp.AddFloat("transfer", C, COLOR_SAMPLES * COLOR_SAMPLES);
	mp.AddSpectrum("Kd", &kd, 1);
	map<string, Reference<Texture<float> > > ft;
	map<string, Reference<Texture<Spectrum> > > st;
	TextureParams tp(mp, mp, ft, st);
	return Reference<Material>(CreateSpectralMixMaterial(Transform(), tp));
}

Material *TryCreateSpectralMix(const float *values, int count,
                                const Spectrum &kd, bool addTransfer) {
	ParamSet mp;
	if (addTransfer)
		mp.AddFloat("transfer", values, count);
	mp.AddSpectrum("Kd", &kd, 1);
	map<string, Reference<Texture<float> > > ft;
	map<string, Reference<Texture<Spectrum> > > st;
	TextureParams tp(mp, mp, ft, st);
	return CreateSpectralMixMaterial(Transform(), tp);
}

// Build the canonical axis-aligned triangle in the XY plane at z=z0 with
// geometric/shading normal +Z (default UVs give dpdu=+X, dpdv=+Y-ish, and
// Cross(dpdu,dpdv)=+Z exactly).
Reference<Shape> MakeXYTriangle(float z0) {
	Point P[3] = { Point(-2.f, -2.f, z0), Point(2.f, -2.f, z0),
	               Point(0.f, 2.f, z0) };
	int idx[3] = { 0, 1, 2 };
	ParamSet gp;
	gp.AddPoint("P", P, 3);
	gp.AddInt("indices", idx, 3);
	return Reference<Shape>(CreateTriangleMeshShape(Transform(), false, gp));
}

struct SingleSurfaceSetup {
	Scene *scene;
	Sample *sample;
	SurfaceIntegrator *integ;
	VolumeIntegrator *vol;
	Sampler *sampler;
	Primitive *accel;
	vector<Light *> lights;
	vector<Reference<Primitive> > prims;
	Reference<Shape> shape;
	Reference<Material> mat;
};

// Render one canonical +Z triangle hit by camRay with the given material and
// light/volume (ownership of light/vol/sampler/integ transfers to Scene).
Spectrum RenderSingleSurface(bool usePath, const char *strategy, int maxDepth,
                             const Reference<Material> &material, Light *light,
                             VolumeIntegrator *vol,
                             const RayDifferential &camRay) {
	ParamSet ip;
	ip.AddInt("maxdepth", &maxDepth, 1);
	if (strategy) {
		string st = strategy;
		ip.AddString("strategy", &st, 1);
	}
	SurfaceIntegrator *integ = usePath ? CreatePathIntegrator(ip)
	                                   : CreateDirectIntegrator(ip);
	Reference<Shape> shape = MakeXYTriangle(0.f);
	vector<Reference<Primitive> > prims;
	GeometricPrimitive *gp = new GeometricPrimitive(shape, material, NULL);
	prims.push_back(Reference<Primitive>(gp));
	ParamSet ap;
	Primitive *accel = CreateKDTreeAccelerator(prims, ap);
	vector<Light *> lights;
	lights.push_back(light);
	TaskFixedSampler *sam = new TaskFixedSampler();
	Scene *scene = new Scene(NULL, integ, vol, sam, accel, lights, NULL);
	Sample sample(integ, vol, scene);
	FillUniformSample(&sample);
	Spectrum L = scene->Li(camRay, &sample);
	BSDF::FreeAll();
	delete scene;  // deletes integ, vol, sam, accel and lights
	return L;
}

} // namespace

// ---------------------------------------------------------------------------
// Algebra group
// ---------------------------------------------------------------------------

static int case_algebra_direction_order(void) {
	// Hand-computed asymmetric matrices A and B (see README channel order).
	const float A[9] = { 1.f, 2.f, 3.f,
	                     4.f, 5.f, 6.f,
	                     7.f, 8.f, 9.f };
	const float B[9] = { 2.f, 0.f, 1.f,
	                     0.f, 3.f, 0.f,
	                     1.f, 0.f, 4.f };
	const float AB[9] = { 5.f, 6.f, 13.f,
	                       14.f, 15.f, 28.f,
	                       23.f, 24.f, 43.f };
	const float BA[9] = { 9.f, 12.f, 15.f,
	                       12.f, 15.f, 18.f,
	                       29.f, 34.f, 39.f };

	SpectralTransfer TA(A), TB(B);
	SpectralTransfer TAB = TA * TB;
	SpectralTransfer TBA = TB * TA;
	TASK_CHECK(CloseOp(TAB, SpectralTransfer(AB), 1e-6f));
	TASK_CHECK(CloseOp(TBA, SpectralTransfer(BA), 1e-6f));
	TASK_CHECK(!CloseOp(TAB, TBA, 1e-6f)); // matrices do not commute

	// Direction convention: applying A to e_j returns column j of A, i.e.
	// A[i][j] is incident channel j -> outgoing channel i.
	float e0[3] = { 1.f, 0.f, 0.f };
	float e1[3] = { 0.f, 1.f, 0.f };
	float e2[3] = { 0.f, 0.f, 1.f };
	Spectrum y0 = TA.Apply(Spectrum(e0));
	Spectrum y1 = TA.Apply(Spectrum(e1));
	Spectrum y2 = TA.Apply(Spectrum(e2));
	TASK_CHECK(CloseSpec(y0, Spec(1.f, 4.f, 7.f), 1e-6f));
	TASK_CHECK(CloseSpec(y1, Spec(2.f, 5.f, 8.f), 1e-6f));
	TASK_CHECK(CloseSpec(y2, Spec(3.f, 6.f, 9.f), 1e-6f));

	// Composition semantics: (A*B).Apply(x) == A.Apply(B.Apply(x)).
	float xArr[3] = { 1.f, 2.f, 3.f };
	Spectrum x(xArr);
	Spectrum lhs = TAB.Apply(x);
	Spectrum rhs = TA.Apply(TB.Apply(x));
	TASK_CHECK(CloseSpec(lhs, rhs, 1e-6f));
	TASK_CHECK(CloseSpec(lhs, Spec(56.f, 128.f, 200.f), 1e-6f));

	// Eye-to-light throughput update rule T = T * F in traversal order:
	// start I, scatter A then B -> T must be A*B (not B*A).
	SpectralTransfer T = SpectralTransfer::Identity();
	T = T * TA;
	T = T * TB;
	TASK_CHECK(CloseOp(T, SpectralTransfer(AB), 1e-6f));

	// Value semantics / copy / assignment.
	SpectralTransfer copy = TA;
	TASK_CHECK(CloseOp(copy, TA, 0.f));
	SpectralTransfer assigned;
	assigned = TB;
	TASK_CHECK(CloseOp(assigned, TB, 0.f));
	return 0;
}

static int case_algebra_diagonal_and_algebra(void) {
	float sArr[3] = { 0.2f, 0.5f, 0.8f };
	Spectrum s(sArr);
	SpectralTransfer D = SpectralTransfer::Diagonal(s);
	TASK_CHECK(CloseF(D(0,0), 0.2f, 0.f));
	TASK_CHECK(CloseF(D(1,1), 0.5f, 0.f));
	TASK_CHECK(CloseF(D(2,2), 0.8f, 0.f));
	TASK_CHECK(CloseF(D(0,1), 0.f, 0.f));
	TASK_CHECK(CloseSpec(D.Apply(Spectrum(1.f)), s, 1e-6f));
	TASK_CHECK(CloseSpec(D.Apply(Spec(0.f,1.f,0.f)),
	                     Spec(0.f,0.5f,0.f), 1e-6f));
	TASK_CHECK(CloseOp(SpectralTransfer::Diagonal(0.3f),
	                   SpectralTransfer::Diagonal(Spectrum(0.3f)), 0.f));
	TASK_CHECK(CloseSpec(SpectralTransfer::Identity().Apply(s), s, 1e-6f));

	const float A[9] = { 1, 2, 3, 4, 5, 6, 7, 8, 9 };
	const float B[9] = { 2, 0, 1, 0, 3, 0, 1, 0, 4 };
	SpectralTransfer TA(A), TB(B);
	// Addition / subtraction / scalar scaling.
	SpectralTransfer sum = TA + TB;
	for (int i = 0; i < 3; ++i)
		for (int j = 0; j < 3; ++j)
			TASK_CHECK(CloseF(sum(i,j), A[i*3+j] + B[i*3+j], 1e-6f));
	SpectralTransfer diff = TA - TB;
	for (int i = 0; i < 3; ++i)
		for (int j = 0; j < 3; ++j)
			TASK_CHECK(CloseF(diff(i,j), A[i*3+j] - B[i*3+j], 1e-6f));
	SpectralTransfer scaled = TA * 0.5f;
	TASK_CHECK(CloseOp(scaled, SpectralTransfer(TA) * 0.5f, 0.f));
	SpectralTransfer left = 2.0f * TB;
	SpectralTransfer right = TB * 2.0f;
	TASK_CHECK(CloseOp(left, right, 0.f));
	TA += TB;
	TASK_CHECK(CloseOp(TA, sum, 1e-6f));
	TA *= 3.f;
	TASK_CHECK(CloseF(TA(0,0), (1.f + 2.f) * 3.f, 1e-6f));

	// Zero / finiteness / non-negativity predicates.
	TASK_CHECK(SpectralTransfer().IsZero());
	TASK_CHECK(SpectralTransfer::Identity().IsFinite());
	TASK_CHECK(SpectralTransfer::Identity().IsNonNegative());
	SpectralTransfer off;
	off(1, 2) = 0.7f; // pure blue->green off-diagonal
	TASK_CHECK(!off.IsZero());      // pure off-diagonal is NOT absorption
	TASK_CHECK(off.IsFinite());
	TASK_CHECK(off.IsNonNegative());
	TASK_CHECK(CloseF(off.ColumnSum(2), 0.7f, 0.f));
	TASK_CHECK(CloseF(off.ColumnSum(0), 0.f, 0.f));
	TASK_CHECK(CloseF(off.ColumnSum(1), 0.f, 0.f));
	// Diagonal spectrum extraction defines the legacy Spectrum query.
	TASK_CHECK(CloseSpec(off.DiagonalSpectrum(), Spectrum(0.f), 0.f));
	return 0;
}

static int case_algebra_offdiag_validation(void) {
	// The motivating effect: incident blue (channel 2) -> outgoing green
	// (channel 1): C[1][2] = 0.7, fully off-diagonal.
	const float Cbg[9] = { 0.f,0.f,0.f,
	                       0.f,0.f,0.7f,
	                       0.f,0.f,0.f };
	SpectralTransfer C(Cbg);
	TASK_CHECK(CloseSpec(C.Apply(Spec(0.f,0.f,1.f)),
	                     Spec(0.f,0.7f,0.f), 1e-6f));
	TASK_CHECK(CloseSpec(C.Apply(Spec(1.f,0.f,0.f)),
	                     Spectrum(0.f), 1e-6f));
	TASK_CHECK(CloseSpec(C.Apply(Spec(0.f,1.f,0.f)),
	                     Spectrum(0.f), 1e-6f));

	Spectrum kd0(0.f);
	TASK_CHECK(C.IsEnergySafe(kd0));                 // column 2 budget 0.7 <= 1
	SpectralTransfer checked;
	TASK_CHECK(SpectralTransfer::MakeChecked(Cbg, 9, kd0, &checked));
	TASK_CHECK(CloseOp(checked, C, 0.f));

	// Boundary: column sum 0.7 + Kd blue 0.3 == 1 is accepted.
	Spectrum kdBoundary = Spec(0.f, 0.f, 0.3f);
	TASK_CHECK(C.IsEnergySafe(kdBoundary));
	TASK_CHECK(SpectralTransfer::MakeChecked(Cbg, 9, kdBoundary, &checked));

	// Over budget (Kd blue 0.4 -> 1.1) is rejected and out stays untouched.
	Spectrum kdOver = Spec(0.f, 0.f, 0.4f);
	TASK_CHECK(!C.IsEnergySafe(kdOver));
	SpectralTransfer sentinel = SpectralTransfer::Identity();
	checked = sentinel;
	TASK_CHECK(!SpectralTransfer::MakeChecked(Cbg, 9, kdOver, &checked));
	TASK_CHECK(CloseOp(checked, sentinel, 0.f));

	// Wrong element counts.
	TASK_CHECK(!SpectralTransfer::MakeChecked(Cbg, 8, kd0, &checked));
	TASK_CHECK(!SpectralTransfer::MakeChecked(Cbg, 10, kd0, &checked));
	TASK_CHECK(!SpectralTransfer::MakeChecked(NULL, 9, kd0, &checked));
	TASK_CHECK(!SpectralTransfer::MakeChecked(Cbg, 9, kd0, NULL));

	// Negative and non-finite entries are rejected.
	float neg[9] = { 0,0,0, 0,0,-0.1f, 0,0,0 };
	float nanV[9] = { 0,0,0, 0,0, std::numeric_limits<float>::quiet_NaN(), 0,0,0 };
	float infV[9] = { 0,0,0, 0,0, std::numeric_limits<float>::infinity(), 0,0,0 };
	TASK_CHECK(!SpectralTransfer::MakeChecked(neg, 9, kd0, &checked));
	TASK_CHECK(!SpectralTransfer::MakeChecked(nanV, 9, kd0, &checked));
	TASK_CHECK(!SpectralTransfer::MakeChecked(infV, 9, kd0, &checked));
	// Negative Kd rejected.
	Spectrum kdNeg = Spec(0.f, 0.f, -0.01f);
	TASK_CHECK(!SpectralTransfer::MakeChecked(Cbg, 9, kdNeg, &checked));
	return 0;
}

static int case_algebra_factory_rejection(void) {
	Spectrum kd0(0.f);
	// Missing transfer parameter -> null.
	TASK_CHECK(TryCreateSpectralMix(NULL, 0, kd0, false) == NULL);
	// Wrong element count -> null.
	float eight[8] = { 1,2,3,4,5,6,7,8 };
	TASK_CHECK(TryCreateSpectralMix(eight, 8, kd0, true) == NULL);
	float ten[10] = { 1,2,3,4,5,6,7,8,9,10 };
	TASK_CHECK(TryCreateSpectralMix(ten, 10, kd0, true) == NULL);
	// Energy violation -> null (column 2 has 0.9 transfer + 0.3 Kd = 1.2).
	float bad[9] = { 0,0,0, 0,0,0.9f, 0,0,0 };
	Spectrum kdBad = Spec(0.f, 0.f, 0.3f);
	Material *rejected = TryCreateSpectralMix(bad, 9, kdBad, true);
	TASK_CHECK(rejected == NULL);
	// Negative entry -> null.
	float neg[9] = { 0,0,0, 0,0,-0.2f, 0,0,0 };
	TASK_CHECK(TryCreateSpectralMix(neg, 9, kd0, true) == NULL);
	// Valid constant C/Kd -> non-null and usable as a Material.
	float ok[9] = { 0.1f,0.2f,0.f, 0.f,0.3f,0.7f, 0.4f,0.f,0.f };
	Spectrum kdOk = Spec(0.4f, 0.4f, 0.2f);
	Reference<Material> mat(TryCreateSpectralMix(ok, 9, kdOk, true));
	TASK_CHECK(static_cast<bool>(mat));
	return 0;
}

// ---------------------------------------------------------------------------
// Mixture group: real BSDF with transfer + Lambertian + specular lobes
// ---------------------------------------------------------------------------

static BSDF *BuildMixtureBSDF(const float C[9], const Spectrum &kd,
                              bool addSpecular, const Spectrum &R) {
	Reference<Material> mat = MakeSpectralMix(C, kd);
	DifferentialGeometry dg = FlatDG();
	BSDF *bsdf = mat->GetBSDF(dg, dg);
	if (!bsdf) return NULL;
	if (addSpecular)
		bsdf->Add(BSDF_ALLOC(SpecularReflection)(R, new FresnelNoOp()));
	return bsdf;
}

static int case_mixture_select_transfer(void) {
	const float C[9] = { 0.10f, 0.20f, 0.00f,
	                     0.00f, 0.30f, 0.70f,
	                     0.40f, 0.00f, 0.00f };
	Spectrum kd = Spec(0.4f, 0.4f, 0.2f);
	Spectrum R = Spec(0.6f, 0.8f, 0.9f);
	BSDF *bsdf = BuildMixtureBSDF(C, kd, true, R);
	TASK_CHECK(bsdf != NULL);
	TASK_CHECK(bsdf->NumComponents() == 3);

	const Vector wo(0.f, 0.f, 1.f);
	Vector wi;
	float pdf = 0.f;
	BxDFType flags = BxDFType(0);
	// u3=0.05 with 3 matching components selects lobe 0 (transfer).
	SpectralTransfer F = bsdf->Sample_fOp(wo, &wi, 0.5f, 0.5f, 0.05f,
	                                     &pdf, BSDF_ALL, &flags);
	TASK_CHECK(CloseF(wi.x, 0.f, 1e-6f) && CloseF(wi.y, 0.f, 1e-6f) &&
	           CloseF(wi.z, 1.f, 1e-6f));
	TASK_CHECK(flags == BxDFType(BSDF_REFLECTION | BSDF_DIFFUSE));
	TASK_CHECK(CloseF(pdf, 2.f / (3.f * M_PI), 1e-6f));

	// Hand-computed full operator: F = C/pi + Diag(Kd/pi); the specular
	// lobe's ordinary f() is zero at a fixed direction.
	SpectralTransfer expected(C);
	expected *= INV_PI;
	SpectralTransfer kdOp = SpectralTransfer::Diagonal(kd);
	kdOp *= INV_PI;
	expected += kdOp;
	TASK_CHECK(CloseOp(F, expected, 1e-6f));
	TASK_CHECK(!F.IsZero()); // full off-diagonal response is not absorption

	// The BSDF fOp entry agrees with the sampled operator for this
	// direction-independent diffuse response.
	TASK_CHECK(CloseOp(bsdf->fOp(wo, wi), expected, 1e-6f));

	// Legacy Spectrum entry with the identical fixed samples: its defined
	// meaning for the transfer lobe is the diagonal part of the operator.
	Vector wiOld;
	float pdfOld = 0.f;
	BxDFType flagsOld = BxDFType(0);
	Spectrum fold = bsdf->Sample_f(wo, &wiOld, 0.5f, 0.5f, 0.05f,
	                               &pdfOld, BSDF_ALL, &flagsOld);
	TASK_CHECK(CloseF(pdfOld, pdf, 1e-6f));
	TASK_CHECK(flagsOld == flags);
	TASK_CHECK(CloseSpec(fold, expected.DiagonalSpectrum(), 1e-6f));
	TASK_CHECK(CloseSpec(bsdf->f(wo, wi), expected.DiagonalSpectrum(), 1e-6f));
	BSDF::FreeAll();
	return 0;
}

static int case_mixture_select_lambert(void) {
	const float C[9] = { 0.10f, 0.20f, 0.00f,
	                     0.00f, 0.30f, 0.70f,
	                     0.40f, 0.00f, 0.00f };
	Spectrum kd = Spec(0.4f, 0.4f, 0.2f);
	Spectrum R = Spec(0.6f, 0.8f, 0.9f);
	BSDF *bsdf = BuildMixtureBSDF(C, kd, true, R);
	TASK_CHECK(bsdf != NULL);
	TASK_CHECK(bsdf->NumComponents() == 3);

	const Vector wo(0.f, 0.f, 1.f);
	Vector wi;
	float pdf = 0.f;
	BxDFType flags = BxDFType(0);
	// u3=0.5 -> which = floor(1.5) = 1 (Lambertian).
	SpectralTransfer F = bsdf->Sample_fOp(wo, &wi, 0.5f, 0.5f, 0.5f,
	                                     &pdf, BSDF_ALL, &flags);
	TASK_CHECK(CloseF(wi.z, 1.f, 1e-6f));
	TASK_CHECK(flags == BxDFType(BSDF_REFLECTION | BSDF_DIFFUSE));
	TASK_CHECK(CloseF(pdf, 2.f / (3.f * M_PI), 1e-6f));
	SpectralTransfer expected(C);
	expected *= INV_PI;
	SpectralTransfer kdOp = SpectralTransfer::Diagonal(kd);
	kdOp *= INV_PI;
	expected += kdOp;
	// Non-specular events return the sum of ALL matching lobe operators
	// regardless of which component was selected.
	TASK_CHECK(CloseOp(F, expected, 1e-6f));
	BSDF::FreeAll();
	return 0;
}

static int case_mixture_select_specular(void) {
	const float C[9] = { 0.f,0.f,0.f, 0.f,0.f,0.7f, 0.f,0.f,0.f };
	Spectrum kd = Spec(0.1f, 0.1f, 0.1f);
	Spectrum R = Spec(0.6f, 0.8f, 0.9f);
	BSDF *bsdf = BuildMixtureBSDF(C, kd, true, R);
	TASK_CHECK(bsdf != NULL);
	TASK_CHECK(bsdf->NumComponents() == 3);

	const Vector wo(0.f, 0.f, 1.f);
	Vector wi;
	float pdf = 0.f;
	BxDFType flags = BxDFType(0);
	// u3=0.95 -> which = floor(2.85) = 2 (SpecularReflection).
	SpectralTransfer F = bsdf->Sample_fOp(wo, &wi, 0.123f, 0.777f, 0.95f,
	                                     &pdf, BSDF_ALL, &flags);
	// Perfect specular reflection of (0,0,1) is (0,0,1), independent of u1/u2.
	TASK_CHECK(CloseF(wi.x, 0.f, 1e-6f) && CloseF(wi.y, 0.f, 1e-6f) &&
	           CloseF(wi.z, 1.f, 1e-6f));
	TASK_CHECK(flags == BxDFType(BSDF_REFLECTION | BSDF_SPECULAR));
	// Specular pdf is 1 from the lobe then averaged over 3 components.
	TASK_CHECK(CloseF(pdf, 1.f / 3.f, 1e-6f));
	// Specular event keeps the discrete sample rule: operator is the
	// diagonal adaptation of the chosen lobe's Sample_f return (R here,
	// FresnelNoOp and |cos wi| == 1).
	TASK_CHECK(CloseOp(F, SpectralTransfer::Diagonal(R), 1e-6f));

	// The legacy Spectrum explicit entry returns exactly R with the same
	// mixture pdf.
	Vector wiOld;
	float pdfOld = 0.f;
	BxDFType flagsOld = BxDFType(0);
	Spectrum fold = bsdf->Sample_f(wo, &wiOld, 0.123f, 0.777f, 0.95f,
	                               &pdfOld, BSDF_ALL, &flagsOld);
	TASK_CHECK(CloseSpec(fold, R, 1e-6f));
	TASK_CHECK(CloseF(pdfOld, 1.f / 3.f, 1e-6f));
	TASK_CHECK(flagsOld == flags);
	BSDF::FreeAll();
	return 0;
}

static int case_mixture_auto_form(void) {
	// Single specular lobe: the random-sample operator overload must follow
	// the old F/pdf convention and is deterministic because specular
	// sampling ignores the random numbers.
	{
		Spectrum R = Spec(0.5f, 0.7f, 0.2f);
		BSDF *bsdf = BSDF_ALLOC(BSDF)(FlatDG(), Normal(0.f,0.f,1.f));
		bsdf->Add(BSDF_ALLOC(SpecularReflection)(R, new FresnelNoOp()));
		const Vector wo(0.f, 0.f, 1.f);
		Vector wi;
		BxDFType flags = BxDFType(0);
		SpectralTransfer F = bsdf->Sample_fOp(wo, &wi, BSDF_ALL, &flags);
		TASK_CHECK(CloseF(wi.z, 1.f, 1e-6f));
		TASK_CHECK(flags == BxDFType(BSDF_REFLECTION | BSDF_SPECULAR));
		TASK_CHECK(CloseOp(F, SpectralTransfer::Diagonal(R), 1e-6f));
		BSDF::FreeAll();
	}
	// Single transfer diffuse lobe with the auto random overload: the
	// returned operator must equal (C/pi) / pdf with pdf = |wi.z|/pi,
	// i.e. C / |wi.z| for the direction actually sampled.
	{
		const float Cbg[9] = { 0.f,0.f,0.f, 0.f,0.f,0.75f, 0.f,0.f,0.f };
		Reference<Material> mat = MakeSpectralMix(Cbg, Spectrum(0.f));
		DifferentialGeometry dg;
		dg.nn = Normal(0.f,0.f,1.f); dg.dpdu = Vector(1,0,0);
		dg.dpdv = Vector(0,1,0); dg.dndu = dg.dndv = Normal(0,0,0);
		BSDF *bsdf = mat->GetBSDF(dg, dg);
		const Vector wo(0.f, 0.f, 1.f);
		Vector wi;
		SpectralTransfer F = bsdf->Sample_fOp(wo, &wi);
		TASK_CHECK(F.IsFinite() && F.IsNonNegative());
		TASK_CHECK(wi.z > 0.f && wi.z <= 1.f + 1e-6f);
		float expectedScale = 1.f / fabsf(wi.z);
		SpectralTransfer expected = SpectralTransfer(Cbg) * expectedScale;
		TASK_CHECK(CloseOp(F, expected, 2e-4f));
		BSDF::FreeAll();
	}
	return 0;
}

static int case_mixture_old_matte_diagonal(void) {
	// A plain Lambertian lobe (the original Spectrum-only material component)
	// is adapted to a diagonal operator; the existing Spectrum f/Sample_f
	// forms keep their exact values.  The full Matte factory path with bump
	// evaluation is covered end-to-end by the zero-transfer transport case
	// and the task_support baseline.
	Spectrum kd = Spec(0.3f, 0.6f, 0.1f);
	DifferentialGeometry dg = FlatDG();
	BSDF *bsdf = BSDF_ALLOC(BSDF)(dg, Normal(0.f,0.f,1.f));
	bsdf->Add(BSDF_ALLOC(Lambertian)(kd));
	TASK_CHECK(bsdf->NumComponents() == 1);
	const Vector wo(0.f,0.f,1.f);
	Vector wi; float pdf = 0.f;
	SpectralTransfer F = bsdf->Sample_fOp(wo, &wi, 0.5f, 0.5f, 0.5f, &pdf);
	TASK_CHECK(CloseF(pdf, INV_PI, 1e-6f));
	Spectrum fOld = bsdf->Sample_f(wo, &wi, 0.5f, 0.5f, 0.5f, &pdf);
	SpectralTransfer expected = SpectralTransfer::Diagonal(kd * INV_PI);
	TASK_CHECK(CloseOp(F, expected, 1e-6f));
	TASK_CHECK(CloseSpec(fOld, kd * INV_PI, 1e-6f));
	TASK_CHECK(CloseOp(bsdf->fOp(wo, wi),
	                  SpectralTransfer::Diagonal(bsdf->f(wo, wi)), 0.f));
	BSDF::FreeAll();
	return 0;
}

// ---------------------------------------------------------------------------
// Transport group: real Scene::Li, both integrators, MIS branches
// ---------------------------------------------------------------------------

static int case_transport_hand_blue_green_delta(void) {
	// Single pure off-diagonal blue->green coating, one delta blue light,
	// non-uniform colored volume.  Fully hand-computable through Scene::Li.
	const float Cbg[9] = { 0.f,0.f,0.f, 0.f,0.f,0.8f, 0.f,0.f,0.f };
	Spectrum kd0(0.f);
	Spectrum D = Spec(0.25f, 0.8f, 0.4f);      // non-uniform attenuation
	Spectrum blue = Spec(0.f, 0.f, 2.f);      // incident blue light
	Vector lightWi(0.f, 0.f, 1.f);
	STFixedLight *light = new STFixedLight(blue, lightWi, 1.f, true);
	STColoredVolume *vol = new STColoredVolume(D);
	RayDifferential camRay(Point(0.f,0.f,2.f), Vector(0.f,0.f,-1.f));

	// PathIntegrator (maxdepth 0: direct term at the first hit only).
	Reference<Material> matP = MakeSpectralMix(Cbg, kd0);
	Spectrum Lp = RenderSingleSurface(true, NULL, 0, matP,
	                                 light, vol, camRay);
	// NOTE: light/vol ownership transferred to the scene above; rebuild for
	// the DirectLighting run.
	STFixedLight *light2 = new STFixedLight(blue, lightWi, 1.f, true);
	STColoredVolume *vol2 = new STColoredVolume(D);
	Reference<Material> matD = MakeSpectralMix(Cbg, kd0);
	Spectrum Ld = RenderSingleSurface(false, "one", 0, matD,
	                                 light2, vol2, camRay);

	// Expected green:
	//   shadow transmittance scales blue by D[2]=0.4 -> 0.8;
	//   C/pi maps blue(ch2) to green(ch1): 0.8/pi * 0.8;
	//   delta light pdf=1, cos=1;
	//   outer Scene::Li volume transmittance scales green by D[1]=0.8.
	float expectGreen = (0.8f * INV_PI) * (2.f * D.Channel(2)) * D.Channel(1);
	TASK_CHECK(CloseF(Lp.Channel(1), expectGreen, TASK_TOL));
	TASK_CHECK(CloseF(Ld.Channel(1), expectGreen, TASK_TOL));
	// Pure off-diagonal transfer: no red or blue output channels.
	TASK_CHECK(CloseF(Lp.Channel(0), 0.f, 1e-7f));
	TASK_CHECK(CloseF(Lp.Channel(2), 0.f, 1e-7f));
	TASK_CHECK(CloseF(Ld.Channel(0), 0.f, 1e-7f));
	TASK_CHECK(CloseF(Ld.Channel(2), 0.f, 1e-7f));
	TASK_CHECK(CloseSpec(Lp, Ld, TASK_TOL));
	return 0;
}

static int case_transport_mis_both_branches(void) {
	// Non-delta fixed area-like light exercises BOTH EstimateDirect MIS
	// branches.  The fixed samples make every term hand formula.
	const float Cbg[9] = { 0.f,0.f,0.f, 0.f,0.f,0.8f, 0.f,0.f,0.f };
	Spectrum kd0(0.f);
	Spectrum blue = Spec(0.f, 0.f, 2.f);
	Vector wi(0.f, 0.f, 1.f);
	const float pL = 0.25f;
	const float pB = INV_PI; // single diffuse lobe, direction along +normal
	const float wL = PowerHeuristic(1, pL, 1, pB);
	const float wB = PowerHeuristic(1, pB, 1, pL);
	// Light-sampling branch: F=C/pi, cos=1, MIS weight wL over light pdf.
	float gLight = (0.8f * INV_PI * 2.f) * 1.f * wL / pL;
	// BSDF-sampling branch: sampled wi is +Z (u1=u2=0.5), pdf=pB; the ray
	// misses the surface (mint epsilon) and the test light's Le is used.
	float gBsdf = (0.8f * INV_PI * 2.f) * 1.f * wB / pB;
	float expectGreen = gLight + gBsdf;

	RayDifferential camRay(Point(0.f,0.f,2.f), Vector(0.f,0.f,-1.f));
	const char *strategies[3] = { "all", "one", "weighted" };
	for (int s = 0; s < 3; ++s) {
		STFixedLight *light = new STFixedLight(blue, wi, pL, false);
		TaskEmptyVolume *vol = new TaskEmptyVolume();
		Reference<Material> mat = MakeSpectralMix(Cbg, kd0);
		Spectrum L = RenderSingleSurface(false, strategies[s], 0,
		                               mat, light, vol, camRay);
		TASK_CHECK(CloseF(L.Channel(1), expectGreen, TASK_TOL));
		TASK_CHECK(CloseF(L.Channel(0), 0.f, 1e-6f));
		TASK_CHECK(CloseF(L.Channel(2), 0.f, 1e-6f));
	}
	// PathIntegrator uses the same shared EstimateDirect MIS code.
	{
		STFixedLight *light = new STFixedLight(blue, wi, pL, false);
		TaskEmptyVolume *vol = new TaskEmptyVolume();
		Reference<Material> mat = MakeSpectralMix(Cbg, kd0);
		Spectrum L = RenderSingleSurface(true, NULL, 0, mat,
		                                light, vol, camRay);
		TASK_CHECK(CloseF(L.Channel(1), expectGreen, TASK_TOL));
	}
	return 0;
}

static int case_transport_two_transfers_chain(void) {
	// Real PathIntegrator path through TWO distinct spectralmix coatings and
	// a non-uniform colored attenuation inserted at three segment positions
	// (shadow ray, V0->V1 segment, camera segment).  The chain is a pure
	// channel permutation with known coefficients, so the final red channel
	// is checked against an independent explicit matrix product.
	//
	// Eye-side first hit V0 (z=0): CB maps green(1) -> red(0), 0.8.
	const float CB[9] = { 0.f, 0.8f, 0.f,
	                      0.f, 0.f, 0.f,
	                      0.f, 0.f, 0.f };
	// Light-side second hit V1 (z=5): CA maps blue(2) -> green(1), 0.9.
	const float CA[9] = { 0.f, 0.f, 0.f,
	                      0.f, 0.f, 0.9f,
	                      0.f, 0.f, 0.f };
	const float Dv[3] = { 0.3f, 0.7f, 0.5f }; // R,G,B attenuation
	Spectrum D = Spec(Dv[0], Dv[1], Dv[2]);
	Spectrum blue = Spec(0.f, 0.f, 3.f);

	// Fixed light direction at V1 must sit in V1's reflection hemisphere
	// (z<0 relative to +Z shading normal) and its shadow segment must miss
	// the finite V0 triangle; tilted (2,0,-1) normalized does both.
	Vector wl = Normalize(Vector(2.f, 0.f, -1.f));
	const float pL = 0.25f;
	STFixedLight *light = new STFixedLight(blue, wl, pL, false);
	STColoredVolume *vol = new STColoredVolume(D);

	// Build the two-surface scene directly.
	ParamSet ip;
	int maxDepth = 1; // iterations k=0 (V0) and k=1 (V1)
	ip.AddInt("maxdepth", &maxDepth, 1);
	SurfaceIntegrator *integ = CreatePathIntegrator(ip);

	Reference<Shape> shape0 = MakeXYTriangle(0.f);
	Reference<Shape> shape1 = MakeXYTriangle(5.f);
	Reference<Material> mat0 = MakeSpectralMix(CB, Spectrum(0.f));
	Reference<Material> mat1 = MakeSpectralMix(CA, Spectrum(0.f));
	vector<Reference<Primitive> > prims;
	prims.push_back(Reference<Primitive>(new GeometricPrimitive(shape0, mat0, NULL)));
	prims.push_back(Reference<Primitive>(new GeometricPrimitive(shape1, mat1, NULL)));
	ParamSet ap;
	Primitive *accel = CreateKDTreeAccelerator(prims, ap);
	vector<Light *> lights;
	lights.push_back(light);
	TaskFixedSampler *sam = new TaskFixedSampler();
	Scene *scene = new Scene(NULL, integ, vol, sam, accel, lights, NULL);
	Sample sample(integ, vol, scene);
	FillUniformSample(&sample);
	RayDifferential camRay(Point(0.f,0.f,3.f), Vector(0.f,0.f,-1.f));
	Spectrum L = scene->Li(camRay, &sample);
	BSDF::FreeAll();
	delete scene;

	// Independent matrix-product oracle.  Production order along the
	// eye->light composition is T = CB (V0 continuation weight, whose C/pi
	// and cos/pdf cancel for the axis sample) then T = T * D_seg; the V1
	// direct term is s * (CA/pi) applied after D_shadow; finally Scene::Li
	// applies D_camera to the whole result.
	Mat3 Dm = DiagMat(Dv);
	Mat3 CBm = FromRowMajor(CB);
	Mat3 CAm = FromRowMajor(CA);
	for (int i=0;i<3;++i) for (int j=0;j<3;++j) CAm.a[i][j] *= INV_PI;
	Mat3 CB_D, CA_Dsh, Td, M;
	MatMul(CBm, Dm, CB_D);        // T after the V1 segment transmittance
	MatMul(CAm, Dm, CA_Dsh);      // CA/pi acting on shadow-attumed light
	MatMul(CB_D, CA_Dsh, Td);     // eye-side chain times V1 operator
	MatMul(Dm, Td, M);            // outer camera transmittance D_cam
	float leVec[3] = { 0.f, 0.f, 3.f };
	float expectVec[3];
	MatVec(M, leVec, expectVec);
	float absCos = fabsf(wl.z);   // |Dot(wi, n)| with n = +Z at V1
	float pBdf = absCos * INV_PI; // BSDF cosine pdf for the arbitrary light dir
	float wL = PowerHeuristic(1, pL, 1, pBdf);
	float sBranch = absCos * wL / pL;
	float expectRed = expectVec[0] * sBranch;

	TASK_CHECK(CloseF(L.Channel(0), expectRed, TASK_TOL));
	// The permutation chain maps blue only into red; green/blue stay zero.
	TASK_CHECK(CloseF(L.Channel(1), 0.f, 1e-5f));
	TASK_CHECK(CloseF(L.Channel(2), 0.f, 1e-5f));
	// Sanity: the hand product itself has the expected sparse structure and
	// a non-trivial coefficient (energy/channel attribution check).
	TASK_CHECK(CloseF(M.a[0][2],
	                  Dv[0] * CB[0*3+1] * Dv[1] * CA[1*3+2] * INV_PI * Dv[2],
	                  1e-7f));
	TASK_CHECK(expectRed > 1e-4f);
	return 0;
}

static int case_transport_zero_transfer_legacy(void) {
	// C = 0 plus ordinary Kd must reduce to the original Lambertian path,
	// and must match a real Matte material under identical fixed samples.
	const float Cz[9] = { 0,0,0, 0,0,0, 0,0,0 };
	Spectrum kd = Spec(0.2f, 0.5f, 0.1f);
	Spectrum white = Spec(1.f, 1.f, 1.f);
	Vector wi(0.f,0.f,1.f);
	RayDifferential camRay(Point(0.f,0.f,2.f), Vector(0.f,0.f,-1.f));

	STFixedLight *lightA = new STFixedLight(white, wi, 1.f, true);
	TaskEmptyVolume *volA = new TaskEmptyVolume();
	Reference<Material> mixMat = MakeSpectralMix(Cz, kd);
	Spectrum Lmix = RenderSingleSurface(true, NULL, 0, mixMat,
	                                   lightA, volA, camRay);

	STFixedLight *lightB = new STFixedLight(white, wi, 1.f, true);
	TaskEmptyVolume *volB = new TaskEmptyVolume();
	ParamSet mp;
	mp.AddSpectrum("Kd", &kd, 1);
	map<string, Reference<Texture<float> > > ft;
	map<string, Reference<Texture<Spectrum> > > st;
	TextureParams tp(mp, mp, ft, st);
	Reference<Material> matteMat(CreateMatteMaterial(Transform(), tp));
	Spectrum Lmatte = RenderSingleSurface(true, NULL, 0, matteMat,
	                                     lightB, volB, camRay);

	Spectrum expected = kd * INV_PI; // delta white light, cos=pdf=1
	TASK_CHECK(CloseSpec(Lmix, expected, TASK_TOL));
	TASK_CHECK(CloseSpec(Lmatte, expected, TASK_TOL));
	TASK_CHECK(CloseSpec(Lmix, Lmatte, TASK_TOL));
	return 0;
}

static int case_transport_environment_miss(void) {
	// A camera ray that misses all geometry at path length 0 adds the
	// environment (light Le) contribution through the real Scene::Li.
	const float Cbg[9] = { 0.f,0.f,0.f, 0.f,0.f,0.8f, 0.f,0.f,0.f };
	Spectrum env = Spec(0.2f, 0.4f, 0.6f);
	Vector anyWi(0.f, 0.f, 1.f);
	STFixedLight *light = new STFixedLight(env, anyWi, 1.f, true);
	TaskEmptyVolume *vol = new TaskEmptyVolume();
	Reference<Material> mat = MakeSpectralMix(Cbg, Spectrum(0.f));
	// Ray from z=3 travelling +Z never meets the z=0 triangle.
	RayDifferential missRay(Point(0.f,0.f,3.f), Vector(0.f,0.f,1.f));
	Spectrum L = RenderSingleSurface(false, "all", 0, mat,
	                                light, vol, missRay);
	TASK_CHECK(CloseSpec(L, env, TASK_TOL));
	return 0;
}

// ---------------------------------------------------------------------------
// Registration consumed by task_support/driver.c
// ---------------------------------------------------------------------------

const struct task_case task_cases[] = {
	{ "algebra",   "hand_matrix_direction_order", case_algebra_direction_order },
	{ "algebra",   "diagonal_adapt_and_algebra",  case_algebra_diagonal_and_algebra },
	{ "algebra",   "offdiag_validation",         case_algebra_offdiag_validation },
	{ "algebra",   "factory_rejection",          case_algebra_factory_rejection },
	{ "mixture",   "select_transfer_lobe",       case_mixture_select_transfer },
	{ "mixture",   "select_lambert_lobe",        case_mixture_select_lambert },
	{ "mixture",   "select_specular_lobe",       case_mixture_select_specular },
	{ "mixture",   "auto_f_over_pdf",            case_mixture_auto_form },
	{ "mixture",   "old_matte_diagonal",         case_mixture_old_matte_diagonal },
	{ "transport", "hand_blue_green_delta",      case_transport_hand_blue_green_delta },
	{ "transport", "mis_both_branches_strategies", case_transport_mis_both_branches },
	{ "transport", "two_transfers_matrix_chain", case_transport_two_transfers_chain },
	{ "transport", "zero_transfer_legacy_path",  case_transport_zero_transfer_legacy },
	{ "transport", "environment_miss",           case_transport_environment_miss },
};
const size_t task_case_count = sizeof(task_cases) / sizeof(task_cases[0]);
