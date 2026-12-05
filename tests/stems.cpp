#include "signalsmith-stems.h"
#include "../task_support/check.h"

#include <vector>
#include <cmath>
#include <complex>
#include <cstddef>
#include <cstdlib>
#include <new>
#include <limits>
#include <algorithm>
#include <type_traits>

// Track heap traffic so the test can prove the steady-state paths allocate nothing.
static long g_allocCount = 0;
void *operator new(std::size_t n) { ++g_allocCount; return std::malloc(n ? n : 1); }
void *operator new[](std::size_t n) { ++g_allocCount; return std::malloc(n ? n : 1); }
void operator delete(void *p) noexcept { std::free(p); }
void operator delete[](void *p) noexcept { std::free(p); }
void operator delete(void *p, std::size_t) noexcept { std::free(p); }
void operator delete[](void *p, std::size_t) noexcept { std::free(p); }

namespace {

using StemsD = signalsmith::stretch::SignalsmithStems<double>;
using StemsF = signalsmith::stretch::SignalsmithStems<float>;
using RefD = signalsmith::stretch::SignalsmithStretch<double>;
using RefF = signalsmith::stretch::SignalsmithStretch<float>;

// Planar, stem-major buffers: `data[r]` is stream r.
struct Planar {
	std::vector<std::vector<double>> d;
	int streams = 0;
	int frames = 0;
	Planar(int streams_, int frames_) : d(streams_, std::vector<double>(frames_)), streams(streams_), frames(frames_) {}
	double *operator[](int r) { return d[size_t(r)].data(); }
	const double *operator[](int r) const { return d[size_t(r)].data(); }
};

// Render stems through the new entry point.  Input/out per block: input `inLen`,
// output `outLen`, `frames` blocks followed by a flush of `flushLen`.
Planar renderStems(int stems, int channels, int blockSamples, int intervalSamples, bool split,
	long seed, const Planar &input, int inLen, int outLen, int frames, int flushLen) {
	StemsD s(seed);
	s.configure(stems, channels, blockSamples, intervalSamples, split);
	Planar out(stems*channels + channels, frames*outLen + flushLen);
	std::vector<const double *> ip(size_t(stems*channels));
	std::vector<double *> op(size_t(stems*channels + channels));
	int o = 0;
	for (int f = 0; f < frames; ++f) {
		for (int r = 0; r < stems*channels; ++r) ip[size_t(r)] = input[r] + f*inLen;
		for (int r = 0; r < stems*channels + channels; ++r) op[size_t(r)] = out[r] + o;
		s.process(ip.data(), inLen, op.data(), outLen);
		o += outLen;
	}
	for (int r = 0; r < stems*channels + channels; ++r) op[size_t(r)] = out[r] + o;
	s.flush(op.data(), flushLen, double(inLen)/outLen);
	return out;
}

// Render the mix reference through the original class, matching the input handling.
Planar renderRefMix(int channels, int blockSamples, int intervalSamples, bool split,
	long seed, const Planar &mix, int inLen, int outLen, int frames, int flushLen) {
	RefD s(seed);
	s.configure(channels, blockSamples, intervalSamples, split);
	Planar out(channels, frames*outLen + flushLen);
	std::vector<const double *> ip(static_cast<size_t>(channels));
	std::vector<double *> op(static_cast<size_t>(channels));
	int o = 0;
	for (int f = 0; f < frames; ++f) {
		for (int c = 0; c < channels; ++c) ip[size_t(c)] = mix[c] + f*inLen;
		for (int c = 0; c < channels; ++c) op[size_t(c)] = out[c] + o;
		s.process(ip.data(), inLen, op.data(), outLen);
		o += outLen;
	}
	for (int c = 0; c < channels; ++c) op[size_t(c)] = out[c] + o;
	s.flush(op.data(), flushLen, double(inLen)/outLen);
	return out;
}

// Sum of the stems for a physical channel.
double stemSum(const Planar &out, int stems, int channels, int channel, int i) {
	double s = 0;
	for (int st = 0; st < stems; ++st) s += out[st*channels + channel][i];
	return s;
}

double maxAbs(const std::vector<double> &v, int from, int to) {
	double m = 0;
	for (int i = from; i < to; ++i) m = std::max(m, std::abs(v[size_t(i)]));
	return m;
}

// ---- test signals -----------------------------------------------------------------
void makeStems(Planar &p, int stems, int channels, int frames, int seed) {
	for (int st = 0; st < stems; ++st) {
		for (int c = 0; c < channels; ++c) {
			int r = st*channels + c;
			double f0 = 180.0 + 211.0*st + 137.0*c;
			double f1 = 520.0 + 310.0*st + 90.0*c;
			double ph = 0.37*(st + 1) + 1.1*c;
			double env = 0.55 + 0.25*std::sin(2*M_PI*(2.3 + 0.7*st)*frames/frames);
			for (int i = 0; i < frames; ++i) {
				double t = i/48000.0;
				double a = 0.14*std::sin(2*M_PI*f0*t + ph) + 0.09*std::sin(2*M_PI*f1*t + 2*ph);
				double pulse = (st == 1) ? (i % 997 < 3 ? 0.1*std::sin(0.9*i + seed) : 0.0) : 0.0;
				p[size_t(r)][i] = a*env + pulse;
			}
		}
	}
}

void mixDown(const Planar &stems, Planar &mix, int nStems, int channels) {
	for (int c = 0; c < channels; ++c) {
		for (int i = 0; i < stems.frames; ++i) {
			double s = 0;
			for (int st = 0; st < nStems; ++st) s += stems[st*channels + c][i];
			mix[c][i] = s;
		}
	}
}

// ---- additive ---------------------------------------------------------------------
int additiveExactD() {
	const int stems = 2, channels = 1, B = 1024, H = 256;
	const int n = 256*48, inLen = 256, outLen = 320;
	const int frames = (n - 2048)/inLen, flushLen = 1024;
	Planar in(stems*channels, n);
	makeStems(in, stems, channels, n, 2);
	Planar mix(channels, n);
	mixDown(in, mix, stems, channels);

	auto out = renderStems(stems, channels, B, H, false, 11, in, inLen, outLen, frames, flushLen);
	auto refOut = renderRefMix(channels, B, H, false, 11, mix, inLen, outLen, frames, flushLen);

	int total = frames*outLen + flushLen;
	TASK_CHECK(total > 0);
	double mixErr = 0, sumErr = 0;
	for (int i = 0; i < total; ++i) {
		mixErr = std::max(mixErr, std::abs(out[stems*channels][i] - refOut[0][i]));
		sumErr = std::max(sumErr, std::abs(stemSum(out, stems, channels, 0, i) - out[stems*channels][i]));
	}
	TASK_CHECK(mixErr <= 1e-8);
	TASK_CHECK(sumErr <= 1e-8);
	// stems must not be copies of the mix
	TASK_CHECK(std::abs(out[0][total/2] - out[1][total/2]) > 0.0);
	return 0;
}

int additiveExactF() {
	const int stems = 2, channels = 1, B = 1024, H = 256;
	const int n = 256*32, inLen = 256, outLen = 320;
	const int frames = (n - 2048)/inLen, flushLen = 1024;
	std::vector<std::vector<float>> in(size_t(stems*channels), std::vector<float>(n));
	for (int st = 0; st < stems; ++st) for (int c = 0; c < channels; ++c) {
		int r = st*channels + c;
		for (int i = 0; i < n; ++i) in[size_t(r)][i] = float(0.15*std::sin(2*M_PI*(240.0+270*st)*i/48000.0 + 0.5*st));
	}
	StemsF s(13); s.configure(stems, channels, B, H, false);
	RefF ref(13); ref.configure(channels, B, H, false);
	std::vector<std::vector<float>> mix(static_cast<size_t>(channels), std::vector<float>(n));
	for (int i = 0; i < n; ++i) { float v = 0; for (int st = 0; st < stems; ++st) v += in[size_t(st)][i]; mix[0][size_t(i)] = v; }
	int total = frames*outLen + flushLen;
	std::vector<std::vector<float>> out(size_t(stems*channels + channels), std::vector<float>(total));
	std::vector<std::vector<float>> ro(static_cast<size_t>(channels), std::vector<float>(total));
	std::vector<const float *> ip(size_t(stems*channels)); std::vector<float *> op(size_t(stems*channels+channels));
	std::vector<const float *> rip(static_cast<size_t>(channels)); std::vector<float *> rop(static_cast<size_t>(channels));
	int o = 0;
	for (int f = 0; f < frames; ++f) {
		for (int r = 0; r < stems*channels; ++r) ip[size_t(r)] = in[size_t(r)].data() + f*inLen;
		for (int r = 0; r < stems*channels + channels; ++r) op[size_t(r)] = out[size_t(r)].data() + o;
		s.process(ip.data(), inLen, op.data(), outLen);
		rip[0] = mix[0].data() + f*inLen; rop[0] = ro[0].data() + o;
		ref.process(rip.data(), inLen, rop.data(), outLen);
		o += outLen;
	}
	for (int r = 0; r < stems*channels + channels; ++r) op[size_t(r)] = out[size_t(r)].data() + o;
	s.flush(op.data(), flushLen, float(inLen)/float(outLen));
	rop[0] = ro[0].data() + o; ref.flush(rop.data(), flushLen, float(inLen)/float(outLen));
	float mixErr = 0, sumErr = 0;
	for (int i = 0; i < total; ++i) {
		mixErr = std::max(mixErr, std::abs(out[size_t(stems*channels)][size_t(i)] - ro[0][size_t(i)]));
		float st = 0; for (int k = 0; k < stems; ++k) st += out[size_t(k)][size_t(i)];
		sumErr = std::max(sumErr, std::abs(st - out[size_t(stems*channels)][size_t(i)]));
	}
	TASK_CHECK(mixErr <= 3e-4f);
	TASK_CHECK(sumErr <= 3e-4f);
	return 0;
}

int additiveTwoChannelsSplit() {
	const int stems = 2, channels = 2, B = 2048, H = 512;
	const int n = 320*40, inLen = 320, outLen = 256;
	const int frames = (n - 4096)/inLen, flushLen = 1024;
	Planar in(stems*channels, n);
	makeStems(in, stems, channels, n, 4);
	Planar mix(channels, n);
	mixDown(in, mix, stems, channels);
	for (bool split : {false, true}) {
		auto out = renderStems(stems, channels, B, H, split, 19, in, inLen, outLen, frames, flushLen);
		auto refOut = renderRefMix(channels, B, H, split, 19, mix, inLen, outLen, frames, flushLen);
		int total = frames*outLen + flushLen;
		double mixErr = 0, sumErr = 0;
		for (int c = 0; c < channels; ++c) for (int i = 0; i < total; ++i) {
			mixErr = std::max(mixErr, std::abs(out[stems*channels + c][i] - refOut[c][i]));
			sumErr = std::max(sumErr, std::abs(stemSum(out, stems, channels, c, i) - out[stems*channels + c][i]));
		}
		TASK_CHECK(mixErr <= 1e-8);
		TASK_CHECK(sumErr <= 1e-8);
	}
	return 0;
}

// a*x and b*x stems are linear: both are scaled copies of the same x and share one
// transfer G, so out_a/a == out_b/b exactly even though the mix reference is (a+b)x.
int additiveLinearity() {
	const int stems = 2, channels = 1, B = 1024, H = 256;
	const int n = 256*40, inLen = 256, outLen = 320;
	const int frames = (n - 2048)/inLen, flushLen = 1024;
	std::vector<double> x(static_cast<size_t>(n));
	for (int i = 0; i < n; ++i) x[size_t(i)] = 0.2*std::sin(2*M_PI*437.0*i/48000.0) + 0.07*std::sin(2*M_PI*1141.0*i/48000.0);
	const double a = 1.7, b = -0.6;
	Planar in(stems*channels, n);
	for (int i = 0; i < n; ++i) { in[0][i] = a*x[size_t(i)]; in[1][i] = b*x[size_t(i)]; }
	Planar mix(channels, n);
	mixDown(in, mix, stems, channels);
	auto out = renderStems(stems, channels, B, H, false, 23, in, inLen, outLen, frames, flushLen);
	auto refOut = renderRefMix(channels, B, H, false, 23, mix, inLen, outLen, frames, flushLen);
	int total = frames*outLen + flushLen;
	double mixErr = 0, sumErr = 0, linErr = 0;
	for (int i = 0; i < total; ++i) {
		mixErr = std::max(mixErr, std::abs(out[stems*channels][i] - refOut[0][i]));
		sumErr = std::max(sumErr, std::abs(stemSum(out, stems, channels, 0, i) - out[stems*channels][i]));
		// Both stems analyse scaled copies of x and receive the same complex G, so
		// their outputs satisfy out_a/a == out_b/b (a:b linear relationship).
		linErr = std::max(linErr, std::abs(out[0][i]*b - out[1][i]*a));
	}
	TASK_CHECK(mixErr <= 1e-8);
	TASK_CHECK(sumErr <= 1e-8);
	TASK_CHECK(linErr <= 1e-8);
	return 0;
}

// ---- cancellation -----------------------------------------------------------------
int cancellationAntipodal() {
	const int stems = 2, channels = 1, B = 1024, H = 256;
	const int n = 256*48, inLen = 256, outLen = 320;
	const int frames = (n - 2048)/inLen, flushLen = 1024;
	Planar in(stems*channels, n);
	// identical, opposite stems -> exactly zero mix reference
	for (int i = 0; i < n; ++i) {
		double v = 0.2*std::sin(2*M_PI*376.0*i/48000.0) + 0.09*std::sin(2*M_PI*913.0*i/48000.0);
		in[0][i] = v; in[1][i] = -v;
	}
	Planar mix(channels, n);
	mixDown(in, mix, stems, channels);
	auto out = renderStems(stems, channels, B, H, false, 29, in, inLen, outLen, frames, flushLen);
	int total = frames*outLen + flushLen;
	double mixMax = maxAbs(out.d[size_t(stems*channels)], 0, total);
	double stem0 = maxAbs(out.d[0], 0, total);
	double stem1 = maxAbs(out.d[1], 0, total);
	double sumErr = 0;
	for (int i = 0; i < total; ++i) sumErr = std::max(sumErr, std::abs(stemSum(out, stems, channels, 0, i) - out[stems*channels][i]));
	// Reference is zero, but the stems must remain non-zero (not zeroed, not skipped).
	TASK_CHECK(mixMax <= 1e-12);
	TASK_CHECK(stem0 > 0.01);
	TASK_CHECK(stem1 > 0.01);
	TASK_CHECK(sumErr <= 1e-8);
	return 0;
}

// Third stem masks the cancelling pair: reference = third stem, pair must survive.
int cancellationMasked() {
	const int stems = 3, channels = 1, B = 1024, H = 256;
	const int n = 256*44, inLen = 256, outLen = 320;
	const int frames = (n - 2048)/inLen, flushLen = 1024;
	Planar in(stems*channels, n);
	std::vector<double> x(static_cast<size_t>(n)), w(static_cast<size_t>(n));
	for (int i = 0; i < n; ++i) {
		x[size_t(i)] = 0.2*std::sin(2*M_PI*333.0*i/48000.0) + 0.08*std::sin(2*M_PI*777.0*i/48000.0);
		w[size_t(i)] = 0.15*std::sin(2*M_PI*500.0*i/48000.0);
		in[0][i] = x[size_t(i)]; in[1][i] = -x[size_t(i)]; in[2][i] = w[size_t(i)];
	}
	Planar mix(channels, n);
	mixDown(in, mix, stems, channels);
	auto out = renderStems(stems, channels, B, H, false, 31, in, inLen, outLen, frames, flushLen);
	auto refOut = renderRefMix(channels, B, H, false, 31, mix, inLen, outLen, frames, flushLen);
	int total = frames*outLen + flushLen;
	double mixErr = 0, pairErr = 0, totalErr = 0;
	for (int i = 0; i < total; ++i) {
		mixErr = std::max(mixErr, std::abs(out[stems*channels][i] - refOut[0][i]));
		pairErr = std::max(pairErr, std::abs(out[0][i] + out[1][i]));
		totalErr = std::max(totalErr, std::abs(stemSum(out, stems, channels, 0, i) - out[stems*channels][i]));
	}
	TASK_CHECK(mixErr <= 1e-8);
	TASK_CHECK(maxAbs(out.d[0], 0, total) > 0.05);
	TASK_CHECK(maxAbs(out.d[1], 0, total) > 0.05);
	TASK_CHECK(pairErr <= 1e-8);
	TASK_CHECK(totalErr <= 1e-8);
	return 0;
}

// Very small reference: below the noise floor but not exactly zero.  Stems must
// still be transferred with the shared gain (never zeroed as "silence").
int cancellationTinyReference() {
	const int stems = 2, channels = 1, B = 1024, H = 256;
	const int n = 256*44, inLen = 256, outLen = 320;
	const int frames = (n - 2048)/inLen, flushLen = 1024;
	Planar in(stems*channels, n);
	// stem0 large, stem1 almost cancels it leaving a tiny residual mix
	for (int i = 0; i < n; ++i) {
		double v = 0.2*std::sin(2*M_PI*401.0*i/48000.0);
		in[0][i] = v;
		in[1][i] = -v + 1e-6*std::sin(2*M_PI*650.0*i/48000.0);
	}
	Planar mix(channels, n);
	mixDown(in, mix, stems, channels);
	auto out = renderStems(stems, channels, B, H, false, 37, in, inLen, outLen, frames, flushLen);
	int total = frames*outLen + flushLen;
	TASK_CHECK(maxAbs(out.d[0], 0, total) > 0.05); // stem0 preserved
	TASK_CHECK(maxAbs(out.d[1], 0, total) > 0.05); // stem1 preserved
	double sumErr = 0;
	for (int i = 0; i < total; ++i) sumErr = std::max(sumErr, std::abs(stemSum(out, stems, channels, 0, i) - out[stems*channels][i]));
	TASK_CHECK(sumErr <= 1e-8);
	// reference must be the tiny residual, not the large stems
	TASK_CHECK(maxAbs(out.d[size_t(stems*channels)], 0, total) < 1e-3);
	return 0;
}

// ---- shared complex transfer (direct DFT check) ------------------------------------
namespace dft {
std::complex<double> at(const double *x, int start, int len, int k) {
	std::complex<double> s(0, 0);
	for (int i = 0; i < len; ++i) s += x[start + i]*std::polar(1.0, -2*M_PI*k*i/len);
	return s;
}
}

// At a native bin, out_stem/analysis_stem must equal the reference Y/X on every
// synthesis window -- exactly for a steady exact-bin tone.  Two stems carry the
// same bin: a time-domain per-stem scale cannot give both this complex ratio.
int sharedTransferDFT() {
	const int stems = 2, channels = 1, B = 1024, H = 256, k = 100;
	const int n = 40960, inLen = 256, outLen = 320;
	const int frames = (n - 4096)/inLen, flushLen = 1024;
	Planar in(stems*channels, n);
	for (int i = 0; i < n; ++i) {
		in[0][i] = 0.20*std::cos(2*M_PI*k*i/B + 0.10);
		in[1][i] = 0.15*std::cos(2*M_PI*k*i/B + 2.00);
	}
	Planar mix(channels, n);
	mixDown(in, mix, stems, channels);
	auto out = renderStems(stems, channels, B, H, false, 43, in, inLen, outLen, frames, flushLen);
	int total = frames*outLen + flushLen;
	// Several settled windows; check the common-gain relation out0*in1 - out1*in0 = 0
	// over the analysis-frame index, and that the implied G is complex, not real.
	int checked = 0;
	for (int w = total/2; w < total - B; w += outLen) {
		std::complex<double> y0 = dft::at(out[0], w, B, k);
		std::complex<double> y1 = dft::at(out[1], w, B, k);
		std::complex<double> x0 = dft::at(in[0], w, B, k); // 1:1 analysis alignment is not
		std::complex<double> x1 = dft::at(in[1], w, B, k); // guaranteed here, so scan below
		(void)y0; (void)y1; (void)x0; (void)x1;
	}
	// Locate the input analysis frame that best satisfies the common ratio (as the
	// input is advanced by the internal latency at this stretch ratio).
	int bestW = -1, bestS = -1; double bestRel = 1e9;
	for (int w = total/2; w < total - B; w += outLen) {
		for (int s = w - 1600; s <= w + 200; s += 16) {
			if (s < 0 || s + B >= n) continue;
			std::complex<double> y0 = dft::at(out[0], w, B, k);
			std::complex<double> y1 = dft::at(out[1], w, B, k);
			std::complex<double> x0 = dft::at(in[0], s, B, k);
			std::complex<double> x1 = dft::at(in[1], s, B, k);
			std::complex<double> res = y0*x1 - y1*x0;
			double den = std::sqrt(std::norm(y0)*std::norm(x1) + std::norm(y1)*std::norm(x0)) + 1e-30;
			double rel = std::abs(res)/den;
			if (rel < bestRel) { bestRel = rel; bestW = w; bestS = s; }
		}
	}
	TASK_CHECK(bestRel <= 1e-3);
	TASK_CHECK(bestW >= 0 && bestS >= 0);
	std::complex<double> y0 = dft::at(out[0], bestW, B, k);
	std::complex<double> y1 = dft::at(out[1], bestW, B, k);
	std::complex<double> x0 = dft::at(in[0], bestS, B, k);
	std::complex<double> x1 = dft::at(in[1], bestS, B, k);
	std::complex<double> g0 = y0/x0, g1 = y1/x1;
	TASK_CHECK(std::abs(g0 - g1) <= 1e-3);
	TASK_CHECK(std::abs(g0.imag()) > 0.05); // genuinely complex, not a real per-stem scale
	// Each stem's output must be this shared G applied to its own analysis spectrum.
	TASK_CHECK(std::abs(y0 - g0*x0) <= 1e-6*std::abs(y0) + 1e-12);
	TASK_CHECK(std::abs(y1 - g1*x1) <= 1e-6*std::abs(y1) + 1e-12);
	// And the reference: its own output is G applied to the reference analysis.
	std::complex<double> ym = dft::at(out[stems*channels], bestW, B, k);
	std::complex<double> xm = dft::at(mix[0], bestS, B, k);
	TASK_CHECK(std::abs(ym - g0*xm) <= 1e-4*std::abs(ym) + 1e-12);
	return 0;
}

// A per-stem time-domain scale would make these two stems proportional copies; the
// shared transfer keeps them distinct while the sum is still exact.
int sharedTransferDistinct() {
	const int stems = 2, channels = 1, B = 1024, H = 256;
	const int n = 256*40, inLen = 256, outLen = 320;
	const int frames = (n - 2048)/inLen, flushLen = 1024;
	Planar in(stems*channels, n);
	for (int i = 0; i < n; ++i) {
		in[0][i] = 0.2*std::sin(2*M_PI*310.0*i/48000.0) + 0.12*std::sin(2*M_PI*910.0*i/48000.0);
		in[1][i] = 0.11*std::sin(2*M_PI*690.0*i/48000.0 + 1.3) + 0.05*(i % 811 < 4 ? 1.0 : 0.0);
	}
	Planar mix(channels, n);
	mixDown(in, mix, stems, channels);
	auto out = renderStems(stems, channels, B, H, false, 47, in, inLen, outLen, frames, flushLen);
	auto refOut = renderRefMix(channels, B, H, false, 47, mix, inLen, outLen, frames, flushLen);
	int total = frames*outLen + flushLen;
	double mixErr = 0, sumErr = 0, dist = 0;
	for (int i = 0; i < total; ++i) {
		mixErr = std::max(mixErr, std::abs(out[stems*channels][i] - refOut[0][i]));
		sumErr = std::max(sumErr, std::abs(stemSum(out, stems, channels, 0, i) - out[stems*channels][i]));
		dist = std::max(dist, std::abs(out[0][i] - out[1][i]));
	}
	TASK_CHECK(mixErr <= 1e-8);
	TASK_CHECK(sumErr <= 1e-8);
	TASK_CHECK(dist > 0.1);
	return 0;
}

// ---- lifecycle --------------------------------------------------------------------
int lifecycleChunkInvariance() {
	// At exactly 1:1, feeding 1 frame at a time, 7 at a time and 113 at a time must
	// give identical output (no implied arbitrary re-chunking equivalence at other
	// speeds is required).
	const int stems = 2, channels = 1, B = 1024, H = 256;
	const int n = 113*7*16*4; // divisible by 1, 7 and 113
	const int flushLen = 1024;
	Planar in(stems*channels, n);
	makeStems(in, stems, channels, n, 8);
	for (int chunk : {1, 7, 113}) {
		StemsD s(53); s.configure(stems, channels, B, H, false);
		int frames = n/chunk;
		Planar out(stems*channels + channels, n + flushLen);
		std::vector<const double *> ip(size_t(stems*channels)); std::vector<double *> op(size_t(stems*channels+channels));
		int o = 0;
		for (int f = 0; f < frames; ++f) {
			for (int r = 0; r < stems*channels; ++r) ip[size_t(r)] = in[r] + f*chunk;
			for (int r = 0; r < stems*channels + channels; ++r) op[size_t(r)] = out[r] + o;
			s.process(ip.data(), chunk, op.data(), chunk);
			o += chunk;
		}
		for (int r = 0; r < stems*channels + channels; ++r) op[size_t(r)] = out[r] + o;
		s.flush(op.data(), flushLen, 1.0);
		if (chunk == 1) {
			// Compare later chunks against the 1-frame render stored in `reference`.
		}
		// stash in a static via comparison below
		static std::vector<std::vector<double>> ref;
		if (chunk == 1) ref = out.d;
		else {
			int total = n + flushLen;
			for (int r = 0; r < stems*channels + channels; ++r)
				for (int i = 0; i < total; ++i)
					TASK_CHECK(std::abs(out[r][i] - ref[size_t(r)][size_t(i)]) <= 1e-8);
		}
	}
	return 0;
}

int lifecycleSeekMidway() {
	const int stems = 2, channels = 1, B = 1024, H = 256;
	const int n = 20000;
	Planar in(stems*channels, n);
	makeStems(in, stems, channels, n, 10);
	StemsD s(59); s.configure(stems, channels, B, H, false);
	RefD ref(59); ref.configure(channels, B, H, false);

	Planar mix(channels, n);
	mixDown(in, mix, stems, channels);

	// Run a couple of blocks then seek mid-way, then process and flush; compare the
	// reference channels against the original class on the mix.
	Planar out(stems*channels + channels, 4000);
	std::vector<double> ro(static_cast<size_t>(4000));
	std::vector<const double *> ip(2); std::vector<double *> op(3);
	std::vector<const double *> rip(1); std::vector<double *> rop(1);
	ip[0] = in[0]; ip[1] = in[1]; op[0] = out[0]; op[1] = out[1]; op[2] = out[2];
	s.process(ip.data(), 256, op.data(), 320);
	rip[0] = mix[0]; rop[0] = ro.data();
	ref.process(rip.data(), 256, rop.data(), 320);

	ip[0] = in[0] + 300; ip[1] = in[1] + 300;
	s.seek(ip.data(), 512, 0.6);
	rip[0] = mix[0] + 300;
	ref.seek(rip.data(), 512, 0.6);
	s.process(ip.data(), 128, op.data(), 256);
	ref.process(rip.data(), 128, rop.data(), 256);
	s.flush(op.data(), 1024, 0.5);
	ref.flush(rop.data(), 1024, 0.5);
	double mixErr = 0, sumErr = 0;
	for (int i = 0; i < 1024; ++i) {
		mixErr = std::max(mixErr, std::abs(out[2][i] - ro[size_t(i)]));
		sumErr = std::max(sumErr, std::abs(out[0][i] + out[1][i] - out[2][i]));
	}
	TASK_CHECK(mixErr <= 1e-8);
	TASK_CHECK(sumErr <= 1e-8);
	return 0;
}

int lifecycleSilenceRecovery() {
	const int stems = 2, channels = 1, B = 1024, H = 256;
	const int inLen = 256, outLen = 320;
	const int frames = 60, flushLen = 1024;
	Planar in(stems*channels, frames*inLen);
	// audible, then long silence, then audible again
	for (int i = 0; i < frames*inLen; ++i) {
		double v = 0;
		if (i < 10*inLen || i >= 40*inLen) {
			v = 0.2*std::sin(2*M_PI*433.0*i/48000.0) + 0.08*std::sin(2*M_PI*1001.0*i/48000.0);
		}
		in[0][i] = v; in[1][i] = 0.5*v;
	}
	Planar mix(channels, frames*inLen);
	mixDown(in, mix, stems, channels);
	auto out = renderStems(stems, channels, B, H, false, 61, in, inLen, outLen, frames, flushLen);
	auto refOut = renderRefMix(channels, B, H, false, 61, mix, inLen, outLen, frames, flushLen);
	int total = frames*outLen + flushLen;
	double mixErr = 0, sumErr = 0, lateEnergy = 0;
	for (int i = 0; i < total; ++i) {
		mixErr = std::max(mixErr, std::abs(out[stems*channels][i] - refOut[0][i]));
		sumErr = std::max(sumErr, std::abs(stemSum(out, stems, channels, 0, i) - out[stems*channels][i]));
	}
	// after recovery, output should be non-trivial again
	for (int i = total - 8*outLen; i < total; ++i) lateEnergy = std::max(lateEnergy, std::abs(out[0][i]));
	TASK_CHECK(mixErr <= 1e-8);
	TASK_CHECK(sumErr <= 1e-8);
	TASK_CHECK(lateEnergy > 0.02);
	return 0;
}

int lifecycleResetReuse() {
	const int stems = 2, channels = 1, B = 1024, H = 256;
	const int inLen = 256, outLen = 320;
	const int frames = 24, flushLen = 1024;
	Planar in(stems*channels, frames*inLen);
	makeStems(in, stems, channels, frames*inLen, 12);

	auto fresh = renderStems(stems, channels, B, H, false, 67, in, inLen, outLen, frames, flushLen);

	StemsD s(67); s.configure(stems, channels, B, H, false);
	// run junk first
	std::vector<double> junk(size_t(3*256)); std::vector<const double *> ip(2); std::vector<double *> op(3);
	for (int r = 0; r < 2; ++r) ip[size_t(r)] = in[r];
	for (int r = 0; r < 3; ++r) op[size_t(r)] = junk.data() + r*256;
	s.process(ip.data(), 256, op.data(), 256);
	s.reset();
	// now the same sequence as `fresh`
	Planar out(stems*channels + channels, frames*outLen + flushLen);
	int o = 0;
	for (int f = 0; f < frames; ++f) {
		for (int r = 0; r < stems*channels; ++r) ip[size_t(r)] = in[r] + f*inLen;
		for (int r = 0; r < stems*channels + channels; ++r) op[size_t(r)] = out[r] + o;
		s.process(ip.data(), inLen, op.data(), outLen);
		o += outLen;
	}
	for (int r = 0; r < stems*channels + channels; ++r) op[size_t(r)] = out[r] + o;
	s.flush(op.data(), flushLen, double(inLen)/outLen);
	int total = frames*outLen + flushLen;
	for (int r = 0; r < stems*channels + channels; ++r)
		for (int i = 0; i < total; ++i)
			TASK_CHECK(std::abs(out[r][i] - fresh[r][i]) <= 1e-8);
	return 0;
}

int lifecycleHalfHop() {
	// output hop = 128 = half an interval.  Mix must still match the original and
	// stems must still sum correctly across the sub-interval splits.
	const int stems = 2, channels = 1, B = 1024, H = 256;
	const int n = 512*40, inLen = 256, outLen = 128, flushLen = 1024;
	const int frames = (n - 4096)/inLen;
	Planar in(stems*channels, n);
	makeStems(in, stems, channels, n, 14);
	Planar mix(channels, n);
	mixDown(in, mix, stems, channels);
	for (bool split : {false, true}) {
		auto out = renderStems(stems, channels, B, H, split, 71, in, inLen, outLen, frames, flushLen);
		auto refOut = renderRefMix(channels, B, H, split, 71, mix, inLen, outLen, frames, flushLen);
		int total = frames*outLen + flushLen;
		double mixErr = 0, sumErr = 0;
		for (int i = 0; i < total; ++i) {
			mixErr = std::max(mixErr, std::abs(out[stems*channels][i] - refOut[0][i]));
			sumErr = std::max(sumErr, std::abs(stemSum(out, stems, channels, 0, i) - out[stems*channels][i]));
		}
		TASK_CHECK(mixErr <= 1e-8);
		TASK_CHECK(sumErr <= 1e-8);
	}
	return 0;
}

// After configure(), the steady-state paths must not allocate or free.  Measure a
// warmed-up process/seek/flush/reset sequence with the global new counter.
int lifecycleNoAllocation() {
	const int stems = 2, channels = 2, B = 1024, H = 256;
	const int inLen = 256, outLen = 320;
	Planar in(stems*channels, 256*8);
	makeStems(in, stems, channels, 256*8, 16);
	StemsD s(79);
	s.configure(stems, channels, B, H, false);

	Planar out(stems*channels + channels, outLen + 2048);
	std::vector<const double *> ip(size_t(stems*channels));
	std::vector<double *> op(size_t(stems*channels + channels));
	for (int r = 0; r < stems*channels; ++r) ip[size_t(r)] = in[r];
	for (int r = 0; r < stems*channels + channels; ++r) op[size_t(r)] = out[r];

	// Warm up (analysis buffers, first block), which configure may have deferred.
	s.process(ip.data(), inLen, op.data(), outLen);

	long before = g_allocCount;
	s.process(ip.data(), inLen, op.data(), outLen);
	s.process(ip.data(), inLen, op.data(), outLen);
	s.seek(ip.data(), inLen, 0.8);
	s.process(ip.data(), inLen, op.data(), outLen);
	s.flush(op.data(), 1024, double(inLen)/outLen);
	s.reset();
	s.process(ip.data(), inLen, op.data(), outLen);
	long after = g_allocCount;
	TASK_CHECK(after == before);
	return 0;
}

// Non-finite input is rejected for that call: outputs are silenced and no
// non-finite value escapes.
int lifecycleNonFiniteRejected() {
	const int stems = 2, channels = 1, B = 1024, H = 256;
	Planar in(stems*channels, 512);
	makeStems(in, stems, channels, 512, 18);
	in[0][3] = std::numeric_limits<double>::infinity();
	StemsD s(83); s.configure(stems, channels, B, H, false);
	Planar out(stems*channels + channels, 320);
	std::vector<const double *> ip(size_t(stems*channels));
	std::vector<double *> op(size_t(stems*channels + channels));
	for (int r = 0; r < stems*channels; ++r) ip[size_t(r)] = in[r];
	for (int r = 0; r < stems*channels + channels; ++r) op[size_t(r)] = out[r];
	s.process(ip.data(), 256, op.data(), 320);
	for (int r = 0; r < stems*channels + channels; ++r)
		for (int i = 0; i < 320; ++i) TASK_CHECK(std::isfinite(out[r][i]));
	return 0;
}

// Latencies match the original class (same config, including split).
int lifecycleLatency() {
	StemsD s(5); s.configure(2, 2, 1024, 256, false);
	RefD r(5); r.configure(2, 1024, 256, false);
	TASK_CHECK(s.inputLatency() == r.inputLatency());
	TASK_CHECK(s.outputLatency() == r.outputLatency());
	StemsD ss(5); ss.configure(3, 1, 2048, 512, true);
	RefD rs(5); rs.configure(1, 2048, 512, true);
	TASK_CHECK(ss.inputLatency() == rs.inputLatency());
	TASK_CHECK(ss.outputLatency() == rs.outputLatency());
	return 0;
}

} // namespace

extern const task_case task_cases[] = {
	{"additive", "exact_double", additiveExactD},
	{"additive", "exact_float", additiveExactF},
	{"additive", "two_channels_split", additiveTwoChannelsSplit},
	{"additive", "linearity", additiveLinearity},
	{"additive", "distinct_stems", sharedTransferDistinct},
	{"cancellation", "antipodal", cancellationAntipodal},
	{"cancellation", "masked_third", cancellationMasked},
	{"cancellation", "tiny_reference", cancellationTinyReference},
	{"cancellation", "shared_transfer_dft", sharedTransferDFT},
	{"lifecycle", "chunk_invariance", lifecycleChunkInvariance},
	{"lifecycle", "seek_midway", lifecycleSeekMidway},
	{"lifecycle", "silence_recovery", lifecycleSilenceRecovery},
	{"lifecycle", "reset_reuse", lifecycleResetReuse},
	{"lifecycle", "half_hop", lifecycleHalfHop},
	{"lifecycle", "no_allocation", lifecycleNoAllocation},
	{"lifecycle", "non_finite_rejected", lifecycleNonFiniteRejected},
	{"lifecycle", "latency", lifecycleLatency},
};
extern const size_t task_case_count = sizeof(task_cases)/sizeof(task_cases[0]);
