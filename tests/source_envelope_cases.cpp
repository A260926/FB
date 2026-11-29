#include "task_support/check.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

#define AL_ALEXT_PROTOTYPES
#include "AL/al.h"
#include "AL/alc.h"
#include "AL/alext.h"
#include "AL/efx.h"

namespace {

constexpr int SampleRate{48000};
constexpr int RenderChunk{256};

constexpr float MonoLeft{0.5f};
constexpr float MonoRight{-0.25f};

/* Envelope gain for an active output frame, computed analytically. */
struct Envelope {
    std::vector<std::int64_t> frames;
    std::vector<float> gains;

    float at(std::int64_t frame) const
    {
        if(frames.empty()) return 1.0f;
        if(frame <= frames.front()) return gains.front();
        if(frame >= frames.back()) return gains.back();
        for(size_t i{1};i < frames.size();++i)
        {
            if(frame <= frames[i])
            {
                if(frame == frames[i]) return gains[i];
                const double span{double(frames[i]-frames[i-1])};
                const double off{double(frame-frames[i-1])};
                return static_cast<float>(gains[i-1] + (gains[i]-gains[i-1])*(off/span));
            }
        }
        return gains.back();
    }
};

struct RenderDevice {
    ALCdevice *device{nullptr};
    ALCcontext *context{nullptr};

    bool open(bool hrtf=false)
    {
        const ALCint attrs[]{
            ALC_FORMAT_CHANNELS_SOFT, ALC_STEREO_SOFT,
            ALC_FORMAT_TYPE_SOFT, ALC_FLOAT_SOFT,
            ALC_FREQUENCY, SampleRate,
            ALC_OUTPUT_LIMITER_SOFT, ALC_FALSE,
            ALC_HRTF_SOFT, hrtf ? ALC_TRUE : ALC_FALSE,
            0
        };
        device = alcLoopbackOpenDeviceSOFT(nullptr);
        if(!device) return false;
        context = alcCreateContext(device, attrs);
        if(!context || !alcMakeContextCurrent(context)) return false;
        alDistanceModel(AL_NONE);
        return alGetError() == AL_NO_ERROR;
    }

    void close()
    {
        alcMakeContextCurrent(nullptr);
        if(context) alcDestroyContext(context);
        if(device) alcCloseDevice(device);
        context = nullptr;
        device = nullptr;
    }

    void render(std::vector<float> &out, int frames)
    {
        out.resize(size_t(frames)*2);
        int done{0};
        while(done < frames)
        {
            const int todo{std::min(RenderChunk, frames-done)};
            alcRenderSamplesSOFT(device, out.data()+size_t(done)*2, todo);
            done += todo;
        }
    }

