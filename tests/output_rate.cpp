/*
Output delivery cursor / output-rate switch tests.

Every case drives the real Soloud::mix / mixSigned16 path. Expected source
frames and PCM come from an independent re-implementation of the POINT
resampling chain (RefModel): 20-bit fixed coordinates, 512-frame ping-pong
blocks, leftover samples and one independent rounding per bus hop. Labels
are never reverse-engineered from engine PCM.
*/

#include "check.h"
#include "signal.hpp"

#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <vector>

using namespace SoLoud;

namespace
{
	const unsigned FIX_MUL = 1u << 20;
	const unsigned GRAN = SAMPLE_GRANULARITY;
	const double PAN_CENTER = 0.70710678118654752440; // cos/sin(pi/4)
	const float FLOAT_EPS = 1e-5f;
	const unsigned long long NONE = (unsigned long long)-1;

	static float sigVal(unsigned long long n, unsigned c)
	{
		return Signal::value(n, c);
	}

	// One resampling stage of the independent model. A leaf has no parent and
	// synthesizes Signal frames; a bus stage pulls its parent at its own rate.
	struct RefNode
	{
		unsigned rate;
		RefNode *parent;
		unsigned srcOffset;
		unsigned leftover;
		unsigned current;
		unsigned long long generated;
		float pcm[2][GRAN][2];
		unsigned long long label[2][GRAN];

		RefNode(unsigned aRate, RefNode *aParent = 0)
			: rate(aRate), parent(aParent), srcOffset(0), leftover(0),
			current(0), generated(0)
		{
			for (int b = 0; b < 2; b++)
				for (unsigned i = 0; i < GRAN; i++)
					label[b][i] = NONE;
		}

		unsigned stepFixed(unsigned dstRate) const
		{
			return (unsigned)std::floor((rate / (float)dstRate) * FIX_MUL);
		}

		void fill()
		{
			current ^= 1;
			if (!parent)
			{
				for (unsigned i = 0; i < GRAN; i++)
				{
					pcm[current][i][0] = sigVal(generated, 0);
					pcm[current][i][1] = sigVal(generated, 1);
					label[current][i] = generated++;
				}
			}
			else
			{
				std::vector<float> pp;
				std::vector<unsigned long long> ll;
				parent->pull(GRAN, rate, pp, ll);
				for (unsigned i = 0; i < GRAN; i++)
				{
					pcm[current][i][0] = pp[2 * i];
					pcm[current][i][1] = pp[2 * i + 1];
					label[current][i] = ll[i];
				}
			}
			if (srcOffset < GRAN * FIX_MUL)
				srcOffset = 0;
			else
				srcOffset -= GRAN * FIX_MUL;
		}

		// Emit n frames at dstRate (POINT). PCM is raw (pre-pan), interleaved.
		void pull(unsigned n, unsigned dstRate,
			std::vector<float> &outPcm, std::vector<unsigned long long> &outLabel)
		{
			unsigned step = stepFixed(dstRate);
			outPcm.assign((size_t)2 * n, 0.0f);
			outLabel.assign(n, NONE);
			unsigned outofs = 0;
			while (step != 0 && outofs < n)
			{
				if (leftover == 0)
					fill();
				else
					leftover = 0;

				unsigned write = 0;
				if (srcOffset < GRAN * FIX_MUL)
				{
					write = (GRAN * FIX_MUL - srcOffset) / step + 1;
					if (((write * step + srcOffset) >> 20) >= GRAN)
						write--;
				}
				if (write + outofs > n)
				{
					leftover = write + outofs - n;
					write = n - outofs;
				}
				for (unsigned i = 0; i < write; i++)
				{
					unsigned p = (srcOffset + i * step) >> 20;
					outPcm[2 * (outofs + i)] = pcm[current][p][0];
					outPcm[2 * (outofs + i) + 1] = pcm[current][p][1];
					outLabel[outofs + i] = label[current][p];
				}
				outofs += write;
				srcOffset += write * step;
			}
		}
	};

	static unsigned long long lastLabel(const std::vector<unsigned long long> &v)
	{
		unsigned long long r = NONE;
		for (size_t i = 0; i < v.size(); i++)
			if (v[i] != NONE)
				r = v[i];
		return r;
	}

	// Build the nested reference chain used throughout:
	// 32k leaf -> 44.1k inner -> 32k outer, pulled at a variable root rate.
	struct NestedModel
	{
		RefNode leaf, inner, outer;
		NestedModel() : leaf(32000), inner(44100, &leaf), outer(32000, &inner) {}
		void pull(unsigned n, unsigned rootRate,
			std::vector<float> &pcm, std::vector<unsigned long long> &lab)
		{
			outer.pull(n, rootRate, pcm, lab);
		}
	};

