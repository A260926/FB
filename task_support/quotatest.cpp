// Offline NULLDRIVER checks for optional per-bus voice quotas.
//
// Every source below emits a constant amplitude of 1.0 and is given a
// distinct *voice volume*, because that is what the engine's regular
// selection competes on. The left/right PCM of the interleaved output is
// then the engine's clipping curve applied to the sum of the selected
// voices' volumes, so each scenario checks the real mixed samples rather
// than only the reported plan.

#include "soloud.h"
#include "soloud_bus.h"
#include <cmath>
#include <cstdio>
#include <vector>

namespace
{
	class FlatInstance : public SoLoud::AudioSourceInstance
	{
	public:
		unsigned int getAudio(float *aBuffer, unsigned int aSamplesToRead, unsigned int /*aBufferSize*/) override
		{
			for (unsigned int i = 0; i < aSamplesToRead; i++)
				aBuffer[i] = 1.0f;
			return aSamplesToRead;
		}
		bool hasEnded() override { return false; }
	};

	class FlatSource : public SoLoud::AudioSource
	{
	public:
		SoLoud::AudioSourceInstance *createInstance() override { return new FlatInstance; }
	};

	int gFailures = 0;

	void check(bool aCondition, const char *aWhat)
	{
		if (!aCondition)
		{
			std::printf("FAIL: %s\n", aWhat);
			gFailures++;
		}
	}

	// The engine's default CLIP_ROUNDOFF curve, post clip scaler 0.95.
	double clipped(double aSum)
	{
		double f;
		if (aSum <= -1.65)
			f = -0.9862875;
		else if (aSum >= 1.65)
			f = 0.9862875;
		else
			f = 0.87 * aSum - 0.1 * aSum * aSum * aSum;
		return f * 0.95;
	}

	// Play at unity panning so the sample value equals the source's level
	// multiplied by the voice volume.
	SoLoud::handle playUnity(SoLoud::Soloud &aEngine, SoLoud::AudioSource &aSource,
		float aVolume, unsigned int aBus = 0)
	{
		SoLoud::handle h = aEngine.play(aSource, aVolume, 0.0f, false, aBus);
		aEngine.setPanAbsolute(h, 1.0f, 1.0f);
		return h;
	}

	// Play a source through a Bus object. Using the Bus API also resolves the
	// bus' channel handle, which the nested routing needs.
	SoLoud::handle playUnity(SoLoud::Soloud &aEngine, SoLoud::Bus &aBus,
		SoLoud::AudioSource &aSource, float aVolume)
	{
		SoLoud::handle h = aBus.play(aSource, aVolume, 0.0f, false);
		aEngine.setPanAbsolute(h, 1.0f, 1.0f);
		return h;
	}

	// Mix several blocks and return the steady-state left/right sample from
	// the last block (earlier blocks contain the initial volume ramps).
	void mixSteady(SoLoud::Soloud &aEngine, float &aLeft, float &aRight)
	{
		const unsigned int block = 512;
		std::vector<float> buffer(block * 2);
		float left = 0, right = 0;
		for (int b = 0; b < 6; b++)
		{
			aEngine.mix(buffer.data(), block);
			left = buffer[(block - 1) * 2 + 0];
			right = buffer[(block - 1) * 2 + 1];
		}
		aLeft = left;
		aRight = right;
	}

	struct Rig
	{
		SoLoud::Soloud engine;
		SoLoud::Bus outer, inner, hint;
		SoLoud::handle outerH = 0, innerH = 0, hintH = 0;
		FlatSource loud1, loud2, loud3, hint1, hint2, hint3;
	};