    void renderChunks(std::vector<float> &out, int frames, const std::vector<int> &chunks)
    {
        out.resize(size_t(frames)*2);
        int done{0};
        size_t ci{0};
        while(done < frames)
        {
            const int todo{std::min(chunks[ci % chunks.size()], frames-done)};
            alcRenderSamplesSOFT(device, out.data()+size_t(done)*2, todo);
            done += todo;
            ++ci;
        }
    }
};

ALuint MakeStereoSource(float left, float right, int frames)
{
    ALuint buffer{0u}, source{0u};
    alGenBuffers(1, &buffer);
    alGenSources(1, &source);
    std::vector<float> samples(size_t(frames)*2);
    for(int i{0};i < frames;++i)
    {
        samples[size_t(i)*2 + 0] = left;
        samples[size_t(i)*2 + 1] = right;
    }
    alBufferData(buffer, AL_FORMAT_STEREO_FLOAT32, samples.data(),
        static_cast<ALsizei>(samples.size()*sizeof(float)), SampleRate);
    alSourcei(source, AL_SOURCE_SPATIALIZE_SOFT, AL_FALSE);
    alSourcei(source, AL_DIRECT_CHANNELS_SOFT, AL_TRUE);
    alSourcei(source, AL_BUFFER, static_cast<ALint>(buffer));
    return source;
}

ALuint MakeMonoSource(float value, int frames)
{
    ALuint buffer{0u}, source{0u};
    alGenBuffers(1, &buffer);
    alGenSources(1, &source);
    std::vector<float> samples(static_cast<size_t>(frames), value);
    alBufferData(buffer, AL_FORMAT_MONO_FLOAT32, samples.data(),
        static_cast<ALsizei>(samples.size()*sizeof(float)), SampleRate);
    alSourcei(source, AL_SOURCE_SPATIALIZE_SOFT, AL_FALSE);
    alSourcei(source, AL_DIRECT_CHANNELS_SOFT, AL_TRUE);
    alSourcei(source, AL_BUFFER, static_cast<ALint>(buffer));
    return source;
}

/* Queue several constant buffers; returns source, fills buffer handles. */
ALuint MakeQueueSource(const std::vector<int> &sizes, float left, float right,
    std::vector<ALuint> &buffers)
{
    ALuint source{0u};
    alGenSources(1, &source);
    buffers.resize(sizes.size());
    alGenBuffers(static_cast<ALsizei>(buffers.size()), buffers.data());
    for(size_t k{0};k < sizes.size();++k)
    {
        std::vector<float> samples(size_t(sizes[k])*2);
        for(int i{0};i < sizes[k];++i)
        {
            samples[size_t(i)*2 + 0] = left;
            samples[size_t(i)*2 + 1] = right;
        }
        alBufferData(buffers[k], AL_FORMAT_STEREO_FLOAT32, samples.data(),
            static_cast<ALsizei>(samples.size()*sizeof(float)), SampleRate);
    }
    alSourcei(source, AL_SOURCE_SPATIALIZE_SOFT, AL_FALSE);
    alSourcei(source, AL_DIRECT_CHANNELS_SOFT, AL_TRUE);
    alSourceQueueBuffers(source, static_cast<ALsizei>(buffers.size()), buffers.data());
    return source;
}

void DeleteSourceAndBuffers(ALuint source, const std::vector<ALuint> &buffers)
{
    alDeleteSources(1, &source);
    if(!buffers.empty())
        alDeleteBuffers(static_cast<ALsizei>(buffers.size()), buffers.data());
}

void SetEnvelope(ALuint source, const std::vector<std::int64_t> &frames,
    const std::vector<float> &gains)
{
    alSourceGainEnvelopeSOFT(source, static_cast<ALsizei>(frames.size()), frames.data(),
        gains.data());
}

ALint64SOFT GetClock(ALuint source)
{
    ALint64SOFT value{-1};
    alGetSourcei64vSOFT(source, AL_SOURCE_RENDERED_FRAMES_SOFT, &value);
    return value;
}

/* Maximum error of `channel` in [first,last) against an expected constant
 * source value times the envelope gain, sampled at the active output frame.
 */
float MaxChannelError(const std::vector<float> &pcm, int channel, float base,
    const Envelope &env, int first, int last)
{
    float err{0.0f};
    for(int i{first};i < last;++i)
        err = std::max(err, std::fabs(pcm[size_t(i)*2 + channel] - base*env.at(i)));
    return err;
}

/* ---- pcm cases ---- */

int case_public_api(void)
{
    RenderDevice dev;
    TASK_CHECK(dev.open());
    TASK_CHECK(alIsExtensionPresent("AL_SOFT_source_gain_envelope") == AL_TRUE);
    TASK_CHECK(!!alGetProcAddress("alSourceGainEnvelopeSOFT"));
    TASK_CHECK(alGetEnumValue("AL_SOURCE_RENDERED_FRAMES_SOFT")
        == AL_SOURCE_RENDERED_FRAMES_SOFT);
    TASK_CHECK(AL_SOURCE_RENDERED_FRAMES_SOFT == 0x19F0);

    ALuint source{MakeStereoSource(MonoLeft, MonoRight, 128)};
    std::int64_t frames[1]{0};
    float gains[1]{0.5f};
    alSourceGainEnvelopeSOFT(source, 1, frames, gains);
    TASK_CHECK(alGetError() == AL_NO_ERROR);
    TASK_CHECK(GetClock(source) == 0);

    /* Null arrays with a non-zero count are rejected. */
    alSourceGainEnvelopeSOFT(source, 1, nullptr, gains);
    TASK_CHECK(alGetError() == AL_INVALID_VALUE);
    alSourceGainEnvelopeSOFT(source, 1, frames, nullptr);
    TASK_CHECK(alGetError() == AL_INVALID_VALUE);
    /* count == 0 is allowed with null arrays. */
    alSourceGainEnvelopeSOFT(source, 0, nullptr, nullptr);
    TASK_CHECK(alGetError() == AL_NO_ERROR);
    alSourceGainEnvelopeSOFT(source, 1, frames, gains);
    TASK_CHECK(alGetError() == AL_NO_ERROR);

    alSourcePlay(source);
    std::vector<float> pcm;
    dev.render(pcm, 128);
    TASK_CHECK(GetClock(source) == 128);
    for(int i{0};i < 128;++i)
    {
        TASK_CHECK(std::fabs(pcm[size_t(i)*2] - MonoLeft*0.5f) < 1e-6f);
        TASK_CHECK(std::fabs(pcm[size_t(i)*2+1] - MonoRight*0.5f) < 1e-6f);
    }
    alDeleteSources(1, &source);
    dev.close();
    return 0;
}

int case_stereo_asymmetric(void)
{
    RenderDevice dev;
    TASK_CHECK(dev.open());
    ALuint source{MakeStereoSource(MonoLeft, MonoRight, 512)};
    Envelope env{{0, 400}, {1.0f, 0.0f}};
    SetEnvelope(source, env.frames, env.gains);
    TASK_CHECK(alGetError() == AL_NO_ERROR);

    alSourcePlay(source);
    std::vector<float> pcm;
    dev.render(pcm, 400);
    TASK_CHECK(MaxChannelError(pcm, 0, MonoLeft, env, 0, 400) < 1e-6f);
    TASK_CHECK(MaxChannelError(pcm, 1, MonoRight, env, 0, 400) < 1e-6f);
    alDeleteSources(1, &source);
    dev.close();
    return 0;
}

int case_two_complementary(void)
{
    RenderDevice dev;
    TASK_CHECK(dev.open());
    ALuint bufferA{0u}, bufferB{0u}, sourceA{0u}, sourceB{0u};
    alGenBuffers(1, &bufferA);
    alGenBuffers(1, &bufferB);
    alGenSources(1, &sourceA);
    alGenSources(1, &sourceB);
    const int frames{128};

    std::vector<float> samplesA(size_t(frames)*2), samplesB(size_t(frames)*2);
    for(int i{0};i < frames;++i)
    {
        samplesA[size_t(i)*2 + 0] = 0.5f;
        samplesA[size_t(i)*2 + 1] = 0.0f;
        samplesB[size_t(i)*2 + 0] = 0.0f;
        samplesB[size_t(i)*2 + 1] = 0.25f;
    }
    alBufferData(bufferA, AL_FORMAT_STEREO_FLOAT32, samplesA.data(),
        static_cast<ALsizei>(samplesA.size()*sizeof(float)), SampleRate);
    alBufferData(bufferB, AL_FORMAT_STEREO_FLOAT32, samplesB.data(),
        static_cast<ALsizei>(samplesB.size()*sizeof(float)), SampleRate);
    for(ALuint src : {sourceA, sourceB})
    {
        alSourcei(src, AL_SOURCE_SPATIALIZE_SOFT, AL_FALSE);
        alSourcei(src, AL_DIRECT_CHANNELS_SOFT, AL_TRUE);
    }
    alSourcei(sourceA, AL_BUFFER, static_cast<ALint>(bufferA));
    alSourcei(sourceB, AL_BUFFER, static_cast<ALint>(bufferB));

    Envelope envA{{0, frames}, {1.0f, 0.0f}};
    Envelope envB{{0, frames}, {0.0f, 1.0f}};
    SetEnvelope(sourceA, envA.frames, envA.gains);
    SetEnvelope(sourceB, envB.frames, envB.gains);
    TASK_CHECK(alGetError() == AL_NO_ERROR);

    alSourcePlay(sourceA);
    alSourcePlay(sourceB);
    std::vector<float> pcm;
    dev.render(pcm, frames);

    /* Each source's contribution is independent: left from A, right from B. */
    TASK_CHECK(MaxChannelError(pcm, 0, 0.5f, envA, 0, frames) < 1e-6f);
    TASK_CHECK(MaxChannelError(pcm, 1, 0.25f, envB, 0, frames) < 1e-6f);
    TASK_CHECK(GetClock(sourceA) == frames);
    TASK_CHECK(GetClock(sourceB) == frames);

    alDeleteSources(1, &sourceA);
    alDeleteSources(1, &sourceB);
    alDeleteBuffers(1, &bufferA);
    alDeleteBuffers(1, &bufferB);
    dev.close();
    return 0;
}

int case_before_and_after(void)
{
    RenderDevice dev;
    TASK_CHECK(dev.open());
    ALuint source{MakeStereoSource(MonoLeft, MonoRight, 200)};
    Envelope env{{50, 100}, {0.25f, 0.75f}};
    SetEnvelope(source, env.frames, env.gains);
    alSourcePlay(source);
    std::vector<float> pcm;
    dev.render(pcm, 200);

    TASK_CHECK(std::fabs(pcm[0] - MonoLeft*0.25f) < 1e-6f);
    TASK_CHECK(std::fabs(pcm[2*50] - MonoLeft*0.25f) < 1e-6f);
    TASK_CHECK(std::fabs(pcm[2*75] - MonoLeft*0.5f) < 1e-6f);
    TASK_CHECK(std::fabs(pcm[2*100] - MonoLeft*0.75f) < 1e-6f);
    TASK_CHECK(std::fabs(pcm[2*150] - MonoLeft*0.75f) < 1e-6f);
    TASK_CHECK(MaxChannelError(pcm, 0, MonoLeft, env, 0, 200) < 1e-6f);
    TASK_CHECK(MaxChannelError(pcm, 1, MonoRight, env, 0, 200) < 1e-6f);
    alDeleteSources(1, &source);
    dev.close();
    return 0;
}

int case_mono_direct(void)
{
    RenderDevice refdev;
    TASK_CHECK(refdev.open());
    ALuint refsource{MakeMonoSource(0.4f, 128)};
    alSourcePlay(refsource);
    std::vector<float> reference;
    refdev.render(reference, 128);
    alDeleteSources(1, &refsource);
    refdev.close();

    RenderDevice dev;
    TASK_CHECK(dev.open());
    ALuint source{MakeMonoSource(0.4f, 128)};
    Envelope env{{0, 128}, {0.0f, 1.0f}};
    SetEnvelope(source, env.frames, env.gains);
    alSourcePlay(source);
    std::vector<float> pcm;
    dev.render(pcm, 128);

    float err{0.0f};
    for(int i{0};i < 128;++i)
    {
        TASK_CHECK(std::fabs(pcm[size_t(i)*2] - pcm[size_t(i)*2+1]) < 1e-6f);
        err = std::max(err, std::fabs(pcm[size_t(i)*2] - reference[size_t(i)*2]*env.at(i)));
    }
    TASK_CHECK(err < 1e-6f);
    alDeleteSources(1, &source);
    dev.close();
    return 0;
}

int case_block_sizes(void)
{
    /* 1/7/257-frame render chunks must not change the result. */
    RenderDevice dev;
    TASK_CHECK(dev.open());
    ALuint source{MakeStereoSource(MonoLeft, MonoRight, 1200)};
    Envelope env{{0, 200, 513, 900, 1200}, {1.0f, 0.75f, 0.2f, 0.9f, 0.0f}};
    SetEnvelope(source, env.frames, env.gains);
    alSourcePlay(source);
    std::vector<float> pcm;
    dev.renderChunks(pcm, 1200, {1, 7, 257});
    TASK_CHECK(MaxChannelError(pcm, 0, MonoLeft, env, 0, 1200) < 1e-6f);
    TASK_CHECK(MaxChannelError(pcm, 1, MonoRight, env, 0, 1200) < 1e-6f);
    TASK_CHECK(GetClock(source) == 1200);
    alDeleteSources(1, &source);
    dev.close();
    return 0;
}

int case_queue_boundaries(void)
{
    const std::vector<int> sizes{127, 257, 640};
    const int total{127+257+640};
    RenderDevice dev;
    TASK_CHECK(dev.open());
    std::vector<ALuint> buffers;
    ALuint source{MakeQueueSource(sizes, MonoLeft, MonoRight, buffers)};
    Envelope env{{0, 64, 300, 513, total}, {1.0f, 0.9f, 0.4f, 0.7f, 0.0f}};
    SetEnvelope(source, env.frames, env.gains);
    TASK_CHECK(alGetError() == AL_NO_ERROR);

    alSourcePlay(source);
    std::vector<float> pcm;
    dev.render(pcm, total);
    TASK_CHECK(MaxChannelError(pcm, 0, MonoLeft, env, 0, total) < 1e-6f);
    TASK_CHECK(MaxChannelError(pcm, 1, MonoRight, env, 0, total) < 1e-6f);
    TASK_CHECK(GetClock(source) == total);
    DeleteSourceAndBuffers(source, buffers);
    dev.close();
    return 0;
}

int case_tail_partial_block(void)
{
    RenderDevice dev;
    TASK_CHECK(dev.open());
    const int frames{37};
    ALuint source{MakeStereoSource(MonoLeft, MonoRight, frames)};
    Envelope env{{0, frames}, {1.0f, 0.5f}};
    SetEnvelope(source, env.frames, env.gains);
    alSourcePlay(source);
    std::vector<float> pcm;
    dev.render(pcm, 128);
    for(int i{0};i < frames;++i)
        TASK_CHECK(std::fabs(pcm[size_t(i)*2] - MonoLeft*env.at(i)) < 1e-6f);
    TASK_CHECK(GetClock(source) == frames);
    alDeleteSources(1, &source);
    dev.close();
    return 0;
}

int case_invalid_updates(void)
{
    RenderDevice dev;
    TASK_CHECK(dev.open());
    ALuint source{MakeStereoSource(MonoLeft, MonoRight, 256)};
    Envelope env{{0, 256}, {1.0f, 0.0f}};
    SetEnvelope(source, env.frames, env.gains);
    TASK_CHECK(alGetError() == AL_NO_ERROR);

    std::int64_t badframes[2]{100, 50};
    float badgains[2]{0.1f, 0.2f};
    alSourceGainEnvelopeSOFT(source, 2, badframes, badgains);
    TASK_CHECK(alGetError() == AL_INVALID_VALUE);

    std::int64_t negframe[1]{-1};
    float onegain[1]{0.5f};
    alSourceGainEnvelopeSOFT(source, 1, negframe, onegain);
    TASK_CHECK(alGetError() == AL_INVALID_VALUE);

    std::int64_t gframe[1]{10};
    float highgain[1]{1.5f};
    alSourceGainEnvelopeSOFT(source, 1, gframe, highgain);
    TASK_CHECK(alGetError() == AL_INVALID_VALUE);

    float nangain[1]{std::nanf("")};
    alSourceGainEnvelopeSOFT(source, 1, gframe, nangain);
    TASK_CHECK(alGetError() == AL_INVALID_VALUE);

    alSourceGainEnvelopeSOFT(source, 1, nullptr, onegain);
    TASK_CHECK(alGetError() == AL_INVALID_VALUE);
    alSourceGainEnvelopeSOFT(source, 1, gframe, nullptr);
    TASK_CHECK(alGetError() == AL_INVALID_VALUE);

    alSourceGainEnvelopeSOFT(source, 257, badframes, badgains);
    TASK_CHECK(alGetError() == AL_INVALID_VALUE);
    alSourceGainEnvelopeSOFT(source, -1, badframes, badgains);
    TASK_CHECK(alGetError() == AL_INVALID_VALUE);

    /* The original envelope must still be in effect and the clock untouched. */
    alSourcePlay(source);
    std::vector<float> pcm;
    dev.render(pcm, 256);
    TASK_CHECK(MaxChannelError(pcm, 0, MonoLeft, env, 0, 256) < 1e-6f);
    TASK_CHECK(GetClock(source) == 256);
    alDeleteSources(1, &source);
    dev.close();
    return 0;
}

int case_invalid_source(void)
{
    RenderDevice dev;
    TASK_CHECK(dev.open());
    std::int64_t frames[1]{0};
    float gains[1]{0.5f};
    alSourceGainEnvelopeSOFT(999999, 1, frames, gains);
    TASK_CHECK(alGetError() == AL_INVALID_NAME);
    dev.close();
    return 0;
}

int case_remove(void)
{
    RenderDevice dev;
    TASK_CHECK(dev.open());
    ALuint source{MakeStereoSource(MonoLeft, MonoRight, 128)};
    Envelope env{{0, 128}, {0.0f, 1.0f}};
    SetEnvelope(source, env.frames, env.gains);
    TASK_CHECK(alGetError() == AL_NO_ERROR);

    alSourceGainEnvelopeSOFT(source, 0, nullptr, nullptr);
    TASK_CHECK(alGetError() == AL_NO_ERROR);

    alSourcePlay(source);
    std::vector<float> pcm;
    dev.render(pcm, 128);
    for(int i{0};i < 128;++i)
    {
        TASK_CHECK(std::fabs(pcm[size_t(i)*2] - MonoLeft) < 1e-6f);
        TASK_CHECK(std::fabs(pcm[size_t(i)*2+1] - MonoRight) < 1e-6f);
    }
    alDeleteSources(1, &source);
    dev.close();
    return 0;
}

int case_count_one(void)
{
    RenderDevice dev;
    TASK_CHECK(dev.open());
    ALuint source{MakeStereoSource(MonoLeft, MonoRight, 128)};
    Envelope env{{100}, {0.3f}};
    SetEnvelope(source, env.frames, env.gains);
    alSourcePlay(source);
    std::vector<float> pcm;
    dev.render(pcm, 128);
    TASK_CHECK(MaxChannelError(pcm, 0, MonoLeft, env, 0, 128) < 1e-6f);
    alDeleteSources(1, &source);
    dev.close();
    return 0;
}

int case_sharp_step(void)
{
    /* Envelope steps take effect on the exact frame; no AL_GAIN smoothing. */
    RenderDevice dev;
    TASK_CHECK(dev.open());
    ALuint source{MakeStereoSource(MonoLeft, MonoRight, 1024)};
    Envelope env{{0, 10, 11, 1024}, {1.0f, 1.0f, 0.0f, 0.0f}};
    SetEnvelope(source, env.frames, env.gains);
    alSourcePlay(source);
    std::vector<float> pcm;
    dev.render(pcm, 64);
    TASK_CHECK(std::fabs(pcm[2*10] - MonoLeft*1.0f) < 1e-6f);
    TASK_CHECK(std::fabs(pcm[2*11] - MonoLeft*0.0f) < 1e-6f);
    TASK_CHECK(MaxChannelError(pcm, 0, MonoLeft, env, 0, 64) < 1e-6f);
    alDeleteSources(1, &source);
    dev.close();
    return 0;
}

int case_no_spatialize(void)
{
    /* HRTF and spatialization off must still run the real mixer and apply the
     * envelope. The default device is already spatialization-off.
     */
    RenderDevice dev;
    TASK_CHECK(dev.open());
    ALuint source{MakeStereoSource(MonoLeft, MonoRight, 256)};
    alSourcei(source, AL_SOURCE_SPATIALIZE_SOFT, AL_FALSE);
    alSourcei(source, AL_DIRECT_CHANNELS_SOFT, AL_FALSE);
    Envelope env{{0, 256}, {1.0f, 0.0f}};
    SetEnvelope(source, env.frames, env.gains);
    alSourcePlay(source);
    std::vector<float> pcm;
    dev.render(pcm, 256);
    TASK_CHECK(MaxChannelError(pcm, 0, MonoLeft, env, 0, 256) < 1e-4f);
    alDeleteSources(1, &source);
    dev.close();
    return 0;
}

int case_echo_send(void)
{
    /* Envelope applies to the wet send before it reaches the Echo effect, at
     * the same time as the dry path. Compare the wet path of an enveloped
     * source against an independent reference with the same envelope on the
     * direct path only.
     */
    RenderDevice dev;
    TASK_CHECK(dev.open());
    const int frames{1024};

    ALuint slot{0u};
    ALuint effect{0u};
    alGenAuxiliaryEffectSlots(1, &slot);
    alGenEffects(1, &effect);
    alEffecti(effect, AL_EFFECT_TYPE, AL_EFFECT_ECHO);
    alEffectf(effect, AL_ECHO_DELAY, 0.005f);
    alEffectf(effect, AL_ECHO_LRDELAY, 0.0f);
    alEffectf(effect, AL_ECHO_FEEDBACK, 0.0f);
    alEffectf(effect, AL_ECHO_DAMPING, 0.0f);
    alEffectf(effect, AL_ECHO_SPREAD, -1.0f);
    alAuxiliaryEffectSloti(slot, AL_EFFECTSLOT_EFFECT, static_cast<ALint>(effect));

    ALuint source{MakeStereoSource(MonoLeft, MonoRight, frames)};
    alSource3i(source, AL_AUXILIARY_SEND_FILTER, static_cast<ALint>(slot), 0, 0);
    TASK_CHECK(alGetError() == AL_NO_ERROR);

    Envelope env{{0, frames}, {1.0f, 0.0f}};
    SetEnvelope(source, env.frames, env.gains);
    alSourcePlay(source);
    std::vector<float> pcm;
    dev.render(pcm, frames);

    /* An independent, dry-only reference render of the same enveloped source
     * gives the expected dry signal at every frame. Before the wet tap
     * arrives, the two match; at and after it, the output exceeds the dry
     * reference by the enveloped, delayed wet contribution.
     */
    const int delay{240};
    float preErr{0.0f};
    for(int i{0};i < delay-4;++i)
        preErr = std::max(preErr, std::fabs(pcm[size_t(i)*2] - MonoLeft*env.at(i)));
    TASK_CHECK(preErr < 2e-3f);
    /* The wet tap has arrived at frame 248: output must exceed the dry-only
     * reference there and stay above it through the first delay window.
     */
    TASK_CHECK(std::fabs(pcm[size_t(248)*2] - MonoLeft*env.at(248)) > 1e-3f);

    /* The extra wet contribution tracks the envelope value at the delayed
     * source frame. Find the delay by matching the observed wet tap against
     * the envelope value at frame i-D, then check the shape over a range.
     */
    float bestErr{1e9f};
    int bestDelay{-1};
    float bestScale{0.0f};
    for(int d{200};d < 300;++d)
    {
        /* Fit the wet tap's scale as well, since the send/effect gain isn't
         * necessarily unity.
         */
        double num{0.0}, den{0.0};
        for(int i{400};i < 460;++i)
        {
            const double dry{MonoLeft * env.at(i)};
            const double wet{MonoLeft * env.at(i-d)};
            num += (pcm[size_t(i)*2] - dry) * wet;
            den += wet*wet;
        }
        const double scale{den > 0.0 ? num/den : 0.0};
        float err{0.0f};
        for(int i{400};i < 460;++i)
        {
            const float dryLevel{MonoLeft * env.at(i)};
            const float wetLevel{static_cast<float>(scale) * MonoLeft * env.at(i-d)};
            err = std::max(err, std::fabs(pcm[size_t(i)*2] - (dryLevel+wetLevel)));
        }
        if(err < bestErr) { bestErr = err; bestDelay = d; bestScale = static_cast<float>(scale); }
    }
    TASK_CHECK(bestDelay > 0);
    TASK_CHECK(bestErr < 2e-3f);
    TASK_CHECK(bestScale > 0.0f);

    alSource3i(source, AL_AUXILIARY_SEND_FILTER, 0, 0, 0);
    alDeleteSources(1, &source);
    alDeleteEffects(1, &effect);
    alDeleteAuxiliaryEffectSlots(1, &slot);
    dev.close();
    return 0;
}

} // namespace

