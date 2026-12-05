/* Copyright 2022+ Signalsmith Audio Ltd. / Geraint Luff
MIT License - see LICENSE.txt and SUPPORT.txt */
#pragma once

#include "signalsmith-dsp/rates.h"
#include "signalsmith-dsp/filters.h"
SIGNALSMITH_DSP_VERSION_CHECK(1, 4, 1)

#include "../stfx/stfx-library.h"

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace signalsmith { namespace basics {

// Defined in src/curve-crunch.cpp.  The curve-aware path reaches it through
// the hook below, so a program that only uses the original static API (and
// never links the curve translation unit) still builds.  The hook is set by
// `setCrunchCurves`, which lives in the same translation unit as the
// definition, so the value used in production is exactly `crunchPathGain`.
double crunchPathGain(double x0, double k0, double x1, double k1);
inline double (*crunchPathGainHook)(double, double, double, double) = nullptr;

struct CrunchCurvePoint;

template<class BaseEffect>
struct CrunchSTFX;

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
		// The curve clock and the ADAA predecessor restart, but the prepared
		// curves themselves are retained.
		curveFrame = 0;
		curveFresh = true;
		curveActive = false;
	}
	
	int latencySamples() const {
		return oversampleHalfLatency*2;
	}
	
	// ---- Curve-aware processing --------------------------------------------
	// Prepared (allocated) before processing by the curve API; the curved
	// path below performs no allocation.
	struct CurveSamples {
		std::vector<std::uint64_t> frames;
		std::vector<double> values;
		// `Points` is a container of CrunchCurvePoint; only instantiated from
		// src/curve-crunch.cpp, where the type is complete.
		template<class Points>
		void assign(const Points &points) {
			frames.resize(points.size());
			values.resize(points.size());
			for (size_t i = 0; i < points.size(); ++i) {
				frames[i] = points[i].frame;
				values[i] = points[i].value;
			}
		}
		// Linear interpolation at an absolute frame coordinate, holding
		// beyond either endpoint.
		double at(double coord) const {
			if (frames.empty()) return 0;
			if (coord <= double(frames.front())) return values.front();
			if (coord >= double(frames.back())) return values.back();
			std::size_t lo = 0, hi = frames.size() - 1;
			while (hi - lo > 1) {
				std::size_t mid = (lo + hi)/2;
				if (double(frames[mid]) <= coord) lo = mid;
				else hi = mid;
			}
			double f0 = double(frames[lo]), f1 = double(frames[hi]);
			double t = (coord - f0)/(f1 - f0);
			return values[lo] + (values[hi] - values[lo])*t;
		}
	};

	CurveSamples curveDrive, curveFuzz;
	std::uint64_t curveFrame = 0;
	bool curveFresh = true;
	bool curveActive = false;
	// Per-block pointer workspace, sized once in `setCrunchCurves`.
	std::vector<const double *> curveInPtrs;
	std::vector<double *> curveOutPtrs;

	// Reuses the exact same oversampler, cut/tone/output filters and
	// parameter state as `processSTFX`; only the per-oversampled-point drive
	// and fuzz come from the prepared curves.  Curve coordinate for
	// oversampled point i is `curveFrame + i*0.5` (i.e. n and n+0.5 for
	// input frame n).  Parameters other than drive/fuzz stay fixed.
	template <class Io, class Config, class Block>
	void processSTFXCurves(Io &io, Config &config, Block &block) {
		(void)block;
		Sample outputGain = Sample(outGain.from()); // fixed during a curve render

		for (size_t c = 0; c < channels; ++c) {
			auto &cutFilter = cutFilters[c];
			cutFilter.highpass(cutHz/(config.sampleRate*2));
			auto &gainshaper = gainshapers[c];
			if (curveFresh) gainshaper.prepare(0, Sample(curveFuzz.at(0.0)));
			auto &toneFilter = toneFilters[c];
			toneFilter.lowpass(toneHz/(config.sampleRate*2));
			auto &outputFilter = outputFilters[c];

			oversampler.upChannel(int(c), io.input[c], int(block.length));
			Sample *samples = oversampler[int(c)];
			for (size_t i = 0; i < block.length*2; ++i) {
				const double coord = double(curveFrame) + i*0.5;
				const double d = curveDrive.at(coord);
				const double k = curveFuzz.at(coord);
				const Sample raw = samples[i]*Sample(d);
				// Output highpass frequency at this curve coordinate; the
				// biquad keeps its internal state across reconfiguration.
				outputFilter.highpass((10 + 40*k)/(config.sampleRate*2));

				Sample gain = gainshaper.joint(cutFilter(raw), Sample(k))*outputGain;
				Sample y = raw*toneFilter(gain);
				samples[i] = outputFilter(y);
			}
			oversampler.downChannel(int(c), io.output[c], int(block.length));
		}
		curveFresh = false;
	}

	template <class Io, class Config, class Block>
	void processSTFX(Io &io, Config &config, Block &block) {
		if (curveActive) {
			// A curved block: the clock already covers the current block's
			// coordinate range, and is advanced by the curve API afterwards.
			processSTFXCurves(io, config, block);
			return;
		}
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

private:
	size_t channels = 0;
	signalsmith::rates::Oversampler2xFIR<Sample> oversampler;
	struct GainshapeADAA {
		Sample prevX = 0, prevIntegral = 0;
		Sample prevK = 0; // fuzz at the predecessor point (curve mode)
		Sample fuzz = 0, fuzzPositive = 1, fuzzNegative = 1;

		void setFuzzFactor(Sample k) {
			fuzz = k;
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
			prevK = 0;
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

		// Curve mode: the ADAA predecessor is the previous oversampled point
		// and carries both x and k.  `prepare` seeds it (first block: x=0,
		// k=k(0)); `joint` integrates the mean gain along the joint path.
		void prepare(Sample x0, Sample k0) {
			prevX = x0;
			prevK = k0;
			fuzz = k0;
			fuzzPositive = 1 + k0 - k0*k0;
			fuzzNegative = 1 - k0 - k0*k0;
			prevIntegral = integralGain(prevX);
		}
		Sample joint(Sample x, Sample k) {
			const Sample result = Sample(crunchPathGainHook(prevX, prevK, x, k));
			prevX = x;
			prevK = k;
			return result;
		}
	};
	std::vector<GainshapeADAA> gainshapers;
	using Filter = signalsmith::filters::BiquadStatic<Sample>;
	std::vector<Filter> cutFilters, toneFilters, outputFilters;
};

}} // namespace
