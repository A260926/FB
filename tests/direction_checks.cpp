/*
Bidirectional WavStream transport checks.

These tests generate their own WAV files, drive SoLoud through the NULL
driver, and compare the produced PCM against an independent coordinate
reference built from the same rules as the production mixer:

  x is the source-frame coordinate of the next output frame (20-bit fixed
  point); each output frame samples first (POINT = floor(x), LINEAR =
  interpolate floor(x)..floor(x)+1) and then advances by direction*h.

There is no main(): task_support/driver.c runs the registered cases.
*/

#include "task_support/check.h"

#include "soloud.h"
#include "soloud_wavstream.h"
#include "soloud_wav.h"
#include "soloud_bus.h"
#include "soloud_file.h"

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

namespace
{
	const int FRAC_BITS = 20;
	const unsigned long long FRAC_MUL = 1ULL << FRAC_BITS;
	const unsigned FRAC_MASK = (1u << FRAC_BITS) - 1u;

	// ------------------------------------------------------------------
	// Deterministic, non-periodic stereo material, distinct L/R channels.
	// ------------------------------------------------------------------
	short pcmValue(unsigned frame, unsigned channel)
	{
		int v = (int)((frame * 73u + frame * frame * 19u + channel * 1901u) % 8001u) - 4000;
		return (short)v;
	}

	void putU16(std::vector<unsigned char> &b, unsigned v)
	{
		b.push_back((unsigned char)(v & 255));
		b.push_back((unsigned char)(v >> 8));
	}

	void putU32(std::vector<unsigned char> &b, unsigned v)
	{
		putU16(b, v & 65535);
		putU16(b, v >> 16);
	}

	void putF32(std::vector<unsigned char> &b, float v)
	{
		unsigned u;
		memcpy(&u, &v, sizeof(u));
		putU32(b, u);
	}

	struct WavSpec
	{
		unsigned frames;
		unsigned channels;
		unsigned rate;
		bool float32;
	};

	// Build a RIFF WAV in memory (PCM16 or IEEE float32).
	std::vector<unsigned char> makeWav(const WavSpec &spec)
	{
		std::vector<unsigned char> b;
		const unsigned bytesPerSample = spec.float32 ? 4u : 2u;
		const unsigned dataBytes = spec.frames * spec.channels * bytesPerSample;
		const char *riff = "RIFF";
		b.insert(b.end(), riff, riff + 4);
		putU32(b, 36 + dataBytes);
		const char *wave = "WAVEfmt ";
		b.insert(b.end(), wave, wave + 8);
		putU32(b, 16);
		putU16(b, spec.float32 ? 3u : 1u);
		putU16(b, spec.channels);
		putU32(b, spec.rate);
		putU32(b, spec.rate * spec.channels * bytesPerSample);
		putU16(b, spec.channels * bytesPerSample);
		putU16(b, bytesPerSample * 8);
		const char *data = "data";
		b.insert(b.end(), data, data + 4);
		putU32(b, dataBytes);
		for (unsigned i = 0; i < spec.frames; i++)
		{
			for (unsigned c = 0; c < spec.channels; c++)
			{
				short s = pcmValue(i, c);
				if (spec.float32)
				{
					putF32(b, (float)s / 32768.0f);
				}
				else
				{
					putU16(b, (unsigned short)s);
				}
			}
		}
		return b;
	}

	// Independent float value of a material frame, the reference side of
	// what dr_wav decodes (PCM16 and float32 share the same float scale).
	float materialSample(unsigned frame, unsigned channel, bool /*float32*/)
	{
		return (float)pcmValue(frame, channel) / 32768.0f;
	}

	// ------------------------------------------------------------------
	// File wrapper that counts physical reads for the windowing checks.
	// ------------------------------------------------------------------
	class CountingFile : public SoLoud::DiskFile
	{
	public:
		unsigned long long readCalls;
		unsigned long long seekCalls;
		CountingFile() : readCalls(0), seekCalls(0) {}
		virtual unsigned int read(unsigned char *aDst, unsigned int aBytes)
		{
			readCalls++;
			return SoLoud::DiskFile::read(aDst, aBytes);
		}
		virtual void seek(int aOffset)
		{
			seekCalls++;
			SoLoud::DiskFile::seek(aOffset);
		}
	};

	// ------------------------------------------------------------------
	// Minimal in-test filter (the optional filter libraries are not linked).
	// ------------------------------------------------------------------
	class TestFilterInstance : public SoLoud::FilterInstance
	{
	public:
		virtual void filter(float *, unsigned int, unsigned int, unsigned int, float, SoLoud::time) {}
	};

	class TestFilter : public SoLoud::Filter
	{
	public:
		virtual SoLoud::FilterInstance *createInstance() { return new TestFilterInstance(); }
	};

	// ------------------------------------------------------------------
	// Reference coordinate engine.
	// ------------------------------------------------------------------
	struct RefState
	{
		long long x;            // 20-bit fixed point coordinate
		int direction;
		unsigned long long step;
		unsigned totalFrames;
		unsigned channels;
		unsigned rate;
		unsigned resampler;
	};

	unsigned long long makeStep(unsigned sourceRate, float speed, unsigned outRate)
	{
		double h = (double)sourceRate * (double)speed / (double)outRate;
		return (unsigned long long)floor(h * (double)FRAC_MUL);
	}

	long long floorFixed(long long v)
	{
		long long q = v / (long long)FRAC_MUL;
		if (v < 0 && (v & (long long)FRAC_MASK) != 0)
			q--;
		return q;
	}