	void buildRig(Rig &r, unsigned int aMaxVoices)
	{
		check(r.engine.init(SoLoud::Soloud::CLIP_ROUNDOFF, SoLoud::Soloud::NULLDRIVER,
			44100, 1024, 2) == 0, "engine init");
		r.engine.setMaxActiveVoiceCount(aMaxVoices);

		r.outerH = playUnity(r.engine, r.outer, 1.0f);
		r.innerH = r.outer.play(r.inner);
		r.engine.setPanAbsolute(r.innerH, 1.0f, 1.0f);
		r.hintH = playUnity(r.engine, r.hint, 1.0f);
		check(r.outerH && r.innerH && r.hintH, "bus handles");

		// Loud group: nested two levels below the root.
		playUnity(r.engine, r.inner, r.loud1, 0.2f);
		playUnity(r.engine, r.inner, r.loud2, 0.2f);
		playUnity(r.engine, r.inner, r.loud3, 0.2f);

		// Hint group: separate bus.
		playUnity(r.engine, r.hint, r.hint1, 0.02f);
		playUnity(r.engine, r.hint, r.hint2, 0.02f);
		playUnity(r.engine, r.hint, r.hint3, 0.02f);
	}

	// 3 bus levels + 3 loud voices = 6 slots.
	void scenarioLegacyBaseline()
	{
		std::printf("scenario: no quotas keeps legacy volume competition\n");
		Rig r;
		buildRig(r, 6);
		float left, right;
		mixSteady(r.engine, left, right);
		// Loud group (3 x 0.2) is selected; the quiet hint group loses.
		check(fabs(left - clipped(0.6)) < 1e-4, "legacy picks loud voices (left)");
		check(fabs(right - clipped(0.6)) < 1e-4, "legacy picks loud voices (right)");
		check(r.engine.getMixedVoiceCount() == 6, "legacy plan fills the budget");
		check(r.engine.getTickOnlyVoiceCount() == 0, "no tick-only voices in legacy plan");
		check(r.engine.getBusVoiceQuotaRenderedCount(r.hintH) == 0, "no quota report without quota");
		std::printf("  left=%.5f right=%.5f\n", left, right);
	}

	void scenarioQuotaPreservesHint()
	{
		std::printf("scenario: quota preserves hint group under loud competition\n");
		Rig r;
		buildRig(r, 6);

		// Reserve two hint voices. 3 bus slots + 2 hints = 5; one slot is left
		// for the loudest remaining voice (the loud group).
		check(r.engine.setBusVoiceQuota(r.hintH, 2, 10) == 0, "set quota");
		float left, right;
		mixSteady(r.engine, left, right);
		double expected = 2 * 0.02 + 0.2;
		check(fabs(left - clipped(expected)) < 1e-4, "quota keeps two hint voices (left)");
		check(fabs(right - clipped(expected)) < 1e-4, "quota keeps two hint voices (right)");
		check(r.engine.getBusVoiceQuotaSatisfied(r.hintH), "quota reported satisfied");
		check(r.engine.getBusVoiceQuotaRenderedCount(r.hintH) == 2, "quota rendered count");
		check(r.engine.getBusRenderedVoiceCount(r.hintH) == 2, "bus rendered count");
		check(r.engine.getBusTickVoiceCount(r.hintH) == 0, "hint bus tick count");
		std::printf("  left=%.5f right=%.5f expected=%.5f\n", left, right, clipped(expected));

		// A full reservation for the hint group: 3 bus slots + 3 hints.
		check(r.engine.setBusVoiceQuota(r.hintH, 3, 10) == 0, "raise quota");
		mixSteady(r.engine, left, right);
		check(fabs(left - clipped(3 * 0.02)) < 1e-4, "full quota leaves no loud slot");
		check(r.engine.getBusVoiceQuotaRenderedCount(r.hintH) == 3, "full quota rendered");
		std::printf("  quota3 left=%.5f expected=%.5f\n", left, clipped(3 * 0.02));
	}