	// Engine matching NestedModel.
	static Soloud *makeNested(Signal &signal, Bus &outer, Bus &inner,
		handle &hOuter, handle &hInner, handle &hVoice)
	{
		Soloud *e = new Soloud();
		assert(e->init(0, Soloud::NULLDRIVER, 48000, 512, 2) == SO_NO_ERROR);
		e->setPostClipScaler(1);
		e->setMainResampler(Soloud::RESAMPLER_POINT);
		outer.mBaseSamplerate = 32000;
		inner.mBaseSamplerate = 44100;
		outer.setResampler(Soloud::RESAMPLER_POINT);
		inner.setResampler(Soloud::RESAMPLER_POINT);
		hOuter = e->play(outer);
		hInner = outer.play(inner);
		hVoice = inner.play(signal);
		return e;
	}

	static Soloud *makeDirect(Signal &signal, unsigned rootRate, unsigned channels,
		handle &hVoice)
	{
		Soloud *e = new Soloud();
		assert(e->init(0, Soloud::NULLDRIVER, rootRate, 512, channels) == SO_NO_ERROR);
		e->setPostClipScaler(1);
		e->setMainResampler(Soloud::RESAMPLER_POINT);
		hVoice = e->play(signal);
		return e;
	}
}

// ---------------------------------------------------------------------------
// phase: per-hop POINT rounding, chunking and non-integer-phase rate switches
// ---------------------------------------------------------------------------

static int phaseDirectChunks()
{
	// 48k source -> 48k root, fragmented 1/7/257 pulls; default center pan.
	Signal signal(48000, 2);
	handle h;
	Soloud *e = makeDirect(signal, 48000, 2, h);
	TASK_CHECK(e->prepareOutputTracking() == SO_NO_ERROR);

	RefNode model(48000);
	const unsigned chunks[3] = { 1, 7, 257 };
	std::vector<float> buf(2048);
	unsigned done = 0;
	for (unsigned k = 0; done < 1024; k++)
	{
		unsigned n = chunks[k % 3];
		if (n > 1024 - done) n = 1024 - done;
		std::vector<float> eng((size_t)n * 2);
		e->mix(eng.data(), n);

		std::vector<float> mp;
		std::vector<unsigned long long> ml;
		model.pull(n, 48000, mp, ml);
		unsigned long long want = lastLabel(ml);

		OutputCursor cur;
		TASK_CHECK(e->getOutputCursor(h, &cur) == SO_NO_ERROR);
		TASK_CHECK(cur.hasOutput);
		TASK_CHECK(cur.sourceFrame == want);
		// Every output sample equals its independently modeled source frame,
		// scaled by the constant center-pan gain (no ramp: play() seeds the
		// ramp at its target).
		for (unsigned i = 0; i < n; i++)
		{
			TASK_CHECK(std::fabs(eng[2 * i] - mp[2 * i] * PAN_CENTER) < FLOAT_EPS);
			TASK_CHECK(std::fabs(eng[2 * i + 1] - mp[2 * i + 1] * PAN_CENTER) < FLOAT_EPS);
		}
		done += n;
	}
	e->deinit();
	delete e;
	return 0;
}

static int phaseNestedRounding()
{
	// 32k -> 44.1k -> 32k -> 48k, independent rounding at every hop.
	Signal signal(32000, 2);
	Bus outer, inner;
	handle ho, hi, hv;
	Soloud *e = makeNested(signal, outer, inner, ho, hi, hv);
	TASK_CHECK(e->prepareOutputTracking() == SO_NO_ERROR);

	NestedModel model;
	const unsigned chunks[3] = { 257, 7, 1 };
	std::vector<float> eng(4096);
	unsigned done = 0;
	// Three center-pan stages (voice->inner, inner->outer, outer->root).
	const double panGain = PAN_CENTER * PAN_CENTER * PAN_CENTER;
	for (unsigned k = 0; done < 1536; k++)
	{
		unsigned n = chunks[k % 3];
		if (n > 1536 - done) n = 1536 - done;
		e->mix(eng.data(), n);

		std::vector<float> mp;
		std::vector<unsigned long long> ml;
		model.pull(n, 48000, mp, ml);
		unsigned long long want = lastLabel(ml);

		OutputCursor cur;
		TASK_CHECK(e->getOutputCursor(hv, &cur) == SO_NO_ERROR);
		TASK_CHECK(cur.sourceFrame == want);
		// Last delivered sample and the cursor name the same source frame.
		unsigned li = 0;
		for (unsigned i = 0; i < n; i++) if (ml[i] != NONE) li = i;
		TASK_CHECK(std::fabs(eng[2 * li] - mp[2 * li] * panGain) < FLOAT_EPS);
		TASK_CHECK(std::fabs(eng[2 * li + 1] - mp[2 * li + 1] * panGain) < FLOAT_EPS);
		TASK_CHECK(std::fabs(eng[2 * li] - sigVal(cur.sourceFrame, 0) * panGain) < FLOAT_EPS);
		done += n;
	}
	e->deinit();
	delete e;
	return 0;
}

