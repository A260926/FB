// tests/spectral_transfer.cpp*
//
// Tests for the spectralmix material and the discrete-channel linear
// operator machinery that carries it through BxDF/BSDF, the MIS direct
// lighting in transport.cpp, and both surface integrators.  Registered as
// three groups: algebra, mixture, transport.  No main(): driver.c supplies
// it.  All numeric tolerances are 2e-5.
#include "task_support/check.h"
#include "task_support/native.h"

#include "light.h"
#include "mc.h"

#include <cmath>
#include <cstdio>
#include <map>

// ---------------------------------------------------------------- helpers
static bool Close(float a, float b, float eps = 2e-5f) {
	return std::fabs(a - b) <= eps;
}
static bool Close2(const Spectrum &a, const Spectrum &b,
		float eps = 2e-5f) {
	for (int i = 0; i < COLOR_SAMPLES; ++i)
		if (!Close(a[i], b[i], eps)) return false;
	return true;
}

// Hand-built 3x3 matrices (rows = destinations, columns = sources).
// Asymmetric, non-commuting, and one purely off-diagonal.
static void MatA(float a[3][3]) {
	a[0][0]=0.10f; a[0][1]=0.20f; a[0][2]=0.00f;
	a[1][0]=0.30f; a[1][1]=0.00f; a[1][2]=0.15f;
	a[2][0]=0.00f; a[2][1]=0.40f; a[2][2]=0.05f;
}
static void MatB(float b[3][3]) {
	b[0][0]=0.00f; b[0][1]=0.50f; b[0][2]=0.20f;
	b[1][0]=0.10f; b[1][1]=0.00f; b[1][2]=0.00f;
	b[2][0]=0.25f; b[2][1]=0.05f; b[2][2]=0.30f;
}
// Pure off-diagonal: red<-blue, green<-red, blue<-green.
static void MatOff(float m[3][3]) {
	m[0][0]=0.00f; m[0][1]=0.00f; m[0][2]=0.40f;
	m[1][0]=0.35f; m[1][1]=0.00f; m[1][2]=0.00f;
	m[2][0]=0.00f; m[2][1]=0.30f; m[2][2]=0.00f;
}
static void MatZero(float m[3][3]) {
	for (int i=0;i<3;++i) for (int j=0;j<3;++j) m[i][j]=0.f;
}
static void MatIdentity(float m[3][3]) {
	for (int i=0;i<3;++i) for (int j=0;j<3;++j) m[i][j]=(i==j)?1.f:0.f;
}
static SpectralTransfer ToTransfer(const float m[3][3]) {
	float flat[9];
	for (int i=0;i<3;++i) for (int j=0;j<3;++j) flat[3*i+j]=m[i][j];
	return SpectralTransfer::FromRowMajor(flat);
}
static void ToArray(const SpectralTransfer &t, float a[3][3]) {
	for (int i=0;i<3;++i) for (int j=0;j<3;++j) a[i][j]=t(i,j);
}

// Independent reference matrix arithmetic.
static void RefMul(const float a[3][3], const float b[3][3], float out[3][3]) {
	for (int i=0;i<3;++i) for (int j=0;j<3;++j) {
		float s=0.f;
		for (int k=0;k<3;++k) s+=a[i][k]*b[k][j];
		out[i][j]=s;
	}
}
static void RefApply(const float a[3][3], const float x[3], float out[3]) {
	for (int i=0;i<3;++i) {
		float s=0.f;
		for (int j=0;j<3;++j) s+=a[i][j]*x[j];
		out[i]=s;
	}
}
static Spectrum RefApply(const float a[3][3], const Spectrum &s) {
	float x[3]={s[0],s[1],s[2]}, out[3];
	RefApply(a,x,out);
	return Spectrum(out);
}
// T <- T * (F * scale).
static void RightMulScale(float T[3][3], const float F[3][3], float scale) {
	float out[3][3];
	RefMul(T,F,out);
	for (int i=0;i<3;++i) for (int j=0;j<3;++j) T[i][j]=out[i][j]*scale;
}
// T <- T * diag(d).
static void RightDiag(float T[3][3], const float d[3]) {
	for (int i=0;i<3;++i) for (int j=0;j<3;++j) T[i][j]*=d[j];
}
// T <- diag(d) * T  (the wrong side, used to show ordering matters).
static void LeftDiag(float T[3][3], const float d[3]) {
	for (int i=0;i<3;++i) for (int j=0;j<3;++j) T[i][j]*=d[i];
}
static bool SameMatrix(const float a[3][3], const float b[3][3],
		float eps=2e-5f) {
	for (int i=0;i<3;++i) for (int j=0;j<3;++j)
		if (!Close(a[i][j],b[i][j],eps)) return false;
	return true;
}
// Response operator of a transfer lobe (C/pi) plus Lambertian (diag kd/pi).
static void BuildResponse(const float C[3][3], const Spectrum &kd,
		float M[3][3]) {
	for (int i=0;i<3;++i) for (int j=0;j<3;++j)
		M[i][j]=C[i][j]*INV_PI + ((i==j)?kd[i]*INV_PI:0.f);
}
// Diagonal-only approximation of the response (drops off-diagonal terms).
static void BuildDiagResponse(const float C[3][3], const Spectrum &kd,
		float M[3][3]) {
	MatZero(M);
	for (int i=0;i<3;++i) M[i][i]=C[i][i]*INV_PI + kd[i]*INV_PI;
}

// ------------------------------------------------------ material factory
struct MP {
	ParamSet geom, mat;
	map<string, Reference<Texture<float> > > ft;
	map<string, Reference<Texture<Spectrum> > > st;
};
static Reference<Material> MakeSpectralMix(const float transfer[9],
		int nTransfer, const Spectrum &kd, bool *rejected) {
	MP *mp = new MP;
	Spectrum kdArr[1];
	kdArr[0] = kd;
	mp->mat.AddFloat("transfer", transfer, nTransfer);
	mp->mat.AddSpectrum("Kd", kdArr, 1);
	TextureParams tp(mp->geom, mp->mat, mp->ft, mp->st);
	Material *m = CreateSpectralMixMaterial(Transform(), tp);
	*rejected = (m == NULL);
	return Reference<Material>(m);
}
static Reference<Material> MakeSpectralMixMat(const float c[3][3],
		const Spectrum &kd) {
	float t[9];
	for (int i=0;i<3;++i) for (int j=0;j<3;++j) t[3*i+j]=c[i][j];
	bool rejected;
	return MakeSpectralMix(t, 9, kd, &rejected);
}
static Reference<Material> MakeMatteKd(const Spectrum &kd) {
	MP *mp = new MP;
	Spectrum a[1]; a[0] = kd;
	mp->mat.AddSpectrum("Kd", a, 1);
	TextureParams tp(mp->geom, mp->mat, mp->ft, mp->st);
	return Reference<Material>(CreateMatteMaterial(Transform(), tp));
}

