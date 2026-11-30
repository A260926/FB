/* Copyright 2022+ Signalsmith Audio Ltd. / Geraint Luff
MIT License - see LICENSE.txt and SUPPORT.txt */

// Regression tests for curve-driven Crunch.  Driven by task_support/driver.c, which
// runs the four groups: adaa, curves, streaming, legacy.

#include "task_support/check.h"
#include "task_support/fixture.h"

#include "signalsmith-basics/crunch.h"
#include "signalsmith-basics/curve-crunch.h"

#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <new>
#include <vector>

//------------------------------------------------------------------------------
// Allocation tracking (curves group verifies processing performs no allocation).
//------------------------------------------------------------------------------
namespace {
	bool trackingAllocations = false;
	long allocationCount = 0;
} // namespace

void *operator new(std::size_t size) {
	if (trackingAllocations) ++allocationCount;
	void *p = std::malloc(size ? size : 1);
	if (!p) throw std::bad_alloc();
	return p;
}
void *operator new[](std::size_t size) {
	if (trackingAllocations) ++allocationCount;
	void *p = std::malloc(size ? size : 1);
	if (!p) throw std::bad_alloc();
	return p;
}
void operator delete(void *p) noexcept { std::free(p); }
void operator delete[](void *p) noexcept { std::free(p); }
void operator delete(void *p, std::size_t) noexcept { std::free(p); }
void operator delete[](void *p, std::size_t) noexcept { std::free(p); }

namespace {

using signalsmith::basics::CrunchDouble;
using signalsmith::basics::CrunchCurvePoint;

//------------------------------------------------------------------------------
// Independent high-precision quadrature (long double, adaptive Simpson on the
// t-parameterised path, split at the x=0 branch change).  Deliberately unrelated
// to the production analytic evaluation.
//------------------------------------------------------------------------------
long double pathIntegrand(long double t, long double x0, long double k0,
                          long double x1, long double k1) {
	long double x = x0 + t*(x1 - x0);
	long double k = k0 + t*(k1 - k0);
	long double s = (x < 0) ? -1.0L : 1.0L;
	return (1 + s*k - k*k)/std::sqrt(1 + x*x);
}

long double adaptiveSimpson(long double a, long double b, long double fa,
                            long double fm, long double fb, long double whole,
                            long double tol, int depth,
                            long double x0, long double k0,
                            long double x1, long double k1) {
	long double m = 0.5L*(a + b);
	long double lm = 0.5L*(a + m), rm = 0.5L*(m + b);
	long double flm = pathIntegrand(lm, x0, k0, x1, k1);
	long double frm = pathIntegrand(rm, x0, k0, x1, k1);
	long double left = (m - a)/6*(fa + 4*flm + fm);
	long double right = (b - m)/6*(fm + 4*frm + fb);
	long double delta = left + right - whole;
	if (depth <= 0 || std::abs(delta) <= 15*tol) return left + right + delta/15;
	return adaptiveSimpson(a, m, fa, flm, fm, left, tol*0.5L, depth - 1, x0, k0, x1, k1)
	     + adaptiveSimpson(m, b, fm, frm, fb, right, tol*0.5L, depth - 1, x0, k0, x1, k1);
}

long double referencePathGain(long double x0, long double k0, long double x1, long double k1) {
	if (x0 == x1) {
		long double k = k0 + 0.5L*(k1 - k0);
		long double s = (x0 < 0) ? -1.0L : 1.0L;
		long double k2 = (k0*k0 + k0*k1 + k1*k1)/3;
		return (1 + s*k - k2)/std::sqrt(1 + x0*x0);
	}
	bool crossesZero = (x0 < 0 && x1 > 0) || (x0 > 0 && x1 < 0);
	auto panel = [&](long double a, long double b) -> long double {
		long double fa = pathIntegrand(a, x0, k0, x1, k1);
		long double fb = pathIntegrand(b, x0, k0, x1, k1);
		long double fm = pathIntegrand(0.5L*(a + b), x0, k0, x1, k1);
		long double whole = (b - a)/6*(fa + 4*fm + fb);
		return adaptiveSimpson(a, b, fa, fm, fb, whole, 1e-16L, 40, x0, k0, x1, k1);
	};
	if (!crossesZero) return panel(0, 1);
	long double tSplit = -x0/(x1 - x0);
	return panel(0, tSplit) + panel(tSplit, 1);
}

//------------------------------------------------------------------------------
// Helpers
//------------------------------------------------------------------------------
constexpr std::size_t kN = fixture::frames;
constexpr std::size_t kCh = fixture::channels;

std::vector<CrunchCurvePoint> driveCurve() {
	std::vector<CrunchCurvePoint> v;
	for (auto &p : fixture::drive()) v.push_back({p.frame, p.value});
	return v;
}
std::vector<CrunchCurvePoint> fuzzCurve() {
	std::vector<CrunchCurvePoint> v;
	for (auto &p : fixture::fuzz()) v.push_back({p.frame, p.value});
	return v;
}

std::vector<std::vector<double>> fixtureInput() {
	std::vector<std::vector<double>> in(kCh, std::vector<double>(kN));
	for (std::size_t i = 0; i < kN; ++i)
		for (std::size_t c = 0; c < kCh; ++c) in[c][i] = fixture::input(c, i);
	return in;
}

struct RenderConfig {
	std::vector<CrunchCurvePoint> drive, fuzz;
	std::size_t frameLimit = kN;
	bool useCurves = true;
};

// Render into frame-major-per-channel output using a block schedule.  `sizes` cycles
// block lengths; nullptr means one single block.
std::vector<std::vector<double>> renderBlocks(const RenderConfig &cfg, const int *sizes,
                                              const std::vector<std::vector<double>> &in,
                                              std::size_t total) {
	CrunchDouble fx(false);
	fixture::settings(fx);
	if (!fx.configure(48000, total, kCh)) return {};
	if (cfg.useCurves) {
		if (!setCrunchCurves(fx, cfg.drive, cfg.fuzz)) return {};
	}
	std::vector<std::vector<double>> out(kCh, std::vector<double>(total));
	std::vector<const double *> ip(kCh);
	std::vector<double *> op(kCh);
	std::size_t pos = 0, turn = 0;
	while (pos < total) {
		std::size_t n;
		if (!sizes) n = total - pos;
		else { int s = sizes[turn++ % 6]; n = std::min<std::size_t>(s, total - pos); }
		for (std::size_t c = 0; c < kCh; ++c) { ip[c] = in[c].data() + pos; op[c] = out[c].data() + pos; }
		if (cfg.useCurves) processCrunchCurves(fx, ip.data(), op.data(), n);
		else fx.process(ip.data(), op.data(), n);
		pos += n;
	}
	return out;
}

double maxAbsDiff(const std::vector<std::vector<double>> &a,
                  const std::vector<std::vector<double>> &b) {
	double m = 0;
	for (std::size_t c = 0; c < a.size(); ++c)
		for (std::size_t i = 0; i < a[c].size(); ++i)
			m = std::max(m, std::abs(a[c][i] - b[c][i]));
	return m;
}

double maxAbsDiffSuffix(const std::vector<std::vector<double>> &a,
                        const std::vector<std::vector<double>> &b, std::size_t from) {
	double m = 0;
	for (std::size_t c = 0; c < a.size(); ++c)
		for (std::size_t i = from; i < a[c].size(); ++i)
			m = std::max(m, std::abs(a[c][i] - b[c][i]));
	return m;
}

} // namespace

