/* C++ regression for the curve-driven Crunch path.

   Registers the four required groups (adaa, curves, streaming, legacy)
   consumed by task_support/driver.c via task_cases[].  Run through
   `bash task_support/run.sh target`.

   Coverage:
     adaa      - crunchPathGain against an independent adaptive high-precision
                 quadrature (split at the x=0 sign discontinuity), including
                 the fixed consumer kernel rows, crossing, zero and 1e-12
                 near-coincident endpoints;
     curves    - validation / atomic replacement semantics, interpolation
                 coordinates and endpoint holding, shared clock + empty
                 blocks, and zero allocations inside process calls;
     streaming - same curve set rendered whole / 1-frame / irregular chunks,
                 zero-crossing signal with fast fuzz changes, near-coincident
                 endpoints, identical-input channel equality, channel isolation
                 and cross-channel independence, reset replay;
     legacy    - the original non-curve fx.process() API keeps chunk
                 invariance and the autoGain path still works.
*/
#include "task_support/check.h"
#include "task_support/fixture.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <new>
#include <vector>

using namespace signalsmith::basics;

// ---------------------------------------------------------------------------
// Allocation instrumentation: the production processing path must not allocate.
// The regression binary links this TU together with production.o, so these
// global replacements interpose the operator new calls from the production TU.
// ---------------------------------------------------------------------------
namespace {
std::atomic<unsigned long> g_newCalls{0};
std::atomic<bool> g_countAlloc{false};

void *countingNew(std::size_t n) {
	if (g_countAlloc.load(std::memory_order_relaxed))
		g_newCalls.fetch_add(1, std::memory_order_relaxed);
	void *p = std::malloc(n);
	if (p == nullptr) throw std::bad_alloc();
	return p;
}
} // namespace

void *operator new(std::size_t n) { return countingNew(n); }
void *operator new[](std::size_t n) { return countingNew(n); }
void *operator new(std::size_t n, std::align_val_t) { return countingNew(n); }
void *operator new[](std::size_t n, std::align_val_t) { return countingNew(n); }
void operator delete(void *p) noexcept { std::free(p); }
void operator delete[](void *p) noexcept { std::free(p); }
void operator delete(void *p, std::size_t) noexcept { std::free(p); }
void operator delete[](void *p, std::size_t) noexcept { std::free(p); }
void operator delete(void *p, std::align_val_t) noexcept { std::free(p); }
void operator delete[](void *p, std::align_val_t) noexcept { std::free(p); }
void operator delete(void *p, std::size_t, std::align_val_t) noexcept { std::free(p); }
void operator delete[](void *p, std::size_t, std::align_val_t) noexcept { std::free(p); }

