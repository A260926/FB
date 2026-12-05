#ifndef SIGNALSMITH_STEMS_H
#define SIGNALSMITH_STEMS_H

// Signalsmith Stems: multi-stem time-stretching driven by one shared mix reference.
//
// Every physical channel is first summed across all stems to form that channel's
// mix reference.  The reference is then time-stretched exactly like an instance of
// SignalsmithStretch<Sample> configured with the same number of channels, seed and
// call sequence -- so the appended mix channels are identical to that class.
//
// At every synthesis window and every native (integer) FFT bin, let X be the
// reference's current analysis spectrum and Y the reference spectrum about to be
// synthesised.  Each stem's own analysis spectrum A is transferred with the same
// complex gain G = Y / X, and the result is synthesised.  Because analysis and
// synthesis are linear, summing the stems reproduces the reference:
//
//     sum_s (G * A_s) = G * (sum_s A_s) = G * X = Y
//
// No stem ever chooses its own spectral peaks or advances its own phase, and nothing
// is separated in the time domain by per-stem volume.  If X is exactly zero (or the
// division would underflow/overflow), the last non-zero gain for that physical
// channel and bin is reused (initially 1).  A zero reference can be the result of
// non-zero, anti-phase stems; those stems are still analysed, transferred and
// synthesised (they simply cancel in the sum).
//
// Only pitch-preserving time-stretching is exposed: no transpose, formant or custom
// frequency map is offered, so the shared transfer never introduces non-integer-bin
// interpolation on its own.

#include "signalsmith-stretch.h"
#include "signalsmith-linear/stft.h"

#include <vector>
#include <algorithm>
#include <complex>
#include <cmath>
#include <limits>
#include <random>
#include <cstddef>
#include <type_traits>

namespace signalsmith { namespace stretch {

template<typename Sample=float>
class SignalsmithStems {
public:
	using Complex = std::complex<Sample>;
	using Reference = SignalsmithStretch<Sample>;

	// Inputs are `stems*channels` planar streams ordered `stem*channels + channel`.
	// Outputs are the same `stems*channels` streams followed by `channels` mix
	// reference streams (one per physical channel).  Input/output regions must not
	// overlap (the caller owns that constraint).
	explicit SignalsmithStems(long seed) : randomEngine(seed) {}
	SignalsmithStems() : randomEngine(std::random_device{}()) {}

	SignalsmithStems(const SignalsmithStems &) = delete;
	SignalsmithStems & operator=(const SignalsmithStems &) = delete;

	// Parameters and time meanings match `SignalsmithStretch::configure(channels, ...)`.
	void configure(int nStems, int nChannels, int blockSamples, int intervalSamples, bool splitComputation=false) {
		if (nStems <= 0 || nChannels <= 0 || blockSamples <= 0 || intervalSamples <= 0) return;

		stems = nStems;
		channels = nChannels;
		blockSamples_ = blockSamples;
		intervalSamples_ = intervalSamples;
		_splitComputation = splitComputation;
		stftChannels = channels*(stems + 1);

		// Same STFT configuration as SignalsmithStretch, with `channels` mix
		// reference streams first and then one stream per stem channel.  We drive the
		// reference channels on exactly the original logical step schedule.
		stft.configure(stftChannels, stftChannels, blockSamples, intervalSamples + 1);
		stft.setInterval(intervalSamples, STFT::kaiser);
		stft.reset(Sample(0.1));
		stashedInput = stft.input;
		stashedOutput = stft.output;

		bands = int(stft.bands());
		_channelBands.assign(bands*channels, Band());
		channelPredictions.resize(channels*bands);
		outputMap.resize(bands);

		stemsAnalysis.assign(stems*channels*bands, Complex(0));
		lastG.assign(channels*bands, Complex(1, 0));

		tmpBuffer.resize(blockSamples + intervalSamples);

		// The DynamicSTFT used here is instantiated with `splitComputation=false`
		// (exactly as in SignalsmithStretch), so its logical step count is simply one
		// per reference stream regardless of the runtime `_splitComputation` flag.
		refAnalyseUnits = channels;
		refSynthesiseUnits = channels;

		blockProcess = BlockProcess();
		prevInputOffset = -1;
		silenceCounter = 0;
		silenceFirst = true;
		didSeek = false;
		seekTimeFactor = 1;
		configured_ = true;
	}

	bool configured() const { return configured_; }

