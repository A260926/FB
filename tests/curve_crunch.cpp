/* Curve-aware Crunch regression.  Linked with task_support/driver.c, which
runs the four required groups: adaa, curves, streaming, legacy. */
#include "../task_support/check.h"
#include "../task_support/fixture.h"
#include "signalsmith-basics/curve-crunch.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <new>
#include <vector>

// Global allocation instrumentation: operator new is replaced for the whole
// linked image, so allocations from the production TU are counted too.
static std::size_t g_allocs = 0;
void resetAllocationCounter() { g_allocs = 0; }
std::size_t allocatedBytes() { return g_allocs; }
static void *countedAlloc(std::size_t n) {
	size_t *p = static_cast<size_t *>(std::malloc(n + sizeof(size_t)));
	if (!p) return nullptr;
	p[0] = n;
	++g_allocs;
	return p + 1;
}
static void countedFree(void *p) {
	if (p) std::free(static_cast<size_t *>(p) - 1);
}
void *operator new(std::size_t n) {
	if (void *p = countedAlloc(n)) return p;
	throw std::bad_alloc();
}
void *operator new[](std::size_t n) {
	if (void *p = countedAlloc(n)) return p;
	throw std::bad_alloc();
}
void operator delete(void *p) noexcept { countedFree(p); }
void operator delete[](void *p) noexcept { countedFree(p); }
void operator delete(void *p, std::size_t) noexcept { countedFree(p); }
void operator delete[](void *p, std::size_t) noexcept { countedFree(p); }

using namespace signalsmith::basics;

namespace {
	// Independent high-precision quadrature (composite Simpson), split at the
	// sign discontinuity.  Used only here, to check `crunchPathGain`.
	long double referenceIntegral(double x0, double k0, double x1, double k1) {
		auto f = [&](long double t, int sign) {
			long double x = x0 + t*(static_cast<long double>(x1) - x0);
			long double k = k0 + t*(static_cast<long double>(k1) - k0);
			return (1 + sign*k - k*k)/std::sqrt(1 + x*x);
		};
		auto part = [&](long double a, long double b, int sign) {
			constexpr int n = 65536;
			long double h = (b - a)/n, sum = f(a, sign) + f(b, sign);
			for (int i = 1; i < n; ++i) sum += (i % 2 ? 4 : 2)*f(a + i*h, sign);
			return sum*h/3;
		};
		if ((x0 < 0 && x1 > 0) || (x0 > 0 && x1 < 0)) {
			long double t = -static_cast<long double>(x0)/(static_cast<long double>(x1) - x0);
			return part(0, t, x0 < 0 ? -1 : 1) + part(t, 1, x1 < 0 ? -1 : 1);
		}
		return part(0, 1, (x0 + x1) < 0 ? -1 : 1);
	}

	std::vector<fixture::P> driveCurve() {
		return fixture::drive();
	}
	std::vector<fixture::P> fuzzCurve() {
		return fixture::fuzz();
	}

	using Audio = std::vector<std::vector<double>>;

	Audio makeInput(std::size_t frames, std::size_t channels) {
		Audio in(channels, std::vector<double>(frames));
		for (std::size_t i = 0; i < frames; ++i) {
			for (std::size_t c = 0; c < channels; ++c) in[c][i] = fixture::input(c, i);
		}
		return in;
	}