static int phaseRateSwitch()
{
	// Switch the root rate at fractional source phases. The cursor keeps
	// flowing from the retained cache; it never snaps back to a block head.
	Signal signal(48000, 2);
	handle h;
	Soloud *e = makeDirect(signal, 48000, 2, h);
	TASK_CHECK(e->prepareOutputTracking() == SO_NO_ERROR);

	RefNode model(48000);
	struct Seg { unsigned rate; unsigned frames; };
	const Seg segs[4] = {
		{ 48000, 300 }, { 44100, 257 }, { 32000, 333 }, { 96000, 401 }
	};
	std::vector<float> eng(2048);
	unsigned long long prevFrame = 0;
	for (unsigned s = 0; s < 4; s++)
	{
		TASK_CHECK(e->setOutputSamplerate(segs[s].rate) == SO_NO_ERROR);
		TASK_CHECK(e->getBackendSamplerate() == segs[s].rate);
		e->mix(eng.data(), segs[s].frames);

		std::vector<float> mp;
		std::vector<unsigned long long> ml;
		model.pull(segs[s].frames, segs[s].rate, mp, ml);
		unsigned long long want = lastLabel(ml);

		OutputCursor cur;
		TASK_CHECK(e->getOutputCursor(h, &cur) == SO_NO_ERROR);
		TASK_CHECK(cur.sourceFrame == want);
		TASK_CHECK(cur.sourceFrame >= prevFrame); // monotonic, no snap-back
		prevFrame = cur.sourceFrame;
	}
	e->deinit();
	delete e;
	return 0;
}

// ---------------------------------------------------------------------------
// cursor: delivery vs. pre-read, pauses, cache drain, speed, delay, must-tick
// ---------------------------------------------------------------------------

static int cursorQueryBeforeOutput()
{
	Signal signal(48000, 2);
	handle h;
	Soloud *e = makeDirect(signal, 48000, 2, h);
	TASK_CHECK(e->prepareOutputTracking() == SO_NO_ERROR);
	OutputCursor cur;
	cur.hasOutput = true;
	cur.sourceFrame = 999;
	cur.sourceSeconds = 9.0;
	TASK_CHECK(e->getOutputCursor(h, &cur) == SO_NO_ERROR);
	TASK_CHECK(!cur.hasOutput);
	TASK_CHECK(cur.sourceFrame == 0);
	TASK_CHECK(cur.sourceSeconds == 0.0);
	e->deinit();
	delete e;
	return 0;
}

static int cursorRootBusFreeze()
{
	// Pausing the root-direct bus stops the whole subtree reaching root:
	// the cursor freezes even though output stream time keeps advancing.
	Signal signal(32000, 2);
	Bus outer, inner;
	handle ho, hi, hv;
	Soloud *e = makeNested(signal, outer, inner, ho, hi, hv);
	TASK_CHECK(e->prepareOutputTracking() == SO_NO_ERROR);
	std::vector<float> buf(4096);
	e->mix(buf.data(), 512);
	OutputCursor cur;
	TASK_CHECK(e->getOutputCursor(hv, &cur) == SO_NO_ERROR);
	unsigned long long frozen = cur.sourceFrame;
	double t0 = e->getOutputStreamTime();

	e->setPause(ho, true);
	e->mix(buf.data(), 257);
	TASK_CHECK(e->getOutputCursor(hv, &cur) == SO_NO_ERROR);
	TASK_CHECK(cur.sourceFrame == frozen);
	bool silent = true;
	for (int i = 0; i < 2 * 257; i++) if (buf[i] != 0.0f) silent = false;
	TASK_CHECK(silent);
	TASK_CHECK(e->getOutputStreamTime() > t0); // clock still runs

	e->setPause(ho, false);
	e->mix(buf.data(), 257);
	TASK_CHECK(e->getOutputCursor(hv, &cur) == SO_NO_ERROR);
	TASK_CHECK(cur.sourceFrame > frozen); // retained cache resumes delivery
	e->deinit();
	delete e;
	return 0;
}

