/*############################################################################*/
/*#                                                                          #*/
/*#  translate_recording.cpp                                                 #*/
/*#                                                                          #*/
/*#  Example: synthesize a multi-directional ACN/SN3D recording, move the    #*/
/*#  Ambisonics listening origin with spaudio::AmbisonicTranslator for       #*/
/*#  several displacements (zero/lateral/two non-collinear), write the       #*/
/*#  non-zero before/after sample values to .task-build/translation.csv and  #*/
/*#  render the shifted scene through the existing AmbisonicDecoder to       #*/
/*#  stereo float PCM.                                                       #*/
/*#                                                                          #*/
/*#  Build (as task_support/run.sh target does):                             #*/
/*#    c++ -std=c++14 -Iinclude -I.task-build/lib/include \                  #*/
/*#      examples/translate_recording.cpp .task-build/lib/libspatialaudio.a \*/
/*#      -o .task-build/example                                              #*/
/*############################################################################*/

#include "AmbisonicTranslator.h"
#include "AmbisonicEncoder.h"
#include "AmbisonicDecoder.h"
#include "BFormat.h"
#include "Coordinates.h"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <string>
#include <vector>

namespace {

constexpr unsigned kOrder = 3;
constexpr unsigned kChannels = (kOrder + 1) * (kOrder + 1); // 16 ACN/SN3D
constexpr unsigned kSampleRate = 48000;
constexpr unsigned kBlock = 512;
constexpr unsigned kRecordingFrames = 49152; // 96 blocks of 512 (~1.024 s)
constexpr double kMaxRadius = 0.1;          // metres
constexpr double kSpeedOfSound = 343.0;     // m/s
constexpr double kPi = 3.14159265358979323846;

int fail(const char* message)
{
    std::fprintf(stderr, "TRANSLATE_RECORDING_FAIL: %s\n", message);
    return 1;
}

struct SourceSpec
{
    float azimuth;   // radians, 0 = front (+X), +pi/2 = left (+Y)
    float elevation; // radians, + = up (+Z)
    double frequencyHz;
    float gain;
};

// Synthesize a non-trivial multi-directional 3rd-order ACN/SN3D recording with
// production AmbisonicEncoder instances. The four source directions are
// mutually non-collinear (front, left, back-right/up, upper-left).
bool buildRecording(spaudio::BFormat& recording)
{
    if (!recording.Configure(kOrder, true, kRecordingFrames))
        return false;

    const SourceSpec sources[] = {
        { 0.0f,          0.0f, 220.0, 0.30f }, // front
        { 1.5707963f,    0.0f, 330.0, 0.26f }, // left (+Y)
        { -2.2f,         0.5f, 440.0, 0.22f }, // back-right and above
        { 2.0f,          0.9f, 550.0, 0.18f }  // upper-left
    };

    for (const SourceSpec& spec : sources)
    {
        std::vector<float> mono(kRecordingFrames);
        for (unsigned n = 0; n < kRecordingFrames; ++n)
        {
            const double t = static_cast<double>(n) / static_cast<double>(kSampleRate);
            const double vibrato = 1.0 + 0.004 * std::sin(2.0 * kPi * 5.0 * t);
            const double envelope = 0.8 + 0.2 * std::sin(2.0 * kPi * 0.7 * t);
            mono[n] = spec.gain * static_cast<float>(
                std::sin(2.0 * kPi * spec.frequencyHz * vibrato * t) * envelope);
        }

        spaudio::AmbisonicEncoder encoder;
        if (!encoder.Configure(kOrder, true, kSampleRate, 0.f))
            return false;
        spaudio::PolarPosition<float> position;
        position.azimuth = spec.azimuth;
        position.elevation = spec.elevation;
        position.distance = 1.0f;
        encoder.SetPosition(position);

        if (spec.frequencyHz == 220.0)
            encoder.Process(mono.data(), kRecordingFrames, &recording);
        else
            encoder.ProcessAccumul(mono.data(), kRecordingFrames, &recording);
    }
    return true;
}

struct Scenario
{
    const char* tag;
    double displacement[3]; // x=front, y=left, z=up, metres
};

struct ChannelPeak
{
    double magnitude = 0.0;
    double signedValue = 0.0;
    unsigned frame = 0;
};

ChannelPeak findPeak(const float* channel, unsigned frames)
{
    ChannelPeak peak;
    for (unsigned n = 0; n < frames; ++n)
    {
        const double value = static_cast<double>(channel[n]);
        if (std::fabs(value) > peak.magnitude)
        {
            peak.magnitude = std::fabs(value);
            peak.signedValue = value;
            peak.frame = n;
        }
    }
    return peak;
}

} // namespace

