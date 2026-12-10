#include "aquila/global.h"
#include "aquila/source/SignalSource.h"
#include "aquila/source/WaveFile.h"
#include "constants.h"
#include "UnitTest++/UnitTest++.h"
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <vector>

namespace
{
    /**
     * Writes a WAVE file with the given header and raw PCM bytes, so the
     * test controls exactly which bytes land in the data chunk.
     */
    void writeRawWave(const char* filename, Aquila::WaveHeader header,
                      const std::vector<unsigned char>& bytes)
    {
        std::ofstream fs(filename, std::ios::out | std::ios::binary);
        fs.write(reinterpret_cast<const char*>(&header), sizeof(header));
        fs.write(reinterpret_cast<const char*>(bytes.empty() ? nullptr : &bytes[0]),
                 static_cast<std::streamsize>(bytes.size()));
        fs.close();
    }

    Aquila::WaveHeader makeHeader(std::uint16_t channels,
                                  std::uint32_t sampleFrequency,
                                  std::uint16_t bitsPerSample,
                                  std::uint32_t waveSize)
    {
        Aquila::WaveHeader header;
        std::memset(&header, 0, sizeof(header));
        std::strncpy(header.RIFF, "RIFF", 4);
        std::strncpy(header.WAVE, "WAVE", 4);
        std::strncpy(header.fmt_, "fmt ", 4);
        std::strncpy(header.data, "data", 4);
        header.SubBlockLength = 16;
        header.formatTag = 1;
        header.Channels = channels;
        header.SampFreq = sampleFrequency;
        header.BitsPerSamp = bitsPerSample;
        header.BytesPerSamp = static_cast<std::uint16_t>(
            channels * bitsPerSample / 8);
        header.BytesPerSec = sampleFrequency * header.BytesPerSamp;
        header.WaveSize = waveSize;
        header.DataLength = waveSize + sizeof(Aquila::WaveHeader) - 8;
        return header;
    }
}

SUITE(WaveFile8bitDecoding)
{
    // 8-bit PCM stores unsigned bytes centered at 128; every adjacent byte
    // is a distinct sample, including for odd-length data.
    TEST(MonoSamplesFollowUnsigned8bitStandard)
    {
        const std::vector<unsigned char> bytes = {
            128, 200, 50, 0, 255, 130, 7, 128, 251
        };
        const short expected[9] = {0, 72, -78, -128, 127, 2, -121, 0, 123};
        writeRawWave(Aquila_TEST_WAVEFILE_OUTPUT_8BIT_MONO,
                     makeHeader(1, 16000, 8,
                                static_cast<std::uint32_t>(bytes.size())),
                     bytes);

        Aquila::WaveFile wav(Aquila_TEST_WAVEFILE_OUTPUT_8BIT_MONO);
        CHECK_EQUAL(9u, wav.getSamplesCount());
        for (std::size_t i = 0; i < wav.getSamplesCount(); ++i)
        {
            CHECK_EQUAL(expected[i], wav.sample(i));
        }
    }

    // In stereo files each sample frame is an interleaved left/right pair;
    // the RIGHT channel must return the second byte of every pair.
    TEST(StereoChannelsAreInterleavedLeftRightPairs)
    {
        const std::vector<unsigned char> bytes = {
            128, 200,  50,   0, 255, 130,  7, 128
        };
        const short expectedLeft[4]  = {0, -78, 127, -121};
        const short expectedRight[4] = {72, -128, 2, 0};
        writeRawWave(Aquila_TEST_WAVEFILE_OUTPUT_8BIT_STEREO,
                     makeHeader(2, 16000, 8,
                                static_cast<std::uint32_t>(bytes.size())),
                     bytes);

        Aquila::WaveFile left(Aquila_TEST_WAVEFILE_OUTPUT_8BIT_STEREO,
                              Aquila::LEFT);
        Aquila::WaveFile right(Aquila_TEST_WAVEFILE_OUTPUT_8BIT_STEREO,
                               Aquila::RIGHT);
        CHECK_EQUAL(4u, left.getSamplesCount());
        CHECK_EQUAL(4u, right.getSamplesCount());
        for (std::size_t i = 0; i < 4; ++i)
        {
            CHECK_EQUAL(expectedLeft[i], left.sample(i));
            CHECK_EQUAL(expectedRight[i], right.sample(i));
        }
    }

    // Saving an 8-bit source and reading it back must preserve every
    // sample, including values at both ends of the dynamic range.
    TEST(SaveAndReloadRoundtripsSampleValues)
    {
        Aquila::WaveFile original(Aquila_TEST_WAVEFILE_8B_MONO);
        Aquila::WaveFile::save(original, Aquila_TEST_WAVEFILE_OUTPUT);
        Aquila::WaveFile reloaded(Aquila_TEST_WAVEFILE_OUTPUT);

        CHECK_EQUAL(8, reloaded.getBitsPerSample());
        CHECK_EQUAL(original.getSamplesCount(), reloaded.getSamplesCount());
        for (std::size_t i = 0; i < original.getSamplesCount(); ++i)
        {
            CHECK_EQUAL(original.sample(i), reloaded.sample(i));
        }
    }
}