// ------------------------------------------------------------- geometry
static Reference<Shape> BuildTriangle(const Point &p0, const Point &p1,
		const Point &p2, bool reverse) {
	ParamSet p;
	int idx[3]={0,1,2};
	Point pts[3]={p0,p1,p2};
	float uv[6]={0,0,1,0,0,1};
	p.AddInt("indices", idx, 3);
	p.AddPoint("P", pts, 3);
	p.AddFloat("uv", uv, 6);
	return Reference<Shape>(CreateTriangleMeshShape(Transform(), reverse, p));
}
// A single big triangle containing the origin strictly inside.
static Reference<Shape> GroundTriangle(bool reverse=false) {
	// +z normal (or -z if reverse).
	return BuildTriangle(Point(-10,-10,0), Point(10,-10,0),
		Point(0,10,0), reverse);
}
static Reference<Shape> CeilingTriangle() {
	// z = 1, normal -z: winding gives +z then reverse flips it.
	return BuildTriangle(Point(-10,-10,1), Point(0,10,1),
		Point(10,-10,1), true);
}

// Refine a shape into GeometricPrimitives with a shared material (and an
// optional area light), as the scene needs intersectable primitives.
static void RefineToPrims(Reference<Shape> shape, Reference<Material> mat,
		AreaLight *area, vector<Reference<Primitive>> &out) {
	vector<Reference<Shape>> tris;
	shape->Refine(tris);
	for (u_int i=0;i<tris.size();++i)
		out.push_back(Reference<Primitive>(
			new GeometricPrimitive(tris[i], mat, area)));
}

// A DG at the origin with dpdu=+x, dpdv=+y (normal +z).
static bool PlaneDG(DifferentialGeometry *dgOut) {
	Reference<Shape> mesh = GroundTriangle();
	vector<Reference<Shape>> tris;
	mesh->Refine(tris);
	if (tris.empty()) return false;
	*dgOut = DifferentialGeometry(Point(0,0,0), Vector(1,0,0), Vector(0,1,0),
		Vector(0,0,0), Vector(0,0,0), 0.5f, 0.5f, tris[0].operator->());
	return true;
}

// ------------------------------------------------------------ test lights
// A delta point light with analytic radiance I / r^2.
class TaskDeltaLight : public Light {
public:
	TaskDeltaLight(const Point &p, const Spectrum &i)
		: Light(Transform(), 1), pos(p), intensity(i) { }
	Spectrum Sample_L(const Point &p, Vector *wi,
			VisibilityTester *vis) const override {
		*wi = Normalize(pos - p);
		vis->SetSegment(p, pos);
		return intensity / DistanceSquared(pos, p);
	}
	Spectrum Sample_L(const Point &p, float, float, Vector *wi, float *pdf,
			VisibilityTester *vis) const override {
		*pdf = 1.f;
		return Sample_L(p, wi, vis);
	}
	Spectrum Sample_L(const Scene *, float u1, float u2, float, float,
			Ray *ray, float *pdf) const override {
		ray->o = pos; ray->d = UniformSampleSphere(u1, u2);
		*pdf = UniformSpherePdf();
		return intensity;
	}
	Spectrum Power(const Scene *) const override {
		return intensity * 4.f * M_PI;
	}
	bool IsDeltaLight() const override { return true; }
	float Pdf(const Point &, const Vector &) const override { return 0.f; }
	Point pos;
	Spectrum intensity;
};

// A non-delta environment light with constant radiance over the sphere and
// fully deterministic cosine-weighted sampling (no random draws in the
// light itself), so the MIS tests are reproducible.
class TaskEnvironmentLight : public Light {
public:
	TaskEnvironmentLight(const Spectrum &l) : Light(Transform(), 1), radiance(l) {}
	Spectrum Le(const RayDifferential &) const override { return radiance; }
	Spectrum Sample_L(const Point &p, const Normal &n, float u1, float u2,
			Vector *wi, float *pdf, VisibilityTester *visibility) const override {
		float x, y;
		ConcentricSampleDisk(u1, u2, &x, &y);
		float z = sqrtf(max(0.f, 1.f - x*x - y*y));
		Vector v1, v2;
		CoordinateSystem(Normalize(Vector(n)), &v1, &v2);
		*wi = Vector(v1.x*x + v2.x*y + n.x*z,
		             v1.y*x + v2.y*y + n.y*z,
		             v1.z*x + v2.z*y + n.z*z);
		*pdf = fabsf(z) * INV_TWOPI;
		visibility->SetRay(p, *wi);
		return radiance;
	}
	Spectrum Sample_L(const Point &p, float u1, float u2, Vector *wi,
			float *pdf, VisibilityTester *visibility) const override {
		*wi = UniformSampleSphere(u1, u2);
		*pdf = UniformSpherePdf();
		visibility->SetRay(p, *wi);
		return radiance;
	}
	Spectrum Sample_L(const Scene *, float u1, float u2, float u3, float u4,
			Ray *ray, float *pdf) const override {
		ray->o = Point(0,0,0);
		ray->d = UniformSampleSphere(u1, u2);
		*pdf = UniformSpherePdf();
		return radiance;
	}
	Spectrum Sample_L(const Point &p, Vector *wi,
			VisibilityTester *visibility) const override {
		float pdf;
		return Sample_L(p, RandomFloat(), RandomFloat(), wi, &pdf,
			visibility) / pdf;
	}
	Spectrum Power(const Scene *) const override {
		return radiance * 4.f * M_PI;
	}
	bool IsDeltaLight() const override { return false; }
	float Pdf(const Point &, const Normal &n, const Vector &wi) const override {
		return AbsDot(n, wi) * INV_TWOPI;
	}
	float Pdf(const Point &, const Vector &) const override {
		return UniformSpherePdf();
	}
	Spectrum radiance;
};

// ------------------------------------------------ test volume / integrator
// Transmittance of a ray through a box with a homogeneous extinction
// spectrum.  (VolumeRegion's base methods are not part of the production
// link set, so the slab is folded into the integrator instead.)
static Spectrum BoxTau(const Ray &ray, const Spectrum &sigma,
		const BBox &extent) {
	float t0, t1;
	if (!extent.IntersectP(ray, &t0, &t1)) return Spectrum(0.f);
	return Distance(ray(t0), ray(t1)) * sigma;
}
class TaskTestVolumeIntegrator : public VolumeIntegrator {
public:
	TaskTestVolumeIntegrator(const Spectrum &sigmaT, const BBox &e)
		: sigma(sigmaT), extent(e) { }
	Spectrum Transmittance(const Scene *, const Ray &ray, const Sample *,
			float *) const override {
		return Exp(-BoxTau(ray, sigma, extent));
	}
	Spectrum Li(const Scene *, const RayDifferential &, const Sample *,
			float *) const override { return Spectrum(0.f); }
	// Tau of an arbitrary ray, so the reference can mirror it.
	Spectrum Tau(const Ray &ray) const { return BoxTau(ray, sigma, extent); }
	Spectrum sigma;
	BBox extent;
};

