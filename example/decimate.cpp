/*
    Host verification for the transactional AudioOutput filter path.

    This program compiles the REAL board implementations
    (src/AudioOutputFilterDecimate.cpp and src/AudioOutputFilterBiquad.cpp)
    against the tiny example/Arduino.h compatibility header, which only adds
    the missing host-side Arduino types and memcpy_P.  No filter behaviour is
    stubbed: the only double is ScriptedSink, a hardware-free AudioOutput that
    stands in for AudioOutputI2S and can be told which output-call numbers
    must report "no free slot" (return false).

    The AudioOutput contract is: ConsumeSample() returning false means the
    frame was NOT consumed and the caller resends the same frame later.  A
    correct filter treats each input as one transaction -- L/R history, ring
    write position and decimation phase (and, in a Biquad, the four IIR
    states) are only committed when the downstream accepted the produced
    frame -- so every retry reproduces the non-blocking stereo output exactly.

    Checks, all using one deterministic left/right-distinct dataset long
    enough to wrap the FIR rings several times:
      * AudioOutputFilterDecimate alone -> ScriptedSink
      * AudioOutputFilterBiquad  alone -> ScriptedSink
      * Biquad -> Decimate -> ScriptedSink (the phone/I2S cascade)
    For each topology/FIR configuration the captured accepted frames of a
    never-blocking run are the oracle.  The same data is then delivered
      - one frame at a time with resend-on-false,
      - in chunks through the DEFAULT AudioOutput::ConsumeSamples() batch
        loop (several chunk sizes, with the unconsumed tail resent from the
        returned frame count),
      - with a rejection schedule that includes consecutive refusals of the
        same output frame (multi-retry rollback).
    Every blocked/retry capture must be sample-for-sample identical to the
    non-blocking capture.  A small white-box section additionally verifies the
    rolled-back state words directly.

    The original 12-input/8-output demonstration from the first version of
    this file is preserved as legacyScenario(), including its one-shot
    "refuse at accepted frame 2" sink.
*/

#include "AudioOutputFilterDecimate.h"
#include "AudioOutputFilterBiquad.h"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

// ---------------------------------------------------------------------------
// Hardware-free sink: a scripted AudioOutput replacement for AudioOutputI2S.
//
// rejectAtCalls are 1-based ConsumeSample() invocation numbers that simulate
// an I2S peripheral with no free DMA slot: those calls return false and the
// frame is not recorded.  Every other call accepts and records the stereo
// frame.  Counting *calls* (rather than accepted frames) lets a schedule
// contain adjacent entries, i.e. the very same retried frame can be rejected
// several times in a row before space frees up.
// ---------------------------------------------------------------------------
class ScriptedSink : public AudioOutput {
public:
    explicit ScriptedSink(std::vector<int> rejectAtCalls = {})
        : rejectAtCalls(std::move(rejectAtCalls)) {}

    bool SetRate(int hz) override {
        lastHertz = hz;
        return AudioOutput::SetRate(hz);
    }

    bool ConsumeSample(int16_t pcm[2]) override {
        ++calls;
        for (int n : rejectAtCalls) {
            if (n == calls) {
                ++rejections;
                return false;
            }
        }
        left.push_back(pcm[LEFTCHANNEL]);
        right.push_back(pcm[RIGHTCHANNEL]);
        return true;
    }

    std::vector<int> rejectAtCalls;
    std::vector<int16_t> left;
    std::vector<int16_t> right;
    int calls = 0;
    int rejections = 0;
    int lastHertz = -1;
};

// ---------------------------------------------------------------------------
// Deterministic stereo dataset.  Two independent LCG streams give different
// left/right signals; a per-frame equality guard keeps the channels distinct.
// N=128 with FIR taps up to 16 crosses every ring many times.
// ---------------------------------------------------------------------------
struct Dataset {
    size_t frames = 0;
    std::vector<int16_t> left;
    std::vector<int16_t> right;
    std::vector<int16_t> interleaved;
};