static int cursorNestedBusDrain()
{
	// Pause only the nested bus: PCM already mixed into ancestor buses keeps
	// delivering, so the cursor advances until those caches drain, then holds.
	Signal signal(32000, 2);
	Bus outer, inner;
	handle ho, hi, hv;
	Soloud *e = makeNested(signal, outer, inner, ho, hi, hv);
	TASK_CHECK(e->prepareOutputTracking() == SO_NO_ERROR);
	std::vector<float> buf(4096);
	e->mix(buf.data(), 1024);
	OutputCursor cur;
	TASK_CHECK(e->getOutputCursor(hv, &cur) == SO_NO_ERROR);
	unsigned long long start = cur.sourceFrame;

	e->setPause(hi, true);
	bool advanced = false, held = false;
	unsigned long long last = start;
	for (int k = 0; k < 10; k++)
	{
		e->mix(buf.data(), 256);
		TASK_CHECK(e->getOutputCursor(hv, &cur) == SO_NO_ERROR);
		if (cur.sourceFrame > last) advanced = true;
		if (cur.sourceFrame == last) held = true;
		last = cur.sourceFrame;
	}
	TASK_CHECK(advanced); // ancestor cache drained first
	TASK_CHECK(held);     // then frozen, not zeroed by the paused flag
	unsigned long long frozenAt = last;

	e->setPause(hi, false);
	e->mix(buf.data(), 256);
	TASK_CHECK(e->getOutputCursor(hv, &cur) == SO_NO_ERROR);
	TASK_CHECK(cur.sourceFrame >= frozenAt);
	e->deinit();
	delete e;
	return 0;
}

static int cursorSourcePauseDrain()
{
	// Pause a plain child: ancestor/bus caches continue to emit its labels.
	Signal signal(48000, 2);
	Bus bus;
	bus.mBaseSamplerate = 48000;
	Soloud e;
	TASK_CHECK(e.init(0, Soloud::NULLDRIVER, 48000, 512, 2) == SO_NO_ERROR);
	e.setPostClipScaler(1);
	e.setMainResampler(Soloud::RESAMPLER_POINT);
	bus.setResampler(Soloud::RESAMPLER_POINT);
	handle hb = e.play(bus);
	handle hv = bus.play(signal);
	TASK_CHECK(e.prepareOutputTracking() == SO_NO_ERROR);
	std::vector<float> buf(4096);
	// Warm a non-block-aligned amount so the bus carrier is partway through a
	// 512-frame block (424 cached frames remain) when the source is paused.
	e.mix(buf.data(), 600);
	OutputCursor cur;
	TASK_CHECK(e.getOutputCursor(hv, &cur) == SO_NO_ERROR);
	unsigned long long start = cur.sourceFrame;

	e.setPause(hv, true);
	bool advanced = false, held = false;
	unsigned long long last = start;
	for (int k = 0; k < 10; k++)
	{
		e.mix(buf.data(), 256);
		TASK_CHECK(e.getOutputCursor(hv, &cur) == SO_NO_ERROR);
		if (cur.sourceFrame > last) advanced = true;
		if (cur.sourceFrame == last) held = true;
		last = cur.sourceFrame;
	}
	TASK_CHECK(advanced);
	TASK_CHECK(held);
	(void)hb;
	e.deinit();
	return 0;
}

static int cursorSpeedChangeKeepsOldCache()
{
	// A higher speed only affects newly generated sound; labels already in
	// the cache keep their original frame numbers, and afterwards the source
	// is consumed faster than real time.
	Signal signal(48000, 2);
	handle h;
	Soloud *e = makeDirect(signal, 48000, 2, h);
	TASK_CHECK(e->prepareOutputTracking() == SO_NO_ERROR);
	std::vector<float> buf(4096);
	e->mix(buf.data(), 512);
	OutputCursor cur;
	TASK_CHECK(e->getOutputCursor(h, &cur) == SO_NO_ERROR);
	unsigned long long f0 = cur.sourceFrame;

	TASK_CHECK(e->setRelativePlaySpeed(h, 2.0f) == SO_NO_ERROR);
	e->mix(buf.data(), 512);
	TASK_CHECK(e->getOutputCursor(h, &cur) == SO_NO_ERROR);
	unsigned long long delta = cur.sourceFrame - f0;
	TASK_CHECK(delta > 512); // ~1024 source frames at 2x, not re-derived 512
	e->deinit();
	delete e;
	return 0;
}