	// Query the current configuration.
	int blockSamples() const { return blockSamples_; }
	int intervalSamples() const { return intervalSamples_; }
	bool splitComputation() const { return _splitComputation; }
	int stemCount() const { return stems; }
	int channelCount() const { return channels; }

	int inputLatency() const {
		if (!configured_) return 0;
		return int(stft.analysisLatency());
	}
	int outputLatency() const {
		if (!configured_) return 0;
		return int(stft.synthesisLatency() + _splitComputation*stft.defaultInterval());
	}

	// Clear audio state and the transfer-gain history, keeping the configuration.
	void reset() {
		if (!configured_) return;
		stft.reset(Sample(0.1));
		stashedInput = stft.input;
		stashedOutput = stft.output;

		prevInputOffset = -1;
		_channelBands.assign(_channelBands.size(), Band());
		channelPredictions.assign(channelPredictions.size(), Prediction());
		silenceCounter = 0;
		silenceFirst = true;
		didSeek = false;
		seekTimeFactor = 1;
		blockProcess = BlockProcess();
		std::fill(lastG.begin(), lastG.end(), Complex(1, 0));
		std::fill(stemsAnalysis.begin(), stemsAnalysis.end(), Complex(0));
	}

	// Feed input history for seeking.  `inputs` has `stems*channels` planar streams.
	// The input history is replaced in the same way as `SignalsmithStretch::seek()`.
	template<class Inputs>
	void seek(Inputs &&inputs, int inputSamples, double playbackRate) {
		if (!configured_) return;
		int size = blockSamples_ + intervalSamples_;
		int startIndex = std::max(0, inputSamples - size);
		int padStart = size + startIndex - inputSamples;

		Sample mixEnergy = 0;
		for (int i = startIndex; i < inputSamples; ++i) {
			for (int c = 0; c < channels; ++c) {
				Sample sum = 0;
				for (int s = 0; s < stems; ++s) {
					Sample v = inputs[s*channels + c][i];
					sum += v;
				}
				mixEnergy += sum*sum;
			}
		}

		// Write the same history to every STFT stream: first the per-physical-channel
		// mix, then the individual stems.  Prefix padding is zeros, matching a freshly
		// resized buffer in the original.
		for (int r = 0; r < stftChannels; ++r) {
			Sample *buf = tmpBuffer.data();
			for (int i = 0; i < padStart; ++i) buf[i] = 0;
			for (int i = startIndex; i < inputSamples; ++i) {
				if (r < channels) {
					Sample sum = 0;
					for (int s = 0; s < stems; ++s) sum += inputs[s*channels + r][i];
					buf[(i - startIndex) + padStart] = sum;
				} else {
					int sc = r - channels;
					buf[(i - startIndex) + padStart] = inputs[sc][i];
				}
			}
			stft.writeInput(r, size, buf);
		}
		stft.moveInput(size);

		// Silence bookkeeping follows the mix reference (as in SignalsmithStretch).
		if (mixEnergy >= noiseFloor) {
			silenceCounter = 0;
			silenceFirst = true;
		}
		didSeek = true;
		// Matches `SignalsmithStretch::seek()` including its double-precision maths.
		seekTimeFactor = Sample((playbackRate*stft.defaultInterval() > 1)
			? 1.0/playbackRate
			: double(stft.defaultInterval()));
	}