	// Sample one reference output frame. Returns false when outside [0,N).
	bool refSample(const RefState &r, float out[2])
	{
		long long integer = floorFixed(r.x);
		if (integer < 0 || (unsigned long long)integer >= r.totalFrames)
			return false;
		unsigned f0 = (unsigned)integer;
		unsigned f1 = f0 + 1;
		bool clampRight = (f1 >= r.totalFrames);
		if (clampRight)
			f1 = r.totalFrames - 1;
		long long frac = r.x - integer * (long long)FRAC_MUL;
		for (unsigned c = 0; c < r.channels; c++)
		{
			float a = materialSample(f0, c, false);
			if (r.resampler == SoLoud::Soloud::RESAMPLER_POINT || clampRight)
			{
				out[c] = a;
			}
			else
			{
				float b = materialSample(f1, c, false);
				float t = (float)frac / (float)FRAC_MUL;
				out[c] = a + (b - a) * t;
			}
		}
		return true;
	}

	void refAdvance(RefState &r)
	{
		r.x += r.direction < 0 ? -(long long)r.step : (long long)r.step;
	}

	// ------------------------------------------------------------------
	// Soloud harness.
	// ------------------------------------------------------------------
	struct Engine
	{
		SoLoud::Soloud soloud;
		unsigned outRate;
		unsigned channels;

		bool init(unsigned rate = 48000, unsigned buffer = 512, unsigned channels_ = 2)
		{
			outRate = rate;
			channels = channels_;
			if (soloud.init(0, SoLoud::Soloud::NULLDRIVER, rate, buffer, channels_) != SoLoud::SO_NO_ERROR)
				return false;
			soloud.setGlobalVolume(1);
			soloud.setPostClipScaler(1);
			return true;
		}
		~Engine()
		{
			soloud.deinit();
		}

		SoLoud::handle start(SoLoud::AudioSource &src)
		{
			SoLoud::handle h = soloud.play(src, 1.0f, 0.0f, true);
			soloud.setPanAbsolute(h, 1.0f, 1.0f);
			soloud.setVolume(h, 1.0f);
			soloud.setAutoStop(h, false);
			soloud.setPause(h, false);
			return h;
		}

		void mix(std::vector<float> &out, unsigned frames)
		{
			out.assign((size_t)frames * channels, 0.0f);
			soloud.mix(out.data(), frames);
		}
	};

	bool nearEqual(double a, double b, double eps)
	{
		return fabs(a - b) <= eps;
	}

	// Compare an interleaved output buffer against the reference for a range
	// of output frames, advancing the reference as production does.
	bool matchRange(const std::vector<float> &out, unsigned begin, unsigned end,
		RefState &ref, unsigned channels, double eps, unsigned &mismatchOut)
	{
		unsigned mismatch = 0;
		for (unsigned i = begin; i < end; i++)
		{
			float expect[2] = {0.0f, 0.0f};
			bool audible = refSample(ref, expect);
			for (unsigned c = 0; c < channels; c++)
			{
				float wanted = audible ? expect[c] : 0.0f;
				if (fabs(out[(size_t)i * channels + c] - wanted) > eps)
					mismatch++;
			}
			refAdvance(ref);
		}
		mismatchOut = mismatch;
		return mismatch == 0;
	}
}

// ===================================================================
// transport group
// ===================================================================

static int transport_enable_after_legacy_uses_delivered_position()
{
	const unsigned N = 8192, rate = 48000, outRate = 48000;
	auto bytes = makeWav(WavSpec{N, 2, rate, false});
	Engine e;
	TASK_CHECK(e.init(outRate));
	e.soloud.setMainResampler(SoLoud::Soloud::RESAMPLER_POINT);
	SoLoud::WavStream wav;
	TASK_CHECK(wav.loadMem(bytes.data(), (unsigned)bytes.size(), true, false) == SoLoud::SO_NO_ERROR);
	auto h = e.start(wav);

	// Drive the legacy forward path first; the decoder reads ahead in 512-frame
	// blocks, so its internal offset is ahead of the actually delivered frame.
	std::vector<float> out;
	const unsigned legacyFrames = 1000;
	e.mix(out, legacyFrames);

	// Enabling must continue from the delivered coordinate (1000 frames at the
	// 1:1 step), not the decoder's read-ahead offset.
	TASK_CHECK(e.soloud.setWavStreamDirection(h, 1) == SoLoud::SO_NO_ERROR);
	TASK_CHECK(nearEqual(e.soloud.getStreamPosition(h),
		(double)legacyFrames / (double)rate, 1e-9));
	// Panning and gain are not reset by enabling the new path.
	TASK_CHECK(e.soloud.getVolume(h) == 1.0f);
	TASK_CHECK(e.soloud.getPan(h) == 0.0f);

	auto step = makeStep(rate, 1.0f, outRate);
	RefState fwd{(long long)legacyFrames * (long long)step, 1, step, N, 2, rate, SoLoud::Soloud::RESAMPLER_POINT};
	e.mix(out, 257);
	unsigned mismatch = 0;
	TASK_CHECK(matchRange(out, 0, 257, fwd, 2, 1e-6, mismatch));

	// Reverse from that exact delivered coordinate.
	TASK_CHECK(e.soloud.setWavStreamDirection(h, -1) == SoLoud::SO_NO_ERROR);
	RefState rev{fwd.x, -1, step, N, 2, rate, SoLoud::Soloud::RESAMPLER_POINT};
	e.mix(out, 257);
	TASK_CHECK(matchRange(out, 0, 257, rev, 2, 1e-6, mismatch));
	return 0;
}

