// Quota acceptance test for the SoLoud per-bus voice quota feature.
//
// Build (same flags as task_support/run.sh):
//   c++ -std=c++17 -O2 -pthread -DWITH_NULL -Iinclude \
//       task_support/quota_test.cpp src/core/*.cpp \
//       src/backend/null/soloud_null.cpp -o quota_test
//
// The test builds two nested Bus levels (an outer effect bus containing a cue
// bus and a loud crowd/applause bus), several individually frequency-tagged
// pulse sources, and a must-tick inaudible source. Every assertion is checked
// against the actual interleaved left/right PCM produced through the NULL
// driver, and cross-checked against the engine's selection report / active
// handle list ("output and report must agree").

#include "soloud.h"
#include "soloud_bus.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

using namespace SoLoud;

static const int SR = 44100;
static const int PHASE_N = 8192; // samples analyzed per phase (4 x 2048 blocks)
static const int BLOCK_N = 2048;
static const int BLOCKS = PHASE_N / BLOCK_N;

// Detection thresholds (calibrated against the measured PCM margins).
static const float HEAR_MAG = 0.020f; // DFT magnitude at a tag bin => audible
static const float LR_TOL = 1e-4f;     // center-panned mono chain => L == R

static int gFailures = 0;
static int gChecks = 0;

static void check(bool cond, const char *what)
{
    gChecks++;
    if (!cond)
    {
        gFailures++;
        std::printf("  ASSERT FAIL: %s\n", what);
    }
}

// ---------------------------------------------------------------------------
// Individually identifiable pulse source: a sine tag whose frequency is an
// exact DFT bin of the PHASE_N analysis window. The instance keeps a sample
// counter so the generator position stays continuous across mix() calls.
// ---------------------------------------------------------------------------
class TagPlayer : public AudioSourceInstance
{
public:
    double mFreq;
    float mAmp;
    unsigned long long mPos = 0;
    unsigned long long mCalls = 0;
    TagPlayer(int aBin, float aAmp, bool aTickOnly)
        : mFreq((double)aBin * SR / PHASE_N), mAmp(aAmp)
    {
        if (aTickOnly)
            mFlags |= INAUDIBLE | INAUDIBLE_TICK;
    }
    unsigned getAudio(float *aOut, unsigned aN, unsigned) override
    {
        mCalls++;
        for (unsigned k = 0; k < aN; ++k)
        {
            aOut[k] = (float)(std::sin(2.0 * M_PI * mFreq * (double)mPos / SR) * mAmp);
            mPos++;
        }
        return aN;
    }
    bool hasEnded() override { return false; }
};

class TagSource : public AudioSource
{
public:
    int mBin;
    float mAmp;
    bool mTickOnly;
    TagPlayer *mLast = nullptr;
    TagSource(int aBin, float aAmp = 0.8f, bool aTickOnly = false)
        : mBin(aBin), mAmp(aAmp), mTickOnly(aTickOnly) {}
    AudioSourceInstance *createInstance() override
    {
        mLast = new TagPlayer(mBin, mAmp, mTickOnly);
        return mLast;
    }
};

// A tiny real effect (gain) hosted on the outer nested bus, with a call
// counter so the test can prove the effect bus was actually traversed.
class CountingFilterInstance : public FilterInstance
{
public:
    float mGain;
    unsigned long long mCalls = 0;
    unsigned long long mSamples = 0;
    explicit CountingFilterInstance(float aGain) : mGain(aGain) {}
    void filterChannel(float *aBuffer, unsigned int aSamples, float, SoLoud::time,
                       unsigned int, unsigned int) override
    {
        mCalls++;
        mSamples += aSamples;
        for (unsigned i = 0; i < aSamples; ++i)
            aBuffer[i] *= mGain;
    }
};

class CountingFilter : public Filter
{
public:
    float mGain;
    CountingFilterInstance *mLast = nullptr;
    explicit CountingFilter(float aGain = 0.9f) : mGain(aGain) {}
    FilterInstance *createInstance() override
    {
        mLast = new CountingFilterInstance(mGain);
        return mLast;
    }
};

struct Tag
{
    const char *mName;
    int mBin;
    float mVolume;
    TagSource *mSource;
    handle mVoice = 0;
    bool mTickOnly = false;
};

struct Phase
{
    std::vector<float> mL;
    std::vector<float> mR;
    std::vector<handle> mActive;
    VoiceSelectionReport mReport;
    unsigned long long mTickCalls = 0;
    unsigned long long mFilterCalls = 0;
};

