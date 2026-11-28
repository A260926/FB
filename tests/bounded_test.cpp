////////////////////////////////////////////////////////////////////////////////
///
/// bounded_test.cpp : verification of the pre-allocated bounded SoundTouch
/// processing mode. Registered through task_support/check.h into four groups
/// (pcm, pressure, finish, lifetime); this translation unit defines no main.
///
////////////////////////////////////////////////////////////////////////////////

#include "check.h"
#include "BoundedPipeline.h"
#include "SoundTouch.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <new>
#include <random>
#include <stdexcept>
#include <vector>

using namespace soundtouch;

namespace
{

constexpr float SENTINEL = -123456.0f;
constexpr double PCM_TOLERANCE = 3e-5;

// ---- Global allocation accounting -----------------------------------------
uint64_t g_newCalls = 0;
uint64_t g_deleteCalls = 0;

} // namespace

void *operator new(std::size_t n)
{
    ++g_newCalls;
    void *p = std::malloc(n);
    if (!p) throw std::bad_alloc();
    return p;
}
void *operator new[](std::size_t n)
{
    ++g_newCalls;
    void *p = std::malloc(n);
    if (!p) throw std::bad_alloc();
    return p;
}
void operator delete(void *p) noexcept
{
    if (p) { ++g_deleteCalls; std::free(p); }
}
void operator delete[](void *p) noexcept
{
    if (p) { ++g_deleteCalls; std::free(p); }
}
void operator delete(void *p, std::size_t) noexcept
{
    if (p) { ++g_deleteCalls; std::free(p); }
}
void operator delete[](void *p, std::size_t) noexcept
{
    if (p) { ++g_deleteCalls; std::free(p); }
}