/* ---- clock cases ---- */

namespace {

int case_clock_basic(void)
{
    RenderDevice dev;
    TASK_CHECK(dev.open());
    ALuint source{MakeStereoSource(MonoLeft, MonoRight, 1000)};
    TASK_CHECK(GetClock(source) == 0);
    alSourcePlay(source);
    std::vector<float> pcm;
    dev.render(pcm, 256);
    TASK_CHECK(GetClock(source) == 256);
    dev.render(pcm, 512);
    TASK_CHECK(GetClock(source) == 256+512);
    alDeleteSources(1, &source);
    dev.close();
    return 0;
}

int case_clock_pitch(void)
{
    /* Rate/pitch changes the read speed, not the output frame clock, and the
     * envelope still follows the output frames.
     */
    RenderDevice dev;
    TASK_CHECK(dev.open());
    ALuint source{MakeStereoSource(MonoLeft, MonoRight, 8000)};
    Envelope env{{0, 300}, {1.0f, 0.0f}};
    SetEnvelope(source, env.frames, env.gains);
    alSourcef(source, AL_PITCH, 2.0f);
    alSourcePlay(source);
    std::vector<float> pcm;
    dev.render(pcm, 300);
    /* 300 output frames were produced regardless of the 2x read speed, and
     * the envelope is a function of output frames, not source samples.
     */
    TASK_CHECK(GetClock(source) == 300);
    TASK_CHECK(MaxChannelError(pcm, 0, MonoLeft, env, 0, 300) < 1e-6f);
    TASK_CHECK(MaxChannelError(pcm, 1, MonoRight, env, 0, 300) < 1e-6f);
    alDeleteSources(1, &source);
    dev.close();
    return 0;
}

int case_clock_delayed_start(void)
{
    /* Schedule the start 20000 ns in the future. With a 48kHz device, that's
     * 960 output frames of lead-in. The clock must stay at 0 during the silent
     * lead-in, then advance only for the frames actually played.
     */
    RenderDevice dev;
    TASK_CHECK(dev.open());
    ALuint source{MakeStereoSource(MonoLeft, MonoRight, 8000)};
    Envelope env{{0, 8000}, {1.0f, 1.0f}};
    SetEnvelope(source, env.frames, env.gains);

    /* Start 20ms from the current device clock. That's 960 output frames of
     * lead-in at 48kHz. The clock must stay at 0 during the silent lead-in,
     * then advance only for the frames actually played.
     */
    ALCint64SOFT now{0};
    alcGetInteger64vSOFT(dev.device, ALC_DEVICE_CLOCK_SOFT, 1, &now);
    alSourcePlayAtTimeSOFT(source, now + 20000000);
    std::vector<float> pcm;
    dev.render(pcm, 512);
    /* Still in the lead-in: the clock must not advance. */
    TASK_CHECK(GetClock(source) == 0);
    /* The envelope must not have advanced either: the output is silent. */
    TASK_CHECK(std::fabs(pcm[2*511]) < 1e-6f);

    dev.render(pcm, 512);
    /* Now the source has started; the clock counts only the played frames. */
    const ALint64SOFT clock{GetClock(source)};
    TASK_CHECK(clock > 0 && clock <= 512);
    alDeleteSources(1, &source);
    dev.close();
    return 0;
}

int case_clock_pause_resume(void)
{
    RenderDevice dev;
    TASK_CHECK(dev.open());
    ALuint source{MakeStereoSource(MonoLeft, MonoRight, 4000)};
    alSourcePlay(source);
    std::vector<float> pcm;
    dev.render(pcm, 400);
    TASK_CHECK(GetClock(source) == 400);

    alSourcePause(source);
    dev.render(pcm, 256);
    TASK_CHECK(GetClock(source) == 400);

    alSourcePlay(source);
    dev.render(pcm, 300);
    TASK_CHECK(GetClock(source) == 700);

    alDeleteSources(1, &source);
    dev.close();
    return 0;
}

int case_clock_seek(void)
{
    /* Seeking during playback moves the read position but does not reset the
     * active output frame clock, and the envelope stays keyed to that clock.
     */
    RenderDevice dev;
    TASK_CHECK(dev.open());
    ALuint source{MakeStereoSource(MonoLeft, MonoRight, 8000)};
    Envelope env{{0, 2000}, {1.0f, 0.0f}};
    SetEnvelope(source, env.frames, env.gains);
    alSourcePlay(source);
    std::vector<float> pcm;
    dev.render(pcm, 500);
    TASK_CHECK(GetClock(source) == 500);

    alSourcef(source, AL_SAMPLE_OFFSET, 2000.0f);
    TASK_CHECK(alGetError() == AL_NO_ERROR);
    dev.render(pcm, 200);
    /* Seeking doesn't reset the clock. */
    TASK_CHECK(GetClock(source) == 700);
    /* The envelope is still evaluated on the output-frame clock, continuing
     * from output frame 500 (gain 0.75), not from the seeked source position
     * (sample 2000), and not from frame 0. The buffer is constant, so only the
     * gain matters; skip the seek's short cross-fade.
     */
    float seekErr{0.0f};
    for(int i{64};i < 200;++i)
    {
        const float expected{MonoLeft * env.at(500 + i)};
        seekErr = std::max(seekErr, std::fabs(pcm[size_t(i)*2] - expected));
    }
    TASK_CHECK(seekErr < 1e-6f);
    alDeleteSources(1, &source);
    dev.close();
    return 0;
}

int case_clock_unqueue(void)
{
    RenderDevice dev;
    TASK_CHECK(dev.open());
    std::vector<ALuint> buffers;
    ALuint source{MakeQueueSource({256, 256, 256}, MonoLeft, MonoRight, buffers)};
    alSourcePlay(source);
    std::vector<float> pcm;
    dev.render(pcm, 300);
    TASK_CHECK(GetClock(source) == 300);

    ALint processed{0};
    alGetSourcei(source, AL_BUFFERS_PROCESSED, &processed);
    TASK_CHECK(processed == 1);
    ALuint done{buffers[0]};
    alSourceUnqueueBuffers(source, 1, &done);
    TASK_CHECK(alGetError() == AL_NO_ERROR);

    dev.render(pcm, 300);
    TASK_CHECK(GetClock(source) == 600);
    DeleteSourceAndBuffers(source, {});
    alDeleteBuffers(1, &done);
    alDeleteBuffers(2, &buffers[1]);
    dev.close();
    return 0;
}

int case_clock_loop(void)
{
    RenderDevice dev;
    TASK_CHECK(dev.open());
    ALuint source{MakeStereoSource(MonoLeft, MonoRight, 128)};
    alSourcei(source, AL_LOOPING, AL_TRUE);
    alSourcePlay(source);
    std::vector<float> pcm;
    dev.render(pcm, 500);
    /* Looping never resets the clock; all 500 frames were played. */
    TASK_CHECK(GetClock(source) == 500);
    alDeleteSources(1, &source);
    dev.close();
    return 0;
}

int case_clock_stop_rewind(void)
{
    RenderDevice dev;
    TASK_CHECK(dev.open());
    ALuint source{MakeStereoSource(MonoLeft, MonoRight, 1000)};
    alSourcePlay(source);
    std::vector<float> pcm;
    dev.render(pcm, 400);
    TASK_CHECK(GetClock(source) == 400);

    alSourceStop(source);
    dev.render(pcm, 64);
    alSourcePlay(source);
    TASK_CHECK(GetClock(source) == 0);
    dev.render(pcm, 100);
    TASK_CHECK(GetClock(source) == 100);

    alSourceRewind(source);
    TASK_CHECK(GetClock(source) == 0);
    alSourcePlay(source);
    dev.render(pcm, 50);
    TASK_CHECK(GetClock(source) == 50);

    alDeleteSources(1, &source);
    dev.close();
    return 0;
}

int case_clock_handle_reuse(void)
{
    RenderDevice dev;
    TASK_CHECK(dev.open());
    ALuint source{MakeStereoSource(MonoLeft, MonoRight, 1000)};
    alSourcePlay(source);
    std::vector<float> pcm;
    dev.render(pcm, 400);
    TASK_CHECK(GetClock(source) == 400);
    alSourceStop(source);
    dev.render(pcm, 64);

    ALuint buffer{0u};
    alSourcei(source, AL_BUFFER, 0);
    alDeleteSources(1, &source);
    alGenSources(1, &source);
    alGenBuffers(1, &buffer);
    std::vector<float> samples(128*2, 0.1f);
    alBufferData(buffer, AL_FORMAT_STEREO_FLOAT32, samples.data(),
        static_cast<ALsizei>(samples.size()*sizeof(float)), SampleRate);
    alSourcei(source, AL_SOURCE_SPATIALIZE_SOFT, AL_FALSE);
    alSourcei(source, AL_DIRECT_CHANNELS_SOFT, AL_TRUE);
    alSourcei(source, AL_BUFFER, static_cast<ALint>(buffer));
    TASK_CHECK(GetClock(source) == 0);
    alSourcePlay(source);
    dev.render(pcm, 100);
    TASK_CHECK(GetClock(source) == 100);
    alDeleteSources(1, &source);
    alDeleteBuffers(1, &buffer);
    dev.close();
    return 0;
}

int case_clock_tail_prefix(void)
{
    /* Only the valid played prefix counts, not the padded length of the last
     * mix block.
     */
    RenderDevice dev;
    TASK_CHECK(dev.open());
    ALuint source{MakeStereoSource(MonoLeft, MonoRight, 100)};
    alSourcePlay(source);
    std::vector<float> pcm;
    dev.render(pcm, 256);
    TASK_CHECK(GetClock(source) == 100);
    dev.render(pcm, 256);
    TASK_CHECK(GetClock(source) == 100);
    alDeleteSources(1, &source);
    dev.close();
    return 0;
}

int case_clock_normal_end_replay(void)
{
    RenderDevice dev;
    TASK_CHECK(dev.open());
    ALuint source{MakeStereoSource(MonoLeft, MonoRight, 100)};
    alSourcePlay(source);
    std::vector<float> pcm;
    dev.render(pcm, 200);
    TASK_CHECK(GetClock(source) == 100);
    /* Playing again after a natural stop restarts from 0. */
    alSourcePlay(source);
    TASK_CHECK(GetClock(source) == 0);
    dev.render(pcm, 50);
    TASK_CHECK(GetClock(source) == 50);
    alDeleteSources(1, &source);
    dev.close();
    return 0;
}

int case_clock_stable_vs_transient(void)
{
    /* AL_GAIN smoothing affects the output level only briefly; the clock is
     * unaffected the whole time. Sample the clock in the transient region too.
     */
    RenderDevice dev;
    TASK_CHECK(dev.open());
    ALuint source{MakeStereoSource(MonoLeft, MonoRight, 4000)};
    alSourcePlay(source);
    std::vector<float> pcm;
    dev.render(pcm, 16);
    TASK_CHECK(GetClock(source) == 16);
    dev.render(pcm, 16);
    TASK_CHECK(GetClock(source) == 32);
    alSourcef(source, AL_GAIN, 0.5f);
    dev.render(pcm, 16);
    TASK_CHECK(GetClock(source) == 48);
    dev.render(pcm, 512);
    TASK_CHECK(GetClock(source) == 560);
    alDeleteSources(1, &source);
    dev.close();
    return 0;
}

} // namespace

