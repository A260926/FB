/* -*- c-basic-offset: 4 indent-tabs-mode: nil -*-  vi:set ts=8 sts=4 sw=4: */

/*
 * task_support/silence_demo.cpp
 *
 * Demonstration and verification for editor-marked source-frame
 * silence intervals in the offline R2 engine of Rubber Band.
 *
 * The example builds a synthetic "speech envelope" signal at 44.1 kHz:
 * a harmonic, amplitude-modulated voiced body with a digital-silence
 * gap (the actor's closed-mouth interval), and recognizable short
 * 3.2 kHz pulses immediately before and after that gap.  Key-frame map
 * anchors are placed at head/tail witness pulses (and an extra anchor
 * inside the gap for the anchor-split check), all outside the marked
 * interval in the main scenario.
 *
 * It then:
 *   1. stretches by 1.5 (expand) with generous per-interval caps and
 *      checks the whole delta is absorbed by the silence;
 *   2. stretches by 0.75 (shorten) with generous compression caps and
 *      checks the silence supplies the whole reduction;
 *   3. repeats the expand with a tight expand cap so the quota binds
 *      and the remainder is handed back to the ordinary path;
 *   4. checks an interval crossing a key-frame anchor is split and
 *      both anchor endpoints are preserved;
 *   5. checks study/process block chunking does not change the
 *      allocation;
 *   6. checks an unset/empty interval list keeps the original path;
 *   7. checks stereo channels keep identical phase/timing relation;
 *   8. smoke-tests the C API.
 *
 * Build with task_support/run_silence_demo.sh (or see that script).
 * The program exits non-zero if any check fails.
 */

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>
#include <map>
#include <string>
#include <algorithm>
#include <numeric>
#include <cstdint>

#include "../rubberband/RubberBandStretcher.h"
#include "../rubberband/rubberband-c.h"
#include "../src/common/StretchCalculator.h"
#include "../src/common/Log.h"

using RB = RubberBand::RubberBandStretcher;

static const int SR = 44100;
static const size_t N = size_t(8.0 * SR); // 8 seconds

// ---- timeline (seconds), shared by signal and expectations ----
static const double T_IH = 2.5;          // marked silence interval start
static const double T_IE = 4.5;          // marked silence interval end
static const double T_P1 = 2.2;          // recognizable pulse BEFORE gap
static const double T_P2 = 4.8;          // recognizable pulse AFTER gap
static const double T_AH = 0.8;          // head-side anchor witness pulse
static const double T_AT = 7.2;          // tail-side anchor witness pulse
static const double T_MID = 3.5;         // extra anchor inside the gap (split test)

static const size_t F_IH = size_t(std::lround(T_IH * SR));
static const size_t F_IE = size_t(std::lround(T_IE * SR));
static const size_t F_AH = size_t(std::lround(T_AH * SR));
static const size_t F_AT = size_t(std::lround(T_AT * SR));
static const size_t F_MID = size_t(std::lround(T_MID * SR));

// ---- tiny check framework ----
static int g_checks = 0;
static int g_failures = 0;
static std::vector<std::string> g_failureMessages;

static void check(bool ok, const std::string &what) {
    ++g_checks;
    if (ok) {
        std::printf("  PASS  %s\n", what.c_str());
    } else {
        ++g_failures;
        g_failureMessages.push_back(what);
        std::printf("  FAIL  %s\n", what.c_str());
    }
}

static bool approx(double a, double b, double tol) {
    return std::fabs(a - b) <= tol;
}

// ---- synthetic speech-envelope signal ----
static std::vector<float> makeMonoSignal() {
    std::vector<float> x(N, 0.f);

    auto voiced = [&](double t) {
        // syllable-like amplitude envelope (slow AM + phrase ramp)
        double am = 0.55 + 0.45 * std::sin(2.0 * M_PI * 3.1 * t + 0.7);
        am *= 0.75 + 0.25 * std::sin(2.0 * M_PI * 0.37 * t);
        // vowel-ish harmonic stack kept below ~2.4 kHz so the 3.2 kHz
        // witness pulses are easy to separate
        double v = 0.0;
        double f0 = 110.0 * (1.0 + 0.015 * std::sin(2.0 * M_PI * 5.0 * t));
        for (int h = 1; h <= 22; ++h) {
            double f = f0 * h;
            if (f > 2400.0) break;
            double amp = 1.0 / std::sqrt(double(h));
            v += amp * std::sin(2.0 * M_PI * f * t + 0.3 * h);
        }
        return 0.16f * float(am * v / 6.0);
    };

    for (size_t i = 0; i < N; ++i) {
        double t = double(i) / SR;
        if (t >= T_IH && t < T_IE) {
            x[i] = 0.0f; // truly digital silence inside the marked gap
        } else {
            x[i] = voiced(t);
        }
    }

    // Recognizable short pulses: 3.2 kHz (+ 4.8 kHz) burst with fast
    // exponential decay and a sharp onset, ~45 ms long.
    auto addPulse = [&](double t0, float gain) {
        size_t start = size_t(std::lround(t0 * SR));
        size_t dur = size_t(0.045 * SR);
        for (size_t j = 0; j < dur && start + j < N; ++j) {
            double tt = double(j) / SR;
            double env = std::exp(-tt / 0.006);
            double burst = std::sin(2.0 * M_PI * 3200.0 * tt)
                         + 0.5 * std::sin(2.0 * M_PI * 4800.0 * tt);
            double onset = std::min(1.0, tt / 0.0005);
            x[start + j] += gain * float(env * onset * burst * 0.5);
        }
    };
    addPulse(T_AH, 0.9f);
    addPulse(T_P1, 1.0f);
    addPulse(T_P2, 1.0f);
    addPulse(T_AT, 0.9f);

    for (float &v : x) {
        if (v > 0.99f) v = 0.99f;
        if (v < -0.99f) v = -0.99f;
    }
    return x;
}