struct Rig
{
    Soloud mEng;
    Bus mOuter;
    Bus mCue;
    Bus mCrowd;
    CountingFilter mEffect;
    handle mOuterH = 0;
    handle mCueH = 0;
    handle mCrowdH = 0;
    std::vector<std::unique_ptr<TagSource>> mSources;
    std::vector<Tag> mTags;
    TagSource *mTickSource = nullptr;
    handle mTickH = 0;
    bool mEffectAttached = false;

    Rig() : mEffect(0.9f) {}

    void init(unsigned aBudget, bool aWithEffect = true, bool aWithTick = true)
    {
        result r = mEng.init(0, Soloud::NULLDRIVER, SR, 1024, 2);
        check(r == SO_NO_ERROR, "engine init with NULLDRIVER");
        r = mEng.setMaxActiveVoiceCount(aBudget);
        check(r == SO_NO_ERROR, "setMaxActiveVoiceCount");

        mOuterH = mEng.play(mOuter);
        check(mOuterH != 0, "play outer bus");
        if (aWithEffect)
        {
            mOuter.setFilter(0, &mEffect);
            mEffectAttached = true;
        }
        mCueH = mOuter.play(mCue);
        mCrowdH = mOuter.play(mCrowd);
        check(mCueH != 0 && mCrowdH != 0, "play nested cue/crowd buses");
        mEng.setPanAbsolute(mOuterH, 1.0f, 1.0f);
        mEng.setPanAbsolute(mCueH, 1.0f, 1.0f);
        mEng.setPanAbsolute(mCrowdH, 1.0f, 1.0f);

        if (aWithTick)
        {
            // Must-tick inaudible tracker attached to the cue group itself.
            mTickSource = addSource(431, 1.0f, true);
            mTickH = mCue.play(*mTickSource, 0.5f);
            mEng.setInaudibleBehavior(mTickH, true, false);
            mEng.setPanAbsolute(mTickH, 1.0f, 1.0f);
        }
    }

    TagSource *addSource(int aBin, float aAmp = 0.8f, bool aTickOnly = false)
    {
        std::unique_ptr<TagSource> src(new TagSource(aBin, aAmp, aTickOnly));
        TagSource *raw = src.get();
        mSources.push_back(std::move(src));
        return raw;
    }

    Tag &addTag(const char *aName, int aBin, Bus &aBus, float aVolume,
                float aAmp = 0.8f)
    {
        TagSource *src = addSource(aBin, aAmp, false);
        Tag t;
        t.mName = aName;
        t.mBin = aBin;
        t.mVolume = aVolume;
        t.mSource = src;
        t.mTickOnly = false;
        t.mVoice = aBus.play(*src, aVolume);
        mEng.setPanAbsolute(t.mVoice, 1.0f, 1.0f);
        mTags.push_back(t);
        return mTags.back();
    }

    // Render one analysis phase (PHASE_N samples) and collect report/handles.
    Phase renderPhase()
    {
        Phase ph;
        std::vector<float> pcm((size_t)BLOCK_N * 2);
        unsigned long long tickBefore = mTickSource ? mTickSource->mLast->mCalls : 0;
        unsigned long long filterBefore = mEffect.mLast ? mEffect.mLast->mCalls : 0;
        for (int b = 0; b < BLOCKS; ++b)
        {
            mEng.mix(pcm.data(), BLOCK_N);
            for (int i = 0; i < BLOCK_N; ++i)
            {
                ph.mL.push_back(pcm[i * 2]);
                ph.mR.push_back(pcm[i * 2 + 1]);
            }
        }
        ph.mTickCalls = (mTickSource && mTickSource->mLast)
                            ? mTickSource->mLast->mCalls - tickBefore
                            : 0;
        ph.mFilterCalls = (mEffect.mLast) ? mEffect.mLast->mCalls - filterBefore : 0;

        mEng.getVoiceSelectionReport(ph.mReport);
        ph.mActive.resize(mEng.getActiveVoiceHandles(NULL, 0));
        if (!ph.mActive.empty())
            mEng.getActiveVoiceHandles(ph.mActive.data(), (unsigned)ph.mActive.size());
        return ph;
    }

    bool planContains(handle h, const Phase &ph) const
    {
        return std::find(ph.mActive.begin(), ph.mActive.end(), h) != ph.mActive.end();
    }

