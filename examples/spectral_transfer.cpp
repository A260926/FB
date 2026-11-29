// examples/spectral_transfer.cpp
//
// Renders a scene whose floor is a "spectralmix" coating: a diffuse channel
// transfer that moves incident blue energy into the green channel, next to a
// neutral matte strip for comparison.  Output is written as a binary PPM
// "spectral.ppm" under the directory given as argv[1].
//
// The example drives the real scene pipeline (Camera -> Scene::Render ->
// SurfaceIntegrator -> BSDF) rather than synthesising pixels, so it exercises
// the operator-aware transport path end to end.
#include "task_support/native.h"
#include "core/reflection.h"
#include "core/spectral_transfer.h"
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>
#include <vector>

// ---------------------------------------------------------------------------
// A minimal film that writes a binary PPM.  Samples are accumulated through a
// box reconstruction filter (radius 1) and converted from Spectrum to RGB with
// the same XYZ weights ImageFilm uses.
class PPMFilm final : public Film {
public:
	PPMFilm(int xres, int yres, const std::string &filename)
		: Film(xres, yres), fn(filename),
		  sum(new double[3 * xres * yres]),
		  weightSum(new double[xres * yres]) {
		for (int i = 0; i < 3 * xres * yres; ++i) sum[i] = 0.;
		for (int i = 0; i < xres * yres; ++i) weightSum[i] = 0.;
	}
	~PPMFilm() {
		delete[] sum;
		delete[] weightSum;
	}
	void AddSample(const Sample &sample, const Ray &,
			const Spectrum &L, float) {
		int px = (int)floor(sample.imageX);
		int py = (int)floor(sample.imageY);
		if (px < 0 || px >= xResolution || py < 0 || py >= yResolution)
			return;
		int idx = py * xResolution + px;
		weightSum[idx] += 1.;
		float xyz[3];
		L.XYZ(xyz);
		double r = 3.240479 * xyz[0] - 1.537150 * xyz[1] - 0.498535 * xyz[2];
		double g = -0.969256 * xyz[0] + 1.875991 * xyz[1] + 0.041556 * xyz[2];
		double b = 0.055648 * xyz[0] - 0.204043 * xyz[1] + 1.057311 * xyz[2];
		sum[3 * idx + 0] += r;
		sum[3 * idx + 1] += g;
		sum[3 * idx + 2] += b;
	}
	void GetSampleExtent(int *xs, int *xe, int *ys, int *ye) const {
		*xs = 0; *xe = xResolution;
		*ys = 0; *ye = yResolution;
	}
	void WriteImage() {
		FILE *f = fopen(fn.c_str(), "wb");
		if (!f) {
			Error("Unable to open \"%s\" for writing.", fn.c_str());
			return;
		}
		fprintf(f, "P6\n%d %d\n255\n", xResolution, yResolution);
		for (int y = 0; y < yResolution; ++y)
			for (int x = 0; x < xResolution; ++x) {
				int idx = y * xResolution + x;
				double w = weightSum[idx];
				if (w == 0.) w = 1.;
				unsigned char rgb[3];
				for (int c = 0; c < 3; ++c) {
					double v = sum[3 * idx + c] / w;
					v = v < 0. ? 0. : (v > 1. ? 1. : v);
					rgb[c] = (unsigned char)(255. * pow(v, 1. / 2.2));
				}
				fwrite(rgb, 1, 3, f);
			}
		fclose(f);
	}
private:
	std::string fn;
	double *sum, *weightSum;
};

// ---------------------------------------------------------------------------
// A simple, deterministic sampler: fills every requested dimension with random
// values and walks every pixel with the requested number of samples.
class ExampleSampler final : public Sampler {
public:
	ExampleSampler(int xres, int yres, int spp)
		: Sampler(0, xres, 0, yres, spp), xPos(0), yPos(0), pos(0) { }
	bool GetNextSample(Sample *sample) {
		sample->imageX = xPos + RandomFloat();
		sample->imageY = yPos + RandomFloat();
		sample->lensU = RandomFloat();
		sample->lensV = RandomFloat();
		sample->time = RandomFloat();
		for (u_int i = 0; i < sample->n1D.size(); ++i)
			for (u_int j = 0; j < sample->n1D[i]; ++j)
				sample->oneD[i][j] = RandomFloat();
		for (u_int i = 0; i < sample->n2D.size(); ++i)
			for (u_int j = 0; j < 2 * sample->n2D[i]; ++j)
				sample->twoD[i][j] = RandomFloat();
		if (++pos == samplesPerPixel) {
			pos = 0;
			if (++xPos == xPixelEnd) {
				xPos = 0;
				if (++yPos == yPixelEnd)
					return false;
			}
		}
		return true;
	}
	int RoundSize(int n) const { return n; }
private:
	int xPos, yPos, pos;
};