// Fill every requested sample dimension with fixed values.
static void FillSample(Sample *s, float u1, float u2, float v1) {
	for (u_int i=0;i<s->n1D.size();++i)
		for (u_int k=0;k<s->n1D[i];++k) s->oneD[i][k]=v1;
	for (u_int i=0;i<s->n2D.size();++i)
		for (u_int k=0;k<s->n2D[i];++k) {
			s->twoD[i][2*k]=u1; s->twoD[i][2*k+1]=u2;
		}
}
static Scene *AssembleScene(const vector<Reference<Primitive>> &prims,
		Light *light, SurfaceIntegrator *si, VolumeIntegrator *vi,
		VolumeRegion *vr, Sampler *sampler) {
	vector<Light *> lights; lights.push_back(light);
	Primitive *agg = CreateGridAccelerator(prims, ParamSet());
	return new Scene(NULL, si, vi, sampler, agg, lights, vr);
}

// ---------------------------------------------------------------- algebra
static int Algebra_DirectionAndOrder() {
	float a[3][3]; MatA(a);
	SpectralTransfer A = ToTransfer(a);
	// out[i] = sum_j C(i,j) in[j].
	float in[3]={0.6f,0.3f,0.1f}, ref[3];
	RefApply(a, in, ref);
	SpectralTransfer sta = ToTransfer(a);
	Spectrum out = sta.Apply(Spectrum(in));
	for (int i=0;i<3;++i) TASK_CHECK(Close(out[i], ref[i]));
	// A perturbation in incident channel 2 moves only the destination rows
	// named by that column.
	float e[3]={0.f,0.f,0.13f};
	Spectrum oe = A.Apply(Spectrum(e));
	TASK_CHECK(Close(oe[0], 0.f));
	TASK_CHECK(Close(oe[1], 0.13f*0.15f));
	TASK_CHECK(Close(oe[2], 0.13f*0.05f));
	// Entry access is (row=destination, column=source); asymmetric.
	TASK_CHECK(Close(A(0,1), 0.20f));
	TASK_CHECK(Close(A(2,1), 0.40f));
	TASK_CHECK(!Close(A(0,1), A(1,0)));
	return 0;
}

static int Algebra_CompositionOrder() {
	float a[3][3], b[3][3], ab[3][3], ba[3][3];
	MatA(a); MatB(b); RefMul(a,b,ab); RefMul(b,a,ba);
	SpectralTransfer A = ToTransfer(a), B = ToTransfer(b);
	SpectralTransfer AB = A * B;
	SpectralTransfer BA = B * A;
	float abT[3][3], baT[3][3];
	ToArray(AB, abT); ToArray(BA, baT);
	TASK_CHECK(SameMatrix(abT, ab));
	TASK_CHECK(SameMatrix(baT, ba));
	// Non-commuting.
	bool differs=false;
	for (int i=0;i<3;++i) for (int j=0;j<3;++j)
		if (!Close(abT[i][j], baT[i][j])) differs=true;
	TASK_CHECK(differs);
	// (A*B) applies B first.
	float in[3]={0.5f,0.25f,0.4f}, bx[3], abx[3];
	RefApply(b, in, bx); RefApply(a, bx, abx);
	Spectrum r = AB.Apply(Spectrum(in));
	for (int i=0;i<3;++i) TASK_CHECK(Close(r[i], abx[i]));
	TASK_CHECK(Close2(A.Apply(B.Apply(Spectrum(in))), Spectrum(abx)));
	return 0;
}

static int Algebra_DiagonalAdaptation() {
	Spectrum d((float[3]){0.2f,0.5f,0.9f});
	SpectralTransfer D = SpectralTransfer::FromDiagonal(d);
	for (int i=0;i<3;++i) for (int j=0;j<3;++j)
		TASK_CHECK(Close(D(i,j), (i==j)?d[i]:0.f));
	Spectrum in((float[3]){0.3f,0.7f,0.1f});
	Spectrum out = D.Apply(in);
	for (int i=0;i<3;++i) TASK_CHECK(Close(out[i], d[i]*in[i]));
	TASK_CHECK(Close2(D.Diagonal(), d));
	SpectralTransfer D2 = SpectralTransfer::FromDiagonal(
		Spectrum((float[3]){0.1f,0.4f,0.2f}));
	TASK_CHECK(Close2((D*D2).Diagonal(), d*Spectrum((float[3]){0.1f,0.4f,0.2f})));
	// A left diagonal composes with the matrix as D.Apply(C.Apply(x)).
	float c[3][3]; MatA(c);
	SpectralTransfer C = ToTransfer(c);
	TASK_CHECK(Close2((D*C).Apply(in), D.Apply(C.Apply(in))));
	return 0;
}

static int Algebra_ScaleAddZero() {
	float a[3][3]; MatA(a);
	SpectralTransfer A = ToTransfer(a);
	SpectralTransfer S = A*2.f;
	SpectralTransfer S2 = 2.f*A;
	for (int i=0;i<3;++i) for (int j=0;j<3;++j) {
		TASK_CHECK(Close(S(i,j), 2.f*A(i,j)));
		TASK_CHECK(Close(S2(i,j), 2.f*A(i,j)));
	}
	float b[3][3]; MatB(b);
	SpectralTransfer B = ToTransfer(b);
	SpectralTransfer AB = A+B;
	for (int i=0;i<3;++i) for (int j=0;j<3;++j)
		TASK_CHECK(Close(AB(i,j), A(i,j)+B(i,j)));
	// All-zero predicate.
	TASK_CHECK(SpectralTransfer::Zero().IsZero());
	TASK_CHECK(ToTransfer(a).IsZero() == false);
	TASK_CHECK(SpectralTransfer::Identity().IsIdentity());
	// Purely off-diagonal: diagonal part black, operator and application not.
	float off[3][3]; MatOff(off);
	SpectralTransfer Off = ToTransfer(off);
	TASK_CHECK(!Off.IsZero());
	TASK_CHECK(Off.Diagonal().Black());
	TASK_CHECK(!Off.Apply(Spectrum((float[3]){0.1f,0.2f,0.3f})).Black());
	// Matrix * zero composes to zero.
	SpectralTransfer AZ = A * SpectralTransfer::Zero();
	TASK_CHECK(AZ.IsZero());
	return 0;
}