    bool quotaInfoFor(handle h, BusVoiceQuotaInfo &out)
    {
        unsigned n = mEng.getBusVoiceQuotaCount();
        for (unsigned i = 0; i < n; ++i)
        {
            if (mEng.getBusVoiceQuotaInfo(i, out) == SO_NO_ERROR &&
                out.mBusHandle == h)
                return true;
        }
        return false;
    }
};

// DFT magnitude at an exact bin (normalized to roughly the sine amplitude).
static float binMag(const std::vector<float> &x, int k)
{
    int n = (int)x.size();
    double re = 0.0, im = 0.0;
    for (int i = 0; i < n; ++i)
    {
        double ang = 2.0 * M_PI * k * i / n;
        re += x[i] * std::cos(ang);
        im -= x[i] * std::sin(ang);
    }
    return (float)(2.0 * std::sqrt(re * re + im * im) / n);
}

struct TagReadout
{
    float mL;
    float mR;
    float mFloor;
    bool mHeard;
};

static TagReadout readTag(const Phase &ph, int bin)
{
    TagReadout r;
    r.mL = binMag(ph.mL, bin);
    r.mR = binMag(ph.mR, bin);
    float f1 = binMag(ph.mL, bin - 5);
    float f2 = binMag(ph.mL, bin + 5);
    r.mFloor = 0.5f * (f1 + f2);
    r.mHeard = r.mL >= HEAR_MAG && r.mR >= HEAR_MAG;
    return r;
}

static float lrMeanDiff(const Phase &ph)
{
    double d = 0.0;
    for (size_t i = 0; i < ph.mL.size(); ++i)
        d += std::fabs((double)ph.mL[i] - (double)ph.mR[i]);
    return (float)(d / ph.mL.size());
}

// Print the per-tag PCM/report table and enforce report<->PCM consistency for
// every tagged renderable source. Returns the number of mismatches.
static int checkConsistency(const char *phaseName, Rig &rig, const Phase &ph,
                            bool expectTickTicking)
{
    std::printf("  -- phase %s: planCount=%u render=%u tickOnly=%u "
                "quotaActive=%d reserved=%u (L/R mean diff=%.2e, filterCalls=%llu)\n",
                phaseName, ph.mReport.mPlanCount, ph.mReport.mPlanRenderable,
                ph.mReport.mPlanTickOnly, (int)ph.mReport.mQuotaPlannerActive,
                ph.mReport.mQuotaReservedTotal, lrMeanDiff(ph),
                (unsigned long long)ph.mFilterCalls);

    int mismatches = 0;
    for (const Tag &t : rig.mTags)
    {
        TagReadout rd = readTag(ph, t.mBin);
        bool selected = rig.planContains(t.mVoice, ph);
        std::printf("     %-6s bin=%3d vol=%.2f magL=%.4f magR=%.4f floor=%.4f "
                    "heard=%d plan=%d h=%u\n",
                    t.mName, t.mBin, t.mVolume, rd.mL, rd.mR, rd.mFloor,
                    (int)rd.mHeard, (int)selected, t.mVoice);
        if (rd.mHeard != selected)
        {
            mismatches++;
            std::printf("       MISMATCH: PCM heard=%d but report plan=%d\n",
                        (int)rd.mHeard, (int)selected);
            check(false, "PCM detection agrees with active plan for tag");
        }
        check(rd.mL > 0.0f && rd.mR > 0.0f, "tag DFT finite");
    }

    if (rig.mTickSource)
    {
        TagReadout td = readTag(ph, 431);
        bool tickSelected = rig.planContains(rig.mTickH, ph);
        std::printf("     tick  bin=431 magL=%.4f tickCalls=%llu plan=%d\n",
                    td.mL, (unsigned long long)ph.mTickCalls, (int)tickSelected);
        if (expectTickTicking)
            check(ph.mTickCalls > 0, "must-tick inaudible source keeps advancing");
        check(td.mL < HEAR_MAG, "must-tick inaudible source is not mixed into PCM");
    }

    check(lrMeanDiff(ph) < LR_TOL, "left and right PCM match (center panned chain)");
    if (rig.mEffectAttached)
        check(ph.mFilterCalls > 0, "nested effect bus filter was traversed");
    return mismatches;
}

// Standard tag layout used by the main scenarios.
static void buildStandardTags(Rig &rig)
{
    rig.addTag("Q1", 131, rig.mCue, 0.12f);  // cue group, quiet
    rig.addTag("Q2", 173, rig.mCue, 0.12f);
    rig.addTag("S1", 251, rig.mCrowd, 0.55f); // loud crowd/applause group
    rig.addTag("S2", 283, rig.mCrowd, 0.55f);
    rig.addTag("S3", 337, rig.mCrowd, 0.55f);
    rig.addTag("S4", 389, rig.mCrowd, 0.55f);
}

