
/*
    examples/spectral_transfer.cpp

    Real render of the spectralmix discrete-channel transfer coating through
    the shipped pbrt source tree and the task build library.

    Usage: spectral_transfer <output-directory>
    Writes <output-directory>/spectral.ppm (P6 binary PPM).

    The scene contains a large ground triangle-mesh coated with spectralmix
    configured for the motivating effect: incident blue channel (index 2) is
    transferred into the green channel (index 1), C[1][2] = 0.95, with a
    small neutral Kd.  A strong blue area light illuminates the coating; the
    PathIntegrator carries the SpectralTransfer operator chain, so the
    rendered ground shows the converted green response.  A neutral matte back
    wall and the emissive blue area-light panel complete the scene.  All
    integrator samples are driven by a deterministic LCG table (no new random
    consumption beyond the existing pbrt RNG paths, which are not reached at
    maxdepth=2).
*/

#include "task_support/native.h"
#include "mc.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <string>
#include <vector>

using std::map;
using std::string;
using std::vector;

namespace {

unsigned long g_lcg = 0x9e3779b9UL;
float Lcg01() {
	g_lcg = g_lcg * 1103515245UL + 12345UL;
	return float((g_lcg >> 8) & 0xffffffUL) / float(1 << 24);
}

void FillSamples(Sample *s) {
	for (u_int i = 0; i < s->n1D.size(); ++i) s->oneD[i][0] = Lcg01();
	for (u_int i = 0; i < s->n2D.size(); ++i) {
		s->twoD[i][0] = Lcg01();
		s->twoD[i][1] = Lcg01();
	}
}

Reference<Material> MakeSpectralCoating() {
	// Row-major 3x3 C: only the blue(input channel 2) -> green(output
	// channel 1) term is active, C[1][2] = 0.95.  Energy budget for column
	// 2 is 0.95 + Kd[2](0.02) = 0.97 <= 1; the other columns carry the small
	// neutral Kd components.
	const float C[COLOR_SAMPLES * COLOR_SAMPLES] = {
		0.00f, 0.00f, 0.00f,
		0.00f, 0.00f, 0.95f,
		0.00f, 0.00f, 0.00f
	};
	float kdArr[COLOR_SAMPLES] = { 0.06f, 0.10f, 0.02f };
	Spectrum kd(kdArr);
	ParamSet mp;
	mp.AddFloat("transfer", C, COLOR_SAMPLES * COLOR_SAMPLES);
	mp.AddSpectrum("Kd", &kd, 1);
	map<string, Reference<Texture<float> > > ft;
	map<string, Reference<Texture<Spectrum> > > st;
	TextureParams tp(mp, mp, ft, st);
	Reference<Material> mat(CreateSpectralMixMaterial(Transform(), tp));
	if (!mat) std::fprintf(stderr, "spectralmix factory returned null\n");
	return mat;
}

Reference<Material> MakeNeutralMatte(const float r, const float g,
                                    const float b) {
	float arr[COLOR_SAMPLES] = { r, g, b };
	Spectrum kd(arr);
	ParamSet mp;
	mp.AddSpectrum("Kd", &kd, 1);
	map<string, Reference<Texture<float> > > ft;
	map<string, Reference<Texture<Spectrum> > > st;
	TextureParams tp(mp, mp, ft, st);
	return Reference<Material>(CreateMatteMaterial(Transform(), tp));
}

Reference<Shape> MakeQuadXY(float z, float half) {
	// Two triangles forming a quad in the XY plane at height z, normal +Z.
	Point P[4] = { Point(-half, -half, z), Point(half, -half, z),
	               Point(half, half, z),  Point(-half, half, z) };
	int idx[6] = { 0, 1, 2, 0, 2, 3 };
	ParamSet ps;
	ps.AddPoint("P", P, 4);
	ps.AddInt("indices", idx, 6);
	return Reference<Shape>(CreateTriangleMeshShape(Transform(), false, ps));
}

Reference<Shape> MakeWallXZ(float y) {
	// Quad in the XZ plane at y, facing -Y toward the camera.  Winding is
	// chosen so Cross(dpdu,dpdv) gives normal (0,-1,0).
	Point P[4] = { Point(-7.f, y, 0.f), Point(-7.f, y, 4.f),
	               Point(7.f, y, 4.f),  Point(7.f, y, 0.f) };
	int idx[6] = { 0, 1, 2, 0, 2, 3 };
	ParamSet ps;
	ps.AddPoint("P", P, 4);
	ps.AddInt("indices", idx, 6);
	return Reference<Shape>(CreateTriangleMeshShape(Transform(), false, ps));
}

Reference<Shape> MakeBlueLightTriangle() {
	// Small triangle near (0,-0.5,3.2) whose normal points -Z, i.e. toward
	// the ground coating below.
	Point P[3] = { Point(-0.9f, -0.6f, 3.4f),
	               Point(0.0f, 0.4f, 3.4f),
	               Point(0.9f, -0.6f, 3.4f) };
	int idx[3] = { 0, 1, 2 };
	ParamSet ps;
	ps.AddPoint("P", P, 3);
	ps.AddInt("indices", idx, 3);
	return Reference<Shape>(CreateTriangleMeshShape(Transform(), false, ps));
}

void WritePPM(const string &path, int w, int h, const vector<Spectrum> &img) {
	FILE *f = std::fopen(path.c_str(), "wb");
	if (!f) {
		std::fprintf(stderr, "cannot open %s for writing\n", path.c_str());
		std::exit(2);
	}
	std::fprintf(f, "P6\n%d %d\n255\n", w, h);
	for (int y = 0; y < h; ++y) {
		for (int x = 0; x < w; ++x) {
			const Spectrum &c = img[y * w + x];
			for (int ch = 0; ch < COLOR_SAMPLES; ++ch) {
				float v = c.Channel(ch) * 1.0f;
				v = v / (1.f + v);          // gentle Reinhard compression
				v = powf(Clamp(v, 0.f, 1.f), 1.f / 2.2f);
				int byte = int(v * 255.f + 0.5f);
				if (byte < 0) byte = 0; if (byte > 255) byte = 255;
				unsigned char b = (unsigned char)byte;
				std::fputc(b, f);
			}
		}
	}
	std::fclose(f);
}

} // namespace