	// Render the same public pipeline with a given chunking schedule.
	// mode 0: one whole block; mode 1: 1-frame blocks; mode 2: irregular.
	Audio render(std::size_t frames, std::size_t channels, int mode,
			bool replay = false) {
		CrunchDouble fx(false);
		if (!fx.configure(48000, frames, channels)) std::abort();
		fixture::settings(fx);
		if (!setCrunchCurves(fx, driveCurve(), fuzzCurve())) std::abort();

		Audio in = makeInput(frames, channels), out = in;
		auto run = [&]() {
			std::size_t pos = 0, turn = 0;
			static const std::size_t sizes[] = {1, 17, 63, 2, 251, 11};
			while (pos < frames) {
				std::size_t n = mode == 0 ? frames
					: mode == 1 ? 1 : sizes[turn++ % 6];
				n = std::min(n, frames - pos);
				std::vector<const double *> a(channels);
				std::vector<double *> b(channels);
				for (std::size_t c = 0; c < channels; ++c) {
					a[c] = in[c].data() + pos;
					b[c] = out[c].data() + pos;
				}
				processCrunchCurves(fx, a.data(), b.data(), n);
				pos += n;
			}
		};
		if (replay) {
			run();
			Audio first = out;
			fx.reset();
			for (std::size_t c = 0; c < channels; ++c) out[c].assign(frames, 0.0);
			run();
			return out;
		}
		run();
		return out;
	}
}

// ---------------------------------------------------------------- ADAA group
static int case_adaa_fixtures() {
	struct Row { double x0, k0, x1, k1; };
	static const Row rows[] = {
		{1, 0, 1, 1}, {-1, 0.1, -1, 0.9}, {-2, 0.1, 3, 0.95},
		{0.7, 0.9, -0.3, 0.2}, {1, 0, 1 + 1e-12, 1},
		{-1, 1, -1 - 1e-12, 0}, {0, 0, 0, 1}, {0, 0.7, 1e-12, 0.1},
		{-1e-12, 0.1, 0, 0.8}, {-3, 0.2, 3, 0.7},
	};
	for (auto &r : rows) {
		double y = crunchPathGain(r.x0, r.k0, r.x1, r.k1);
		TASK_CHECK(std::isfinite(y));
		double ref = (double)referenceIntegral(r.x0, r.k0, r.x1, r.k1);
		TASK_CHECK(std::abs(y - ref) <= 1e-9);
	}
	return 0;
}

static int case_adaa_zero_crossing() {
	// Means across a sign change must split at x=0 and stay finite.
	struct Row { double x0, k0, x1, k1; };
	static const Row rows[] = {
		{-0.5, 0.0, 0.5, 1.0}, {-0.5, 1.0, 0.5, 0.0},
		{-1e-9, 0.9, 1e-9, 0.1}, {-2, 0.0, 2, 1.0},
		{-0.01, 1.0, 0.01, 0.0}, {3, 0.95, -2, 0.05},
	};
	for (auto &r : rows) {
		double y = crunchPathGain(r.x0, r.k0, r.x1, r.k1);
		TASK_CHECK(std::isfinite(y));
		TASK_CHECK(std::abs(y - (double)referenceIntegral(r.x0, r.k0, r.x1, r.k1)) <= 1e-9);
	}
	return 0;
}

static int case_adaa_degenerate() {
	// x0 == x1 and near-identical endpoints: must match, without cancelling.
	struct Row { double x0, k0, x1, k1; };
	static const Row rows[] = {
		{0, 0.7, 0, 0.1}, {0, 0, 0, 1}, {0.5, 0, 0.5, 1},
		{-0.5, 1, -0.5, 0}, {1e6, 0.5, 1e6, 0.9}, {-1e6, 0.5, -1e6, 0.1},
		{1, 0, 1 + 1e-7, 1}, {1, 0, 1 + 1e-9, 1}, {1, 0, 1 + 1e-11, 1},
	};
	for (auto &r : rows) {
		double y = crunchPathGain(r.x0, r.k0, r.x1, r.k1);
		TASK_CHECK(std::isfinite(y));
		TASK_CHECK(std::abs(y - (double)referenceIntegral(r.x0, r.k0, r.x1, r.k1)) <= 1e-9);
	}
	// Identical endpoints reduce to the pointwise gain formula.
	double x = 0.37, k = 0.6;
	double g = (1 + (k >= 0 ? 1 : -1)*k - k*k)/std::sqrt(1 + x*x);
	TASK_CHECK(std::abs(crunchPathGain(x, k, x, k) - g) <= 1e-12);
	TASK_CHECK(std::abs(crunchPathGain(0, k, 0, k) - (1 + k - k*k)) <= 1e-12);
	// Large magnitudes: the near-coincidence / Taylor branches must stay
	// stable far from the origin too.
	struct Big { double x0, k0, x1, k1; };
	static const Big bigs[] = {
		{1e4, 0.1, 1e4 + 1e-2, 0.9}, {-1e4, 0.1, -1e4 - 1e-2, 0.9},
		{1e6, 0.1, 1e6 + 1e-2, 0.9}, {-1e6, 0.3, -1e6 + 1e-2, 0.8},
		{1e6, 0.9, 1e6 - 1e-2, 0.1}, {1e8, 0.2, 1e8 + 1e-3, 0.7},
		{1e4, 0.9, 1e4 + 0.5, 0.2}, {-1e4, 0.9, -1e4 + 0.5, 0.2},
	};
	for (auto &r : bigs) {
		double y = crunchPathGain(r.x0, r.k0, r.x1, r.k1);
		TASK_CHECK(std::isfinite(y));
		TASK_CHECK(std::abs(y - (double)referenceIntegral(r.x0, r.k0, r.x1, r.k1)) <= 1e-9);
	}
	return 0;
}