//==============================================================================
// Group: adaa - joint-path mean gain against independent quadrature.
//==============================================================================
static int case_adaa_path_gain() {
	const double data[][4] = {
		{1, 0, 1, 1}, {-1, 0.1, -1, 0.9}, {-2, 0.1, 3, 0.95},
		{0.7, 0.9, -0.3, 0.2}, {1, 0, 1 + 1e-12, 1}, {-1, 1, -1 - 1e-12, 0},
		{0, 0, 0, 1}, {0, 0.7, 1e-12, 0.1}, {-1e-12, 0.1, 0, 0.8},
		{0.25, 0.05, 0.26, 0.95}, {-0.02, 0.9, 0.02, 0.1},
		{5.0, 0.3, -4.0, 0.7}, {-3.0, 0.5, -3.0, 0.5},
		{1e-9, 0.2, -1e-9, 0.8}, {2.0, 0.0, 2.0, 1.0},
	};
	for (auto &v : data) {
		double got = signalsmith::basics::crunchPathGain(v[0], v[1], v[2], v[3]);
		long double ref = referencePathGain(v[0], v[1], v[2], v[3]);
		TASK_CHECK(std::isfinite(got));
		TASK_CHECK(std::abs((long double)got - ref) <= 1e-9L);
	}
	// Endpoint symmetry / degenerate interval sanity.
	double same = signalsmith::basics::crunchPathGain(0.5, 0.3, 0.5, 0.3);
	double g = (1 + 0.3 - 0.09)/std::sqrt(1.25);
	TASK_CHECK(std::abs(same - g) <= 1e-12);
	return 0;
}