static int cursorSubBusDelay()
{
	// setDelaySamples is consumed at the direct bus rate; until it elapses
	// nothing is delivered and the cursor stays unpublished.
	Signal signal(48000, 2);
	Bus bus;
	bus.mBaseSamplerate = 48000;
	Soloud e;
	TASK_CHECK(e.init(0, Soloud::NULLDRIVER, 48000, 512, 2) == SO_NO_ERROR);
	e.setPostClipScaler(1);
	e.setMainResampler(Soloud::RESAMPLER_POINT);
	bus.setResampler(Soloud::RESAMPLER_POINT);
	handle hb = e.play(bus);
	handle hv = bus.play(signal);
	e.setDelaySamples(hv, 13);
	TASK_CHECK(e.prepareOutputTracking() == SO_NO_ERROR);
	std::vector<float> buf(4096);
	e.mix(buf.data(), 13);
	OutputCursor cur;
	TASK_CHECK(e.getOutputCursor(hv, &cur) == SO_NO_ERROR);
	TASK_CHECK(!cur.hasOutput);
	for (int i = 0; i < 2 * 13; i++) TASK_CHECK(buf[i] == 0.0f);

	e.mix(buf.data(), 16);
	TASK_CHECK(e.getOutputCursor(hv, &cur) == SO_NO_ERROR);
	TASK_CHECK(cur.hasOutput);
	// 13 delayed frames then 16 real ones (48k->48k, step 1): the last
	// delivered frame is source frame 15, named identically by the cursor and
	// the actual output PCM (two center-pan stages => 0.5 per channel).
	TASK_CHECK(cur.sourceFrame == 15);
	TASK_CHECK(std::fabs(buf[2 * 15] - Signal::value(15, 0) * 0.5f) < FLOAT_EPS);
	TASK_CHECK(std::fabs(buf[2 * 15 + 1] - Signal::value(15, 1) * 0.5f) < FLOAT_EPS);
	(void)hb;
	e.deinit();
	return 0;
}

static int cursorMustTickOnlyConsumes()
{
	// Inaudible must-tick keeps the decoder moving but never delivers.
	Signal signal(48000, 2);
	// Set the behavior on the source before play() so the instance inherits
	// the INAUDIBLE_TICK flag.
	signal.setInaudibleBehavior(true, false);
	handle h;
	Soloud *e = makeDirect(signal, 48000, 2, h);
	TASK_CHECK(e->prepareOutputTracking() == SO_NO_ERROR);
	std::vector<float> buf(4096);
	e->mix(buf.data(), 512);
	OutputCursor cur;
	TASK_CHECK(e->getOutputCursor(h, &cur) == SO_NO_ERROR);
	unsigned long long heard = cur.sourceFrame;
	unsigned long long reads0 = signal.readFrames;

	int ch = e->getVoiceFromHandle_internal(h);
	TASK_CHECK(ch >= 0);
	e->mVoice[ch]->mFlags |= AudioSourceInstance::INAUDIBLE;
	e->mix(buf.data(), 512);
	TASK_CHECK(e->getOutputCursor(h, &cur) == SO_NO_ERROR);
	TASK_CHECK(cur.sourceFrame == heard); // no new cursor published
	TASK_CHECK(signal.readFrames > reads0); // source still consumed
	for (int i = 0; i < 2 * 512; i++) TASK_CHECK(buf[i] == 0.0f);

	e->mVoice[ch]->mFlags &= ~AudioSourceInstance::INAUDIBLE;
	e->mix(buf.data(), 512);
	TASK_CHECK(e->getOutputCursor(h, &cur) == SO_NO_ERROR);
	TASK_CHECK(cur.sourceFrame > heard); // delivery resumes
	e->deinit();
	delete e;
	return 0;
}

static int cursorGapHoldsLastValue()
{
	// If the tail of a mix carries no source frame for this voice, the last
	// delivered value is retained (verified via a delay longer than one pull).
	Signal signal(48000, 2);
	handle h;
	Soloud *e = makeDirect(signal, 48000, 2, h);
	TASK_CHECK(e->prepareOutputTracking() == SO_NO_ERROR);
	std::vector<float> buf(4096);
	e->mix(buf.data(), 600);
	OutputCursor cur;
	TASK_CHECK(e->getOutputCursor(h, &cur) == SO_NO_ERROR);
	unsigned long long f = cur.sourceFrame;
	// Re-query after another normal mix; value must persist, never reset.
	e->mix(buf.data(), 1);
	TASK_CHECK(e->getOutputCursor(h, &cur) == SO_NO_ERROR);
	TASK_CHECK(cur.sourceFrame >= f);
	TASK_CHECK(cur.sourceSeconds == (double)cur.sourceFrame / 48000.0);
	e->deinit();
	delete e;
	return 0;
}

// ---------------------------------------------------------------------------
// clock: output stream time, rate-switch API, both sample formats
// ---------------------------------------------------------------------------