// ---------------------------------------------------------------------------
// Test-side independent high-precision quadrature (adaptive Simpson in double;
// the platform long double is double, so the adaptive refinement is the
// precision source).  The integrand is split exactly at x=0 and each side is
// integrated with its fixed sign, mirroring the piecewise G definition.
// ---------------------------------------------------------------------------
namespace {

double gReferenceG(double x, double k, int sign) {
	return (1.0 + static_cast<double>(sign)*k - k*k)/std::sqrt(1.0 + x*x);
}

template <class F>
double simpsonRec(F &f, double a, double b, double fa, double fm, double fb,
                  double eps, int depth) {
	double m = (a + b)*0.5;
	double lm = (a + m)*0.5;
	double rm = (m + b)*0.5;
	double flm = f(lm);
	double frm = f(rm);
	double whole = (b - a)/6.0*(fa + 4.0*fm + fb);
	double left = (m - a)/6.0*(fa + 4.0*flm + fm);
	double right = (b - m)/6.0*(fm + 4.0*frm + fb);
	double delta = left + right - whole;
	if (depth <= 0 || std::fabs(delta) <= 15.0*eps)
		return left + right + delta/15.0;
	return simpsonRec(f, a, m, fa, flm, fm, eps*0.5, depth - 1)
	     + simpsonRec(f, m, b, fm, frm, fb, eps*0.5, depth - 1);
}

template <class F>
double adaptiveIntegral(F f, double a, double b, double eps = 1e-13) {
	double fa = f(a);
	double fb = f(b);
	double fm = f((a + b)*0.5);
	return simpsonRec(f, a, b, fa, fm, fb, eps, 30);
}

// Independent oracle for crunchPathGain; t is the GLOBAL segment parameter
// in [0,1], and the crossing split keeps that parameterisation (each part is
// integrated over its own t interval).
double oraclePathGain(double x0, double k0, double x1, double k1) {
	auto part = [&](double ta, double tb, int sign) {
		auto f = [&](double t) {
			double x = x0 + t*(x1 - x0);
			double k = k0 + t*(k1 - k0);
			return gReferenceG(x, k, sign);
		};
		return adaptiveIntegral(f, ta, tb);
	};
	bool crosses = (x0 < 0.0 && x1 > 0.0) || (x0 > 0.0 && x1 < 0.0);
	if (crosses) {
		double tStar = -x0/(x1 - x0);
		return part(0.0, tStar, x0 < 0.0 ? -1 : +1)
		     + part(tStar, 1.0, x1 < 0.0 ? -1 : +1);
	}
	int sign = (x0 + x1 < 0.0) ? -1 : +1;
	return part(0.0, 1.0, sign);
}

struct Rng {
	std::uint64_t state = 0x9e3779b97f4a7c15ULL;
	double uniform() {
		std::uint64_t x = state;
		x ^= x << 13; x ^= x >> 7; x ^= x << 17;
		state = x;
		return static_cast<double>(x >> 11)*(1.0/9007199254740992.0);
	}
	double range(double lo, double hi) { return lo + (hi - lo)*uniform(); }
};

using Audio = std::vector<std::vector<double>>;

Audio makeFixtureInput(std::size_t frames, int channels) {
	Audio in(static_cast<std::size_t>(channels), std::vector<double>(frames, 0.0));
	for (std::size_t i = 0; i < frames; ++i)
		for (int c = 0; c < channels; ++c)
			in[static_cast<std::size_t>(c)][i] = fixture::input(static_cast<std::size_t>(c), i);
	return in;
}

void configureFixtureFx(CrunchDouble &fx, std::size_t maxBlock, int channels) {
	fixture::settings(fx);
	if (!fx.configure(48000.0, maxBlock, static_cast<std::size_t>(channels))) {
		std::fprintf(stderr, "fx.configure failed\n");
		std::abort();
	}
}

bool setCurvesOrDie(CrunchDouble &fx, const std::vector<CrunchCurvePoint> &d,
                     const std::vector<CrunchCurvePoint> &k) {
	if (!setCrunchCurves(fx, d, k)) {
		std::fprintf(stderr, "setCrunchCurves rejected valid curves\n");
		return false;
	}
	return true;
}

// Renders planar audio through the curve API using the given cyclic chunk
// sizes (empty => one block).  Mirrors the fixed consumer's call pattern.
Audio renderCurveChunks(CrunchDouble &fx, const Audio &in, std::size_t frames,
                        int channels, const std::vector<std::size_t> &sizes,
                        bool probeEmpty = true) {
	Audio out(static_cast<std::size_t>(channels), std::vector<double>(frames, 0.0));
	std::vector<const double *> ap(static_cast<std::size_t>(channels));
	std::vector<double *> bp(static_cast<std::size_t>(channels));
	std::size_t pos = 0;
	std::size_t turn = 0;
	while (pos < frames) {
		std::size_t n = sizes.empty() ? frames - pos
		                              : std::min(sizes[turn++ % sizes.size()], frames - pos);
		for (int c = 0; c < channels; ++c) {
			ap[static_cast<std::size_t>(c)] = in[static_cast<std::size_t>(c)].data() + pos;
			bp[static_cast<std::size_t>(c)] = out[static_cast<std::size_t>(c)].data() + pos;
		}
		if (probeEmpty) processCrunchCurves(fx, ap.data(), bp.data(), 0);
		processCrunchCurves(fx, ap.data(), bp.data(), n);
		pos += n;
	}
	return out;
}

double maxAbsDiff(const Audio &a, const Audio &b) {
	double m = 0.0;
	for (std::size_t c = 0; c < a.size(); ++c)
		for (std::size_t i = 0; i < a[c].size(); ++i)
			m = std::max(m, std::fabs(a[c][i] - b[c][i]));
	return m;
}
double maxAbsChannel(const Audio &a, std::size_t c) {
	double m = 0.0;
	for (double v : a[c]) m = std::max(m, std::fabs(v));
	return m;
}
double audioEnergy(const Audio &a) {
	double e = 0.0;
	for (const auto &ch : a) for (double v : ch) e += v*v;
	return e;
}
double l1Difference(const Audio &a, const Audio &b) {
	double d = 0.0;
	for (std::size_t c = 0; c < a.size(); ++c)
		for (std::size_t i = 0; i < a[c].size(); ++i)
			d += std::fabs(a[c][i] - b[c][i]);
	return d;
}

std::vector<CrunchCurvePoint> alternatingFuzz(std::uint64_t frames, double lo, double hi) {
	std::vector<CrunchCurvePoint> k;
	k.reserve(static_cast<std::size_t>(frames));
	for (std::uint64_t f = 0; f < frames; ++f)
		k.push_back({f, (f & 1ULL) ? hi : lo});
	return k;
}

} // namespace

// ---------------------------------------------------------------------------
// Group: adaa
// ---------------------------------------------------------------------------
static int case_adaa_quadrature() {
	static const double rows[][4] = {
		{1, 0, 1, 1}, {-1, 0.1, -1, 0.9}, {-2, 0.1, 3, 0.95},
		{0.7, 0.9, -0.3, 0.2}, {1, 0, 1 + 1e-12, 1}, {-1, 1, -1 - 1e-12, 0},
		{0, 0, 0, 1}, {0, 0.7, 1e-12, 0.1}, {-1e-12, 0.1, 0, 0.8},
		// extra crossing / zero conventions
		{-1, 0, 1, 0}, {0, 1, 0, 1}, {0, 0, 1e-12, 1},
		{-1e-9, 0.5, 1e-9, 0.5}, {3, 1, -3, 0}, {-0.0, 0.25, 0.0, 0.75}
	};
	double maxErr = 0.0;
	for (const auto &r : rows) {
		double y = crunchPathGain(r[0], r[1], r[2], r[3]);
		double ref = oraclePathGain(r[0], r[1], r[2], r[3]);
		TASK_CHECK(std::isfinite(y));
		double err = std::fabs(y - ref);
		maxErr = std::max(maxErr, err);
		TASK_CHECK(err <= 1e-9);
	}

	Rng rng;
	for (int trial = 0; trial < 1500; ++trial) {
		double x0, x1, k0, k1;
		int kind = trial % 5;
		if (kind == 0) { // generic
			x0 = rng.range(-4, 4); x1 = rng.range(-4, 4);
			k0 = rng.uniform(); k1 = rng.uniform();
		} else if (kind == 1) { // near-coincident x endpoints
			double base = rng.range(-2.5, 2.5);
			double delta = rng.uniform() < 0.5 ? 0.0
			             : std::pow(10.0, rng.range(-12.0, -4.0));
			x0 = base; x1 = base + (rng.uniform() < 0.5 ? -delta : delta);
			k0 = rng.uniform(); k1 = rng.uniform();
		} else if (kind == 2) { // sign crossing
			x0 = -rng.range(1e-12, 3.0); x1 = rng.range(1e-12, 3.0);
			if (trial & 1) std::swap(x0, x1);
			k0 = rng.uniform(); k1 = rng.uniform();
		} else if (kind == 3) { // endpoint exactly at zero
			x0 = (trial & 1) ? 0.0 : rng.range(-3, 3);
			x1 = (x0 == 0.0) ? rng.range(-3, 3) : 0.0;
			k0 = rng.uniform(); k1 = rng.uniform();
		} else { // constant x, fast k
			x0 = x1 = rng.range(-3, 3);
			k0 = 0.0; k1 = 1.0;
		}
		double y = crunchPathGain(x0, k0, x1, k1);
		double ref = oraclePathGain(x0, k0, x1, k1);
		TASK_CHECK(std::isfinite(y));
		double err = std::fabs(y - ref);
		maxErr = std::max(maxErr, err);
		TASK_CHECK(err <= 1e-9);
	}
	std::printf("ADAAPATH cases=1515 max_quadrature_error=%.12g\n", maxErr);
	TASK_CHECK(maxErr <= 1e-9);
	return 0;
}