namespace
{

// ---- Input generation ------------------------------------------------------

// Non-periodic, band-content-rich interleaved input. Channel c gets an
// independent noise realization and a distinct amplitude so channel identity
// can be checked on a six-channel stream.
std::vector<float> makeInput(uint frames, uint channels, uint seed,
                             bool distinctPulses)
{
    std::mt19937 rng(seed * 2654435761u + 17u);
    std::uniform_real_distribution<float> dist(-1.0f, 1.0f);
    std::vector<float> x(static_cast<std::size_t>(frames) * channels);
    for (uint c = 0; c < channels; ++c)
    {
        std::mt19937 crng(seed * 1000003u + c * 97u + 5u);
        float amp = distinctPulses ? 0.08f * (c + 1) : 0.35f;
        for (uint i = 0; i < frames; ++i)
        {
            float v = amp * (0.6f * dist(rng) +
                             0.4f * std::sin(i * 0.031 + c * 0.73));
            v += 0.25f * dist(crng);
            if (distinctPulses && i == (c * 7u + 3u))
            {
                v += static_cast<float>(c + 1) * 0.25f; // channel-specific pulse
            }
            x[static_cast<std::size_t>(i) * channels + c] = v;
        }
    }
    return x;
}

void configure(SoundTouch &s, uint channels, float rate, float tempo, bool aa)
{
    s.setSampleRate(48000);
    s.setChannels(channels);
    s.setRate(rate);
    s.setTempo(tempo);
    if (!aa) s.setSetting(SETTING_USE_AA_FILTER, 0);
}

uint idealFrames(uint n, float rate, float tempo)
{
    double v = static_cast<double>(n) /
               (static_cast<double>(rate) * static_cast<double>(tempo));
    return static_cast<uint>(std::floor(v + 0.5));
}

// Legacy reference: everything putSamples() had produced *before* flush().
// The reference deliberately uses only the legacy entry points, feeds the
// stream in chunks and drains the output FIFO to empty after every
// putSamples(), exactly mirroring the prescribed comparison procedure.
std::vector<float> legacyPrefix(const std::vector<float> &in, uint n,
                                uint channels, float rate, float tempo, bool aa)
{
    SoundTouch s;
    configure(s, channels, rate, tempo, aa);
    std::vector<float> ref;
    std::vector<float> tmp(4096u * channels);
    const uint chunk = 257u;
    for (uint pos = 0; pos < n; pos += chunk)
    {
        uint take = std::min(chunk, n - pos);
        s.putSamples(in.data() + static_cast<std::size_t>(pos) * channels,
                     take);
        for (;;)
        {
            uint got = s.receiveSamples(tmp.data(), 4096u);
            if (got == 0u) break;
            ref.insert(ref.end(), tmp.begin(),
                       tmp.begin() +
                           static_cast<std::size_t>(got) * channels);
        }
    }
    return ref;
}

struct DriveResult
{
    std::vector<float> pcm;
    uint consumed = 0;
    uint calls = 0;
    bool finished = false;
    uint maxInputRingUsed = 0;
    uint maxOutputRingUsed = 0;
};

// Drive a full bounded segment. inChunk is the maximum input chunk offered per
// call (1/7/113 or the whole stream); caps are cycled output capacities.
// Returns 0 on success, non-zero (via TASK_CHECK) on failure.
int drive(SoundTouch &s, const std::vector<float> &in, uint n,
          uint channels, uint inChunk, const uint *caps, uint capCount,
          uint capOffset, DriveResult &r)
{
    std::vector<float> out(4096u * channels);
    uint cursor = 0;
    const uint iterationLimit = 5000000u;

    while (!r.finished && r.calls < iterationLimit)
    {
        uint remaining = n - cursor;
        uint take = std::min(inChunk, remaining);
        const float *inPtr =
            take ? in.data() + static_cast<std::size_t>(cursor) * channels
                 : nullptr;
        bool final = (cursor + take == n);
        uint cap = caps[(r.calls + capOffset) % capCount];

        std::fill(out.begin(),
                  out.begin() + static_cast<std::size_t>(cap) * channels,
                  SENTINEL);

        BoundedResult br = s.processBounded(
            inPtr, take, cap ? out.data() : nullptr, cap, final);

        TASK_CHECK(br.consumed <= take);
        TASK_CHECK(br.produced <= cap);
        cursor += br.consumed;
        r.consumed = cursor;

        // Positions beyond produced must retain their previous values.
        for (uint j = br.produced * channels;
             j < cap * channels; ++j)
        {
            TASK_CHECK(out[j] == SENTINEL);
        }
        r.pcm.insert(r.pcm.end(), out.begin(),
                     out.begin() +
                         static_cast<std::size_t>(br.produced) * channels);

        BoundedDebugInfo info = boundedGetDebugInfo(s);
        r.maxInputRingUsed =
            std::max(r.maxInputRingUsed, info.inputRingUsedFrames);
        r.maxOutputRingUsed =
            std::max(r.maxOutputRingUsed, info.outputRingUsedFrames);

        r.finished = br.finished;
        ++r.calls;
    }
    return 0;
}

// Configurations spanning rate on both sides of 1, non-integer tempo, AA
// on/off and 1/2/6 channels.
struct Cfg
{
    uint channels;
    float rate;
    float tempo;
    bool aa;
};

const Cfg kConfigs[] = {
    {1, 1.13f, 0.87f, true},  {2, 0.70f, 1.30f, true},
    {6, 1.50f, 0.60f, true},  {2, 1.00f, 1.00f, true},
    {6, 0.50f, 2.00f, true},  {1, 0.80f, 0.80f, false},
    {2, 1.37f, 1.13f, false}, {6, 1.95f, 0.55f, false},
};

const uint kInputChunks[] = {1u, 7u, 113u, 40000u};
const uint kOutputCaps[] = {0u, 1u, 17u, 4096u};

} // namespace

////////////////////////////////////////////////////////////////////////////////
// pcm group
////////////////////////////////////////////////////////////////////////////////