static Tag *findTag(Rig &rig, const char *name)
{
    for (Tag &t : rig.mTags)
        if (std::strcmp(t.mName, name) == 0)
            return &t;
    return nullptr;
}

// ---------------------------------------------------------------------------
// Scenario 1: quota protects the quiet cue group against loud competition;
// and the identical setup without quota reproduces the legacy culling.
// ---------------------------------------------------------------------------
static void scenarioMainProtection()
{
    std::printf("\n[ S1 ] quota reserves cue slots while loud group competes\n");
    {
        Rig rig;
        rig.init(8, true, true);
        buildStandardTags(rig);
        result r = rig.mEng.setBusVoiceQuota(rig.mCueH, 2, 10);
        check(r == SO_NO_ERROR, "setBusVoiceQuota(cue,2,prio=10)");

        Phase ph = rig.renderPhase();
        checkConsistency("S1 quota", rig, ph, true);

        VoiceSelectionReport rep = ph.mReport;
        check(rep.mQuotaPlannerActive, "quota planner active");
        check(rep.mBudget == 8, "budget is mMaxActiveVoices");
        check(rep.mLiveVoiceCount == 10, "10 live voices (3 buses + 6 tags + tick)");
        check(rep.mPlanCount == 8, "plan fills exactly the budget");
        check(rep.mPlanRenderable == 7, "7 renderable plan entries");
        check(rep.mPlanTickOnly == 1, "1 tick-only entry counted separately");
        check(rep.mQuotaRecordCount == 1 && rep.mQuotaValidCount == 1, "one valid quota");
        check(rep.mQuotaReservedTotal == 2, "two cue reservations granted");

        BusVoiceQuotaInfo qi;
        check(rig.quotaInfoFor(rig.mCueH, qi), "cue quota info available");
        check(qi.mBusValid && !qi.mBusPaused, "cue bus valid and running");
        check(qi.mEligibleChildren == 2, "cue has 2 eligible direct children");
        check(qi.mReservedChildren == 2, "cue reservation minimum met");
        check(qi.mSelectedChildren == 2, "both cue children selected");
        check(qi.mTickOnlyChildren == 1, "cue tick child counted separately");

        // PCM-level guarantees (not just handle printing).
        TagReadout q1 = readTag(ph, findTag(rig, "Q1")->mBin);
        TagReadout q2 = readTag(ph, findTag(rig, "Q2")->mBin);
        TagReadout s1 = readTag(ph, findTag(rig, "S1")->mBin);
        TagReadout s2 = readTag(ph, findTag(rig, "S2")->mBin);
        TagReadout s3 = readTag(ph, findTag(rig, "S3")->mBin);
        TagReadout s4 = readTag(ph, findTag(rig, "S4")->mBin);
        check(q1.mHeard && q2.mHeard, "cue pulses Q1/Q2 audible in real PCM");
        check(s1.mHeard && s2.mHeard, "top-volume strong pulses S1/S2 audible");
        check(!s3.mHeard && !s4.mHeard, "lower-ranked strong pulses S3/S4 culled");
        check(q1.mL > 0.04f, "cue Q1 level well above culling floor");
    }

    // Legacy twin: same voices/budget, no quota -> quiet cues are culled.
    {
        Rig rig;
        rig.init(8, true, true);
        buildStandardTags(rig);
        Phase ph = rig.renderPhase();
        checkConsistency("S1 legacy twin", rig, ph, true);
        check(!ph.mReport.mQuotaPlannerActive, "no quota => legacy planner");
        check(ph.mReport.mPlanCount == 8, "legacy plan size 8");
        TagReadout q1 = readTag(ph, findTag(rig, "Q1")->mBin);
        TagReadout q2 = readTag(ph, findTag(rig, "Q2")->mBin);
        TagReadout s1 = readTag(ph, findTag(rig, "S1")->mBin);
        TagReadout s4 = readTag(ph, findTag(rig, "S4")->mBin);
        check(!q1.mHeard && !q2.mHeard, "LEGACY: cue pulses culled by volume competition");
        check(s1.mHeard && s4.mHeard, "LEGACY: loud strong pulses all win slots");
    }
}