static int case_adaa_analytic_identities() {
	// x identically zero: G = 1 + k - k^2 exactly integrated over linear k.
	TASK_CHECK(std::fabs(crunchPathGain(0, 0, 0, 1) - 7.0/6.0) <= 1e-12);
	TASK_CHECK(std::fabs(crunchPathGain(0, 1, 0, 1) - 1.0) <= 1e-12);
	// k identically zero reduces to the integral of 1/sqrt(1+x^2).
	TASK_CHECK(std::fabs(crunchPathGain(0, 0, 1, 0) - std::asinh(1.0)) <= 1e-12);
	TASK_CHECK(std::fabs(crunchPathGain(-1, 0, 0, 0) - std::asinh(1.0)) <= 1e-12);
	// Crossing with k=0: the sign term vanishes, so the full path integral is
	// asinh(1) for x from -1 to +1 over t in [0,1].
	TASK_CHECK(std::fabs(crunchPathGain(-1, 0, 1, 0) - std::asinh(1.0)) <= 1e-12);
	// Symmetry: swapping the segment endpoints and reversing the parameter
	// direction must give the same mean.
	double a = crunchPathGain(-2.0, 0.2, 3.0, 0.9);
	double b = crunchPathGain(3.0, 0.9, -2.0, 0.2);
	TASK_CHECK(std::fabs(a - b) <= 1e-12);
	// Determinism / finiteness on adversarial values.
	for (int i = 0; i < 200; ++i) {
		double v = crunchPathGain(1e-12, 0.999, -1e-12, 0.001);
		TASK_CHECK(std::isfinite(v));
	}
	return 0;
}

// ---------------------------------------------------------------------------
// Group: curves
// ---------------------------------------------------------------------------
static int case_curves_validation_and_replacement() {
	constexpr std::size_t N = 256;
	CrunchDouble fx(false);
	configureFixtureFx(fx, N, 2);
	std::vector<CrunchCurvePoint> d = {{0, 1.2}, {100, 3.0}, {255, 2.0}};
	std::vector<CrunchCurvePoint> k = {{0, 0.2}, {100, 0.9}, {255, 0.5}};
	TASK_CHECK(setCurvesOrDie(fx, d, k));
	TASK_CHECK(crunchCurveFrame(fx) == 0);

	Audio in1 = makeFixtureInput(N, 2);
	// Use deterministic distinct waveforms per channel.
	for (std::size_t i = 0; i < N; ++i) {
		in1[0][i] = 0.3*std::sin(i*0.11) + 0.08*std::cos(i*0.037);
		in1[1][i] = 0.25*std::sin(i*0.073 + 1.0);
	}
	Audio outFirst = renderCurveChunks(fx, in1, N, 2, {37});
	TASK_CHECK(crunchCurveFrame(fx) == N);

	Audio snapshot = outFirst; // not strictly needed, keeps the first render

	// Invalid sets must all fail and leave the live state untouched.
	std::vector<CrunchCurvePoint> empty;
	TASK_CHECK(!setCrunchCurves(fx, empty, k));
	TASK_CHECK(!setCrunchCurves(fx, d, empty));
	TASK_CHECK(!setCrunchCurves(fx, {{0, std::numeric_limits<double>::infinity()}}, k));
	TASK_CHECK(!setCrunchCurves(fx, {{0, std::nan("")}}, k));
	TASK_CHECK(!setCrunchCurves(fx, {{0, 0.0}}, k));        // drive must be positive
	TASK_CHECK(!setCrunchCurves(fx, {{0, -1.0}}, k));
	TASK_CHECK(!setCrunchCurves(fx, d, {{0, -0.01}}));     // fuzz below 0
	TASK_CHECK(!setCrunchCurves(fx, d, {{0, 1.01}}));      // fuzz above 1
	TASK_CHECK(!setCrunchCurves(fx, d, {{5, 0.2}, {5, 0.3}})); // equal frames
	TASK_CHECK(!setCrunchCurves(fx, d, {{5, 0.2}, {3, 0.3}})); // decreasing frames
	TASK_CHECK(!setCrunchCurves(fx, {{10, 1.0}, {0, 2.0}}, k)); // drive frames decreasing
	TASK_CHECK(crunchCurveFrame(fx) == N); // clock preserved after rejected sets

	// Continue the SAME timeline for another N frames (curves hold at their
	// last keyframe past frame 255).  Compare against a reference fx that ran
	// the whole 2N timeline continuously with the same chunk pattern.
	Audio in2(2, std::vector<double>(N));
	for (std::size_t i = 0; i < N; ++i) {
		in2[0][i] = 0.3*std::sin((N + i)*0.11) + 0.08*std::cos((N + i)*0.037);
		in2[1][i] = 0.25*std::sin((N + i)*0.073 + 1.0);
	}
	Audio outCont = renderCurveChunks(fx, in2, N, 2, {37});

	CrunchDouble ref(false);
	configureFixtureFx(ref, 2*N, 2);
	TASK_CHECK(setCurvesOrDie(ref, d, k));
	Audio inFull(2, std::vector<double>(2*N));
	for (std::size_t c = 0; c < 2; ++c)
		for (std::size_t i = 0; i < N; ++i) {
			inFull[c][i] = in1[c][i];
			inFull[c][N + i] = in2[c][i];
		}
	Audio outRef = renderCurveChunks(ref, inFull, 2*N, 2, {37});
	double preserveErr = 0.0;
	for (std::size_t c = 0; c < 2; ++c)
		for (std::size_t i = 0; i < N; ++i)
			preserveErr = std::max(preserveErr, std::fabs(outCont[c][i] - outRef[c][N + i]));
	std::printf("CURVE_REPLACE state_preservation_error=%.3g\n", preserveErr);
	TASK_CHECK(preserveErr <= 1e-12);
	TASK_CHECK(crunchCurveFrame(fx) == 2*N);

	// A successful re-set restarts clock and sound state at frame zero;
	// replaying the first N frames reproduces the first render.
	TASK_CHECK(setCurvesOrDie(fx, d, k));
	TASK_CHECK(crunchCurveFrame(fx) == 0);
	Audio outRestart = renderCurveChunks(fx, in1, N, 2, {37});
	double restartErr = maxAbsDiff(outFirst, outRestart);
	std::printf("CURVE_RESET_SET replay_error=%.3g\n", restartErr);
	TASK_CHECK(restartErr <= 1e-12);
	(void)snapshot;
	return 0;
}

