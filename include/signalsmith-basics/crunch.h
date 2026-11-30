/* Copyright 2022+ Signalsmith Audio Ltd. / Geraint Luff
MIT License - see LICENSE.txt and SUPPORT.txt */
#pragma once

#include "signalsmith-dsp/rates.h"
#include "signalsmith-dsp/filters.h"
SIGNALSMITH_DSP_VERSION_CHECK(1, 4, 1)

#include "../stfx/stfx-library.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <utility>
#include <vector>

namespace signalsmith { namespace basics {

// Shared joint-path mean gain used both by the production ADAA chain and by
// the public `crunchPathGain()` entry point.  The integrand is
//   G(x,k) = (1 + sign(x)*k - k*k) / sqrt(1 + x*x)
// averaged over the straight path (x0,k0)->(x1,k1).  The integral is evaluated
// analytically: for narrow cells a convergent power series with exact rational
// moments is used (avoiding catastrophic cancellation of the primitive
// differences), and elsewhere the exact antiderivative differences are formed
// in algebraically stable form.
namespace curve_detail {
	struct CurvePoint {
		std::uint64_t frame = 0;
		double value = 0;
	};
	/// Evaluates a piecewise-linear curve with absolute-frame coordinates, holding beyond the ends.
	inline double evalCurve(const std::vector<CurvePoint> &points, double x) {
		if (points.empty()) return 0;
		if (x <= double(points.front().frame)) return points.front().value;
		if (x >= double(points.back().frame)) return points.back().value;
		std::size_t lo = 0, hi = points.size() - 1;
		while (hi - lo > 1) {
			std::size_t mid = (lo + hi)/2;
			if (double(points[mid].frame) <= x) lo = mid;
			else hi = mid;
		}
		const CurvePoint &p0 = points[lo], &p1 = points[hi];
		double f0 = double(p0.frame), f1 = double(p1.frame);
		return p0.value + (p1.value - p0.value)*((x - f0)/(f1 - f0));
	}

	// Mean of G over an ascending segment [a,b] lying on one side of zero.
	inline double segmentMean(double a, double ka, double b, double kb) {
		if (b < a) {
			std::swap(a, b);
			std::swap(ka, kb);
		}
		if (a == b) {
			double km = 0.5*(ka + kb);
			double k2 = (ka*ka + ka*kb + kb*kb)/3;
			double s = (a < 0) ? -1.0 : 1.0;
			return (1 + s*km - k2)/std::sqrt(1 + a*a);
		}
		double m = b - a;
		double xm = 0.5*(a + b), km = 0.5*(ka + kb);
		double dk = kb - ka;
		double D0 = 1 + xm*xm, r = std::sqrt(D0), h = 0.5*m;
		double s = (xm < 0) ? -1.0 : 1.0;
		if (h <= 0.45*r) {
			// x = xm + h*u with u in [-1,1], k = km + (dk/2)*u.
			// g(u) = 1/sqrt(1+(xm+h*u)^2) = (1/r)*sum c_n u^n, and
			//  (1 + alpha u + beta u^2) g' + (alpha/2 + beta u) g = 0
			// gives the three-term recurrence
			//  c_{n+1} = -(alpha*(n+1/2)*c_n + beta*n*c_{n-1})/(n+1).
			// The moments int_{-1}^{1} u^j du are exact, so this is an analytic
			// series (not sub-sampling); it converges geometrically for h <= 0.45r.
			double alpha = 2*xm*h/D0, beta = h*h/D0;
			double c0 = 1/r;
			double bh = 0.5*dk;
			double P0 = 1 + s*km - km*km;
			double P1 = (s - 2*km)*bh;
			double P2 = -bh*bh;
			double sum = 0, absSum = 0;
			double cPrev = 0, cCur = c0;
			for (int n = 0; n < 2048; ++n) {
				double E0 = (n & 1) ? 0.0 : 2.0/(n + 1);
				double E1 = ((n + 1) & 1) ? 0.0 : 2.0/(n + 2);
				double E2 = ((n + 2) & 1) ? 0.0 : 2.0/(n + 3);
				double term = cCur*(P0*E0 + P1*E1 + P2*E2);
				sum += term;
				absSum += std::abs(term);
				if (n > 8 && std::abs(term) <= 1e-18*(absSum + 1e-300)) break;
				double cNext = -(alpha*(n + 0.5)*cCur + beta*double(n)*cPrev)/double(n + 1);
				cPrev = cCur;
				cCur = cNext;
			}
			return 0.5*sum;
		}
		// Exact antiderivative differences, using cancellation-free forms.
		{
			double B = dk/m, A = ka - B*a;
			double c0 = 1 + s*A - A*A, c1 = s*B - 2*A*B, c2 = -B*B;
			double ra = std::sqrt(1 + a*a), rb = std::sqrt(1 + b*b);
			double dA0 = std::asinh((b - a)*(a + b)/(b*ra + a*rb));
			double dA1 = (b - a)*(a + b)/(ra + rb);
			double dB = (b*b - a*a)*(1 + a*a + b*b)/(b*rb + a*ra);
			double dA2 = 0.5*(dB - dA0);
			return (c0*dA0 + c1*dA1 + c2*dA2)/m;
		}
	}

