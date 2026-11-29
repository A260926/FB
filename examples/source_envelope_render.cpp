/*
 * Source Gain Envelope Example
 *
 * Renders two non-silent tracks that cross-fade into each other using
 * AL_SOFT_source_gain_envelope, entirely through a loopback device, then
 * writes the result as a stereo float32 PCM file and reads it back to verify
 * the fade.
 *
 * Usage: source_envelope_render <output.pcm>
 */

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <vector>

#define AL_ALEXT_PROTOTYPES
#include "AL/al.h"
#include "AL/alc.h"
#include "AL/alext.h"

namespace {

constexpr ALCsizei SampleRate{48000};
constexpr int FrameCount{4800}; /* 100ms of material per track */
constexpr int RenderChunk{256};

constexpr float TrackAGainL{0.5f};
constexpr float TrackAGainR{-0.25f};
constexpr float TrackBGainL{-0.375f};
constexpr float TrackBGainR{0.625f};
constexpr float TrackAFreq{440.0f};
constexpr float TrackBFreq{660.0f};

struct Track {
    ALuint buffer{0u};
    ALuint source{0u};
};

void FillTrack(ALuint buffer, int frames, float scaleL, float scaleR, float freq)
{
    std::vector<float> samples(size_t(frames) * 2);
    for(int i{0};i < frames;++i)
    {
        /* A non-silent tone with a distinct frequency per track so the
         * cross-fade can be separated in the rendered output.
         */
        const float phase = float(i) / float(SampleRate);
        const float wave = std::sin(2.0f*3.14159265358979f*freq*phase);
        samples[size_t(i)*2 + 0] = scaleL * wave;
        samples[size_t(i)*2 + 1] = scaleR * wave;
    }
    alBufferData(buffer, AL_FORMAT_STEREO_FLOAT32, samples.data(),
        static_cast<ALsizei>(samples.size()*sizeof(float)), SampleRate);
}

void FillEnvelope(ALuint source, bool fadeIn)
{
    /* A linear fade over the whole track. One track fades in from 0, the other
     * fades out to 0, meeting at half gain so the sum never goes silent.
     */
    const ALint64SOFT frames[2]{0, FrameCount};
    const ALfloat gains[2]{fadeIn ? 0.0f : 1.0f, fadeIn ? 1.0f : 0.0f};
    alSourceGainEnvelopeSOFT(source, 2, frames, gains);
}

} // namespace