	void scenarioBudgetTooLow()
	{
		std::printf("scenario: budget too low for the reservation\n");
		Rig r;
		buildRig(r, 3); // exactly the three bus levels, no room for a source

		check(r.engine.setBusVoiceQuota(r.hintH, 2, 10) == 0, "set quota");
		float left, right;
		mixSteady(r.engine, left, right);
		check(fabs(left) < 1e-6 && fabs(right) < 1e-6, "no audible output");
		check(!r.engine.getBusVoiceQuotaSatisfied(r.hintH), "quota not satisfied");
		check(r.engine.getBusVoiceQuotaRenderedCount(r.hintH) == 0, "quota rendered zero");
		check(r.engine.getMixedVoiceCount() == 3, "three bus levels mixed");
		check(r.engine.getTickOnlyVoiceCount() == 0, "no tick-only voices");
		std::printf("  mixed=%u tick=%u quotaRendered=%u\n",
			r.engine.getMixedVoiceCount(), r.engine.getTickOnlyVoiceCount(),
			r.engine.getBusVoiceQuotaRenderedCount(r.hintH));

		// With a budget of two, even the bus chain cannot fully fit.
		Rig r2;
		buildRig(r2, 2);
		check(r2.engine.setBusVoiceQuota(r2.hintH, 2, 10) == 0, "set quota, tiny budget");
		mixSteady(r2.engine, left, right);
		check(fabs(left) < 1e-6, "tiny budget yields silence");
		check(!r2.engine.getBusVoiceQuotaSatisfied(r2.hintH), "tiny budget quota unsatisfied");
		check(r2.engine.getBusVoiceQuotaRenderedCount(r2.hintH) == 0, "tiny budget renders none");
		std::printf("  tiny budget mixed=%u\n", r2.engine.getMixedVoiceCount());
	}

	void scenarioPauseResume()
	{
		std::printf("scenario: hint group paused and resumed\n");
		Rig r;
		buildRig(r, 6);
		check(r.engine.setBusVoiceQuota(r.hintH, 2, 10) == 0, "set quota");

		// Paused voices take no slot and the quota cannot reserve any.
		r.engine.setPause(r.hintH, true);
		float left, right;
		mixSteady(r.engine, left, right);
		check(fabs(left - clipped(0.6)) < 1e-4, "paused hint: loud group only");
		check(!r.engine.getBusVoiceQuotaSatisfied(r.hintH), "paused quota not satisfied");
		check(r.engine.getBusVoiceQuotaRenderedCount(r.hintH) == 0, "paused quota renders zero");
		check(r.engine.getMixedVoiceCount() == 5, "paused hint bus frees its slot");
		std::printf("  paused left=%.5f mixed=%u\n", left, r.engine.getMixedVoiceCount());

		// Resuming restores the reservation and the output.
		r.engine.setPause(r.hintH, false);
		mixSteady(r.engine, left, right);
		double expected = 2 * 0.02 + 0.2;
		check(r.engine.getBusVoiceQuotaSatisfied(r.hintH), "resumed quota satisfied");
		check(fabs(left - clipped(expected)) < 1e-4, "resumed output restored");
		check(r.engine.getBusVoiceQuotaRenderedCount(r.hintH) == 2, "resumed rendered count");
		std::printf("  resumed left=%.5f expected=%.5f\n", left, clipped(expected));
	}