	/// Joint-path mean gain; same convention as the production ADAA chain.
	inline double pathGain(double x0, double k0, double x1, double k1) {
		if (x0 == x1) {
			double km = 0.5*(k0 + k1);
			double k2 = (k0*k0 + k0*k1 + k1*k1)/3;
			double s = (x0 < 0) ? -1.0 : 1.0;
			return (1 + s*km - k2)/std::sqrt(1 + x0*x0);
		}
		bool n0 = (x0 < 0), n1 = (x1 < 0);
		if (n0 != n1) {
			// Crosses x=0: integrate each side with its own sign, weighted by length.
			double t = x0/(x0 - x1);
			double km = k0 + t*(k1 - k0);
			double L1 = std::abs(x0), L2 = std::abs(x1);
			double g1, g2;
			if (n0) {
				g1 = segmentMean(x0, k0, 0.0, km);
				g2 = segmentMean(0.0, km, x1, k1);
			} else {
				g1 = segmentMean(0.0, km, x0, k0);
				g2 = segmentMean(x1, k1, 0.0, km);
			}
			return (g1*L1 + g2*L2)/(L1 + L2);
		}
		return segmentMean(x0, k0, x1, k1);
	}

	/// Per-effect curve storage, prepared before processing (no allocation later).
	struct CurveState {
		std::vector<CurvePoint> drive, fuzz;
		std::uint64_t frame = 0;
		bool ready = false;
	};
} // curve_detail

template<class BaseEffect>
class CrunchSTFX;

using CrunchFloat = stfx::LibraryEffect<float, CrunchSTFX>;
using CrunchDouble = stfx::LibraryEffect<double, CrunchSTFX>;

template<class BaseEffect>
struct CrunchSTFX : public BaseEffect {
	using typename BaseEffect::Sample;
	using typename BaseEffect::ParamRange;
	using typename BaseEffect::ParamStepped;

	static constexpr int oversampleHalfLatency = 16;
	static constexpr Sample autoGainLevel = 0.1;

	const bool autoGain;

	ParamRange drive{4};//stfx::units::dbToGain(autoGain ? 24 : 12)};
	ParamRange fuzz{0};
	ParamRange toneHz{2000};
	ParamRange cutHz{50};
	ParamRange outGain{1};

	CrunchSTFX(bool autoGain=true) : autoGain(autoGain) {}