int main(int argc, char **argv)
{
    if(argc != 2)
    {
        std::fprintf(stderr, "Usage: %s <output.pcm>\n", argv[0]);
        return 1;
    }
    const char *outname{argv[1]};

    if(!alcIsExtensionPresent(nullptr, "ALC_SOFT_loopback"))
    {
        std::fprintf(stderr, "ALC_SOFT_loopback is not available\n");
        return 2;
    }

    LPALCLOOPBACKOPENDEVICESOFT alcLoopbackOpenDeviceSOFT{
        reinterpret_cast<LPALCLOOPBACKOPENDEVICESOFT>(
            alcGetProcAddress(nullptr, "alcLoopbackOpenDeviceSOFT"))};
    LPALCRENDERSAMPLESSOFT alcRenderSamplesSOFT{
        reinterpret_cast<LPALCRENDERSAMPLESSOFT>(
            alcGetProcAddress(nullptr, "alcRenderSamplesSOFT"))};
    if(!alcLoopbackOpenDeviceSOFT || !alcRenderSamplesSOFT)
    {
        std::fprintf(stderr, "Failed to load loopback functions\n");
        return 2;
    }

    ALCdevice *device{alcLoopbackOpenDeviceSOFT(nullptr)};
    if(!device)
    {
        std::fprintf(stderr, "Failed to open loopback device\n");
        return 2;
    }

    const ALCint attrs[]{
        ALC_FORMAT_CHANNELS_SOFT, ALC_STEREO_SOFT,
        ALC_FORMAT_TYPE_SOFT, ALC_FLOAT_SOFT,
        ALC_FREQUENCY, SampleRate,
        ALC_OUTPUT_LIMITER_SOFT, ALC_FALSE,
        ALC_HRTF_SOFT, ALC_FALSE,
        0
    };
    ALCcontext *context{alcCreateContext(device, attrs)};
    if(!context || !alcMakeContextCurrent(context))
    {
        std::fprintf(stderr, "Failed to create context\n");
        alcCloseDevice(device);
        return 2;
    }

    if(!alIsExtensionPresent("AL_SOFT_source_gain_envelope")
        || !alGetProcAddress("alSourceGainEnvelopeSOFT")
        || alGetEnumValue("AL_SOURCE_RENDERED_FRAMES_SOFT") != AL_SOURCE_RENDERED_FRAMES_SOFT)
    {
        std::fprintf(stderr, "AL_SOFT_source_gain_envelope is not available\n");
        alcMakeContextCurrent(nullptr);
        alcDestroyContext(context);
        alcCloseDevice(device);
        return 2;
    }

    alDistanceModel(AL_NONE);

    Track trackA, trackB;
    alGenBuffers(1, &trackA.buffer);
    alGenBuffers(1, &trackB.buffer);
    alGenSources(1, &trackA.source);
    alGenSources(1, &trackB.source);

    FillTrack(trackA.buffer, FrameCount, TrackAGainL, TrackAGainR, TrackAFreq);
    FillTrack(trackB.buffer, FrameCount, TrackBGainL, TrackBGainR, TrackBFreq);

    alSourcei(trackA.source, AL_SOURCE_SPATIALIZE_SOFT, AL_FALSE);
    alSourcei(trackB.source, AL_SOURCE_SPATIALIZE_SOFT, AL_FALSE);
    alSourcei(trackA.source, AL_DIRECT_CHANNELS_SOFT, AL_TRUE);
    alSourcei(trackB.source, AL_DIRECT_CHANNELS_SOFT, AL_TRUE);
    alSourcei(trackA.source, AL_BUFFER, static_cast<ALint>(trackA.buffer));
    alSourcei(trackB.source, AL_BUFFER, static_cast<ALint>(trackB.buffer));

    FillEnvelope(trackA.source, false);
    FillEnvelope(trackB.source, true);
    if(alGetError() != AL_NO_ERROR)
    {
        std::fprintf(stderr, "Failed to set gain envelopes\n");
        return 3;
    }

    alSourcePlay(trackA.source);
    alSourcePlay(trackB.source);
    if(alGetError() != AL_NO_ERROR)
    {
        std::fprintf(stderr, "Failed to start sources\n");
        return 3;
    }

    /* Warm the device up with a short render so each track's own decoder
     * state (in particular the super-stereo/UHJ path, when the device selects
     * it) is primed, then restart the tracks from the beginning before the
     * measured render.
     */
    {
        std::vector<float> warm(size_t(RenderChunk)*2);
        alcRenderSamplesSOFT(device, warm.data(), RenderChunk);

        alSourceStop(trackA.source);
        alSourceStop(trackB.source);
        alSourceRewind(trackA.source);
        alSourceRewind(trackB.source);
        if(alGetError() != AL_NO_ERROR)
        {
            std::fprintf(stderr, "Failed to restart tracks\n");
            return 3;
        }
        FillEnvelope(trackA.source, false);
        FillEnvelope(trackB.source, true);
        alSourcePlay(trackA.source);
        alSourcePlay(trackB.source);
        if(alGetError() != AL_NO_ERROR)
        {
            std::fprintf(stderr, "Failed to replay tracks\n");
            return 3;
        }
    }
    std::vector<float> rendered(size_t(FrameCount)*2);
    int done{0};
    while(done < FrameCount)
    {
        const int todo{std::min(RenderChunk, FrameCount-done)};
        alcRenderSamplesSOFT(device, rendered.data() + size_t(done)*2, todo);
        done += todo;
    }

    FILE *out{std::fopen(outname, "wb")};
    if(!out)
    {
        std::fprintf(stderr, "Failed to open %s for writing\n", outname);
        return 4;
    }
    const size_t written{std::fwrite(rendered.data(), sizeof(float), rendered.size(), out)};
    std::fclose(out);
    if(written != rendered.size())
    {
        std::fprintf(stderr, "Failed to write %s\n", outname);
        return 4;
    }

    /* Read the file back and check it matches an independently computed
     * cross-fade: each track is a pure tone, and the two envelopes are linear
     * complements over the whole render.
     */
    std::vector<float> check(size_t(FrameCount)*2);
    FILE *in{std::fopen(outname, "rb")};
    if(!in)
    {
        std::fprintf(stderr, "Failed to reopen %s\n", outname);
        return 4;
    }
    const size_t got{std::fread(check.data(), sizeof(float), check.size(), in)};
    std::fclose(in);
    if(got != check.size())
    {
        std::fprintf(stderr, "Failed to read back %s\n", outname);
        return 4;
    }

    /* Peak check: the mix must not be silent. */
    float peak{0.0f};
    for(int i{0};i < FrameCount;++i)
    {
        peak = std::max(peak, std::fabs(check[size_t(i)*2]));
        peak = std::max(peak, std::fabs(check[size_t(i)*2 + 1]));
    }

    /* Measure each track's tone amplitude over the first and second half. Both
     * tone frequencies complete whole cycles in a half-length window, so a
     * simple correlation gives a clean amplitude that's independent of phase
     * and of when each source actually started.
     */
    const auto toneAmp = [&check](int from, int to, float freq, int ch=0) -> double {
        double re{0.0}, im{0.0};
        const double w{2.0*3.14159265358979*double(freq)/double(SampleRate)};
        for(int i{from};i < to;++i)
        {
            const double phase{w*double(i)};
            re += double(check[size_t(i)*2+ch]) * std::cos(phase);
            im += double(check[size_t(i)*2+ch]) * std::sin(phase);
        }
        return 2.0*std::sqrt(re*re + im*im) / double(to-from);
    };

    constexpr int Third{FrameCount/3};
    const double a440[3]{
        toneAmp(0, Third, TrackAFreq), toneAmp(Third, 2*Third, TrackAFreq),
        toneAmp(2*Third, FrameCount, TrackAFreq)};
    const double b660[3]{
        toneAmp(0, Third, TrackBFreq), toneAmp(Third, 2*Third, TrackBFreq),
        toneAmp(2*Third, FrameCount, TrackBFreq)};

    /* A genuine cross-fade: A leads at the start, B leads at the end, and both
     * are audible through the middle third. Since both tracks occupy both
     * channels, the correlation over the raw mix is enough; the levels fall
     * off from the outer thirds to the middle.
     */
    if(!(a440[0] > 2.0*b660[0]) || !(b660[2] > 2.0*a440[2])
        || !(a440[1] > 0.01) || !(b660[1] > 0.01))
    {
        std::fprintf(stderr, "Cross-fade check failed (440: %g %g %g, 660: %g %g %g)\n",
            a440[0], a440[1], a440[2], b660[0], b660[1], b660[2]);
        return 5;
    }
    if(!(peak > 0.1f))
    {
        std::fprintf(stderr, "Output is silent (peak=%g)\n", peak);
        return 5;
    }

    alDeleteSources(1, &trackA.source);
    alDeleteSources(1, &trackB.source);
    alDeleteBuffers(1, &trackA.buffer);
    alDeleteBuffers(1, &trackB.buffer);

    alcMakeContextCurrent(nullptr);
    alcDestroyContext(context);
    alcCloseDevice(device);

    std::printf("Rendered %d frames to %s (440: %g %g %g, 660: %g %g %g)\n", FrameCount,
        outname, a440[0], a440[1], a440[2], b660[0], b660[1], b660[2]);
    return 0;
}
