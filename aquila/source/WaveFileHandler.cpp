/**
 * @file WaveFileHandler.cpp
 *
 * A utility class to handle loading and saving of .wav files.
 *
 * This file is part of the Aquila DSP library.
 * Aquila is free software, licensed under the MIT/X11 License. A copy of
 * the license is provided with the library in the LICENSE file.
 *
 * @package Aquila
 * @version 3.0.0-dev
 * @author Zbigniew Siciarz
 * @date 2007-2014
 * @license http://www.opensource.org/licenses/mit-license.php MIT
 * @since 3.0.0
 */

#include "WaveFileHandler.h"
#include "WaveFile.h"
#include <cstdint>
#include <cstring>
#include <fstream>
#include <stdexcept>
#include <vector>

namespace Aquila
{
    namespace
    {
        /**
         * Reads a little-endian 16-bit value from raw WAV bytes.
         */
        std::uint16_t le16(const unsigned char* p)
        {
            return static_cast<std::uint16_t>(
                p[0] | (static_cast<std::uint16_t>(p[1]) << 8));
        }

        /**
         * Reads a little-endian 32-bit value from raw WAV bytes.
         */
        std::uint32_t le32(const unsigned char* p)
        {
            return static_cast<std::uint32_t>(p[0]) |
                   (static_cast<std::uint32_t>(p[1]) << 8) |
                   (static_cast<std::uint32_t>(p[2]) << 16) |
                   (static_cast<std::uint32_t>(p[3]) << 24);
        }
    }

    /**
     * Create the handler and tell it which file to read later.
     *
     * @param filename .wav file name
     */
    WaveFileHandler::WaveFileHandler(const std::string& filename):
        m_filename(filename)
    {
    }