	template<class Storage>
	void state(Storage &storage) {
		storage.info("Crunch", "A simple distortion/saturation");
		int version = storage.version(0);
		if (version != 0) return;

		using stfx::units::dbToGain;
		stfx::units::rangeGain(storage.range("drive", drive)
			.info("drive", "pre-distortion input gain")
			.range(dbToGain(-12), 4, dbToGain(40)));
		stfx::units::rangePercent(storage.range("fuzz", fuzz)
			.info("fuzz", "amplitude-independent distortion")
			.range(0, 0.5, 1));
		stfx::units::rangeHz(storage.range("toneHz", toneHz)
			.info("tone", "limits the brightness of the distortion")
			.range(100, 4000, 20000));
		stfx::units::rangeHz(storage.range("cutHz", cutHz)
			.info("cut", "prevents low frequencies from driving the distortion")
			.range(20, 100, 500));

		stfx::units::rangeGain(storage.range("outGain", outGain)
			.info("out", "output gain")
			.range(dbToGain(-12), 1, dbToGain(24)));
	}
	
	template<class Config>
	void configureSTFX(Config &config) {
		channels = config.outputChannels = config.inputChannels;
		config.auxInputs.resize(0);
		config.auxOutputs.resize(0);
		currentSampleRate = config.sampleRate;
		maxProcessBlock = config.maxBlockSize;
		oversampler.resize(int(channels), int(config.maxBlockSize), oversampleHalfLatency, std::min(0.45, 21000/config.sampleRate));
		gainshapers.resize(channels);
		cutFilters.resize(channels);
		toneFilters.resize(channels);
		outputFilters.resize(channels);
		// Workspace for the curve path, sized here so processing never allocates.
		curveCutScratchStride = 2*config.maxBlockSize;
		curveCutScratch.resize(channels*curveCutScratchStride);
	}

	void reset() {
		oversampler.reset();
		for (auto &g : gainshapers) g.reset();
		for (auto &f : cutFilters) f.reset();
		for (auto &f : toneFilters) f.reset();
		for (auto &f : outputFilters) f.reset();
		resetCurveSoundState();
	}

	int latencySamples() const {
		return oversampleHalfLatency*2;
	}
	
	template <class Io, class Config, class Block>
	void processSTFX(Io &io, Config &config, Block &block) {
		auto inputGain = block.smooth(drive);

		double outputGainFrom = outGain.from();
		double outputGainTo = outGain.to();
		if (autoGain) {
			Sample cutRatioFrom = 1 - cutHz.from()/(cutHz.from() + 200);
			Sample averageGainFrom = gainshapers[0].averageGain(autoGainLevel*cutRatioFrom*drive.from());
			outputGainFrom /= drive.from()*averageGainFrom;
			Sample cutRatioTo = 1 - cutHz.to()/(cutHz.to() + 200);
			Sample averageGainTo = gainshapers[0].averageGain(autoGainLevel*cutRatioTo*drive.to());
			outputGainTo /= drive.to()*averageGainTo;
		}
		auto outputGain = block.smooth(outputGainFrom, outputGainTo);
		
		for (size_t c = 0; c < channels; ++c) {
			auto &cutFilter = cutFilters[c];
			cutFilter.highpass(cutHz/(config.sampleRate*2));
			auto &gainshaper = gainshapers[c];
			gainshaper.setFuzzFactor(fuzz);
			auto &toneFilter = toneFilters[c];
			toneFilter.lowpass(toneHz/(config.sampleRate*2));
			auto &outputFilter = outputFilters[c];
			outputFilter.highpass((10 + 40*fuzz)/(config.sampleRate*2)); // more aggressive when fuzz is enabled, since it's very asymmetrical

			oversampler.upChannel(int(c), io.input[c], int(block.length));
			Sample *samples = oversampler[int(c)];
			for (size_t i = 0; i < block.length*2; ++i) {
				double hi = i*0.5;
				Sample x = samples[i]*inputGain.at(hi);
				Sample gain = gainshaper(cutFilter(x))*outputGain.at(hi);
				Sample y = x*toneFilter(gain);
				samples[i] = outputFilter(y);
			}
			oversampler.downChannel(int(c), io.output[c], int(block.length));
		}
	}