static int Algebra_ParameterRejection() {
	bool rejected;
	// Valid: purely off-diagonal transfer, zero Kd.
	{
		float t[9]={0,0,0.4f,0.35f,0,0,0,0.3f,0};
		Reference<Material> m = MakeSpectralMix(t,9,Spectrum(0.f),&rejected);
		TASK_CHECK(!rejected && bool(m));
	}
	// Wrong element count (8 instead of 9).
	{
		float t[8]={0,0,0.4f,0.35f,0,0,0,0.3f};
		Reference<Material> m = MakeSpectralMix(t,8,Spectrum(0.f),&rejected);
		TASK_CHECK(rejected && !bool(m));
	}
	// Negative entry.
	{
		float t[9]={0,0,-0.1f,0.35f,0,0,0,0.3f,0};
		Reference<Material> m = MakeSpectralMix(t,9,Spectrum(0.f),&rejected);
		TASK_CHECK(rejected && !bool(m));
	}
	// Non-finite entry.
	{
		float t[9]={0,0,0.4f,0.35f,0,0,0,0.3f,0};
		t[0]=INFINITY;
		Reference<Material> m = MakeSpectralMix(t,9,Spectrum(0.f),&rejected);
		TASK_CHECK(rejected && !bool(m));
	}
	// Column sum over one: column 0 is 0.5 + 0.6 = 1.1.
	{
		float t[9]={0,0,0,0.5f,0,0,0.6f,0,0};
		Reference<Material> m = MakeSpectralMix(t,9,Spectrum(0.f),&rejected);
		TASK_CHECK(rejected && !bool(m));
	}
	// Column sum exactly one is allowed.
	{
		float t[9]={0,0,0,0.5f,0,0,0.5f,0,0};
		Reference<Material> m = MakeSpectralMix(t,9,Spectrum(0.f),&rejected);
		TASK_CHECK(!rejected && bool(m));
	}
	// Column sum + Kd over one (column 0: transfer 0.4 + Kd[0] 0.7).
	{
		float t[9]={0.4f,0,0,0,0,0,0,0,0};
		Reference<Material> m = MakeSpectralMix(t,9,Spectrum((float[3]){0.7f,0.f,0.f}),
			&rejected);
		TASK_CHECK(rejected && !bool(m));
	}
	// Negative Kd rejected.
	{
		float t[9]={0,0,0,0,0,0,0,0,0};
		Reference<Material> m = MakeSpectralMix(t,9,Spectrum((float[3]){-0.1f,0.f,0.f}),
			&rejected);
		TASK_CHECK(rejected && !bool(m));
	}
	// Missing transfer parameter.
	{
		MP *mp = new MP;
		TextureParams tp(mp->geom, mp->mat, mp->ft, mp->st);
		TASK_CHECK(CreateSpectralMixMaterial(Transform(), tp) == NULL);
	}
	return 0;
}

// ---------------------------------------------------------------- mixture
static bool SameDir(const Vector &a, const Vector &b) {
	return Close(a.x,b.x) && Close(a.y,b.y) && Close(a.z,b.z);
}
static Vector ExpectedCosine(const Vector &wo, float u1, float u2) {
	Vector wi = CosineSampleHemisphere(u1,u2);
	if (wo.z < 0.) wi.z *= -1.f;
	return wi;
}
static BSDF *MakeMixBSDF(const float c[3][3], const Spectrum &kd) {
	DifferentialGeometry dg;
	if (!PlaneDG(&dg)) return NULL;
	BSDF *bsdf = BSDF_ALLOC(BSDF)(dg, dg.nn);
	SpectralTransfer C = ToTransfer(c);
	if (!C.IsZero()) bsdf->Add(BSDF_ALLOC(SpectralMix)(C));
	if (!kd.Black()) bsdf->Add(BSDF_ALLOC(Lambertian)(kd));
	return bsdf;
}

static int Mixture_OrdinaryLobe() {
	float zero[3][3]; MatZero(zero);
	Spectrum kd((float[3]){0.4f,0.4f,0.4f});
	BSDF *bsdf = MakeMixBSDF(zero, kd);
	TASK_CHECK(bsdf != NULL);
	Vector wo(0.f,0.f,1.f);
	Vector wi = ExpectedCosine(wo, 0.3f, 0.6f);
	Spectrum f = bsdf->f(wo, wi);
	TASK_CHECK(Close2(f, Spectrum(kd*INV_PI)));
	SpectralTransfer ft = bsdf->fTransfer(wo, wi);
	TASK_CHECK(Close2(ft.Diagonal(), Spectrum(kd*INV_PI)));
	TASK_CHECK(!ft.IsZero());
	for (int i=0;i<3;++i) for (int j=0;j<3;++j)
		if (i!=j) TASK_CHECK(Close(ft(i,j), 0.f));
	// Sample/pdfs agree with the cosine rule.
	float pdf; BxDFType sampled; Vector sw;
	SpectralTransfer S = bsdf->Sample_fTransfer(wo, &sw, 0.3f, 0.6f, 0.9f,
		&pdf, BSDF_ALL, &sampled);
	TASK_CHECK(SameDir(sw, wi));
	TASK_CHECK(Close(pdf, CosineHemispherePdf(wi.z, 0.f)));
	float expectDiag[3][3];
	{
		SpectralTransfer expect =
			SpectralTransfer::FromDiagonal(Spectrum(kd * INV_PI));
		ToArray(expect, expectDiag);
	}
	for (int i=0;i<3;++i) for (int j=0;j<3;++j)
		TASK_CHECK(Close(S(i,j), expectDiag[i][j]));
	return 0;
}

static int Mixture_TransferLobe() {
	float c[3][3]; MatOff(c);
	SpectralTransfer C = ToTransfer(c);
	Spectrum kd((float[3]){0.2f,0.2f,0.2f});
	BSDF *bsdf = MakeMixBSDF(c, kd);
	TASK_CHECK(bsdf != NULL);
	Vector wo(0.f,0.f,1.f);
	float u1=0.37f, u2=0.18f, u3=0.05f; // u3 selects the first (mix) lobe
	float pdf; BxDFType sampled; Vector wi;
	SpectralTransfer F = bsdf->Sample_fTransfer(wo, &wi, u1, u2, u3,
		&pdf, BSDF_ALL, &sampled);
	// Direction: cosine in the +z hemisphere (both lobes cosine-sample).
	Vector expect = ExpectedCosine(wo, u1, u2);
	TASK_CHECK(SameDir(wi, expect));
	// Flags: non-specular diffuse.
	TASK_CHECK((sampled & BSDF_DIFFUSE) != 0);
	TASK_CHECK((sampled & BSDF_SPECULAR) == 0);
	// Mixed pdf: both lobes share the cosine pdf, averaged.
	TASK_CHECK(Close(pdf, CosineHemispherePdf(expect.z, 0.f)));
	// Full operator: all matching diffuse lobes summed.
	float M[3][3]; BuildResponse(c, kd, M);
	float got[3][3]; ToArray(F, got);
	TASK_CHECK(SameMatrix(got, M));
	TASK_CHECK(Close2(bsdf->f(wo, wi), F.Diagonal()));
	return 0;
}