int main(int argc, char **argv) {
	const char *outDir = (argc > 1 && argv[1] && argv[1][0]) ? argv[1] : ".";
	string outPath = string(outDir) + "/spectral.ppm";

	const int W = 128, H = 96, SPP = 16;

	// --- Build scene -------------------------------------------------------
	ParamSet ip;
	int maxDepth = 2;
	ip.AddInt("maxdepth", &maxDepth, 1);
	SurfaceIntegrator *integrator = CreatePathIntegrator(ip);
	TaskEmptyVolume *volume = new TaskEmptyVolume();
	TaskFixedSampler *sampler = new TaskFixedSampler();

	vector<Reference<Primitive> > prims;

	Reference<Material> coating = MakeSpectralCoating();
	Reference<Shape> ground = MakeQuadXY(0.f, 9.f);
	prims.push_back(Reference<Primitive>(
		new GeometricPrimitive(ground, coating, NULL)));

	Reference<Material> wallMat = MakeNeutralMatte(0.55f, 0.53f, 0.50f);
	Reference<Shape> wall = MakeWallXZ(4.5f);
	prims.push_back(Reference<Primitive>(
		new GeometricPrimitive(wall, wallMat, NULL)));

	// Blue area light: emissive triangle + matching primitive with a black
	// matte so the BSDF path can shade the light surface.
	Reference<Shape> lightShape = MakeBlueLightTriangle();
	float leArr[COLOR_SAMPLES] = { 0.05f, 0.12f, 6.0f };
	Spectrum blueLe(leArr);
	ParamSet lp;
	lp.AddSpectrum("L", &blueLe, 1);
	int lightSamples = 1;
	lp.AddInt("nsamples", &lightSamples, 1);
	Light *lightRaw = CreateAreaLight(Transform(), lp, lightShape);
	AreaLight *areaLight = static_cast<AreaLight *>(lightRaw);
	Reference<Material> lightMat = MakeNeutralMatte(0.f, 0.f, 0.f);
	prims.push_back(Reference<Primitive>(
		new GeometricPrimitive(lightShape, lightMat, areaLight)));

	vector<Light *> lights;
	lights.push_back(lightRaw);

	ParamSet ap;
	Primitive *accel = CreateKDTreeAccelerator(prims, ap);
	Scene *scene = new Scene(NULL, integrator, volume, sampler, accel,
	                        lights, NULL);
	Sample sample(integrator, volume, scene);

	// --- Pinhole camera (Z-up) --------------------------------------------
	Point eye(0.f, -4.6f, 1.9f);
	Point target(0.f, 0.6f, 0.0f);
	Vector up(0.f, 0.f, 1.f);
	Vector fwd = Normalize(Vector(target - eye));
	Vector right = Normalize(Cross(fwd, up));
	Vector camUp = Cross(right, fwd);
	const float fovDeg = 55.f;
	const float tanHalf = tanf(Radians(fovDeg) * 0.5f);
	const float aspect = float(W) / float(H);

	vector<Spectrum> image(W * H, Spectrum(0.f));
	float maxCh[COLOR_SAMPLES] = { 0.f, 0.f, 0.f };
	float sumCh[COLOR_SAMPLES] = { 0.f, 0.f, 0.f };

	for (int y = 0; y < H; ++y) {
		for (int x = 0; x < W; ++x) {
			Spectrum acc(0.f);
			for (int s = 0; s < SPP; ++s) {
				FillSamples(&sample);
				float jx = Lcg01() - 0.5f;
				float jy = Lcg01() - 0.5f;
				float sx = (2.f * (x + 0.5f + jx) / W - 1.f) * tanHalf * aspect;
				float sy = (1.f - 2.f * (y + 0.5f + jy) / H) * tanHalf;
				Vector dir = Normalize(fwd + right * sx + camUp * sy);
				RayDifferential ray(eye, dir);
				acc += scene->Li(ray, &sample);
				BSDF::FreeAll();
			}
			Spectrum avg = acc / float(SPP);
			image[y * W + x] = avg;
			for (int ch = 0; ch < COLOR_SAMPLES; ++ch) {
				float v = avg.Channel(ch);
				if (v > maxCh[ch]) maxCh[ch] = v;
				sumCh[ch] += v;
			}
		}
	}

	WritePPM(outPath, W, H, image);
	std::printf("SPECTRALMIX_EXAMPLE_OK path=%s %dx%d spp=%d "
	            "avgRGB=(%.4f,%.4f,%.4f) maxRGB=(%.4f,%.4f,%.4f)\n",
	            outPath.c_str(), W, H, SPP,
	            sumCh[0]/(W*H), sumCh[1]/(W*H), sumCh[2]/(W*H),
	            maxCh[0], maxCh[1], maxCh[2]);
	BSDF::FreeAll();
	delete scene; // deletes integrator/volume/sampler/accel/lights
	return 0;
}
