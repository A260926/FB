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

int main() {
	const int R = 8000;
	Sequence s({R, CHANNELS_STEREO}, 25, false);
	auto target = s.add(std::make_shared<PatternSound>(0.5f), 0.0, 1.0, 0.0);
	auto key    = s.add(std::make_shared<PatternSound>(0.8f), 0.02, 0.08, 0.0);

	// Baseline: no ducking.
	{
		auto r = s.createReader();
		float b[24*2]; int n = 24; bool e = false;
		r->read(n, e, b);
		printf("baseline: ");
		for (int i = 0; i < 12; ++i) printf("%.4f ", b[i*2]);
		printf("\n");
	}

	DuckingSettings d{0.3f, 4.0f, 0.005f, 0.02f, 8};
	s.setDucking(target, key, d);
	{
		auto r = s.createReader();
		float b[24*2]; int n = 24; bool e = false;
		r->read(n, e, b);
		printf("ducked:   ");
		for (int i = 0; i < 12; ++i) printf("%.4f ", b[i*2]);
		printf("\n");
		// expected target raw at i: 0.5*((i%7)-3)/3
		printf("raw t:    ");
		for (int i = 0; i < 12; ++i) printf("%.4f ", 0.5f*((i%7)-3)/3.0f);
		printf("\n");
	}

	// Key only, no target rule? Use a second sequence with key alone to inspect key PCM.
	Sequence s2({R, CHANNELS_STEREO}, 25, false);
	auto k2 = s2.add(std::make_shared<PatternSound>(0.8f), 0.02, 0.08, 0.0);
	{
		auto r = s2.createReader();
		float b[200*2]; int n = 200; bool e = false;
		r->read(n, e, b);
		printf("key frames 150..170 L: ");
		for (int i = 150; i < 170; ++i) printf("%.3f ", b[i*2]);
		printf("\n");
	}
	return 0;
}
