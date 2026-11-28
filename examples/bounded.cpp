////////////////////////////////////////////////////////////////////////////////
///
/// bounded.cpp : example driver for SoundTouch's pre-allocated bounded
/// processing mode. It runs a six-channel non-trivial stream through
/// processBounded() under aggressive output back-pressure and writes the raw
/// interleaved float PCM result to .task-build/bounded.pcm.
///
////////////////////////////////////////////////////////////////////////////////

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <random>
#include <vector>

#include "SoundTouch.h"

using namespace soundtouch;

namespace
{

constexpr uint CHANNELS = 6;
constexpr uint INPUT_FRAMES = 32000;
constexpr float RATE = 1.15f;
constexpr float TEMPO = 0.85f;

// Build a non-periodic six-channel signal with a distinct pulse per channel.
std::vector<float> buildStream()
{
    std::vector<float> pcm(static_cast<std::size_t>(INPUT_FRAMES) * CHANNELS);
    std::mt19937 rng(20261129u);
    std::uniform_real_distribution<float> noise(-0.4f, 0.4f);
    for (uint frame = 0; frame < INPUT_FRAMES; ++frame)
    {
        for (uint ch = 0; ch < CHANNELS; ++ch)
        {
            float v = 0.3f * std::sin(frame * 0.029 + ch * 0.61) +
                      0.2f * noise(rng);
            if (frame == 100u + ch * 37u)
            {
                v += static_cast<float>(ch + 1) * 0.2f;
            }
            pcm[static_cast<std::size_t>(frame) * CHANNELS + ch] = v;
        }
    }
    return pcm;
}

} // namespace

int main()
{
    std::vector<float> input = buildStream();

    SoundTouch st;
    st.setSampleRate(48000);
    st.setChannels(CHANNELS);
    st.setRate(RATE);
    st.setTempo(TEMPO);
    st.prepareBounded();

    const char *path = ".task-build/bounded.pcm";
    std::FILE *out = std::fopen(path, "wb");
    if (out == nullptr)
    {
        std::fprintf(stderr, "cannot open %s\n", path);
        return 1;
    }

    // The consumer sometimes offers only one frame of space and sometimes
    // none at all; the bounded pipeline applies back-pressure and never drops
    // a frame.
    const uint outputCapacities[] = {0u, 1u, 17u, 4096u};
    std::vector<float> output(4096u * CHANNELS);

    uint cursor = 0;
    uint totalProduced = 0;
    uint calls = 0;
    bool finished = false;

    while (!finished)
    {
        uint take = std::min(137u, INPUT_FRAMES - cursor);
        const float *inPtr =
            take ? input.data() + static_cast<std::size_t>(cursor) * CHANNELS
                 : nullptr;
        bool final = (cursor + take == INPUT_FRAMES);
        uint capacity = outputCapacities[calls % 4u];

        BoundedResult r =
            st.processBounded(inPtr, take,
                              capacity ? output.data() : nullptr,
                              capacity, final);
        cursor += r.consumed;
        totalProduced += r.produced;

        if (r.produced > 0u)
        {
            std::fwrite(output.data(), sizeof(float),
                        static_cast<std::size_t>(r.produced) * CHANNELS, out);
        }
        finished = r.finished;
        ++calls;
        if (calls > 5000000u)
        {
            std::fprintf(stderr, "bounded example did not finish\n");
            std::fclose(out);
            return 2;
        }
    }

    std::fclose(out);

    uint expected = static_cast<uint>(
        std::floor(INPUT_FRAMES / (static_cast<double>(RATE) * TEMPO) + 0.5));
    std::printf("bounded example: consumed=%u produced=%u expected=%u calls=%u\n",
                cursor, totalProduced, expected, calls);
    if (cursor != INPUT_FRAMES || totalProduced != expected)
    {
        return 3;
    }
    return 0;
}
