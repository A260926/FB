// Tests for signalsmith::stretch::LoopStretch (no main() - see task_support/driver.c)
#include "signalsmith-loop.h"
#include "../task_support/check.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <limits>
#include <new>
#include <vector>

// ---------------------------------------------------------------------------
// Heap-operation counting (used by the stream group to prove render() is
// allocation-free).  Replacing the global operators affects the whole binary,
// which is exactly what we want here.
namespace { std::size_t g_heapOps = 0; }
void* operator new(std::size_t n) { ++g_heapOps; return std::malloc(n); }
void* operator new[](std::size_t n) { ++g_heapOps; return std::malloc(n); }
void operator delete(void* p) noexcept { std::free(p); }
void operator delete[](void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }
void operator delete[](void* p, std::size_t) noexcept { std::free(p); }

namespace {

constexpr double kPi = 3.14159265358979323846;

using signalsmith::stretch::LoopStretch;
using Buffer = std::vector<std::vector<double>>;

Buffer makeChannels(size_t channels, size_t frames) {
	return Buffer(channels, std::vector<double>(frames, 0.0));
}
std::vector<const double*> constPtrs(Buffer &b) {
	std::vector<const double*> p(b.size());
	for (size_t c = 0; c < b.size(); ++c) p[c] = b[c].data();
	return p;
}
std::vector<double*> mutPtrs(Buffer &b) {
	std::vector<double*> p(b.size());
	for (size_t c = 0; c < b.size(); ++c) p[c] = b[c].data();
	return p;
}

// Renders `frames` samples, optionally in fixed-size chunks (chunk == 0: one call)
Buffer renderChunks(LoopStretch &loop, size_t channels, size_t frames, size_t chunk) {
	Buffer out = makeChannels(channels, frames);
	std::vector<double*> ptrs(channels);
	size_t done = 0;
	while (done < frames) {
		size_t n = chunk ? std::min(chunk, frames - done) : (frames - done);
		for (size_t c = 0; c < channels; ++c) ptrs[c] = out[c].data() + done;
		loop.render(ptrs.data(), n);
		done += n;
	}
	return out;
}

double maxAbsDiff(const std::vector<double> &a, const std::vector<double> &b) {
	double e = 0;
	for (size_t i = 0; i < a.size(); ++i) e = std::max(e, std::abs(a[i] - b[i]));
	return e;
}

// Projects onto a tone of `cycles` cycles per `length` samples (complex amplitude)
void project(const std::vector<double> &y, size_t offset, size_t length, double cycles,
             double &amp, double &phase) {
	double re = 0, im = 0;
	for (size_t t = 0; t < length; ++t) {
		double a = 2*kPi*cycles*(double)t/(double)length;
		re += y[offset + t]*std::cos(a);
		im -= y[offset + t]*std::sin(a);
	}
	amp = 2*std::hypot(re, im)/(double)length;
	phase = std::atan2(im, re);
}

// Nearest integer cycles per target loop (exact halves round down), matching
// the stretcher's permitted frequency adjustment.
long snappedCycles(double sourceCycles, size_t sourceFrames, size_t loopFrames) {
	double exact = sourceCycles*(double)loopFrames/(double)sourceFrames;
	double a = std::abs(exact), lo = std::floor(a);
	long m = (long)((a - lo > 0.5 + 1e-9) ? lo + 1 : lo);
	return exact < 0 ? -m : m;
}

// ---------------------------------------------------------------------------
// closure group: the rendered loop must close on itself perfectly

int closureWrap() {
	const size_t S = 8192;
	const size_t lengths[] = {8191, 12289, 16001};
	for (size_t W : {size_t(512), size_t(1024)}) {
		for (size_t T : lengths) {
			std::vector<double> x(S);
			for (size_t i = 0; i < S; ++i) {
				double t = (double)i/(double)S;
				x[i] = (0.4*std::sin(2*kPi*30*t) + 0.25*std::sin(2*kPi*117*t + 0.9)
				      + 0.1*std::sin(2*kPi*511*t + 2.0))*(0.75 + 0.25*std::cos(2*kPi*t));
			}
			const double *in[] = {x.data()};
			LoopStretch loop(1, W, W/4);
			TASK_CHECK(loop.setLoop(in, S, T));
			Buffer y = renderChunks(loop, 1, 4*T, 0);
			// loops 1..4 must match loop 0 (windows crossing the wrap included)
			double err = 0;
			for (size_t i = T; i < 4*T; ++i) {
				err = std::max(err, std::abs(y[0][i] - y[0][i%T]));
			}
			TASK_CHECK(err <= 2e-8);
			double energy = 0;
			for (size_t i = 0; i < T; ++i) energy += y[0][i]*y[0][i];
			TASK_CHECK(energy > 0.01*(double)T); // actually contains the signal
		}
	}
	return 0;
}

int closureWrapStereo() {
	const size_t S = 8192;
	const size_t lengths[] = {8191, 12289, 16001};
	for (size_t W : {size_t(512), size_t(1024)}) {
		for (size_t T : lengths) {
			Buffer x = makeChannels(2, S);
			for (size_t i = 0; i < S; ++i) {
				double t = (double)i/(double)S;
				x[0][i] = 0.35*std::sin(2*kPi*45*t + 0.2) + 0.2*std::sin(2*kPi*220*t + 1.3);
				x[1][i] = 0.3*std::sin(2*kPi*45*t + 1.1) + 0.15*std::sin(2*kPi*97*t + 0.4);
			}
			std::vector<const double*> in = constPtrs(x);
			LoopStretch loop(2, W, W/4);
			TASK_CHECK(loop.setLoop(in.data(), S, T));
			Buffer y = renderChunks(loop, 2, 4*T, 0);
			double err = 0;
			for (size_t c = 0; c < 2; ++c) {
				for (size_t i = T; i < 4*T; ++i) {
					err = std::max(err, std::abs(y[c][i] - y[c][i%T]));
				}
			}
			TASK_CHECK(err <= 2e-8);
		}
	}
	return 0;
}

int closureIdentity() {
	const size_t lengths[] = {8192, 8191, 12288};
	for (size_t W : {size_t(512), size_t(1024)}) {
		for (size_t S : lengths) {
			const size_t T = S; // same length: must reconstruct through the full pipeline
			{	// periodic DC
				std::vector<double> x(S, 0.37);
				const double *in[] = {x.data()};
				LoopStretch loop(1, W, W/4);
				TASK_CHECK(loop.setLoop(in, S, T));
				Buffer y = renderChunks(loop, 1, T, 0);
				TASK_CHECK(maxAbsDiff(y[0], x) <= 2e-8);
			}
			{	// dual tone
				std::vector<double> x(S);
				for (size_t i = 0; i < S; ++i) {
					double t = (double)i/(double)S;
					x[i] = 0.4*std::sin(2*kPi*75*t) + 0.25*std::sin(2*kPi*173*t + 0.7);
				}
				const double *in[] = {x.data()};
				LoopStretch loop(1, W, W/4);
				TASK_CHECK(loop.setLoop(in, S, T));
				Buffer y = renderChunks(loop, 1, T, 0);
				TASK_CHECK(maxAbsDiff(y[0], x) <= 2e-8);
			}
			{	// asymmetric waveform (sawtooth-like harmonic stack)
				std::vector<double> x(S);
				for (size_t i = 0; i < S; ++i) {
					double t = (double)i/(double)S, v = 0;
					for (int k = 1; k <= 16; ++k) v += (0.15/k)*std::sin(2*kPi*2*k*t);
					x[i] = v;
				}
				const double *in[] = {x.data()};
				LoopStretch loop(1, W, W/4);
				TASK_CHECK(loop.setLoop(in, S, T));
				Buffer y = renderChunks(loop, 1, T, 0);
				TASK_CHECK(maxAbsDiff(y[0], x) <= 2e-8);
			}
		}
	}
	return 0;
}

int closureIdentityStereo() {
	// Correlated stereo (shared components, own amplitudes and phase
	// differences) still reconstructs exactly at equal length
	const size_t S = 8192, T = S;
	for (size_t W : {size_t(512), size_t(1024)}) {
		Buffer x = makeChannels(2, S);
		for (size_t i = 0; i < S; ++i) {
			double t = (double)i/(double)S;
			x[0][i] = 0.4*std::sin(2*kPi*75*t) + 0.1*std::sin(2*kPi*9*t + 1.0);
			x[1][i] = 0.3*std::sin(2*kPi*75*t + 0.3) - 0.2*std::sin(2*kPi*9*t + 2.0);
		}
		std::vector<const double*> in = constPtrs(x);
		LoopStretch loop(2, W, W/4);
		TASK_CHECK(loop.setLoop(in.data(), S, T));
		Buffer y = renderChunks(loop, 2, T, 0);
		TASK_CHECK(maxAbsDiff(y[0], x[0]) <= 2e-8);
		TASK_CHECK(maxAbsDiff(y[1], x[1]) <= 2e-8);
	}
	return 0;
}

// ---------------------------------------------------------------------------
// sound group: 48kHz context, 8192-frame source with steady tones

int soundTones() {
	const size_t S = 8192, T = 12289;
	const double amps[] = {0.3, 0.2};
	const double cycles[] = {75, 173};
	for (size_t W : {size_t(512), size_t(1024)}) {
		Buffer x = makeChannels(2, S);
		for (size_t i = 0; i < S; ++i) {
			double t = (double)i/(double)S;
			x[0][i] = amps[0]*std::sin(2*kPi*cycles[0]*t) + amps[1]*std::sin(2*kPi*cycles[1]*t + 0.5);
			x[1][i] = -0.5*x[0][i]; // inverted, half level
		}
		std::vector<const double*> in = constPtrs(x);
		LoopStretch loop(2, W, W/4);
		TASK_CHECK(loop.setLoop(in.data(), S, T));
		Buffer y = renderChunks(loop, 2, T, 0);
		for (int tone = 0; tone < 2; ++tone) {
			long m = snappedCycles(cycles[tone], S, T);
			double ampL, phaseL, ampR, phaseR;
			project(y[0], 0, T, (double)m, ampL, phaseL);
			project(y[1], 0, T, (double)m, ampR, phaseR);
			// lands on the nearest integer-cycle grid, volume within +/-2dB of source
			TASK_CHECK(ampL > amps[tone]*0.794 && ampL < amps[tone]*1.259);
			TASK_CHECK(ampR > 0.5*amps[tone]*0.794 && ampR < 0.5*amps[tone]*1.259);
			// independent frequency projection: neighbours are far down
			for (long dm = -2; dm <= 2; ++dm) {
				if (!dm) continue;
				double leak, leakPhase;
				project(y[0], 0, T, (double)(m + dm), leak, leakPhase);
				TASK_CHECK(leak < 0.2*ampL);
			}
			// inversion: right channel is the left at -0.5x, phase difference pi
			double phaseDiff = std::remainder(phaseR - phaseL, 2*kPi);
			TASK_CHECK(std::abs(std::abs(phaseDiff) - kPi) < 1e-3);
			TASK_CHECK(ampR > 0.45*ampL && ampR < 0.55*ampL);
		}
		// no fade-out notch near the loop boundary
		double edge = 0, mid = 0;
		for (size_t i = 0; i < 1024; ++i) {
			edge += y[0][i]*y[0][i] + y[0][T - 1 - i]*y[0][T - 1 - i];
			mid += y[0][T/2 + i]*y[0][T/2 + i];
		}
		double ratio = std::sqrt(edge/(2*1024))/std::sqrt(mid/1024);
		TASK_CHECK(ratio > 0.9 && ratio < 1.1);
	}
	return 0;
}

int soundEnvelope() {
	const size_t S = 8192, T = 12289, W = 1024;
	// steady tone under a slow envelope which completes exactly one cycle per
	// loop, peaking at 9/32 (the centre of segment 4 of 16)
	std::vector<double> x(S);
	for (size_t i = 0; i < S; ++i) {
		double t = (double)i/(double)S;
		x[i] = 0.3*std::sin(2*kPi*90*t)*(0.55 + 0.45*std::cos(2*kPi*(t - 0.28125)));
	}
	const double *in[] = {x.data()};
	LoopStretch loop(1, W, W/4);
	TASK_CHECK(loop.setLoop(in, S, T));
	Buffer y = renderChunks(loop, 1, T, 0);
	// envelope position from per-segment tone amplitude (16 segments per loop)
	const int segments = 16;
	long m = snappedCycles(90, S, T);
	double env[segments];
	for (int s = 0; s < segments; ++s) {
		double amp, phase;
		project(y[0], s*(T/segments), T/segments, (double)m/(double)segments, amp, phase);
		env[s] = amp;
	}
	int loudest = 0, quietest = 0;
	for (int s = 1; s < segments; ++s) {
		if (env[s] > env[loudest]) loudest = s;
		if (env[s] < env[quietest]) quietest = s;
	}
	// source envelope peaks at 1/4 of the loop and dips at 3/4: the stretch must
	// place those at the matching *times* of the target loop
	TASK_CHECK(loudest == 4);
	TASK_CHECK(quietest == 12);
	// no fade-out notch near the boundary: segment 0 keeps its source level (~0.55)
	TASK_CHECK(env[0] > 0.3*0.35);
	TASK_CHECK(env[0] < 0.3*0.85);
	TASK_CHECK(env[loudest] > 0.3*0.8);
	TASK_CHECK(env[quietest] < 0.3*0.3);
	return 0;
}

int soundStereo() {
	const size_t S = 8192, T = 12289, W = 1024;
	const double configs[][2] = {{0.6, 0.0}, {-0.6, 0.0}, {0.6, kPi/3}}; // ratio, extra phase
	for (auto &cfg : configs) {
		double ratio = cfg[0], extra = cfg[1];
		Buffer x = makeChannels(2, S);
		for (size_t i = 0; i < S; ++i) {
			double t = (double)i/(double)S;
			x[0][i] = 0.3*std::sin(2*kPi*75*t);
			x[1][i] = ratio*0.3*std::sin(2*kPi*75*t + extra);
		}
		std::vector<const double*> in = constPtrs(x);
		LoopStretch loop(2, W, W/4);
		TASK_CHECK(loop.setLoop(in.data(), S, T));
		Buffer y = renderChunks(loop, 2, T, 0);
		long m = snappedCycles(75, S, T);
		double ampL, phaseL, ampR, phaseR;
		project(y[0], 0, T, (double)m, ampL, phaseL);
		project(y[1], 0, T, (double)m, ampR, phaseR);
		// left/right ratio preserved
		double expectAmp = std::abs(ratio)*ampL;
		TASK_CHECK(ampR > 0.9*expectAmp && ampR < 1.1*expectAmp);
		// fixed phase difference preserved (including inversion as a pi shift)
		double expectPhase = std::remainder(extra + (ratio < 0 ? kPi : 0.0), 2*kPi);
		double phaseDiff = std::remainder(phaseR - phaseL, 2*kPi);
		TASK_CHECK(std::abs(phaseDiff - expectPhase) < 1e-3);
	}
	return 0;
}

int soundHalfGrid() {
	// 75 cycles over 8192 frames stretched to 12288 is exactly 112.5 cycles per
	// loop: the tone must snap to the *lower* integer (112), not 113
	const size_t S = 8192, T = 12288, W = 1024;
	std::vector<double> x(S);
	for (size_t i = 0; i < S; ++i) {
		x[i] = 0.3*std::sin(2*kPi*75.0*i/(double)S);
	}
	const double *in[] = {x.data()};
	LoopStretch loop(1, W, W/4);
	TASK_CHECK(loop.setLoop(in, S, T));
	Buffer y = renderChunks(loop, 1, T, 0);
	double amp112, p112, amp113, p113;
	project(y[0], 0, T, 112.0, amp112, p112);
	project(y[0], 0, T, 113.0, amp113, p113);
	TASK_CHECK(amp112 > 0.3*0.794 && amp112 < 0.3*1.259); // volume within +/-2dB
	TASK_CHECK(amp113 < 0.2*amp112);                      // and not at the upper grid point
	return 0;
}

// ---------------------------------------------------------------------------
// stream group

void makeStreamSource(Buffer &x, size_t seedTone) {
	size_t S = x[0].size();
	for (size_t i = 0; i < S; ++i) {
		double t = (double)i/(double)S;
		x[0][i] = (0.4*std::sin(2*kPi*(double)seedTone*t) + 0.2*std::sin(2*kPi*117*t + 0.9))
		        *(0.75 + 0.25*std::cos(2*kPi*t));
		if (x.size() > 1) x[1][i] = -0.6*x[0][i];
	}
}

int streamChunks() {
	const size_t S = 8192, T = 12289, W = 1024;
	Buffer x = makeChannels(2, S);
	makeStreamSource(x, 30);
	std::vector<const double*> in = constPtrs(x);
	LoopStretch reference(2, W, W/4);
	TASK_CHECK(reference.setLoop(in.data(), S, T));
	const size_t total = 2*T + 300;
	Buffer whole = renderChunks(reference, 2, total, 0);
	// the same stream in 1/7/113-frame calls must be bit-identical
	LoopStretch chunked(2, W, W/4);
	TASK_CHECK(chunked.setLoop(in.data(), S, T));
	Buffer out = makeChannels(2, total);
	const size_t steps[] = {1, 7, 113};
	size_t done = 0, step = 0;
	while (done < total) {
		size_t n = std::min(steps[step++%3], total - done);
		std::vector<double*> ptrs(2);
		for (size_t c = 0; c < 2; ++c) ptrs[c] = out[c].data() + done;
		chunked.render(ptrs.data(), n);
		done += n;
	}
	TASK_CHECK(maxAbsDiff(whole[0], out[0]) == 0.0);
	TASK_CHECK(maxAbsDiff(whole[1], out[1]) == 0.0);
	return 0;
}

int streamReset() {
	const size_t S = 8192, T = 12289, W = 1024;
	Buffer x = makeChannels(2, S);
	makeStreamSource(x, 45);
	std::vector<const double*> in = constPtrs(x);
	LoopStretch loop(2, W, W/4);
	TASK_CHECK(loop.setLoop(in.data(), S, T));
	renderChunks(loop, 2, W/2, 0); // disturb: half a window in
	loop.reset();
	Buffer restarted = renderChunks(loop, 2, T + 100, 0);
	LoopStretch fresh(2, W, W/4);
	TASK_CHECK(fresh.setLoop(in.data(), S, T));
	Buffer expected = renderChunks(fresh, 2, T + 100, 0);
	TASK_CHECK(maxAbsDiff(restarted[0], expected[0]) == 0.0);
	TASK_CHECK(maxAbsDiff(restarted[1], expected[1]) == 0.0);
	// reset also restarts a chunked stream identically
	renderChunks(loop, 2, 1000, 7);
	loop.reset();
	Buffer chunked = renderChunks(loop, 2, T + 100, 113);
	TASK_CHECK(maxAbsDiff(chunked[0], expected[0]) == 0.0);
	TASK_CHECK(maxAbsDiff(chunked[1], expected[1]) == 0.0);
	return 0;
}

int streamReload() {
	const size_t W = 512;
	Buffer x1 = makeChannels(1, 8192);
	makeStreamSource(x1, 30);
	Buffer x2 = makeChannels(1, 4096);
	makeStreamSource(x2, 51);
	std::vector<const double*> in1 = constPtrs(x1), in2 = constPtrs(x2);
	LoopStretch loop(1, W, W/4);
	TASK_CHECK(loop.setLoop(in1.data(), 8192, 12289));
	renderChunks(loop, 1, 1000, 0); // part-way through the first loop
	TASK_CHECK(loop.setLoop(in2.data(), 4096, 6145)); // reload
	Buffer reloaded = renderChunks(loop, 1, 6145 + 500, 0);
	LoopStretch fresh(1, W, W/4);
	TASK_CHECK(fresh.setLoop(in2.data(), 4096, 6145));
	Buffer expected = renderChunks(fresh, 1, 6145 + 500, 0);
	TASK_CHECK(maxAbsDiff(reloaded[0], expected[0]) == 0.0);

	// invalid requests are rejected and the current loop keeps playing
	Buffer before = renderChunks(loop, 1, 500, 0);
	std::vector<double> ok(4096, 0.1), bad(4096, 0.1);
	bad[123] = std::nan("");
	const double *okPtr[] = {ok.data()};
	const double *badPtr[] = {bad.data()};
	const double *nullPtr[] = {nullptr};
	TASK_CHECK(!loop.setLoop(nullptr, 4096, 6145));      // null array
	TASK_CHECK(!loop.setLoop(nullPtr, 4096, 6145));      // null channel
	TASK_CHECK(!loop.setLoop(okPtr, 4*W - 1, 6145));     // source too short
	TASK_CHECK(!loop.setLoop(okPtr, 65537, 6145));       // source too long
	TASK_CHECK(!loop.setLoop(okPtr, 4096, 4*W - 1));     // target too short
	TASK_CHECK(!loop.setLoop(okPtr, 4096, 2047));        // ratio below 0.5
	TASK_CHECK(!loop.setLoop(okPtr, 4096, 8193));        // ratio above 2
	TASK_CHECK(!loop.setLoop(badPtr, 4096, 6145));       // NaN sample
	bad[123] = std::numeric_limits<double>::infinity();
	TASK_CHECK(!loop.setLoop(badPtr, 4096, 6145));       // infinite sample
	Buffer after = renderChunks(loop, 1, 500, 0);
	Buffer expectedMore = renderChunks(fresh, 1, 1000, 0);
	std::vector<double> expectBefore(expectedMore[0].begin(), expectedMore[0].begin() + 500);
	std::vector<double> expectAfter(expectedMore[0].begin() + 500, expectedMore[0].begin() + 1000);
	TASK_CHECK(maxAbsDiff(before[0], expectBefore) == 0.0);
	TASK_CHECK(maxAbsDiff(after[0], expectAfter) == 0.0);
	// boundary-valid requests still work
	TASK_CHECK(loop.setLoop(in2.data(), 4096, 2048));  // ratio exactly 0.5
	TASK_CHECK(loop.setLoop(in2.data(), 4096, 8192));  // ratio exactly 2
	TASK_CHECK(loop.setLoop(in2.data(), 4*W, 4*W));    // minimum lengths
	return 0;
}

int streamInstances() {
	const size_t W = 1024;
	Buffer x1 = makeChannels(2, 8192), x2 = makeChannels(1, 4096);
	makeStreamSource(x1, 30);
	makeStreamSource(x2, 77);
	std::vector<const double*> in1 = constPtrs(x1), in2 = constPtrs(x2);
	LoopStretch a(2, W, W/4), b(1, W, W/4);
	TASK_CHECK(a.setLoop(in1.data(), 8192, 12289));
	TASK_CHECK(b.setLoop(in2.data(), 4096, 8191));
	// interleaved rendering matches each instance rendered solo
	LoopStretch a2(2, W, W/4), b2(1, W, W/4);
	TASK_CHECK(a2.setLoop(in1.data(), 8192, 12289));
	TASK_CHECK(b2.setLoop(in2.data(), 4096, 8191));
	Buffer aSolo = renderChunks(a2, 2, 3000, 0);
	Buffer bSolo = renderChunks(b2, 1, 3000, 0);
	Buffer aOut = makeChannels(2, 3000), bOut = makeChannels(1, 3000);
	const size_t steps[] = {1, 7, 113};
	size_t done = 0, step = 0;
	while (done < 3000) {
		size_t n = std::min(steps[step++%3], 3000 - done);
		std::vector<double*> pa(2), pb(1);
		for (size_t c = 0; c < 2; ++c) pa[c] = aOut[c].data() + done;
		pb[0] = bOut[0].data() + done;
		a.render(pa.data(), n);
		b.render(pb.data(), n);
		done += n;
	}
	TASK_CHECK(maxAbsDiff(aOut[0], aSolo[0]) == 0.0);
	TASK_CHECK(maxAbsDiff(aOut[1], aSolo[1]) == 0.0);
	TASK_CHECK(maxAbsDiff(bOut[0], bSolo[0]) == 0.0);
	return 0;
}

int streamAlloc() {
	const size_t S = 8192, T = 12289, W = 1024;
	Buffer x = makeChannels(2, S);
	makeStreamSource(x, 30);
	std::vector<const double*> in = constPtrs(x);
	LoopStretch loop(2, W, W/4);
	TASK_CHECK(loop.setLoop(in.data(), S, T));
	Buffer out = makeChannels(2, T + 1000);
	std::vector<double*> ptrs = mutPtrs(out);
	// render() must not allocate or free, however it is called
	std::size_t before = g_heapOps;
	loop.render(ptrs.data(), 1);
	loop.render(ptrs.data(), 7);
	loop.render(ptrs.data(), 113);
	loop.render(ptrs.data(), T);
	loop.render(nullptr, 0); // zero-frame call: allowed, does not advance
	TASK_CHECK(g_heapOps == before);
	loop.reset(); // (reset itself is not part of the render measurement)
	before = g_heapOps;
	loop.render(ptrs.data(), 500);
	TASK_CHECK(g_heapOps == before);
	// and the zero-frame call really didn't move the stream
	Buffer rest = renderChunks(loop, 2, 100, 0);
	LoopStretch fresh(2, W, W/4);
	TASK_CHECK(fresh.setLoop(in.data(), S, T));
	renderChunks(fresh, 2, 500, 0);
	Buffer expected = renderChunks(fresh, 2, 100, 0);
	TASK_CHECK(maxAbsDiff(rest[0], expected[0]) == 0.0);
	TASK_CHECK(maxAbsDiff(rest[1], expected[1]) == 0.0);
	return 0;
}

} // namespace

const task_case task_cases[] = {
	{"closure", "wrap", &closureWrap},
	{"closure", "wrap_stereo", &closureWrapStereo},
	{"closure", "identity", &closureIdentity},
	{"closure", "identity_stereo", &closureIdentityStereo},
	{"sound", "tones", &soundTones},
	{"sound", "envelope", &soundEnvelope},
	{"sound", "stereo", &soundStereo},
	{"sound", "half_grid", &soundHalfGrid},
	{"stream", "chunks", &streamChunks},
	{"stream", "reset", &streamReset},
	{"stream", "reload", &streamReload},
	{"stream", "instances", &streamInstances},
	{"stream", "alloc", &streamAlloc},
};
const size_t task_case_count = sizeof(task_cases)/sizeof(task_cases[0]);
