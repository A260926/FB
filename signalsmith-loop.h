#ifndef SIGNALSMITH_LOOP_H
#define SIGNALSMITH_LOOP_H

#include "signalsmith-stretch.h"

#include <cstddef>
#include <complex>
#include <vector>

namespace signalsmith { namespace stretch {

/** A continuously-looping time-stretcher.

It stretches a finite, loop-ready PCM loop to a new length without changing
the overall pitch.  The output is exactly periodic with the requested loop
length: spectral peaks have their per-loop phase advance co-ordinated during
`setLoop()` so every band closes on the target period (steady tones are only
nudged onto the nearest integer number of cycles per target loop).  Rendering
is a streaming spectral synthesis (shared STFT kernel with `SignalsmithStretch`)
with bounded overlap-add - no pre-rendered PCM, and no heap use while rendering.
*/
class LoopStretch {
public:
	LoopStretch(size_t channels, size_t window, size_t hop);

	/// Copies and prepares a new loop.  Returns `false` (leaving any current
	/// loop playing) for null pointers, non-finite samples, or out-of-range
	/// lengths.
	bool setLoop(const double* const* input, size_t sourceFrames, size_t loopFrames);

	/// Emits the next `frames` samples of the (endlessly repeating) target loop.
	/// A zero-length call is a no-op and may pass a null `output`.
	void render(double* const* output, size_t frames);

	/// Returns to the prepared start of the loop (frame 0 of the target loop,
	/// with the steady overlap-add state already in place).
	void reset();

private:
	using Complex = std::complex<double>;
	using STFT = signalsmith::linear::DynamicSTFT<double, false, true>;
	STFT stft;
	typename STFT::Output stashedOutput;

	size_t channels_ = 0, window_ = 0, hop_ = 0, bands_ = 0;
	bool ready_ = false;

	// Prepared loop data
	size_t sourceFrames_ = 0, loopFrames_ = 0, frameCount_ = 0, firstFrame_ = 0;
	std::vector<double> sourceCopy_;        // channels * sourceFrames
	std::vector<Complex> planSpectra_;      // frameCount * channels * bands
	std::vector<ptrdiff_t> frameStart_;     // frameCount: synthesis window-start, loop-relative

	// Streaming render state (positions are in "STFT time": loop position + window)
	size_t renderT_ = 0, loopBase_ = 0, nextFrame_ = 0, nextFrameStart_ = 0;

	void loadFrame(size_t frame);
};

}} // namespace
#endif // include guard