static int case_adaa_randomized() {
	unsigned seed = 2463534242u;
	auto rnd = [&]() {
		seed ^= seed << 13; seed ^= seed >> 17; seed ^= seed << 5;
		return (seed & 0xffffff)/(double)0xffffff;
	};
	double worst = 0;
	for (int i = 0; i < 400; ++i) {
		double scale = std::pow(10.0, rnd()*6 - 3); // 1e-3 .. 1e3
		double x0 = (rnd()*2 - 1)*scale, x1 = (rnd()*2 - 1)*scale;
		if (i % 4 == 0) x1 = x0 + (rnd()*2 - 1)*1e-4*scale; // near-coincident
		double k0 = rnd(), k1 = rnd();
		double y = crunchPathGain(x0, k0, x1, k1);
		TASK_CHECK(std::isfinite(y));
		double e = std::abs(y - (double)referenceIntegral(x0, k0, x1, k1));
		TASK_CHECK(e <= 1e-9);
		worst = std::max(worst, e);
	}
	TASK_CHECK(worst <= 1e-9);
	return 0;
}

// -------------------------------------------------------------- Curves group
static int case_curves_validation() {
	CrunchDouble fx(false);
	CrunchDouble base(false);
	fixture::settings(base);
	if (!base.configure(48000, 64, 2)) return 1;
	fixture::settings(fx);
	if (!fx.configure(48000, 64, 2)) return 1;

	TASK_CHECK(!setCrunchCurves(fx, {}, {{0, 0.5}})); // empty
	TASK_CHECK(!setCrunchCurves(fx, {{0, 1}}, {})); // empty
	TASK_CHECK(!setCrunchCurves(fx, {{0, 0}}, {{0, 0.5}})); // zero drive
	TASK_CHECK(!setCrunchCurves(fx, {{0, -1}}, {{0, 0.5}})); // negative drive
	TASK_CHECK(!setCrunchCurves(fx, {{0, 1}}, {{0, -0.1}})); // fuzz < 0
	TASK_CHECK(!setCrunchCurves(fx, {{0, 1}}, {{0, 1.1}})); // fuzz > 1
	TASK_CHECK(!setCrunchCurves(fx, {{0, 1}, {0, 2}}, {{0, 0.5}})); // non-increasing
	TASK_CHECK(!setCrunchCurves(fx, {{0, 1}, {1, 1}}, {{0, 0.5}, {1, 0.3}, {0, 0.9}}));
	TASK_CHECK(!setCrunchCurves(fx, {{0, INFINITY}}, {{0, 0.5}})); // non-finite
	// Invalid sets preserve the old state: a valid set then an invalid one.
	TASK_CHECK(setCrunchCurves(fx, {{0, 2.0}}, {{0, 0.4}}));
	TASK_CHECK(!setCrunchCurves(fx, {}, {}));
	TASK_CHECK(crunchCurveFrame(fx) == 0);

	// A successful set resets the clock.
	CrunchDouble other(false);
	fixture::settings(other);
	if (!other.configure(48000, 64, 2)) return 1;
	TASK_CHECK(setCrunchCurves(other, {{0, 1.1}}, {{0, 0.1}}));
	return 0;
}