static Dataset MakeDataset(size_t n) {
    Dataset d;
    d.frames = n;
    d.left.resize(n);
    d.right.resize(n);
    d.interleaved.resize(2 * n);
    uint32_t sL = 0x12345678u;
    uint32_t sR = 0x9ABCDEF0u;
    for (size_t i = 0; i < n; ++i) {
        sL = sL * 1664525u + 1013904223u;
        sR = sR * 22695477u + 1u;
        int lv = static_cast<int>((sL >> 16) % 20001u) - 10000;      // [-10000, 10000]
        int rv = static_cast<int>((sR >> 16) % 16001u) - 8000;      // [-8000, 8000]
        rv += static_cast<int>(i % 7) * 137 - 411;                   // index-dependent phase
        int16_t l = static_cast<int16_t>(lv);
        int16_t r = static_cast<int16_t>(rv);
        if (r == l) {
            r = static_cast<int16_t>(r + 1);  // guarantee distinct L/R per frame
        }
        d.left[i] = l;
        d.right[i] = r;
        d.interleaved[2 * i + AudioOutput::LEFTCHANNEL] = l;
        d.interleaved[2 * i + AudioOutput::RIGHTCHANNEL] = r;
    }
    return d;
}

// ---------------------------------------------------------------------------
// Test plumbing
// ---------------------------------------------------------------------------
static int g_checks = 0;
static int g_failures = 0;

static void Check(bool ok, const std::string &what) {
    ++g_checks;
    if (!ok) {
        ++g_failures;
        std::printf("  [FAIL] %s\n", what.c_str());
    }
}

static bool SameCapture(const ScriptedSink &ref, const ScriptedSink &got, std::string &detail) {
    if (ref.left.size() != got.left.size() || ref.right.size() != got.right.size()) {
        detail = "output frame count differs: non-blocking=" + std::to_string(ref.left.size()) +
                 " retry-run=" + std::to_string(got.left.size());
        return false;
    }
    for (size_t i = 0; i < ref.left.size(); ++i) {
        if (ref.left[i] != got.left[i] || ref.right[i] != got.right[i]) {
            char buf[200];
            std::snprintf(buf, sizeof(buf),
                          "first stereo mismatch at output frame %zu: non-blocking=(%d,%d) "
                          "retry-run=(%d,%d)",
                          i, static_cast<int>(ref.left[i]), static_cast<int>(ref.right[i]),
                          static_cast<int>(got.left[i]), static_cast<int>(got.right[i]));
            detail = buf;
            return false;
        }
    }
    return true;
}

enum class Topology { DecimateOnly, BiquadOnly, Cascade };
enum class Mode { Frame, Chunk2, Chunk3, Chunk5, Chunk8, Chunk13, Chunk32 };

static unsigned ChunkSize(Mode m) {
    switch (m) {
    case Mode::Chunk2:  return 2;
    case Mode::Chunk3:  return 3;
    case Mode::Chunk5:  return 5;
    case Mode::Chunk8:  return 8;
    case Mode::Chunk13: return 13;
    case Mode::Chunk32: return 32;
    case Mode::Frame:
        break;
    }
    return 1;
}

static const char *ModeName(Mode m) {
    switch (m) {
    case Mode::Frame:   return "frame";
    case Mode::Chunk2:  return "chunk2";
    case Mode::Chunk3:  return "chunk3";
    case Mode::Chunk5:  return "chunk5";
    case Mode::Chunk8:  return "chunk8";
    case Mode::Chunk13: return "chunk13";
    case Mode::Chunk32: return "chunk32";
    }
    return "?";
}

