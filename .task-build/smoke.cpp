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

// Deterministic signed pattern, mono, scene rate.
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
			b[i] = amp * ((k % 7) - 3) / 3.0f; // range [-amp, amp]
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

static std::vector<float> render(Sequence& s, int frames, int chunk, int seekto) {
	auto r = s.createReader();
	std::vector<float> out;
	if (seekto > 0) r->seek(seekto);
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
	const int R = 8000, N = 400, LA = 8;
	const float thr = 0.3f, ratio = 4.0f, atk = 0.005f, rel = 0.02f;

	Sequence s({R, CHANNELS_STEREO}, 25, false);
	auto target = s.add(std::make_shared<PatternSound>(0.5f), 0.0, 1.0, 0.0);
	auto key    = s.add(std::make_shared<PatternSound>(0.8f), 0.02, 0.08, 0.0);
	DuckingSettings d{thr, ratio, atk, rel, LA};
	s.setDucking(target, key, d);

	auto whole = render(s, N, N, 0);
	auto chunks = render(s, N, 37, 0);

	double maxdiff = 0;
	for (size_t i = 0; i < whole.size(); ++i)
		maxdiff = std::max(maxdiff, (double)std::fabs(whole[i] - chunks[i]));
	printf("whole-vs-chunks maxdiff=%g\n", maxdiff);

	// Independent envelope reference.
	const float map = 0.70710678118654752f;
	std::vector<float> env(N);
	float z = 0.f;
	float ca = std::exp(-1.f / (R * atk)), cr = std::exp(-1.f / (R * rel));
	int kb = int(0.02 * R), ke = int(0.08 * R);
	for (int n = 0; n < N; ++n) {
		int idx = n + LA;
		float A = 0.f;
		if (idx >= kb && idx < ke) {
			int k = idx - kb;
			A = std::fabs(0.8f * ((k % 7) - 3) / 3.0f) * map;
		}
		float t = (A > thr) ? (1.f - 1.f / ratio) * std::log(thr / A) : 0.f;
		float a = (t < z) ? ca : cr;
		z = a * z + (1.f - a) * t;
		env[n] = std::exp(z);
	}
	// Target PCM at frame n (stereo, both channels equal).
	double refmax = 0;
	for (int n = 0; n < N; ++n) {
		float tv = 0.5f * ((n % 7) - 3) / 3.0f;
		float kv = 0.f;
		if (n >= kb && n < ke) { int k=n-kb; kv = 0.8f*((k%7)-3)/3.0f; }
		float expected = (kv + tv * env[n]) * map;
		for (int c = 0; c < 2; ++c)
			refmax = std::max(refmax, (double)std::fabs(whole[n*2+c] - expected));
	}
	printf("reference maxdiff=%g\n", refmax);

	// Seek consistency.
	auto suf = render(s, N - 123, 50, 123);
	double seekdiff = 0;
	for (size_t i = 0; i < suf.size(); ++i)
		seekdiff = std::max(seekdiff, (double)std::fabs(suf[i] - whole[123*2 + i]));
	printf("seek suffix maxdiff=%g\n", seekdiff);

	// Multiple readers, independent envelopes.
	auto r1 = s.createReader(), r2 = s.createReader();
	float b1[64*2], b2[64*2]; int n1 = 64, n2 = 30; bool e = false;
	r1->read(n1, e, b1); r2->read(n2, e, b2);
	double rd = 0;
	for (int i = 0; i < n2*2; ++i) rd = std::max(rd, (double)std::fabs(b1[i]-b2[i]));
	printf("reader independence maxdiff=%g\n", rd);

	// Energy and finiteness.
	double energy = 0; int bad = 0;
	for (float x : whole) { if (!std::isfinite(x)) bad++; energy += std::fabs(x); }
	printf("energy=%g bad=%d\n", energy, bad);

	// Lookahead sanity: first LA frames must be un-ducked (key silence until frame 160 anyway,
	// but gain at frame 0 must be exactly 1 since A=0 region).
	printf("gain[0]=%g gain[200]=%g\n", whole[0] / (0.5f * ((0%7)-3)/3.0f),
		whole[200*2] / (0.5f * ((200%7)-3)/3.0f));
	return 0;
}