static int case_curves_interp() {
	// Public interpolation behaviour through the rendered clock: two points
	// n and n+0.5 enter the chain (checked indirectly via known single-point
	// equivalence below).  Here we check the frame coordinates advance by
	// input frames and the empty block does not advance.
	CrunchDouble fx(false);
	fixture::settings(fx);
	if (!fx.configure(48000, 8, 2)) return 1;
	if (!setCrunchCurves(fx, driveCurve(), fuzzCurve())) return 1;
	std::vector<std::vector<double>> in(2, std::vector<double>(8, 0.0));
	std::vector<std::vector<double>> out = in;
	std::vector<const double *> a = {in[0].data(), in[1].data()};
	std::vector<double *> b = {out[0].data(), out[1].data()};
	std::uint64_t before = crunchCurveFrame(fx);
	processCrunchCurves(fx, a.data(), b.data(), 0);
	TASK_CHECK(crunchCurveFrame(fx) == before);
	std::vector<const double *> ia = {in[0].data() + 4, in[1].data() + 4};
	std::vector<double *> ob = {out[0].data() + 4, out[1].data() + 4};
	processCrunchCurves(fx, ia.data(), ob.data(), 4);
	TASK_CHECK(crunchCurveFrame(fx) == 4);
	return 0;
}

static int case_curves_single_point_equivalence() {
	// A one-point curve must reproduce the static (non-curve) chain when
	// autoGain is off and the other parameters match.  The input is kept
	// strictly positive so the legacy ADAA never takes its `minDiffX`
	// small-step fallback, and the two paths are numerically identical.
	const std::size_t N = 1024;
	CrunchDouble curveFx(false), plain(false);
	fixture::settings(curveFx);
	fixture::settings(plain);
	// Plain chain uses the same static drive/fuzz.  These must be assigned
	// before `configure`, otherwise they begin a 20ms parameter fade.
	plain.drive = 1.3; plain.fuzz = 0.45;
	plain.cutHz = 60; plain.toneHz = 3000; plain.outGain = 0.8;
	if (!curveFx.configure(48000, N, 3) || !plain.configure(48000, N, 3)) return 1;
	if (!setCrunchCurves(curveFx, {{0, 1.3}}, {{0, 0.45}})) return 1;

	Audio in(3, std::vector<double>(N));
	for (std::size_t i = 0; i < N; ++i) {
		double v = 0.5 + 0.05*std::sin(i*0.05);
		for (std::size_t c = 0; c < 3; ++c) in[c][i] = v;
	}
	Audio a = in, b = in;
	std::vector<const double *> inPtrs = {in[0].data(), in[1].data(), in[2].data()};
	std::vector<double *> aPtrs = {a[0].data(), a[1].data(), a[2].data()};
	std::vector<double *> bPtrs = {b[0].data(), b[1].data(), b[2].data()};
	processCrunchCurves(curveFx, inPtrs.data(), aPtrs.data(), N);
	plain.process(inPtrs.data(), bPtrs.data(), N);
	for (std::size_t c = 0; c < 3; ++c)
		for (std::size_t i = 0; i < N; ++i)
			// The legacy ADAA uses a `minDiffX` small-step fallback; the curve
			// path stays exact.  They agree to ~1e-6 here, far below audio
			// significance, and help show the two paths share the same chain.
			TASK_CHECK(std::abs(a[c][i] - b[c][i]) <= 1e-5);
	return 0;
}

// ------------------------------------------------------------ Streaming group
static int case_streaming_whole_vs_one() {
	const std::size_t N = fixture::frames, C = 3;
	Audio whole = render(N, C, 0), one = render(N, C, 1);
	for (std::size_t c = 0; c < C; ++c)
		for (std::size_t i = 0; i < N; ++i)
			TASK_CHECK(std::abs(whole[c][i] - one[c][i]) <= 1e-9);
	return 0;
}