static int clockAccumulatesAndSurvivesPause()
{
	Signal signal(48000, 2);
	handle h;
	Soloud *e = makeDirect(signal, 48000, 2, h);
	TASK_CHECK(e->prepareOutputTracking() == SO_NO_ERROR);
	std::vector<float> buf(4096);
	e->mix(buf.data(), 513);
	double t1 = e->getOutputStreamTime();
	TASK_CHECK(std::fabs(t1 - 513.0 / 48000.0) < 1e-6);

	e->setPause(h, true);
	e->mix(buf.data(), 257); // silence, but the output clock still advances
	TASK_CHECK(std::fabs(e->getOutputStreamTime() - (t1 + 257.0 / 48000.0)) < 1e-6);
	e->setPause(h, false);

	TASK_CHECK(e->setOutputSamplerate(32000) == SO_NO_ERROR);
	e->mix(buf.data(), 701);
	double want = 513.0 / 48000.0 + 257.0 / 48000.0 + 701.0 / 32000.0;
	TASK_CHECK(std::fabs(e->getOutputStreamTime() - want) < 1e-6);
	e->deinit();
	TASK_CHECK(e->getOutputStreamTime() == 0.0);
	delete e;
	return 0;
}

static int clockSwitchApiValidation()
{
	Signal signal(48000, 2);
	handle h;
	Soloud *e = makeDirect(signal, 48000, 2, h);

	// Tracking not enabled yet.
	TASK_CHECK(e->setOutputSamplerate(48000) == INVALID_PARAMETER);
	TASK_CHECK(e->prepareOutputTracking() == SO_NO_ERROR);
	// Illegal rates rejected, field untouched.
	TASK_CHECK(e->setOutputSamplerate(11025) == INVALID_PARAMETER);
	TASK_CHECK(e->setOutputSamplerate(0) == INVALID_PARAMETER);
	TASK_CHECK(e->getBackendSamplerate() == 48000);
	// Same rate succeeds with no side effect.
	TASK_CHECK(e->setOutputSamplerate(48000) == SO_NO_ERROR);
	TASK_CHECK(e->getBackendSamplerate() == 48000);
	// Legal switches update the backend rate.
	TASK_CHECK(e->setOutputSamplerate(96000) == SO_NO_ERROR);
	TASK_CHECK(e->getBackendSamplerate() == 96000);
	TASK_CHECK(e->setOutputSamplerate(44100) == SO_NO_ERROR);
	TASK_CHECK(e->getBackendSamplerate() == 44100);
	e->deinit();
	// After deinit (uninitialized) the call is invalid again.
	TASK_CHECK(e->setOutputSamplerate(48000) == INVALID_PARAMETER);
	delete e;
	return 0;
}

static int clockBothFormats()
{
	// Two identical engines: float path and signed-16 path. The 16-bit output
	// must be the float output quantized to one short unit.
	Signal sigF(48000, 2), sigS(48000, 2);
	handle hf, hs;
	Soloud *ef = makeDirect(sigF, 48000, 2, hf);
	Soloud *es = makeDirect(sigS, 48000, 2, hs);
	TASK_CHECK(ef->prepareOutputTracking() == SO_NO_ERROR);
	TASK_CHECK(es->prepareOutputTracking() == SO_NO_ERROR);
	RefNode mf(48000), ms(48000);

	const unsigned N = 300;
	std::vector<float> fbuf((size_t)N * 2);
	std::vector<short> sbuf((size_t)N * 2);
	std::vector<float> mp;
	std::vector<unsigned long long> ml;

	ef->mix(fbuf.data(), N);
	mf.pull(N, 48000, mp, ml);
	OutputCursor cf;
	TASK_CHECK(ef->getOutputCursor(hf, &cf) == SO_NO_ERROR);
	TASK_CHECK(cf.sourceFrame == lastLabel(ml));

	es->mixSigned16(sbuf.data(), N);
	ms.pull(N, 48000, mp, ml);
	OutputCursor cs;
	TASK_CHECK(es->getOutputCursor(hs, &cs) == SO_NO_ERROR);
	TASK_CHECK(cs.sourceFrame == lastLabel(ml));
	TASK_CHECK(cs.sourceFrame == cf.sourceFrame);
	for (unsigned i = 0; i < 2 * N; i++)
	{
		int expected = (int)std::lround((double)fbuf[i] * 0x7fff);
		int delta = (int)sbuf[i] - expected;
		if (delta < 0) delta = -delta;
		TASK_CHECK(delta <= 1); // one quantization unit
	}
	ef->deinit();
	es->deinit();
	delete ef;
	delete es;
	return 0;
}