	// Process one block.  Outputs hold the stems first, then the mix reference.
	template<class Inputs, class Outputs>
	void process(Inputs &&inputs, int inputSamples, Outputs &&outputs, int outputSamples) {
		if (!configured_) return;

		// Explicitly reject unsupported non-finite input.  The block is not consumed
		// (the internal state is left untouched) and the output is silenced, so an
		// unsupported input can never leak non-finite results into the streams.
		for (int i = 0; i < inputSamples; ++i) {
			for (int s = 0; s < stems; ++s) {
				for (int c = 0; c < channels; ++c) {
					if (!std::isfinite(static_cast<double>(inputs[s*channels + c][i]))) {
						for (int r = 0; r < stftChannels; ++r) {
							auto &&outputChannel = outputs[outputChannelIndex(r)];
							for (int j = 0; j < outputSamples; ++j) outputChannel[j] = 0;
						}
						return;
					}
				}
			}
		}

		// Energy of the physical-channel mix and of the individual stems.
		Sample mixEnergy = 0, stemEnergy = 0;
		for (int i = 0; i < inputSamples; ++i) {
			for (int c = 0; c < channels; ++c) {
				Sample sum = 0;
				for (int s = 0; s < stems; ++s) sum += inputs[s*channels + c][i];
				mixEnergy += sum*sum;
			}
			for (int s = 0; s < stems; ++s) {
				for (int c = 0; c < channels; ++c) {
					Sample v = inputs[s*channels + c][i];
					stemEnergy += v*v;
				}
			}
		}

		int prevCopiedInput = 0;
		auto copyInput = [&](int toIndex) {
			int length = std::min<int>(blockSamples_ + intervalSamples_, toIndex - prevCopiedInput);
			int offset = toIndex - length;
			Sample *buf = tmpBuffer.data();
			for (int c = 0; c < channels; ++c) {
				for (int i = 0; i < length; ++i) {
					Sample sum = 0;
					for (int s = 0; s < stems; ++s) sum += inputs[s*channels + c][i + offset];
					buf[i] = sum;
				}
				stft.writeInput(c, length, buf);
			}
			for (int s = 0; s < stems; ++s) {
				for (int c = 0; c < channels; ++c) {
					for (int i = 0; i < length; ++i) buf[i] = inputs[s*channels + c][i + offset];
					stft.writeInput(channels + s*channels + c, length, buf);
				}
			}
			stft.moveInput(length);
			prevCopiedInput = toIndex;
		};

		// General silence is only possible when the stems themselves are silent.  A
		// mix that happens to be zero (e.g. anti-phase stems) is still processed.
		bool allSilent = (mixEnergy < noiseFloor) && (stemEnergy < noiseFloor);
		if (allSilent) {
			if (silenceCounter >= 2*stft.blockSamples()) {
				if (silenceFirst) {
					silenceFirst = false;
					blockProcess = BlockProcess();
					for (auto &b : _channelBands) {
						b.input = b.prevInput = b.output = 0;
						b.inputEnergy = 0;
					}
					std::fill(stemsAnalysis.begin(), stemsAnalysis.end(), Complex(0));
				}
				if (inputSamples > 0) {
					for (int outputIndex = 0; outputIndex < outputSamples; ++outputIndex) {
						int inputIndex = outputIndex%inputSamples;
						for (int c = 0; c < channels; ++c) {
							Sample sum = 0;
							for (int s = 0; s < stems; ++s) sum += inputs[s*channels + c][inputIndex];
							outputs[stems*channels + c][outputIndex] = sum;
						}
						for (int s = 0; s < stems; ++s) {
							for (int c = 0; c < channels; ++c) {
								outputs[s*channels + c][outputIndex] = inputs[s*channels + c][inputIndex];
							}
						}
					}
				} else {
					for (int r = 0; r < stftChannels; ++r) {
						auto &&outputChannel = outputs[outputChannelIndex(r)];
						for (int outputIndex = 0; outputIndex < outputSamples; ++outputIndex) outputChannel[outputIndex] = 0;
					}
				}
				copyInput(inputSamples);
				return;
			} else {
				silenceCounter += inputSamples;
			}
		} else {
			silenceCounter = 0;
			silenceFirst = true;
		}

		for (int outputIndex = 0; outputIndex < outputSamples; ++outputIndex) {
			bool newBlock = blockProcess.samplesSinceLast >= stft.defaultInterval();
			if (newBlock) {
				blockProcess.step = 0;
				blockProcess.steps = 0;
				blockProcess.samplesSinceLast = 0;

				int inputOffset = static_cast<int>(std::round(outputIndex*Sample(inputSamples)/outputSamples));
				int inputInterval = inputOffset - prevInputOffset;
				prevInputOffset = inputOffset;

				copyInput(inputOffset);
				stashedInput = stft.input;
				if (_splitComputation) {
					stashedOutput = stft.output;
					stft.moveOutput(stft.defaultInterval());
				}

				blockProcess.newSpectrum = didSeek || (inputInterval > 0);
				if (blockProcess.newSpectrum) {
					blockProcess.reanalysePrev = didSeek || std::abs(inputInterval - int(stft.defaultInterval())) > 1;
					if (blockProcess.reanalysePrev) blockProcess.steps += refAnalyseUnits + 1;
					blockProcess.steps += refAnalyseUnits + 1;
				}

				blockProcess.timeFactor = didSeek ? seekTimeFactor : stft.defaultInterval()/static_cast<Sample>(std::max(1, inputInterval));
				didSeek = false;

				updateProcessSpectrumSteps();
				blockProcess.steps += processSpectrumSteps;
				blockProcess.steps += refSynthesiseUnits + 1;
			}

			size_t processToStep = newBlock ? blockProcess.steps : 0;
			if (_splitComputation) {
				Sample processRatio = Sample(blockProcess.samplesSinceLast + 1)/stft.defaultInterval();
				processToStep = std::min(blockProcess.steps, static_cast<size_t>((blockProcess.steps + 0.999f)*processRatio));
			}

			while (blockProcess.step < processToStep) {
				size_t step = blockProcess.step++;

				if (blockProcess.newSpectrum) {
					if (blockProcess.reanalysePrev) {
						if (step < size_t(refAnalyseUnits)) {
							// Only the reference needs the previous-input spectrum; the
							// stem analysis is not overwritten here.
							stashedInput.swap(stft.input);
							stft.analyseStep(step, stft.defaultInterval());
							stashedInput.swap(stft.input);
							continue;
						}
						step -= refAnalyseUnits;
						if (step < 1) {
							for (int c = 0; c < channels; ++c) {
								auto channelBands = bandsForChannel(c);
								auto *spectrumBands = stft.spectrum(c);
								for (int b = 0; b < bands; ++b) channelBands[b].prevInput = spectrumBands[b];
							}
							continue;
						}
						step -= 1;
					}

					if (step < size_t(refAnalyseUnits)) {
						stashedInput.swap(stft.input);
						analyseLogicalUnit(step);
						stashedInput.swap(stft.input);
						continue;
					}
					step -= refAnalyseUnits;
					if (step < 1) {
						// Publish the reference spectra and keep the matching stem analysis.
						for (int c = 0; c < channels; ++c) {
							auto channelBands = bandsForChannel(c);
							auto *spectrumBands = stft.spectrum(c);
							for (int b = 0; b < bands; ++b) channelBands[b].input = spectrumBands[b];
						}
						for (int s = 0; s < stems; ++s) {
							for (int c = 0; c < channels; ++c) {
								int stream = channels + s*channels + c;
								auto *spectrumBands = stft.spectrum(stream);
								Complex *dst = stemsAnalysis.data() + (s*channels + c)*bands;
								for (int b = 0; b < bands; ++b) dst[b] = spectrumBands[b];
							}
						}
						continue;
					}
					step -= 1;
				}

				if (step < processSpectrumSteps) {
					processSpectrum(step);
					continue;
				}
				step -= processSpectrumSteps;

				if (step < 1) {
					// Reference spectrum Y is about to be synthesised.  Applying the same
					// complex transfer to each stem analysis keeps the sum equal to Y.
					for (int c = 0; c < channels; ++c) {
						auto channelBands = bandsForChannel(c);
						auto *spectrumBands = stft.spectrum(c);
						for (int b = 0; b < bands; ++b) {
							Complex X = channelBands[b].input;
							Complex Y = channelBands[b].output;
							Complex G = transferGain(c, b, X, Y);
							for (int s = 0; s < stems; ++s) {
								int stream = channels + s*channels + c;
								const Complex *ana = stemsAnalysis.data() + (s*channels + c)*bands;
								stft.spectrum(stream)[b] = G*ana[b];
							}
							spectrumBands[b] = Y;
						}
					}
					continue;
				}
				step -= 1;

				if (step < size_t(refSynthesiseUnits)) {
					synthesiseLogicalUnit(step);
					continue;
				}
			}

			++blockProcess.samplesSinceLast;
			if (_splitComputation) stashedOutput.swap(stft.output);
			for (int r = 0; r < stftChannels; ++r) {
				Sample v = 0;
				stft.readOutput(r, 1, &v);
				outputs[outputChannelIndex(r)][outputIndex] = v;
			}
			stft.moveOutput(1);
			if (_splitComputation) stashedOutput.swap(stft.output);
		}

		copyInput(inputSamples);
		prevInputOffset -= inputSamples;
	}