static int transport_forward_then_reverse()
{
	const unsigned N = 8192, rate = 48000, outRate = 48000;
	auto bytes = makeWav(WavSpec{N, 2, rate, false});
	Engine e;
	TASK_CHECK(e.init(outRate));
	SoLoud::WavStream wav;
	TASK_CHECK(wav.loadMem(bytes.data(), (unsigned)bytes.size(), true, false) == SoLoud::SO_NO_ERROR);
	auto h = e.start(wav);

	TASK_CHECK(e.soloud.setWavStreamDirection(h, 1) == SoLoud::SO_NO_ERROR);

	std::vector<float> out;
	e.mix(out, 1024);

	RefState ref{0, 1, makeStep(rate, 1.0f, outRate), N, 2, rate, SoLoud::Soloud::RESAMPLER_LINEAR};
	// First output frame is x=0; drive reference over the whole buffer.
	unsigned mismatch = 0;
	TASK_CHECK(matchRange(out, 0, 1024, ref, 2, 1e-6, mismatch));

	// Flip to reverse mid-stream; x must be preserved.
	long long xAtSwitch = 1024 * (long long)ref.step;
	TASK_CHECK(e.soloud.setWavStreamDirection(h, -1) == SoLoud::SO_NO_ERROR);
	TASK_CHECK(nearEqual(e.soloud.getStreamPosition(h),
		(double)xAtSwitch / (double)FRAC_MUL / (double)rate, 1e-9));

	RefState rev{xAtSwitch, -1, ref.step, N, 2, rate, SoLoud::Soloud::RESAMPLER_LINEAR};
	e.mix(out, 1024);
	TASK_CHECK(matchRange(out, 0, 1024, rev, 2, 1e-6, mismatch));

	// And back to forward, again keeping x.
	long long xBack = rev.x;
	TASK_CHECK(e.soloud.setWavStreamDirection(h, 1) == SoLoud::SO_NO_ERROR);
	RefState fwd{xBack, 1, ref.step, N, 2, rate, SoLoud::Soloud::RESAMPLER_LINEAR};
	e.mix(out, 1024);
	TASK_CHECK(matchRange(out, 0, 1024, fwd, 2, 1e-6, mismatch));

	// Repeating the same direction is a harmless no-op.
	TASK_CHECK(e.soloud.setWavStreamDirection(h, 1) == SoLoud::SO_NO_ERROR);
	double posBefore = e.soloud.getStreamPosition(h);
	e.mix(out, 64);
	TASK_CHECK(nearEqual(e.soloud.getStreamPosition(h),
		posBefore + 64.0 * (double)ref.step / (double)FRAC_MUL / (double)rate, 1e-9));
	return 0;
}

static int transport_reverse_seek_forward()
{
	const unsigned N = 4096, rate = 32000, outRate = 48000;
	auto bytes = makeWav(WavSpec{N, 2, rate, false});
	Engine e;
	TASK_CHECK(e.init(outRate));
	SoLoud::WavStream wav;
	TASK_CHECK(wav.loadMem(bytes.data(), (unsigned)bytes.size(), true, false) == SoLoud::SO_NO_ERROR);
	auto h = e.start(wav);
	e.soloud.setMainResampler(SoLoud::Soloud::RESAMPLER_POINT);
	TASK_CHECK(e.soloud.setWavStreamDirection(h, 1) == SoLoud::SO_NO_ERROR);

	std::vector<float> out;
	e.mix(out, 257);

	auto step = makeStep(rate, 1.0f, outRate);
	RefState fwd{(long long)(257 * step), 1, step, N, 2, rate, SoLoud::Soloud::RESAMPLER_POINT};

	// Reverse for a while.
	TASK_CHECK(e.soloud.setWavStreamDirection(h, -1) == SoLoud::SO_NO_ERROR);
	RefState rev{fwd.x, -1, step, N, 2, rate, SoLoud::Soloud::RESAMPLER_POINT};
	e.mix(out, 301);
	unsigned mismatch = 0;
	TASK_CHECK(matchRange(out, 0, 301, rev, 2, 1e-6, mismatch));

	// Seek while reversing; direction and accumulated stream time are kept.
	double seekSeconds = 0.05;
	double timeBefore = e.soloud.getStreamTime(h);
	TASK_CHECK(e.soloud.seek(h, seekSeconds) == SoLoud::SO_NO_ERROR);
	TASK_CHECK(e.soloud.getStreamTime(h) == timeBefore);
	unsigned long long seekFrame = (unsigned long long)floor(seekSeconds * rate);
	TASK_CHECK(nearEqual(e.soloud.getStreamPosition(h),
		(double)seekFrame / (double)rate, 1e-9));

	// Illegal seeks change nothing.
	double posGood = e.soloud.getStreamPosition(h);
	TASK_CHECK(e.soloud.seek(h, wav.getLength()) != SoLoud::SO_NO_ERROR);
	TASK_CHECK(e.soloud.seek(h, -1.0) != SoLoud::SO_NO_ERROR);
	TASK_CHECK(e.soloud.getStreamPosition(h) == posGood);
	TASK_CHECK(e.soloud.getStreamTime(h) == timeBefore);

	// Still reversing after the seek; then switch back to forward.
	RefState revAfterSeek{(long long)(seekFrame << FRAC_BITS), -1, step, N, 2, rate, SoLoud::Soloud::RESAMPLER_POINT};
	e.mix(out, 233);
	TASK_CHECK(matchRange(out, 0, 233, revAfterSeek, 2, 1e-6, mismatch));

	TASK_CHECK(e.soloud.setWavStreamDirection(h, 1) == SoLoud::SO_NO_ERROR);
	RefState fwdAgain{revAfterSeek.x, 1, step, N, 2, rate, SoLoud::Soloud::RESAMPLER_POINT};
	e.mix(out, 233);
	TASK_CHECK(matchRange(out, 0, 233, fwdAgain, 2, 1e-6, mismatch));
	return 0;
}