static int pcm_prefix_match()
{
    for (const Cfg &cfg : kConfigs)
    {
        const uint n = 24000;
        std::vector<float> in = makeInput(n, cfg.channels, 42, false);
        std::vector<float> ref =
            legacyPrefix(in, n, cfg.channels, cfg.rate, cfg.tempo, cfg.aa);

        for (uint chunkIdx = 0; chunkIdx < 4; ++chunkIdx)
        {
            SoundTouch s;
            configure(s, cfg.channels, cfg.rate, cfg.tempo, cfg.aa);
            s.prepareBounded();

            DriveResult r;
            TASK_CHECK(drive(s, in, n, cfg.channels,
                             kInputChunks[chunkIdx], kOutputCaps, 4,
                             chunkIdx, r) == 0);

            TASK_CHECK(r.finished);
            TASK_CHECK(r.consumed == n);
            uint target = idealFrames(n, cfg.rate, cfg.tempo);
            TASK_CHECK(r.pcm.size() / cfg.channels == target);

            // Compare the whole PCM prefix the legacy path had available
            // before flush(), sample by sample.
            uint prefixFrames =
                static_cast<uint>(ref.size() / cfg.channels);
            TASK_CHECK(prefixFrames > 0);
            TASK_CHECK(r.pcm.size() >= ref.size());
            double maxErr = 0.0;
            for (std::size_t i = 0; i < ref.size(); ++i)
            {
                maxErr = std::max(maxErr,
                                  static_cast<double>(
                                      std::fabs(ref[i] - r.pcm[i])));
                TASK_CHECK(std::isfinite(r.pcm[i]));
            }
            TASK_CHECK(maxErr <= PCM_TOLERANCE);
        }
    }
    return 0;
}

static int pcm_six_channel_pulses()
{
    const uint channels = 6, n = 6000;
    std::vector<float> in = makeInput(n, channels, 7, true);
    SoundTouch s;
    configure(s, channels, 1.2f, 0.9f, true);
    s.prepareBounded();
    DriveResult r;
    TASK_CHECK(drive(s, in, n, channels, 113, kOutputCaps, 4, 0, r) == 0);
    TASK_CHECK(r.finished);

    // WSOLA/rate stages mix time but never channels: per-channel RMS keeps the
    // strictly increasing amplitude ordering of the input.
    double rms[6] = {0};
    uint frames = static_cast<uint>(r.pcm.size() / channels);
    TASK_CHECK(frames > 0);
    for (uint i = 0; i < frames; ++i)
        for (uint c = 0; c < channels; ++c)
        {
            float v = r.pcm[i * channels + c];
            TASK_CHECK(std::isfinite(v));
            rms[c] += static_cast<double>(v) * v;
        }
    for (uint c = 0; c < channels; ++c)
        rms[c] = std::sqrt(rms[c] / frames);
    for (uint c = 1; c < channels; ++c)
        TASK_CHECK(rms[c] > rms[c - 1]);
    return 0;
}

////////////////////////////////////////////////////////////////////////////////
// pressure group
////////////////////////////////////////////////////////////////////////////////

static int pressure_long_stall_resume()
{
    // Larger than the bounded input ring so a prolonged output stall must
    // eventually apply input back-pressure rather than buffering everything.
    const uint channels = 2, n = 20000;
    std::vector<float> in = makeInput(n, channels, 11, false);
    SoundTouch s;
    configure(s, channels, 1.3f, 0.7f, true);
    s.prepareBounded();

    uint cursor = 0, produced = 0;
    std::vector<float> out(4096u * channels);

    // Feed the first half, then refuse all output for tens of thousands of
    // calls. Input must back-pressure without dropping anything.
    const uint stallCalls = 30000;
    uint noProgress = 0;
    for (uint i = 0; i < stallCalls; ++i)
    {
        uint take = std::min(7u, n - cursor);
        const float *ptr =
            take ? in.data() + static_cast<std::size_t>(cursor) * channels
                 : nullptr;
        BoundedResult br = s.processBounded(ptr, take, nullptr, 0, false);
        TASK_CHECK(br.produced == 0);
        TASK_CHECK(br.consumed <= take);
        cursor += br.consumed;
        if (br.consumed == 0) ++noProgress;
    }
    TASK_CHECK(noProgress > 0);                 // real back-pressure occurred
    TASK_CHECK(cursor <= n);                    // nothing over-consumed
    uint acceptedAtStall = cursor;

    BoundedDebugInfo info = boundedGetDebugInfo(s);
    TASK_CHECK(info.inputRingUsedFrames <= info.inputRingCapacityFrames);
    TASK_CHECK(info.maxFifoCapacityFrames <= BOUNDED_MAX_FIFO_FRAMES);

    // Resume and drain to completion; no frame may be lost.
    uint target = idealFrames(n, 1.3f, 0.7f);
    uint calls = 0;
    bool done = false;
    while (!done && calls < 1000000u)
    {
        uint take = std::min(113u, n - cursor);
        const float *ptr =
            take ? in.data() + static_cast<std::size_t>(cursor) * channels
                 : nullptr;
        bool final = (cursor + take == n);
        uint cap = (calls % 2) ? 17u : 4096u;
        BoundedResult br =
            s.processBounded(ptr, take, out.data(), cap, final);
        TASK_CHECK(br.consumed <= take);
        cursor += br.consumed;
        produced += br.produced;
        done = br.finished;
        ++calls;
    }
    TASK_CHECK(done);
    TASK_CHECK(cursor == n);
    TASK_CHECK(produced == target);
    TASK_CHECK(acceptedAtStall < n); // back-pressure really held data back
    return 0;
}