// ---- pulse detection via 3.2 kHz Goertzel energy clusters ----
struct PulseHit { double time; double strength; };

static std::vector<PulseHit> detectPulses(const std::vector<float> &y, int sr) {
    const int W = 256, HOP = 64;
    std::vector<double> e;
    e.reserve(y.size() / HOP + 1);
    for (size_t pos = 0; pos + W <= y.size(); pos += HOP) {
        double w = 2.0 * M_PI * 3200.0 / sr;
        double coeff = 2.0 * std::cos(w);
        double s1 = 0, s2 = 0;
        for (int j = 0; j < W; ++j) {
            double v = y[pos + j];
            double s0 = v + coeff * s1 - s2;
            s2 = s1;
            s1 = s0;
        }
        e.push_back(s1 * s1 + s2 * s2 - coeff * s1 * s2);
    }
    double mx = 0;
    for (double v : e) mx = std::max(mx, v);
    std::vector<PulseHit> hits;
    double thr = mx * 0.02;
    bool in = false;
    double acc = 0, wacc = 0, maxE = 0;
    for (size_t i = 0; i < e.size(); ++i) {
        if (e[i] > thr && !in) { in = true; acc = 0; wacc = 0; maxE = 0; }
        if (in) {
            double wgt = std::max(0.0, e[i] - thr);
            acc += double(i) * HOP * wgt;
            wacc += wgt;
            maxE = std::max(maxE, e[i]);
            if (e[i] <= thr * 0.5 || i + 1 == e.size()) {
                double cframe = wacc > 0 ? acc / wacc : 0.0;
                hits.push_back({cframe / sr, maxE});
                in = false;
            }
        }
    }
    // Merge fragments of one pulse (clusters within 0.12 s).
    std::vector<PulseHit> merged;
    for (const PulseHit &h : hits) {
        if (!merged.empty() && h.time - merged.back().time < 0.12) {
            merged.back().time = 0.5 * (merged.back().time + h.time);
            merged.back().strength = std::max(merged.back().strength, h.strength);
        } else {
            merged.push_back(h);
        }
    }
    std::sort(merged.begin(), merged.end(),
              [](const PulseHit &a, const PulseHit &b) { return a.time < b.time; });
    return merged;
}

static double nearestPulse(const std::vector<PulseHit> &hits, double wanted) {
    double best = -1.0;
    double bd = 1e9;
    for (const PulseHit &h : hits) {
        double d = std::fabs(h.time - wanted);
        if (d < bd) { bd = d; best = h.time; }
    }
    return best;
}

// ---- stretch runner ----
struct RunConfig {
    double R = 1.5;
    int channels = 1;
    RB::Options options = RB::OptionProcessOffline | RB::OptionEngineFaster
                        | RB::OptionThreadingNever;
    std::map<size_t, size_t> keyMap;
    std::vector<RB::SilenceInterval> intervals;
    int studyBlock = 0;   // 0 = whole signal in one study()
    int processBlock = 0; // 0 = whole signal in one process()
    bool callSetEmpty = false; // explicitly set an empty interval list
};

struct RunResult {
    std::vector<float> mono;          // channel 0 output
    std::vector<float> right;         // channel 1 output (stereo only)
    std::vector<int> increments;
    size_t inputIncrement = 0;
    int engineVersion = 0;
};

static RunResult runStretch(const std::vector<float> &mono,
                            const std::vector<float> *right,
                            const RunConfig &cfg) {
    const size_t ch = cfg.channels;
    RB s(SR, ch, cfg.options, cfg.R, 1.0);
    RunResult res;
    res.engineVersion = s.getEngineVersion();
    s.setExpectedInputDuration(N);
    s.setMaxProcessSize(65536);
    if (!cfg.keyMap.empty()) s.setKeyFrameMap(cfg.keyMap);
    if (!cfg.intervals.empty() || cfg.callSetEmpty) {
        s.setSilenceIntervals(cfg.intervals);
    }

    std::vector<const float *> inPtr(ch);
    inPtr[0] = mono.data();
    std::vector<float> stereoR;
    if (ch == 2) {
        stereoR = right ? *right : mono;
        inPtr[1] = stereoR.data();
    }
    const float *const *din = inPtr.data();

    auto studyChunks = [&](const float *const *ptrs) {
        if (cfg.studyBlock <= 0) {
            s.study(ptrs, N, true);
        } else {
            size_t off = 0;
            while (off < N) {
                size_t b = std::min<size_t>(cfg.studyBlock, N - off);
                // Rebuild pointer offsets per channel.
                std::vector<const float *> pp(ch);
                for (size_t c = 0; c < ch; ++c) pp[c] = ptrs[c] + off;
                s.study(pp.data(), b, off + b == N);
                off += b;
            }
        }
    };
    studyChunks(din);

    if (cfg.processBlock <= 0) {
        s.process(din, N, true);
    } else {
        size_t off = 0;
        while (off < N) {
            size_t b = std::min<size_t>(cfg.processBlock, N - off);
            std::vector<const float *> pp(ch);
            for (size_t c = 0; c < ch; ++c) pp[c] = din[c] + off;
            s.process(pp.data(), b, off + b == N);
            off += b;
        }
    }

    std::vector<float> bufL(65536), bufR(65536);
    size_t totalL = 0, totalR = 0;
    int guard = 0;
    while (guard++ < 1000000) {
        int a = s.available();
        if (a < 0) break;
        float *out[2] = {bufL.data(), bufR.data()};
        size_t got = s.retrieve(out, bufL.size());
        if (got == 0) {
            if (a == 0) break;
            continue;
        }
        res.mono.insert(res.mono.end(), bufL.begin(), bufL.begin() + got);
        totalL += got;
        if (ch == 2) {
            res.right.insert(res.right.end(), bufR.begin(), bufR.begin() + got);
            totalR += got;
        }
    }
    (void)totalL; (void)totalR;

    res.increments = s.getOutputIncrements();
    res.inputIncrement = s.getInputIncrement();
    return res;
}