static int transport_pause_holds_position()
{
	const unsigned N = 4096, rate = 48000, outRate = 48000;
	auto bytes = makeWav(WavSpec{N, 2, rate, false});
	Engine e;
	TASK_CHECK(e.init(outRate));
	SoLoud::WavStream wav;
	TASK_CHECK(wav.loadMem(bytes.data(), (unsigned)bytes.size(), true, false) == SoLoud::SO_NO_ERROR);
	auto h = e.start(wav);
	TASK_CHECK(e.soloud.setWavStreamDirection(h, -1) == SoLoud::SO_NO_ERROR);
	// Start from somewhere in the middle so reverse has material to play.
	TASK_CHECK(e.soloud.seek(h, 0.05) == SoLoud::SO_NO_ERROR);

	auto step0 = makeStep(rate, 1.0f, outRate);
	RefState rev{(long long)floor(0.05 * rate) * (long long)FRAC_MUL, -1, step0, N, 2, rate, SoLoud::Soloud::RESAMPLER_LINEAR};

	std::vector<float> out;
	e.mix(out, 128);
	unsigned mismatch0 = 0;
	TASK_CHECK(matchRange(out, 0, 128, rev, 2, 1e-6, mismatch0));
	double posBefore = e.soloud.getStreamPosition(h);
	double timeBefore = e.soloud.getStreamTime(h);

	e.soloud.setPause(h, true);
	e.mix(out, 257);
	TASK_CHECK(e.soloud.getStreamPosition(h) == posBefore);
	// Paused mixes accumulate no stream time.
	TASK_CHECK(e.soloud.getStreamTime(h) == timeBefore);
	for (float v : out)
		TASK_CHECK(v == 0.0f);

	e.soloud.setPause(h, false);
	// The reference coordinate was frozen during the pause and resumes exactly.
	e.mix(out, 128);
	unsigned mismatch = 0;
	TASK_CHECK(matchRange(out, 0, 128, rev, 2, 1e-6, mismatch));
	return 0;
}

static int transport_endpoints_silence_and_autostop()
{
	const unsigned N = 512, rate = 48000, outRate = 48000;
	auto bytes = makeWav(WavSpec{N, 1, rate, false});
	Engine e;
	TASK_CHECK(e.init(outRate));
	SoLoud::WavStream wav;
	TASK_CHECK(wav.loadMem(bytes.data(), (unsigned)bytes.size(), true, false) == SoLoud::SO_NO_ERROR);

	// Auto-stop enabled (default): forward walk off the end kills the voice.
	auto h = e.soloud.play(wav, 1.0f, 0.0f, false);
	e.soloud.setPanAbsolute(h, 1.0f, 1.0f);
	TASK_CHECK(e.soloud.setWavStreamDirection(h, 1) == SoLoud::SO_NO_ERROR);

	std::vector<float> out;
	bool heardSound = false, stopped = false;
	for (unsigned iter = 0; iter < 12 && !stopped; iter++)
	{
		e.mix(out, 256);
		for (float v : out)
			if (v != 0.0f) heardSound = true;
		if (!e.soloud.isValidVoiceHandle(h))
			stopped = true;
	}
	TASK_CHECK(stopped);
	TASK_CHECK(heardSound);

	// Reverse walk off frame 0 also auto-stops.
	SoLoud::WavStream wav2;
	TASK_CHECK(wav2.loadMem(bytes.data(), (unsigned)bytes.size(), true, false) == SoLoud::SO_NO_ERROR);
	auto h2 = e.soloud.play(wav2, 1.0f, 0.0f, false);
	e.soloud.setPanAbsolute(h2, 1.0f, 1.0f);
	TASK_CHECK(e.soloud.setWavStreamDirection(h2, -1) == SoLoud::SO_NO_ERROR);
	TASK_CHECK(e.soloud.seek(h2, 0.005) == SoLoud::SO_NO_ERROR); // frame 240
	bool stopped2 = false;
	for (unsigned iter = 0; iter < 12 && !stopped2; iter++)
	{
		e.mix(out, 256);
		if (!e.soloud.isValidVoiceHandle(h2))
			stopped2 = true;
	}
	TASK_CHECK(stopped2);

	// With auto-stop disabled the voice survives and the position is clamped
	// to the end even though the remaining output is silent.
	SoLoud::WavStream wav3;
	TASK_CHECK(wav3.loadMem(bytes.data(), (unsigned)bytes.size(), true, false) == SoLoud::SO_NO_ERROR);
	auto h3 = e.start(wav3);
	TASK_CHECK(e.soloud.setWavStreamDirection(h3, 1) == SoLoud::SO_NO_ERROR);
	for (unsigned iter = 0; iter < 12; iter++)
		e.mix(out, 256);
	TASK_CHECK(e.soloud.isValidVoiceHandle(h3));
	TASK_CHECK(nearEqual(e.soloud.getStreamPosition(h3), wav3.getLength(), 1e-9));

	// A legal seek brings the coordinate back inside, and reverse sounds again.
	TASK_CHECK(e.soloud.setWavStreamDirection(h3, -1) == SoLoud::SO_NO_ERROR);
	TASK_CHECK(e.soloud.seek(h3, 0.005) == SoLoud::SO_NO_ERROR);
	e.mix(out, 8);
	bool anySound = false;
	for (float v : out)
		if (v != 0.0f) anySound = true;
	TASK_CHECK(anySound);
	return 0;
}