static int pressure_fifo_caps_and_cursor()
{
    for (const Cfg &cfg : kConfigs)
    {
        const uint n = 5000;
        std::vector<float> in = makeInput(n, cfg.channels, 23, false);
        SoundTouch s;
        configure(s, cfg.channels, cfg.rate, cfg.tempo, cfg.aa);
        s.prepareBounded();

        DriveResult r;
        TASK_CHECK(drive(s, in, n, cfg.channels, 7, kOutputCaps, 4, 1, r) == 0);
        TASK_CHECK(r.finished);
        TASK_CHECK(r.consumed == n);
        TASK_CHECK(r.pcm.size() / cfg.channels ==
                  idealFrames(n, cfg.rate, cfg.tempo));

        BoundedDebugInfo info = boundedGetDebugInfo(s);
        TASK_CHECK(info.active);
        TASK_CHECK(info.maxFifoCapacityFrames <= BOUNDED_MAX_FIFO_FRAMES);
        TASK_CHECK(info.stageFifoCapacityFrames <= BOUNDED_MAX_FIFO_FRAMES);
        TASK_CHECK(info.inputRingCapacityFrames <= BOUNDED_MAX_FIFO_FRAMES);
        TASK_CHECK(info.outputRingCapacityFrames <= BOUNDED_MAX_FIFO_FRAMES);
        TASK_CHECK(r.maxInputRingUsed <= info.inputRingCapacityFrames);
        TASK_CHECK(r.maxOutputRingUsed <= info.outputRingCapacityFrames);
    }
    return 0;
}

static int pressure_always_makes_progress()
{
    // With output room always available, a long stream finishes in a bounded
    // number of calls and never returns two zeros while work remains.
    const uint channels = 1, n = 20000;
    std::vector<float> in = makeInput(n, channels, 5, false);
    SoundTouch s;
    configure(s, channels, 0.9f, 1.25f, true);
    s.prepareBounded();

    uint cursor = 0, produced = 0, calls = 0;
    bool done = false;
    std::vector<float> out(4096u * channels);
    while (!done && calls < 1000000u)
    {
        uint take = std::min(113u, n - cursor);
        const float *ptr =
            take ? in.data() + static_cast<std::size_t>(cursor) * channels
                 : nullptr;
        bool final = (cursor + take == n);
        BoundedResult br = s.processBounded(ptr, take, out.data(), 4096u,
                                            final);
        if (take > 0 || !done)
        {
            // While unfinished, every call with capacity must move something:
            // either accept input or deliver output.
            TASK_CHECK(br.consumed > 0 || br.produced > 0);
        }
        cursor += br.consumed;
        produced += br.produced;
        done = br.finished;
        ++calls;
    }
    TASK_CHECK(done);
    TASK_CHECK(cursor == n);
    TASK_CHECK(produced == idealFrames(n, 0.9f, 1.25f));
    return 0;
}

////////////////////////////////////////////////////////////////////////////////
// finish group
////////////////////////////////////////////////////////////////////////////////

