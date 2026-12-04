/* Standalone synthetic multi-channel Crunch curve example.

   Defines the convention function curveCrunchExample() (used by the fixed
   consumer and by the standalone main below) which fills exactly
   fixture::frames frame-major (interleaved) native double PCM for the
   three fixture channels at 48 kHz with autoGain disabled, using the public
   curve API and the settings/waveform/curves from task_support/fixture.h.

   Build as a library object with -DTASK_EXAMPLE_LIBRARY (the main is then
   excluded), or build directly to get a standalone program:
       examples/curve_crunch.cpp src/curve-crunch.cpp -o curve_crunch_example
       ./curve_crunch_example output.pcm
*/
#include "../task_support/fixture.h"

#include <cstdio>
#include <cstdlib>
#include <vector>

int curveCrunchExample(double *interleaved, std::size_t frames) {
	if (interleaved == nullptr || frames != fixture::frames) return 1;

	constexpr int channels = static_cast<int>(fixture::channels);
	constexpr double sampleRate = 48000.0;

	signalsmith::basics::CrunchDouble fx(false); // autoGain off, for curve comparison
	fixture::settings(fx);
	if (!fx.configure(sampleRate, fixture::frames, channels)) return 2;

	std::vector<signalsmith::basics::CrunchCurvePoint> driveCurve = fixture::drive();
	std::vector<signalsmith::basics::CrunchCurvePoint> fuzzCurve = fixture::fuzz();
	if (!signalsmith::basics::setCrunchCurves(fx, driveCurve, fuzzCurve)) return 3;

	// The public API takes planar channel pointers; the example contract is
	// frame-major interleaved PCM, so prepare planar work buffers (allowed
	// here, before processing) and interleave the result afterwards.
	std::vector<std::vector<double>> input(channels, std::vector<double>(frames));
	std::vector<std::vector<double>> output(channels, std::vector<double>(frames, 0.0));
	std::vector<const double *> inputPointers(channels);
	std::vector<double *> outputPointers(channels);
	for (int c = 0; c < channels; ++c) {
		for (std::size_t i = 0; i < frames; ++i) {
			input[static_cast<std::size_t>(c)][i] = fixture::input(static_cast<std::size_t>(c), i);
		}
		inputPointers[c] = input[static_cast<std::size_t>(c)].data();
		outputPointers[c] = output[static_cast<std::size_t>(c)].data();
	}

	// One full-block render on the absolute curve clock (the same call shape
	// as the fixed consumer's whole-block reference).
	signalsmith::basics::processCrunchCurves(fx, inputPointers.data(),
	                                        outputPointers.data(), frames);

	for (std::size_t i = 0; i < frames; ++i) {
		for (int c = 0; c < channels; ++c) {
			interleaved[i*static_cast<std::size_t>(channels) + static_cast<std::size_t>(c)]
				= output[static_cast<std::size_t>(c)][i];
		}
	}
	return 0;
}

#ifndef TASK_EXAMPLE_LIBRARY
int main(int argc, char **argv) {
	if (argc != 2) {
		std::fprintf(stderr, "usage: %s <output-filename>\n", argv[0] ? argv[0] : "curve_crunch_example");
		return 2;
	}

	constexpr std::size_t totalSamples = fixture::frames*fixture::channels;
	std::vector<double> pcm(totalSamples, 0.0);
	if (curveCrunchExample(pcm.data(), fixture::frames) != 0) {
		std::fprintf(stderr, "curveCrunchExample failed\n");
		return 3;
	}
	for (double v : pcm) {
		if (!std::isfinite(v)) {
			std::fprintf(stderr, "non-finite sample produced\n");
			return 4;
		}
	}

	std::FILE *file = std::fopen(argv[1], "wb");
	if (file == nullptr) {
		std::perror("fopen");
		return 5;
	}
	std::size_t written = std::fwrite(pcm.data(), sizeof(double), pcm.size(), file);
	if (std::fclose(file) != 0 || written != pcm.size()) {
		std::fprintf(stderr, "failed to write exactly %zu native doubles\n", pcm.size());
		return 6;
	}

	double energy = 0.0;
	for (double v : pcm) energy += v*v;
	std::printf("CURVE_EXAMPLE frames=%zu channels=%zu samples=%zu energy=%.12g\n",
	             fixture::frames, fixture::channels, totalSamples, energy);
	return 0;
}
#endif