static int transport_stream_time_only_sounded()
{
	const unsigned N = 300, rate = 48000, outRate = 48000;
	auto bytes = makeWav(WavSpec{N, 1, rate, false});
	Engine e;
	TASK_CHECK(e.init(outRate));
	SoLoud::WavStream wav;
	TASK_CHECK(wav.loadMem(bytes.data(), (unsigned)bytes.size(), true, false) == SoLoud::SO_NO_ERROR);
	auto h = e.start(wav);
	TASK_CHECK(e.soloud.setWavStreamDirection(h, 1) == SoLoud::SO_NO_ERROR);

	std::vector<float> out;
	// 300 frames of material at rate 1:1 means silence after 300 output frames.
	e.mix(out, 512);
	// Only the first 300 output frames sounded; stream time reflects that.
	TASK_CHECK(nearEqual(e.soloud.getStreamTime(h), 300.0 / (double)outRate, 1e-6));

	// Reverse keeps accumulating stream time while audible.
	TASK_CHECK(e.soloud.setWavStreamDirection(h, -1) == SoLoud::SO_NO_ERROR);
	TASK_CHECK(e.soloud.seek(h, 0.005) == SoLoud::SO_NO_ERROR); // frame 240
	double t0 = e.soloud.getStreamTime(h);
	e.mix(out, 64);
	TASK_CHECK(nearEqual(e.soloud.getStreamTime(h), t0 + 64.0 / (double)outRate, 1e-6));
	return 0;
}

static int transport_invalid_calls_keep_state()
{
	const unsigned N = 2048, rate = 48000, outRate = 48000;
	auto bytes = makeWav(WavSpec{N, 2, rate, false});
	Engine e;
	TASK_CHECK(e.init(outRate));
	SoLoud::WavStream wav;
	TASK_CHECK(wav.loadMem(bytes.data(), (unsigned)bytes.size(), true, false) == SoLoud::SO_NO_ERROR);
	auto h = e.start(wav);

	// Bad direction values.
	TASK_CHECK(e.soloud.setWavStreamDirection(h, 0) == SoLoud::INVALID_PARAMETER);
	TASK_CHECK(e.soloud.setWavStreamDirection(h, 2) == SoLoud::INVALID_PARAMETER);
	TASK_CHECK(e.soloud.setWavStreamDirection(h, -2) == SoLoud::INVALID_PARAMETER);
	// Invalid handle.
	TASK_CHECK(e.soloud.setWavStreamDirection(0, 1) == SoLoud::INVALID_PARAMETER);
	TASK_CHECK(e.soloud.setWavStreamDirection(h ^ 0x123000, 1) == SoLoud::INVALID_PARAMETER);

	// Voice group handles are rejected.
	auto group = e.soloud.createVoiceGroup();
	TASK_CHECK(group != 0);
	TASK_CHECK(e.soloud.addVoiceToGroup(group, h) == SoLoud::SO_NO_ERROR);
	TASK_CHECK(e.soloud.setWavStreamDirection(group, -1) == SoLoud::INVALID_PARAMETER);
	TASK_CHECK(e.soloud.destroyVoiceGroup(group) == SoLoud::SO_NO_ERROR);

	// A non-stream Wav source is rejected.
	SoLoud::Wav mem;
	TASK_CHECK(mem.loadMem(bytes.data(), (unsigned)bytes.size(), true, true) == SoLoud::SO_NO_ERROR);
	auto hw = e.start(mem);
	TASK_CHECK(e.soloud.setWavStreamDirection(hw, -1) == SoLoud::INVALID_PARAMETER);

	// A voice routed through a Bus is rejected.
	SoLoud::Bus bus;
	auto busHandle = e.soloud.play(bus);
	TASK_CHECK(busHandle != 0);
	auto hb = bus.play(wav);
	TASK_CHECK(hb != 0);
	TASK_CHECK(e.soloud.setWavStreamDirection(hb, -1) == SoLoud::INVALID_PARAMETER);

	// A looping voice is rejected.
	SoLoud::WavStream loopWav;
	TASK_CHECK(loopWav.loadMem(bytes.data(), (unsigned)bytes.size(), true, false) == SoLoud::SO_NO_ERROR);
	loopWav.setLooping(true);
	auto hl = e.soloud.play(loopWav);
	TASK_CHECK(e.soloud.setWavStreamDirection(hl, -1) == SoLoud::INVALID_PARAMETER);

	// A filtered voice is rejected.
	SoLoud::WavStream filtWav;
	TASK_CHECK(filtWav.loadMem(bytes.data(), (unsigned)bytes.size(), true, false) == SoLoud::SO_NO_ERROR);
	TestFilter testFilter;
	filtWav.setFilter(0, &testFilter);
	auto hf = e.start(filtWav);
	TASK_CHECK(e.soloud.setWavStreamDirection(hf, -1) == SoLoud::INVALID_PARAMETER);

	// The original voice is still on the untouched legacy path and plays
	// forward PCM, so nothing above changed its transport state.
	std::vector<float> out;
	e.mix(out, 256);
	unsigned nonzero = 0;
	for (float v : out)
		if (v != 0.0f) nonzero++;
	TASK_CHECK(nonzero > 0);
	TASK_CHECK(!e.soloud.getLooping(h));
	// Rejected calls never reset panning or gain.
	TASK_CHECK(e.soloud.getVolume(h) == 1.0f);
	TASK_CHECK(e.soloud.getPan(h) == 0.0f);
	return 0;
}

// ===================================================================
// fraction group
// ===================================================================