// ---------------------------------------------------------------------------
// Scenario 2: budget too small for both quotas; explicit stable priority
// decides who gets reservations; equal volumes break by stable slot order.
// ---------------------------------------------------------------------------
static void scenarioContention(bool cueHighPriority)
{
    std::printf("\n[ S2%s ] two quotas, budget 6, cue priority=%d\n",
                cueHighPriority ? "a" : "b", cueHighPriority ? 10 : 1);
    Rig rig;
    rig.init(6, false, false);
    buildStandardTags(rig);

    int cuePrio = cueHighPriority ? 10 : 1;
    int crowdPrio = cueHighPriority ? 1 : 10;
    check(rig.mEng.setBusVoiceQuota(rig.mCueH, 2, cuePrio) == SO_NO_ERROR,
          "configure cue quota");
    check(rig.mEng.setBusVoiceQuota(rig.mCrowdH, 2, crowdPrio) == SO_NO_ERROR,
          "configure crowd quota");

    Phase ph = rig.renderPhase();
    checkConsistency(cueHighPriority ? "S2a cue priority high" : "S2b crowd priority high",
                     rig, ph, false);

    BusVoiceQuotaInfo qc, qg;
    check(rig.quotaInfoFor(rig.mCueH, qc) && rig.quotaInfoFor(rig.mCrowdH, qg),
          "both quota reports present");

    TagReadout q1 = readTag(ph, findTag(rig, "Q1")->mBin);
    TagReadout q2 = readTag(ph, findTag(rig, "Q2")->mBin);
    TagReadout s1 = readTag(ph, findTag(rig, "S1")->mBin);
    TagReadout s2 = readTag(ph, findTag(rig, "S2")->mBin);

    if (cueHighPriority)
    {
        // Cue gets both reservations (chain shares outer); crowd gets one,
        // granted to its stable loudest-first child S1.
        check(qc.mReservedChildren == 2 && qc.mSelectedChildren == 2,
              "high-priority cue quota fully granted");
        check(qg.mReservedChildren == 1 && qg.mSelectedChildren == 1,
              "low-priority crowd quota partially granted (1)");
        check(q1.mHeard && q2.mHeard, "both cue tags in PCM");
        check(s1.mHeard && !s2.mHeard, "only stable-first crowd tag S1 in PCM");
        check(rig.planContains(findTag(rig, "S1")->mVoice, ph) &&
              !rig.planContains(findTag(rig, "S2")->mVoice, ph),
              "report selects S1 but not S2 (stable tie-break)");
    }
    else
    {
        // Crowd (high priority) claims S1+S2 and their shared chain first;
        // cue then fits one reservation (Q1, stable first) before the budget.
        check(qg.mReservedChildren == 2 && qg.mSelectedChildren == 2,
              "high-priority crowd quota fully granted");
        check(qc.mReservedChildren == 1 && qc.mSelectedChildren == 1,
              "low-priority cue quota partially granted (1)");
        check(s1.mHeard && s2.mHeard, "both crowd tags in PCM");
        check(q1.mHeard && !q2.mHeard, "only stable-first cue tag Q1 in PCM");
        check(rig.planContains(findTag(rig, "Q1")->mVoice, ph) &&
              !rig.planContains(findTag(rig, "Q2")->mVoice, ph),
              "report selects Q1 but not Q2 (stable tie-break)");
    }
}