    /**
     * Reads WAVE header and audio channel data from file.
     *
     * The RIFF chunk structure is walked instead of assuming a fixed
     * 44-byte header: extra chunks (LIST, fact, ...) and non-standard
     * chunk ordering are handled, and the data chunk is located by its
     * chunk id. Sample bytes are decoded explicitly in little-endian
     * order, so 8-bit unsigned PCM (centered by subtracting 128) and
     * 16-bit signed PCM are interpreted correctly on any platform.
     *
     * @param header reference to header instance which will be filled
     * @param leftChannel reference to left audio channel
     * @param rightChannel reference to right audio channel
     */
    void WaveFileHandler::readHeaderAndChannels(WaveHeader &header,
        WaveFile::ChannelType& leftChannel, WaveFile::ChannelType& rightChannel)
    {
        std::ifstream fs(m_filename.c_str(), std::ios::in | std::ios::binary);
        if (!fs.is_open())
        {
            throw std::runtime_error(
                "Aquila WaveFile: cannot open file: " + m_filename);
        }

        // Start from a clean header and keep the on-disk magic fields
        // populated so the WaveHeader layout remains meaningful.
        std::memset(&header, 0, sizeof(header));
        std::memcpy(header.RIFF, "RIFF", 4);
        std::memcpy(header.WAVE, "WAVE", 4);
        std::memcpy(header.fmt_, "fmt ", 4);
        std::memcpy(header.data, "data", 4);

        std::vector<unsigned char> rawData;
        bool parsed = false;

        char riffHeader[12];
        fs.read(riffHeader, sizeof(riffHeader));
        if (fs &&
            0 == std::memcmp(riffHeader, "RIFF", 4) &&
            0 == std::memcmp(riffHeader + 8, "WAVE", 4))
        {
            header.DataLength = le32(
                reinterpret_cast<const unsigned char*>(riffHeader) + 4);

            while (fs)
            {
                char chunkHeader[8];
                fs.read(chunkHeader, sizeof(chunkHeader));
                if (!fs)
                {
                    break;
                }
                const unsigned char* chunkBytes =
                    reinterpret_cast<const unsigned char*>(chunkHeader);
                const std::uint32_t chunkSize = le32(chunkBytes + 4);

                if (0 == std::memcmp(chunkHeader, "fmt ", 4))
                {
                    std::vector<unsigned char> fmt(chunkSize);
                    if (chunkSize > 0)
                    {
                        fs.read(reinterpret_cast<char*>(fmt.data()), chunkSize);
                    }
                    if (chunkSize >= 16)
                    {
                        header.formatTag = static_cast<std::uint16_t>(le16(fmt.data() + 0));
                        header.Channels = static_cast<std::uint16_t>(le16(fmt.data() + 2));
                        header.SampFreq = le32(fmt.data() + 4);
                        header.BytesPerSec = le32(fmt.data() + 8);
                        header.BytesPerSamp = static_cast<std::uint16_t>(le16(fmt.data() + 12));
                        header.BitsPerSamp = static_cast<std::uint16_t>(le16(fmt.data() + 14));
                        header.SubBlockLength = chunkSize;

                        // WAVE_FORMAT_EXTENSIBLE carries the real PCM
                        // format tag in the first two bytes of the
                        // SubFormat GUID (fmt chunk offset 24).
                        if (0xFFFE == header.formatTag && chunkSize >= 26)
                        {
                            const std::uint16_t subFormatTag =
                                static_cast<std::uint16_t>(le16(fmt.data() + 24));
                            if (1 == subFormatTag)
                            {
                                header.formatTag = 1;
                            }
                        }
                    }
                    // Chunks are word-aligned: odd sizes have a pad byte.
                    if (chunkSize & 1u)
                    {
                        fs.seekg(1, std::ios::cur);
                    }
                }
                else if (0 == std::memcmp(chunkHeader, "data", 4))
                {
                    rawData.resize(chunkSize);
                    if (chunkSize > 0)
                    {
                        fs.read(reinterpret_cast<char*>(rawData.data()), chunkSize);
                    }
                    if (chunkSize & 1u)
                    {
                        fs.seekg(1, std::ios::cur);
                    }
                    parsed = (1 == header.formatTag &&
                              (8 == header.BitsPerSamp || 16 == header.BitsPerSamp) &&
                              (1 == header.Channels || 2 == header.Channels));
                    break;
                }
                else
                {
                    fs.seekg(static_cast<std::streamoff>(
                                 chunkSize + (chunkSize & 1u)),
                             std::ios::cur);
                }
            }
        }

        if (!parsed)
        {
            // Fallback for files that do not follow the RIFF chunk layout:
            // interpret the first 44 bytes as the classic WaveHeader and
            // read WaveSize bytes of raw sample data, as the original
            // loader did.
            fs.clear();
            fs.seekg(0, std::ios::beg);
            fs.read(reinterpret_cast<char*>(&header), sizeof(WaveHeader));
            if (!fs)
            {
                throw std::runtime_error(
                    "Aquila WaveFile: failed to read WAVE header: " + m_filename);
            }
            rawData.resize(header.WaveSize);
            fs.read(reinterpret_cast<char*>(rawData.data()), header.WaveSize);
        }
        fs.close();

        header.WaveSize = static_cast<std::uint32_t>(rawData.size());

        // Bytes per frame (the fmt block-alignment field). Derive it from
        // channel count and bit depth if the header field is unavailable.
        unsigned int bytesPerFrame = header.BytesPerSamp;
        if (0 == bytesPerFrame)
        {
            bytesPerFrame = header.Channels * header.BitsPerSamp / 8u;
        }
        const std::size_t channelSize =
            (bytesPerFrame > 0) ? rawData.size() / bytesPerFrame : 0;

        // initialize data channels (using right channel only in stereo mode)
        leftChannel.resize(channelSize);
        if (2 == header.Channels)
        {
            rightChannel.resize(channelSize);
        }

        // The decoders treat the buffer as the raw little-endian byte
        // stream of the data chunk.
        short* data = reinterpret_cast<short*>(rawData.data());

        // most important conversion happens right here
        if (16 == header.BitsPerSamp)
        {
            if (2 == header.Channels)
                decode16bitStereo(leftChannel, rightChannel, data, channelSize);
            else
                decode16bit(leftChannel, data, channelSize);
        }
        else
        {
            if (2 == header.Channels)
                decode8bitStereo(leftChannel, rightChannel, data, channelSize);
            else
                decode8bit(leftChannel, data, channelSize);
        }
    }