static int finish_exact_lengths_and_short_streams()
{
    const uint shortLengths[] = {1u, 7u, 113u, 3000u};
    const Cfg cases[] = {
        {1, 1.4f, 0.6f, true}, {2, 0.6f, 1.6f, true},
        {6, 1.0f, 1.0f, true}, {2, 1.7f, 0.83f, false},
        {1, 2.0f, 2.0f, true},
    };
    for (const Cfg &cfg : cases)
    {
        for (uint n : shortLengths)
        {
            std::vector<float> in = makeInput(n, cfg.channels, 31 + n, false);
            SoundTouch s;
            configure(s, cfg.channels, cfg.rate, cfg.tempo, cfg.aa);
            s.prepareBounded();
            DriveResult r;
            TASK_CHECK(drive(s, in, n, cfg.channels,
                             n, kOutputCaps, 4, 0, r) == 0);
            TASK_CHECK(r.finished);
            TASK_CHECK(r.consumed == n);
            TASK_CHECK(r.pcm.size() / cfg.channels ==
                      idealFrames(n, cfg.rate, cfg.tempo));
        }
    }
    return 0;
}

static int finish_locking_repeat_final_and_post_state()
{
    const uint channels = 2, n = 12000;
    std::vector<float> in = makeInput(n, channels, 13, false);
    SoundTouch s;
    configure(s, channels, 1.2f, 0.9f, true);
    s.prepareBounded();
    uint target = idealFrames(n, 1.2f, 0.9f);

    // Offer the whole stream in one final=true call; the bounded input ring
    // cannot accept it all at once, so final must remain unlocked and the
    // caller must re-offer the unconsumed tail.
    uint cursor = 0, produced = 0, calls = 0;
    bool locked = false, done = false;
    std::vector<float> out(4096u * channels);
    while (!done && calls < 1000000u)
    {
        uint take = n - cursor;
        const float *ptr =
            take ? in.data() + static_cast<std::size_t>(cursor) * channels
                 : nullptr;
        BoundedResult br =
            s.processBounded(ptr, take, out.data(), 17u, true);
        TASK_CHECK(br.consumed <= take);
        if (take > 0 && br.consumed < take)
        {
            TASK_CHECK(!br.finished); // partial acceptance cannot finish
            if (!locked) TASK_CHECK(br.consumed > 0);
        }
        if (br.consumed == take && take > 0) locked = true;
        cursor += br.consumed;
        produced += br.produced;
        done = br.finished;
        ++calls;
    }
    TASK_CHECK(done);
    TASK_CHECK(cursor == n);
    TASK_CHECK(produced == target);

    // Repeated final after completion: no extra padding, stays finished.
    for (int k = 0; k < 5; ++k)
    {
        BoundedResult br = s.processBounded(nullptr, 0, nullptr, 0, true);
        TASK_CHECK(br.consumed == 0);
        TASK_CHECK(br.produced == 0);
        TASK_CHECK(br.finished);
    }
    BoundedDebugInfo info = boundedGetDebugInfo(s);
    TASK_CHECK(info.finished);
    return 0;
}

static int finish_zero_input_is_not_end()
{
    const uint channels = 1, n = 4000;
    std::vector<float> in = makeInput(n, channels, 17, false);
    SoundTouch s;
    configure(s, channels, 1.1f, 1.1f, true);
    s.prepareBounded();

    uint cursor = 0, produced = 0;
    std::vector<float> out(4096u);
    // Feed some real frames, then issue many zero-input, non-final calls.
    BoundedResult first =
        s.processBounded(in.data(), 500, out.data(), 4096u, false);
    cursor += first.consumed;
    produced += first.produced;
    for (int k = 0; k < 1000; ++k)
    {
        BoundedResult br =
            s.processBounded(nullptr, 0, out.data(), 4096u, false);
        TASK_CHECK(!br.finished);   // zero input never ends the stream
        produced += br.produced;
    }
    BoundedDebugInfo info = boundedGetDebugInfo(s);
    TASK_CHECK(!info.finished);

    // Finish normally; the total still matches the ideal duration.
    uint calls = 0;
    bool done = false;
    while (!done && calls < 1000000u)
    {
        uint take = std::min(113u, n - cursor);
        const float *ptr =
            take ? in.data() + static_cast<std::size_t>(cursor) : nullptr;
        bool final = (cursor + take == n);
        BoundedResult br =
            s.processBounded(ptr, take, out.data(), 4096u, final);
        cursor += br.consumed;
        produced += br.produced;
        done = br.finished;
        ++calls;
    }
    TASK_CHECK(done);
    TASK_CHECK(cursor == n);
    TASK_CHECK(produced == idealFrames(n, 1.1f, 1.1f));
    return 0;
}

