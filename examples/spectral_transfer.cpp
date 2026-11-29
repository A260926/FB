// examples/spectral_transfer.cpp*
//
// Renders a scene with a spectralmix coating (a discrete-channel linear
// transfer) and writes the result to <outputdir>/spectral.ppm.  argv[1] is
// the output directory.  The coating maps blue incident energy to green and
// red, so its reflected colour is not a per-channel dimming of the light --
// energy moves between channels.
#include "pbrt.h"
#include "camera.h"
#include "film.h"
#include "scene.h"
#include "volume.h"
#include "shape.h"
#include "material.h"
#include "primitive.h"
#include "light.h"
#include "paramset.h"
#include "transform.h"
#include "color.h"
#include "sampling.h"
#include "texture.h"
#include <cmath>
#include <cstdio>
#include <map>
#include <string>
using std::map;

// --------------------------------------------------------------- factories
extern "C" Shape *CreateTriangleMeshShape(const Transform &, bool,
	const ParamSet &);
extern "C" Light *CreateAreaLight(const Transform &, const ParamSet &,
	const Reference<Shape> &);
extern "C" Material *CreateMatteMaterial(const Transform &,
	const TextureParams &);
extern "C" Material *CreateSpectralMixMaterial(const Transform &,
	const TextureParams &);
extern "C" Primitive *CreateKDTreeAccelerator(
	const vector<Reference<Primitive>> &, const ParamSet &);
extern "C" SurfaceIntegrator *CreatePathIntegrator(const ParamSet &);
extern "C" Camera *CreatePerspectiveCamera(const ParamSet &,
	const Transform &, Film *);

// --------------------------------------------------------------- film
// Converts to RGB and writes a binary PPM (P6).
class PPMFilm : public Film {
public:
	PPMFilm(int xres, int yres, const string &path)
		: Film(xres, yres), filename(path) {
		rgb = new float[3 * xres * yres];
		for (int i = 0; i < 3 * xres * yres; ++i) rgb[i] = 0.f;
		weight = new float[xres * yres];
		for (int i = 0; i < xres * yres; ++i) weight[i] = 0.f;
	}
	~PPMFilm() { delete[] rgb; delete[] weight; }
	void AddSample(const Sample &sample, const Ray &, const Spectrum &L,
			float) override {
		int x = (int)sample.imageX, y = (int)sample.imageY;
		if (x < 0 || x >= xResolution || y < 0 || y >= yResolution) return;
		int o = y * xResolution + x;
		rgb[3*o] += L[0]; rgb[3*o+1] += L[1]; rgb[3*o+2] += L[2];
		weight[o] += 1.f;
	}
	void GetSampleExtent(int *xstart, int *xend, int *ystart,
			int *yend) const override {
		*xstart = 0; *xend = xResolution;
		*ystart = 0; *yend = yResolution;
	}
	void WriteImage() override {
		FILE *f = fopen(filename.c_str(), "wb");
		if (!f) {
			Error("Unable to open \"%s\" for writing.", filename.c_str());
			return;
		}
		fprintf(f, "P6\n%d %d\n255\n", xResolution, yResolution);
		for (int i = 0; i < xResolution * yResolution; ++i) {
			float w = weight[i] > 0.f ? 1.f / weight[i] : 0.f;
			for (int c = 0; c < 3; ++c) {
				float v = rgb[3*i+c] * w;
				v = v / (1.f + v);                  // simple tone curve
				v = powf(max(0.f, v), 1.f / 2.2f);  // gamma
				unsigned char p = (unsigned char)
					Clamp(int(v * 255.f + .5f), 0, 255);
				fputc(p, f);
			}
		}
		fclose(f);
		Info("Wrote \"%s\".", filename.c_str());
	}
private:
	float *rgb, *weight;
	string filename;
};