static int fraction_fractional_step_point()
{
	const unsigned N = 8192, rate = 32000, outRate = 48000;
	auto bytes = makeWav(WavSpec{N, 2, rate, false});
	Engine e;
	TASK_CHECK(e.init(outRate));
	e.soloud.setMainResampler(SoLoud::Soloud::RESAMPLER_POINT);
	SoLoud::WavStream wav;
	TASK_CHECK(wav.loadMem(bytes.data(), (unsigned)bytes.size(), true, false) == SoLoud::SO_NO_ERROR);
	auto h = e.start(wav);
	TASK_CHECK(e.soloud.setWavStreamDirection(h, 1) == SoLoud::SO_NO_ERROR);

	auto step = makeStep(rate, 1.0f, outRate);
	RefState ref{0, 1, step, N, 2, rate, SoLoud::Soloud::RESAMPLER_POINT};

	std::vector<float> out;
	for (unsigned chunk : {1u, 7u, 257u})
	{
		e.mix(out, chunk);
		unsigned mismatch = 0;
		TASK_CHECK(matchRange(out, 0, chunk, ref, 2, 1e-6, mismatch));
	}

	// Reverse with the same fractional step keeps the fraction intact.
	TASK_CHECK(e.soloud.setWavStreamDirection(h, -1) == SoLoud::SO_NO_ERROR);
	RefState rev{ref.x, -1, step, N, 2, rate, SoLoud::Soloud::RESAMPLER_POINT};
	for (unsigned chunk : {7u, 257u, 1u})
	{
		e.mix(out, chunk);
		unsigned mismatch = 0;
		TASK_CHECK(matchRange(out, 0, chunk, rev, 2, 1e-6, mismatch));
	}
	return 0;
}

static int fraction_fractional_step_linear()
{
	const unsigned N = 8192, rate = 44100, outRate = 48000;
	auto bytes = makeWav(WavSpec{N, 2, rate, false});
	Engine e;
	TASK_CHECK(e.init(outRate));
	// LINEAR is the default; set it explicitly anyway.
	e.soloud.setMainResampler(SoLoud::Soloud::RESAMPLER_LINEAR);
	SoLoud::WavStream wav;
	TASK_CHECK(wav.loadMem(bytes.data(), (unsigned)bytes.size(), true, false) == SoLoud::SO_NO_ERROR);
	auto h = e.start(wav);
	TASK_CHECK(e.soloud.setWavStreamDirection(h, 1) == SoLoud::SO_NO_ERROR);

	auto step = makeStep(rate, 1.0f, outRate);
	RefState ref{0, 1, step, N, 2, rate, SoLoud::Soloud::RESAMPLER_LINEAR};

	std::vector<float> out;
	e.mix(out, 257);
	unsigned mismatch = 0;
	TASK_CHECK(matchRange(out, 0, 257, ref, 2, 1e-6, mismatch));

	// Reverse mid-stream; fractional part must not be flipped.
	TASK_CHECK(e.soloud.setWavStreamDirection(h, -1) == SoLoud::SO_NO_ERROR);
	RefState rev{ref.x, -1, step, N, 2, rate, SoLoud::Soloud::RESAMPLER_LINEAR};
	e.mix(out, 257);
	TASK_CHECK(matchRange(out, 0, 257, rev, 2, 1e-6, mismatch));

	// The last material frame clamps its right neighbour instead of reading
	// out. Switch back to forward so the coordinate walks into the end clamp.
	TASK_CHECK(e.soloud.setWavStreamDirection(h, 1) == SoLoud::SO_NO_ERROR);
	TASK_CHECK(e.soloud.seek(h, wav.getLength() - 0.001) == SoLoud::SO_NO_ERROR);
	RefState tail{(long long)floor((wav.getLength() - 0.001) * rate) * (long long)FRAC_MUL,
		1, step, N, 2, rate, SoLoud::Soloud::RESAMPLER_LINEAR};
	e.mix(out, 64);
	TASK_CHECK(matchRange(out, 0, 64, tail, 2, 1e-6, mismatch));
	return 0;
}

static int fraction_speed_change_keeps_x()
{
	const unsigned N = 16384, rate = 48000, outRate = 48000;
	auto bytes = makeWav(WavSpec{N, 2, rate, false});
	Engine e;
	TASK_CHECK(e.init(outRate));
	SoLoud::WavStream wav;
	TASK_CHECK(wav.loadMem(bytes.data(), (unsigned)bytes.size(), true, false) == SoLoud::SO_NO_ERROR);
	auto h = e.start(wav);
	TASK_CHECK(e.soloud.setWavStreamDirection(h, 1) == SoLoud::SO_NO_ERROR);

	auto step1 = makeStep(rate, 1.0f, outRate);
	RefState ref{0, 1, step1, N, 2, rate, SoLoud::Soloud::RESAMPLER_LINEAR};
	std::vector<float> out;
	e.mix(out, 100);
	unsigned mismatch0 = 0;
	TASK_CHECK(matchRange(out, 0, 100, ref, 2, 1e-6, mismatch0));

	double posBefore = e.soloud.getStreamPosition(h);
	// Relative speed uses the positive absolute value; zero/negative rejected.
	TASK_CHECK(e.soloud.setRelativePlaySpeed(h, 0.0f) == SoLoud::INVALID_PARAMETER);
	TASK_CHECK(e.soloud.setRelativePlaySpeed(h, -1.0f) == SoLoud::INVALID_PARAMETER);
	TASK_CHECK(e.soloud.setRelativePlaySpeed(h, 2.0f) == SoLoud::SO_NO_ERROR);
	// Changing speed must not move the material coordinate.
	TASK_CHECK(nearEqual(e.soloud.getStreamPosition(h), posBefore, 1e-12));

	// Continue the same coordinate with the new (positive absolute) step.
	auto step2 = makeStep(rate, 2.0f, outRate);
	RefState ref2{ref.x, 1, step2, N, 2, rate, SoLoud::Soloud::RESAMPLER_LINEAR};
	e.mix(out, 257);
	unsigned mismatch = 0;
	TASK_CHECK(matchRange(out, 0, 257, ref2, 2, 1e-6, mismatch));
	return 0;
}