static int case_curves_interpolation_coordinates() {
	CrunchDouble fx(false);
	configureFixtureFx(fx, 64, 1);
	std::vector<CrunchCurvePoint> d = {{0, 1.0}, {10, 3.0}};
	std::vector<CrunchCurvePoint> k = {{2, 0.0}, {4, 1.0}};
	TASK_CHECK(setCurvesOrDie(fx, d, k));

	using RT = CrunchSTFX<stfx::LibraryEffectBase<double>>::CurveRuntime;
	const auto &dk = fx.curve.drive;
	const auto &kk = fx.curve.fuzz;
	TASK_CHECK(dk.size() == 2 && kk.size() == 2);
	// Drive: linear between absolute frames, hold beyond endpoints.
	TASK_CHECK(std::fabs(RT::interpolate(dk, -3.0) - 1.0) <= 1e-15);
	TASK_CHECK(std::fabs(RT::interpolate(dk, 0.0) - 1.0) <= 1e-15);
	TASK_CHECK(std::fabs(RT::interpolate(dk, 5.0) - 2.0) <= 1e-15);
	TASK_CHECK(std::fabs(RT::interpolate(dk, 5.5) - 2.1) <= 1e-12);
	TASK_CHECK(std::fabs(RT::interpolate(dk, 10.0) - 3.0) <= 1e-15);
	TASK_CHECK(std::fabs(RT::interpolate(dk, 42.0) - 3.0) <= 1e-15);
	// Fuzz: first keyframe is at frame 2, so coordinates 0..2 hold 0.
	TASK_CHECK(std::fabs(RT::interpolate(kk, 0.0) - 0.0) <= 1e-15);
	TASK_CHECK(std::fabs(RT::interpolate(kk, 1.0) - 0.0) <= 1e-15);
	TASK_CHECK(std::fabs(RT::interpolate(kk, 2.0) - 0.0) <= 1e-15);
	TASK_CHECK(std::fabs(RT::interpolate(kk, 3.0) - 0.5) <= 1e-15);
	TASK_CHECK(std::fabs(RT::interpolate(kk, 3.5) - 0.75) <= 1e-15);
	TASK_CHECK(std::fabs(RT::interpolate(kk, 4.0) - 1.0) <= 1e-15);
	TASK_CHECK(std::fabs(RT::interpolate(kk, 99.0) - 1.0) <= 1e-15);
	// Single-point curves hold the same value at every coordinate.
	using Key = CrunchSTFX<stfx::LibraryEffectBase<double>>::CurveKey;
	std::vector<Key> single = {{7, 0.42}};
	TASK_CHECK(std::fabs(RT::interpolate(single, 0.0) - 0.42) <= 1e-15);
	TASK_CHECK(std::fabs(RT::interpolate(single, 7.0) - 0.42) <= 1e-15);
	TASK_CHECK(std::fabs(RT::interpolate(single, 1e6) - 0.42) <= 1e-15);
	return 0;
}