int main()
{
    spaudio::BFormat recording;
    if (!buildRecording(recording))
        return fail("failed to synthesize the multi-directional recording");

    // The scenarios cover: the normal non-zero (zero-shift) signal, a purely
    // lateral displacement (+Y = left), and two displacements that are not
    // collinear with each other (front-axis +X and a diagonal XYZ vector).
    const Scenario scenarios[] = {
        { "untranslated",    { 0.00, 0.00, 0.00 } },
        { "lateral_left",    { 0.00, 0.06, 0.00 } },
        { "shift_front_x",   { 0.05, 0.00, 0.00 } },
        { "shift_diagonal",  { 0.03, 0.04, 0.02 } }
    };

    std::ofstream csv(".task-build/translation.csv", std::ios::out | std::ios::trunc);
    if (!csv.is_open())
    {
        // Fallback for manual runs from another working directory.
        csv.open("translation.csv", std::ios::out | std::ios::trunc);
        if (!csv.is_open())
            return fail("cannot open .task-build/translation.csv for writing");
    }
    csv << "# libspatialaudio AmbisonicTranslator example\n";
    csv << "# order=" << kOrder << " sample_rate=" << kSampleRate
        << " max_radius_m=" << kMaxRadius << " speed_of_sound=" << kSpeedOfSound << "\n";
    csv << "scenario,displacement_x_m,displacement_y_m,displacement_z_m,"
           "stage,channel,frame,value\n";

    spaudio::AmbisonicDecoder decoder;
    if (!decoder.Configure(kOrder, true, kBlock, kSampleRate,
                           spaudio::Amblib_SpeakerSetUps::kAmblib_Stereo))
        return fail("AmbisonicDecoder stereo configuration failed");
    if (decoder.GetSpeakerCount() != 2)
        return fail("stereo decoder did not expose two speakers");

    unsigned renderFrames = 0;
    double stereoPeakL = 0.0, stereoPeakR = 0.0;
    unsigned csvRows = 0;

    spaudio::BFormat inBlock;
    spaudio::BFormat translatedBlock;
    if (!inBlock.Configure(kOrder, true, kBlock))
        return fail("input block BFormat configuration failed");
    if (!translatedBlock.Configure(kOrder, true, kBlock))
        return fail("output block BFormat configuration failed");

    for (const Scenario& scenario : scenarios)
    {
        const double* d = scenario.displacement;
        const double displacementLength = std::sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
        if (!(std::isfinite(displacementLength) && displacementLength <= kMaxRadius))
            return fail("scenario displacement out of range");

        // Prepare an independent coefficient-owning kernel for this shift.
        spaudio::AmbisonicTranslationKernel kernel;
        if (!spaudio::AmbisonicTranslationKernel::Prepare(
                kOrder, kSampleRate, kMaxRadius, d, kernel, kSpeedOfSound))
            return fail("kernel preparation failed");
        const unsigned D = kernel.GetDelayFrames();
        const unsigned tapCount = kernel.GetTapCount();
        if (tapCount != 2 * D + 1)
            return fail("kernel tap count inconsistent with D");

        // Hand the kernel to the processor between Process calls (F=0: the
        // example switches per scenario; the contract checks cover fades).
        spaudio::AmbisonicTranslator translator;
        if (!translator.Configure(kOrder, true, kBlock, kSampleRate, kMaxRadius,
                                  kSpeedOfSound))
            return fail("translator configuration failed");
        if (!translator.ReplaceKernel(kernel, 0))
            return fail("kernel hand-over failed");

        // Flush the 2D-tap FIR tail with 2D zero frames, padded to block size.
        const unsigned flushBlocks = (2 * D + kBlock - 1) / kBlock;
        const unsigned streamFrames = kRecordingFrames + flushBlocks * kBlock;
        const unsigned totalBlocks = streamFrames / kBlock;
        if (streamFrames % kBlock != 0)
            return fail("stream length not block aligned");

        std::vector<float> stereoL(streamFrames, 0.0f);
        std::vector<float> stereoR(streamFrames, 0.0f);
        const bool renderThisScenario = std::string(scenario.tag) == "shift_diagonal";

        ChannelPeak afterPeak[kChannels];
        for (unsigned c = 0; c < kChannels; ++c)
            afterPeak[c] = ChannelPeak();

        for (unsigned blockIndex = 0; blockIndex < totalBlocks; ++blockIndex)
        {
            const unsigned pos = blockIndex * kBlock;
            if (pos < kRecordingFrames)
            {
                for (unsigned c = 0; c < kChannels; ++c)
                {
                    const float* source = recording.GetChannelPointer(c);
                    float* destination = inBlock.GetChannelPointer(c);
                    for (unsigned j = 0; j < kBlock; ++j)
                        destination[j] = source[pos + j];
                }
            }
            else
            {
                // Caller-supplied zero tail (at least 2D frames of zeros).
                for (unsigned c = 0; c < kChannels; ++c)
                    std::memset(inBlock.GetChannelPointer(c), 0, kBlock * sizeof(float));
            }

            translator.Process(&inBlock, &translatedBlock, kBlock);

            if (pos < kRecordingFrames)
            {
                const unsigned available =
                    std::min(kBlock, kRecordingFrames - pos);
                for (unsigned c = 0; c < kChannels; ++c)
                {
                    const float* channel = translatedBlock.GetChannelPointer(c);
                    for (unsigned j = 0; j < available; ++j)
                    {
                        const double value = static_cast<double>(channel[j]);
                        if (std::fabs(value) > afterPeak[c].magnitude)
                        {
                            afterPeak[c].magnitude = std::fabs(value);
                            afterPeak[c].signedValue = value;
                            afterPeak[c].frame = pos + j;
                        }
                    }
                }
            }

            if (renderThisScenario)
            {
                float* decoderOutput[2] = {
                    stereoL.data() + pos,
                    stereoR.data() + pos
                };
                decoder.Process(&translatedBlock, kBlock, decoderOutput);
            }
        }

        // Record the non-zero before/after peak values for every channel.
        for (unsigned c = 0; c < kChannels; ++c)
        {
            const ChannelPeak before = findPeak(recording.GetChannelPointer(c),
                                               kRecordingFrames);
            if (!(before.magnitude > 1e-10) || !(afterPeak[c].magnitude > 1e-10))
                return fail("expected non-zero before/after peak for every channel");

            csv << scenario.tag << ',' << d[0] << ',' << d[1] << ',' << d[2]
                << ",before," << c << ',' << before.frame << ',' << before.signedValue << '\n';
            csv << scenario.tag << ',' << d[0] << ',' << d[1] << ',' << d[2]
                << ",after," << c << ',' << afterPeak[c].frame << ','
                << afterPeak[c].signedValue << '\n';
            csvRows += 2;
        }

        std::printf("scenario %-15s d=(%+.2f,%+.2f,%+.2f) D=%u streamFrames=%u "
                    "afterWPeak=%.4f\n",
                    scenario.tag, d[0], d[1], d[2], D, streamFrames,
                    afterPeak[0].magnitude);

        if (renderThisScenario)
        {
            renderFrames = streamFrames;
            for (float v : stereoL)
            {
                if (!std::isfinite(static_cast<double>(v)))
                    return fail("non-finite left stereo PCM");
                stereoPeakL = std::max(stereoPeakL, std::fabs(static_cast<double>(v)));
            }
            for (float v : stereoR)
            {
                if (!std::isfinite(static_cast<double>(v)))
                    return fail("non-finite right stereo PCM");
                stereoPeakR = std::max(stereoPeakR, std::fabs(static_cast<double>(v)));
            }
            if (!(stereoPeakL > 1e-3) || !(stereoPeakR > 1e-3))
                return fail("stereo decoder output is silent");
            std::printf("stereo render peaks L=%.4f R=%.4f frames=%u\n",
                        stereoPeakL, stereoPeakR, renderFrames);
        }
    }

    csv.close();
    if (csvRows < 64)
        return fail("CSV did not contain enough non-zero value rows");
    if (renderFrames == 0)
        return fail("no stereo render was produced");

    std::printf("translation CSV rows written to .task-build/translation.csv\n");
    std::printf("TRANSLATION_RENDER_OK frames=%u\n", renderFrames);
    return 0;
}
