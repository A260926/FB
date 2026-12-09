#include "aquila/global.h"
#include "aquila/source/WaveFile.h"
#include "aquila/source/WaveFileHandler.h"
#include "aquila/source/FramesCollection.h"
#include "aquila/source/SignalSource.h"
#include "aquila/transform/Mfcc.h"
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <utility>
#include <vector>

/**
 * Prints MFCC features for every frame of one channel source.
 *
 * The FramesCollection owns only lightweight Frame views into the source
 * sample buffer; the Mfcc instance caches the Mel filter model and DCT
 * tables and reuses its work buffers, and @p features is reused across
 * frames, so the per-frame loop performs no heap allocations.
 */
static void printChannelFeatures(const Aquila::SignalSource& source,
                                 int fileIndex, unsigned int channel,
                                 std::size_t frameSize, std::size_t hop,
                                 std::size_t numFeatures,
                                 Aquila::Mfcc& mfcc,
                                 std::vector<double>& features)
{
    Aquila::FramesCollection frames(
        source, static_cast<unsigned int>(frameSize),
        static_cast<unsigned int>(frameSize - hop));
    std::size_t index = 0;
    for (const auto& frame : frames)
    {
        mfcc.calculateInto(frame, numFeatures, features);
        std::printf("%d %u %zu", fileIndex, channel, index);
        for (double v : features)
        {
            std::printf(" %.10e", v);
        }
        std::printf("\n");
        ++index;
    }
}

int main(int argc, char *argv[])
{
    if (argc < 5)
    {
        std::fprintf(stderr,
            "Usage: mfcc_file FRAME_SIZE HOP FEATURES file.wav [file.wav ...]\n");
        return 1;
    }
    const std::size_t frameSize = std::strtoul(argv[1], nullptr, 10);
    const std::size_t hop = std::strtoul(argv[2], nullptr, 10);
    const std::size_t numFeatures = std::strtoul(argv[3], nullptr, 10);
    if (frameSize == 0 || hop == 0 || hop > frameSize || numFeatures == 0)
    {
        std::fprintf(stderr, "invalid frame parameters\n");
        return 1;
    }

    for (int f = 4; f < argc; ++f)
    {
        const std::string filename(argv[f]);

        // Load the file once and keep both decoded channels: the previous
        // version constructed one WaveFile per channel, re-reading and
        // re-decoding the whole file for stereo recordings.
        Aquila::WaveHeader header;
        Aquila::WaveFile::ChannelType leftSamples;
        Aquila::WaveFile::ChannelType rightSamples;
        Aquila::WaveFileHandler handler(filename);
        handler.readHeaderAndChannels(header, leftSamples, rightSamples);

        const unsigned short channels = header.Channels;
        const double sampleFrequency =
            static_cast<double>(header.SampFreq);

        std::printf("# file %d %s fs=%g bits=%u channels=%u samples=%zu\n",
                    f - 4, filename.c_str(), sampleFrequency,
                    header.BitsPerSamp, channels, leftSamples.size());

        // One MFCC calculator per file: the cached Mel model depends on
        // the file's sample frequency, while frame size and feature count
        // are fixed by the command line for the whole run.
        Aquila::Mfcc mfcc(frameSize, sampleFrequency);
        std::vector<double> features;

        // Move the decoded channel buffers into SignalSource views without
        // copying the sample data; FramesCollection frames point into them.
        Aquila::SignalSource leftSource(std::move(leftSamples),
                                        sampleFrequency);
        printChannelFeatures(leftSource, f - 4, 0, frameSize, hop,
                             numFeatures, mfcc, features);
        if (channels == 2)
        {
            Aquila::SignalSource rightSource(std::move(rightSamples),
                                             sampleFrequency);
            printChannelFeatures(rightSource, f - 4, 1, frameSize, hop,
                                 numFeatures, mfcc, features);
        }
    }
    return 0;
}