    /**
     * Saves the given signal source as a .wav file.
     *
     * @param source source of the data to save
     */
    void WaveFileHandler::save(const SignalSource& source)
    {
        WaveHeader header;
        createHeader(source, header);
        std::ofstream fs;
        fs.open(m_filename.c_str(), std::ios::out | std::ios::binary);
        fs.write((const char*)(&header), sizeof(WaveHeader));

        // Encode directly into a byte buffer, emitting samples in
        // standard little-endian PCM order.
        const std::size_t waveSize = header.WaveSize;
        std::vector<unsigned char> data(waveSize, 0);
        const std::size_t sampleCount = source.getSamplesCount();
        if (16 == header.BitsPerSamp)
        {
            for (std::size_t i = 0; i < sampleCount; ++i)
            {
                const std::int16_t sample =
                    static_cast<std::int16_t>(source.sample(i));
                data[2 * i] = static_cast<unsigned char>(
                    static_cast<std::uint16_t>(sample) & 0x00FFu);
                data[2 * i + 1] = static_cast<unsigned char>(
                    (static_cast<std::uint16_t>(sample) >> 8) & 0x00FFu);
            }
        }
        else
        {
            for (std::size_t i = 0; i < sampleCount && i < waveSize; ++i)
            {
                data[i] = encode8BitSample(source.sample(i));
            }
        }
        fs.write(reinterpret_cast<const char*>(data.data()),
                 static_cast<std::streamsize>(waveSize));

        fs.close();
    }


    /**
     * Populates a .wav file header with values obtained from the source.
     *
     * @param source data source
     * @param header the header which will be filled with correct parameters
     */
    void WaveFileHandler::createHeader(const SignalSource &source, WaveHeader &header)
    {
        std::uint32_t frequency = static_cast<std::uint32_t>(source.getSampleFrequency());
        // saving only mono files at the moment
        std::uint16_t channels = 1;
        std::uint16_t bitsPerSample = source.getBitsPerSample();
        // higher dynamic sources will be converted down to 16 bits per sample
        if (bitsPerSample > 16)
            bitsPerSample = 16;
        std::uint32_t bytesPerSec = frequency * channels * bitsPerSample / 8;
        std::uint32_t waveSize = source.getSamplesCount() * channels * bitsPerSample / 8;

        strncpy(header.RIFF, "RIFF", 4);
        // DataLength is the file size excluding first two header fields -
        // - RIFF and DataLength itself, which together take 8 bytes to store
        header.DataLength = waveSize + sizeof(WaveHeader) - 8;
        strncpy(header.WAVE, "WAVE", 4);
        strncpy(header.fmt_, "fmt ", 4);
        header.SubBlockLength = 16;
        header.formatTag = 1;
        header.Channels = channels;
        header.SampFreq = frequency;
        header.BytesPerSec = bytesPerSec;
        header.BytesPerSamp = header.Channels * bitsPerSample / 8;
        header.BitsPerSamp = bitsPerSample;
        strncpy(header.data, "data", 4);
        header.WaveSize = waveSize;
    }

    /**
     * Decodes 16 bit mono data into a suitable audio channel format.
     *
     * The raw buffer holds the file bytes in little-endian order; each
     * sample is a signed 16-bit two's complement value.
     *
     * @param channel a reference to audio channel
     * @param data raw data buffer (viewed as bytes)
     * @param channelSize expected number of samples in channel
     */
    void WaveFileHandler::decode16bit(WaveFile::ChannelType& channel, short* data, std::size_t channelSize)
    {
        const unsigned char* bytes = reinterpret_cast<const unsigned char*>(data);
        for (std::size_t i = 0; i < channelSize; ++i)
        {
            const std::uint16_t sample = le16(bytes + 2 * i);
            channel[i] = static_cast<double>(static_cast<std::int16_t>(sample));
        }
    }