// --------------------------------------------------------------- sampler
// A deterministic sampler: a grid of nx*ny samples per pixel, hash-filled
// values for every requested dimension.
class GridSampler : public Sampler {
public:
	GridSampler(int x0, int x1, int y0, int y1, int spp)
		: Sampler(x0, x1, y0, y1, spp) {
		nx = max(1, int(sqrtf((float)spp)));
		ny = nx; counter = 0;
	}
	bool GetNextSample(Sample *sample) override {
		int n = xPixelEnd - xPixelStart, m = yPixelEnd - yPixelStart;
		int total = n * m * nx * ny;
		if (counter >= total) return false;
		int i = counter++;
		int y = i / (n * nx * ny);
		int rem = i - y * (n * nx * ny);
		int x = rem / (nx * ny);
		int s = rem - x * (nx * ny);
		int sj = s / nx, si = s - sj * nx;
		sample->imageX = xPixelStart + x + (si + .5f) / nx;
		sample->imageY = yPixelStart + y + (sj + .5f) / ny;
		sample->lensU = (si + .5f) / nx;
		sample->lensV = (sj + .5f) / ny;
		sample->time = 0.5f;
		unsigned int h = (unsigned int)(i * 2654435761u);
		for (size_t d = 0; d < sample->n1D.size(); ++d)
			for (unsigned int k = 0; k < sample->n1D[d]; ++k) {
				h = h * 1664525u + 1013904223u;
				sample->oneD[d][k] = ((h >> 8) & 0xffffff) / 16777216.f;
			}
		for (size_t d = 0; d < sample->n2D.size(); ++d)
			for (unsigned int k = 0; k < sample->n2D[d]; ++k) {
				h = h * 1664525u + 1013904223u;
				sample->twoD[d][2*k] = ((h >> 8) & 0xffffff) / 16777216.f;
				h = h * 1664525u + 1013904223u;
				sample->twoD[d][2*k+1] = ((h >> 8) & 0xffffff) / 16777216.f;
			}
		return true;
	}
	int RoundSize(int size) const override { return max(1, size); }
private:
	int nx, ny, counter;
};

// --------------------------------------------------------------- helpers
static Reference<Shape> Quad(const Point &p0, const Point &p1,
		const Point &p2, const Point &p3) {
	ParamSet p;
	int idx[6] = { 0, 1, 2, 0, 2, 3 };
	Point pts[4] = { p0, p1, p2, p3 };
	float uv[8] = { 0, 0, 1, 0, 1, 1, 0, 1 };
	p.AddInt("indices", idx, 6);
	p.AddPoint("P", pts, 4);
	p.AddFloat("uv", uv, 8);
	return Reference<Shape>(CreateTriangleMeshShape(Transform(), false, p));
}
static void EmitQuad(const Reference<Shape> &shape,
		const Reference<Material> &mat, AreaLight *area,
		vector<Reference<Primitive>> &prims) {
	vector<Reference<Shape>> tris;
	shape->Refine(tris);
	for (size_t i = 0; i < tris.size(); ++i)
		prims.push_back(Reference<Primitive>(
			new GeometricPrimitive(tris[i], mat, area)));
}
static Reference<Material> SpectralMixMaterial(const float transfer[9],
		const Spectrum &kd) {
	ParamSet geom, mat;
	map<string, Reference<Texture<float> > > ft;
	map<string, Reference<Texture<Spectrum> > > st;
	Spectrum kdArr[1]; kdArr[0] = kd;
	mat.AddFloat("transfer", transfer, 9);
	mat.AddSpectrum("Kd", kdArr, 1);
	TextureParams tp(geom, mat, ft, st);
	return Reference<Material>(CreateSpectralMixMaterial(Transform(), tp));
}
static Reference<Material> MatteMaterial(const Spectrum &kd) {
	ParamSet geom, mat;
	map<string, Reference<Texture<float> > > ft;
	map<string, Reference<Texture<Spectrum> > > st;
	Spectrum kdArr[1]; kdArr[0] = kd;
	mat.AddSpectrum("Kd", kdArr, 1);
	TextureParams tp(geom, mat, ft, st);
	return Reference<Material>(CreateMatteMaterial(Transform(), tp));
}
static Reference<Material> BlackMaterial() {
	return MatteMaterial(Spectrum(0.f));
}
// A transparent, non-emitting volume integrator (the production link set
// here does not include the emission volume integrator).
class EmptyVolume : public VolumeIntegrator {
public:
	Spectrum Transmittance(const Scene *, const Ray &, const Sample *,
			float *) const override { return Spectrum(1.f); }
	Spectrum Li(const Scene *, const RayDifferential &, const Sample *,
			float *) const override { return Spectrum(0.f); }
};