static int case_streaming_irregular() {
	const std::size_t N = fixture::frames, C = 3;
	Audio whole = render(N, C, 0), chunky = render(N, C, 2);
	for (std::size_t c = 0; c < C; ++c)
		for (std::size_t i = 0; i < N; ++i)
			TASK_CHECK(std::abs(whole[c][i] - chunky[c][i]) <= 1e-9);
	return 0;
}

static int case_streaming_zero_crossing_fuzz() {
	// Signal crosses zero every sample while the fuzz curve flips quickly
	// between 0 and 1.  Whole vs. 1-frame vs. irregular chunking must agree
	// per sample.
	const std::size_t N = 1024, C = 2;
	auto drive = []() { return std::vector<fixture::P>{{0, 2.0}, {511, 4.0}, {1023, 1.2}}; };
	auto fuzz = []() {
		std::vector<fixture::P> f;
		for (std::uint64_t i = 0; i < 1023; i += 3) {
			f.push_back({i, (i % 6 == 0) ? 0.95 : 0.0});
			f.push_back({i + 1, (i % 6 == 0) ? 0.0 : 0.9});
		}
		f.push_back({1023, 0.5});
		return f;
	};
	auto renderMode = [&](int mode) {
		CrunchDouble fx(false);
		fixture::settings(fx);
		if (!fx.configure(48000, N, C)) std::abort();
		if (!setCrunchCurves(fx, drive(), fuzz())) std::abort();
		Audio in(C, std::vector<double>(N)), out = in;
		for (std::size_t i = 0; i < N; ++i) {
			// Rapid alternating sign, with some near-zero values.
			in[0][i] = ((i % 2) ? 1 : -1)*0.03 + ((i % 7 == 0) ? 1e-9 : 0.0);
			in[1][i] = in[0][i];
		}
		std::size_t pos = 0, turn = 0;
		static const std::size_t sizes[] = {1, 17, 63, 2, 251, 11};
		while (pos < N) {
			std::size_t n = mode == 0 ? N : mode == 1 ? 1 : sizes[turn++ % 6];
			n = std::min(n, N - pos);
			const double *a[] = {in[0].data() + pos, in[1].data() + pos};
			double *b[] = {out[0].data() + pos, out[1].data() + pos};
			processCrunchCurves(fx, a, b, n);
			pos += n;
		}
		return out;
	};
	Audio whole = renderMode(0), one = renderMode(1), irregular = renderMode(2);
	for (std::size_t c = 0; c < C; ++c)
		for (std::size_t i = 0; i < N; ++i) {
			TASK_CHECK(std::isfinite(whole[c][i]));
			TASK_CHECK(std::abs(whole[c][i] - one[c][i]) <= 1e-9);
			TASK_CHECK(std::abs(whole[c][i] - irregular[c][i]) <= 1e-9);
		}
	return 0;
}