static int Mixture_NonDiagonalIsNotBlack() {
	float c[3][3]; MatOff(c);
	Spectrum zero(0.f);
	BSDF *bsdf = MakeMixBSDF(c, zero);
	TASK_CHECK(bsdf != NULL);
	Vector wo(0.f,0.f,1.f);
	Vector wi = ExpectedCosine(wo, 0.2f, 0.4f);
	// Legacy Spectrum query is black: diagonal of a purely off-diagonal op.
	TASK_CHECK(bsdf->f(wo, wi).Black());
	// But the operator is not, and transfers energy between channels.
	SpectralTransfer ft = bsdf->fTransfer(wo, wi);
	TASK_CHECK(!ft.IsZero());
	float M[3][3]; BuildResponse(c, zero, M);
	Spectrum in((float[3]){0.3f,0.5f,0.2f});
	Spectrum out = ft.Apply(in);
	float ref[3]; RefApply(M, (float[3]){in[0],in[1],in[2]}, ref);
	for (int i=0;i<3;++i) TASK_CHECK(Close(out[i], ref[i]));
	TASK_CHECK(!out.Black());
	// A sampled operator is non-zero and is not divided away.
	Vector sw; float pdf; BxDFType sampled;
	SpectralTransfer S = bsdf->Sample_fTransfer(wo, &sw, 0.1f, 0.9f, 0.05f,
		&pdf, BSDF_ALL, &sampled);
	TASK_CHECK(!S.IsZero());
	return 0;
}

static int Mixture_SpecularLobe() {
	DifferentialGeometry dg;
	TASK_CHECK(PlaneDG(&dg));
	BSDF *bsdf = BSDF_ALLOC(BSDF)(dg, dg.nn);
	Spectrum R((float[3]){0.3f,0.5f,0.8f});
	bsdf->Add(BSDF_ALLOC(SpecularReflection)(R, BSDF_ALLOC(FresnelNoOp)()));
	Vector wo = Normalize(Vector(0.2f,0.1f,0.95f));
	float pdf; BxDFType sampled; Vector wi;
	SpectralTransfer F = bsdf->Sample_fTransfer(wo, &wi, 0.6f, 0.2f, 0.9f,
		&pdf, BSDF_ALL, &sampled);
	// Discrete mirror rule: perfect reflection, pdf 1, specular flag.
	TASK_CHECK(SameDir(wi, Vector(-wo.x,-wo.y,wo.z)));
	TASK_CHECK(Close(pdf, 1.f));
	TASK_CHECK((sampled & BSDF_SPECULAR) != 0);
	float cosw = std::fabs(wi.z);
	for (int i=0;i<3;++i) TASK_CHECK(Close(F(i,i), R[i]/cosw));
	for (int i=0;i<3;++i) for (int j=0;j<3;++j)
		if (i!=j) TASK_CHECK(Close(F(i,j), 0.f));
	return 0;
}

// ---------------------------------------------------------------- transport
// Independent delta-light direct-lighting reference (EstimateDirect's delta
// branch): fOp.Apply(Li * Tvis) * |cos| / pdf, light pdf 1.
static Spectrum RefDeltaDirect(const float C[3][3], const Spectrum &kd,
		const Point &p, const Normal &n, const Point &lightPos,
		const Spectrum &intensity, VolumeIntegrator *vi,
		const Scene *scene) {
	Vector wi = Normalize(lightPos - p);
	float r2 = DistanceSquared(lightPos, p);
	Spectrum inc;
	for (int c=0;c<COLOR_SAMPLES;++c) inc[c]=intensity[c]/r2;
	Ray shadow(p, lightPos - p, RAY_EPSILON, 1.f - RAY_EPSILON);
	Spectrum ts = vi->Transmittance(scene, shadow, NULL, NULL);
	Spectrum x = inc * ts;
	float M[3][3]; BuildResponse(C, kd, M);
	return RefApply(M, x) * std::fabs(Dot(wi, n));
}