// Deliver the whole dataset through the AudioOutput contract.  Frame mode
// retries a rejected frame directly; chunk modes use the DEFAULT
// AudioOutput::ConsumeSamples() batch implementation, which stops at the
// first unconsumed input and returns the number of frames consumed, so the
// caller resumes at the returned position without knowing the decimation
// ratio.
static void Deliver(AudioOutput &chain, std::vector<int16_t> &pcm, size_t n, Mode mode) {
    if (mode == Mode::Frame) {
        for (size_t i = 0; i < n; ++i) {
            int16_t frame[2] = {pcm[2 * i + AudioOutput::LEFTCHANNEL],
                                 pcm[2 * i + AudioOutput::RIGHTCHANNEL]};
            int guard = 0;
            while (!chain.ConsumeSample(frame)) {
                if (++guard > 1000000) {
                    std::fprintf(stderr, "retry storm at input frame %zu\n", i);
                    std::exit(3);
                }
            }
        }
        return;
    }

    const unsigned chunk = ChunkSize(mode);
    size_t pos = 0;
    int batches = 0;
    while (pos < n) {
        uint16_t want = static_cast<uint16_t>(std::min<size_t>(chunk, n - pos));
        uint16_t done = chain.ConsumeSamples(pcm.data() + 2 * pos, want);
        if (done > want) {
            std::fprintf(stderr, "ConsumeSamples returned %u for request %u\n", done, want);
            std::exit(3);
        }
        pos += done;  // done == 0 keeps us on the rejected frame -> resend
        if (++batches > 1000000) {
            std::fprintf(stderr, "batch progress storm at pos %zu\n", pos);
            std::exit(3);
        }
    }
}

struct FIRConfig {
    const char *name;
    uint8_t taps;
    std::vector<int16_t> coef;
    int num;
    int den;
    std::vector<int> rejectCalls;
};

// Build the requested real filter chain on top of the given sink and run one
// delivery mode.  The Decimate constructor copies the tap table, so the
// configuration vector only has to live for the call.
static void RunTopology(Topology topo, const FIRConfig &cfg, ScriptedSink &sink,
                        Dataset &data, Mode mode) {
    AudioOutputFilterDecimate dec(cfg.taps, cfg.coef.data(), cfg.num, cfg.den, &sink);
    AudioOutputFilterBiquad bq(bq_type_lowpass, 0.17f, 0.707f, 0.0f,
                               topo == Topology::BiquadOnly ? static_cast<AudioOutput *>(&sink)
                                                            : static_cast<AudioOutput *>(&dec));
    AudioOutput *head = nullptr;
    switch (topo) {
    case Topology::DecimateOnly: head = &dec; break;
    case Topology::BiquadOnly:   head = &bq;  break;
    case Topology::Cascade:      head = &bq;  break;
    }

    Check(head->SetRate(48000), "SetRate accepted");

    Deliver(*head, data.interleaved, data.frames, mode);
}

static const char *TopoName(Topology t) {
    switch (t) {
    case Topology::DecimateOnly: return "decimate-only";
    case Topology::BiquadOnly:   return "biquad-only";
    case Topology::Cascade:      return "biquad->decimate";
    }
    return "?";
}

// ---------------------------------------------------------------------------
// White-box probes: the state words the transaction must protect are protected
// members of the real filter classes, exposed only by test-derived types.
// ---------------------------------------------------------------------------
class DecimateProbe : public AudioOutputFilterDecimate {
public:
    DecimateProbe(uint8_t taps, const int16_t *tap, int num, int den, AudioOutput *sink)
        : AudioOutputFilterDecimate(taps, tap, num, den, sink) {}
    int Idx() const { return idx; }
    int Err() const { return err; }
    int16_t HistL(int i) const { return hist[LEFTCHANNEL][i]; }
    int16_t HistR(int i) const { return hist[RIGHTCHANNEL][i]; }
};

class BiquadProbe : public AudioOutputFilterBiquad {
public:
    BiquadProbe(AudioOutput *sink)
        : AudioOutputFilterBiquad(bq_type_lowpass, 0.17f, 0.707f, 0.0f, sink) {}
    int64_t Lz1() const { return i_lz1; }
    int64_t Lz2() const { return i_lz2; }
    int64_t Rz1() const { return i_rz1; }
    int64_t Rz2() const { return i_rz2; }
};