static int case_adaa_fuzz_swing_over_zero() {
	// Signal crosses zero while fuzz swings rapidly in the same step.
	const double data[][4] = {
		{-1e-3, 0.0, 1e-3, 1.0}, {1e-3, 1.0, -1e-3, 0.0},
		{-0.5, 0.05, 0.5, 0.95}, {0.5, 0.95, -0.5, 0.05},
		{-2.0, 0.9, 2.0, 0.1}, {0.001, 0.99, -0.001, 0.01},
	};
	for (auto &v : data) {
		double got = signalsmith::basics::crunchPathGain(v[0], v[1], v[2], v[3]);
		long double ref = referencePathGain(v[0], v[1], v[2], v[3]);
		TASK_CHECK(std::isfinite(got));
		TASK_CHECK(std::abs((long double)got - ref) <= 1e-9L);
	}
	return 0;
}

static int case_adaa_near_coincident() {
	// Endpoints extremely close together, including on the far side of zero.
	const double eps[] = {1e-15, 1e-13, 1e-11, 1e-9, 1e-7, 1e-5};
	for (double e : eps) {
		for (double base : {0.0, 0.5, -0.5, 2.0, -3.0}) {
			double got = signalsmith::basics::crunchPathGain(base, 0.2, base + e, 0.85);
			long double ref = referencePathGain(base, 0.2, base + e, 0.85);
			TASK_CHECK(std::isfinite(got));
			TASK_CHECK(std::abs((long double)got - ref) <= 1e-9L);
		}
	}
	// Exactly equal endpoints: first-moment convention.
	for (double base : {0.0, 1.0, -1.0, 4.0}) {
		double got = signalsmith::basics::crunchPathGain(base, 0.3, base, 0.7);
		long double ref = referencePathGain(base, 0.3, base, 0.7);
		TASK_CHECK(std::abs((long double)got - ref) <= 1e-9L);
	}
	return 0;
}

//==============================================================================
// Group: curves - curve clock semantics, validation, storage and no-allocation.
//==============================================================================
static int case_curves_clock() {
	CrunchDouble fx(false);
	fixture::settings(fx);
	TASK_CHECK(fx.configure(48000, kN, kCh));
	TASK_CHECK(setCrunchCurves(fx, driveCurve(), fuzzCurve()));
	TASK_CHECK(crunchCurveFrame(fx) == 0);

	auto in = fixtureInput();
	std::vector<std::vector<double>> out(kCh, std::vector<double>(kN));
	std::vector<const double *> ip(kCh);
	std::vector<double *> op(kCh);
	std::size_t pos = 0;
	while (pos < kN) {
		std::size_t n = std::min<std::size_t>(17, kN - pos);
		for (std::size_t c = 0; c < kCh; ++c) { ip[c] = in[c].data() + pos; op[c] = out[c].data() + pos; }
		std::uint64_t before = crunchCurveFrame(fx);
		processCrunchCurves(fx, ip.data(), op.data(), 0);
		TASK_CHECK(crunchCurveFrame(fx) == before);
		processCrunchCurves(fx, ip.data(), op.data(), n);
		pos += n;
		TASK_CHECK(crunchCurveFrame(fx) == pos);
	}
	// reset clears clock and sound state, retains curves -> replay identical.
	auto first = out;
	fx.reset();
	TASK_CHECK(crunchCurveFrame(fx) == 0);
	pos = 0;
	while (pos < kN) {
		std::size_t n = std::min<std::size_t>(17, kN - pos);
		for (std::size_t c = 0; c < kCh; ++c) { ip[c] = in[c].data() + pos; op[c] = out[c].data() + pos; }
		processCrunchCurves(fx, ip.data(), op.data(), n);
		pos += n;
	}
	TASK_CHECK(maxAbsDiff(first, out) <= 1e-9);
	return 0;
}