	// Read the remaining output, providing no further input.  Follows
	// `SignalsmithStretch::flush()`: for anything beyond one interval the input is
	// zero-padded; the final interval gets the original finite-tail treatment for
	// every stem and mix stream.
	template<class Outputs>
	void flush(Outputs &&outputs, int outputSamples, Sample playbackRate=0) {
		if (!configured_) return;
		struct Zeros {
			struct Channel {
				Sample operator[](int) const { return 0; }
			};
			Channel operator[](int) const { return {}; }
		} zeros;

		int outputBlock = std::max<int>(0, outputSamples - intervalSamples_);
		if (outputBlock > 0) process(zeros, int(outputBlock*playbackRate), outputs, outputBlock);

		int tailSamples = outputSamples - outputBlock; // at most one interval
		stft.finishOutput(1);
		for (int r = 0; r < stftChannels; ++r) {
			auto &&outputChannel = outputs[outputChannelIndex(r)];
			stft.readOutput(r, tailSamples, tmpBuffer.data());
			for (int i = 0; i < tailSamples; ++i) outputChannel[outputBlock + i] = tmpBuffer[i];
			stft.readOutput(r, tailSamples, tailSamples, tmpBuffer.data());
			for (int i = 0; i < tailSamples; ++i) outputChannel[outputBlock + tailSamples - 1 - i] -= tmpBuffer[i];
		}
		stft.reset(Sample(0.1f));
		for (int c = 0; c < channels; ++c) {
			auto channelBands = bandsForChannel(c);
			for (int b = 0; b < bands; ++b) channelBands[b].prevInput = channelBands[b].output = 0;
		}
		std::fill(lastG.begin(), lastG.end(), Complex(1, 0));
		std::fill(stemsAnalysis.begin(), stemsAnalysis.end(), Complex(0));
	}

private:
	using STFT = signalsmith::linear::DynamicSTFT<Sample, false, true>;
	STFT stft;
	typename STFT::Input stashedInput;
	typename STFT::Output stashedOutput;