// ---------------------------------------------------------------------------
// Scenario 3: a quota bound to a stopped Bus handle must not attach to a new
// Bus playback instance that reuses the voice slot; reconfiguring the new
// handle restores protection and report/PCM agree.
// ---------------------------------------------------------------------------
static void scenarioHandleReuse()
{
    std::printf("\n[ S3 ] stale quota handle must not stick to reused slot\n");
    Rig rig;
    rig.init(7, true, false);
    buildStandardTags(rig); // Q1/Q2 on rig.mCue (hCue), S1..S4 on crowd
    check(rig.mEng.setBusVoiceQuota(rig.mCueH, 2, 10) == SO_NO_ERROR,
          "quota on first cue bus handle");

    Phase p1 = rig.renderPhase();
    checkConsistency("S3 phase1 first cue", rig, p1, false);
    TagReadout q1a = readTag(p1, findTag(rig, "Q1")->mBin);
    check(q1a.mHeard, "phase1 first-cue Q1 audible under quota");
    BusVoiceQuotaInfo qOld;
    check(rig.quotaInfoFor(rig.mCueH, qOld) && qOld.mReservedChildren == 2,
          "old quota granted 2");

    // Stop the cue Bus (and its children via BusInstance destruction).
    rig.mEng.stop(rig.mCueH);
    check(!rig.mEng.isValidVoiceHandle(rig.mCueH), "old cue handle invalid after stop");
    check(!rig.mEng.isValidVoiceHandle(findTag(rig, "Q1")->mVoice),
          "old cue child handle stopped with bus");

    // A brand-new cue Bus played through the same outer bus; the engine may
    // reuse the freed voice slot, but the handle generation differs.
    Bus cue2;
    handle hCue2 = rig.mOuter.play(cue2);
    check(hCue2 != 0 && hCue2 != rig.mCueH, "new cue bus gets a distinct handle");
    rig.mEng.setPanAbsolute(hCue2, 1.0f, 1.0f);
    rig.addTag("D1", 149, cue2, 0.12f);
    rig.addTag("D2", 191, cue2, 0.12f);
    Tag *d1 = findTag(rig, "D1");
    Tag *d2 = findTag(rig, "D2");
    check(d1 != nullptr && d2 != nullptr, "replacement tags registered");

    // Phase 2: stale quota only -> legacy planner must cull the quiet new cue.
    Phase p2 = rig.renderPhase();
    checkConsistency("S3 phase2 reused slot, stale quota", rig, p2, false);
    check(!p2.mReport.mQuotaPlannerActive, "no valid quota -> legacy planner");
    BusVoiceQuotaInfo qStale;
    check(rig.quotaInfoFor(rig.mCueH, qStale) && !qStale.mBusValid,
          "stale quota record reported invalid");
    TagReadout d1b = readTag(p2, d1->mBin);
    TagReadout d2b = readTag(p2, d2->mBin);
    check(!d1b.mHeard && !d2b.mHeard,
          "stale quota did NOT protect the replacement cue (PCM silent)");
    check(!rig.planContains(d1->mVoice, p2) && !rig.planContains(d2->mVoice, p2),
          "replacement cue handles absent from plan");
    TagReadout b1 = readTag(p2, findTag(rig, "S1")->mBin);
    TagReadout b4 = readTag(p2, findTag(rig, "S4")->mBin);
    check(b1.mHeard && b4.mHeard, "loud group still occupies slots in legacy plan");

    // Phase 3: configure a fresh quota on the new handle.
    check(rig.mEng.setBusVoiceQuota(hCue2, 2, 10) == SO_NO_ERROR,
          "quota on replacement cue handle");
    check(rig.mEng.getBusVoiceQuotaCount() == 2, "two quota records kept");
    Phase p3 = rig.renderPhase();
    checkConsistency("S3 phase3 new quota", rig, p3, false);
    check(p3.mReport.mQuotaPlannerActive, "quota planner active again");
    BusVoiceQuotaInfo qNew;
    check(rig.quotaInfoFor(hCue2, qNew) && qNew.mBusValid &&
              qNew.mReservedChildren == 2,
          "new handle quota grants 2");
    BusVoiceQuotaInfo qOld2;
    check(rig.quotaInfoFor(rig.mCueH, qOld2) && !qOld2.mBusValid,
          "old record still stale and inert");
    TagReadout d1c = readTag(p3, d1->mBin);
    TagReadout d2c = readTag(p3, d2->mBin);
    check(d1c.mHeard && d2c.mHeard,
          "replacement cue audible in PCM after re-quota");
    check(rig.planContains(d1->mVoice, p3) && rig.planContains(d2->mVoice, p3),
          "replacement cue handles back in plan");
}