static void AtomicRollbackChecks() {
    std::printf("\n-- atomic rollback white-box checks --\n");
    const int16_t coef4[] = {16384, 16384, 16384, 16384};  // sum Q16 == 1.0
    int16_t frame[2] = {1234, -2345};

    // --- Decimate alone: every input emits (num == den == 1), sink rejects
    //     the very first output call.  The whole state must look untouched.
    {
        ScriptedSink sink({1});
        DecimateProbe dec(4, coef4, 1, 1, &sink);
        const int savedIdx = dec.Idx();
        const int savedErr = dec.Err();
        std::vector<int16_t> savedHL(4), savedHR(4);
        for (int i = 0; i < 4; ++i) { savedHL[i] = dec.HistL(i); savedHR[i] = dec.HistR(i); }

        Check(!dec.ConsumeSample(frame), "decimate: rejected frame returns false");
        Check(sink.calls == 1 && sink.rejections == 1 && sink.left.empty(),
              "decimate: sink saw one rejected call and recorded nothing");
        Check(dec.Idx() == savedIdx && dec.Err() == savedErr,
              "decimate: ring index and error phase rolled back together");
        bool histOk = true;
        for (int i = 0; i < 4; ++i) {
            histOk = histOk && dec.HistL(i) == savedHL[i] && dec.HistR(i) == savedHR[i];
        }
        Check(histOk, "decimate: both left/right history rings rolled back");

        // Resend the identical frame once the sink has room: the result must
        // equal a fresh never-blocking decimator fed the same frame.
        sink.rejectAtCalls.clear();
        Check(dec.ConsumeSample(frame), "decimate: retry accepted");
        ScriptedSink refSink;
        AudioOutputFilterDecimate ref(4, coef4, 1, 1, &refSink);
        Check(ref.ConsumeSample(frame), "decimate reference accepted");
        Check(refSink.left.size() == 1 && sink.left.size() == 1 &&
              refSink.left[0] == sink.left[0] && refSink.right[0] == sink.right[0],
              "decimate: retried output equals non-blocking output");
        Check(dec.Idx() == 1 && dec.Err() == 0, "decimate: state committed after accepted retry");
    }

    // --- Biquad alone: sink rejects the first (and only) output per frame.
    //     The four IIR state words must remain at their initialized zero.
    {
        ScriptedSink sink({1});
        BiquadProbe bq(&sink);
        Check(bq.Lz1() == 0 && bq.Lz2() == 0 && bq.Rz1() == 0 && bq.Rz2() == 0,
              "biquad: four IIR states start at zero");
        Check(!bq.ConsumeSample(frame), "biquad: rejected frame returns false");
        Check(bq.Lz1() == 0 && bq.Lz2() == 0 && bq.Rz1() == 0 && bq.Rz2() == 0,
              "biquad: four IIR states rolled back after sink rejection");

        sink.rejectAtCalls.clear();
        Check(bq.ConsumeSample(frame), "biquad: retry accepted");
        ScriptedSink refSink;
        BiquadProbe refBq(&refSink);
        Check(refBq.ConsumeSample(frame), "biquad reference accepted");
        Check(refSink.left.size() == 1 && sink.left.size() == 1 &&
              refSink.left[0] == sink.left[0] && refSink.right[0] == sink.right[0],
              "biquad: retried output equals non-blocking output");
        Check(bq.Lz1() == refBq.Lz1() && bq.Lz2() == refBq.Lz2() &&
              bq.Rz1() == refBq.Rz1() && bq.Rz2() == refBq.Rz2(),
              "biquad: committed IIR states match a normal first sample");
    }

    // --- Full cascade: Biquad -> Decimate -> rejecting sink.  One rejection
    //     must roll back BOTH stages as a nested transaction.
    {
        ScriptedSink sink({1});
        DecimateProbe dec(4, coef4, 1, 1, &sink);
        BiquadProbe bq(&dec);
        Check(!bq.ConsumeSample(frame), "cascade: rejected frame propagates false");
        Check(dec.Idx() == 0 && dec.Err() == 0, "cascade: decimate phase/ring rolled back");
        bool decHistZero = true;
        for (int i = 0; i < 4; ++i) { decHistZero = decHistZero && dec.HistL(i) == 0 && dec.HistR(i) == 0; }
        Check(decHistZero, "cascade: decimate history rolled back");
        Check(bq.Lz1() == 0 && bq.Lz2() == 0 && bq.Rz1() == 0 && bq.Rz2() == 0,
              "cascade: biquad four IIR states rolled back");
        Check(sink.rejections == 1 && sink.left.empty(), "cascade: sink recorded no accepted frame");

        sink.rejectAtCalls.clear();
        Check(bq.ConsumeSample(frame), "cascade: retried frame accepted");

        ScriptedSink refSink;
        DecimateProbe refDec(4, coef4, 1, 1, &refSink);
        BiquadProbe refBq(&refDec);
        Check(refBq.ConsumeSample(frame), "cascade reference accepted");
        Check(refSink.left.size() == 1 && sink.left.size() == 1 &&
              refSink.left[0] == sink.left[0] && refSink.right[0] == sink.right[0],
              "cascade: retried stereo output equals non-blocking output");
        Check(dec.Idx() == refDec.Idx() && dec.Err() == refDec.Err() &&
              bq.Lz1() == refBq.Lz1() && bq.Lz2() == refBq.Lz2() &&
              bq.Rz1() == refBq.Rz1() && bq.Rz2() == refBq.Rz2(),
              "cascade: both stages' committed state matches the non-blocking run");
    }
}