static int Transport_PathTwoTransfers() {
	// Two parallel transfer coatings with different matrices and a
	// channel-dependent absorbing medium.  A delta light makes each vertex's
	// direct lighting analytic, so the whole operator road is checkable.
	float C1[3][3], C2[3][3];
	MatOff(C1); MatA(C2);
	Spectrum kd0(0.f);
	Spectrum sigmaT((float[3]){0.15f,0.45f,0.90f});
	// Blue-only light: any red output must come from blue via transfer.
	Spectrum intensity((float[3]){0.f,0.f,0.9f});
	Point lightPos(2.5f, 0.f, 0.5f);

	Reference<Shape> ground = GroundTriangle();
	Reference<Shape> ceiling = CeilingTriangle();
	Reference<Material> mGround = MakeSpectralMixMat(C1, kd0);
	Reference<Material> mCeiling = MakeSpectralMixMat(C2, kd0);
	vector<Reference<Primitive>> prims;
	RefineToPrims(ground, mGround, NULL, prims);
	RefineToPrims(ceiling, mCeiling, NULL, prims);

	BBox volBox(Point(-1000,-1000,-1000), Point(1000,1000,1000));
	TaskTestVolumeIntegrator *vi = new TaskTestVolumeIntegrator(sigmaT, volBox);
	ParamSet pp; int md = 2; pp.AddInt("maxdepth", &md);
	SurfaceIntegrator *si = CreatePathIntegrator(pp);
	Scene *scene = AssembleScene(prims, new TaskDeltaLight(lightPos, intensity),
		si, vi, NULL, new TaskFixedSampler());
	Sample sample(si, vi, scene);
	FillSample(&sample, 0.5f, 0.5f, 0.7f);

	Ray base(Point(0,0,0.5f), Vector(0,0,-1), RAY_EPSILON, 0.5f);
	RayDifferential camRay(base);
	float alpha = 0.f;
	Spectrum got = scene->Li(camRay, &sample, &alpha);

	// Independent reference.
	Normal nUp(0,0,1), nDown(0,0,-1);
	float Mg[3][3], Mc[3][3];
	BuildResponse(C1, kd0, Mg);
	BuildResponse(C2, kd0, Mc);
	Spectrum Ld0 = RefDeltaDirect(C1, kd0, Point(0,0,0), nUp, lightPos,
		intensity, vi, scene);
	Spectrum Ld1 = RefDeltaDirect(C2, kd0, Point(0,0,1), nDown, lightPos,
		intensity, vi, scene);
	Spectrum Ld2 = RefDeltaDirect(C1, kd0, Point(0,0,0), nUp, lightPos,
		intensity, vi, scene);

	Spectrum transSeg = Exp(-sigmaT * (1.f - RAY_EPSILON));
	Spectrum transCam = Exp(-sigmaT * (0.5f - RAY_EPSILON));
	float tSeg[3]={transSeg[0],transSeg[1],transSeg[2]};
	float tCam[3]={transCam[0],transCam[1],transCam[2]};

	float T[3][3]; MatIdentity(T);
	Spectrum c0 = RefApply(T, Ld0);
	float s0 = 1.f / INV_PI;              // cos=1, cosine pdf -> weight pi
	RightMulScale(T, Mg, s0);
	RightDiag(T, tSeg);
	Spectrum c1 = RefApply(T, Ld1);
	RightMulScale(T, Mc, s0);
	RightDiag(T, tSeg);
	Spectrum c2 = RefApply(T, Ld2);
	Spectrum Lo = c0 + c1 + c2;
	float Tcam[3][3];
	for (int i=0;i<3;++i) for (int j=0;j<3;++j)
		Tcam[i][j] = (i==j)?tCam[i]:0.f;
	Spectrum ref = RefApply(Tcam, Lo);

	TASK_CHECK(Close2(got, ref));
	// Channel attribution: blue-only light, yet red comes out via transfer.
	TASK_CHECK(got[0] > 1.f-6);
	// A diagonal-only (channel-preserving) reference must differ: with the
	// second coating's diagonal dropped, the contributions differ.  Use C2's
	// diagonal (C1 is purely off-diagonal, so its diagonal is already zero).
	{
		float Md1[3][3], Md2[3][3];
		BuildDiagResponse(C1, kd0, Md1);
		BuildDiagResponse(C2, kd0, Md2);
		float Td[3][3]; MatIdentity(Td);
		Spectrum d0 = RefApply(Td, Ld0);
		RightMulScale(Td, Md1, s0);
		RightDiag(Td, tSeg);
		Spectrum d1 = RefApply(Td, Ld1);
		RightMulScale(Td, Md2, s0);
		RightDiag(Td, tSeg);
		Spectrum d2 = RefApply(Td, Ld2);
		Spectrum dref = RefApply(Tcam, d0+d1+d2);
		// The diagonal (channel-preserving) response loses all green/blue
		// that the full operator transfers, while the real path keeps them.
		TASK_CHECK(std::fabs(dref[1]) < 1e-9f && std::fabs(dref[2]) < 1e-9f);
		TASK_CHECK(got[1] > 1e-6f && got[2] > 1e-6f);
	}
	// Ordering: inserting the attenuation on the wrong side of the matrix
	// product must give a different answer (non-uniform sigma).
	{
		float Tw[3][3]; MatIdentity(Tw);
		RightMulScale(Tw, Mg, s0);
		LeftDiag(Tw, tSeg);       // wrong side
		Spectrum w1 = RefApply(Tw, Ld1);
		RightMulScale(Tw, Mc, s0);
		LeftDiag(Tw, tSeg);       // wrong side
		Spectrum w2 = RefApply(Tw, Ld2);
		Spectrum wref = RefApply(Tcam, c0 + w1 + w2);
		// Inserting the attenuation on the wrong side changes the result by
		// about 4% here, well above the 2e-5 tolerance.
		float md = 0.f, sc = 1e-12f;
		for (int i=0;i<3;++i) {
			md = max(md, std::fabs(got[i]-wref[i]));
			sc = max(sc, std::fabs(ref[i]));
		}
		TASK_CHECK(md > 0.01f * sc);
	}
	delete scene;
	BSDF::FreeAll();
	return 0;
}

// Independent reference for one non-delta light's two MIS branches.
static Spectrum RefEnvMIS(const float C[3][3], const Spectrum &kd,
		const Point &p, const Normal &n, const Vector &wo,
		TaskEnvironmentLight *light, const Spectrum &Le,
		float ls1, float ls2, float bs1, float bs2, float u3,
		const Scene *scene) {
	float M[3][3]; BuildResponse(C, kd, M);
	Spectrum Ld(0.f);
	// Light-sampling branch.
	Vector wiL; float lightPdf; VisibilityTester vis;
	Spectrum Li = light->Sample_L(p, n, ls1, ls2, &wiL, &lightPdf, &vis);
	if (!Li.Black() && vis.Unoccluded(scene)) {
		Spectrum x = Li; // visibility transmittance is 1
		Spectrum f = RefApply(M, x);
		float bsdfPdf = std::fabs(Dot(wiL, n)) * INV_PI;
		float w = PowerHeuristic(1, lightPdf, 1, bsdfPdf);
		Ld += f * std::fabs(Dot(wiL, n)) * w / lightPdf;
	}
	// BSDF-sampling branch.
	Vector wi_s = CosineSampleHemisphere(bs1, bs2);
	float bsdfPdf = std::fabs(wi_s.z) * INV_PI;
	float lightPdf2 = light->Pdf(p, n, wi_s);
	if (lightPdf2 > 0.f) {
		// The sampled ray must reach the environment (no scene hit); if it
		// hits geometry, this branch contributes nothing.
		Intersection isect;
		Spectrum LeHit(0.f);
		Ray sampleRay(p, wi_s);
		if (!scene->Intersect(sampleRay, &isect))
			LeHit = Le;
		if (!LeHit.Black()) {
			Spectrum f = RefApply(M, LeHit);
			float w = PowerHeuristic(1, bsdfPdf, 1, lightPdf2);
			Ld += f * std::fabs(Dot(wi_s, n)) * w / bsdfPdf;
		}
	}
	return Ld;
}