static int fraction_mono_material()
{
	const unsigned N = 4096, rate = 24000, outRate = 48000;
	auto bytes = makeWav(WavSpec{N, 1, rate, false});
	Engine e;
	TASK_CHECK(e.init(outRate, 512, 2));
	e.soloud.setMainResampler(SoLoud::Soloud::RESAMPLER_LINEAR);
	SoLoud::WavStream wav;
	TASK_CHECK(wav.loadMem(bytes.data(), (unsigned)bytes.size(), true, false) == SoLoud::SO_NO_ERROR);
	auto h = e.start(wav);
	TASK_CHECK(e.soloud.setWavStreamDirection(h, -1) == SoLoud::SO_NO_ERROR);
	TASK_CHECK(e.soloud.seek(h, 0.1) == SoLoud::SO_NO_ERROR);

	auto step = makeStep(rate, 1.0f, outRate);
	RefState ref{(long long)(0.1 * rate) * (long long)FRAC_MUL, -1, step, N, 1, rate, SoLoud::Soloud::RESAMPLER_LINEAR};
	std::vector<float> out;
	e.mix(out, 257);
	// Mono source is panned to both output channels; compare channel 0 and
	// require channel 1 to carry the same signal.
	unsigned mismatch = 0;
	for (unsigned i = 0; i < 257; i++)
	{
		float expect[2] = {0, 0};
		bool audible = refSample(ref, expect);
		float wanted = audible ? expect[0] : 0.0f;
		if (fabs(out[2 * i] - wanted) > 1e-6) mismatch++;
		if (fabs(out[2 * i + 1] - wanted) > 1e-6) mismatch++;
		refAdvance(ref);
	}
	TASK_CHECK(mismatch == 0);
	return 0;
}

// ===================================================================
// storage group
// ===================================================================

static int storage_loadmem_pcm16()
{
	const unsigned N = 3000, rate = 48000, outRate = 48000;
	auto bytes = makeWav(WavSpec{N, 2, rate, false});
	Engine e;
	TASK_CHECK(e.init(outRate));
	SoLoud::WavStream wav;
	TASK_CHECK(wav.loadMem(bytes.data(), (unsigned)bytes.size(), true, false) == SoLoud::SO_NO_ERROR);
	auto h = e.start(wav);
	TASK_CHECK(e.soloud.setWavStreamDirection(h, -1) == SoLoud::SO_NO_ERROR);
	TASK_CHECK(e.soloud.seek(h, 0.05) == SoLoud::SO_NO_ERROR); // frame 2400

	auto step = makeStep(rate, 1.0f, outRate);
	RefState ref{(long long)(0.05 * rate) * (long long)FRAC_MUL, -1, step, N, 2, rate, SoLoud::Soloud::RESAMPLER_LINEAR};
	std::vector<float> out;
	for (unsigned chunk : {1u, 7u, 257u})
	{
		e.mix(out, chunk);
		unsigned mismatch = 0;
		TASK_CHECK(matchRange(out, 0, chunk, ref, 2, 1e-6, mismatch));
	}
	return 0;
}

static int storage_loadtomem_float32()
{
	const unsigned N = 3000, rate = 44100, outRate = 48000;
	auto bytes = makeWav(WavSpec{N, 2, rate, true});

	// Write the float WAV to a temp file and load it via loadToMem().
	std::string path = std::string(getenv("TMPDIR") ? getenv("TMPDIR") : "/tmp") + "/soloud_dir_f32.wav";
	FILE *fp = fopen(path.c_str(), "wb");
	TASK_CHECK(fp != 0);
	TASK_CHECK(fwrite(bytes.data(), 1, bytes.size(), fp) == bytes.size());
	fclose(fp);

	Engine e;
	TASK_CHECK(e.init(outRate));
	SoLoud::WavStream wav;
	TASK_CHECK(wav.loadToMem(path.c_str()) == SoLoud::SO_NO_ERROR);
	auto h = e.start(wav);
	TASK_CHECK(e.soloud.setWavStreamDirection(h, 1) == SoLoud::SO_NO_ERROR);

	auto step = makeStep(rate, 1.0f, outRate);
	RefState ref{0, 1, step, N, 2, rate, SoLoud::Soloud::RESAMPLER_LINEAR};
	std::vector<float> out;
	for (unsigned chunk : {7u, 257u, 1u})
	{
		e.mix(out, chunk);
		unsigned mismatch = 0;
		TASK_CHECK(matchRange(out, 0, chunk, ref, 2, 1e-6, mismatch));
	}
	remove(path.c_str());
	return 0;
}