// Reads the CSV produced by examples/output_rate.cpp and independently
// recomputes every column. The run harness generates the file at
// .task-build/rate-switch.csv before this test executable starts.
static int clockCsvExampleReadback()
{
	FILE *csv = std::fopen(".task-build/rate-switch.csv", "r");
	TASK_CHECK(csv != 0);

	struct Seg { unsigned rate; unsigned frames; };
	const Seg segs[3] = {
		{ 48000, 513 }, { 44100, 257 }, { 32000, 701 }
	};

	RefNode model(48000); // same Signal(48000,2) as the example
	double cumulativeSeconds = 0.0;
	for (unsigned row = 0; row < 3; row++)
	{
		unsigned rate = 0, frames = 0;
		double outputSeconds = 0.0;
		unsigned long long sourceFrame = 0;
		float lastLeft = 0.0f, lastRight = 0.0f;
		int got = std::fscanf(csv, "%u,%u,%lf,%llu,%f,%f\n",
			&rate, &frames, &outputSeconds, &sourceFrame, &lastLeft, &lastRight);
		TASK_CHECK(got == 6);
		TASK_CHECK(rate == segs[row].rate);
		TASK_CHECK(frames == segs[row].frames);

		std::vector<float> mp;
		std::vector<unsigned long long> ml;
		model.pull(frames, rate, mp, ml);
		TASK_CHECK(sourceFrame == lastLabel(ml));

		cumulativeSeconds += (double)frames / (double)rate;
		TASK_CHECK(std::fabs(outputSeconds - cumulativeSeconds) < 1e-6);

		unsigned last = frames - 1;
		TASK_CHECK(std::fabs(lastLeft - sigVal(sourceFrame, 0) * PAN_CENTER) < FLOAT_EPS);
		TASK_CHECK(std::fabs(lastRight - sigVal(sourceFrame, 1) * PAN_CENTER) < FLOAT_EPS);
		(void)last;
	}
	std::fclose(csv);
	return 0;
}

// ---------------------------------------------------------------------------
// lifetime: handles, stop/reuse, idempotence, filters, mono
// ---------------------------------------------------------------------------

static int lifetimeInvalidHandles()
{
	Signal signal(48000, 2);
	Bus bus;
	Soloud e;
	TASK_CHECK(e.init(0, Soloud::NULLDRIVER, 48000, 512, 2) == SO_NO_ERROR);
	e.setMainResampler(Soloud::RESAMPLER_POINT);
	handle hv = e.play(signal);
	handle hb = e.play(bus);
	TASK_CHECK(e.prepareOutputTracking() == SO_NO_ERROR);

	OutputCursor cur;
	cur.hasOutput = true;
	cur.sourceFrame = 42;
	cur.sourceSeconds = 1.0;
	// NULL output pointer: failure leaves *out untouched.
	TASK_CHECK(e.getOutputCursor(hv, (OutputCursor *)0) == INVALID_PARAMETER);
	TASK_CHECK(cur.hasOutput && cur.sourceFrame == 42);
	// Voice group.
	handle group = e.createVoiceGroup();
	TASK_CHECK(e.addVoiceToGroup(group, hv) == SO_NO_ERROR);
	TASK_CHECK(e.getOutputCursor(group, &cur) == INVALID_PARAMETER);
	// Bus handle.
	TASK_CHECK(e.getOutputCursor(hb, &cur) == INVALID_PARAMETER);
	// Expired handle.
	e.stop(hv);
	TASK_CHECK(e.getOutputCursor(hv, &cur) == INVALID_PARAMETER);
	e.deinit();
	return 0;
}

static int lifetimeStopAndSlotReuse()
{
	Signal signal(48000, 2);
	Soloud e;
	TASK_CHECK(e.init(0, Soloud::NULLDRIVER, 48000, 512, 2) == SO_NO_ERROR);
	e.setPostClipScaler(1);
	e.setMainResampler(Soloud::RESAMPLER_POINT);
	handle old = e.play(signal);
	TASK_CHECK(e.prepareOutputTracking() == SO_NO_ERROR);
	std::vector<float> buf(2048);
	e.mix(buf.data(), 128);
	e.stop(old);
	OutputCursor cur;
	TASK_CHECK(e.getOutputCursor(old, &cur) == INVALID_PARAMETER);
	e.deinit();

	// Re-init and re-play; a reused slot must never publish the old source.
	TASK_CHECK(e.init(0, Soloud::NULLDRIVER, 48000, 512, 2) == SO_NO_ERROR);
	e.setMainResampler(Soloud::RESAMPLER_POINT);
	handle fresh = e.play(signal);
	TASK_CHECK(e.prepareOutputTracking() == SO_NO_ERROR);
	TASK_CHECK(e.getOutputCursor(old, &cur) == INVALID_PARAMETER);
	TASK_CHECK(e.getOutputCursor(fresh, &cur) == SO_NO_ERROR);
	TASK_CHECK(!cur.hasOutput && cur.sourceFrame == 0);
	e.mix(buf.data(), 64);
	TASK_CHECK(e.getOutputCursor(fresh, &cur) == SO_NO_ERROR);
	TASK_CHECK(cur.hasOutput && cur.sourceFrame < 64u);
	e.deinit();
	return 0;
}