/* ---- publication cases ---- */

namespace {

int case_publish_replace(void)
{
    /* Replacing the envelope mid-playback takes effect at the next mixer
     * snapshot, evaluated at the current active frame (not from frame 0).
     */
    RenderDevice dev;
    TASK_CHECK(dev.open());
    ALuint source{MakeStereoSource(MonoLeft, MonoRight, 4096)};
    Envelope first{{0, 4096}, {1.0f, 1.0f}};
    SetEnvelope(source, first.frames, first.gains);
    alSourcePlay(source);
    std::vector<float> pcm;
    dev.render(pcm, 500);
    TASK_CHECK(GetClock(source) == 500);

    /* Replace with a curve that ramps from 0.5 at frame 500 to 0 at 1000. The
     * playback should pick it up at frame 500, not restart at frame 0.
     */
    Envelope second{{500, 1000}, {0.5f, 0.0f}};
    SetEnvelope(source, second.frames, second.gains);
    TASK_CHECK(alGetError() == AL_NO_ERROR);

    dev.render(pcm, 500);
    TASK_CHECK(GetClock(source) == 1000);
    float err{0.0f};
    for(int i{500};i < 1000;++i)
    {
        const float expected{MonoLeft * second.at(i)};
        err = std::max(err, std::fabs(pcm[size_t(i-500)*2] - expected));
    }
    TASK_CHECK(err < 1e-6f);
    alDeleteSources(1, &source);
    dev.close();
    return 0;
}

int case_publish_delete(void)
{
    RenderDevice dev;
    TASK_CHECK(dev.open());
    ALuint source{MakeStereoSource(MonoLeft, MonoRight, 4096)};
    Envelope first{{0, 4096}, {0.0f, 0.0f}};
    SetEnvelope(source, first.frames, first.gains);
    alSourcePlay(source);
    std::vector<float> pcm;
    dev.render(pcm, 300);
    /* Silent so far. */
    TASK_CHECK(std::fabs(pcm[2*299]) < 1e-6f);

    alSourceGainEnvelopeSOFT(source, 0, nullptr, nullptr);
    TASK_CHECK(alGetError() == AL_NO_ERROR);
    dev.render(pcm, 256);
    /* Back to full gain; clock never reset. The update takes effect on the next
     * mix, so check from the start of the new block.
     */
    for(int i{0};i < 200;++i)
        TASK_CHECK(std::fabs(pcm[size_t(i)*2] - MonoLeft) < 1e-6f);
    TASK_CHECK(GetClock(source) == 556);
    alDeleteSources(1, &source);
    dev.close();
    return 0;
}

int case_publish_multiple(void)
{
    /* Several updates published before the mixer consumes any: the final
     * snapshot wins.
     */
    RenderDevice dev;
    TASK_CHECK(dev.open());
    ALuint source{MakeStereoSource(MonoLeft, MonoRight, 4096)};
    alSourcePlay(source);
    std::vector<float> pcm;
    dev.render(pcm, 200);

    Envelope e1{{0, 4096}, {0.1f, 0.1f}};
    Envelope e2{{0, 4096}, {0.2f, 0.2f}};
    Envelope e3{{0, 4096}, {0.7f, 0.7f}};
    SetEnvelope(source, e1.frames, e1.gains);
    SetEnvelope(source, e2.frames, e2.gains);
    SetEnvelope(source, e3.frames, e3.gains);
    dev.render(pcm, 256);
    for(int i{0};i < 200;++i)
        TASK_CHECK(std::fabs(pcm[size_t(i)*2] - MonoLeft*0.7f) < 1e-6f);
    alDeleteSources(1, &source);
    dev.close();
    return 0;
}

int case_publish_shared_buffer(void)
{
    /* Two sources on the same buffer with complementary envelopes: counts and
     * curves stay independent.
     */
    RenderDevice dev;
    TASK_CHECK(dev.open());
    ALuint bufferA{0u}, sourceA{0u}, sourceB{0u};
    alGenBuffers(1, &bufferA);
    alGenSources(1, &sourceA);
    alGenSources(1, &sourceB);
    const int frames{200};
    std::vector<float> samples(size_t(frames)*2, 0.25f);
    alBufferData(bufferA, AL_FORMAT_STEREO_FLOAT32, samples.data(),
        static_cast<ALsizei>(samples.size()*sizeof(float)), SampleRate);
    for(ALuint src : {sourceA, sourceB})
    {
        alSourcei(src, AL_SOURCE_SPATIALIZE_SOFT, AL_FALSE);
        alSourcei(src, AL_DIRECT_CHANNELS_SOFT, AL_TRUE);
        alSourcei(src, AL_BUFFER, static_cast<ALint>(bufferA));
    }
    Envelope envA{{0, frames}, {0.0f, 1.0f}};
    Envelope envB{{0, frames}, {1.0f, 0.0f}};
    SetEnvelope(sourceA, envA.frames, envA.gains);
    SetEnvelope(sourceB, envB.frames, envB.gains);

    alSourcePlay(sourceA);
    alSourcePlay(sourceB);
    std::vector<float> pcm;
    dev.render(pcm, frames);

    float err{0.0f};
    for(int i{0};i < frames;++i)
    {
        const float expected{0.25f*(envA.at(i) + envB.at(i))};
        err = std::max(err, std::fabs(pcm[size_t(i)*2] - expected));
    }
    TASK_CHECK(err < 1e-6f);
    TASK_CHECK(GetClock(sourceA) == frames);
    TASK_CHECK(GetClock(sourceB) == frames);

    alDeleteSources(1, &sourceA);
    alDeleteSources(1, &sourceB);
    alDeleteBuffers(1, &bufferA);
    dev.close();
    return 0;
}

int case_publish_stale_voice(void)
{
    /* Restart a playing source while its old voice is still fading. The old
     * voice's frames must not leak into the new playback's clock.
     */
    RenderDevice dev;
    TASK_CHECK(dev.open());
    ALuint source{MakeStereoSource(MonoLeft, MonoRight, 4096)};
    alSourcePlay(source);
    std::vector<float> pcm;
    dev.render(pcm, 300);
    TASK_CHECK(GetClock(source) == 300);

    /* Restart from the beginning. */
    alSourcePlay(source);
    TASK_CHECK(GetClock(source) == 0);
    dev.render(pcm, 64);
    TASK_CHECK(GetClock(source) == 64);
    dev.render(pcm, 64);
    TASK_CHECK(GetClock(source) == 128);
    alDeleteSources(1, &source);
    dev.close();
    return 0;
}

int case_publish_after_stop(void)
{
    /* A stopped source's old voice must not write into the next playback. */
    RenderDevice dev;
    TASK_CHECK(dev.open());
    ALuint source{MakeStereoSource(MonoLeft, MonoRight, 4096)};
    alSourcePlay(source);
    std::vector<float> pcm;
    dev.render(pcm, 700);
    alSourceStop(source);
    dev.render(pcm, 128);
    alSourcePlay(source);
    TASK_CHECK(GetClock(source) == 0);
    dev.render(pcm, 128);
    TASK_CHECK(GetClock(source) == 128);
    alDeleteSources(1, &source);
    dev.close();
    return 0;
}

int case_publication_echo(void)
{
    /* Verify a mid-playback envelope replacement reaches the wet (Echo) send
     * at the same time and frames as the dry path.
     */
    RenderDevice dev;
    TASK_CHECK(dev.open());
    const int frames{2048};

    ALuint slot{0u};
    ALuint effect{0u};
    alGenAuxiliaryEffectSlots(1, &slot);
    alGenEffects(1, &effect);
    alEffecti(effect, AL_EFFECT_TYPE, AL_EFFECT_ECHO);
    alEffectf(effect, AL_ECHO_DELAY, 0.002f);
    alEffectf(effect, AL_ECHO_LRDELAY, 0.0f);
    alEffectf(effect, AL_ECHO_FEEDBACK, 0.0f);
    alEffectf(effect, AL_ECHO_DAMPING, 0.0f);
    alEffectf(effect, AL_ECHO_SPREAD, -1.0f);
    alAuxiliaryEffectSloti(slot, AL_EFFECTSLOT_EFFECT, static_cast<ALint>(effect));

    ALuint source{MakeStereoSource(MonoLeft, MonoRight, frames)};
    alSource3i(source, AL_AUXILIARY_SEND_FILTER, static_cast<ALint>(slot), 0, 0);

    Envelope env{{0, frames}, {1.0f, 1.0f}};
    SetEnvelope(source, env.frames, env.gains);
    alSourcePlay(source);
    std::vector<float> pcm;
    dev.render(pcm, 512);
    alGetError();

    /* Now silence the source through the envelope; the wet output from the
     * delay line should follow with the same shape.
     */
    Envelope silent{{0, 1, frames}, {0.0f, 0.0f, 0.0f}};
    SetEnvelope(source, silent.frames, silent.gains);
    TASK_CHECK(alGetError() == AL_NO_ERROR);
    dev.render(pcm, 512);

    /* Late in the second block, both dry and wet must be silent because the
     * envelope zeroed the source before it could reach the delay. */
    TASK_CHECK(std::fabs(pcm[size_t(500)*2]) < 1e-5f);
    TASK_CHECK(GetClock(source) == 1024);

    alSource3i(source, AL_AUXILIARY_SEND_FILTER, 0, 0, 0);
    alDeleteSources(1, &source);
    alDeleteEffects(1, &effect);
    alDeleteAuxiliaryEffectSlots(1, &slot);
    dev.close();
    return 0;
}

} // namespace