static int finish_tail_independent_of_capacity()
{
    const uint channels = 6, n = 9000;
    std::vector<float> in = makeInput(n, channels, 29, false);
    const float rate = 0.75f, tempo = 1.4f;

    SoundTouch a;
    configure(a, channels, rate, tempo, true);
    a.prepareBounded();
    const uint oneCap[] = {1u};
    DriveResult ra;
    TASK_CHECK(drive(a, in, n, channels, 113, oneCap, 1, 0, ra) == 0);

    SoundTouch b;
    configure(b, channels, rate, tempo, true);
    b.prepareBounded();
    const uint bigCap[] = {4096u};
    DriveResult rb;
    TASK_CHECK(drive(b, in, n, channels, 113, bigCap, 1, 0, rb) == 0);

    TASK_CHECK(ra.finished && rb.finished);
    TASK_CHECK(ra.pcm.size() == rb.pcm.size());
    // Different output capacities must not truncate the tail differently.
    for (std::size_t i = 0; i < ra.pcm.size(); ++i)
        TASK_CHECK(ra.pcm[i] == rb.pcm[i]);
    TASK_CHECK(ra.pcm.size() / channels == idealFrames(n, rate, tempo));
    return 0;
}

static int finish_invalid_calls_do_not_advance()
{
    const uint channels = 2, n = 2000;
    std::vector<float> in = makeInput(n, channels, 3, false);
    std::vector<float> out(4096u * channels);
    SoundTouch s;
    configure(s, channels, 1.0f, 1.0f, true);
    s.prepareBounded();

    auto throwsInvalid = [&](const float *i, uint ifr, float *o, uint oc) {
        try
        {
            s.processBounded(i, ifr, o, oc, false);
            return false;
        }
        catch (const std::invalid_argument &)
        {
            return true;
        }
        catch (...)
        {
            return false;
        }
    };
    auto throwsLogic = [&](const float *i, uint ifr, float *o, uint oc,
                           bool final) {
        try
        {
            s.processBounded(i, ifr, o, oc, final);
            return false;
        }
        catch (const std::logic_error &)
        {
            return true;
        }
        catch (...)
        {
            return false;
        }
    };

    TASK_CHECK(throwsInvalid(nullptr, 5, out.data(), 10));       // null input
    TASK_CHECK(throwsInvalid(in.data(), 5, nullptr, 10));        // null output

    // Genuine overlap inside one backing buffer.
    std::vector<float> shared(8192u * channels);
    float *overlapIn = shared.data();
    float *overlapOut = shared.data() + 100u * channels;
    TASK_CHECK(throwsInvalid(overlapIn, 400, overlapOut, 400));  // overlap

    // None of the illegal calls advanced the stream.
    BoundedDebugInfo info0 = boundedGetDebugInfo(s);
    TASK_CHECK(info0.inputRingUsedFrames == 0);

    // Lock final, then any further non-zero input is a logic error.
    BoundedResult br =
        s.processBounded(in.data(), n, out.data(), 4096u, true);
    TASK_CHECK(br.consumed > 0);
    TASK_CHECK(throwsLogic(in.data(), 1, out.data(), 10, false));
    return 0;
}

////////////////////////////////////////////////////////////////////////////////
// lifetime group
////////////////////////////////////////////////////////////////////////////////