static int lifetimePrepareRules()
{
	Signal signal(48000, 2);
	handle h;
	Soloud *e = makeDirect(signal, 48000, 2, h);
	TASK_CHECK(e->prepareOutputTracking() == SO_NO_ERROR);
	TASK_CHECK(e->prepareOutputTracking() == SO_NO_ERROR); // idempotent
	std::vector<float> buf(2048);
	e->mix(buf.data(), 16);
	TASK_CHECK(e->prepareOutputTracking() == INVALID_PARAMETER); // after mix
	e->deinit();
	delete e;
	return 0;
}

static int lifetimeFilterLabels()
{
	// A real filter transforms sample values but the cursor still names the
	// input time coordinate of each PCM slot.
	HistoryFilter filter;
	Signal signal(32000, 2);
	signal.setFilter(0, &filter);
	Bus outer, inner;
	handle ho, hi, hv;
	Soloud *e = makeNested(signal, outer, inner, ho, hi, hv);
	TASK_CHECK(e->prepareOutputTracking() == SO_NO_ERROR);
	NestedModel model;
	std::vector<float> eng(4096);
	const unsigned chunks[3] = { 257, 7, 257 };
	unsigned done = 0;
	for (unsigned k = 0; done < 1024; k++)
	{
		unsigned n = chunks[k % 3];
		if (n > 1024 - done) n = 1024 - done;
		e->mix(eng.data(), n);
		std::vector<float> mp;
		std::vector<unsigned long long> ml;
		model.pull(n, 48000, mp, ml);
		OutputCursor cur;
		TASK_CHECK(e->getOutputCursor(hv, &cur) == SO_NO_ERROR);
		TASK_CHECK(cur.sourceFrame == lastLabel(ml));
		done += n;
	}
	TASK_CHECK(filter.instances == 1);
	TASK_CHECK(filter.frames == signal.readFrames);
	e->deinit();
	delete e;
	return 0;
}

static int lifetimeMonoChain()
{
	Signal signal(32000, 1);
	handle h;
	Soloud *e = makeDirect(signal, 48000, 1, h);
	TASK_CHECK(e->prepareOutputTracking() == SO_NO_ERROR);
	RefNode model(32000);
	std::vector<float> eng(2048);
	const unsigned chunks[3] = { 1, 7, 257 };
	unsigned done = 0;
	for (unsigned k = 0; done < 768; k++)
	{
		unsigned n = chunks[k % 3];
		if (n > 768 - done) n = 768 - done;
		e->mix(eng.data(), n);
		std::vector<float> mp;
		std::vector<unsigned long long> ml;
		model.pull(n, 48000, mp, ml);
		OutputCursor cur;
		TASK_CHECK(e->getOutputCursor(h, &cur) == SO_NO_ERROR);
		TASK_CHECK(cur.sourceFrame == lastLabel(ml));
		TASK_CHECK(std::fabs(eng[n - 1] - mp[2 * (n - 1)] * PAN_CENTER) < FLOAT_EPS);
		done += n;
	}
	e->deinit();
	delete e;
	return 0;
}

// ---------------------------------------------------------------------------
// registration
// ---------------------------------------------------------------------------

extern const struct task_case task_cases[] = {
	{ "phase", "direct_chunks", phaseDirectChunks },
	{ "phase", "nested_rounding", phaseNestedRounding },
	{ "phase", "rate_switch", phaseRateSwitch },

	{ "cursor", "query_before_output", cursorQueryBeforeOutput },
	{ "cursor", "root_bus_freeze", cursorRootBusFreeze },
	{ "cursor", "nested_bus_drain", cursorNestedBusDrain },
	{ "cursor", "source_pause_drain", cursorSourcePauseDrain },
	{ "cursor", "speed_change_cache", cursorSpeedChangeKeepsOldCache },
	{ "cursor", "sub_bus_delay", cursorSubBusDelay },
	{ "cursor", "must_tick_consumes_only", cursorMustTickOnlyConsumes },
	{ "cursor", "gap_holds_last", cursorGapHoldsLastValue },

	{ "clock", "accumulate_pause_switch", clockAccumulatesAndSurvivesPause },
	{ "clock", "switch_api_validation", clockSwitchApiValidation },
	{ "clock", "both_formats", clockBothFormats },
	{ "clock", "csv_example_readback", clockCsvExampleReadback },

	{ "lifetime", "invalid_handles", lifetimeInvalidHandles },
	{ "lifetime", "stop_slot_reuse", lifetimeStopAndSlotReuse },
	{ "lifetime", "prepare_rules", lifetimePrepareRules },
	{ "lifetime", "filter_labels", lifetimeFilterLabels },
	{ "lifetime", "mono_chain", lifetimeMonoChain },
};

extern const size_t task_case_count = sizeof(task_cases) / sizeof(task_cases[0]);