// ---------------------------------------------------------------------------
// Original example scenario, kept verbatim in behaviour: 12 stereo frames
// through Biquad -> Decimate(3 taps, 2/3) -> a sink that refuses once, when
// it has accepted exactly 2 output frames (a one-shot "I2S full" latch).
// ---------------------------------------------------------------------------
struct LegacyOutput : AudioOutput {
    int frames = 0, left = 0, right = 0;
    bool refuse = false;
    bool refused = false;
    bool ConsumeSample(int16_t *pcm) override {
        if (refuse && frames == 2 && !refused) {
            refused = true;
            return false;
        }
        ++frames;
        left += pcm[0];
        right += pcm[1];
        return true;
    }
};

static LegacyOutput PlayLegacy(bool refuse) {
    LegacyOutput output;
    output.refuse = refuse;
    const int16_t taps[] = {16384, 8192, 4096};
    AudioOutputFilterDecimate filter(3, taps, 2, 3, &output);
    AudioOutputFilterBiquad upstream(bq_type_lowpass, 0.17f, 0.707f, 0, &filter);
    Check(upstream.SetRate(48000), "legacy: SetRate accepted");
    for (int i = 1; i <= 12; i++) {
        int16_t pcm[] = {int16_t(i * 16), int16_t(i * 32)};
        if (!upstream.ConsumeSample(pcm)) {
            Check(upstream.ConsumeSample(pcm), "legacy: the single upstream resend is accepted");
        }
    }
    return output;
}

static void LegacyScenario() {
    std::printf("\n-- preserved example/decimate.cpp scenario --\n");
    const LegacyOutput direct = PlayLegacy(false);
    const LegacyOutput retry = PlayLegacy(true);
    Check(direct.frames == 8 && direct.left > 0 && direct.right > direct.left,
          "legacy: non-blocking run produces 8 stereo frames with distinct L/R sums");
    Check(retry.refused && retry.left > 0 && retry.right > retry.left,
          "legacy: configured rejection actually fired");
    const bool equal = retry.frames == direct.frames && retry.left == direct.left && retry.right == direct.right;
    Check(equal, "legacy: one-shot reject + resend is bit-equal to the non-blocking run");
    std::printf("decimator frames_in=12 frames_out=%d sum_l=%d sum_r=%d replay_equal=%s\n",
                direct.frames, direct.left, direct.right, equal ? "yes" : "no");
}