	bool configured_ = false;
	int stems = 0, channels = 0, stftChannels = 0;
	int blockSamples_ = 0, intervalSamples_ = 0;
	int bands = 0;
	int refAnalyseUnits = 0, refSynthesiseUnits = 0;
	bool _splitComputation = false;

	static constexpr Sample noiseFloor{Sample(1e-15)};
	static constexpr Sample maxCleanStretch{Sample(2)};

	// ---- reference phase-vocoder state (same maths as SignalsmithStretch) ----
	struct Band {
		Complex input, prevInput{0};
		Complex output{0};
		Sample inputEnergy;
	};
	std::vector<Band> _channelBands;
	Band * bandsForChannel(int c) {
		return _channelBands.data() + c*bands;
	}
	template<Complex Band::*member>
	Complex getBand(int c, int index) {
		if (index < 0 || index >= bands) return 0;
		return _channelBands[index + c*bands].*member;
	}
	template<Complex Band::*member>
	Complex getFractional(int c, int lowIndex, Sample fractional) {
		Complex low = getBand<member>(c, lowIndex);
		Complex high = getBand<member>(c, lowIndex + 1);
		return low + (high - low)*fractional;
	}
	template<Complex Band::*member>
	Complex getFractional(int c, Sample inputIndex) {
		int lowIndex = static_cast<int>(std::floor(inputIndex));
		Sample fracIndex = inputIndex - lowIndex;
		return getFractional<member>(c, lowIndex, fracIndex);
	}

	struct PitchMapPoint { Sample inputBin, freqGrad; };
	std::vector<PitchMapPoint> outputMap;

	struct Prediction {
		Sample energy = 0;
		Complex input;
		Complex makeOutput(Complex phase) {
			Sample phaseNorm = _impl::norm(phase);
			if (phaseNorm <= noiseFloor) {
				phase = input;
				phaseNorm = _impl::norm(input) + noiseFloor;
			}
			return phase*std::sqrt(energy/phaseNorm);
		}
	};
	std::vector<Prediction> channelPredictions;
	Prediction * predictionsForChannel(int c) {
		return channelPredictions.data() + c*bands;
	}

	std::default_random_engine randomEngine;
	size_t processSpectrumSteps = 0;
	static constexpr size_t splitMainPrediction = 8;

	struct BlockProcess {
		size_t samplesSinceLast = std::numeric_limits<size_t>::max();
		size_t steps = 0;
		size_t step = 0;
		bool newSpectrum = false;
		bool reanalysePrev = false;
		Sample timeFactor = 1;
	};
	BlockProcess blockProcess;
	int prevInputOffset = -1;
	bool didSeek = false;
	Sample seekTimeFactor = 1;
	size_t silenceCounter = 0;
	bool silenceFirst = true;

	std::vector<Complex> stemsAnalysis; // [stem*channels + channel][bin]
	std::vector<Complex> lastG;         // [channel][bin]
	std::vector<Sample> tmpBuffer;