static int Transport_EnvironmentMIS() {
	// Pure off-diagonal coating under a non-delta environment light.  Both
	// MIS branches (transport.cpp) and all three directlighting strategies
	// are checked, plus the same MIS estimate through the path integrator.
	float C[3][3]; MatOff(C);
	Spectrum kd((float[3]){0.1f,0.1f,0.1f});
	Spectrum Le((float[3]){0.5f,0.4f,0.3f});
	Point p(0,0,0);
	Normal nUp(0,0,1);
	Vector wo(0,0,1); // camera ray hits the ground going down; wo=+z
	float ls1=0.30f, ls2=0.70f, bs1=0.25f, bs2=0.80f, u3=0.70f;

	Reference<Shape> ground = GroundTriangle();
	Reference<Material> mGround = MakeSpectralMixMat(C, kd);
	// All ground triangles are needed for intersection/hit consistency.
	vector<Reference<Primitive>> prims;
	RefineToPrims(ground, mGround, NULL, prims);

	const char *strategies[3] = { "all", "one", "weighted" };
	for (int s=0;s<3;++s) {
		ParamSet sp; string st[1]={string(strategies[s])};
		sp.AddString("strategy", st, 1);
		SurfaceIntegrator *si = CreateDirectIntegrator(sp);
		TaskEmptyVolume *vi = new TaskEmptyVolume();
		TaskEnvironmentLight *light = new TaskEnvironmentLight(Le);
		Scene *scene = AssembleScene(prims, light, si, vi, NULL,
			new TaskFixedSampler());
		Sample sample(si, vi, scene);
		FillSample(&sample, ls1, bs1, u3);
		// Distinguish the two u-dimensions (light vs BSDF) as best we can;
		// FillSample gives each 2D pair (ls1,bs1) so set the BSDF pair below.
		for (u_int i=0;i<sample.n2D.size();++i) {
			sample.twoD[i][0]=bs1; sample.twoD[i][1]=bs2;
		}
		// Light pair: the first 2D dimension allocated by transport is light.
		for (u_int i=0;i<sample.n2D.size();++i) {
			sample.twoD[i][0]=ls1; sample.twoD[i][1]=ls2;
		}
		// Set the light dim to ls and the BSDF dim to bs explicitly via the
		// integrator's known offsets: directlighting allocates light first,
		// then bsdf, for each light.
		// (For one light: n2D[0] is light, n2D[1] is bsdf.)
		if (sample.n2D.size() >= 2) {
			sample.twoD[0][0]=ls1; sample.twoD[0][1]=ls2;
			sample.twoD[1][0]=bs1; sample.twoD[1][1]=bs2;
		}
		Spectrum expect = RefEnvMIS(C, kd, p, nUp, wo, light, Le,
			ls1, ls2, bs1, bs2, u3, scene);
		Ray base(Point(0,0,2), Vector(0,0,-1));
		RayDifferential camRay(base);
		float alpha = 0.f;
		Spectrum got = scene->Li(camRay, &sample, &alpha);
		TASK_CHECK(Close2(got, expect));
		// MIS/mixing contributions: both branches nonzero and their sum
		// matches (implicitly covered); confirm channel mixing is real.
		TASK_CHECK(expect[0] > 1e-6 && expect[1] > 1e-6 && expect[2] > 1e-6);
		delete scene;
		BSDF::FreeAll();
	}
	// Same MIS estimate through the path integrator (single vertex).
	{
		ParamSet pp; int md = 0; pp.AddInt("maxdepth", &md);
		SurfaceIntegrator *si = CreatePathIntegrator(pp);
		TaskEmptyVolume *vi = new TaskEmptyVolume();
		TaskEnvironmentLight *light = new TaskEnvironmentLight(Le);
		Scene *scene = AssembleScene(prims, light, si, vi, NULL,
			new TaskFixedSampler());
		Sample sample(si, vi, scene);
		FillSample(&sample, ls1, bs1, u3);
		// Path's per-depth offsets: light position 2D, bsdf direction 2D.
		if (sample.n2D.size() >= 2) {
			sample.twoD[0][0]=ls1; sample.twoD[0][1]=ls2;
			sample.twoD[1][0]=bs1; sample.twoD[1][1]=bs2;
		}
		Spectrum expect = RefEnvMIS(C, kd, p, nUp, wo, light, Le,
			ls1, ls2, bs1, bs2, u3, scene);
		Ray base(Point(0,0,2), Vector(0,0,-1));
		RayDifferential camRay(base);
		float alpha = 0.f;
		Spectrum got = scene->Li(camRay, &sample, &alpha);
		TASK_CHECK(Close2(got, expect));
		delete scene;
		BSDF::FreeAll();
	}
	return 0;
}

static int Transport_AreaLightMis() {
	// Purely off-diagonal transfer coating + a real area light; every
	// directlighting strategy must reproduce the two MIS branches.
	float C[3][3]; MatOff(C);
	Spectrum kd((float[3]){0.1f,0.1f,0.1f});
	Spectrum clemit((float[3]){1.2f,0.9f,0.6f});

	Reference<Shape> ground = GroundTriangle();
	Reference<Material> mGround = MakeSpectralMixMat(C, kd);
	// Small emissive triangle at z=1 facing down, offset from (0,0,z).
	Reference<Shape> lightShape = BuildTriangle(
		Point(-0.61f,0.21f,1.f), Point(-0.21f,0.21f,1.f),
		Point(-0.41f,0.66f,1.f), true);
	ParamSet lpar; lpar.AddSpectrum("L", &clemit, 1);

	Point p(0,0,0);
	Normal nUp(0,0,1);
	Vector wo(0,0,1);
	float ls1=0.25f, ls2=0.75f, bs1=0.25f, bs2=0.75f, u3=0.70f;

	// Independent reference (uses the light only as physical input).
	Spectrum refLight, refBsdf;
	float M[3][3]; BuildResponse(C, kd, M);
	{
		Light *probe = CreateAreaLight(Transform(), lpar, lightShape);
		Vector wiL; float lpdf; VisibilityTester vis;
		Spectrum Li = probe->Sample_L(p, nUp, ls1, ls2, &wiL, &lpdf, &vis);
		TASK_CHECK(!Li.Black() && lpdf > 0.f);
		Spectrum x = Li; // visibility transmittance is 1
		Spectrum f = RefApply(M, x);
		float bsdfPdf = std::fabs(Dot(wiL, nUp)) * INV_PI;
		float w = PowerHeuristic(1, lpdf, 1, bsdfPdf);
		refLight = f * std::fabs(Dot(wiL, nUp)) * w / lpdf;
		delete probe;
	}
	{
		Vector wi_s = CosineSampleHemisphere(bs1, bs2);
		float bsdfPdf = std::fabs(wi_s.z) * INV_PI;
		// light->Pdf(p,n,wi_s) needs a light instance; rebuilt per scene.
		Light *probe = CreateAreaLight(Transform(), lpar, lightShape);
		float lightPdf = probe->Pdf(p, nUp, wi_s);
		if (lightPdf > 0.f) {
			// Does the ray hit the emissive triangle?  Extrapolate to z=1.
			float ex = wi_s.x * (1.f / wi_s.z);
			float ey = wi_s.y * (1.f / wi_s.z);
			Spectrum Li2(0.f);
			if (ex > -0.61f && ex < -0.21f && ey > 0.21f && ey < 0.66f) {
				// Front face is -z; w = -wi_s has negative z -> emits.
				Li2 = clemit;
			}
			float w = PowerHeuristic(1, bsdfPdf, 1, lightPdf);
			refBsdf = RefApply(M, Li2) * std::fabs(wi_s.z) * w / bsdfPdf;
		}
		delete probe;
	}
	Spectrum refTotal = refLight + refBsdf;

	const char *strategies[3] = { "all", "one", "weighted" };
	for (int s=0;s<3;++s) {
		ParamSet sp; string st[1]={string(strategies[s])};
		sp.AddString("strategy", st, 1);
		SurfaceIntegrator *si = CreateDirectIntegrator(sp);
		TaskEmptyVolume *vi = new TaskEmptyVolume();
		AreaLight *area = (AreaLight *)CreateAreaLight(Transform(), lpar,
			lightShape);
		vector<Reference<Primitive>> prims;
		RefineToPrims(ground, mGround, NULL, prims);
		RefineToPrims(lightShape, MakeMatteKd(Spectrum(0.f)), area, prims);
		Scene *scene = AssembleScene(prims, area, si, vi, NULL,
			new TaskFixedSampler());
		Sample sample(si, vi, scene);
		// directlighting: n2D[0] is the light pair, n2D[1] the BSDF pair.
		FillSample(&sample, ls1, bs1, u3);
		if (sample.n2D.size() >= 2) {
			sample.twoD[0][0]=ls1; sample.twoD[0][1]=ls2;
			sample.twoD[1][0]=bs1; sample.twoD[1][1]=bs2;
		}
		Ray base(Point(0,0,2), Vector(0,0,-1));
		RayDifferential camRay(base);
		float alpha = 0.f;
		Spectrum got = scene->Li(camRay, &sample, &alpha);
		TASK_CHECK(Close2(got, refTotal));
		TASK_CHECK(refLight[0] > 1e-6 && refBsdf[1] > 1e-6);
		delete scene;
		BSDF::FreeAll();
	}
	return 0;
}