static int life_prepare_rules()
{
    // Unsupported configurations throw invalid_argument and leave the object
    // usable for a later, valid prepareBounded().
    {
        SoundTouch s;
        s.setSampleRate(48000);
        s.setChannels(3); // not 1/2/6
        s.setRate(1.0f);
        s.setTempo(1.0f);
        bool threw = false;
        try { s.prepareBounded(); }
        catch (const std::invalid_argument &) { threw = true; }
        TASK_CHECK(threw);

        s.setChannels(2);
        s.prepareBounded(); // object is still intact
        TASK_CHECK(boundedGetDebugInfo(s).active);
    }
    {
        SoundTouch s;
        configure(s, 2, 3.0f, 1.0f, true); // rate out of range
        bool threw = false;
        try { s.prepareBounded(); }
        catch (const std::invalid_argument &) { threw = true; }
        TASK_CHECK(threw);
    }
    {
        SoundTouch s;
        configure(s, 2, 1.0f, 1.0f, true);
        s.setPitch(1.5f); // pitch must stay at 1
        bool threw = false;
        try { s.prepareBounded(); }
        catch (const std::invalid_argument &) { threw = true; }
        TASK_CHECK(threw);
    }

    // Preparing twice is a logic error.
    {
        SoundTouch s;
        configure(s, 1, 1.0f, 1.0f, true);
        s.prepareBounded();
        bool threw = false;
        try { s.prepareBounded(); }
        catch (const std::logic_error &) { threw = true; }
        TASK_CHECK(threw);
    }

    // Preparing after legacy audio was supplied is a logic error.
    {
        SoundTouch s;
        configure(s, 2, 1.0f, 1.0f, true);
        float z[4] = {0, 0, 0, 0};
        s.putSamples(z, 2);
        bool threw = false;
        try { s.prepareBounded(); }
        catch (const std::logic_error &) { threw = true; }
        TASK_CHECK(threw);
    }

    // processBounded/clearBounded before prepare are logic errors.
    {
        SoundTouch s;
        configure(s, 2, 1.0f, 1.0f, true);
        bool threwProcess = false, threwClear = false;
        try { s.processBounded(nullptr, 0, nullptr, 0, false); }
        catch (const std::logic_error &) { threwProcess = true; }
        try { s.clearBounded(); }
        catch (const std::logic_error &) { threwClear = true; }
        TASK_CHECK(threwProcess);
        TASK_CHECK(threwClear);
    }
    return 0;
}

static int life_allocation_accounting()
{
    const uint channels = 2, n = 7000;
    std::vector<float> in = makeInput(n, channels, 19, false);
    SoundTouch s;
    configure(s, channels, 1.25f, 0.75f, true);

    uint64_t beforePrepare = g_newCalls;
    s.prepareBounded();
    TASK_CHECK(g_newCalls > beforePrepare); // real allocation at prepare time

    // All caller-side storage is set up before this snapshot.
    std::vector<float> out(4096u * channels);
    uint64_t hotNew = g_newCalls, hotDel = g_deleteCalls;

    auto runOnce = [&]() -> int {
        uint cursor = 0, calls = 0;
        bool done = false;
        while (!done && calls < 1000000u)
        {
            uint take = std::min(37u, n - cursor);
            const float *ptr =
                take ? in.data() + static_cast<std::size_t>(cursor) * channels
                     : nullptr;
            bool final = (cursor + take == n);
            uint cap = kOutputCaps[calls % 4];
            BoundedResult br =
                s.processBounded(ptr, take, cap ? out.data() : nullptr,
                                 cap, final);
            cursor += br.consumed;
            done = br.finished;
            ++calls;
        }
        TASK_CHECK(done);
        TASK_CHECK(cursor == n);
        return 0;
    };

    TASK_CHECK(runOnce() == 0);
    // Steady-state processing allocates and frees nothing.
    TASK_CHECK(g_newCalls == hotNew);
    TASK_CHECK(g_deleteCalls == hotDel);

    s.clearBounded();
    TASK_CHECK(g_newCalls == hotNew);
    TASK_CHECK(g_deleteCalls == hotDel);

    TASK_CHECK(runOnce() == 0); // reused pre-allocated storage
    TASK_CHECK(g_newCalls == hotNew);
    TASK_CHECK(g_deleteCalls == hotDel);
    return 0;
}