	void scenarioHandleReuse()
	{
		std::printf("scenario: stopped bus quota must not stick to a reused slot\n");
		SoLoud::Soloud engine;
		check(engine.init(SoLoud::Soloud::CLIP_ROUNDOFF, SoLoud::Soloud::NULLDRIVER,
			44100, 1024, 2) == 0, "engine init");
		engine.setMaxActiveVoiceCount(4);

		SoLoud::Bus bus;
		SoLoud::handle h = playUnity(engine, bus, 1.0f);
		check(h != 0, "bus played");
		check(engine.setBusVoiceQuota(h, 2, 10) == 0, "quota set on first instance");

		engine.stop(h);
		SoLoud::handle h2 = playUnity(engine, bus, 1.0f);
		check(h2 != 0 && h2 != h, "bus replayed with a new play index");
		check(!engine.isValidVoiceHandle(h), "old handle invalid");
		// Configuring a quota on a stale handle must be rejected, not
		// silently attached to whatever now lives in the slot.
		check(engine.setBusVoiceQuota(h, 2, 10) == SoLoud::INVALID_PARAMETER, "stale handle rejected");

		FlatSource loud1, loud2, loud3, quiet1, quiet2;
		playUnity(engine, loud1, 0.2f);
		playUnity(engine, loud2, 0.2f);
		playUnity(engine, loud3, 0.2f);
		playUnity(engine, quiet1, 0.02f, h2);
		playUnity(engine, quiet2, 0.02f, h2);

		float left, right;
		mixSteady(engine, left, right);
		// Bus level + three loud sources fill the four slots. The quiet sources
		// behind the reused bus must not have inherited the old reservation.
		check(fabs(left - clipped(0.6)) < 1e-4, "no leaked reservation on reused slot");
		check(!engine.getBusVoiceQuotaSatisfied(h), "stale handle quota unsatisfied");
		check(engine.getBusVoiceQuotaRenderedCount(h) == 0, "stale handle quota count zero");
		check(engine.getBusVoiceQuotaRenderedCount(h2) == 0, "new handle has no quota");
		std::printf("  reused left=%.5f expected=%.5f\n", left, clipped(0.6));
	}

	void scenarioMustTickCounts()
	{
		std::printf("scenario: must-tick inaudible source advances but is not mixed\n");
		SoLoud::Soloud engine;
		check(engine.init(SoLoud::Soloud::CLIP_ROUNDOFF, SoLoud::Soloud::NULLDRIVER,
			44100, 1024, 2) == 0, "engine init");
		engine.setMaxActiveVoiceCount(4);

		SoLoud::Bus bus;
		SoLoud::handle busH = playUnity(engine, bus, 1.0f);

		FlatSource loud, distant;
		SoLoud::handle loudH = playUnity(engine, bus, loud, 0.2f);

		distant.setInaudibleBehavior(true, false);
		distant.set3dMinMaxDistance(0.0f, 1.0f);
		distant.set3dAttenuation(SoLoud::AudioSource::INVERSE_DISTANCE, 100.0f);
		SoLoud::handle distantH = engine.play3d(distant, 1000.0f, 0.0f, 0.0f,
			0, 0, 0, 0.2f, false, bus.mChannelHandle);
		engine.setPanAbsolute(distantH, 1.0f, 1.0f);
		engine.update3dAudio();
		check(engine.getOverallVolume(distantH) < 0.001f, "distant source inaudible");
		SoLoud::time posBefore = engine.getStreamPosition(distantH);

		float left, right;
		std::vector<float> buffer(512 * 2);
		for (int b = 0; b < 6; b++)
		{
			engine.mix(buffer.data(), 512);
			left = buffer[(512 - 1) * 2 + 0];
			right = buffer[(512 - 1) * 2 + 1];
		}

		// The bus level and the loud source are mixed; the distant must-tick
		// source only advances its counters and produces no PCM.
		check(fabs(left - clipped(0.2)) < 1e-4, "must-tick source contributes no PCM");
		check(engine.getMixedVoiceCount() == 2, "bus + loud are the mixed voices");
		check(engine.getTickOnlyVoiceCount() == 1, "distant source is tick-only");
		check(engine.getStreamPosition(distantH) > posBefore, "must-tick source still advances");
		check(engine.getBusRenderedVoiceCount(busH) == 1, "bus renders only the loud source");
		check(engine.getBusTickVoiceCount(busH) == 1, "bus reports the ticked source separately");
		std::printf("  mixed=%u tick=%u left=%.5f pos %.5f->%.5f\n",
			engine.getMixedVoiceCount(), engine.getTickOnlyVoiceCount(), left,
			posBefore, engine.getStreamPosition(distantH));
	}