static int case_curves_clock_and_empty_blocks() {
	constexpr std::size_t N = 64;
	CrunchDouble fx(false);
	configureFixtureFx(fx, N, 2);
	TASK_CHECK(setCurvesOrDie(fx, fixture::drive(), fixture::fuzz()));
	Audio in = makeFixtureInput(N, 2);
	Audio out(2, std::vector<double>(N, 0.0));
	std::vector<const double *> ap(2);
	std::vector<double *> bp(2);
	for (int c = 0; c < 2; ++c) {
		ap[c] = in[c].data();
		bp[c] = out[c].data();
	}
	TASK_CHECK(crunchCurveFrame(fx) == 0);
	processCrunchCurves(fx, ap.data(), bp.data(), 0);
	TASK_CHECK(crunchCurveFrame(fx) == 0); // empty does not advance
	processCrunchCurves(fx, ap.data(), bp.data(), 1);
	TASK_CHECK(crunchCurveFrame(fx) == 1);
	processCrunchCurves(fx, ap.data() + 0, bp.data(), 0);
	TASK_CHECK(crunchCurveFrame(fx) == 1);
	// Process the remaining 63 frames from the same buffers (pointers stay at
	// base; the clock is absolute, so the next block starts at frame 1 and the
	// caller is expected to advance pointers -- here we pass offset pointers).
	ap[0] = in[0].data() + 1; ap[1] = in[1].data() + 1;
	bp[0] = out[0].data() + 1; bp[1] = out[1].data() + 1;
	processCrunchCurves(fx, ap.data(), bp.data(), 63);
	TASK_CHECK(crunchCurveFrame(fx) == N);
	for (int c = 0; c < 2; ++c)
		for (std::size_t i = 0; i < N; ++i)
			TASK_CHECK(std::isfinite(out[c][i]));
	return 0;
}

static int case_curves_no_allocation_in_processing() {
	constexpr std::size_t N = 512;
	constexpr int CH = 3;
	CrunchDouble fx(false);
	configureFixtureFx(fx, N, CH);
	std::vector<CrunchCurvePoint> d = fixture::drive();
	std::vector<CrunchCurvePoint> k = fixture::fuzz();

	// Sanity check that the instrumentation actually counts preparation alloc.
	g_newCalls.store(0);
	g_countAlloc.store(true);
	TASK_CHECK(setCrunchCurves(fx, d, k));
	g_countAlloc.store(false);
	unsigned long setupAllocs = g_newCalls.load();
	std::printf("CURVE_ALLOC setup_new_calls=%lu\n", setupAllocs);
	TASK_CHECK(setupAllocs > 0);

	Audio in = makeFixtureInput(N, CH);
	Audio out(CH, std::vector<double>(N, 0.0));
	std::vector<const double *> ap(CH);
	std::vector<double *> bp(CH);
	for (int c = 0; c < CH; ++c) {
		ap[c] = in[c].data();
		bp[c] = out[c].data();
	}
	const std::vector<std::size_t> sizes = {1, 1, 7, 13, 2, 29, 3};
	std::size_t pos = 0, turn = 0;
	g_newCalls.store(0);
	g_countAlloc.store(true);
	while (pos < N) {
		std::size_t n = std::min(sizes[turn++ % sizes.size()], N - pos);
		for (int c = 0; c < CH; ++c) {
			ap[c] = in[static_cast<std::size_t>(c)].data() + pos;
			bp[c] = out[static_cast<std::size_t>(c)].data() + pos;
		}
		processCrunchCurves(fx, ap.data(), bp.data(), 0); // empty
		processCrunchCurves(fx, ap.data(), bp.data(), n);
		pos += n;
	}
	g_countAlloc.store(false);
	unsigned long processAllocs = g_newCalls.load();
	std::printf("CURVE_ALLOC processing_new_calls=%lu (frames=%zu)\n", processAllocs, N);
	TASK_CHECK(processAllocs == 0);
	TASK_CHECK(crunchCurveFrame(fx) == N);
	// Fixture channel 2 is the silent isolation channel; the two driven
	// channels must carry real synthetic energy.
	TASK_CHECK(maxAbsChannel(out, 0) > 0.0);
	TASK_CHECK(maxAbsChannel(out, 1) > 0.0);
	TASK_CHECK(maxAbsChannel(out, 2) <= 1e-12);
	return 0;
}

// ---------------------------------------------------------------------------
// Group: streaming
// ---------------------------------------------------------------------------
static int case_streaming_fixture_chunk_consistency() {
	constexpr std::size_t N = fixture::frames;
	constexpr int CH = fixture::channels;
	Audio in = makeFixtureInput(N, CH);

	CrunchDouble fxWhole(false); configureFixtureFx(fxWhole, N, CH);
	TASK_CHECK(setCurvesOrDie(fxWhole, fixture::drive(), fixture::fuzz()));
	Audio whole = renderCurveChunks(fxWhole, in, N, CH, {});

	CrunchDouble fxOne(false); configureFixtureFx(fxOne, N, CH);
	TASK_CHECK(setCurvesOrDie(fxOne, fixture::drive(), fixture::fuzz()));
	Audio one = renderCurveChunks(fxOne, in, N, CH, {1});

	CrunchDouble fxIrreg(false); configureFixtureFx(fxIrreg, N, CH);
	TASK_CHECK(setCurvesOrDie(fxIrreg, fixture::drive(), fixture::fuzz()));
	const std::vector<std::size_t> irreg = {1, 17, 63, 2, 251, 11};
	Audio irregOut = renderCurveChunks(fxIrreg, in, N, CH, irreg);

	CrunchDouble fxHold(false); configureFixtureFx(fxHold, N, CH);
	std::vector<CrunchCurvePoint> holdD = {{0, 1.1}};
	std::vector<CrunchCurvePoint> holdK = {{0, 0.1}};
	TASK_CHECK(setCurvesOrDie(fxHold, holdD, holdK));
	Audio hold = renderCurveChunks(fxHold, in, N, CH, irreg);

	double errOne = maxAbsDiff(whole, one);
	double errIrreg = maxAbsDiff(whole, irregOut);
	double dynDiff = l1Difference(whole, hold);
	double energy = audioEnergy(whole);
	std::printf("STREAM_FIXTURE energy=%.12g err_whole_vs_1frame=%.3g err_whole_vs_irregular=%.3g dynamic_l1=%.12g\n",
	            energy, errOne, errIrreg, dynDiff);
	TASK_CHECK(errOne <= 1e-9);
	TASK_CHECK(errIrreg <= 1e-9);
	TASK_CHECK(energy > 1e-6 && energy < 1e8);
	TASK_CHECK(dynDiff > 1e-5); // the dynamic curves must actually change the result

	// Same input waveform on channels 0 and 1 -> identical processed PCM.
	double stereoErr = 0.0;
	for (std::size_t i = 0; i < N; ++i)
		stereoErr = std::max(stereoErr, std::fabs(whole[0][i] - whole[1][i]));
	std::printf("STREAM_FIXTURE identical_input_channel_error=%.3g silent_channel_peak=%.3g\n",
	            stereoErr, maxAbsChannel(whole, 2));
	TASK_CHECK(stereoErr <= 1e-12);
	TASK_CHECK(maxAbsChannel(whole, 2) <= 1e-12);

	// Reset replay of the irregular render must reproduce it exactly-ish.
	fxIrreg.reset();
	TASK_CHECK(crunchCurveFrame(fxIrreg) == 0);
	Audio replay = renderCurveChunks(fxIrreg, in, N, CH, irreg);
	double replayErr = maxAbsDiff(irregOut, replay);
	std::printf("STREAM_FIXTURE reset_replay_error=%.3g\n", replayErr);
	TASK_CHECK(replayErr <= 1e-9);
	return 0;
}