// ---------------------------------------------------------------------------
// Scenario 4: pause the cue group -> its slots free and PCM disappears;
// resume -> quota is re-applied and PCM/report agree again; clearing quotas
// restores the legacy culling.
// ---------------------------------------------------------------------------
static void scenarioPauseResume()
{
    std::printf("\n[ S4 ] cue group pause / resume / clear quotas\n");
    Rig rig;
    rig.init(8, true, true); // tick lives under crowd in buildStandardTags? no: init tick under crowd
    buildStandardTags(rig);
    check(rig.mEng.setBusVoiceQuota(rig.mCueH, 2, 10) == SO_NO_ERROR, "cue quota");

    Phase pa = rig.renderPhase();
    checkConsistency("S4 phase A running", rig, pa, true);
    check(readTag(pa, findTag(rig, "Q1")->mBin).mHeard, "A: cue audible");

    // Pause the whole cue Bus (the must-tick tracker lives under it too).
    rig.mEng.setPause(rig.mCueH, true);
    Phase pb = rig.renderPhase();
    checkConsistency("S4 phase B cue paused", rig, pb, false);
    BusVoiceQuotaInfo qPaused;
    check(rig.quotaInfoFor(rig.mCueH, qPaused) && qPaused.mBusPaused,
          "cue bus reported paused");
    check(qPaused.mEligibleChildren == 0 && qPaused.mReservedChildren == 0 &&
              qPaused.mSelectedChildren == 0,
          "paused cue occupies no quota slots");
    check(pb.mReport.mPausedCount >= 1, "report counts paused voices");
    check(!rig.planContains(rig.mCueH, pb), "paused cue bus not in plan");
    check(!rig.planContains(findTag(rig, "Q1")->mVoice, pb) &&
              !rig.planContains(findTag(rig, "Q2")->mVoice, pb),
          "paused cue children not in plan");
    check(!rig.planContains(rig.mTickH, pb),
          "paused group's tick-only source does not occupy a slot");
    check(pb.mTickCalls == 0,
          "tick-only source under paused group is not advanced");
    check(!readTag(pb, findTag(rig, "Q1")->mBin).mHeard &&
              !readTag(pb, findTag(rig, "Q2")->mBin).mHeard,
          "B: cue PCM silent while paused");
    // Freed slots let all four loud crowd pulses through.
    for (const char *n : {"S1", "S2", "S3", "S4"})
        check(readTag(pb, findTag(rig, n)->mBin).mHeard, "B: crowd tag audible");

    // Resume.
    rig.mEng.setPause(rig.mCueH, false);
    Phase pc = rig.renderPhase();
    checkConsistency("S4 phase C resumed", rig, pc, true);
    BusVoiceQuotaInfo qRun;
    check(rig.quotaInfoFor(rig.mCueH, qRun) && !qRun.mBusPaused,
          "cue bus reported running again");
    check(qRun.mReservedChildren == 2 && qRun.mSelectedChildren == 2,
          "resumed cue quota re-granted");
    check(readTag(pc, findTag(rig, "Q1")->mBin).mHeard &&
              readTag(pc, findTag(rig, "Q2")->mBin).mHeard,
          "C: cue PCM returns after resume");
    check(rig.planContains(findTag(rig, "Q1")->mVoice, pc) &&
              rig.planContains(findTag(rig, "Q2")->mVoice, pc),
          "C: cue handles back in plan");

    // Clear quotas -> legacy competition culls the quiet cues again.
    rig.mEng.clearBusVoiceQuotas();
    Phase pd = rig.renderPhase();
    checkConsistency("S4 phase D quotas cleared", rig, pd, true);
    check(!pd.mReport.mQuotaPlannerActive, "cleared => legacy planner");
    check(!readTag(pd, findTag(rig, "Q1")->mBin).mHeard &&
              !readTag(pd, findTag(rig, "Q2")->mBin).mHeard,
          "D: legacy culling returns after clear");
    check(readTag(pd, findTag(rig, "S1")->mBin).mHeard &&
              readTag(pd, findTag(rig, "S4")->mBin).mHeard,
          "D: loud group still audible");
}

// ---------------------------------------------------------------------------
// Scenario 6: extreme budget (4 slots) with a quota of 2 plus a must-tick
// source on the cue chain. The planner must never exceed the budget and the
// report must agree exactly with the PCM: only the first reserved cue tag and
// the shared chain/tick survive.
// ---------------------------------------------------------------------------
static void scenarioExtremeBudget()
{
    std::printf("\n[ S6 ] extreme budget 4: partial quota, exact report/PCM\n");
    Rig rig;
    rig.init(4, true, true);
    buildStandardTags(rig);
    check(rig.mEng.setBusVoiceQuota(rig.mCueH, 2, 10) == SO_NO_ERROR, "cue quota min 2");

    Phase ph = rig.renderPhase();
    checkConsistency("S6 budget=4", rig, ph, true);

    check(ph.mReport.mPlanCount <= 4, "plan never exceeds the hard budget");
    check(ph.mReport.mPlanCount == 4, "budget fully used by mandatory chain + reservation");
    check(ph.mReport.mPlanRenderable == 3, "3 renderable entries (outer, cue bus, Q1)");
    check(ph.mReport.mPlanTickOnly == 1, "tick entry counted separately");

    BusVoiceQuotaInfo qi;
    check(rig.quotaInfoFor(rig.mCueH, qi), "cue report present");
    check(qi.mEligibleChildren == 2, "two cue children eligible");
    check(qi.mReservedChildren == 1 && qi.mSelectedChildren == 1,
          "only one of two quota slots fits; stable-first Q1 granted");
    check(qi.mTickOnlyChildren == 1, "tick child still counted separately");

    TagReadout q1 = readTag(ph, findTag(rig, "Q1")->mBin);
    TagReadout q2 = readTag(ph, findTag(rig, "Q2")->mBin);
    TagReadout s1 = readTag(ph, findTag(rig, "S1")->mBin);
    check(q1.mHeard && !q2.mHeard, "PCM: stable-first cue Q1 audible, Q2 culled");
    check(!s1.mHeard, "PCM: crowd group entirely absent when its chain cannot fit");
    check(rig.planContains(findTag(rig, "Q1")->mVoice, ph) &&
              !rig.planContains(findTag(rig, "Q2")->mVoice, ph),
          "report handles match PCM outcome");
}