	// STFT stream order: [0, channels) are the mix reference; then
	// channels + stem*channels + channel are the stem streams.
	int outputChannelIndex(int stream) const {
		if (stream < channels) return stems*channels + stream;
		return stream - channels;
	}

	// Shared complex transfer gain for (channel, bin).  Zero/non-finite division
	// keeps the last usable gain, starting at 1.
	Complex transferGain(int c, int b, const Complex &X, const Complex &Y) {
		Complex &last = lastG[c*bands + b];
		using Wide = typename std::conditional<(sizeof(Sample) <= 4), double, long double>::type;
		Wide xr = Wide(X.real()), xi = Wide(X.imag());
		Wide x2 = xr*xr + xi*xi;
		if (x2 > 0 && std::isfinite(x2)) {
			Wide yr = Wide(Y.real()), yi = Wide(Y.imag());
			Wide dr = (yr*xr + yi*xi)/x2;
			Wide di = (yi*xr - yr*xi)/x2;
			if (std::isfinite(dr) && std::isfinite(di)) {
				Sample gr = Sample(dr), gi = Sample(di);
				if (std::isfinite(gr) && std::isfinite(gi)) {
					last = Complex(gr, gi);
					return last;
				}
			}
		}
		return last;
	}

	void updateProcessSpectrumSteps() {
		processSpectrumSteps = 0;
		if (blockProcess.newSpectrum) processSpectrumSteps += channels;
		processSpectrumSteps += 1; // input energies + identity output map
		processSpectrumSteps += channels; // preliminary phase-vocoder prediction
		processSpectrumSteps += splitMainPrediction;
		if (blockProcess.newSpectrum) processSpectrumSteps += 1; // input -> prevInput
	}

	Sample bandToFreq(Sample b) const { return stft.binToFreq(b); }

	// One logical analysis unit: the reference stream plus its stem streams.
	void analyseLogicalUnit(size_t logicalStep) {
		int c = int(logicalStep);
		stft.analyseStep(logicalStep);
		for (int s = 0; s < stems; ++s) {
			int stream = channels + s*channels + c;
			stft.analyseStep(size_t(stream));
		}
	}

	// One logical synthesis unit: the reference stream plus its stem streams.
	void synthesiseLogicalUnit(size_t logicalStep) {
		stft.synthesiseStep(logicalStep);
		int c = int(logicalStep);
		for (int s = 0; s < stems; ++s) {
			int stream = channels + s*channels + c;
			stft.synthesiseStep(size_t(stream));
		}
	}

