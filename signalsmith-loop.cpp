#include "signalsmith-loop.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <stdexcept>

namespace signalsmith { namespace stretch {

namespace _loop_impl {
	// Nearest integer number of cycles per loop: exact halves (within FP
	// tolerance) go to the lower frequency, signs kept symmetric so a real
	// tone's positive/negative images stay paired.
	inline double snapCycles(double cycles) {
		double a = std::abs(cycles);
		double lo = std::floor(a);
		double m = (a - lo > 0.5 + 1e-9) ? lo + 1 : lo;
		return cycles < 0 ? -m : m;
	}
}

LoopStretch::LoopStretch(size_t channels, size_t window, size_t hop) {
	if (channels != 1 && channels != 2) {
		throw std::invalid_argument("LoopStretch: channels must be 1 or 2");
	}
	if (window != 512 && window != 1024) {
		throw std::invalid_argument("LoopStretch: window must be 512 or 1024");
	}
	if (hop != window/4) {
		throw std::invalid_argument("LoopStretch: hop must be window/4");
	}
	channels_ = channels;
	window_ = window;
	hop_ = hop;
	// Same spectral-analysis kernel as SignalsmithStretch: dynamic STFT with a
	// kaiser window and perfect-reconstruction normalisation.  The extra input
	// history (window/2) lets analysis windows reach half a window before the
	// loop start (and past its end) while streaming the source through.
	stft.configure(channels, channels, window, window/2);
	stft.setInterval(hop, STFT::kaiser);
	stft.reset(0.1);
	stashedOutput = stft.output;
	bands_ = stft.bands();
}

void LoopStretch::loadFrame(size_t frame) {
	for (size_t c = 0; c < channels_; ++c) {
		std::copy_n(planSpectra_.data() + (frame*channels_ + c)*bands_, bands_, stft.spectrum(c));
	}
}

bool LoopStretch::setLoop(const double* const* input, size_t sourceFrames, size_t loopFrames) {
	const size_t W = window_, H = hop_, bands = bands_, ch = channels_;

	// ---- validation (current loop is left untouched on any failure) ----
	if (!input) return false;
	for (size_t c = 0; c < ch; ++c) {
		if (!input[c]) return false;
	}
	if (sourceFrames < 4*W || sourceFrames > 65536) return false;
	if (loopFrames < 4*W) return false;
	// target/source ratio in [0.5, 2] (exact integer comparisons)
	if (2*loopFrames < sourceFrames || loopFrames > 2*sourceFrames) return false;
	for (size_t c = 0; c < ch; ++c) {
		for (size_t i = 0; i < sourceFrames; ++i) {
			if (!std::isfinite(input[c][i])) return false;
		}
	}

	const size_t S = sourceFrames, T = loopFrames;
	// Number of synthesis frames per loop (intervals stay ~hop, last segment included)
	const size_t N = std::max<size_t>(1, (size_t)std::llround((double)T/(double)H));

	// Source/target frame grids (both integer, matched frame-by-frame)
	std::vector<size_t> srcPos(N + 1), outPos(N + 1);
	for (size_t k = 0; k <= N; ++k) {
		srcPos[k] = (size_t)std::llround((double)k*(double)S/(double)N);
		outPos[k] = (size_t)std::llround((double)k*(double)T/(double)N);
	}

	// Copy the source (kept), and build a wrapped view so analysis windows
	// crossing the loop boundary read the looped material directly.
	std::vector<double> srcCopy(ch*S);
	std::vector<double> srcExt(ch*(S + W));
	for (size_t c = 0; c < ch; ++c) {
		std::memcpy(srcCopy.data() + c*S, input[c], S*sizeof(double));
		for (size_t i = 0; i < S + W; ++i) {
			long s = (long)i - (long)(W/2);
			s %= (long)S;
			if (s < 0) s += (long)S;
			srcExt[c*(S + W) + i] = input[c][s];
		}
	}

	// ---- analysis: stream the wrapped source through the shared STFT ----
	std::vector<Complex> spectra(N*ch*bands);
	stft.reset(0.1);
	size_t written = 0; // srcExt index of the next sample to write
	for (size_t k = 0; k < N; ++k) {
		size_t target = srcPos[k] + W; // window covers [srcPos[k], srcPos[k]+W) of srcExt
		size_t n = target - written;
		if (n) {
			for (size_t c = 0; c < ch; ++c) {
				stft.writeInput(c, n, srcExt.data() + c*(S + W) + written);
			}
			stft.moveInput(n);
			written = target;
		}
		stft.analyse(0);
		for (size_t c = 0; c < ch; ++c) {
			std::copy_n(stft.spectrum(c), bands, spectra.data() + (k*ch + c)*bands);
		}
	}

	// ---- spectral peaks on the loop-total energy (same recipe as the stretcher) ----
	std::vector<double> energy(bands, 0.0), smoothed(bands, 0.0);
	for (size_t k = 0; k < N; ++k) {
		for (size_t c = 0; c < ch; ++c) {
			const Complex *frame = spectra.data() + (k*ch + c)*bands;
			for (size_t b = 0; b < bands; ++b) {
				energy[b] += _impl::norm(frame[b]);
			}
		}
	}
	double smoothingBins = (double)stft.fftSamples()/(double)stft.defaultInterval();
	double slew = 1.0/(1.0 + smoothingBins*0.5);
	_impl::smoothEnergyArray(smoothed.data(), energy.data(), bands, slew, 2);
	double maxEnergy = 0;
	for (double e : energy) maxEnergy = std::max(maxEnergy, e);
	// Peak regions must also clear a relative threshold, so window sidelobes of
	// strong components don't become their own (phase-aliased) peaks.
	double peakFloor = maxEnergy*1e-6;
	std::vector<size_t> peaks; // max-energy bin of each peak region
	_impl::findPeakRegions(energy.data(), smoothed.data(), bands, [&](size_t lo, size_t hi, double) {
		size_t pk = lo;
		for (size_t b = lo + 1; b < hi; ++b) {
			if (energy[b] > energy[pk]) pk = b;
		}
		if (energy[pk] > peakFloor) peaks.push_back(pk);
	});
	// No clear peaks (e.g. noise or silence): every bin plans for itself
	if (peaks.empty()) {
		for (size_t b = 0; b < bands; ++b) peaks.push_back(b);
	}
	// Each bin follows its nearest peak (ties go to the lower peak)
	std::vector<size_t> parent(bands, 0);
	for (size_t b = 0; b < bands; ++b) {
		size_t best = 0;
		for (size_t p = 1; p < peaks.size(); ++p) {
			long dBest = std::labs((long)peaks[best] - (long)b);
			long dNew = std::labs((long)peaks[p] - (long)b);
			if (dNew < dBest) best = p;
		}
		parent[b] = best;
	}

	// ---- phase plan: co-ordinate each peak's advance so it closes on the loop ----
	// Each channel's own phase advance is measured (so amplitudes and
	// inter-channel phase differences are preserved), while the snapped
	// loop-total cycle count is shared - taken from the max-energy channel,
	// like the stretcher's peak handling.
	const double twoPi = 2*M_PI;
	const size_t nPeaks = peaks.size();
	std::vector<Complex> turn(ch*N*nPeaks, Complex(1, 0)); // e^{i phi} per channel/frame/peak
	std::vector<double> nat(ch*(N + 1)), rot(ch*(N + 1)), tnat(ch, 0);
	for (size_t pk = 0; pk < nPeaks; ++pk) {
		size_t p = peaks[pk];
		double fbin = stft.binToFreq((double)p);
		size_t refChannel = 0;
		double refEnergy = -1;
		for (size_t c = 0; c < ch; ++c) {
			double e = 0;
			for (size_t k = 0; k < N; ++k) e += _impl::norm(spectra[(k*ch + c)*bands + p]);
			if (e > refEnergy) { refEnergy = e; refChannel = c; }
		}
		for (size_t c = 0; c < ch; ++c) tnat[c] = 0;
		for (size_t k = 1; k <= N; ++k) { // frame N is frame 0 of the next loop
			size_t k1 = (k == N) ? 0 : k;
			double a = (double)(srcPos[k] - srcPos[k - 1]);
			double d = (double)(outPos[k] - outPos[k - 1]);
			for (size_t c = 0; c < ch; ++c) {
				Complex twist = _impl::rotation(spectra[(k1*ch + c)*bands + p], spectra[((k - 1)*ch + c)*bands + p]);
				double r = std::arg(twist);
				double dev = _impl::wrapPhase(r - twoPi*fbin*a);
				double nk = (twoPi*fbin*a + dev)*(d/a); // natural output advance
				rot[c*(N + 1) + k] = r;
				nat[c*(N + 1) + k] = nk;
				tnat[c] += nk;
			}
		}
		// Snap the loop-total advance to the nearest integer number of cycles
		// (exact halves go to the lower frequency, signs kept symmetric).
		double m = _loop_impl::snapCycles(tnat[refChannel]/twoPi);
		for (size_t c = 0; c < ch; ++c) {
			double correction = twoPi*m - tnat[c];
			double acc = 0;
			for (size_t k = 1; k < N; ++k) {
				double d = (double)(outPos[k] - outPos[k - 1]);
				acc = _impl::wrapPhase(acc + nat[c*(N + 1) + k] + correction*d/(double)T - rot[c*(N + 1) + k]);
				turn[(c*N + k)*nPeaks + pk] = std::polar(1.0, acc);
			}
		}
	}

	// Apply the per-frame corrections to each channel's own analysed spectrum.
	for (size_t k = 1; k < N; ++k) {
		for (size_t c = 0; c < ch; ++c) {
			Complex *frame = spectra.data() + (k*ch + c)*bands;
			const Complex *turnK = turn.data() + (c*N + k)*nPeaks;
			for (size_t b = 0; b < bands; ++b) {
				frame[b] = _impl::mul(frame[b], turnK[parent[b]]);
			}
		}
	}

	// ---- synthesis grid ----
	std::vector<ptrdiff_t> frameStart(N);
	for (size_t k = 0; k < N; ++k) {
		frameStart[k] = (ptrdiff_t)outPos[k] - (ptrdiff_t)(W/2);
	}
	size_t firstFrame = 0;
	while (firstFrame < N && frameStart[firstFrame] < 0) ++firstFrame;

	// ---- commit the plan (pre-roll below renders through it) ----
	sourceFrames_ = S;
	loopFrames_ = T;
	frameCount_ = N;
	firstFrame_ = firstFrame;
	sourceCopy_ = std::move(srcCopy);
	planSpectra_ = std::move(spectra);
	frameStart_ = std::move(frameStart);

	// ---- pre-roll: synthesise the frames overlapping loop position 0, so the
	// first rendered sample already sits in the steady overlap-add state ----
	stft.reset(0.0);
	stft.moveOutput(W - stft.defaultInterval()); // undo reset()'s interval step
	std::vector<std::pair<size_t, size_t>> preRoll; // (STFT-time position, frame)
	for (long j = -1; j <= 0; ++j) {
		for (size_t k = 0; k < N; ++k) {
			long t = (long)W + j*(long)T + (long)frameStart_[k];
			if (t > 0 && t < (long)W) preRoll.emplace_back((size_t)t, k);
		}
	}
	std::stable_sort(preRoll.begin(), preRoll.end());
	size_t current = 0;
	for (auto &occ : preRoll) {
		stft.moveOutput(occ.first - current);
		current = occ.first;
		loadFrame(occ.second);
		stft.synthesise();
	}
	stft.moveOutput(W - current);

	stashedOutput = stft.output;
	ready_ = true;
	reset();
	return true;
}

void LoopStretch::render(double* const* output, size_t frames) {
	if (!frames || !output) return;
	for (size_t c = 0; c < channels_; ++c) {
		if (!output[c]) return;
	}
	if (!ready_) {
		for (size_t c = 0; c < channels_; ++c) {
			std::fill_n(output[c], frames, 0.0);
		}
		return;
	}
	const size_t W = window_, T = loopFrames_, N = frameCount_;
	size_t produced = 0;
	while (produced < frames) {
		if (renderT_ >= nextFrameStart_) {
			loadFrame(nextFrame_);
			stft.synthesise();
			if (++nextFrame_ == N) {
				nextFrame_ = 0;
				loopBase_ += T;
			}
			nextFrameStart_ = (size_t)((ptrdiff_t)W + (ptrdiff_t)loopBase_ + frameStart_[nextFrame_]);
			continue;
		}
		size_t chunk = std::min(frames - produced, nextFrameStart_ - renderT_);
		for (size_t c = 0; c < channels_; ++c) {
			stft.readOutput(c, chunk, output[c] + produced);
		}
		stft.moveOutput(chunk);
		renderT_ += chunk;
		produced += chunk;
	}
}

void LoopStretch::reset() {
	if (!ready_) return;
	stft.output = stashedOutput;
	renderT_ = window_;
	loopBase_ = 0;
	nextFrame_ = firstFrame_;
	nextFrameStart_ = (size_t)((ptrdiff_t)window_ + frameStart_[firstFrame_]);
}

}} // namespace