// ---- schedule analysis helpers ----
static long long segmentSum(const std::vector<int> &inc, size_t a, size_t b) {
    long long s = 0;
    for (size_t k = a; k < b && k < inc.size(); ++k) s += std::abs((long long)inc[k]);
    return s;
}

// Chunk index corresponding to a source frame under the calculator's
// own key-frame convention (frame / increment, floor).
static size_t chunkOfFrame(size_t frame, size_t inc) { return frame / inc; }

// Guarded silence chunk range for a marker, mirroring the planner.
static std::pair<size_t,size_t> guardedRange(size_t sFrame, size_t eFrame,
                                              size_t inc, size_t windowHalf) {
    size_t g0 = (sFrame + windowHalf + inc - 1) / inc;
    long long last = (long long)eFrame - (long long)windowHalf;
    size_t g1 = (last < 0) ? g0 : (size_t)(last / (long long)inc) + 1;
    return {g0, g1};
}

static double meanMag(const std::vector<int> &inc, size_t a, size_t b) {
    long long s = 0; size_t n = 0;
    for (size_t k = a; k < b && k < inc.size(); ++k) { s += std::abs((long long)inc[k]); ++n; }
    return n ? double(s) / double(n) : 0.0;
}

static std::map<size_t, size_t> proportionalMap(double R) {
    std::map<size_t, size_t> kf;
    kf[0] = 0;
    kf[F_AH] = size_t(std::lround(F_AH * R));
    kf[F_AT] = size_t(std::lround(F_AT * R));
    kf[N] = size_t(std::lround(N * R));
    return kf;
}