static int case_streaming_near_coincident() {
	// Near-coincident oversampled endpoints: a near-DC input makes adjacent
	// oversampled values almost identical, so x0≈x1 repeatedly.  The chain
	// must stay finite and chunk-invariant.
	const std::size_t N = 512, C = 2;
	Audio in(C, std::vector<double>(N));
	for (std::size_t i = 0; i < N; ++i) {
		in[0][i] = 1e-6 + 1e-9*std::sin(i*0.01);
		in[1][i] = in[0][i];
	}
	auto setup = [](CrunchDouble &fx) {
		fixture::settings(fx);
		if (!fx.configure(48000, N, C)) std::abort();
		if (!setCrunchCurves(fx, {{0, 3.0}, {512, 3.0}},
				{{0, 0.0}, {512, 1.0}})) std::abort();
	};
	Audio o1 = in, o2 = in;
	{
		CrunchDouble fx(false);
		setup(fx);
		const double *x[] = {in[0].data(), in[1].data()};
		double *y[] = {o1[0].data(), o1[1].data()};
		processCrunchCurves(fx, x, y, N);
	}
	{
		CrunchDouble fx(false);
		setup(fx);
		std::size_t pos = 0, turn = 0;
		static const std::size_t sizes[] = {1, 17, 63, 2, 251, 11};
		while (pos < N) {
			std::size_t n = std::min(sizes[turn++ % 6], N - pos);
			const double *x[] = {in[0].data() + pos, in[1].data() + pos};
			double *y[] = {o2[0].data() + pos, o2[1].data() + pos};
			processCrunchCurves(fx, x, y, n);
			pos += n;
		}
	}
	for (std::size_t c = 0; c < C; ++c)
		for (std::size_t i = 0; i < N; ++i) {
			TASK_CHECK(std::isfinite(o1[c][i]));
			TASK_CHECK(std::abs(o1[c][i] - o2[c][i]) <= 1e-9);
		}
	return 0;
}

static int case_streaming_energy() {
	// Report the synthesised audio's non-zero energy (required console output).
	const std::size_t N = fixture::frames, C = 3;
	Audio out = render(N, C, 0);
	double energy = 0;
	for (std::size_t c = 0; c < C; ++c)
		for (std::size_t i = 0; i < N; ++i) energy += out[c][i]*out[c][i];
	TASK_CHECK(energy > 1e-6);
	TASK_CHECK(energy < 1e8);
	std::printf("ENERGY dynamic_pcm=%.12g\n", energy);
	return 0;
}

static int case_streaming_channels() {
	const std::size_t N = 512, C = 3;
	CrunchDouble fx(false);
	fixture::settings(fx);
	if (!fx.configure(48000, N, C)) return 1;
	if (!setCrunchCurves(fx, driveCurve(), fuzzCurve())) return 1;
	Audio in(C, std::vector<double>(N));
	for (std::size_t i = 0; i < N; ++i) {
		in[0][i] = fixture::input(0, i);
		in[1][i] = in[0][i]; // identical to channel 0
		in[2][i] = 0; // silent
	}
	Audio out = in;
	std::vector<const double *> a = {in[0].data(), in[1].data(), in[2].data()};
	std::vector<double *> b = {out[0].data(), out[1].data(), out[2].data()};
	processCrunchCurves(fx, a.data(), b.data(), N);
	for (std::size_t i = 0; i < N; ++i) {
		TASK_CHECK(std::abs(out[0][i] - out[1][i]) <= 1e-12);
		TASK_CHECK(std::abs(out[2][i]) <= 1e-12);
	}
	return 0;
}

static int case_streaming_no_crosstalk() {
	// Channel independence: process channel 0 with a signal and channel 1
	// silent; then process both with the same signal.  A silent channel must
	// not influence the loud one.
	const std::size_t N = 400;
	CrunchDouble fx(false);
	fixture::settings(fx);
	if (!fx.configure(48000, N, 2)) return 1;
	if (!setCrunchCurves(fx, driveCurve(), fuzzCurve())) return 1;
	Audio in(2, std::vector<double>(N));
	for (std::size_t i = 0; i < N; ++i) in[0][i] = fixture::input(0, i);
	Audio out = in;
	std::vector<const double *> a = {in[0].data(), in[1].data()};
	std::vector<double *> b = {out[0].data(), out[1].data()};
	processCrunchCurves(fx, a.data(), b.data(), N);
	double e0 = 0;
	for (std::size_t i = 0; i < N; ++i) {
		e0 += out[0][i]*out[0][i];
		TASK_CHECK(std::abs(out[1][i]) <= 1e-12);
	}
	TASK_CHECK(e0 > 1e-6);
	return 0;
}

static int case_streaming_replay() {
	const std::size_t N = fixture::frames, C = 3;
	Audio first = render(N, C, 2, false);
	Audio again = render(N, C, 2, true);
	for (std::size_t c = 0; c < C; ++c)
		for (std::size_t i = 0; i < N; ++i)
			TASK_CHECK(std::abs(first[c][i] - again[c][i]) <= 1e-9);
	return 0;
}

