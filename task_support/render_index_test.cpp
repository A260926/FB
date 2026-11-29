/*
 * Regression tests for RubberBand::R2RenderIndex.
 *
 * Three groups are exposed through task_cases/task_case_count:
 *   phase   - spectral phase continuity, silence resets, unity ratio,
 *             kinks landing inside an analysis window
 *   ranges  - odd read sizes, shuffled/overlapping intervals, head and
 *             tail trimming, zero-length and failure semantics, reader
 *             budget on a long late request
 *   process - whole-track parity, save/load across processes, parallel
 *             renders and index-size scaling with stride
 *
 * Every PCM comparison is against a real sequential R2Stretcher run.
 */

#include "task_support/check.h"
#include "rubberband/R2RenderIndex.h"
#include "rubberband/RubberBandStretcher.h"
#include "task_support/fft_observer.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <map>
#include <numeric>
#include <random>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#if defined(__unix__) || defined(__APPLE__)
#include <unistd.h>
#include <sys/wait.h>
#endif

using S = RubberBand::RubberBandStretcher;
using I = RubberBand::R2RenderIndex;

namespace
{

const double kTolerance = 2e-5;

struct Track {
    size_t frames = 0;
    size_t channels = 0;
    std::vector<std::vector<float> > plane; // [channel][frame]
    mutable size_t reads = 0;
};

bool
trackRead(void *ctx, size_t first, size_t count, float *const *out)
{
    const Track &t = *static_cast<const Track *>(ctx);
    if (first > t.frames || count > t.frames - first) return false;
    t.reads += count;
    for (size_t c = 0; c < t.channels; ++c) {
        for (size_t i = 0; i < count; ++i) {
            out[c][i] = t.plane[c][first + i];
        }
    }
    return true;
}

bool
failRead(void *, size_t, size_t, float *const *)
{
    return false;
}

Track
makeTrack(size_t frames, size_t channels, unsigned seed, bool silenceGap)
{
    Track t;
    t.frames = frames;
    t.channels = channels;
    t.plane.assign(channels, std::vector<float>(frames, 0.f));

    std::mt19937 rng(seed);
    std::uniform_real_distribution<float> nz(-0.12f, 0.12f);

    for (size_t i = 0; i < frames; ++i) {
        float tonal = float(0.28 * std::sin(i * 0.0576) +
                            0.13 * std::cos(i * 0.0331) +
                            0.07 * std::sin(i * 0.0137));
        // Aperiodic broadband transients well inside the material.
        float transientPulse = ((i % 4000) < 16) ? 0.35f : 0.f;
        for (size_t c = 0; c < channels; ++c) {
            float v = tonal + transientPulse + nz(rng);
            if (c == 1) v = float(0.82 * v) + 0.05f * nz(rng);
            if (silenceGap && i >= 9000 && i < 11200) v = 0.f;
            t.plane[c][i] = v;
        }
    }
    return t;
}

// Sequential R2 reference, processed in the same 4096-frame blocks as
// the shipped baseline harness.
std::vector<std::vector<float> >
reference(const Track &t, double ratio,
          const std::map<size_t, size_t> &keyframes)
{
    S st(48000, t.channels,
         S::OptionEngineFaster | S::OptionThreadingNever |
         S::OptionPhaseIndependent, ratio, 1);
    st.setExpectedInputDuration(t.frames);
    st.setMaxProcessSize(4096);
    st.setKeyFrameMap(keyframes);

    std::vector<const float *> in(t.channels);
    for (size_t c = 0; c < t.channels; ++c) in[c] = t.plane[c].data();
    st.study(in.data(), t.frames, true);

    std::vector<std::vector<float> > out(t.channels);
    for (size_t i = 0; i < t.frames;) {
        size_t k = std::min<size_t>(4096, t.frames - i);
        std::vector<const float *> p(t.channels);
        for (size_t c = 0; c < t.channels; ++c) {
            p[c] = t.plane[c].data() + i;
        }
        st.process(p.data(), k, i + k == t.frames);
        i += k;
        while (st.available() > 0) {
            size_t avail = st.available();
            std::vector<std::vector<float> > b(
                t.channels, std::vector<float>(avail));
            std::vector<float *> q(t.channels);
            for (size_t c = 0; c < t.channels; ++c) q[c] = b[c].data();
            size_t got = st.retrieve(q.data(), avail);
            for (size_t c = 0; c < t.channels; ++c) {
                out[c].insert(out[c].end(), b[c].begin(),
                              b[c].begin() + got);
            }
        }
    }
    return out;
}

double
maxAbsDiff(const std::vector<std::vector<float> > &a,
           const std::vector<std::vector<float> > &b)
{
    double worst = 0.0;
    if (a.size() != b.size()) return 1.0;
    for (size_t c = 0; c < a.size(); ++c) {
        if (a[c].size() != b[c].size()) return 1.0;
        for (size_t i = 0; i < a[c].size(); ++i) {
            if (!std::isfinite(a[c][i]) || !std::isfinite(b[c][i])) return 1.0;
            worst = std::max(worst, double(std::fabs(a[c][i] - b[c][i])));
        }
    }
    return worst;
}

std::shared_ptr<const I>
buildIndex(const Track &t, double ratio,
           const std::map<size_t, size_t> &keyframes, size_t stride)
{
    return I::build(48000, t.channels, t.frames, ratio, stride,
                    keyframes, trackRead,
                    const_cast<Track *>(&t));
}

// Render a set of (possibly overlapping, shuffled) intervals and tile
// them into a complete output buffer.
std::vector<std::vector<float> >
renderTiled(const I &idx, const Track &t,
            const std::vector<std::pair<size_t, size_t> > &intervals)
{
    const size_t channels = t.channels;
    std::vector<std::vector<float> > out(
        channels, std::vector<float>(idx.getOutputFrames(), 0.f));
    for (auto iv : intervals) {
        size_t first = iv.first, count = iv.second;
        std::vector<std::vector<float> > block(
            channels, std::vector<float>(count));
        std::vector<float *> q(channels);
        for (size_t c = 0; c < channels; ++c) q[c] = block[c].data();
        if (!idx.render(first, count, trackRead,
                        const_cast<Track *>(&t), q.data())) {
            return {};
        }
        for (size_t c = 0; c < channels; ++c) {
            for (size_t i = 0; i < count; ++i) {
                out[c][first + i] = block[c][i];
            }
        }
    }
    return out;
}

std::vector<std::pair<size_t, size_t> >
fixedTiles(size_t total, size_t block)
{
    std::vector<std::pair<size_t, size_t> > v;
    for (size_t s = 0; s < total; s += block) {
        v.push_back({s, std::min(block, total - s)});
    }
    return v;
}

std::string
tempPath(const char *tag)
{
    const char *dir = std::getenv("TMPDIR");
    std::string base = dir ? dir : "/tmp";
    base += "/rb_r2_index_";
    base += tag;
    base += "_";
    base += std::to_string(static_cast<unsigned long>(::getpid()));
    base += ".bin";
    return base;
}

// ---- group: phase ----------------------------------------------------

int
phaseStereoSilenceTransients()
{
    Track t = makeTrack(24000, 2, 101, true);
    std::map<size_t, size_t> kf{
        {0, 0}, {12000, 8000}, {24000, 30000}};
    auto ref = reference(t, 1.25, kf);
    auto idx = buildIndex(t, 1.25, kf, 4096);
    TASK_CHECK(idx);
    TASK_CHECK(idx->getOutputFrames() == 30000);

    auto got = renderTiled(*idx, t, fixedTiles(30000, 3001));
    TASK_CHECK(!got.empty());
    TASK_CHECK(maxAbsDiff(ref, got) <= kTolerance);
    return 0;
}

int
phaseUnityRatioResets()
{
    Track t = makeTrack(24000, 1, 202, true);
    std::map<size_t, size_t> kf{
        {0, 0}, {8000, 8000}, {16000, 16000}, {24000, 24000}};
    auto ref = reference(t, 1.0, kf);
    auto idx = buildIndex(t, 1.0, kf, 4096);
    TASK_CHECK(idx);
    TASK_CHECK(idx->getOutputFrames() == 24000);

    auto got = renderTiled(*idx, t, fixedTiles(24000, 1999));
    TASK_CHECK(!got.empty());
    TASK_CHECK(maxAbsDiff(ref, got) <= kTolerance);
    return 0;
}

int
phaseKinkInsideWindow()
{
    // Key-frame break chosen to land between hop grid points, i.e.
    // inside an analysis window rather than on a chunk boundary.
    Track t = makeTrack(20000, 2, 303, false);
    std::map<size_t, size_t> kf{
        {0, 0}, {7000, 6000}, {13000, 12000}, {20000, 16000}};
    auto ref = reference(t, 0.8, kf);
    auto idx = buildIndex(t, 0.8, kf, 8192);
    TASK_CHECK(idx);

    auto got = renderTiled(*idx, t, fixedTiles(16000, 257));
    TASK_CHECK(!got.empty());
    TASK_CHECK(maxAbsDiff(ref, got) <= kTolerance);
    return 0;
}

int
phaseNoInverseFftDuringBuild()
{
    Track t = makeTrack(12000, 1, 404, false);
    std::map<size_t, size_t> kf{
        {0, 0}, {6000, 9000}, {12000, 18000}};
    size_t before = rb_task_fft_inverse_count();
    auto idx = buildIndex(t, 1.5, kf, 4096);
    size_t after = rb_task_fft_inverse_count();
    TASK_CHECK(idx);
    TASK_CHECK(after == before); // analysis never synthesises
    return 0;
}

// ---- group: ranges ---------------------------------------------------

int
rangesOddReadSizes()
{
    Track t = makeTrack(18000, 2, 505, false);
    std::map<size_t, size_t> kf{
        {0, 0}, {9000, 11000}, {18000, 22000}};
    auto ref = reference(t, 22000.0 / 18000.0, kf);
    auto idx = buildIndex(t, 22000.0 / 18000.0, kf, 4096);
    TASK_CHECK(idx);

    for (size_t block : {size_t(1), size_t(7), size_t(113)}) {
        auto got = renderTiled(*idx, t, fixedTiles(22000, block));
        TASK_CHECK(!got.empty());
        TASK_CHECK(maxAbsDiff(ref, got) <= kTolerance);
    }
    return 0;
}

int
rangesShuffledOverlapping()
{
    Track t = makeTrack(20000, 1, 606, true);
    std::map<size_t, size_t> kf{
        {0, 0}, {10000, 7000}, {20000, 14000}};
    auto ref = reference(t, 0.7, kf);
    auto idx = buildIndex(t, 0.7, kf, 4096);
    TASK_CHECK(idx);

    std::mt19937 rng(707);
    std::vector<std::pair<size_t, size_t> > intervals;
    for (size_t s = 0; s < 14000; s += 503) {
        intervals.push_back({s, std::min<size_t>(503, 14000 - s)});
    }
    // Overlapping duplicate requests rendered out of order.
    for (size_t k = 0; k < 40; ++k) {
        size_t start = rng() % 13000;
        size_t count = 1 + rng() % 1000;
        if (start + count > 14000) count = 14000 - start;
        intervals.push_back({start, count});
    }
    std::shuffle(intervals.begin(), intervals.end(), rng);

    auto got = renderTiled(*idx, t, intervals);
    TASK_CHECK(!got.empty());
    TASK_CHECK(maxAbsDiff(ref, got) <= kTolerance);
    return 0;
}

int
rangesHeadTailTrim()
{
    Track t = makeTrack(16000, 2, 808, false);
    std::map<size_t, size_t> kf{
        {0, 0}, {16000, 20000}};
    auto ref = reference(t, 1.25, kf);
    auto idx = buildIndex(t, 1.25, kf, 65536);
    TASK_CHECK(idx);

    // Requests that begin at frame zero and run to the very end.
    auto head = renderTiled(*idx, t, {{0, 1000}});
    auto tail = renderTiled(*idx, t, {{19000, 1000}});
    TASK_CHECK(!head.empty() && !tail.empty());
    for (size_t c = 0; c < t.channels; ++c) {
        for (size_t i = 0; i < 1000; ++i) {
            TASK_CHECK(std::fabs(head[c][i] - ref[c][i]) <= kTolerance);
            TASK_CHECK(std::fabs(tail[c][19000 + i] - ref[c][19000 + i])
                       <= kTolerance);
        }
    }
    return 0;
}

int
rangesFailureAndZeroLength()
{
    Track t = makeTrack(8000, 1, 909, false);
    std::map<size_t, size_t> kf{{0, 0}, {8000, 10000}};
    auto idx = buildIndex(t, 1.25, kf, 4096);
    TASK_CHECK(idx);

    float sentinel[17];
    for (float &v : sentinel) v = 19.f;
    float *q = sentinel;

    // Out of range leaves the target untouched.
    TASK_CHECK(!idx->render(10001, 1, trackRead,
                            const_cast<Track *>(&t), &q));
    // Failing reader leaves the target untouched.
    TASK_CHECK(!idx->render(1000, 7, failRead, nullptr, &q));
    // Null callback is rejected.
    TASK_CHECK(!idx->render(0, 4, nullptr, nullptr, &q));
    for (float v : sentinel) TASK_CHECK(v == 19.f);

    // A legal zero-length request succeeds and reads nothing.
    size_t readsBefore = t.reads;
    float dummy[1] = {3.f};
    float *dq = dummy;
    TASK_CHECK(idx->render(10000, 0, trackRead,
                           const_cast<Track *>(&t), &dq));
    TASK_CHECK(t.reads == readsBefore);
    TASK_CHECK(dummy[0] == 3.f);
    return 0;
}

int
rangesReaderBudgetLongTrack()
{
    // At least 2^20 source frames; a late request must read far less
    // than the whole prefix.
    const size_t n = size_t(1) << 20;
    Track t = makeTrack(n, 1, 111, false);
    std::map<size_t, size_t> kf{{0, 0}, {n, n}};
    auto idx = buildIndex(t, 1.0, kf, 4096);
    TASK_CHECK(idx);

    const size_t count = 8000;
    const size_t first = n - count;
    std::vector<float> block(count);
    float *q = block.data();
    size_t before = t.reads;
    TASK_CHECK(idx->render(first, count, trackRead,
                           const_cast<Track *>(&t), &q));
    size_t used = t.reads - before;
    size_t cap = 32 * (4096 + count + 8192);
    std::printf("reader budget: used=%zu cap=%zu\n", used, cap);
    TASK_CHECK(used <= cap);
    TASK_CHECK(used < n / 16); // no prefix replay
    return 0;
}

// ---- group: process --------------------------------------------------

int
processFullTrackParity()
{
    struct Cfg { double ratio; size_t frames; size_t channels;
                 std::map<size_t, size_t> kf; };
    std::vector<Cfg> cfgs = {
        {1.25, 24000, 2, {{0, 0}, {12000, 8000}, {24000, 30000}}},
        {0.5,  20000, 1, {{0, 0}, {20000, 10000}}},
        {2.0,  12000, 2, {{0, 0}, {12000, 24000}}},
        {1.5,  30000, 1, {{0, 0}, {20000, 26000}, {30000, 45000}}},
    };
    unsigned seed = 1212;
    for (const Cfg &cfg : cfgs) {
        Track t = makeTrack(cfg.frames, cfg.channels, seed++, true);
        auto ref = reference(t, cfg.ratio, cfg.kf);
        auto idx = buildIndex(t, cfg.ratio, cfg.kf, 4096);
        TASK_CHECK(idx);
        TASK_CHECK(idx->getOutputFrames()
                   == cfg.kf.rbegin()->second);
        auto got = renderTiled(*idx, t,
                               fixedTiles(idx->getOutputFrames(), 4093));
        TASK_CHECK(!got.empty());
        TASK_CHECK(maxAbsDiff(ref, got) <= kTolerance);
    }
    return 0;
}

int
processSaveLoadRoundTrip()
{
    Track t = makeTrack(24000, 2, 1313, true);
    std::map<size_t, size_t> kf{
        {0, 0}, {12000, 8000}, {24000, 30000}};
    auto ref = reference(t, 1.25, kf);
    auto idx = buildIndex(t, 1.25, kf, 4096);
    TASK_CHECK(idx);

    const std::string path = tempPath("rt");
    {
        std::ofstream f(path, std::ios::binary | std::ios::trunc);
        idx->save(f);
    }
    idx.reset(); // drop every original object

    std::shared_ptr<const I> loaded;
    {
        std::ifstream f(path, std::ios::binary);
        loaded = I::load(f);
    }
    std::remove(path.c_str());
    TASK_CHECK(loaded);
    TASK_CHECK(loaded->getInputFrames() == 24000);
    TASK_CHECK(loaded->getOutputFrames() == 30000);

    auto got = renderTiled(*loaded, t, fixedTiles(30000, 2731));
    TASK_CHECK(!got.empty());
    TASK_CHECK(maxAbsDiff(ref, got) <= kTolerance);

    // Corrupt/truncated streams and contradictory headers are rejected.
    {
        std::ostringstream os(std::ios::binary);
        loaded->save(os);
        std::string good = os.str();

        std::istringstream trunc(good.substr(0, good.size() / 2),
                                 std::ios::binary);
        TASK_CHECK(!I::load(trunc));

        std::string tampered = good;
        tampered[8] ^= char(0xFF);
        std::istringstream bad(tampered, std::ios::binary);
        TASK_CHECK(!I::load(bad));

        std::istringstream junk(std::string("not an index"),
                                std::ios::binary);
        TASK_CHECK(!I::load(junk));
    }
    return 0;
}

#if defined(__unix__) || defined(__APPLE__)
int
processCrossProcessLoad()
{
    Track t = makeTrack(16000, 1, 1414, false);
    std::map<size_t, size_t> kf{{0, 0}, {16000, 20000}};
    auto ref = reference(t, 1.25, kf);
    auto idx = buildIndex(t, 1.25, kf, 4096);
    TASK_CHECK(idx);

    const std::string indexPath = tempPath("xp_idx");
    const std::string pcmPath = tempPath("xp_pcm");
    {
        std::ofstream f(indexPath, std::ios::binary | std::ios::trunc);
        idx->save(f);
    }
    idx.reset();

    pid_t pid = fork();
    TASK_CHECK(pid >= 0);
    if (pid == 0) {
        // Child: a fresh process loads the index and renders a range.
        std::ifstream f(indexPath, std::ios::binary);
        auto loaded = I::load(f);
        if (!loaded) _exit(7);
        std::vector<float> block(4000);
        float *q = block.data();
        if (!loaded->render(12000, 4000, trackRead,
                            const_cast<Track *>(&t), &q)) {
            _exit(8);
        }
        std::ofstream o(pcmPath, std::ios::binary | std::ios::trunc);
        o.write(reinterpret_cast<const char *>(block.data()),
                std::streamsize(block.size() * sizeof(float)));
        o.flush();
        bool good = bool(o);
        o.close();
        _exit(good ? 0 : 9);
    }
    int status = 0;
    TASK_CHECK(waitpid(pid, &status, 0) == pid);
    TASK_CHECK(WIFEXITED(status) && WEXITSTATUS(status) == 0);

    std::vector<float> child(4000);
    {
        std::ifstream o(pcmPath, std::ios::binary);
        o.read(reinterpret_cast<char *>(child.data()),
               std::streamsize(child.size() * sizeof(float)));
        TASK_CHECK(o.gcount()
                   == std::streamsize(child.size() * sizeof(float)));
    }
    for (size_t i = 0; i < 4000; ++i) {
        TASK_CHECK(std::fabs(child[i] - ref[0][12000 + i]) <= kTolerance);
    }
    std::remove(indexPath.c_str());
    std::remove(pcmPath.c_str());
    return 0;
}
#else
int processCrossProcessLoad() { TASK_CHECK(false); return 0; }
#endif

int
processParallelRenders()
{
    Track t = makeTrack(40000, 2, 1515, true);
    std::map<size_t, size_t> kf{
        {0, 0}, {20000, 26000}, {40000, 52000}};
    auto ref = reference(t, 1.3, kf);
    auto idx = buildIndex(t, 1.3, kf, 4096);
    TASK_CHECK(idx);

    const size_t total = idx->getOutputFrames();
    std::vector<std::vector<float> > collected(
        t.channels, std::vector<float>(total, 0.f));
    const size_t nThreads = 6;
    std::atomic<bool> ok{true};
    std::vector<std::thread> workers;
    for (size_t w = 0; w < nThreads; ++w) {
        workers.emplace_back([&, w]() {
            // Each thread owns its reader accounting via a private
            // Track view sharing only the immutable source samples.
            Track local;
            local.frames = t.frames;
            local.channels = t.channels;
            local.plane = t.plane;
            for (size_t s = w * 3001; s < total; s += nThreads * 3001) {
                size_t count = std::min<size_t>(3001, total - s);
                std::vector<std::vector<float> > block(
                    local.channels, std::vector<float>(count));
                std::vector<float *> q(local.channels);
                for (size_t c = 0; c < local.channels; ++c) {
                    q[c] = block[c].data();
                }
                if (!idx->render(s, count, trackRead, &local, q.data())) {
                    ok.store(false);
                    return;
                }
                for (size_t c = 0; c < local.channels; ++c) {
                    for (size_t i = 0; i < count; ++i) {
                        collected[c][s + i] = block[c][i];
                    }
                }
            }
        });
    }
    for (auto &th : workers) th.join();
    TASK_CHECK(ok.load());
    TASK_CHECK(maxAbsDiff(ref, collected) <= kTolerance);
    return 0;
}

int
processIndexSizeScalesWithStride()
{
    Track t = makeTrack(60000, 1, 1616, false);
    std::map<size_t, size_t> kf{
        {0, 0}, {30000, 36000}, {60000, 72000}};

    auto measure = [&](size_t stride) -> size_t {
        auto idx = buildIndex(t, 1.2, kf, stride);
        TASK_CHECK(idx);
        std::ostringstream os(std::ios::binary);
        idx->save(os);
        return os.str().size();
    };
    size_t small = measure(4096);
    size_t large = measure(65536);
    std::printf("index size: stride=4096 -> %zu bytes, "
                "stride=65536 -> %zu bytes\n", small, large);
    TASK_CHECK(small > large);
    // Sparse boundary storage must dwarf nothing: even the dense index
    // stays small relative to storing a full FFT frame per hop.
    TASK_CHECK(small < 60000 * sizeof(double) * 4);
    return 0;
}

} // namespace

const struct task_case task_cases[] = {
    {"phase", "stereo_silence_and_transients", phaseStereoSilenceTransients},
    {"phase", "unity_ratio_phase_resets", phaseUnityRatioResets},
    {"phase", "kink_inside_window", phaseKinkInsideWindow},
    {"phase", "build_uses_no_inverse_fft", phaseNoInverseFftDuringBuild},

    {"ranges", "odd_read_sizes_1_7_113", rangesOddReadSizes},
    {"ranges", "shuffled_and_overlapping", rangesShuffledOverlapping},
    {"ranges", "head_and_tail_trimming", rangesHeadTailTrim},
    {"ranges", "failure_unchanged_and_zero_length",
     rangesFailureAndZeroLength},
    {"ranges", "reader_budget_long_late_request",
     rangesReaderBudgetLongTrack},

    {"process", "full_track_parity", processFullTrackParity},
    {"process", "save_load_round_trip", processSaveLoadRoundTrip},
    {"process", "cross_process_load", processCrossProcessLoad},
    {"process", "parallel_renders", processParallelRenders},
    {"process", "index_size_vs_stride", processIndexSizeScalesWithStride},
};

const size_t task_case_count =
    sizeof(task_cases) / sizeof(task_cases[0]);