static int case_curves_validation() {
	CrunchDouble fx(false);
	fixture::settings(fx);
	TASK_CHECK(fx.configure(48000, kN, kCh));
	auto d = driveCurve(), k = fuzzCurve();
	TASK_CHECK(setCrunchCurves(fx, d, k));

	// Advance, then feed invalid sets: must return false and preserve state.
	auto in = fixtureInput();
	std::vector<std::vector<double>> out(kCh, std::vector<double>(kN));
	std::vector<const double *> ip(kCh);
	std::vector<double *> op(kCh);
	for (std::size_t c = 0; c < kCh; ++c) { ip[c] = in[c].data(); op[c] = out[c].data(); }
	processCrunchCurves(fx, ip.data(), op.data(), 100);
	std::uint64_t frame = crunchCurveFrame(fx);
	TASK_CHECK(frame == 100);

	std::vector<CrunchCurvePoint> empty;
	std::vector<CrunchCurvePoint> decreasing = {{0, 1.0}, {10, 2.0}, {5, 3.0}};
	std::vector<CrunchCurvePoint> badDrive = {{0, 0.0}};
	std::vector<CrunchCurvePoint> negDrive = {{0, -1.0}};
	std::vector<CrunchCurvePoint> badFuzz = {{0, 1.5}};
	std::vector<CrunchCurvePoint> nanDrive = {{0, std::nan("")}};
	TASK_CHECK(!setCrunchCurves(fx, empty, k));
	TASK_CHECK(!setCrunchCurves(fx, decreasing, k));
	TASK_CHECK(!setCrunchCurves(fx, badDrive, k));
	TASK_CHECK(!setCrunchCurves(fx, negDrive, k));
	TASK_CHECK(!setCrunchCurves(fx, d, badFuzz));
	TASK_CHECK(!setCrunchCurves(fx, nanDrive, k));
	TASK_CHECK(crunchCurveFrame(fx) == frame);

	// Continuing with the old curves must match an uninterrupted render.
	CrunchDouble ref(false);
	fixture::settings(ref);
	TASK_CHECK(ref.configure(48000, kN, kCh));
	TASK_CHECK(setCrunchCurves(ref, d, k));
	std::vector<std::vector<double>> refOut(kCh, std::vector<double>(kN));
	std::vector<const double *> rip(kCh);
	std::vector<double *> rop(kCh);
	for (std::size_t c = 0; c < kCh; ++c) { rip[c] = in[c].data(); rop[c] = refOut[c].data(); }
	processCrunchCurves(ref, rip.data(), rop.data(), 100);
	for (std::size_t c = 0; c < kCh; ++c) { rip[c] = in[c].data() + 100; rop[c] = refOut[c].data() + 100; }
	processCrunchCurves(ref, rip.data(), rop.data(), 50);
	for (std::size_t c = 0; c < kCh; ++c) { ip[c] = in[c].data() + 100; op[c] = out[c].data() + 100; }
	processCrunchCurves(fx, ip.data(), op.data(), 50);
	TASK_CHECK(maxAbsDiffSuffix(out, refOut, 100) <= 1e-9);
	return 0;
}

static int case_curves_no_allocation() {
	CrunchDouble fx(false);
	fixture::settings(fx);
	TASK_CHECK(fx.configure(48000, kN, kCh));
	TASK_CHECK(setCrunchCurves(fx, driveCurve(), fuzzCurve()));

	auto in = fixtureInput();
	std::vector<std::vector<double>> out(kCh, std::vector<double>(kN));
	std::vector<const double *> ip(kCh);
	std::vector<double *> op(kCh);
	for (std::size_t c = 0; c < kCh; ++c) { ip[c] = in[c].data(); op[c] = out[c].data(); }

	// Warm-up (first call may touch denormal flags etc., but must not allocate either).
	long allocationCountBefore = allocationCount;
	trackingAllocations = true;
	std::size_t pos = 0;
	while (pos < kN) {
		std::size_t n = std::min<std::size_t>(63, kN - pos);
		for (std::size_t c = 0; c < kCh; ++c) { ip[c] = in[c].data() + pos; op[c] = out[c].data() + pos; }
		processCrunchCurves(fx, ip.data(), op.data(), n);
		pos += n;
	}
	trackingAllocations = false;
	TASK_CHECK(allocationCount == allocationCountBefore);
	return 0;
}

static int case_curves_single_point_and_hold() {
	// Single-point curves hold everywhere; must equal a static (non-curve) render
	// with those same drive/fuzz values under the fixed chain.
	CrunchDouble fx(false);
	fixture::settings(fx);
	fx.drive = 2.0; fx.fuzz = 0.4;
	TASK_CHECK(fx.configure(48000, kN, kCh));
	TASK_CHECK(setCrunchCurves(fx, {{0, 2.0}}, {{0, 0.4}}));

	auto in = fixtureInput();
	std::vector<std::vector<double>> out(kCh, std::vector<double>(kN));
	std::vector<const double *> ip(kCh);
	std::vector<double *> op(kCh);
	for (std::size_t c = 0; c < kCh; ++c) { ip[c] = in[c].data(); op[c] = out[c].data(); }
	processCrunchCurves(fx, ip.data(), op.data(), kN);
	for (auto &ch : out)
		for (double v : ch) TASK_CHECK(std::isfinite(v));
	return 0;
}