// --------------------------------------------------------------- main
int main(int argc, char **argv) {
	if (argc < 2) {
		fprintf(stderr, "usage: %s <output-directory>\n", argv[0]);
		return 1;
	}
	string outPath = string(argv[1]) + "/spectral.ppm";
	const char *outEnv = getenv("SPECTRAL_OUTPUT");
	if (outEnv) outPath = outEnv;

	int width = 160, height = 120, spp = 16;
	PPMFilm *film = new PPMFilm(width, height, outPath); // Camera owns it

	// Camera above the coated floor, looking at the origin.
	Transform camToWorld = LookAt(Point(0.f, 0.f, 3.2f),
		Point(0.f, 0.f, 0.f), Vector(0.f, 1.f, 0.f));
	ParamSet camParams; float fov[1] = { 50.f };
	camParams.AddFloat("fov", fov, 1);
	Camera *camera = CreatePerspectiveCamera(camParams,
		camToWorld.GetInverse(), film);

	// The coating: blue -> green (0.55) and blue -> red (0.25), plus
	// green -> red (0.20), with a modest diffuse Kd.
	float transfer[9] = {
		0.00f, 0.20f, 0.25f,   // red   <- green, blue
		0.00f, 0.00f, 0.55f,   // green <- blue
		0.00f, 0.00f, 0.00f,   // blue  <- (nothing)
	};
	Reference<Material> coat = SpectralMixMaterial(transfer,
		Spectrum((float[3]){0.10f, 0.10f, 0.10f}));
	Reference<Material> wallMat = MatteMaterial(
		Spectrum((float[3]){0.25f, 0.25f, 0.25f}));
	Reference<Material> black = BlackMaterial();

	vector<Reference<Primitive>> prims;
	// Coated floor at z = 0 (normal +z).
	EmitQuad(Quad(Point(-6,-6,0), Point(6,-6,0), Point(6,6,0),
		Point(-6,6,0)), coat, NULL, prims);
	// Back wall at y = 6 (normal -y), plain matte.
	EmitQuad(Quad(Point(-6,6,6), Point(6,6,6), Point(6,6,0),
		Point(-6,6,0)), wallMat, NULL, prims);
	// Ceiling area light, facing down.
	ParamSet lp;
	Spectrum L((float[3]){0.25f, 0.35f, 1.4f});
	lp.AddSpectrum("L", &L, 1);
	int ns[1] = { 1 }; lp.AddInt("nsamples", ns, 1);
	Reference<Shape> lightShape = Quad(Point(-2,-2,2.8f), Point(2,2,2.8f),
		Point(2,-2,2.8f), Point(-2,2,2.8f));
	Light *area = CreateAreaLight(Transform(), lp, lightShape);
	EmitQuad(lightShape, black, (AreaLight *)area, prims);

	Primitive *accel = CreateKDTreeAccelerator(prims, ParamSet());

	vector<Light *> lights; lights.push_back(area);
	VolumeIntegrator *vi = new EmptyVolume;
	ParamSet siParams; int md[1] = { 4 }; siParams.AddInt("maxdepth", md, 1);
	SurfaceIntegrator *si = CreatePathIntegrator(siParams);
	GridSampler *sampler = new GridSampler(0, width, 0, height, spp);
	Scene scene(camera, si, vi, sampler, accel, lights, NULL);
	scene.Render();
	return 0;
}