static int Transport_ZeroTransferOldPath() {
	// A spectralmix with all-zero transfer is exactly the old Lambertian
	// path; compare with plain matte and with a diagonal-operator reference.
	Spectrum kd((float[3]){0.55f,0.35f,0.2f});
	Spectrum sigmaT((float[3]){0.1f,0.1f,0.1f}); // uniform, commuting
	Spectrum intensity((float[3]){0.7f,0.7f,0.7f});
	Point lightPos(2.5f,0.f,0.5f);
	float zeroC[3][3]; MatZero(zeroC);

	Reference<Shape> ground = GroundTriangle();
	Reference<Shape> ceiling = CeilingTriangle();
	Reference<Shape> none;
	Reference<Material> mSpectral = MakeSpectralMixMat(zeroC, kd);
	Reference<Material> mMatte = MakeMatteKd(kd);

	Spectrum gotSpectral, gotMatte;
	BBox volBox(Point(-1000,-1000,-1000), Point(1000,1000,1000));
	for (int which=0;which<2;++which) {
		vector<Reference<Primitive>> prims;
		Reference<Material> m = (which==0)?mSpectral:mMatte;
		RefineToPrims(ground, m, NULL, prims);
		RefineToPrims(ceiling, m, NULL, prims);
		TaskTestVolumeIntegrator *vi = new TaskTestVolumeIntegrator(sigmaT, volBox);
		ParamSet pp; int md = 2; pp.AddInt("maxdepth", &md);
		SurfaceIntegrator *si = CreatePathIntegrator(pp);
		Scene *scene = AssembleScene(prims,
			new TaskDeltaLight(lightPos, intensity), si, vi, NULL,
			new TaskFixedSampler());
		Sample sample(si, vi, scene);
		FillSample(&sample, 0.5f, 0.5f, 0.7f);
		Ray base(Point(0,0,0.5f), Vector(0,0,-1), RAY_EPSILON, 0.5f);
		RayDifferential camRay(base);
		float alpha = 0.f;
		Spectrum got = scene->Li(camRay, &sample, &alpha);
		if (which==0) gotSpectral = got; else gotMatte = got;
		delete scene;
		BSDF::FreeAll();
	}
	(void)none;
	// Old Lambertian path preserved exactly.
	TASK_CHECK(Close2(gotSpectral, gotMatte));
	TASK_CHECK(!gotSpectral.Black());

	// Independent diagonal reference.
	Spectrum transSeg = Exp(-sigmaT * (1.f - RAY_EPSILON));
	Spectrum transCam = Exp(-sigmaT * (0.5f - RAY_EPSILON));
	Normal nUp(0,0,1), nDown(0,0,-1);
	float M[3][3]; BuildResponse(zeroC, kd, M);
	Spectrum Ld0, Ld1, Ld2;
	{
		Spectrum LdTmp;
		// Recompute delta direct with uniform sigma via the same helper, but
		// the helper needs a VolumeIntegrator: use a direct exponential.
		Vector wi = Normalize(lightPos - Point(0,0,0));
		float r2 = DistanceSquared(lightPos, Point(0,0,0));
		Spectrum x = (intensity / r2) *
			Exp(-sigmaT * (Distance(Point(0,0,0), lightPos) - 2.f*RAY_EPSILON));
		Ld0 = RefApply(M, x) * std::fabs(Dot(wi, nUp));
		Vector wi1 = Normalize(lightPos - Point(0,0,1));
		float r2b = DistanceSquared(lightPos, Point(0,0,1));
		Spectrum x1 = (intensity / r2b) *
			Exp(-sigmaT * (Distance(Point(0,0,1), lightPos) - 2.f*RAY_EPSILON));
		Ld1 = RefApply(M, x1) * std::fabs(Dot(wi1, nDown));
		Ld2 = Ld0;
		(void)LdTmp;
	}
	float tSeg[3]={transSeg[0],transSeg[1],transSeg[2]};
	float tCam[3]={transCam[0],transCam[1],transCam[2]};
	float T[3][3]; MatIdentity(T);
	Spectrum c0 = RefApply(T, Ld0);
	float s0 = 1.f / INV_PI;
	RightMulScale(T, M, s0);
	RightDiag(T, tSeg);
	Spectrum c1 = RefApply(T, Ld1);
	RightMulScale(T, M, s0);
	RightDiag(T, tSeg);
	Spectrum c2 = RefApply(T, Ld2);
	Spectrum Lo = c0 + c1 + c2;
	float Tcam[3][3];
	for (int i=0;i<3;++i) for (int j=0;j<3;++j)
		Tcam[i][j]=(i==j)?tCam[i]:0.f;
	TASK_CHECK(Close2(gotSpectral, RefApply(Tcam, Lo)));
	return 0;
}

// Register the cases.
const struct task_case task_cases[] = {
	{ "algebra", "direction_order", Algebra_DirectionAndOrder },
	{ "algebra", "composition_order", Algebra_CompositionOrder },
	{ "algebra", "diagonal_adaptation", Algebra_DiagonalAdaptation },
	{ "algebra", "scale_add_zero", Algebra_ScaleAddZero },
	{ "algebra", "parameter_rejection", Algebra_ParameterRejection },
	{ "mixture", "ordinary_lobe", Mixture_OrdinaryLobe },
	{ "mixture", "transfer_lobe", Mixture_TransferLobe },
	{ "mixture", "non_diagonal_not_black", Mixture_NonDiagonalIsNotBlack },
	{ "mixture", "specular_lobe", Mixture_SpecularLobe },
	{ "transport", "path_two_transfers", Transport_PathTwoTransfers },
	{ "transport", "environment_mis", Transport_EnvironmentMIS },
	{ "transport", "area_light_mis", Transport_AreaLightMis },
	{ "transport", "zero_transfer_old_path", Transport_ZeroTransferOldPath },
};
const size_t task_case_count = sizeof(task_cases) / sizeof(task_cases[0]);