static int case_streaming_zero_cross_fast_fuzz() {
	constexpr std::size_t N = 1024;
	constexpr int CH = 2;
	Audio in(CH, std::vector<double>(N));
	for (std::size_t i = 0; i < N; ++i) {
		in[0][i] = 0.5*std::sin(static_cast<double>(i)*0.83) + 0.15*std::cos(static_cast<double>(i)*0.21);
		in[1][i] = 0.4*std::sin(static_cast<double>(i)*0.37 + 1.3) + 0.1*std::cos(static_cast<double>(i)*0.9);
	}
	std::vector<CrunchCurvePoint> d = {{0, 1.5}, {128, 4.5}, {300, 0.8},
	                                  {512, 5.5}, {700, 2.0}, {N - 1, 3.5}};
	std::vector<CrunchCurvePoint> k = alternatingFuzz(N, 0.05, 0.95);

	CrunchDouble fxWhole(false); configureFixtureFx(fxWhole, N, CH);
	TASK_CHECK(setCurvesOrDie(fxWhole, d, k));
	Audio whole = renderCurveChunks(fxWhole, in, N, CH, {});

	CrunchDouble fxOne(false); configureFixtureFx(fxOne, N, CH);
	TASK_CHECK(setCurvesOrDie(fxOne, d, k));
	Audio one = renderCurveChunks(fxOne, in, N, CH, {1});

	CrunchDouble fxIrreg(false); configureFixtureFx(fxIrreg, N, CH);
	TASK_CHECK(setCurvesOrDie(fxIrreg, d, k));
	Audio irreg = renderCurveChunks(fxIrreg, in, N, CH, {3, 1, 4, 1, 5, 9, 2, 6, 5, 3, 5, 8});

	CrunchDouble fxAlt(false); configureFixtureFx(fxAlt, N, CH);
	TASK_CHECK(setCurvesOrDie(fxAlt, d, alternatingFuzz(N, 0.5, 0.5)));
	Audio constFuzz = renderCurveChunks(fxAlt, in, N, CH, {});

	double e1 = maxAbsDiff(whole, one);
	double e2 = maxAbsDiff(whole, irreg);
	double dynamic = l1Difference(whole, constFuzz);
	double energy = audioEnergy(whole);
	for (const auto &ch : whole) for (double v : ch) TASK_CHECK(std::isfinite(v));
	std::printf("STREAM_ZEROCROSS energy=%.12g err_1frame=%.3g err_irregular=%.3g fuzz_curve_l1=%.12g\n",
	            energy, e1, e2, dynamic);
	TASK_CHECK(e1 <= 1e-9);
	TASK_CHECK(e2 <= 1e-9);
	TASK_CHECK(energy > 1e-3);
	TASK_CHECK(dynamic > 1e-3); // fast fuzz variation must be audible in the chain
	return 0;
}

static int case_streaming_near_coincident_endpoints() {
	constexpr std::size_t N = 512;
	constexpr int CH = 2;
	Audio in(CH, std::vector<double>(N));
	for (std::size_t i = 0; i < N; ++i) {
		double tiny = 1e-9*((i & 1ULL) ? 1.0 : -1.0) + 1e-10*std::sin(static_cast<double>(i)*3.1);
		in[0][i] = 0.35*std::sin(static_cast<double>(i)*0.07) + tiny;
		in[1][i] = 0.28*std::cos(static_cast<double>(i)*0.05) + tiny*0.5;
	}
	std::vector<CrunchCurvePoint> d = {{0, 2.0}, {128, 4.0}, {256, 1.0}, {511, 3.0}};
	std::vector<CrunchCurvePoint> k = alternatingFuzz(N, 0.1, 0.9);

	CrunchDouble fxWhole(false); configureFixtureFx(fxWhole, N, CH);
	TASK_CHECK(setCurvesOrDie(fxWhole, d, k));
	Audio whole = renderCurveChunks(fxWhole, in, N, CH, {});

	CrunchDouble fxChunks(false); configureFixtureFx(fxChunks, N, CH);
	TASK_CHECK(setCurvesOrDie(fxChunks, d, k));
	Audio chunks = renderCurveChunks(fxChunks, in, N, CH, {1, 2, 1, 13, 1, 7});

	double err = maxAbsDiff(whole, chunks);
	double peak = 0.0;
	for (const auto &ch : whole) for (double v : ch) { TASK_CHECK(std::isfinite(v)); peak = std::max(peak, std::fabs(v)); }
	std::printf("STREAM_NEARCOINCIDENT chunk_error=%.3g output_peak=%.12g\n", err, peak);
	TASK_CHECK(err <= 1e-9);
	TASK_CHECK(peak > 1e-4);
	return 0;
}