static int life_clear_equals_fresh_instance()
{
    const uint channels = 6, n = 10000;
    std::vector<float> in = makeInput(n, channels, 37, false);
    const float rate = 0.85f, tempo = 1.2f;

    SoundTouch used;
    configure(used, channels, rate, tempo, true);
    used.prepareBounded();
    const uint cap = 4096u;
    DriveResult first;
    TASK_CHECK(drive(used, in, n, channels, 113, &cap, 1, 0, first) == 0);
    TASK_CHECK(first.finished);

    used.clearBounded();
    DriveResult reused;
    TASK_CHECK(drive(used, in, n, channels, 113, &cap, 1, 0, reused) == 0);

    SoundTouch fresh;
    configure(fresh, channels, rate, tempo, true);
    fresh.prepareBounded();
    DriveResult pristine;
    TASK_CHECK(drive(fresh, in, n, channels, 113, &cap, 1, 0, pristine) == 0);

    TASK_CHECK(reused.finished && pristine.finished);
    TASK_CHECK(reused.pcm.size() == pristine.pcm.size());
    for (std::size_t i = 0; i < reused.pcm.size(); ++i)
        TASK_CHECK(reused.pcm[i] == pristine.pcm[i]);
    return 0;
}

static int life_two_consecutive_segments()
{
    const uint channels = 2;
    const float rate = 1.3f, tempo = 0.8f;
    std::vector<float> seg1 = makeInput(5000, channels, 41, false);
    std::vector<float> seg2 = makeInput(8000, channels, 99, false);

    SoundTouch s;
    configure(s, channels, rate, tempo, true);
    s.prepareBounded();
    const uint cap = 4096u;

    DriveResult r1;
    TASK_CHECK(drive(s, seg1, 5000, channels, 113, &cap, 1, 0, r1) == 0);
    TASK_CHECK(r1.finished);
    TASK_CHECK(r1.pcm.size() / channels ==
              idealFrames(5000, rate, tempo));

    s.clearBounded(); // drop segment and end state, keep allocation

    DriveResult r2;
    TASK_CHECK(drive(s, seg2, 8000, channels, 113, &cap, 1, 0, r2) == 0);
    TASK_CHECK(r2.finished);
    TASK_CHECK(r2.pcm.size() / channels ==
              idealFrames(8000, rate, tempo));

    // The second segment equals the same input on a brand new instance.
    SoundTouch fresh;
    configure(fresh, channels, rate, tempo, true);
    fresh.prepareBounded();
    DriveResult r2fresh;
    TASK_CHECK(drive(fresh, seg2, 8000, channels, 113, &cap, 1, 0,
                     r2fresh) == 0);
    TASK_CHECK(r2fresh.pcm.size() == r2.pcm.size());
    for (std::size_t i = 0; i < r2.pcm.size(); ++i)
        TASK_CHECK(r2.pcm[i] == r2fresh.pcm[i]);
    return 0;
}

////////////////////////////////////////////////////////////////////////////////
// Registration
////////////////////////////////////////////////////////////////////////////////

extern const struct task_case task_cases[] = {
    {"pcm", "prefix_match", pcm_prefix_match},
    {"pcm", "six_channel_pulses", pcm_six_channel_pulses},

    {"pressure", "long_stall_resume", pressure_long_stall_resume},
    {"pressure", "fifo_caps_and_cursor", pressure_fifo_caps_and_cursor},
    {"pressure", "always_makes_progress", pressure_always_makes_progress},

    {"finish", "exact_lengths_short_streams",
     finish_exact_lengths_and_short_streams},
    {"finish", "locking_repeat_final", finish_locking_repeat_final_and_post_state},
    {"finish", "zero_input_not_end", finish_zero_input_is_not_end},
    {"finish", "tail_independent_of_capacity",
     finish_tail_independent_of_capacity},
    {"finish", "invalid_calls_no_advance", finish_invalid_calls_do_not_advance},

    {"lifetime", "prepare_rules", life_prepare_rules},
    {"lifetime", "allocation_accounting", life_allocation_accounting},
    {"lifetime", "clear_equals_fresh", life_clear_equals_fresh_instance},
    {"lifetime", "two_consecutive_segments", life_two_consecutive_segments},
};

extern const std::size_t task_case_count =
    sizeof(task_cases) / sizeof(task_cases[0]);