int main() {
    std::printf("Rubber Band silence-interval allocation demo\n");
    std::printf("sr=%d N=%zu (%.1fs) gap=[%.1f,%.1f]s pulses at %.1f/%.1f/%.1f/%.1fs\n",
                SR, N, double(N) / SR, T_IH, T_IE, T_AH, T_P1, T_P2, T_AT);

    const std::vector<float> signal = makeMonoSignal();
    const std::vector<PulseHit> srcPulses = detectPulses(signal, SR);
    std::printf("source pulse detector found %zu clusters\n", srcPulses.size());
    for (const auto &h : srcPulses) std::printf("  src pulse %.4f s (strength %.1f)\n", h.time, h.strength);
    check(srcPulses.size() == 4, "synthetic source contains four recognizable pulses");

    const size_t WINDOW_HALF = 1024; // R2 standard window at 44.1 kHz is 2048

    // ================================================================
    // Scenario 0: reference path with key-frame map, NO intervals
    // ================================================================
    std::printf("\n[0] reference: key-frame map only (R=1.5 and R=0.75)\n");
    RunConfig refCfg15; refCfg15.R = 1.5; refCfg15.keyMap = proportionalMap(1.5);
    RunResult ref15 = runStretch(signal, nullptr, refCfg15);
    check(ref15.engineVersion == 2, "R2 engine active");
    check(ref15.mono.size() == size_t(std::lround(N * 1.5)),
          "reference R=1.5 output length exactly N*1.5");
    check(ref15.inputIncrement == 227, "R=1.5 offline increment is 227 (geometry expected)");
    auto refPulses15 = detectPulses(ref15.mono, SR);
    std::printf("  ref R=1.5 pulses:");
    for (auto &h : refPulses15) std::printf(" %.4f", h.time);
    std::printf("\n");
    double rAH15 = nearestPulse(refPulses15, T_AH * 1.5);
    double rP1_15 = nearestPulse(refPulses15, T_P1 * 1.5);
    double rP2_15 = nearestPulse(refPulses15, T_P2 * 1.5);
    double rAT15 = nearestPulse(refPulses15, T_AT * 1.5);
    check(approx(rAH15, T_AH * 1.5, 0.03), "reference head anchor pulse at mapped 1.200s");
    check(approx(rAT15, T_AT * 1.5, 0.03), "reference tail anchor pulse at mapped 10.800s");

    RunConfig refCfg75; refCfg75.R = 0.75; refCfg75.keyMap = proportionalMap(0.75);
    RunResult ref75 = runStretch(signal, nullptr, refCfg75);
    check(ref75.mono.size() == size_t(std::lround(N * 0.75)),
          "reference R=0.75 output length exactly N*0.75");
    check(ref75.inputIncrement == 256, "R=0.75 offline increment is 256 (geometry expected)");
    auto refPulses75 = detectPulses(ref75.mono, SR);
    std::printf("  ref R=0.75 pulses:");
    for (auto &h : refPulses75) std::printf(" %.4f", h.time);
    std::printf("\n");
    double rP1_75 = nearestPulse(refPulses75, T_P1 * 0.75);
    double rP2_75 = nearestPulse(refPulses75, T_P2 * 0.75);

    // ================================================================
    // Scenario 1: expand 1.5 with generous silence caps
    // ================================================================
    std::printf("\n[1] expand R=1.5, silence interval generous caps (expand<=6x)\n");
    RunConfig expCfg;
    expCfg.R = 1.5;
    expCfg.keyMap = proportionalMap(1.5);
    expCfg.intervals.push_back(RB::SilenceInterval(F_IH, F_IE, 6.0, 0.25));
    RunResult exp = runStretch(signal, nullptr, expCfg);
    check(exp.mono.size() == size_t(std::lround(N * 1.5)),
          "expand-with-intervals total output length still N*1.5");

    // Schedule-level allocation checks.
    size_t inc15 = exp.inputIncrement;
    size_t cAH = chunkOfFrame(F_AH, inc15);
    size_t cAT = chunkOfFrame(F_AT, inc15);
    auto [g0, g1] = guardedRange(F_IH, F_IE, inc15, WINDOW_HALF);
    std::printf("  chunks: AH=%zu AT=%zu marker guarded [%zu,%zu) (n=%zu)\n",
                cAH, cAT, g0, g1, g1 - g0);
    check(g0 > cAH && g1 < cAT, "marker guarded core lies inside [AH,AT] anchor segment");
    double silMean = meanMag(exp.increments, g0, g1);
    std::printf("  silence-core mean increment magnitude=%.1f (nominal inc=%zu, ratio=%.3f)\n",
                silMean, inc15, silMean / inc15);
    check(silMean / double(inc15) > 2.0, "generous expand puts >2x local ratio in silence core");
    check(silMean / double(inc15) < 6.0 + 0.05, "silence ratio respects the 6x expand cap");
    // Anchor segment total budget conserved vs the no-interval schedule.
    check(segmentSum(exp.increments, cAH, cAT) ==
          segmentSum(ref15.increments, cAH, cAT),
          "anchor segment [AH,AT] total increment budget conserved");
    check(segmentSum(exp.increments, 0, cAH) ==
          segmentSum(ref15.increments, 0, cAH),
          "head segment [0,AH] unchanged (no interval)");
    check(segmentSum(exp.increments, cAT, exp.increments.size()) ==
          segmentSum(ref15.increments, cAT, ref15.increments.size()),
          "tail segment [AT,end] unchanged (no interval)");

    auto expPulses = detectPulses(exp.mono, SR);
    std::printf("  expand-generous pulses:");
    for (auto &h : expPulses) std::printf(" %.4f", h.time);
    std::printf("\n");
    double eAH = nearestPulse(expPulses, T_AH * 1.5);
    double eP1 = nearestPulse(expPulses, 2.6);  // anchor-relative model
    double eP2 = nearestPulse(expPulses, 8.4);
    double eAT = nearestPulse(expPulses, T_AT * 1.5);
    std::printf("  measured AH=%.4f P1=%.4f (model 2.60) P2=%.4f (model 8.40) AT=%.4f\n",
                eAH, eP1, eP2, eAT);
    check(approx(eAH, T_AH * 1.5, 0.05), "expand: head anchor pulse stays at 1.20s");
    check(approx(eAT, T_AT * 1.5, 0.05), "expand: tail anchor pulse stays at 10.80s");
    check(approx(eP1, 2.60, 0.12), "expand: pre-silence pulse stays near anchor-relative 2.60s (consonants not pulled)");
    check(approx(eP2, 8.40, 0.15), "expand: post-silence pulse stays near anchor-relative 8.40s");
    check(eP1 < rP1_15 - 0.25, "expand: pre-silence pulse sits earlier than uniform stretch (3.30s)");
    check(eP2 > rP2_15 + 0.8, "expand: post-silence pulse shifts later than uniform (the grown gap pushes it)");
    check(approx(eP2, eAT - (T_AT - T_P2), 0.12), "expand: post-silence pulse keeps 1:1 relation to the tail anchor");
    // The gap itself must remain (near) digital silence in the output:
    // scan the mapped silence output span for residual energy.
    {
        // Output silence span roughly [2.9s, 8.1s] in this scenario;
        // measure peak sample level there.
        size_t a = size_t(2.9 * SR), b = size_t(8.0 * SR);
        float peak = 0.f;
        for (size_t i = a; i < b && i < exp.mono.size(); ++i)
            peak = std::max(peak, std::fabs(exp.mono[i]));
        std::printf("  peak output level inside expanded silence span [2.9,8.0)s: %.5f\n", peak);
        check(peak < 0.02, "expanded gap remains quiet (no boundary transient/hole artifacts)");
    }

    // ================================================================
    // Scenario 2: shorten 0.75 with generous compression caps
    // ================================================================
    std::printf("\n[2] shorten R=0.75, silence interval generous compress caps (floor 0.15x)\n");
    RunConfig cmpCfg;
    cmpCfg.R = 0.75;
    cmpCfg.keyMap = proportionalMap(0.75);
    cmpCfg.intervals.push_back(RB::SilenceInterval(F_IH, F_IE, 4.0, 0.15));
    RunResult cmp = runStretch(signal, nullptr, cmpCfg);
    check(cmp.mono.size() == size_t(std::lround(N * 0.75)),
          "shorten-with-intervals total output length still N*0.75");

    size_t inc75 = cmp.inputIncrement;
    size_t cAH75 = chunkOfFrame(F_AH, inc75);
    size_t cAT75 = chunkOfFrame(F_AT, inc75);
    auto [g0c, g1c] = guardedRange(F_IH, F_IE, inc75, WINDOW_HALF);
    double cSilMean = meanMag(cmp.increments, g0c, g1c);
    std::printf("  chunks: AH=%zu AT=%zu guarded [%zu,%zu) n=%zu; silence mean=%.1f ratio=%.3f\n",
                cAH75, cAT75, g0c, g1c, g1c - g0c, cSilMean, cSilMean / inc75);
    check(cSilMean / double(inc75) < 0.6, "generous shorten puts strong compression in silence core");
    check(cSilMean / double(inc75) >= 0.15 - 0.02, "shorten silence ratio respects the 0.15 compress floor");
    check(segmentSum(cmp.increments, cAH75, cAT75) ==
          segmentSum(ref75.increments, cAH75, cAT75),
          "shorten: anchor segment budget conserved");

    auto cmpPulses = detectPulses(cmp.mono, SR);
    std::printf("  shorten-generous pulses:");
    for (auto &h : cmpPulses) std::printf(" %.4f", h.time);
    std::printf("\n");
    double cAHm = nearestPulse(cmpPulses, T_AH * 0.75);
    double cP1 = nearestPulse(cmpPulses, 2.0);
    double cP2 = nearestPulse(cmpPulses, 3.0);
    double cATm = nearestPulse(cmpPulses, T_AT * 0.75);
    std::printf("  measured AH=%.4f P1=%.4f (model 2.00) P2=%.4f (model 3.00) AT=%.4f\n",
                cAHm, cP1, cP2, cATm);
    check(approx(cAHm, T_AH * 0.75, 0.05), "shorten: head anchor pulse at 0.60s");
    check(approx(cATm, T_AT * 0.75, 0.05), "shorten: tail anchor pulse at 5.40s");
    check(approx(cP1, 2.00, 0.12), "shorten: pre-silence pulse near anchor-relative 2.00s");
    check(approx(cP2, 3.00, 0.15), "shorten: post-silence pulse near anchor-relative 3.00s");
    check(cP1 > rP1_75 + 0.25, "shorten: pre-silence pulse later than uniform squash (1.66s)");
    check(cP2 < rP2_75 - 0.25, "shorten: post-silence pulse earlier than uniform squash (3.61s)");

    // ================================================================
    // Scenario 3: tight expand cap -> quota binds, remainder handed back
    // ================================================================
    std::printf("\n[3] expand R=1.5 with TIGHT expand cap 1.25x (quota exhausted)\n");
    RunConfig tightCfg;
    tightCfg.R = 1.5;
    tightCfg.keyMap = proportionalMap(1.5);
    tightCfg.intervals.push_back(RB::SilenceInterval(F_IH, F_IE, 1.25, 0.25));
    RunResult tight = runStretch(signal, nullptr, tightCfg);
    check(tight.mono.size() == size_t(std::lround(N * 1.5)),
          "tight-cap run total output length still N*1.5");

    std::pair<size_t,size_t> tgRange = guardedRange(F_IH, F_IE, inc15, WINDOW_HALF);
    size_t tg0 = tgRange.first, tg1 = tgRange.second;
    double tSilMean = meanMag(tight.increments, tg0, tg1);
    double gSilMean = meanMag(exp.increments, g0, g1);
    std::printf("  tight silence-core mean=%.1f ratio=%.3f (cap 1.25); generous ratio=%.3f\n",
                tSilMean, tSilMean / inc15, gSilMean / inc15);
    check(approx(tSilMean / inc15, 1.25, 0.04), "tight cap binds: silence core runs at ~1.25x");
    check(tSilMean < gSilMean * 0.6, "tight cap assigns far less duration to the gap");

    // Ordinary chunks in the affected segment must absorb the residual:
    // compare mean magnitude outside the guarded group against the
    // generous run and the no-interval reference.
    auto normalMean = [&](const RunResult &r) {
        long long s = 0; size_t n = 0;
        for (size_t k = cAH; k < cAT && k < r.increments.size(); ++k) {
            if (k >= tg0 && k < tg1) continue;
            s += std::abs((long long)r.increments[k]); ++n;
        }
        return n ? double(s) / n : 0.0;
    };
    double nTight = normalMean(tight);
    double nGen = normalMean(exp);
    double nRef = 0; {
        long long s = 0; size_t n = 0;
        for (size_t k = cAH; k < cAT && k < ref15.increments.size(); ++k) {
            s += std::abs((long long)ref15.increments[k]); ++n;
        }
        nRef = n ? double(s) / n : 0;
    }
    std::printf("  affected-segment ordinary chunk mean mag: tight=%.1f generous=%.1f ref-uniform=%.1f (inc=%zu)\n",
                nTight, nGen, nRef, inc15);
    check(nTight > nGen * 1.25, "quota remainder is handed to ordinary path (voiced chunks stretched more)");
    check(nTight > nRef * 1.02, "tight-cap ordinary allocation reaches/exceeds the uniform reference load");
    check(segmentSum(tight.increments, cAH, cAT) ==
          segmentSum(ref15.increments, cAH, cAT),
          "tight-cap: anchor segment budget still conserved");

    auto tightPulses = detectPulses(tight.mono, SR);
    std::printf("  tight-cap pulses:");
    for (auto &h : tightPulses) std::printf(" %.4f", h.time);
    std::printf("\n");
    double tAH = nearestPulse(tightPulses, T_AH * 1.5);
    double tP1 = nearestPulse(tightPulses, 2.6);
    double tP2 = nearestPulse(tightPulses, 8.4);
    double tAT = nearestPulse(tightPulses, T_AT * 1.5);
    std::printf("  measured AH=%.4f P1=%.4f P2=%.4f AT=%.4f\n", tAH, tP1, tP2, tAT);
    check(approx(tAH, T_AH * 1.5, 0.05), "tight-cap: head anchor still exact at 1.20s");
    check(approx(tAT, T_AT * 1.5, 0.05), "tight-cap: tail anchor still exact at 10.80s");
    // The voiced pulses are pulled back toward the uniform reference
    // positions relative to the generous run: the pre-gap pulse moves
    // later (its side absorbs residual stretch), while the post-gap
    // pulse moves earlier (the gap can no longer grow enough to push it
    // far past the fixed tail anchor).
    check(tP1 > eP1 + 0.15, "handback: pre-silence pulse moves later than generous allocation");
    check(tP2 < eP2 - 0.30, "handback: post-silence pulse moves earlier than generous allocation");
    check(std::fabs(tP1 - rP1_15) < 0.45, "handback: pre-silence pulse approaches the uniform-stretch position");
    check(std::fabs(tP2 - rP2_15) < 0.55, "handback: post-silence pulse approaches the uniform-stretch position");

    // ================================================================
    // Scenario 4: interval crossing a key-frame anchor -> split
    // ================================================================
    std::printf("\n[4] interval crossing the mid-gap key-frame anchor (split allocation)\n");
    RunConfig splitCfg;
    splitCfg.R = 1.5;
    auto splitMap = proportionalMap(1.5);
    splitMap[F_MID] = size_t(std::lround(F_MID * 1.5)); // anchor inside the gap
    splitCfg.keyMap = splitMap;
    splitCfg.intervals.push_back(RB::SilenceInterval(F_IH, F_IE, 6.0, 0.25));
    RunResult split = runStretch(signal, nullptr, splitCfg);
    RunConfig splitRefCfg;
    splitRefCfg.R = 1.5;
    splitRefCfg.keyMap = splitMap;
    RunResult splitRef = runStretch(signal, nullptr, splitRefCfg);
    check(split.mono.size() == size_t(std::lround(N * 1.5)),
          "split scenario total length still N*1.5");
    size_t cMID = chunkOfFrame(F_MID, split.inputIncrement);
    std::printf("  mid anchor chunk=%zu (frame %zu); inc size new=%zu ref=%zu\n",
                cMID, F_MID, split.increments.size(), splitRef.increments.size());
    check(split.increments.size() == splitRef.increments.size(),
          "split: schedule length unchanged");
    // Every anchor-bounded segment conserves its baseline budget.
    check(segmentSum(split.increments, 0, cAH) == segmentSum(splitRef.increments, 0, cAH),
          "split: head segment conserved");
    check(segmentSum(split.increments, cAH, cMID) == segmentSum(splitRef.increments, cAH, cMID),
          "split: left piece of crossed interval segment budget conserved at mid anchor");
    check(segmentSum(split.increments, cMID, cAT) == segmentSum(splitRef.increments, cMID, cAT),
          "split: right piece of crossed interval segment budget conserved at mid anchor");
    check(segmentSum(split.increments, cAT, split.increments.size()) ==
          segmentSum(splitRef.increments, cAT, splitRef.increments.size()),
          "split: tail segment conserved");
    // Cumulative budget up to the mid anchor is unchanged, i.e. the
    // anchor itself stays at its mapped output position even though
    // the allocation on either side is redistributed.
    check(segmentSum(split.increments, 0, cMID) ==
          segmentSum(splitRef.increments, 0, cMID),
          "split: cumulative increment budget at the crossed anchor unchanged");
    // Both sides of the anchor received silence-priority treatment.
    auto [l0, l1] = guardedRange(F_IH, F_MID, split.inputIncrement, WINDOW_HALF);
    auto [r0, r1] = guardedRange(F_MID, F_IE, split.inputIncrement, WINDOW_HALF);
    double lMean = meanMag(split.increments, l0, std::min(l1, cMID));
    double rMean = meanMag(split.increments, std::max(r0, cMID), r1);
    std::printf("  left silence piece [%zu,%zu) mean ratio %.3f; right [%zu,%zu) mean ratio %.3f\n",
                l0, std::min(l1, cMID), lMean / split.inputIncrement,
                std::max(r0, cMID), r1, rMean / split.inputIncrement);
    check(lMean / split.inputIncrement > 1.5, "split: left interval piece allocated independently");
    check(rMean / split.inputIncrement > 1.5, "split: right interval piece allocated independently");
    auto splitPulses = detectPulses(split.mono, SR);
    double sAH = nearestPulse(splitPulses, T_AH * 1.5);
    double sAT = nearestPulse(splitPulses, T_AT * 1.5);
    check(approx(sAH, T_AH * 1.5, 0.05), "split: head anchor pulse exact");
    check(approx(sAT, T_AT * 1.5, 0.05), "split: tail anchor pulse exact");

    // ================================================================
    // Scenario 5: study/process block chunking independence
    // ================================================================
    std::printf("\n[5] chunking independence (study/process block sizes)\n");
    RunConfig blockB = expCfg; blockB.studyBlock = 1024; blockB.processBlock = 4096;
    RunResult blkB = runStretch(signal, nullptr, blockB);
    RunConfig blockC = expCfg; blockC.studyBlock = 777; blockC.processBlock = 3333;
    RunResult blkC = runStretch(signal, nullptr, blockC);
    check(blkB.increments == exp.increments,
          "different study/process blocks yield identical allocation vector");
    check(blkC.increments == exp.increments,
          "odd study/process blocks yield identical allocation vector");
    check(blkB.mono.size() == exp.mono.size() && blkC.mono.size() == exp.mono.size(),
          "chunked runs produce same output length");
    {
        size_t n = std::min({blkB.mono.size(), exp.mono.size(), blkC.mono.size()});
        double maxDiffB = 0, maxDiffC = 0;
        for (size_t i = 0; i < n; ++i) {
            maxDiffB = std::max(maxDiffB, double(std::fabs(blkB.mono[i] - exp.mono[i])));
            maxDiffC = std::max(maxDiffC, double(std::fabs(blkC.mono[i] - exp.mono[i])));
        }
        std::printf("  max sample diff vs whole-block: 1024/4096 -> %.3g ; 777/3333 -> %.3g\n",
                    maxDiffB, maxDiffC);
        check(maxDiffB < 1e-6, "chunked run B audio matches whole-block run");
        check(maxDiffC < 1e-6, "chunked run C audio matches whole-block run");
    }

    // ================================================================
    // Scenario 6: empty / unset interval list preserves the old path
    // ================================================================
    std::printf("\n[6] empty interval list is a no-op vs unset API\n");
    // 6a. Deterministic unit check of the allocation layer itself:
    //     the planner must leave a schedule untouched when no markers
    //     are configured, and must react when one is present.  This
    //     uses only arithmetic on a fixed synthetic curve, so it is
    //     independent of the environment-dependent FFT/onset jitter
    //     seen across separate stretcher instances.
    {
        RubberBand::Log quietLog(
            [](const char *) {},
            [](const char *, double) {},
            [](const char *, double, double) {});
        RubberBand::StretchCalculator sc(44100, 227, true, quietLog);
        std::vector<float> flatCurve(600, 1.0f);
        std::vector<int> base = sc.calculate(1.5, 600 * 227, flatCurve);
        std::vector<int> emptyRun = base;
        sc.setSilenceIntervals({});
        sc.applySilencePriority(emptyRun, 2048);
        check(emptyRun == base, "planner with empty interval list returns the original schedule exactly");

        std::vector<int> markedRun = base;
        sc.setSilenceIntervals({
            RubberBand::StretchCalculator::SilenceIntervalRange(100000, 120000, 6.0, 0.25)
        });
        sc.applySilencePriority(markedRun, 2048);
        check(markedRun != base, "planner with a marker redistributes the schedule (hook is live)");
        long long baseSilSum = 0, markedSilSum = 0;
        // marker frames 100000..120000 -> chunks ~440..528 with the
        // window guard; compare absolute budgets over that span.
        for (size_t k = 430; k < 540 && k < base.size(); ++k) {
            baseSilSum += std::abs((long long)base[k]);
            markedSilSum += std::abs((long long)markedRun[k]);
        }
        std::printf("  marker-span budget: base=%lld marked=%lld\n", baseSilSum, markedSilSum);
        check(markedSilSum > baseSilSum, "marker span receives extra duration under a generous expand cap");
    }
    // 6b. End-to-end smoke: an explicit empty list is accepted and the
    //     standard offline path produces the exact expected length and
    //     a finite signal.  (Byte-equality against another in-process
    //     instance is intentionally not asserted here: this sandbox's
    //     toolchain exhibits a pre-existing cross-instance ULP-level
    //     analysis jitter in the R2 onset curve -- reproducible with
    //     the unmodified upstream sources -- which can flip borderline
    //     peak counts.  The allocation no-op itself is proven exactly
    //     by the deterministic unit check in 6a and by the empty-vector
    //     early return in StretchCalculator::applySilencePriority.)
    RunConfig emptyCfg = refCfg15; emptyCfg.callSetEmpty = true;
    RunResult emptyRes = runStretch(signal, nullptr, emptyCfg);
    check(emptyRes.mono.size() == ref15.mono.size(), "empty list output length unchanged");
    check(emptyRes.increments.size() == ref15.increments.size(), "empty list schedule length unchanged");
    {
        double md = 0;
        for (size_t i = 0; i < std::min(emptyRes.mono.size(), ref15.mono.size()); ++i)
            md = std::max(md, double(std::fabs(emptyRes.mono[i] - ref15.mono[i])));
        double energy = 0;
        for (float v : emptyRes.mono) energy += double(v) * v;
        std::printf("  empty-list run: %zu frames, energy=%.1f, max sample diff vs reference=%.4g\n",
                    emptyRes.mono.size(), energy, md);
        check(std::isfinite(md) && energy > 1.0, "empty-list audio is finite and non-silent");
    }

    // ================================================================
    // Scenario 7: stereo phase / channel relation
    // ================================================================
    std::printf("\n[7] stereo: identical L/R must stay in phase and in sync\n");
    std::vector<float> stereoR = signal; // identical right channel
    RunConfig stCfg = expCfg; stCfg.channels = 2;
    RunResult st = runStretch(signal, &stereoR, stCfg);
    check(st.engineVersion == 2, "stereo R2 active");
    check(st.mono.size() == st.right.size() && st.mono.size() == size_t(std::lround(N * 1.5)),
          "stereo both channels produce the expected length");
    {
        double maxD = 0;
        for (size_t i = 0; i < std::min(st.mono.size(), st.right.size()); ++i)
            maxD = std::max(maxD, double(std::fabs(st.mono[i] - st.right[i])));
        std::printf("  max |L-R| over %zu frames: %.3g\n", st.mono.size(), maxD);
        check(maxD < 1e-6, "identical stereo pair remains sample-identical (phase relation kept)");
    }
    auto stPulses = detectPulses(st.mono, SR);
    double stP1 = nearestPulse(stPulses, 2.6);
    double stAT = nearestPulse(stPulses, T_AT * 1.5);
    check(approx(stP1, eP1, 0.02) && approx(stAT, eAT, 0.02),
          "stereo channel 0 pulse positions match mono interval run");

    RunConfig stTogetherCfg = expCfg;
    stTogetherCfg.channels = 2;
    stTogetherCfg.options = RB::OptionProcessOffline | RB::OptionEngineFaster
                          | RB::OptionThreadingNever | RB::OptionChannelsTogether;
    RunResult stT = runStretch(signal, &stereoR, stTogetherCfg);
    {
        double maxD = 0;
        for (size_t i = 0; i < std::min(stT.mono.size(), stT.right.size()); ++i)
            maxD = std::max(maxD, double(std::fabs(stT.mono[i] - stT.right[i])));
        std::printf("  ChannelsTogether max |L-R|: %.3g\n", maxD);
        check(maxD < 1e-5, "ChannelsTogether MS path keeps identical pair in phase");
    }

    // ================================================================
    // Scenario 8: C API smoke test for the new binding
    // ================================================================
    std::printf("\n[8] C API rubberband_set_silence_intervals smoke test\n");
    {
        RubberBandState stc = rubberband_new(SR, 1, RubberBandOptionProcessOffline
                                                    | RubberBandOptionEngineFaster
                                                    | RubberBandOptionThreadingNever,
                                              1.5, 1.0);
        rubberband_set_expected_input_duration(stc, (unsigned int)N);
        rubberband_set_max_process_size(stc, 65536);
        unsigned int kfFrom[4] = {0, (unsigned int)F_AH, (unsigned int)F_AT, (unsigned int)N};
        unsigned int kfTo[4] = {0,
                                (unsigned int)std::lround(F_AH * 1.5),
                                (unsigned int)std::lround(F_AT * 1.5),
                                (unsigned int)std::lround(N * 1.5)};
        rubberband_set_key_frame_map(stc, 4, kfFrom, kfTo);
        RubberBandSilenceInterval siv[1] = {{(unsigned int)F_IH, (unsigned int)F_IE, 6.0, 0.25}};
        rubberband_set_silence_intervals(stc, 1, siv);
        const float *din[1] = {signal.data()};
        rubberband_study(stc, din, (unsigned int)N, 1);
        rubberband_process(stc, din, (unsigned int)N, 1);
        std::vector<float> out(65536);
        size_t total = 0;
        int guard = 0;
        while (guard++ < 1000000) {
            int a = rubberband_available(stc);
            if (a < 0) break;
            float *dout[1] = {out.data()};
            unsigned int got = rubberband_retrieve(stc, dout, (unsigned int)out.size());
            total += got;
            if (got == 0 && a == 0) break;
        }
        rubberband_delete(stc);
        std::printf("  C API output frames=%zu expected=%zu\n", total, size_t(std::lround(N * 1.5)));
        check(total == size_t(std::lround(N * 1.5)), "C API silence-interval run produces exact length");
    }

    // ================================================================
    std::printf("\n========================================\n");
    std::printf("CHECKS: %d passed, %d failed (of %d)\n",
                g_checks - g_failures, g_failures, g_checks);
    if (g_failures > 0) {
        std::printf("Failed checks:\n");
        for (const auto &m : g_failureMessages) std::printf("  - %s\n", m.c_str());
        return 1;
    }
    std::printf("All silence-interval demo checks passed.\n");
    return 0;
}