	void processSpectrum(size_t step) {
		Sample timeFactor = blockProcess.timeFactor;
		Sample smoothingBins = Sample(stft.fftSamples())/stft.defaultInterval();
		int longVerticalStep = static_cast<int>(std::round(smoothingBins));
		timeFactor = std::max<Sample>(timeFactor, 1/maxCleanStretch);
		bool randomTimeFactor = (timeFactor > maxCleanStretch);
		std::uniform_real_distribution<Sample> timeFactorDist(maxCleanStretch*2*randomTimeFactor - timeFactor, timeFactor);

		if (blockProcess.newSpectrum) {
			if (step < size_t(channels)) {
				int c = int(step);
				auto bins = bandsForChannel(c);

				Complex rot = std::polar(Sample(1), bandToFreq(0)*stft.defaultInterval()*Sample(2*M_PI));
				Sample freqStep = bandToFreq(1) - bandToFreq(0);
				Complex rotStep = std::polar(Sample(1), freqStep*stft.defaultInterval()*Sample(2*M_PI));

				for (int b = 0; b < bands; ++b) {
					auto &bin = bins[b];
					bin.output = _impl::mul(bin.output, rot);
					bin.prevInput = _impl::mul(bin.prevInput, rot);
					rot = _impl::mul(rot, rotStep);
				}
				return;
			}
			step -= channels;
		}

		if (step-- == 0) {
			// No pitch-shift: identity output map, native integer bins only.
			for (int c = 0; c < channels; ++c) {
				auto bins = bandsForChannel(c);
				for (int b = 0; b < bands; ++b) bins[b].inputEnergy = _impl::norm(bins[b].input);
			}
			for (int b = 0; b < bands; ++b) outputMap[b] = {Sample(b), 1};
			return;
		}

		// Preliminary output prediction from the phase vocoder.
		if (step < size_t(channels)) {
			int c = int(step);
			Band *bins = bandsForChannel(c);
			auto *predictions = predictionsForChannel(c);
			for (int b = 0; b < bands; ++b) {
				Prediction &prediction = predictions[b];
				Sample prevEnergy = prediction.energy;
				prediction.energy = bins[b].inputEnergy;
				prediction.input = bins[b].input;

				auto &outputBin = bins[b];
				Complex freqTwist = _impl::mul<true>(prediction.input, bins[b].prevInput);
				Complex phase = _impl::mul(outputBin.output, freqTwist);
				outputBin.output = phase/(std::max(prevEnergy, prediction.energy) + noiseFloor);
			}
			return;
		}
		step -= channels;

		if (step < splitMainPrediction) {
			size_t chunk = step;
			int startB = int(bands*chunk/splitMainPrediction);
			int endB = int(bands*(chunk + 1)/splitMainPrediction);
			for (int b = startB; b < endB; ++b) {
				int maxChannel = 0;
				Sample maxEnergy = predictionsForChannel(0)[b].energy;
				for (int c = 1; c < channels; ++c) {
					Sample e = predictionsForChannel(c)[b].energy;
					if (e > maxEnergy) {
						maxChannel = c;
						maxEnergy = e;
					}
				}

				auto *predictions = predictionsForChannel(maxChannel);
				auto &prediction = predictions[b];
				auto *bins = bandsForChannel(maxChannel);
				auto &outputBin = bins[b];

				Complex phase = 0;
				auto mapPoint = outputMap[b];

				if (b > 0) {
					Sample binTimeFactor = randomTimeFactor ? timeFactorDist(randomEngine) : timeFactor;
					Complex downInput = getFractional<&Band::input>(maxChannel, mapPoint.inputBin - binTimeFactor);
					Complex shortVerticalTwist = _impl::mul<true>(prediction.input, downInput);

					auto &downBin = bins[b - 1];
					phase += _impl::mul(downBin.output, shortVerticalTwist);

					if (b >= longVerticalStep) {
						Complex longDownInput = getFractional<&Band::input>(maxChannel, mapPoint.inputBin - longVerticalStep*binTimeFactor);
						Complex longVerticalTwist = _impl::mul<true>(prediction.input, longDownInput);
						auto &longDownBin = bins[b - longVerticalStep];
						phase += _impl::mul(longDownBin.output, longVerticalTwist);
					}
				}
				if (b < bands - 1) {
					auto &upPrediction = predictions[b + 1];
					auto &upMapPoint = outputMap[b + 1];

					Sample binTimeFactor = randomTimeFactor ? timeFactorDist(randomEngine) : timeFactor;
					Complex downInput = getFractional<&Band::input>(maxChannel, upMapPoint.inputBin - binTimeFactor);
					Complex shortVerticalTwist = _impl::mul<true>(upPrediction.input, downInput);

					auto &upBin = bins[b + 1];
					phase += _impl::mul<true>(upBin.output, shortVerticalTwist);

					if (b < bands - longVerticalStep) {
						auto &longUpPrediction = predictions[b + longVerticalStep];
						auto &longUpMapPoint = outputMap[b + longVerticalStep];

						Complex longDownInput = getFractional<&Band::input>(maxChannel, longUpMapPoint.inputBin - longVerticalStep*binTimeFactor);
						Complex longVerticalTwist = _impl::mul<true>(longUpPrediction.input, longDownInput);
						auto &longUpBin = bins[b + longVerticalStep];
						phase += _impl::mul<true>(longUpBin.output, longVerticalTwist);
					}
				}

				outputBin.output = prediction.makeOutput(phase);

				for (int c = 0; c < channels; ++c) {
					if (c != maxChannel) {
						auto &channelBin = bandsForChannel(c)[b];
						auto &channelPrediction = predictionsForChannel(c)[b];

						Complex channelTwist = _impl::mul<true>(channelPrediction.input, prediction.input);
						Complex channelPhase = _impl::mul(outputBin.output, channelTwist);
						channelBin.output = channelPrediction.makeOutput(channelPhase);
					}
				}
			}
			return;
		}
		step -= splitMainPrediction;

		if (blockProcess.newSpectrum) {
			if (step-- == 0) {
				for (auto &bin : _channelBands) bin.prevInput = bin.input;
			}
		}
	}
};

}} // namespace
#endif // include guard