    /**
     * Decodes 16 bit stereo data into two audio channels.
     *
     * Interleaved frames are L at bytes 4i/4i+1 and R at 4i+2/4i+3.
     *
     * @param leftChannel a reference to left audio channel
     * @param rightChannel a reference to right audio channel
     * @param data raw data buffer (viewed as bytes)
     * @param channelSize expected number of samples (same for both channels)
     */
    void WaveFileHandler::decode16bitStereo(WaveFile::ChannelType& leftChannel,
        WaveFile::ChannelType& rightChannel, short* data, std::size_t channelSize)
    {
        const unsigned char* bytes = reinterpret_cast<const unsigned char*>(data);
        for (std::size_t i = 0; i < channelSize; ++i)
        {
            leftChannel[i] = static_cast<double>(
                static_cast<std::int16_t>(le16(bytes + 4 * i)));
            rightChannel[i] = static_cast<double>(
                static_cast<std::int16_t>(le16(bytes + 4 * i + 2)));
        }
    }

    /**
     * Decodes 8 bit mono data into a suitable audio channel format.
     *
     * 8-bit WAV PCM is unsigned: byte value 128 is silence and the
     * centered sample is byte - 128 (range -128..127).
     *
     * @param channel a reference to audio channel
     * @param data raw data buffer (one byte per sample)
     * @param channelSize expected number of samples in channel
     */
    void WaveFileHandler::decode8bit(WaveFile::ChannelType& channel, short* data, std::size_t channelSize)
    {
        const unsigned char* bytes = reinterpret_cast<const unsigned char*>(data);
        for (std::size_t i = 0; i < channelSize; ++i)
        {
            channel[i] = static_cast<double>(bytes[i]) - 128.0;
        }
    }

    /**
     * Decodes 8 bit stereo data into two audio channels.
     *
     * Each interleaved frame occupies two consecutive bytes: the first
     * is the left sample and the second the right sample, both unsigned
     * and centered by subtracting 128.
     *
     * @param leftChannel a reference to left audio channel
     * @param rightChannel a reference to right audio channel
     * @param data raw data buffer
     * @param channelSize expected number of samples (same for both channels)
     */
    void WaveFileHandler::decode8bitStereo(WaveFile::ChannelType& leftChannel,
        WaveFile::ChannelType& rightChannel, short* data, std::size_t channelSize)
    {
        const unsigned char* bytes = reinterpret_cast<const unsigned char*>(data);
        for (std::size_t i = 0; i < channelSize; ++i)
        {
            leftChannel[i] = static_cast<double>(bytes[2 * i]) - 128.0;
            rightChannel[i] = static_cast<double>(bytes[2 * i + 1]) - 128.0;
        }
    }

    /**
     * Encodes the source data as an array of 16-bit values.
     *
     * @param source original signal source
     * @param data the data buffer to be written
     * @param dataSize size of the buffer
     */
    void WaveFileHandler::encode16bit(const SignalSource& source, short* data, std::size_t dataSize)
    {
        for (std::size_t i = 0; i < dataSize; ++i)
        {
            short sample = static_cast<short>(source.sample(i));
            data[i] = sample;
        }
    }

    /**
     * Encodes the source data as an array of 8-bit values packed in shorts.
     *
     * Each short holds two consecutive unsigned 8-bit samples: the even
     * sample in the low byte and the odd sample in the high byte, so that
     * writing the shorts as little-endian bytes yields the standard WAV
     * byte order.
     *
     * @param source original signal source
     * @param data the data buffer to be written
     * @param dataSize size of the buffer (number of packed shorts)
     */
    void WaveFileHandler::encode8bit(const SignalSource& source, short* data, std::size_t dataSize)
    {
        for (std::size_t i = 0; i < dataSize; ++i)
        {
            const unsigned char even = encode8BitSample(source.sample(2 * i));
            const unsigned char odd = encode8BitSample(source.sample(2 * i + 1));
            const std::uint16_t word = static_cast<std::uint16_t>(
                static_cast<std::uint16_t>(even) |
                (static_cast<std::uint16_t>(odd) << 8));
            data[i] = static_cast<short>(word);
        }
    }

    /**
     * Converts a centered double sample to an unsigned 8-bit WAV sample
     * with the standard 128 offset, clamping to the valid byte range.
     */
    unsigned char WaveFileHandler::encode8BitSample(double sample)
    {
        const double value = sample + 128.0;
        if (value <= 0.0)
        {
            return 0;
        }
        if (value >= 255.0)
        {
            return 255;
        }
        return static_cast<unsigned char>(value);
    }
}
