#include "sequence/Sequence.h"
#include "sequence/SequenceEntry.h"
#include "sequence/Ducking.h"
#include "ISound.h"
#include "IReader.h"
#include <cmath>
#include <cstdio>
#include <memory>
#include <vector>

using namespace aud;

class PatternReader : public IReader {
	int p = 0;
	float amp;
public:
	PatternReader(float a) : amp(a) {}
	bool isSeekable() const override { return true; }
	void seek(int n) override { p = n < 0 ? 0 : n; }
	int getLength() const override { return 1 << 20; }
	int getPosition() const override { return p; }
	Specs getSpecs() const override { return {8000, CHANNELS_MONO}; }
	void read(int& n, bool& eos, sample_t* b) override {
		for (int i = 0; i < n; ++i) {
			int k = p + i;
			b[i] = amp * ((k % 7) - 3) / 3.0f;
		}
		p += n; eos = false;
	}
};
class PatternSound : public ISound {
	float amp;
public:
	PatternSound(float a) : amp(a) {}
	std::shared_ptr<IReader> createReader() override { return std::make_shared<PatternReader>(amp); }
};

static std::vector<float> render(Sequence& s, int frames, int chunk) {
	auto r = s.createReader();
	std::vector<float> out;
	int pos = 0;
	while (pos < frames) {
		int n = std::min(chunk, frames - pos);
		std::vector<float> buf(n * 2);
		bool eos = false;
		r->read(n, eos, buf.data());
		out.insert(out.end(), buf.begin(), buf.end());
		pos += n;
	}
	return out;
}

int main() {
	const int R = 8000, N = 400;
	Sequence s({R, CHANNELS_STEREO}, 25, false);
	auto target = s.add(std::make_shared<PatternSound>(0.5f), 0.0, 1.0, 0.0);
	auto key    = s.add(std::make_shared<PatternSound>(0.8f), 0.02, 0.08, 0.0);
	DuckingSettings d{0.3f, 4.0f, 0.005f, 0.02f, 8};
	s.setDucking(target, key, d);

	auto whole = render(s, N, N);
	auto chunks = render(s, N, 37);
	for (int n = 0; n < N; ++n) {
		float diff = std::fabs(whole[n*2] - chunks[n*2]);
		if (diff > 1e-6f) printf("frame %d whole=%.6f chunk=%.6f diff=%.2e\n", n, whole[n*2], chunks[n*2], diff);
	}
	printf("---\n");
	// Print gains around key onset (key frames 160..639, lookahead 8 -> ducking starts frame 152)
	for (int n = 180; n < 200; ++n) {
		float raw = 0.5f*((n%7)-3)/3.0f * 0.70710678f;
		if (raw == 0.f) continue;
		printf("frame %d gainW=%.6f gainC=%.6f\n", n, whole[n*2]/raw, chunks[n*2]/raw);
	}
	return 0;
}