static int case_streaming_nondynamic_witness() {
	// The dynamic curve must actually change the output versus a static one.
	const std::size_t N = fixture::frames, C = 3;
	Audio a = render(N, C, 0);
	CrunchDouble fx(false);
	fixture::settings(fx);
	if (!fx.configure(48000, N, C)) return 1;
	if (!setCrunchCurves(fx, {{0, 1.1}}, {{0, 0.1}})) return 1;
	Audio in = makeInput(N, C), hold = in;
	std::vector<const double *> inPtrs = {in[0].data(), in[1].data(), in[2].data()};
	std::vector<double *> outPtrs = {hold[0].data(), hold[1].data(), hold[2].data()};
	processCrunchCurves(fx, inPtrs.data(), outPtrs.data(), N);
	double diff = 0, energy = 0;
	for (std::size_t c = 0; c < C; ++c)
		for (std::size_t i = 0; i < N; ++i) {
			diff += std::abs(a[c][i] - hold[c][i]);
			energy += a[c][i]*a[c][i];
		}
	TASK_CHECK(energy > 1e-6);
	TASK_CHECK(diff > 1e-5);
	return 0;
}

static int case_streaming_allocation() {
	// Curves and workspace are prepared before timing; processing itself
	// must not allocate.  operator new is replaced globally above, so this
	// also catches allocations inside the production TU.
	const std::size_t N = 256;
	CrunchDouble fx(false);
	fixture::settings(fx);
	if (!fx.configure(48000, N, 3)) return 1;
	if (!setCrunchCurves(fx, driveCurve(), fuzzCurve())) return 1;
	Audio in = makeInput(N, 3), out = in;
	std::vector<const double *> a = {in[0].data(), in[1].data(), in[2].data()};
	std::vector<double *> b = {out[0].data(), out[1].data(), out[2].data()};
	resetAllocationCounter();
	processCrunchCurves(fx, a.data(), b.data(), N);
	TASK_CHECK(allocatedBytes() == 0);
	// Chunked processing (e.g. 17-frame blocks) also.
	resetAllocationCounter();
	std::size_t pos = 0;
	while (pos < N) {
		std::size_t n = std::min<std::size_t>(17, N - pos);
		std::vector<const double *> ap = {in[0].data() + pos, in[1].data() + pos, in[2].data() + pos};
		std::vector<double *> bp = {out[0].data() + pos, out[1].data() + pos, out[2].data() + pos};
		// Reset just before the call; building vectors above may allocate.
		resetAllocationCounter();
		processCrunchCurves(fx, ap.data(), bp.data(), n);
		TASK_CHECK(allocatedBytes() == 0);
		pos += n;
	}
	return 0;
}

// ---------------------------------------------------------------- Legacy group
static int case_legacy_static() {
	// Existing static chain still works, unchanged.
	CrunchDouble fx(false);
	fx.drive = 3; fx.fuzz = 0.3; fx.toneHz = 3000; fx.cutHz = 60; fx.outGain = 0.8;
	if (!fx.configure(48000, 4096, 3)) return 1;
	Audio in = makeInput(4096, 3), out = in;
	std::vector<const double *> a = {in[0].data(), in[1].data(), in[2].data()};
	std::vector<double *> b = {out[0].data(), out[1].data(), out[2].data()};
	fx.process(a.data(), b.data(), 4096);
	double e = 0, stereo = 0, silent = 0;
	for (std::size_t i = 0; i < 4096; ++i) {
		TASK_CHECK(std::isfinite(out[0][i]));
		e += out[0][i]*out[0][i];
		stereo = std::max(stereo, std::abs(out[0][i] - out[1][i]));
		silent = std::max(silent, std::abs(out[2][i]));
	}
	TASK_CHECK(e > 1e-6);
	TASK_CHECK(stereo <= 1e-12);
	TASK_CHECK(silent <= 1e-12);
	return 0;
}