static int case_streaming_channel_independence() {
	constexpr std::size_t N = 1024;
	Audio in3(3, std::vector<double>(N));
	for (std::size_t i = 0; i < N; ++i) {
		in3[0][i] = 0.4*std::sin(static_cast<double>(i)*0.17) + 0.1*std::cos(static_cast<double>(i)*0.043);
		in3[1][i] = 0.35*std::sin(static_cast<double>(i)*0.091 + 2.0);
		in3[2][i] = 0.0; // silent channel
	}
	std::vector<CrunchCurvePoint> d = fixture::drive();
	std::vector<CrunchCurvePoint> k = fixture::fuzz();
	const std::vector<std::size_t> sizes = {5, 1, 19, 3, 77, 2, 13};

	CrunchDouble fx3(false); configureFixtureFx(fx3, N, 3);
	TASK_CHECK(setCurvesOrDie(fx3, d, k));
	Audio out3 = renderCurveChunks(fx3, in3, N, 3, sizes);

	// Reference: same signal A alone through a 1-channel instance.
	Audio in1(1, in3[0]);
	CrunchDouble fx1(false); configureFixtureFx(fx1, N, 1);
	TASK_CHECK(setCurvesOrDie(fx1, d, k));
	Audio out1 = renderCurveChunks(fx1, in1, N, 1, sizes);

	double crossErr = 0.0;
	for (std::size_t i = 0; i < N; ++i)
		crossErr = std::max(crossErr, std::fabs(out3[0][i] - out1[0][i]));
	double distinct = 0.0;
	for (std::size_t i = 0; i < N; ++i) distinct = std::max(distinct, std::fabs(out3[0][i] - out3[1][i]));
	double silentPeak = maxAbsChannel(out3, 2);
	std::printf("STREAM_CHANNELS ch0_vs_1ch=%.3g ch0_vs_ch1=%.6g silent_peak=%.3g\n",
	            crossErr, distinct, silentPeak);
	TASK_CHECK(crossErr <= 1e-9);   // adding other channels does not perturb ch0
	TASK_CHECK(distinct > 0.01);    // different inputs stay different (no cross-talk merge)
	TASK_CHECK(silentPeak <= 1e-12); // silent channel stays silent
	return 0;
}

static int case_streaming_reset_replay_custom() {
	constexpr std::size_t N = 768;
	constexpr int CH = 2;
	Audio in(CH, std::vector<double>(N));
	for (std::size_t i = 0; i < N; ++i) {
		in[0][i] = 0.45*std::sin(static_cast<double>(i)*0.61);
		in[1][i] = 0.3*std::cos(static_cast<double>(i)*0.23 + 0.7);
	}
	std::vector<CrunchCurvePoint> d = {{0, 1.0}, {64, 5.0}, {200, 0.5}, {400, 4.0}, {N-1, 2.5}};
	std::vector<CrunchCurvePoint> k = alternatingFuzz(N, 0.0, 1.0);
	const std::vector<std::size_t> sizes = {1, 3, 17, 2, 63, 5, 31};

	CrunchDouble fx(false); configureFixtureFx(fx, N, CH);
	TASK_CHECK(setCurvesOrDie(fx, d, k));
	Audio first = renderCurveChunks(fx, in, N, CH, sizes);

	fx.reset();
	TASK_CHECK(crunchCurveFrame(fx) == 0);
	Audio replayChunks = renderCurveChunks(fx, in, N, CH, sizes);
	double replayErr = maxAbsDiff(first, replayChunks);

	// A fresh whole-block render with the same prepared curves is the other
	// reference for the restarted timeline.
	CrunchDouble fxFresh(false); configureFixtureFx(fxFresh, N, CH);
	TASK_CHECK(setCurvesOrDie(fxFresh, d, k));
	Audio whole = renderCurveChunks(fxFresh, in, N, CH, {});
	double resetVsWhole = maxAbsDiff(replayChunks, whole);
	double energy = audioEnergy(first);
	std::printf("STREAM_RESET_CUSTOM replay_err=%.3g reset_irregular_vs_whole=%.3g energy=%.12g\n",
	            replayErr, resetVsWhole, energy);
	TASK_CHECK(replayErr <= 1e-9);
	TASK_CHECK(resetVsWhole <= 1e-9);
	TASK_CHECK(energy > 1e-3);
	return 0;
}