static int storage_disk_load_windowed_reads()
{
	const unsigned N = 10000, rate = 48000, outRate = 48000;
	auto bytes = makeWav(WavSpec{N, 2, rate, false});

	std::string path = std::string(getenv("TMPDIR") ? getenv("TMPDIR") : "/tmp") + "/soloud_dir_disk.wav";
	FILE *fp = fopen(path.c_str(), "wb");
	TASK_CHECK(fp != 0);
	TASK_CHECK(fwrite(bytes.data(), 1, bytes.size(), fp) == bytes.size());
	fclose(fp);

	Engine e;
	TASK_CHECK(e.init(outRate));

	// Plain disk load(): reverse PCM is read through the streaming File.
	SoLoud::WavStream wav;
	TASK_CHECK(wav.load(path.c_str()) == SoLoud::SO_NO_ERROR);
	auto h = e.start(wav);
	TASK_CHECK(e.soloud.setWavStreamDirection(h, -1) == SoLoud::SO_NO_ERROR);
	TASK_CHECK(e.soloud.seek(h, 0.15) == SoLoud::SO_NO_ERROR); // frame 7200

	auto step = makeStep(rate, 1.0f, outRate);
	RefState ref{(long long)(0.15 * rate) * (long long)FRAC_MUL, -1, step, N, 2, rate, SoLoud::Soloud::RESAMPLER_LINEAR};
	std::vector<float> out;
	e.mix(out, 257);
	unsigned mismatch = 0;
	TASK_CHECK(matchRange(out, 0, 257, ref, 2, 1e-6, mismatch));
	// Stop the first voice so the counting-file stream is the only one audible.
	e.soloud.stop(h);

	// Counting File through loadFile(): reverse playback must read in windows,
	// never issue a file seek/read per output frame.
	CountingFile *cf = new CountingFile();
	TASK_CHECK(cf->open(path.c_str()) == SoLoud::SO_NO_ERROR);
	SoLoud::WavStream wav2;
	TASK_CHECK(wav2.loadFile(cf) == SoLoud::SO_NO_ERROR);
	auto h2 = e.start(wav2);
	TASK_CHECK(e.soloud.setWavStreamDirection(h2, -1) == SoLoud::SO_NO_ERROR);
	TASK_CHECK(e.soloud.seek(h2, 0.15) == SoLoud::SO_NO_ERROR);
	cf->readCalls = 0;
	cf->seekCalls = 0;

	// Reverse over far more than one window (window = 2048 frames).
	e.mix(out, 3000);
	TASK_CHECK(cf->readCalls > 0);
	// Reads are block-based: a handful of window loads, not thousands of frames.
	TASK_CHECK(cf->readCalls < 64);
	RefState ref2{(long long)(0.15 * rate) * (long long)FRAC_MUL, -1, step, N, 2, rate, SoLoud::Soloud::RESAMPLER_LINEAR};
	TASK_CHECK(matchRange(out, 0, 3000, ref2, 2, 1e-6, mismatch));

	remove(path.c_str());
	return 0;
}

static int storage_chunk_sizes_1_7_257()
{
	const unsigned N = 5000, rate = 32000, outRate = 48000;
	auto bytes = makeWav(WavSpec{N, 2, rate, false});
	Engine e;
	TASK_CHECK(e.init(outRate));
	e.soloud.setMainResampler(SoLoud::Soloud::RESAMPLER_LINEAR);
	SoLoud::WavStream wav;
	TASK_CHECK(wav.loadMem(bytes.data(), (unsigned)bytes.size(), true, false) == SoLoud::SO_NO_ERROR);
	auto h = e.start(wav);
	TASK_CHECK(e.soloud.setWavStreamDirection(h, 1) == SoLoud::SO_NO_ERROR);

	auto step = makeStep(rate, 1.0f, outRate);
	RefState ref{0, 1, step, N, 2, rate, SoLoud::Soloud::RESAMPLER_LINEAR};
	std::vector<float> out;
	unsigned total = 0;
	for (unsigned chunk : {1u, 7u, 257u, 7u, 1u, 257u})
	{
		e.mix(out, chunk);
		unsigned mismatch = 0;
		TASK_CHECK(matchRange(out, 0, chunk, ref, 2, 1e-6, mismatch));
		total += chunk;
	}
	TASK_CHECK(total == 530);

	// Reverse across the 512-frame read boundary with odd chunking.
	TASK_CHECK(e.soloud.setWavStreamDirection(h, -1) == SoLoud::SO_NO_ERROR);
	RefState rev{ref.x, -1, step, N, 2, rate, SoLoud::Soloud::RESAMPLER_LINEAR};
	for (unsigned chunk : {1u, 7u, 257u, 257u, 7u})
	{
		e.mix(out, chunk);
		unsigned mismatch = 0;
		TASK_CHECK(matchRange(out, 0, chunk, rev, 2, 1e-6, mismatch));
	}
	return 0;
}

// ===================================================================
// Registration
// ===================================================================

#define TASK_CASE(group, name) { group, #name, name }

const struct task_case task_cases[] = {
	TASK_CASE("transport", transport_enable_after_legacy_uses_delivered_position),
	TASK_CASE("transport", transport_forward_then_reverse),
	TASK_CASE("transport", transport_reverse_seek_forward),
	TASK_CASE("transport", transport_pause_holds_position),
	TASK_CASE("transport", transport_endpoints_silence_and_autostop),
	TASK_CASE("transport", transport_stream_time_only_sounded),
	TASK_CASE("transport", transport_invalid_calls_keep_state),

	TASK_CASE("fraction", fraction_fractional_step_point),
	TASK_CASE("fraction", fraction_fractional_step_linear),
	TASK_CASE("fraction", fraction_speed_change_keeps_x),
	TASK_CASE("fraction", fraction_mono_material),

	TASK_CASE("storage", storage_loadmem_pcm16),
	TASK_CASE("storage", storage_loadtomem_float32),
	TASK_CASE("storage", storage_disk_load_windowed_reads),
	TASK_CASE("storage", storage_chunk_sizes_1_7_257),
};

const size_t task_case_count = sizeof(task_cases) / sizeof(task_cases[0]);