// ---------------------------------------------------------------------------
// Main matrix
// ---------------------------------------------------------------------------
int main() {
    Dataset data = MakeDataset(128);
    int distinctFrames = 0;
    for (size_t i = 0; i < data.frames; ++i) {
        if (data.left[i] != data.right[i]) { ++distinctFrames; }
    }
    Check(distinctFrames == static_cast<int>(data.frames), "dataset: left and right differ on every frame");
    std::printf("host retry/decimation verification: %zu stereo input frames, L/R distinct on %d/%zu frames\n",
                data.frames, distinctFrames, data.frames);

    const std::vector<int> bigSchedule = {3, 4, 9, 16, 17, 18, 29, 40};
    const FIRConfig configs[] = {
        {"fir8  num=2 den=5 (ring wraps every 8 inputs)",  8,
         {4096, 8192, 12288, 16384, 16384, 12288, 8192, 4096}, 2, 5, bigSchedule},
        {"fir3  num=2 den=3 (original demo taps)",        3,
         {16384, 8192, 4096}, 2, 3, bigSchedule},
        {"fir16 num=3 den=7 (deep ring wraps)",           16,
         {1024, 2048, 3072, 4096, 5120, 6144, 7168, 8192,
          8192, 7168, 6144, 5120, 4096, 3072, 2048, 1024}, 3, 7, bigSchedule},
        {"fir4  num=1 den=1 (reject exactly at wrap)",    4,
         {16384, 16384, 16384, 16384}, 1, 1, {5, 12, 13}},
    };
    const Topology topos[] = {Topology::DecimateOnly, Topology::BiquadOnly, Topology::Cascade};
    const Mode modes[] = {Mode::Frame, Mode::Chunk2, Mode::Chunk3, Mode::Chunk5,
                          Mode::Chunk8, Mode::Chunk13, Mode::Chunk32};

    for (const FIRConfig &cfg : configs) {
        for (Topology topo : topos) {
            const int failuresBefore = g_failures;
            // Non-blocking oracle for this topology/config.
            ScriptedSink refSink;
            RunTopology(topo, cfg, refSink, data, Mode::Frame);

            const int expectedHertz = (topo == Topology::BiquadOnly)
                                          ? 48000
                                          : (48000 * cfg.den) / cfg.num;
            Check(refSink.lastHertz == expectedHertz,
                  std::string("SetRate ratio preserved: ") + TopoName(topo) + " / " + cfg.name +
                  " sink hertz=" + std::to_string(refSink.lastHertz) +
                  " expected=" + std::to_string(expectedHertz));

            int comparisonsPassed = 0;
            int comparisonsTotal = 0;
            for (Mode mode : modes) {
                // Chunked delivery without any rejection must itself match the
                // framewise oracle (exercises the default batch loop).
                if (mode != Mode::Frame) {
                    ++comparisonsTotal;
                    ScriptedSink cleanSink;
                    RunTopology(topo, cfg, cleanSink, data, mode);
                    std::string detail;
                    if (SameCapture(refSink, cleanSink, detail)) {
                        ++comparisonsPassed;
                    } else {
                        Check(false, std::string("no-block chunk ") + ModeName(mode) + " " +
                                         TopoName(topo) + " / " + cfg.name + ": " + detail);
                    }
                }

                // Scripted-rejection run with resend; must equal the oracle.
                ++comparisonsTotal;
                ScriptedSink blockedSink(cfg.rejectCalls);
                RunTopology(topo, cfg, blockedSink, data, mode);
                std::string detail;
                if (SameCapture(refSink, blockedSink, detail)) {
                    ++comparisonsPassed;
                } else {
                    Check(false, std::string("retry ") + ModeName(mode) + " " + TopoName(topo) +
                                     " / " + cfg.name + ": " + detail);
                }
                Check(blockedSink.rejections == static_cast<int>(cfg.rejectCalls.size()),
                      std::string("schedule fully exercised (") + std::to_string(blockedSink.rejections) +
                          "/" + std::to_string(cfg.rejectCalls.size()) + " refusals) for " +
                          ModeName(mode) + " " + TopoName(topo) + " / " + cfg.name);
            }
            const bool scenarioOk = g_failures == failuresBefore && comparisonsPassed == comparisonsTotal;
            std::printf("[%s] %-16s %-42s oracle_out=%3zu capture_compare=%d/%d refusals/call-schedule=%zu\n",
                        scenarioOk ? "PASS" : "FAIL", TopoName(topo), cfg.name,
                        refSink.left.size(), comparisonsPassed, comparisonsTotal,
                        cfg.rejectCalls.size());
        }
    }

    AtomicRollbackChecks();
    LegacyScenario();

    std::printf("\nchecks=%d failures=%d\n", g_checks, g_failures);
    if (g_failures == 0) {
        std::printf("ALL HOST RETRY/DECIMATION TESTS PASSED\n");
        return 0;
    }
    std::printf("HOST RETRY/DECIMATION TESTS FAILED\n");
    return 1;
}
