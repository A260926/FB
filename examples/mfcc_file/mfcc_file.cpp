#include "aquila/global.h"
#include "aquila/source/WaveFile.h"
#include "aquila/source/FramesCollection.h"
#include "aquila/transform/Mfcc.h"
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <string>

/**
 * Prints MFCC features for every frame of every channel of the given
 * WAVE files.
 *
 * Usage: mfcc_file FRAME_SIZE HOP FEATURES file.wav [file.wav ...]
 *
 * Output: one "# file ..." header per file, then one line per frame:
 * file index, channel index, frame index and the MFCC values.
 */
static void printChannelFeatures(const Aquila::SignalSource& source,
                                 int fileIndex, unsigned int channel,
                                 std::size_t frameSize, std::size_t hop,
                                 std::size_t numFeatures)
{
    Aquila::FramesCollection frames(source, frameSize, frameSize - hop);
    Aquila::Mfcc mfcc(frameSize);
    std::vector<double> values;
    std::size_t index = 0;
    for (auto& frame : frames)
    {
        // the output vector is reused across frames, so no per-frame
        // allocation is needed for the MFCC coefficients
        mfcc.calculate(frame, numFeatures, values);
        std::printf("%d %u %zu", fileIndex, channel, index);
        for (double v : values)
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
        Aquila::WaveFile left(filename, Aquila::LEFT);
        const unsigned short channels = left.getChannelsNum();
        std::printf("# file %d %s fs=%g bits=%u channels=%u samples=%zu\n",
                    f - 4, filename.c_str(), left.getSampleFrequency(),
                    left.getBitsPerSample(), channels, left.getSamplesCount());
        printChannelFeatures(left, f - 4, 0, frameSize, hop, numFeatures);
        if (channels == 2)
        {
            Aquila::WaveFile right(filename, Aquila::RIGHT);
            printChannelFeatures(right, f - 4, 1, frameSize, hop, numFeatures);
        }
    }
    return 0;
}