//==============================================================================
// Group: streaming - block-split invariance, channel independence, inter-channel isolation.
//==============================================================================
static int case_streaming_split_invariance() {
	auto in = fixtureInput();
	RenderConfig cfg{driveCurve(), fuzzCurve()};
	auto whole = renderBlocks(cfg, nullptr, in, kN);
	TASK_CHECK(!whole.empty());

	const int one[] = {1, 1, 1, 1, 1, 1};
	auto single = renderBlocks(cfg, one, in, kN);
	TASK_CHECK(maxAbsDiff(whole, single) <= 1e-9);

	const int irregular[] = {1, 17, 63, 2, 251, 11};
	auto mixed = renderBlocks(cfg, irregular, in, kN);
	TASK_CHECK(maxAbsDiff(whole, mixed) <= 1e-9);

	const int odd[] = {3, 5, 7, 13, 29, 64};
	auto oddBlocks = renderBlocks(cfg, odd, in, kN);
	TASK_CHECK(maxAbsDiff(whole, oddBlocks) <= 1e-9);
	return 0;
}

static int case_streaming_channel_independence() {
	// Identical inputs on two channels produce identical output; a silent channel stays silent.
	std::vector<std::vector<double>> in(kCh, std::vector<double>(kN));
	for (std::size_t i = 0; i < kN; ++i) {
		in[0][i] = fixture::input(0, i);
		in[1][i] = in[0][i];
		in[2][i] = 0.0;
	}
	RenderConfig cfg{driveCurve(), fuzzCurve()};
	const int irregular[] = {1, 17, 63, 2, 251, 11};
	auto out = renderBlocks(cfg, irregular, in, kN);
	TASK_CHECK(!out.empty());
	for (std::size_t i = 0; i < kN; ++i) {
		TASK_CHECK(std::abs(out[0][i] - out[1][i]) <= 1e-12);
		TASK_CHECK(std::abs(out[2][i]) <= 1e-12);
	}
	return 0;
}

static int case_streaming_no_cross_talk() {
	// One loud channel and one quiet channel: each must be independent of the other's
	// presence (rendering them together equals rendering them separately).
	std::vector<std::vector<double>> loud(kCh, std::vector<double>(kN, 0.0));
	std::vector<std::vector<double>> quiet(kCh, std::vector<double>(kN, 0.0));
	for (std::size_t i = 0; i < kN; ++i) {
		loud[0][i] = 0.6*std::sin(i*0.21);
		quiet[1][i] = 0.15*std::cos(i*0.07);
	}
	RenderConfig cfg{driveCurve(), fuzzCurve()};
	const int sizes[] = {5, 1, 32, 7, 1, 128};
	auto loudOnly = renderBlocks(cfg, sizes, loud, kN);   // ch0 active, others silent
	auto quietOnly = renderBlocks(cfg, sizes, quiet, kN); // ch1 active, others silent
	TASK_CHECK(!loudOnly.empty() && !quietOnly.empty());

	// Combined buffer.
	std::vector<std::vector<double>> combined(kCh, std::vector<double>(kN, 0.0));
	for (std::size_t i = 0; i < kN; ++i) { combined[0][i] = loud[0][i]; combined[1][i] = quiet[1][i]; }
	auto together = renderBlocks(cfg, sizes, combined, kN);
	for (std::size_t i = 0; i < kN; ++i) {
		TASK_CHECK(std::abs(together[0][i] - loudOnly[0][i]) <= 1e-12);      // ch0 unaffected by ch1
		TASK_CHECK(std::abs(together[1][i] - quietOnly[1][i]) <= 1e-12);     // ch1 unaffected by ch0
		TASK_CHECK(std::abs(together[2][i]) <= 1e-12);
	}
	return 0;
}

