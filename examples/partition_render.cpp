/*
 * partition_render.cpp
 *
 * Demonstrates offline partition rendering with RubberBand::R2RenderIndex.
 *
 *   partition_render prepare DIR
 *       Generate two different 24000-frame mono tracks, analyse each
 *       into a render index, and write the indices, the source PCM and
 *       a sequential 0.6/0.4 stereo-to-mono reference mix into DIR.
 *
 *   partition_render worker DIR FIRST COUNT OUT
 *       In a fresh process, load both indices and render the half-open
 *       output interval [FIRST, FIRST+COUNT) of each track from its
 *       source file, mix them 0.6/0.4 into mono f32 and write OUT.
 *
 * Workers are independent processes: they rely solely on the saved
 * index plus a ReadAt callback over the source file, never on a global
 * cache or on replaying the track from frame zero.
 */

#include "rubberband/R2RenderIndex.h"
#include "rubberband/RubberBandStretcher.h"

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <map>
#include <memory>
#include <string>
#include <vector>

using S = RubberBand::RubberBandStretcher;
using I = RubberBand::R2RenderIndex;

namespace
{

const size_t kInputFrames = 24000;
const size_t kOutputFrames = 30000;
const std::map<size_t, size_t> kKeyFrames = {
    {0, 0}, {12000, 8000}, {24000, 30000}};
const double kRatio = 1.25;

// In-memory source served through the ReadAt callback.
struct MemorySource {
    std::vector<float> frames;
};

bool
memoryRead(void *ctx, size_t first, size_t count, float *const *out)
{
    const MemorySource *s = static_cast<const MemorySource *>(ctx);
    if (first > s->frames.size() || count > s->frames.size() - first) {
        return false;
    }
    for (size_t i = 0; i < count; ++i) {
        out[0][i] = s->frames[first + i];
    }
    return true;
}

void
writeF32(const std::string &path, const std::vector<float> &x)
{
    std::ofstream f(path, std::ios::binary | std::ios::trunc);
    f.write(reinterpret_cast<const char *>(x.data()),
            std::streamsize(x.size() * sizeof(float)));
    if (!f) {
        std::fprintf(stderr, "failed writing %s\n", path.c_str());
        std::exit(2);
    }
}

std::vector<float>
readF32(const std::string &path)
{
    std::ifstream f(path, std::ios::binary | std::ios::ate);
    if (!f) {
        std::fprintf(stderr, "failed opening %s\n", path.c_str());
        std::exit(2);
    }
    std::streamoff bytes = f.tellg();
    if (bytes <= 0 || bytes % sizeof(float) != 0) {
        std::fprintf(stderr, "bad file size %s\n", path.c_str());
        std::exit(2);
    }
    f.seekg(0);
    std::vector<float> x(size_t(bytes) / sizeof(float));
    f.read(reinterpret_cast<char *>(x.data()), bytes);
    if (!f) {
        std::fprintf(stderr, "failed reading %s\n", path.c_str());
        std::exit(2);
    }
    return x;
}

// Two clearly different signals so a phase/cache mix-up between tracks
// would be audible (and fail the reference comparison).
float
trackSample(int which, size_t i)
{
    if (which == 0) {
        return float(0.22 * std::sin(i * 0.0576) +
                     0.10 * std::cos(i * 0.0331) +
                     ((i % 4000) < 16 ? 0.30f : 0.f));
    }
    return float(0.18 * std::sin(i * 0.0213 + 1.3) +
                 0.12 * std::sin(i * 0.0917) +
                 ((i % 2713) < 12 ? 0.26f : 0.f));
}

// Sequential R2 reference for one mono track.
std::vector<float>
sequentialReference(const std::vector<float> &x)
{
    S st(48000, 1,
         S::OptionEngineFaster | S::OptionThreadingNever |
         S::OptionPhaseIndependent, kRatio, 1);
    st.setExpectedInputDuration(x.size());
    st.setMaxProcessSize(4096);
    st.setKeyFrameMap(kKeyFrames);
    const float *p = x.data();
    st.study(&p, x.size(), true);

    std::vector<float> out;
    for (size_t i = 0; i < x.size();) {
        size_t k = std::min<size_t>(4096, x.size() - i);
        p = x.data() + i;
        st.process(&p, k, i + k == x.size());
        i += k;
        while (st.available() > 0) {
            std::vector<float> b(st.available());
            float *q = b.data();
            size_t got = st.retrieve(&q, b.size());
            out.insert(out.end(), b.begin(), b.begin() + got);
        }
    }
    return out;
}

int
runPrepare(const std::string &dir)
{
    std::vector<MemorySource> sources(2);
    std::vector<std::vector<float> > refs(2);

    for (int t = 0; t < 2; ++t) {
        sources[t].frames.resize(kInputFrames);
        for (size_t i = 0; i < kInputFrames; ++i) {
            sources[t].frames[i] = trackSample(t, i);
        }

        writeF32(dir + "/track" + std::to_string(t) + ".f32",
                 sources[t].frames);

        auto idx = I::build(48000, 1, kInputFrames, kRatio, 4096,
                            kKeyFrames, memoryRead, &sources[t]);
        if (!idx) {
            std::fprintf(stderr, "index build failed for track %d\n", t);
            return 3;
        }
        std::ofstream idxFile(dir + "/index" + std::to_string(t) + ".bin",
                              std::ios::binary | std::ios::trunc);
        idx->save(idxFile);
        if (!idxFile) {
            std::fprintf(stderr, "index save failed for track %d\n", t);
            return 3;
        }

        refs[t] = sequentialReference(sources[t].frames);
        if (refs[t].size() != kOutputFrames) {
            std::fprintf(stderr, "unexpected reference length %zu\n",
                         refs[t].size());
            return 3;
        }
    }

    // The reference mix is the same 0.6/0.4 blend the workers produce.
    std::vector<float> mix(kOutputFrames, 0.f);
    for (size_t i = 0; i < kOutputFrames; ++i) {
        mix[i] = 0.6f * refs[0][i] + 0.4f * refs[1][i];
    }
    writeF32(dir + "/reference-mix.f32", mix);
    std::printf("prepared %zu-frame tracks and %zu-frame reference mix in %s\n",
                kInputFrames, kOutputFrames, dir.c_str());
    return 0;
}

int
runWorker(const std::string &dir, size_t first, size_t count,
          const std::string &outPath)
{
    std::vector<std::shared_ptr<const I> > indices(2);
    std::vector<MemorySource> sources(2);

    for (int t = 0; t < 2; ++t) {
        sources[t].frames =
            readF32(dir + "/track" + std::to_string(t) + ".f32");
        std::ifstream f(dir + "/index" + std::to_string(t) + ".bin",
                        std::ios::binary);
        indices[t] = I::load(f);
        if (!indices[t]) {
            std::fprintf(stderr, "failed to load index %d\n", t);
            return 4;
        }
    }

    if (first + count > kOutputFrames) {
        std::fprintf(stderr, "requested range exceeds output length\n");
        return 4;
    }

    std::vector<std::vector<float> > rendered(
        2, std::vector<float>(count, 0.f));
    for (int t = 0; t < 2; ++t) {
        float *q = rendered[t].data();
        if (!indices[t]->render(first, count, memoryRead, &sources[t],
                                &q)) {
            std::fprintf(stderr, "render failed for track %d\n", t);
            return 4;
        }
    }

    std::vector<float> mix(count, 0.f);
    for (size_t i = 0; i < count; ++i) {
        mix[i] = 0.6f * rendered[0][i] + 0.4f * rendered[1][i];
    }
    writeF32(outPath, mix);
    std::printf("rendered [%zu,%zu) -> %s\n", first, first + count,
                outPath.c_str());
    return 0;
}

} // namespace

int
main(int argc, char **argv)
{
    if (argc < 3) {
        std::fprintf(stderr,
                     "usage: %s prepare DIR | worker DIR FIRST COUNT OUT\n",
                     argv[0]);
        return 1;
    }
    const std::string mode = argv[1];
    const std::string dir = argv[2];

    if (mode == "prepare") {
        return runPrepare(dir);
    }
    if (mode == "worker") {
        if (argc != 6) {
            std::fprintf(stderr,
                         "usage: %s worker DIR FIRST COUNT OUT\n", argv[0]);
            return 1;
        }
        size_t first = size_t(std::strtoull(argv[3], nullptr, 10));
        size_t count = size_t(std::strtoull(argv[4], nullptr, 10));
        return runWorker(dir, first, count, argv[5]);
    }

    std::fprintf(stderr, "unknown mode %s\n", mode.c_str());
    return 1;
}
