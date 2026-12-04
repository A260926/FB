/* Copyright 2022+ Signalsmith Audio Ltd. / Geraint Luff
MIT License - see LICENSE.txt and SUPPORT.txt */
#pragma once

#include "signalsmith-dsp/rates.h"
#include "signalsmith-dsp/filters.h"
SIGNALSMITH_DSP_VERSION_CHECK(1, 4, 1)

#include "../stfx/stfx-library.h"

#include <cmath>
#include <cstdint>
#include <cstddef>

namespace signalsmith { namespace basics {

template<class BaseEffect>
class CrunchSTFX;

// Analytic mean gain of G(x,k) along a joint (x,k) segment.  Defined in
// src/curve-crunch.cpp (declared publicly in curve-crunch.h); the curve
// processing chain below calls this same function.
double crunchPathGain(double x0, double k0, double x1, double k1);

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
		
		oversampler.resize(int(channels), int(config.maxBlockSize), oversampleHalfLatency, std::min(0.45, 21000/config.sampleRate));
		gainshapers.resize(channels);
		cutFilters.resize(channels);
		toneFilters.resize(channels);
		outputFilters.resize(channels);
	}
	
	void reset() {
		oversampler.reset();
		for (auto &g : gainshapers) g.reset();
		for (auto &f : cutFilters) f.reset();
		for (auto &f : toneFilters) f.reset();
		for (auto &f : outputFilters) f.reset();
		// Curve clock and per-channel ADAA predecessor history restart at
		// frame zero; the prepared curve keyframes themselves are retained.
		curve.resetSound();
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
	
	// ------------------------------------------------------------------
	// Curve-driven path, driven by the public entry points in
	// src/curve-crunch.cpp (declared in curve-crunch.h).  It runs the
	// existing 2x FIR oversampler, cut highpass, joint-path nonlinear gain,
	// tone lowpass and output highpass state chain in the same order as
	// processSTFX(); only drive/fuzz come from the absolute-frame curves
	// and the per-pair ADAA mean is the analytic crunchPathGain().
	// ------------------------------------------------------------------
	struct CurveKey {
		std::uint64_t frame = 0;
		double value = 0.0;
	};
	struct CurveRuntime {
		bool prepared = false;
		double sampleRate = 48000.0;
		std::vector<CurveKey> drive;
		std::vector<CurveKey> fuzz;
		std::uint64_t frame = 0; // absolute input-frame clock, shared by calls
		std::vector<double> prevX; // per channel: last signal entering GainshapeADAA
		std::vector<double> prevK; // per channel: fuzz at the previous oversample point

		// Linear interpolation on absolute frame coordinates, holding the
		// first/last value beyond either endpoint.  Key frames are strictly
		// increasing, so a binary search gives the segment without allocation.
		static double interpolate(const std::vector<CurveKey> &keys, double coord) {
			if (keys.empty()) return 0.0;
			double firstFrame = static_cast<double>(keys.front().frame);
			double lastFrame = static_cast<double>(keys.back().frame);
			if (coord <= firstFrame) return keys.front().value;
			if (coord >= lastFrame) return keys.back().value;
			std::size_t lo = 0, hi = keys.size() - 1;
			while (hi - lo > 1) {
				std::size_t mid = (lo + hi) >> 1;
				if (static_cast<double>(keys[mid].frame) <= coord) lo = mid;
				else hi = mid;
			}
			const CurveKey &a = keys[lo];
			const CurveKey &b = keys[hi];
			double fa = static_cast<double>(a.frame);
			double fb = static_cast<double>(b.frame);
			double t = (coord - fa)/(fb - fa);
			return a.value + t*(b.value - a.value);
		}

		// Clears the clock and per-channel predecessor history.  The prepared
		// keyframes are retained, and the first predecessor is (x=0, k=k(0)).
		void resetSound() {
			frame = 0;
			double k0 = fuzz.empty() ? 0.0 : interpolate(fuzz, 0.0);
			for (double &x : prevX) x = 0.0;
			for (double &k : prevK) k = k0;
		}
	};
	CurveRuntime curve;

	// Copies validated keyframes into prepared storage and sizes the
	// per-channel work history.  Called by setCrunchCurves before processing.
	bool prepareCurveRuntime(std::vector<CurveKey> driveKeys,
	                         std::vector<CurveKey> fuzzKeys, double sampleRate) {
		if (channels == 0) return false; // configure() must run first
		curve.drive = std::move(driveKeys);
		curve.fuzz = std::move(fuzzKeys);
		curve.sampleRate = sampleRate;
		curve.prevX.assign(channels, 0.0);
		curve.prevK.assign(channels, curve.interpolate(curve.fuzz, 0.0));
		curve.frame = 0;
		curve.prepared = true;
		return true;
	}
	std::size_t curveChannelCount() const { return channels; }

	void processCurveSTFX(const double *const *input, double *const *output,
	                      std::size_t length) {
		const double sr = curve.sampleRate;
		const double outGainValue = static_cast<double>(outGain);
		const double cutScaled = static_cast<double>(cutHz)/(sr*2.0);
		const double toneScaled = static_cast<double>(toneHz)/(sr*2.0);
		const double clockBase = static_cast<double>(curve.frame);

		for (std::size_t c = 0; c < channels; ++c) {
			auto &cutFilter = cutFilters[c];
			cutFilter.highpass(cutScaled);
			auto &toneFilter = toneFilters[c];
			toneFilter.lowpass(toneScaled);
			auto &outputFilter = outputFilters[c];

			oversampler.upChannel(static_cast<int>(c), input[c], static_cast<int>(length));
			Sample *samples = oversampler[static_cast<int>(c)];

			// Continuous per-channel ADAA predecessor history.
			double prevX = curve.prevX[c];
			double prevK = curve.prevK[c];

			for (std::size_t i = 0; i < length*2; ++i) {
				// Processing clock: the two oversample points of input frame n
				// take curve coordinates n (i=2n) and n+0.5 (i=2n+1).  This is
				// the chain's own clock; no extra FIR-latency compensation.
				const double coord = clockBase + static_cast<double>(i)*0.5;
				const double driveValue = CurveRuntime::interpolate(curve.drive, coord);
				const double k = CurveRuntime::interpolate(curve.fuzz, coord);

				const Sample x = samples[i]*static_cast<Sample>(driveValue);
				const Sample cutX = cutFilter(x);

				// Mean gain of the joint (x,k) path from the previous oversample
				// point to this one, fed back through the existing tone filter.
				const double meanGain = crunchPathGain(prevX, prevK,
				                                      static_cast<double>(cutX), k);
				// Output highpass tracks fuzz at this point; coefficients change
				// per point while the filter state is never reset.
				outputFilter.highpass((10.0 + 40.0*k)/(sr*2.0));
				const Sample gain = static_cast<Sample>(meanGain)
				                   *static_cast<Sample>(outGainValue);
				const Sample y = x*toneFilter(gain);
				samples[i] = outputFilter(y);

				prevX = static_cast<double>(cutX);
				prevK = k;
			}

			curve.prevX[c] = prevX;
			curve.prevK[c] = prevK;
			oversampler.downChannel(static_cast<int>(c), output[c], static_cast<int>(length));
		}
		curve.frame += static_cast<std::uint64_t>(length);
	}

private:
	size_t channels = 0;
	signalsmith::rates::Oversampler2xFIR<Sample> oversampler;
	struct GainshapeADAA {
		Sample prevX = 0, prevIntegral = 0;
		Sample fuzzPositive = 1, fuzzNegative = 1;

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