	void scenarioNestedQuotaSharesLevels()
	{
		std::printf("scenario: quota on an inner bus shares each bus level once\n");
		SoLoud::Soloud engine;
		check(engine.init(SoLoud::Soloud::CLIP_ROUNDOFF, SoLoud::Soloud::NULLDRIVER,
			44100, 1024, 2) == 0, "engine init");
		engine.setMaxActiveVoiceCount(6);

		SoLoud::Bus outer, inner;
		SoLoud::handle outerH = playUnity(engine, outer, 1.0f);
		SoLoud::handle innerH = outer.play(inner);
		engine.setPanAbsolute(innerH, 1.0f, 1.0f);

		FlatSource loud1, loud2, loud3, quiet1, quiet2;
		// Loud group at the root; quiet group inside the nested bus.
		playUnity(engine, loud1, 0.2f);
		playUnity(engine, loud2, 0.2f);
		playUnity(engine, loud3, 0.2f);
		playUnity(engine, inner, quiet1, 0.02f);
		playUnity(engine, inner, quiet2, 0.02f);

		// 2 bus levels + volume fill would take the three loud sources. The
		// inner reservation keeps its two children; the outer+inner levels
		// are shared, so both levels cost exactly one slot each.
		check(engine.setBusVoiceQuota(innerH, 2, 0) == 0, "nested quota");
		float left, right;
		mixSteady(engine, left, right);
		double expected = 0.02 + 0.02 + 0.2 + 0.2;
		check(fabs(left - clipped(expected)) < 1e-4, "nested quota keeps inner voices");
		check(engine.getBusVoiceQuotaSatisfied(innerH), "nested quota satisfied");
		check(engine.getBusVoiceQuotaRenderedCount(innerH) == 2, "nested quota rendered two");
		check(engine.getMixedVoiceCount() == 6, "outer and inner levels counted once each");
		check(engine.getBusRenderedVoiceCount(innerH) == 2, "inner bus renders its planned children");
		std::printf("  nested left=%.5f expected=%.5f mixed=%u innerRendered=%u\n",
			left, clipped(expected), engine.getMixedVoiceCount(),
			engine.getBusRenderedVoiceCount(innerH));
	}


	void scenarioPausedChildAndStaleFallback()
	{
		std::printf("scenario: paused child frees its reserved slot; stale quota falls back\n");
		SoLoud::Soloud engine;
		check(engine.init(SoLoud::Soloud::CLIP_ROUNDOFF, SoLoud::Soloud::NULLDRIVER,
			44100, 1024, 2) == 0, "engine init");
		engine.setMaxActiveVoiceCount(4);

		SoLoud::Bus hint;
		SoLoud::handle hintH = playUnity(engine, hint, 1.0f);
		FlatSource hon, hoff, loud1, loud2, loud3;
		SoLoud::handle hOn = playUnity(engine, hint, hon, 0.02f);
		SoLoud::handle hOff = playUnity(engine, hint, hoff, 0.02f);
		playUnity(engine, loud1, 0.2f);
		playUnity(engine, loud2, 0.2f);
		playUnity(engine, loud3, 0.2f);

		check(engine.setBusVoiceQuota(hintH, 2, 0) == 0, "quota set");
		float left, right;
		mixSteady(engine, left, right);

		// The bus level + two hints + one loud = 4 slots.
		double expected = 0.02 + 0.02 + 0.2;
		check(fabs(left - clipped(expected)) < 1e-4, "both hints reserved");
		check(engine.getBusVoiceQuotaRenderedCount(hintH) == 2, "two hints rendered");

		// A paused hint child must not occupy a reserved slot; the freed
		// slot goes back to the volume competition.
		engine.setPause(hOff, true);
		mixSteady(engine, left, right);
		expected = 0.02 + 0.2 + 0.2;
		check(fabs(left - clipped(expected)) < 1e-4, "paused hint child frees a slot");
		check(engine.getBusTickVoiceCount(hintH) == 0, "paused child not ticked");
		std::printf("  pausedChild left=%.5f expected=%.5f\n", left, clipped(expected));
		engine.setPause(hOff, false);

		// Once the bus is stopped, its quota is stale. Planning must fall back
		// cleanly to the legacy path and produce the all-loud mix.
		engine.stop(hintH);
		mixSteady(engine, left, right);
		expected = 0.2 + 0.2 + 0.2;
		check(fabs(left - clipped(expected)) < 1e-4, "stale quota falls back to legacy");
		check(!engine.getBusVoiceQuotaSatisfied(hintH), "stale quota unsatisfied");
		check(engine.getBusVoiceQuotaRenderedCount(hintH) == 0, "stale quota renders zero");
		std::printf("  staleFallback left=%.5f expected=%.5f\n", left, clipped(expected));
	}

