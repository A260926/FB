// Example: stretch a loop-ready stereo loop to a new length and write one
// loop of interleaved native-endian double PCM.
//
//   ./loop_stretch <output.pcm>
//
// The source is 8192 frames: left = 0.3*sin(2*pi*75*i/8192), right = -0.5*left.
// It is stretched to 12289 frames.  The 75-cycle tone does not fit a whole
// number of cycles into 12289 frames (75*12289/8192 = 112.509...), so the
// stretcher nudges it to the nearest integer (113 cycles per target loop) -
// less than half a cycle-per-loop out, which is what keeps the loop seamless
// without changing the audible pitch.
#include "signalsmith-loop.h"

#include <cmath>
#include <cstdio>
#include <vector>

int main(int argc, char **argv) {
	if (argc != 2) {
		std::fprintf(stderr, "usage: %s <output.pcm>\n", argv[0]);
		return 1;
	}
	const size_t sourceFrames = 8192, loopFrames = 12289;
	const double pi = std::acos(-1.0);

	std::vector<double> left(sourceFrames), right(sourceFrames);
	for (size_t i = 0; i < sourceFrames; ++i) {
		left[i] = 0.3*std::sin(2*pi*75.0*i/sourceFrames);
		right[i] = -0.5*left[i];
	}
	const double *input[] = {left.data(), right.data()};

	signalsmith::stretch::LoopStretch loop(2, 1024, 256);
	if (!loop.setLoop(input, sourceFrames, loopFrames)) {
		std::fprintf(stderr, "setLoop failed\n");
		return 1;
	}

	std::vector<double> outLeft(loopFrames), outRight(loopFrames);
	double *output[] = {outLeft.data(), outRight.data()};
	loop.render(output, loopFrames); // one full loop, starting at frame 0

	std::FILE *f = std::fopen(argv[1], "wb");
	if (!f) {
		std::fprintf(stderr, "could not open %s\n", argv[1]);
		return 1;
	}
	for (size_t i = 0; i < loopFrames; ++i) {
		double frame[2] = {outLeft[i], outRight[i]};
		if (std::fwrite(frame, sizeof(double), 2, f) != 2) {
			std::fprintf(stderr, "write failed\n");
			return 1;
		}
	}
	std::fclose(f);
	std::printf("wrote %zu interleaved stereo frames to %s\n", loopFrames, argv[1]);
	return 0;
}