	//--------------------------------------------------------------------------------
	// Curve-driven "crunch".  Curve storage is prepared by `prepareCurves()` (which may
	// allocate); `processCurves()` itself never allocates.  The curve clock counts input
	// frames processed since the curves were set / last reset.
	//--------------------------------------------------------------------------------

	/// Returns false (leaving any previous curve state untouched) if the curves are invalid.
	bool prepareCurves(const std::vector<curve_detail::CurvePoint> &driveCurve,
	                   const std::vector<curve_detail::CurvePoint> &fuzzCurve) {
		if (!validateCurve(driveCurve, true) || !validateCurve(fuzzCurve, false)) return false;
		curve_detail::CurveState next;
		next.drive = driveCurve;
		next.fuzz = fuzzCurve;
		next.frame = 0;
		next.ready = true;
		curves = std::move(next);
		resetSoundState();
		return true;
	}

	bool curvesReady() const {
		return curves.ready;
	}

	std::uint64_t curveFrame() const {
		return curves.frame;
	}

	/// Processes configured channels with the current curve clock; advances it by `frames`.
	template<class Inputs, class Outputs>
	void processCurves(Inputs &&inputs, Outputs &&outputs, std::size_t frames) {
		if (!curves.ready || frames == 0) return;
		std::size_t block = frames;
		if (block > maxProcessBlock) block = maxProcessBlock;
		std::size_t pos = 0;
		while (pos < frames) {
			std::size_t n = std::min(block, frames - pos);
			processCurveBlock(inputs, outputs, pos, n);
			pos += n;
		}
		curves.frame += frames;
	}

private:
	static bool validateCurve(const std::vector<curve_detail::CurvePoint> &points, bool isDrive) {
		if (points.empty()) return false;
		for (std::size_t i = 0; i < points.size(); ++i) {
			double v = points[i].value;
			if (!std::isfinite(v)) return false;
			if (isDrive ? !(v > 0) : !(v >= 0 && v <= 1)) return false;
			if (i > 0 && points[i].frame <= points[i - 1].frame) return false;
		}
		return true;
	}

	/// Clears sounding state (but not the prepared curves) and restarts the clock.
	void resetSoundState() {
		resetCurveSoundState();
	}

	void resetCurveSoundState() {
		oversampler.reset();
		for (auto &g : gainshapers) g.reset();
		for (auto &f : cutFilters) f.reset();
		for (auto &f : toneFilters) f.reset();
		for (auto &f : outputFilters) f.reset();
		for (auto &g : gainshapers) {
			g.curvePrevX = 0;
			g.curvePrevFuzz = curves.ready ? curve_detail::evalCurve(curves.fuzz, 0.0) : 0.0;
		}
		curves.frame = 0;
	}