// ---------------------------------------------------------------------------
// Scenario 5: API validation and a longer stable run with quota active.
// ---------------------------------------------------------------------------
static void scenarioApiAndStability()
{
    std::printf("\n[ S5 ] API validation and repeated-phase stability\n");
    Rig rig;
    rig.init(8, true, false);
    buildStandardTags(rig);

    check(rig.mEng.setBusVoiceQuota(0, 1) == INVALID_PARAMETER, "quota on handle 0 rejected");
    check(rig.mEng.setBusVoiceQuota(0xfffff001u, 1) == INVALID_PARAMETER,
          "quota on voice-group handle rejected");
    check(rig.mEng.setBusVoiceQuota(1234567u, 1) == INVALID_PARAMETER,
          "quota on unknown handle rejected");
    check(rig.mEng.clearBusVoiceQuota(1234567u) == INVALID_PARAMETER,
          "clear unknown quota returns INVALID_PARAMETER");

    check(rig.mEng.setBusVoiceQuota(rig.mCueH, 2, 5) == SO_NO_ERROR, "quota set");
    check(rig.mEng.getBusVoiceQuotaCount() == 1, "one record");
    check(rig.mEng.setBusVoiceQuota(rig.mCueH, 3, 7) == SO_NO_ERROR,
          "re-config same handle updates");
    check(rig.mEng.getBusVoiceQuotaCount() == 1, "still one record");
    BusVoiceQuotaInfo qi;
    check(rig.quotaInfoFor(rig.mCueH, qi) && qi.mMinimumVoices == 3 &&
              qi.mPriority == 7,
          "updated min/priority visible");

    // Bus convenience wrapper on the crowd bus.
    check(rig.mCrowd.setVoiceQuota(1, 3) == SO_NO_ERROR, "Bus::setVoiceQuota wrapper");
    check(rig.mEng.getBusVoiceQuotaCount() == 2, "second record via Bus wrapper");
    check(rig.mCrowd.clearVoiceQuota() == SO_NO_ERROR, "Bus::clearVoiceQuota wrapper");
    check(rig.mEng.getBusVoiceQuotaCount() == 1, "wrapper clear removed record");
    rig.mEng.clearBusVoiceQuotas();
    check(rig.mEng.getBusVoiceQuotaCount() == 0, "clearAll empties table");

    // Re-enable and run many phases; plan must stay stable and cues stay heard.
    check(rig.mEng.setBusVoiceQuota(rig.mCueH, 2, 10) == SO_NO_ERROR, "re-enable quota");
    for (int i = 0; i < 12; ++i)
    {
        Phase ph = rig.renderPhase();
        TagReadout q1 = readTag(ph, findTag(rig, "Q1")->mBin);
        if (ph.mReport.mPlanCount != 8 || !q1.mHeard)
        {
            check(false, "stable plan + cue across repeated phases");
            break;
        }
        if (i == 11)
            check(true, "12 consecutive phases keep plan size 8 and cue audible");
    }
}

int main()
{
    std::printf("=== SoLoud bus voice quota acceptance (NULLDRIVER, PCM checks) ===\n");
    scenarioMainProtection();
    scenarioContention(true);
    scenarioContention(false);
    scenarioHandleReuse();
    scenarioPauseResume();
    scenarioExtremeBudget();
    scenarioApiAndStability();

    std::printf("\n=== REPORT: checks=%d failures=%d ===\n", gChecks, gFailures);
    if (gFailures != 0)
    {
        std::printf("QUOTA_CHECK FAIL\n");
        return 1;
    }
    std::printf("QUOTA_CHECK PASS\n");
    return 0;
}