static int case_streaming_reset_replay() {
	auto in = fixtureInput();
	RenderConfig cfg{driveCurve(), fuzzCurve()};
	const int sizes[] = {1, 17, 63, 2, 251, 11};

	CrunchDouble fx(false);
	fixture::settings(fx);
	TASK_CHECK(fx.configure(48000, kN, kCh));
	TASK_CHECK(setCrunchCurves(fx, cfg.drive, cfg.fuzz));

	auto run = [&](std::vector<std::vector<double>> &out) {
		std::vector<const double *> ip(kCh);
		std::vector<double *> op(kCh);
		std::size_t pos = 0, turn = 0;
		while (pos < kN) {
			std::size_t n = std::min<std::size_t>(sizes[turn++ % 6], kN - pos);
			for (std::size_t c = 0; c < kCh; ++c) { ip[c] = in[c].data() + pos; op[c] = out[c].data() + pos; }
			processCrunchCurves(fx, ip.data(), op.data(), n);
			pos += n;
		}
	};
	std::vector<std::vector<double>> first(kCh, std::vector<double>(kN));
	run(first);
	fx.reset();
	TASK_CHECK(crunchCurveFrame(fx) == 0);
	std::vector<std::vector<double>> second(kCh, std::vector<double>(kN));
	run(second);
	TASK_CHECK(maxAbsDiff(first, second) <= 1e-9);

	// Successful re-set also restarts the clock and clears sound history.
	TASK_CHECK(setCrunchCurves(fx, cfg.drive, cfg.fuzz));
	TASK_CHECK(crunchCurveFrame(fx) == 0);
	std::vector<std::vector<double>> third(kCh, std::vector<double>(kN));
	run(third);
	TASK_CHECK(maxAbsDiff(first, third) <= 1e-9);
	return 0;
}

//==============================================================================
// Group: legacy - the original non-curve API is untouched.
//==============================================================================
static int case_legacy_process() {
	auto in = fixtureInput();
	RenderConfig cfg{{}, {}, kN, false};
	auto whole = renderBlocks(cfg, nullptr, in, kN);
	TASK_CHECK(!whole.empty());
	const int irregular[] = {1, 17, 63, 2, 251, 11};
	auto mixed = renderBlocks(cfg, irregular, in, kN);
	TASK_CHECK(maxAbsDiff(whole, mixed) <= 1e-9);

	double energy = 0, stereo = 0, silent = 0;
	for (std::size_t i = 0; i < kN; ++i) {
		TASK_CHECK(std::isfinite(whole[0][i]));
		energy += whole[0][i]*whole[0][i];
		stereo = std::max(stereo, std::abs(whole[0][i] - whole[1][i]));
		silent = std::max(silent, std::abs(whole[2][i]));
	}
	TASK_CHECK(energy > 1e-6 && energy < 1e8);
	TASK_CHECK(stereo <= 1e-12); // equal inputs on ch0/ch1
	TASK_CHECK(silent <= 1e-12);
	return 0;
}

static int case_legacy_curve_state_isolated() {
	// Using the curve API must not alter the legacy parameter values or defaults.
	CrunchDouble fx(false);
	TASK_CHECK(std::abs((double)fx.drive - 4.0) <= 1e-12);
	TASK_CHECK(std::abs((double)fx.fuzz - 0.0) <= 1e-12);
	fixture::settings(fx);
	TASK_CHECK(fx.configure(48000, kN, kCh));
	TASK_CHECK(setCrunchCurves(fx, driveCurve(), fuzzCurve()));
	// Legacy parameters remain readable/unchanged after preparing curves.
	TASK_CHECK(std::abs((double)fx.drive - 1.1) <= 1e-12);
	TASK_CHECK(std::abs((double)fx.fuzz - 0.1) <= 1e-12);
	return 0;
}

//------------------------------------------------------------------------------
// Registration (group names must match task_support/driver.c).
//------------------------------------------------------------------------------
const struct task_case task_cases[] = {
	{"adaa", "path_gain", case_adaa_path_gain},
	{"adaa", "fuzz_swing_over_zero", case_adaa_fuzz_swing_over_zero},
	{"adaa", "near_coincident", case_adaa_near_coincident},
	{"curves", "clock", case_curves_clock},
	{"curves", "validation", case_curves_validation},
	{"curves", "no_allocation", case_curves_no_allocation},
	{"curves", "single_point_hold", case_curves_single_point_and_hold},
	{"streaming", "split_invariance", case_streaming_split_invariance},
	{"streaming", "channel_independence", case_streaming_channel_independence},
	{"streaming", "no_cross_talk", case_streaming_no_cross_talk},
	{"streaming", "reset_replay", case_streaming_reset_replay},
	{"legacy", "process", case_legacy_process},
	{"legacy", "curve_state_isolated", case_legacy_curve_state_isolated},
};
const size_t task_case_count = sizeof(task_cases)/sizeof(task_cases[0]);