	template<class Inputs, class Outputs>
	void processCurveBlock(Inputs &&inputs, Outputs &&outputs, std::size_t offset, std::size_t length) {
		// Cut/tone/output-gain are fixed during a curve render; drive/fuzz come from the curves.
		double cutFreq = cutHz;
		double toneFreq = toneHz;
		double outputGain = outGain;
		double sampleRate = currentSampleRate;
		std::uint64_t blockFrame = curves.frame + offset;

		for (std::size_t c = 0; c < channels; ++c) {
			auto &cutFilter = cutFilters[c];
			// The cut filter is configured from the static cut Hz (curve mode keeps it fixed).
			cutFilter.highpass(cutFreq/(sampleRate*2));
			auto &gainshaper = gainshapers[c];
			auto &toneFilter = toneFilters[c];
			toneFilter.lowpass(toneFreq/(sampleRate*2));

			oversampler.upChannel(int(c), inputs[c] + offset, int(length));
			Sample *samples = oversampler[int(c)];
			Sample *cutSamples = curveCutScratch.data() + c*curveCutScratchStride;
			for (std::size_t i = 0; i < length*2; ++i) {
				double coord = double(blockFrame) + i*0.5;
				double drive = curve_detail::evalCurve(curves.drive, coord);
				cutSamples[i] = cutFilter(samples[i]*drive);
			}
			// Two oversampled points per frame; the ADAA step's predecessor is the
			// previous oversampled point along the continuous processing time.
			for (std::size_t i = 0; i < length*2; ++i) {
				double coord = double(blockFrame) + i*0.5;
				double fuzz = curve_detail::evalCurve(curves.fuzz, coord);
				double drive = curve_detail::evalCurve(curves.drive, coord);
				double x = cutSamples[i];
				double prevX, prevFuzz;
				if (i > 0) {
					prevX = cutSamples[i - 1];
					prevFuzz = curve_detail::evalCurve(curves.fuzz, coord - 0.5);
				} else {
					prevX = gainshaper.curvePrevX;
					prevFuzz = gainshaper.curvePrevFuzz;
				}
				double gain = curve_detail::pathGain(prevX, prevFuzz, x, fuzz);
				gainshaper.curvePrevX = x;
				gainshaper.curvePrevFuzz = fuzz;
				// Output highpass frequency tracks the fuzz at this point (state retained).
				auto &outputFilter = outputFilters[c];
				outputFilter.highpass((10 + 40*fuzz)/(sampleRate*2));
				double y = samples[i]*drive*toneFilter(gain*outputGain);
				samples[i] = outputFilter(y);
			}
			oversampler.downChannel(int(c), outputs[c] + offset, int(length));
		}
	}

private:
	size_t channels = 0;
	double currentSampleRate = 48000;
	std::size_t maxProcessBlock = 256;
	curve_detail::CurveState curves;
	std::vector<Sample> curveCutScratch;
	std::size_t curveCutScratchStride = 0;
	signalsmith::rates::Oversampler2xFIR<Sample> oversampler;
	struct GainshapeADAA {
		Sample prevX = 0, prevIntegral = 0;
		Sample fuzzPositive = 1, fuzzNegative = 1;
		// Previous oversampled (x,k) for the curve path, along continuous processing time.
		Sample curvePrevX = 0, curvePrevFuzz = 0;

		void setFuzzFactor(Sample k) {
			fuzzPositive = 1 + k - k*k;
			fuzzNegative = 1 - k - k*k;
			prevIntegral = integralGain(prevX);
		}

		Sample gain(Sample x) const {
			Sample fuzzGain = (x >= 0 ? fuzzPositive : fuzzNegative);
			return fuzzGain/std::sqrt(1 + x*x);
		}
		Sample integralGain(Sample x) const {
			if (x >= 0) {
				return fuzzPositive*std::log(std::sqrt(1 + x*x) + x);
			} else { // more accurate if we flip it
				return -fuzzNegative*std::log(std::sqrt(1 + x*x) - x);
			}
		}
		Sample averageGain(Sample range) const {
			// Average gain from 0-range, ignoring fuzz
			return std::log(std::sqrt(1 + range*range) + range)/range;
		}
		static constexpr Sample minDiffX = 1e-4;
	
		void reset() {
			prevX = 0;
			prevIntegral = integralGain(prevX);
		}

		Sample operator()(Sample x) {
			Sample diffX = x - prevX;
			Sample integral = integralGain(x);
			Sample diffIntegral = integral - prevIntegral;
			prevX = x;
			prevIntegral = integral;
			if (std::abs(diffX) < minDiffX) return gain(x);
			return diffIntegral/diffX;
		}
	};
	std::vector<GainshapeADAA> gainshapers;
	using Filter = signalsmith::filters::BiquadStatic<Sample>;
	std::vector<Filter> cutFilters, toneFilters, outputFilters;
};

}} // namespace
