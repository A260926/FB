#include "signalsmith-stems.h"

#include <vector>
#include <cmath>
#include <fstream>
#include <string>
#include <cstdio>

// Generates three stereo stems, runs a 4:5 time-stretch through the shared-mix
// entry point, and writes stem0.f64, stem1.f64, stem2.f64 and mix.f64 as native
// interleaved double PCM (so 16 bytes per frame).  `sum(stems) == mix` per channel.

static bool writeF64(const std::string &path, const std::vector<double> &interleaved) {
	std::ofstream f(path, std::ios::binary | std::ios::trunc);
	if (!f) return false;
	f.write(reinterpret_cast<const char *>(interleaved.data()), std::streamsize(interleaved.size()*sizeof(double)));
	return bool(f);
}

int main(int argc, char **argv) {
	if (argc != 2) {
		std::fprintf(stderr, "usage: %s <output-directory>\n", argv[0]);
		return 2;
	}
	const std::string dir = argv[1];

	const int stems = 3, channels = 2;
	const int blockSamples = 1024, intervalSamples = 256;
	const double sampleRate = 48000.0;

	// Enough input for a comfortable 4:5 stretch (block + interval pre-roll plus audio).
	const int inputFrames = 16384;
	// 4:5 time-stretch: 256 input frames produce 320 output frames per block.
	const int inLen = blockSamples/4, outLen = inLen*5/4; // 256 -> 320
	const int frames = inputFrames/inLen;

	std::vector<std::vector<double>> input(size_t(stems*channels), std::vector<double>(inputFrames));
	for (int st = 0; st < stems; ++st) {
		for (int c = 0; c < channels; ++c) {
			int r = st*channels + c;
			double base = 180.0 + 120.0*st + 90.0*c;
			double envRate = 2.0 + 1.3*st + 0.4*c;
			for (int i = 0; i < inputFrames; ++i) {
				double t = i/sampleRate;
				double env = 0.55 + 0.35*std::sin(2*M_PI*envRate*t + 0.7*st);
				double tone = 0.16*std::sin(2*M_PI*base*t + 0.3*st)
					+ 0.08*std::sin(2*M_PI*(base*2.7)*t + 1.2)
					+ 0.05*std::sin(2*M_PI*(base*0.6)*t + 0.5*c);
				input[size_t(r)][size_t(i)] = env*tone;
			}
		}
	}

	signalsmith::stretch::SignalsmithStems<double> stretcher(12345L);
	stretcher.configure(stems, channels, blockSamples, intervalSamples, false);

	const int outFrames = frames*outLen + 2048;
	std::vector<std::vector<double>> output(size_t(stems*channels + channels), std::vector<double>(outFrames));
	std::vector<const double *> ip(size_t(stems*channels));
	std::vector<double *> op(size_t(stems*channels + channels));

	int o = 0;
	for (int f = 0; f < frames; ++f) {
		for (int r = 0; r < stems*channels; ++r) ip[size_t(r)] = input[size_t(r)].data() + f*inLen;
		for (int r = 0; r < stems*channels + channels; ++r) op[size_t(r)] = output[size_t(r)].data() + o;
		stretcher.process(ip.data(), inLen, op.data(), outLen);
		o += outLen;
	}
	for (int r = 0; r < stems*channels + channels; ++r) op[size_t(r)] = output[size_t(r)].data() + o;
	stretcher.flush(op.data(), 2048, double(inLen)/outLen);

	const int total = o + 2048;

	bool ok = true;
	for (int st = 0; st < stems; ++st) {
		std::vector<double> interleaved(static_cast<size_t>(total)*channels);
		for (int i = 0; i < total; ++i) for (int c = 0; c < channels; ++c) {
			interleaved[size_t(i*channels + c)] = output[size_t(st*channels + c)][size_t(i)];
		}
		ok = ok && writeF64(dir + "/stem" + std::to_string(st) + ".f64", interleaved);
	}
	std::vector<double> mix(static_cast<size_t>(total)*channels);
	for (int i = 0; i < total; ++i) for (int c = 0; c < channels; ++c) {
		mix[size_t(i*channels + c)] = output[size_t(stems*channels + c)][size_t(i)];
	}
	ok = ok && writeF64(dir + "/mix.f64", mix);

	// Sanity: the written mix is the sum of the written stems, per channel.
	double sumErr = 0;
	for (int i = 0; i < total; ++i) for (int c = 0; c < channels; ++c) {
		double s = 0;
		for (int st = 0; st < stems; ++st) s += output[size_t(st*channels + c)][size_t(i)];
		sumErr = std::max(sumErr, std::abs(s - output[size_t(stems*channels + c)][size_t(i)]));
	}
	if (!ok || !(sumErr <= 1e-8) || total < 4096) {
		std::fprintf(stderr, "failed (ok=%d sumErr=%g frames=%d)\n", int(ok), sumErr, total);
		return 1;
	}
	std::printf("wrote %d frames (%.1f s) per stream; stem sum error %.3g\n", total, total/sampleRate, sumErr);
	return 0;
}
