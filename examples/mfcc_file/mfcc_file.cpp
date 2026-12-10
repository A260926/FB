#include "aquila/global.h"
#include "aquila/source/WaveFile.h"
#include "aquila/source/Frame.h"
#include "aquila/transform/Mfcc.h"
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

/**
 * Prints MFCC features for every frame of one channel of a WAVE file.
 *
 * The Mfcc instance and the output buffer are reused across all frames,
 * channels and files, so the per-frame work performs no heap allocation.
 *
 * @param source samples of a single channel
 * @param mfcc reusable MFCC calculator (set up for this frame size)
 * @param values reusable output buffer of at least numFeatures elements
 * @param fileIndex index of the file in the command line batch
 * @param channel channel index (0 = left, 1 = right)
 * @param frameSize samples per frame
 * @param hop number of samples between adjacent frames
 * @param numFeatures number of MFCC values per frame
 */
static void printChannelFeatures(const Aquila::SignalSource& source,
                                 Aquila::Mfcc& mfcc,
                                 std::vector<double>& values,
                                 int fileIndex, unsigned int channel,
                                 std::size_t frameSize, std::size_t hop,
                                 std::size_t numFeatures)
{
    const std::size_t sourceSize = source.getSamplesCount();
    std::size_t index = 0;
    for (std::size_t begin = 0; begin + frameSize <= sourceSize;
         begin += hop, ++index)
    {
        // Frame is a zero-copy view into the source, so constructing it
        // per iteration does not allocate any heap memory.
        Aquila::Frame frame(source, static_cast<unsigned int>(begin),
                            static_cast<unsigned int>(begin + frameSize));
        mfcc.calculate(frame, values.data(), numFeatures);
        std::printf("%d %u %zu", fileIndex, channel, index);
        for (double v : values)
        {
            std::printf(" %.10e", v);
        }
        std::printf("\n");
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

    // One calculator and one output buffer for the whole batch. The
    // calculator rebuilds its Mel filter bank only when the sample rate
    // changes between files.
    Aquila::Mfcc mfcc(frameSize);
    std::vector<double> values(numFeatures);

    for (int f = 4; f < argc; ++f)
    {
        const std::string filename(argv[f]);
        Aquila::WaveFile left(filename, Aquila::LEFT);
        const unsigned short channels = left.getChannelsNum();
        std::printf("# file %d %s fs=%g bits=%u channels=%u samples=%zu\n",
                    f - 4, filename.c_str(), left.getSampleFrequency(),
                    left.getBitsPerSample(), channels, left.getSamplesCount());
        printChannelFeatures(left, mfcc, values, f - 4, 0,
                             frameSize, hop, numFeatures);
        if (channels == 2)
        {
            Aquila::WaveFile right(filename, Aquila::RIGHT);
            printChannelFeatures(right, mfcc, values, f - 4, 1,
                                 frameSize, hop, numFeatures);
        }
    }
    return 0;
}