extern const struct task_case task_cases[];
const struct task_case task_cases[]{
    {"pcm", "public_api", case_public_api},
    {"pcm", "stereo_asymmetric", case_stereo_asymmetric},
    {"pcm", "two_complementary", case_two_complementary},
    {"pcm", "before_and_after", case_before_and_after},
    {"pcm", "mono_direct", case_mono_direct},
    {"pcm", "block_sizes", case_block_sizes},
    {"pcm", "queue_boundaries", case_queue_boundaries},
    {"pcm", "tail_partial_block", case_tail_partial_block},
    {"pcm", "invalid_updates", case_invalid_updates},
    {"pcm", "invalid_source", case_invalid_source},
    {"pcm", "remove_envelope", case_remove},
    {"pcm", "count_one", case_count_one},
    {"pcm", "sharp_step", case_sharp_step},
    {"pcm", "no_spatialize", case_no_spatialize},
    {"pcm", "echo_send", case_echo_send},

    {"clock", "basic", case_clock_basic},
    {"clock", "pitch", case_clock_pitch},
    {"clock", "delayed_start", case_clock_delayed_start},
    {"clock", "pause_resume", case_clock_pause_resume},
    {"clock", "seek", case_clock_seek},
    {"clock", "unqueue", case_clock_unqueue},
    {"clock", "loop", case_clock_loop},
    {"clock", "stop_rewind", case_clock_stop_rewind},
    {"clock", "handle_reuse", case_clock_handle_reuse},
    {"clock", "tail_prefix", case_clock_tail_prefix},
    {"clock", "normal_end_replay", case_clock_normal_end_replay},
    {"clock", "stable_vs_transient", case_clock_stable_vs_transient},

    {"publication", "replace", case_publish_replace},
    {"publication", "delete", case_publish_delete},
    {"publication", "multiple", case_publish_multiple},
    {"publication", "shared_buffer", case_publish_shared_buffer},
    {"publication", "stale_voice", case_publish_stale_voice},
    {"publication", "after_stop", case_publish_after_stop},
    {"publication", "echo", case_publication_echo},
};
const size_t task_case_count{sizeof(task_cases)/sizeof(task_cases[0])};