// ---------------------------------------------------------------------------
// Group: legacy (original non-curve API must keep working unchanged)
// ---------------------------------------------------------------------------
static int case_legacy_plain_process_chunk_invariance() {
	constexpr int N = 2048;
	constexpr int CH = 3;
	Audio in(CH, std::vector<double>(N));
	for (int i = 0; i < N; ++i) {
		double v = 0.2*std::sin(static_cast<double>(i)*0.137) + 0.11*std::cos(static_cast<double>(i)*0.031);
		in[0][i] = v;
		in[1][i] = v;
		in[2][i] = 0.0;
	}
	auto run = [&](bool chunked) {
		CrunchDouble fx(false);
		fx.drive = 3.0; fx.fuzz = 0.3; fx.toneHz = 3000.0; fx.cutHz = 60.0; fx.outGain = 0.8;
		if (!fx.configure(48000.0, N, CH)) { std::fprintf(stderr, "legacy configure failed\n"); std::abort(); }
		Audio out(CH, std::vector<double>(N, 0.0));
		std::vector<const double *> a(CH);
		std::vector<double *> b(CH);
		for (int c = 0; c < CH; ++c) { a[c] = in[c].data(); b[c] = out[c].data(); }
		if (!chunked) {
			fx.process(a.data(), b.data(), N);
		} else {
			int sizes[] = {1, 17, 63, 2, 251, 11};
			int pos = 0, turn = 0;
			while (pos < N) {
				int n = std::min(sizes[turn++ % 6], N - pos);
				for (int c = 0; c < CH; ++c) {
					a[c] = in[c].data() + pos;
					b[c] = out[c].data() + pos;
				}
				fx.process(a.data(), b.data(), static_cast<std::size_t>(n));
				pos += n;
			}
		}
		return out;
	};
	Audio whole = run(false);
	Audio chunks = run(true);
	double err = maxAbsDiff(whole, chunks);
	double stereo = 0.0;
	for (int i = 0; i < N; ++i)
		stereo = std::max(stereo, std::fabs(whole[0][i] - whole[1][i]));
	double silent = maxAbsChannel(whole, 2);
	double e = audioEnergy(whole);
	std::printf("LEGACY_PLAIN energy=%.12g split_error=%.3g stereo_error=%.3g silent=%.3g\n",
	            e, err, stereo, silent);
	TASK_CHECK(std::isfinite(e) && e > 1.0 && e < 10000.0);
	TASK_CHECK(err <= 1e-9);
	TASK_CHECK(stereo <= 1e-12);
	TASK_CHECK(silent <= 1e-12);
	return 0;
}

static int case_legacy_autogain_path() {
	constexpr int N = 1024;
	constexpr int CH = 2;
	Audio in(CH, std::vector<double>(N));
	for (int i = 0; i < N; ++i) {
		in[0][i] = 0.2*std::sin(static_cast<double>(i)*0.137) + 0.11*std::cos(static_cast<double>(i)*0.031);
		in[1][i] = 0.15*std::sin(static_cast<double>(i)*0.05);
	}
	auto run = [&](bool chunked) {
		CrunchDouble fx(true); // autoGain enabled exercises the original branch
		fx.drive = 3.0; fx.fuzz = 0.3; fx.toneHz = 3000.0; fx.cutHz = 60.0; fx.outGain = 0.8;
		if (!fx.configure(48000.0, N, CH)) { std::fprintf(stderr, "legacy autogain configure failed\n"); std::abort(); }
		Audio out(CH, std::vector<double>(N, 0.0));
		std::vector<const double *> a(CH);
		std::vector<double *> b(CH);
		for (int c = 0; c < CH; ++c) { a[c] = in[c].data(); b[c] = out[c].data(); }
		if (!chunked) fx.process(a.data(), b.data(), N);
		else {
			int sizes[] = {2, 31, 7, 64, 3, 19};
			int pos = 0, turn = 0;
			while (pos < N) {
				int n = std::min(sizes[turn++ % 6], N - pos);
				for (int c = 0; c < CH; ++c) {
					a[c] = in[c].data() + pos;
					b[c] = out[c].data() + pos;
				}
				fx.process(a.data(), b.data(), static_cast<std::size_t>(n));
				pos += n;
			}
		}
		return out;
	};
	Audio whole = run(false);
	Audio chunks = run(true);
	double err = maxAbsDiff(whole, chunks);
	double e = audioEnergy(whole);
	for (const auto &ch : whole) for (double v : ch) TASK_CHECK(std::isfinite(v));
	std::printf("LEGACY_AUTOGain energy=%.12g split_error=%.3g\n", e, err);
	TASK_CHECK(err <= 1e-9);
	TASK_CHECK(e > 0.1);
	return 0;
}

// ---------------------------------------------------------------------------
// Driver table (task_support/driver.c iterates the four fixed groups).
// ---------------------------------------------------------------------------
const struct task_case task_cases[] = {
	{"adaa", "joint_path_vs_independent_quadrature", case_adaa_quadrature},
	{"adaa", "analytic_integral_identities", case_adaa_analytic_identities},
	{"curves", "validation_rejection_and_state_preservation", case_curves_validation_and_replacement},
	{"curves", "interpolation_coordinates_and_holding", case_curves_interpolation_coordinates},
	{"curves", "shared_clock_and_empty_blocks", case_curves_clock_and_empty_blocks},
	{"curves", "processing_does_not_allocate", case_curves_no_allocation_in_processing},
	{"streaming", "fixture_whole_1frame_irregular_replay", case_streaming_fixture_chunk_consistency},
	{"streaming", "zero_crossing_with_fast_fuzz", case_streaming_zero_cross_fast_fuzz},
	{"streaming", "near_coincident_signal_endpoints", case_streaming_near_coincident_endpoints},
	{"streaming", "channel_identity_and_independence", case_streaming_channel_independence},
	{"streaming", "reset_replay_custom_curves", case_streaming_reset_replay_custom},
	{"legacy", "plain_api_chunk_invariance", case_legacy_plain_process_chunk_invariance},
	{"legacy", "autogain_api_still_works", case_legacy_autogain_path},
};
const size_t task_case_count = sizeof(task_cases)/sizeof(task_cases[0]);