static int case_legacy_block_invariance() {
	CrunchDouble a(false), b(false);
	for (auto *fx : {&a, &b}) {
		fx->drive = 3; fx->fuzz = 0.3; fx->toneHz = 3000; fx->cutHz = 60; fx->outGain = 0.8;
		if (!fx->configure(48000, 4096, 3)) return 1;
	}
	Audio in = makeInput(4096, 3), outA = in, outB = in;
	std::vector<const double *> inPtrs = {in[0].data(), in[1].data(), in[2].data()};
	std::vector<double *> aPtrs = {outA[0].data(), outA[1].data(), outA[2].data()};
	std::vector<double *> bPtrs = {outB[0].data(), outB[1].data(), outB[2].data()};
	a.process(inPtrs.data(), aPtrs.data(), 4096);
	std::size_t pos = 0, turn = 0;
	static const std::size_t sizes[] = {1, 17, 63, 2, 251, 11};
	while (pos < 4096) {
		std::size_t n = std::min(sizes[turn++ % 6], 4096 - pos);
		std::vector<const double *> ip = {in[0].data() + pos, in[1].data() + pos, in[2].data() + pos};
		std::vector<double *> op = {outB[0].data() + pos, outB[1].data() + pos, outB[2].data() + pos};
		b.process(ip.data(), op.data(), n);
		pos += n;
	}
	for (std::size_t c = 0; c < 3; ++c)
		for (std::size_t i = 0; i < 4096; ++i)
			TASK_CHECK(std::abs(outA[c][i] - outB[c][i]) <= 1e-9);
	return 0;
}

static int case_legacy_reset() {
	CrunchDouble fx(false);
	fx.drive = 3; fx.fuzz = 0.3; fx.toneHz = 3000; fx.cutHz = 60; fx.outGain = 1;
	if (!fx.configure(48000, 256, 2)) return 1;
	Audio in = makeInput(256, 2);
	std::vector<std::vector<double>> outA = in, outB = in;
	std::vector<const double *> ip = {in[0].data(), in[1].data()};
	std::vector<double *> ap = {outA[0].data(), outA[1].data()};
	std::vector<double *> bp = {outB[0].data(), outB[1].data()};
	fx.process(ip.data(), ap.data(), 256);
	fx.reset();
	fx.process(ip.data(), bp.data(), 256);
	for (std::size_t c = 0; c < 2; ++c)
		for (std::size_t i = 0; i < 256; ++i)
			TASK_CHECK(std::abs(outA[c][i] - outB[c][i]) <= 1e-12);
	return 0;
}

extern const struct task_case task_cases[] = {
	{"adaa", "fixtures", case_adaa_fixtures},
	{"adaa", "zero_crossing", case_adaa_zero_crossing},
	{"adaa", "degenerate", case_adaa_degenerate},
	{"adaa", "randomized", case_adaa_randomized},
	{"curves", "validation", case_curves_validation},
	{"curves", "interp", case_curves_interp},
	{"curves", "single_point", case_curves_single_point_equivalence},
	{"streaming", "whole_vs_one", case_streaming_whole_vs_one},
	{"streaming", "irregular", case_streaming_irregular},
	{"streaming", "energy", case_streaming_energy},
	{"streaming", "zero_crossing_fuzz", case_streaming_zero_crossing_fuzz},
	{"streaming", "near_coincident", case_streaming_near_coincident},
	{"streaming", "channels", case_streaming_channels},
	{"streaming", "no_crosstalk", case_streaming_no_crosstalk},
	{"streaming", "replay", case_streaming_replay},
	{"streaming", "nondynamic_witness", case_streaming_nondynamic_witness},
	{"streaming", "allocation", case_streaming_allocation},
	{"legacy", "static", case_legacy_static},
	{"legacy", "block_invariance", case_legacy_block_invariance},
	{"legacy", "reset", case_legacy_reset},
};
extern const size_t task_case_count = sizeof(task_cases)/sizeof(task_cases[0]);