// ---------------------------------------------------------------------------
// Scene construction helpers
static Reference<Shape> MakeTriangle(const Point &p1, const Point &p2,
		const Point &p3) {
	ParamSet p;
	int indices[3] = {0, 1, 2};
	Point pts[3] = {p1, p2, p3};
	float uv[6] = {0, 0, 1, 0, 0, 1};
	p.AddInt("indices", indices, 3);
	p.AddPoint("P", pts, 3);
	p.AddFloat("uv", uv, 6);
	Reference<Shape> mesh = CreateTriangleMeshShape(Transform(), false, p);
	std::vector<Reference<Shape> > tris;
	const_cast<Shape *>(mesh.operator->())->Refine(tris);
	// Leak the refined shape intentionally: the example exits right after
	// rendering, and the mesh keeps its vertex data alive.
	return tris[0];
}

static Reference<Material> MakeSpectralMix(const float C[3][3],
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
	return CreateSpectralMixMaterial(Transform(), tp);
}

static Reference<Material> MakeMatte(const Spectrum &kd) {
	ParamSet mp;
	Spectrum k = kd;
	mp.AddSpectrum("Kd", &k, 1);
	std::map<string, Reference<Texture<float> > > ft;
	std::map<string, Reference<Texture<Spectrum> > > st;
	TextureParams tp(ParamSet(), mp, ft, st);
	return CreateMatteMaterial(Transform(), tp);
}

int main(int argc, char **argv) {
	if (argc < 2) {
		fprintf(stderr, "usage: %s <output-directory>\n", argv[0]);
		return 1;
	}
	std::string outDir = argv[1];
	std::string ppmPath = outDir + "/spectral.ppm";

	const int xres = 64, yres = 48, spp = 32;

	// Film and camera.  The camera sits above the floor looking down.
	Film *film = new PPMFilm(xres, yres, ppmPath);
	ParamSet camParams;
	float fov = 55.f;
	camParams.AddFloat("fov", &fov, 1);
	Transform world2cam = LookAt(Point(0, 0, 4), Point(0, 0, 0),
	                             Vector(0, 1, 0));
	Camera *camera = CreatePerspectiveCamera(camParams, world2cam, film);

	// Surface integrator
	ParamSet intParams;
	string strategy = "all";
	int maxDepth = 5;
	intParams.AddString("strategy", &strategy, 1);
	intParams.AddInt("maxdepth", &maxDepth, 1);
	SurfaceIntegrator *surf = CreateDirectIntegrator(intParams);

	// Floor: left half a neutral matte strip, right half a spectralmix
	// coating that takes blue (channel 2) into green (channel 1).  Both at
	// z=0 facing +z (toward the camera below and the light above).
	const float C[3][3] = {
		{0.30, 0, 0},      // red kept, no cross-talk
		{0.00, 0.25, 0.55},// green gets a blue->green transfer
		{0, 0, 0.15}       // blue mostly converted away
	};
	Reference<Material> mixMat = MakeSpectralMix(C, Spectrum(0.10));
	Reference<Material> matteMat = MakeMatte(Spectrum(0.55));

	std::vector<Reference<Primitive> > prims;
	// Floor split into two halves at x=0, y in [-1.5,1.5], both facing +z:
	// the left half is a neutral matte, the right half the spectralmix
	// coating.  The coating transfers blue into green, so under a white
	// light it reads greener than the reference strip.
	Reference<Shape> left1 = MakeTriangle(Point(-2, -1.5f, 0), Point(0, -1.5f, 0),
	                                      Point(0, 1.5f, 0));
	Reference<Shape> left2 = MakeTriangle(Point(-2, -1.5f, 0), Point(0, 1.5f, 0),
	                                      Point(-2, 1.5f, 0));
	Reference<Shape> right1 = MakeTriangle(Point(0, -1.5f, 0), Point(2, -1.5f, 0),
	                                       Point(2, 1.5f, 0));
	Reference<Shape> right2 = MakeTriangle(Point(0, -1.5f, 0), Point(2, 1.5f, 0),
	                                       Point(0, 1.5f, 0));
	prims.push_back(new GeometricPrimitive(left1, matteMat, NULL));
	prims.push_back(new GeometricPrimitive(left2, matteMat, NULL));
	prims.push_back(new GeometricPrimitive(right1, mixMat, NULL));
	prims.push_back(new GeometricPrimitive(right2, mixMat, NULL));

	// A white area light above the floor, facing down (-z).  It is placed
	// high enough that the camera's view of the floor is not blocked.
	ParamSet lp;
	Spectrum Lemit = Spectrum(6.f);
	lp.AddSpectrum("L", &Lemit, 1);
	Reference<Shape> lightShape = MakeTriangle(Point(-0.6f, -0.6f, 2.4f),
	                                           Point(-0.6f, 0.6f, 2.4f),
	                                           Point(0.6f, -0.6f, 2.4f));
	AreaLight *area = (AreaLight *)CreateAreaLight(Transform(), lp,
	                                               lightShape);
	Reference<Material> lightMat = MakeMatte(Spectrum(0.f));
	prims.push_back(new GeometricPrimitive(lightShape, lightMat, area));
	std::vector<Light *> lights;
	lights.push_back(area);

	Primitive *agg = CreateGridAccelerator(prims, ParamSet());
	VolumeIntegrator *vol = new TaskEmptyVolume();
	Sampler *sampler = new ExampleSampler(xres, yres, spp);

	Scene *scene = new Scene(camera, surf, vol, sampler, agg, lights, NULL);
	scene->Render();

	delete scene;
	return 0;
}