	void scenarioQuotaPriority()
	{
		std::printf("scenario: competing quotas use explicit, stable priority\n");
		SoLoud::Soloud engine;
		check(engine.init(SoLoud::Soloud::CLIP_ROUNDOFF, SoLoud::Soloud::NULLDRIVER,
			44100, 1024, 2) == 0, "engine init");
		engine.setMaxActiveVoiceCount(4);

		SoLoud::Bus a, b;
		SoLoud::handle aH = playUnity(engine, a, 1.0f);
		SoLoud::handle bH = playUnity(engine, b, 1.0f);
		FlatSource a1, a2, b1, b2, a3, b3;
		// Same volume for every source: tie-breaks must be stable.
		playUnity(engine, a, a1, 0.1f);
		playUnity(engine, a, a2, 0.1f);
		playUnity(engine, b, b1, 0.1f);
		playUnity(engine, b, b2, 0.1f);
		playUnity(engine, a, a3, 0.1f);
		playUnity(engine, b, b3, 0.1f);

		// Two bus slots + two quotas of two each = 6 > budget 4. The
		// higher-priority quota must claim its two voices.
		check(engine.setBusVoiceQuota(aH, 2, 1) == 0, "low priority quota");
		check(engine.setBusVoiceQuota(bH, 2, 5) == 0, "high priority quota");
		float left, right;
		mixSteady(engine, left, right);
		check(engine.getBusVoiceQuotaSatisfied(bH), "high priority quota satisfied");
		check(!engine.getBusVoiceQuotaSatisfied(aH), "low priority quota starved");
		check(engine.getBusVoiceQuotaRenderedCount(bH) == 2, "high priority rendered two");
		check(engine.getBusVoiceQuotaRenderedCount(aH) == 0, "low priority rendered zero");
		check(fabs(left - clipped(0.2)) < 1e-4, "only the high priority group is audible");
		std::printf("  priority left=%.5f high=%u low=%u\n", left,
			engine.getBusVoiceQuotaRenderedCount(bH),
			engine.getBusVoiceQuotaRenderedCount(aH));

		// Equal priorities: the quota configured first wins.
		engine.clearBusVoiceQuota(bH);
		engine.clearBusVoiceQuota(aH);
		check(engine.setBusVoiceQuota(aH, 2, 7) == 0, "first equal-priority quota");
		check(engine.setBusVoiceQuota(bH, 2, 7) == 0, "second equal-priority quota");
		mixSteady(engine, left, right);
		check(engine.getBusVoiceQuotaSatisfied(aH), "first configured quota wins tie");
		check(!engine.getBusVoiceQuotaSatisfied(bH), "second configured quota loses tie");
		check(fabs(left - clipped(0.2)) < 1e-4, "first group audible");
		std::printf("  tie left=%.5f first=%u second=%u\n", left,
			engine.getBusVoiceQuotaRenderedCount(aH),
			engine.getBusVoiceQuotaRenderedCount(bH));
	}
}

int main()
{
	scenarioLegacyBaseline();
	scenarioQuotaPreservesHint();
	scenarioBudgetTooLow();
	scenarioPauseResume();
	scenarioHandleReuse();
	scenarioMustTickCounts();
	scenarioNestedQuotaSharesLevels();
	scenarioPausedChildAndStaleFallback();
	scenarioQuotaPriority();

	if (gFailures)
	{
		std::printf("%d check(s) failed\n", gFailures);
		return 1;
	}
	std::printf("all quota scenarios passed\n");
	return 0;
}
