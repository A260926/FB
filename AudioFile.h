//=======================================================================
/** @file AudioFile.h
 *  @author Adam Stark
 *  @copyright Copyright (C) 2017  Adam Stark
 *
 * This file is part of the 'AudioFile' library
 *
 * MIT License
 *
 * Copyright (c) 2017 Adam Stark
 *
 * Permission is hereby granted, free of charge, to any person obtaining a copy 
 * of this software and associated documentation files (the "Software"), to deal 
 * in the Software without restriction, including without limitation the rights 
 * to use, copy, modify, merge, publish, distribute, sublicense, and/or sell copies 
 * of the Software, and to permit persons to whom the Software is furnished to do so, 
 * subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in all 
 * copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR IMPLIED, 
 * INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY, FITNESS FOR A 
 * PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT 
 * HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION 
 * OF CONTRACT, TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE 
 * SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.
 */
//=======================================================================

#ifndef _AS_AudioFile_h
#define _AS_AudioFile_h

#if defined (_MSC_VER)
#undef max
#undef min
#define NOMINMAX
#endif

#include <iostream>
#include <vector>
#include <cassert>
#include <string>
#include <cstring>
#include <fstream>
#include <unordered_map>
#include <iterator>
#include <algorithm>
#include <limits>
#include <cstdint>
#include <cmath>
#include <array>
#include <type_traits>

// disable some warnings on Windows
#if defined (_MSC_VER)
    __pragma(warning (push))
    __pragma(warning (disable : 4244))
    __pragma(warning (disable : 4457))
    __pragma(warning (disable : 4458))
    __pragma(warning (disable : 4389))
    __pragma(warning (disable : 4996))
#elif defined (__GNUC__)
    _Pragma("GCC diagnostic push")
    _Pragma("GCC diagnostic ignored \"-Wconversion\"")
    _Pragma("GCC diagnostic ignored \"-Wsign-compare\"")
    _Pragma("GCC diagnostic ignored \"-Wshadow\"")
#endif

//=============================================================
/** The different types of audio file, plus some other types to 
 * indicate a failure to load a file, or that one hasn't been
 * loaded yet
 */
enum class AudioFileFormat
{
    Error,
    NotLoaded,
    Wave,
    Aiff
};

//=============================================================
template <class T>
class AudioFile
{
public:
    
    //=============================================================
    typedef std::vector<std::vector<T> > AudioBuffer;
    
    //=============================================================
    /** Constructor */
    AudioFile();
    
    /** Constructor, using a given file path to load a file */
    AudioFile (const std::string& filePath);
        
    //=============================================================
    /** Loads an audio file from a given file path.
     * @Returns true if the file was successfully loaded
     */
    bool load (const std::string& filePath);
    
    /** Saves an audio file to a given file path.
     * @Returns true if the file was successfully saved
     */
    bool save (const std::string& filePath, AudioFileFormat format = AudioFileFormat::Wave);
        
    //=============================================================
    /** Loads an audio file from data in memory */
    bool loadFromMemory (const std::vector<uint8_t>& fileData);

    //=============================================================
    /** Saves an audio file to data in memory */
    bool saveToMemory (std::vector<uint8_t>& fileData, AudioFileFormat format = AudioFileFormat::Wave);

    //=============================================================
    /** @Returns the sample rate */
    uint32_t getSampleRate() const;
    
    /** @Returns the number of audio channels in the buffer */
    int getNumChannels() const;

    /** @Returns true if the audio file is mono */
    bool isMono() const;
    
    /** @Returns true if the audio file is stereo */
    bool isStereo() const;
    
    /** @Returns the bit depth of each sample */
    int getBitDepth() const;
    
    /** @Returns the number of samples per channel */
    int getNumSamplesPerChannel() const;
    
    /** @Returns the length in seconds of the audio file based on the number of samples and sample rate */
    double getLengthInSeconds() const;
    
    /** Prints a summary of the audio file to the console */
    void printSummary() const;
    
    //=============================================================
    
    /** Set the audio buffer for this AudioFile by copying samples from another buffer.
     * @Returns true if the buffer was copied successfully.
     */
    bool setAudioBuffer (const AudioBuffer& newBuffer);
    
    /** Sets the audio buffer to a given number of channels and number of samples per channel. This will try to preserve
     * the existing audio, adding zeros to any new channels or new samples in a given channel.
     */
    void setAudioBufferSize (const int numChannels, const int numSamples);
    
    /** Sets the number of samples per channel in the audio buffer. This will try to preserve
     * the existing audio, adding zeros to new samples in a given channel if the number of samples is increased.
     */
    void setNumSamplesPerChannel (const int numSamples);
    
    /** Sets the number of channels. New channels will have the correct number of samples and be initialised to zero */
    void setNumChannels (const int numChannels);
    
    /** Sets the bit depth for the audio file. If you use the save() function, this bit depth rate will be used */
    void setBitDepth (const int numBitsPerSample);
    
    /** Sets the sample rate for the audio file. If you use the save() function, this sample rate will be used */
    void setSampleRate (const uint32_t newSampleRate);
    
    //=============================================================
    /** Sets whether the library should log error messages to the console. By default this is true */
    void shouldLogErrorsToConsole (bool logErrors);
    
    //=============================================================
    /** A vector of vectors holding the audio samples for the AudioFile. You can 
     * access the samples by channel and then by sample index, i.e:
     *
     *      samples[channel][sampleIndex]
     */
    AudioBuffer samples;
    
    //=============================================================
    /** An optional iXML chunk that can be added to the AudioFile. 
     */
    std::string iXMLChunk;
    
private:
    
    //=============================================================
    enum class Endianness
    {
        LittleEndian,
        BigEndian
    };
    
    //=============================================================
    bool decodeWaveFile (const std::vector<uint8_t>& fileData);
    bool decodeAiffFile (const std::vector<uint8_t>& fileData);

    //=============================================================
    bool encodeWaveFile (std::vector<uint8_t>& fileData);
    bool encodeAiffFile (std::vector<uint8_t>& fileData);

    //=============================================================
    // Streaming I/O cores. The same conversion and byte-packing logic
    // is used for file and in-memory output/input so the bytes are
    // identical regardless of the sink/source.
    template <class ByteSource>
    bool decodeWaveFromSource (ByteSource& source);
    template <class ByteSource>
    bool decodeAiffFromSource (ByteSource& source);

    template <class ByteSink>
    bool encodeWaveToSink (ByteSink& sink);
    template <class ByteSink>
    bool encodeAiffToSink (ByteSink& sink);

    bool saveWaveToFile (const std::string& filePath);
    bool saveAiffToFile (const std::string& filePath);

    //=============================================================
    void clearAudioBuffer();
    
    //=============================================================
    static inline AudioFileFormat determineAudioFileFormat (const std::vector<uint8_t>& fileData);

    static inline int32_t fourBytesToInt (const std::vector<uint8_t>& source, int startIndex, Endianness endianness = Endianness::LittleEndian);
    static inline int16_t twoBytesToInt (const std::vector<uint8_t>& source, int startIndex, Endianness endianness = Endianness::LittleEndian);
    static inline int getIndexOfChunk (const std::vector<uint8_t>& source, const std::string& chunkHeaderID, int startIndex, Endianness endianness = Endianness::LittleEndian);

    //=============================================================
    static inline uint32_t getAiffSampleRate (const std::vector<uint8_t>& fileData, int sampleRateStartIndex);
    static inline void addSampleRateToAiffData (std::vector<uint8_t>& fileData, uint32_t sampleRate);
    
    //=============================================================
    static inline void addStringToFileData (std::vector<uint8_t>& fileData, std::string s);
    static inline void addInt32ToFileData (std::vector<uint8_t>& fileData, int32_t i, Endianness endianness = Endianness::LittleEndian);
    static inline void addInt16ToFileData (std::vector<uint8_t>& fileData, int16_t i, Endianness endianness = Endianness::LittleEndian);
    
    //=============================================================
    static inline bool writeDataToFile (const std::vector<uint8_t>& fileData, std::string filePath);
    
    //=============================================================
    void reportError (const std::string& errorMessage);
    
    //=============================================================
    AudioFileFormat audioFileFormat;
    uint32_t sampleRate;
    int bitDepth;
    bool logErrorsToConsole {true};
};

//=============================================================
template <typename T>
struct AudioSampleConverter
{
    //=============================================================
    /** Convert a signed 8-bit integer to an audio sample */
    static T signedByteToSample (int8_t sample);
    
    /** Convert an audio sample to an signed 8-bit representation */
    static int8_t sampleToSignedByte (T sample);
    
    //=============================================================
    /** Convert an unsigned 8-bit integer to an audio sample */
    static T unsignedByteToSample (uint8_t sample);
    
    /** Convert an audio sample to an unsigned 8-bit representation */
    static uint8_t sampleToUnsignedByte (T sample);
    
    //=============================================================
    /** Convert a 16-bit integer to an audio sample */
    static T sixteenBitIntToSample (int16_t sample);
    
    /** Convert a an audio sample to a 16-bit integer */
    static int16_t sampleToSixteenBitInt (T sample);
    
    //=============================================================
    /** Convert a 24-bit value (int a 32-bit int) to an audio sample */
    static T twentyFourBitIntToSample (int32_t sample);
    
    /** Convert a an audio sample to a 24-bit value (in a 32-bit integer) */
    static int32_t sampleToTwentyFourBitInt (T sample);
    
    //=============================================================
    /** Convert a 32-bit signed integer to an audio sample */
    static T thirtyTwoBitIntToSample (int32_t sample);
    
    /** Convert a an audio sample to a 32-bit signed integer */
    static int32_t sampleToThirtyTwoBitInt (T sample);
    
    //=============================================================
    /** Helper clamp function to enforce ranges */
    static T clamp (T v1, T minValue, T maxValue);
};

//=============================================================
struct AiffUtilities
{
    //=============================================================
    /** Decode an 80-bit (10 byte) sample rate to a double */
    static inline double decodeAiffSampleRate (const uint8_t* bytes);
    
    /** Encode a double as an 80-bit (10-byte) sample rate */
    static inline void encodeAiffSampleRate (double sampleRate, uint8_t* bytes);
};

//=============================================================
enum WavAudioFormat
{
    PCM = 0x0001,
    IEEEFloat = 0x0003,
    ALaw = 0x0006,
    MULaw = 0x0007,
    Extensible = 0xFFFE
};

//=============================================================
enum AIFFAudioFormat
{
    Uncompressed,
    Compressed,
    Error
};

//=============================================================
// Streaming byte sinks / sources
//
// Long recordings are converted in fixed-size blocks instead of building
// (or reading) the whole file as one growable byte vector. The sinks and
// sources below are stack-local objects with a fixed 64 KiB staging buffer,
// so the hot path performs a constant number of heap allocations and the
// only large allocations are the per-channel sample vectors owned by
// AudioFile::samples.
//=============================================================
namespace AudioFileDetail
{
    constexpr size_t kIoBlockBytes = 64u * 1024u;

    enum class IoEndianness
    {
        Little,
        Big
    };

    //-------------------------------------------------------------
    inline int16_t loadInt16 (const uint8_t* p, IoEndianness endianness)
    {
        uint16_t value;
        if (endianness == IoEndianness::Little)
            value = static_cast<uint16_t> (p[0]) | static_cast<uint16_t> (static_cast<uint16_t> (p[1]) << 8);
        else
            value = static_cast<uint16_t> (static_cast<uint16_t> (p[0]) << 8) | static_cast<uint16_t> (p[1]);

        return static_cast<int16_t> (value);
    }

    //-------------------------------------------------------------
    inline int32_t loadInt32 (const uint8_t* p, IoEndianness endianness)
    {
        uint32_t value;
        if (endianness == IoEndianness::Little)
        {
            value = static_cast<uint32_t> (p[0])
                  | (static_cast<uint32_t> (p[1]) << 8)
                  | (static_cast<uint32_t> (p[2]) << 16)
                  | (static_cast<uint32_t> (p[3]) << 24);
        }
        else
        {
            value = (static_cast<uint32_t> (p[0]) << 24)
                  | (static_cast<uint32_t> (p[1]) << 16)
                  | (static_cast<uint32_t> (p[2]) << 8)
                  | static_cast<uint32_t> (p[3]);
        }

        return static_cast<int32_t> (value);
    }

    //-------------------------------------------------------------
    inline void storeInt16 (uint8_t* p, int16_t i, IoEndianness endianness)
    {
        const uint16_t value = static_cast<uint16_t> (i);

        if (endianness == IoEndianness::Little)
        {
            p[0] = static_cast<uint8_t> (value & 0xFFu);
            p[1] = static_cast<uint8_t> ((value >> 8) & 0xFFu);
        }
        else
        {
            p[0] = static_cast<uint8_t> ((value >> 8) & 0xFFu);
            p[1] = static_cast<uint8_t> (value & 0xFFu);
        }
    }

    //-------------------------------------------------------------
    inline void storeInt32 (uint8_t* p, int32_t i, IoEndianness endianness)
    {
        const uint32_t value = static_cast<uint32_t> (i);

        if (endianness == IoEndianness::Little)
        {
            p[0] = static_cast<uint8_t> (value & 0xFFu);
            p[1] = static_cast<uint8_t> ((value >> 8) & 0xFFu);
            p[2] = static_cast<uint8_t> ((value >> 16) & 0xFFu);
            p[3] = static_cast<uint8_t> ((value >> 24) & 0xFFu);
        }
        else
        {
            p[0] = static_cast<uint8_t> ((value >> 24) & 0xFFu);
            p[1] = static_cast<uint8_t> ((value >> 16) & 0xFFu);
            p[2] = static_cast<uint8_t> ((value >> 8) & 0xFFu);
            p[3] = static_cast<uint8_t> (value & 0xFFu);
        }
    }

    //-------------------------------------------------------------
    struct ChunkInfo
    {
        size_t offset = 0;
        int32_t size = 0;
        bool found = false;
    };

    //-------------------------------------------------------------
    // Walks RIFF/AIFF chunks from the first chunk (offset 12), recording
    // the locations of the format, data and iXML chunks. Chunk sizes that
    // run past the end of the source stop the walk (the decoder's sample
    // bounds checks then report the truncation). Word-alignment pad bytes
    // after odd-sized chunks are handled whether or not the writer emitted
    // them, so files with interspersed LIST/JUNK/bext/iXML chunks and
    // data-before-format ordering are all traversed correctly.
    template <class ByteSource>
    void scanAudioChunks (ByteSource& source, size_t startOffset, IoEndianness endianness,
                          const char* formatChunkId, const char* dataChunkId,
                          ChunkInfo& formatChunk, ChunkInfo& dataChunk, ChunkInfo& xmlChunk)
    {
        const size_t fileSize = source.size();
        size_t position = startOffset;

        auto looksLikeChunkId = [] (const uint8_t* id)
        {
            for (int i = 0; i < 4; ++i)
            {
                if (id[i] < 0x20u || id[i] > 0x7Eu)
                    return false;
            }
            return true;
        };

        while (position + 8 <= fileSize)
        {
            uint8_t header[8];
            if (! source.readAt (position, header, 8))
                break;

            const char* id = reinterpret_cast<const char*> (header);
            const int32_t chunkSize = loadInt32 (header + 4, endianness);

            if (std::memcmp (id, formatChunkId, 4) == 0)
            {
                formatChunk.offset = position;
                formatChunk.size = chunkSize;
                formatChunk.found = true;
            }
            else if (std::memcmp (id, dataChunkId, 4) == 0)
            {
                dataChunk.offset = position;
                dataChunk.size = chunkSize;
                dataChunk.found = true;
            }
            else if (std::memcmp (id, "iXML", 4) == 0)
            {
                xmlChunk.offset = position;
                xmlChunk.size = chunkSize;
                xmlChunk.found = true;
            }

            if (chunkSize < 0)
                break;

            const size_t payloadSize = static_cast<size_t> (chunkSize);

            // A declared size beyond the available bytes means a truncated
            // file; stop walking and let the decoder validate the data.
            if (payloadSize > fileSize - position - 8)
                break;

            size_t nextPosition = position + 8 + payloadSize;

            // RIFF and AIFF pad odd-sized chunks to an even boundary with a
            // zero byte. Some writers (including this library's own encoder)
            // omit the pad, so only skip it when the next position does not
            // look like a chunk header but the padded position does.
            if ((payloadSize & 1u) != 0 && nextPosition + 8 <= fileSize)
            {
                uint8_t atExact[8];
                uint8_t atPadded[8];
                const bool haveExact = source.readAt (nextPosition, atExact, 8);
                const bool havePadded = source.readAt (nextPosition + 1, atPadded, 8);

                if (haveExact && havePadded && ! looksLikeChunkId (atExact) && looksLikeChunkId (atPadded))
                    nextPosition += 1;
            }

            position = nextPosition;
        }
    }

    //-------------------------------------------------------------
    // Sink that streams encoded bytes to an std::ofstream through a fixed
    // stack staging buffer. The sink object itself is a local in
    // AudioFile::save, so its 64 KiB buffer is on the stack and the encode
    // loop never allocates per sample or grows a file-sized vector.
    class FileByteSink
    {
    public:
        bool open (const std::string& filePath)
        {
            output_.open (filePath, std::ios::binary | std::ios::out | std::ios::trunc);
            return output_.is_open();
        }

        void begin (size_t /*totalBytes*/) {}

        uint8_t* reserve (size_t numBytes)
        {
            if (position_ + numBytes > buffer_.size())
                flushBuffer();

            return buffer_.data() + position_;
        }

        void commit (size_t numBytes)
        {
            position_ += numBytes;
            bytesWritten_ += numBytes;
        }

        void writeBytes (const uint8_t* data, size_t numBytes)
        {
            flushBuffer();
            output_.write (reinterpret_cast<const char*> (data), static_cast<std::streamsize> (numBytes));
            bytesWritten_ += numBytes;
        }

        bool finish()
        {
            // The encoder core and the file helper both may finish the sink;
            // closing an already-closed ofstream sets failbit, so make this
            // idempotent.
            if (! finished_)
            {
                flushBuffer();
                output_.close();
                finished_ = true;
            }

            return ! output_.fail();
        }

        size_t bytesWritten() const
        {
            return bytesWritten_;
        }

    private:
        void flushBuffer()
        {
            if (position_ == 0)
                return;

            output_.write (reinterpret_cast<const char*> (buffer_.data()),
                           static_cast<std::streamsize> (position_));
            position_ = 0;
        }

        std::ofstream output_;
        std::array<uint8_t, kIoBlockBytes> buffer_{};
        size_t position_ = 0;
        size_t bytesWritten_ = 0;
        bool finished_ = false;
    };

    //-------------------------------------------------------------
    // Sink that writes encoded bytes directly into a caller-provided
    // vector. The vector is resized once to the exact file length, avoiding
    // the geometric reallocations of push_back growth.
    class VectorByteSink
    {
    public:
        explicit VectorByteSink (std::vector<uint8_t>& fileData)
            : fileData_ (fileData) {}

        void begin (size_t totalBytes)
        {
            baseOffset_ = fileData_.size();
            fileData_.resize (baseOffset_ + totalBytes);
            position_ = 0;
            bytesWritten_ = 0;
        }

        uint8_t* reserve (size_t numBytes)
        {
            (void) numBytes;
            return fileData_.data() + baseOffset_ + position_;
        }

        void commit (size_t numBytes)
        {
            position_ += numBytes;
            bytesWritten_ += numBytes;
        }

        void writeBytes (const uint8_t* data, size_t numBytes)
        {
            std::memcpy (fileData_.data() + baseOffset_ + position_, data, numBytes);
            position_ += numBytes;
            bytesWritten_ += numBytes;
        }

        bool finish()
        {
            return true;
        }

        size_t bytesWritten() const
        {
            return bytesWritten_;
        }

    private:
        std::vector<uint8_t>& fileData_;
        size_t baseOffset_ = 0;
        size_t position_ = 0;
        size_t bytesWritten_ = 0;
    };

    //-------------------------------------------------------------
    // Source over an in-memory byte vector (used by loadFromMemory).
    class MemoryByteSource
    {
    public:
        explicit MemoryByteSource (const std::vector<uint8_t>& fileData)
            : fileData_ (fileData) {}

        size_t size() const
        {
            return fileData_.size();
        }

        bool readAt (size_t offset, uint8_t* destination, size_t numBytes) const
        {
            if (offset > fileData_.size() || numBytes > fileData_.size() - offset)
                return false;

            std::memcpy (destination, fileData_.data() + offset, numBytes);
            return true;
        }

    private:
        const std::vector<uint8_t>& fileData_;
    };

    //-------------------------------------------------------------
    // Source over an std::ifstream (used by load from a file path).
    // Header fields and chunk metadata are read with seek+read; the sample
    // data is consumed in large frame-aligned blocks by the decoder.
    class FileByteSource
    {
    public:
        FileByteSource (std::ifstream& input, size_t fileSize)
            : input_ (input), fileSize_ (fileSize) {}

        size_t size() const
        {
            return fileSize_;
        }

        bool readAt (size_t offset, uint8_t* destination, size_t numBytes)
        {
            if (offset > fileSize_ || numBytes > fileSize_ - offset)
                return false;

            input_.clear();
            input_.seekg (static_cast<std::streamoff> (offset), std::ios::beg);

            if (! input_)
                return false;

            input_.read (reinterpret_cast<char*> (destination),
                         static_cast<std::streamsize> (numBytes));

            return input_.gcount() == static_cast<std::streamsize> (numBytes);
        }

    private:
        std::ifstream& input_;
        size_t fileSize_;
    };

    //-------------------------------------------------------------
    // Sink packing helpers. These emit exactly the same bytes as the
    // original addString/addInt16/addInt32 helpers.
    template <class Sink>
    inline void sinkPutId (Sink& sink, const char (&id)[5])
    {
        uint8_t* p = sink.reserve (4);
        std::memcpy (p, id, 4);
        sink.commit (4);
    }

    template <class Sink>
    inline void sinkPutInt16 (Sink& sink, int16_t value, IoEndianness endianness)
    {
        uint8_t* p = sink.reserve (2);
        storeInt16 (p, value, endianness);
        sink.commit (2);
    }

    template <class Sink>
    inline void sinkPutInt32 (Sink& sink, int32_t value, IoEndianness endianness)
    {
        uint8_t* p = sink.reserve (4);
        storeInt32 (p, value, endianness);
        sink.commit (4);
    }

    template <class Sink>
    inline void sinkPutBytes (Sink& sink, const uint8_t* data, size_t numBytes)
    {
        sink.writeBytes (data, numBytes);
    }
} // namespace AudioFileDetail

//=============================================================
/* IMPLEMENTATION */
//=============================================================

//=============================================================
template <class T>
AudioFile<T>::AudioFile()
{
    bitDepth = 16;
    sampleRate = 44100;
    samples.resize (1);
    samples[0].resize (0);
    audioFileFormat = AudioFileFormat::NotLoaded;
}

//=============================================================
template <class T>
AudioFile<T>::AudioFile (const std::string& filePath)
 :  AudioFile<T>()
{
    load (filePath);
}

//=============================================================
template <class T>
uint32_t AudioFile<T>::getSampleRate() const
{
    return sampleRate;
}

//=============================================================
template <class T>
int AudioFile<T>::getNumChannels() const
{
    return static_cast<int> (samples.size());
}

//=============================================================
template <class T>
bool AudioFile<T>::isMono() const
{
    return getNumChannels() == 1;
}

//=============================================================
template <class T>
bool AudioFile<T>::isStereo() const
{
    return getNumChannels() == 2;
}

//=============================================================
template <class T>
int AudioFile<T>::getBitDepth() const
{
    return bitDepth;
}

//=============================================================
template <class T>
int AudioFile<T>::getNumSamplesPerChannel() const
{
    if (samples.size() > 0)
        return static_cast<int> (samples[0].size());
    else
        return 0;
}

//=============================================================
template <class T>
double AudioFile<T>::getLengthInSeconds() const
{
    return static_cast<double> (getNumSamplesPerChannel()) / static_cast<double> (sampleRate);
}

//=============================================================
template <class T>
void AudioFile<T>::printSummary() const
{
    std::cerr << "|======================================|" << std::endl;
    std::cerr << "Num Channels: " << getNumChannels() << std::endl;
    std::cerr << "Num Samples Per Channel: " << getNumSamplesPerChannel() << std::endl;
    std::cerr << "Sample Rate: " << sampleRate << std::endl;
    std::cerr << "Bit Depth: " << bitDepth << std::endl;
    std::cerr << "Length in Seconds: " << getLengthInSeconds() << std::endl;
    std::cerr << "|======================================|" << std::endl;
}

//=============================================================
template <class T>
bool AudioFile<T>::setAudioBuffer (const AudioBuffer& newBuffer)
{
    int numChannels = static_cast<int> (newBuffer.size());
    
    if (numChannels <= 0)
    {
        assert (false && "The buffer you are trying to use has no channels");
        return false;
    }
    
    size_t numSamples = newBuffer[0].size();
    
    // set the number of channels
    samples.resize (newBuffer.size());
    
    for (int k = 0; k < getNumChannels(); k++)
    {
        assert (newBuffer[k].size() == numSamples);
        
        samples[k].resize (numSamples);
        
        for (size_t i = 0; i < numSamples; i++)
        {
            samples[k][i] = newBuffer[k][i];
        }
    }
    
    return true;
}

//=============================================================
template <class T>
void AudioFile<T>::setAudioBufferSize (int numChannels, int numSamples)
{
    samples.resize (numChannels);
    setNumSamplesPerChannel (numSamples);
}

//=============================================================
template <class T>
void AudioFile<T>::setNumSamplesPerChannel (int numSamples)
{
    for (int i = 0; i < getNumChannels();i++)
        samples[i].resize (numSamples, static_cast<T> (0));
}

//=============================================================
template <class T>
void AudioFile<T>::setNumChannels (int numChannels)
{
    int originalNumChannels = getNumChannels();
    int originalNumSamplesPerChannel = getNumSamplesPerChannel();
    
    samples.resize (numChannels);
    
    // make sure any new channels are set to the right size
    // and filled with zeros
    for (int i = originalNumChannels; i < numChannels; i++)
        samples[i].resize (originalNumSamplesPerChannel, static_cast<T> (0));
}

//=============================================================
template <class T>
void AudioFile<T>::setBitDepth (int numBitsPerSample)
{
    bitDepth = numBitsPerSample;
}

//=============================================================
template <class T>
void AudioFile<T>::setSampleRate (uint32_t newSampleRate)
{
    sampleRate = newSampleRate;
}

//=============================================================
template <class T>
void AudioFile<T>::shouldLogErrorsToConsole (bool logErrors)
{
    logErrorsToConsole = logErrors;
}

//=============================================================
template <class T>
bool AudioFile<T>::load (const std::string& filePath)
{
    std::ifstream file (filePath, std::ios::binary);

    // check the file exists
    if (! file.good())
    {
        reportError ("ERROR: File doesn't exist or otherwise can't load file\n"  + filePath);
        return false;
    }

    file.seekg (0, std::ios::end);
    const std::streamoff lengthPosition = file.tellg();

    if (lengthPosition < 0)
    {
        reportError ("ERROR: Couldn't read entire file\n" + filePath);
        return false;
    }

    const size_t length = static_cast<size_t> (lengthPosition);
    file.seekg (0, std::ios::beg);

    // Handle very small files that will break our attempt to read the
    // first header info from them
    if (length < 12)
    {
        reportError ("ERROR: File is not a valid audio file\n" + filePath);
        return false;
    }

    uint8_t header[12];
    file.read (reinterpret_cast<char*> (header), 12);

    if (file.gcount() != 12)
    {
        reportError ("ERROR: Couldn't read entire file\n" + filePath);
        return false;
    }

    AudioFileFormat fileFormat = AudioFileFormat::Error;

    if (std::memcmp (header, "RIFF", 4) == 0)
        fileFormat = AudioFileFormat::Wave;
    else if (std::memcmp (header, "FORM", 4) == 0)
        fileFormat = AudioFileFormat::Aiff;
    else
    {
        reportError ("Audio File Type: Error");
        return false;
    }

    // Decode directly from the file in blocks; the file bytes are never
    // accumulated into a second file-sized buffer.
    audioFileFormat = fileFormat;
    AudioFileDetail::FileByteSource source (file, length);

    if (fileFormat == AudioFileFormat::Wave)
        return decodeWaveFromSource (source);
    else
        return decodeAiffFromSource (source);
}

//=============================================================
template <class T>
bool AudioFile<T>::loadFromMemory (const std::vector<uint8_t>& fileData)
{
    // get audio file format
    audioFileFormat = determineAudioFileFormat (fileData);
    
    if (audioFileFormat == AudioFileFormat::Wave)
    {
        return decodeWaveFile (fileData);
    }
    else if (audioFileFormat == AudioFileFormat::Aiff)
    {
        return decodeAiffFile (fileData);
    }
    else
    {
        reportError ("Audio File Type: Error");
        return false;
    }
}

//=============================================================
template <class T>
bool AudioFile<T>::decodeWaveFile (const std::vector<uint8_t>& fileData)
{
    AudioFileDetail::MemoryByteSource source (fileData);
    return decodeWaveFromSource (source);
}

//=============================================================
template <class T>
template <class ByteSource>
bool AudioFile<T>::decodeWaveFromSource (ByteSource& source)
{
    const size_t fileSize = source.size();

    // -----------------------------------------------------------
    // HEADER CHUNK
    uint8_t headerId[4];
    uint8_t waveId[4];

    if (! source.readAt (0, headerId, 4) || ! source.readAt (8, waveId, 4))
    {
        reportError ("ERROR: this doesn't seem to be a valid .WAV file");
        return false;
    }

    // -----------------------------------------------------------
    // try and find the start points of key chunks. The walker follows
    // chunk sizes (and alignment padding), so data-before-format ordering
    // and interspersed LIST/JUNK/bext/iXML chunks are all handled.
    AudioFileDetail::ChunkInfo indexOfDataChunk;
    AudioFileDetail::ChunkInfo indexOfFormatChunk;
    AudioFileDetail::ChunkInfo indexOfXMLChunk;

    AudioFileDetail::scanAudioChunks (source, 12, AudioFileDetail::IoEndianness::Little,
                                      "fmt ", "data",
                                      indexOfFormatChunk, indexOfDataChunk, indexOfXMLChunk);

    // if we can't find the data or format chunks, or the IDs/formats don't seem to be as expected
    // then it is unlikely we'll able to read this file, so abort
    if (! indexOfDataChunk.found || ! indexOfFormatChunk.found || std::memcmp (headerId, "RIFF", 4) != 0 || std::memcmp (waveId, "WAVE", 4) != 0)
    {
        reportError ("ERROR: this doesn't seem to be a valid .WAV file");
        return false;
    }

    // -----------------------------------------------------------
    // FORMAT CHUNK
    const size_t f = indexOfFormatChunk.offset;
    // The fields we need (audio format through bits per sample) occupy the
    // first 16 bytes of the fmt payload; reading exactly that much keeps a
    // data-first file whose fmt chunk is last and ends at EOF readable.
    uint8_t formatHeader[16];

    if (! source.readAt (f + 8, formatHeader, sizeof (formatHeader)))
    {
        reportError ("ERROR: this doesn't seem to be a valid .WAV file");
        return false;
    }

    uint16_t audioFormat = AudioFileDetail::loadInt16 (formatHeader + 0, AudioFileDetail::IoEndianness::Little);
    uint16_t numChannels = AudioFileDetail::loadInt16 (formatHeader + 2, AudioFileDetail::IoEndianness::Little);
    sampleRate = static_cast<uint32_t> (AudioFileDetail::loadInt32 (formatHeader + 4, AudioFileDetail::IoEndianness::Little));
    uint32_t numBytesPerSecond = static_cast<uint32_t> (AudioFileDetail::loadInt32 (formatHeader + 8, AudioFileDetail::IoEndianness::Little));
    uint16_t numBytesPerBlock = AudioFileDetail::loadInt16 (formatHeader + 12, AudioFileDetail::IoEndianness::Little);
    bitDepth = static_cast<int> (AudioFileDetail::loadInt16 (formatHeader + 14, AudioFileDetail::IoEndianness::Little));

    if (bitDepth > sizeof (T) * 8)
    {
        std::string message = "ERROR: you are trying to read a ";
        message += std::to_string (bitDepth);
        message += "-bit file using a ";
        message += std::to_string (sizeof (T) * 8);
        message += "-bit sample type";
        reportError (message);
        return false;
    }

    uint16_t numBytesPerSample = static_cast<uint16_t> (bitDepth) / 8;

    // check that the audio format is PCM or Float or extensible
    if (audioFormat != WavAudioFormat::PCM && audioFormat != WavAudioFormat::IEEEFloat && audioFormat != WavAudioFormat::Extensible)
    {
        reportError ("ERROR: this .WAV file is encoded in a format that this library does not support at present");
        return false;
    }

    // check the number of channels is mono or stereo
    if (numChannels < 1 || numChannels > 128)
    {
        reportError ("ERROR: this WAV file seems to be an invalid number of channels (or corrupted?)");
        return false;
    }

    // check header data is consistent
    if (numBytesPerSecond != static_cast<uint32_t> ((numChannels * sampleRate * bitDepth) / 8) || numBytesPerBlock != (numChannels * numBytesPerSample))
    {
        reportError ("ERROR: the header data in this WAV file seems to be inconsistent");
        return false;
    }

    // check bit depth is either 8, 16, 24 or 32 bit
    if (bitDepth != 8 && bitDepth != 16 && bitDepth != 24 && bitDepth != 32)
    {
        reportError ("ERROR: this file has a bit depth that is not 8, 16, 24 or 32 bits");
        return false;
    }

    // -----------------------------------------------------------
    // DATA CHUNK
    const size_t d = indexOfDataChunk.offset;
    const int32_t dataChunkSize = indexOfDataChunk.size;

    if (dataChunkSize < 0)
    {
        reportError ("ERROR: read file error as the metadata indicates more samples than there are in the file data");
        return false;
    }

    const int bytesPerFrame = static_cast<int> (numChannels) * static_cast<int> (numBytesPerSample);
    int numSamples = dataChunkSize / (static_cast<int> (numChannels) * bitDepth / 8);
    const size_t samplesStartIndex = d + 8;

    // The original per-sample bounds checks amount to requiring the whole
    // decoded sample region to lie within the source. Check it up front so
    // truncated files fail before allocating the sample buffers.
    if (static_cast<uint64_t> (samplesStartIndex) + static_cast<uint64_t> (numSamples) * static_cast<uint64_t> (bytesPerFrame) > static_cast<uint64_t> (fileSize))
    {
        reportError ("ERROR: read file error as the metadata indicates more samples than there are in the file data");
        return false;
    }

    clearAudioBuffer();
    samples.resize (numChannels);

    for (int channel = 0; channel < numChannels; channel++)
        samples[channel].resize (numSamples);

    // Decode the interleaved data in frame-aligned blocks. The bit depth is
    // a compile-time constant inside each instantiation so the hot loop
    // contains only the relevant conversion and packing code.
    std::array<uint8_t, AudioFileDetail::kIoBlockBytes> block;

    auto decodeBlocks = [&] (auto bitDepthTag) -> bool
    {
        constexpr int BD = decltype (bitDepthTag)::value;
        constexpr int bps = BD / 8;
        const int frameBytes = static_cast<int> (numChannels) * bps;
        const size_t framesPerBlock = AudioFileDetail::kIoBlockBytes / static_cast<size_t> (frameBytes);

        T* channelPointers[128];
        for (int channel = 0; channel < numChannels; channel++)
            channelPointers[channel] = samples[channel].data();

        size_t frameIndex = 0;

        while (frameIndex < static_cast<size_t> (numSamples))
        {
            const size_t framesThisBlock = std::min (framesPerBlock, static_cast<size_t> (numSamples) - frameIndex);
            const size_t blockByteCount = framesThisBlock * static_cast<size_t> (frameBytes);
            const size_t blockOffset = samplesStartIndex + frameIndex * static_cast<size_t> (frameBytes);

            if (! source.readAt (blockOffset, block.data(), blockByteCount))
            {
                reportError ("ERROR: read file error as the metadata indicates more samples than there are in the file data");
                return false;
            }

            const uint8_t* base = block.data();

            for (size_t i = 0; i < framesThisBlock; i++)
            {
                for (int channel = 0; channel < numChannels; channel++)
                {
                    const size_t sampleIndex = i * static_cast<size_t> (frameBytes)
                                             + static_cast<size_t> (channel) * static_cast<size_t> (bps);
                    T sample;

                    if constexpr (BD == 8)
                    {
                        sample = AudioSampleConverter<T>::unsignedByteToSample (base[sampleIndex]);
                    }
                    else if constexpr (BD == 16)
                    {
                        int16_t sampleAsInt = AudioFileDetail::loadInt16 (base + sampleIndex, AudioFileDetail::IoEndianness::Little);
                        sample = AudioSampleConverter<T>::sixteenBitIntToSample (sampleAsInt);
                    }
                    else if constexpr (BD == 24)
                    {
                        int32_t sampleAsInt = 0;
                        sampleAsInt = (base[sampleIndex + 2] << 16) | (base[sampleIndex + 1] << 8) | base[sampleIndex];

                        if (sampleAsInt & 0x800000) //  if the 24th bit is set, this is a negative number in 24-bit world
                            sampleAsInt = sampleAsInt | ~0xFFFFFF; // so make sure sign is extended to the 32 bit float

                        sample = AudioSampleConverter<T>::twentyFourBitIntToSample (sampleAsInt);
                    }
                    else // BD == 32
                    {
                        int32_t sampleAsInt = AudioFileDetail::loadInt32 (base + sampleIndex, AudioFileDetail::IoEndianness::Little);

                        if (audioFormat == WavAudioFormat::IEEEFloat && std::is_floating_point_v<T>)
                        {
                            float floatValue;
                            memcpy (&floatValue, &sampleAsInt, sizeof (int32_t));
                            sample = static_cast<T> (floatValue);
                        }
                        else // assume PCM
                        {
                            sample = AudioSampleConverter<T>::thirtyTwoBitIntToSample (sampleAsInt);
                        }
                    }

                    channelPointers[channel][frameIndex + i] = sample;
                }
            }

            frameIndex += framesThisBlock;
        }

        return true;
    };

    bool decodeOK = false;

    switch (bitDepth)
    {
        case 8:  decodeOK = decodeBlocks (std::integral_constant<int, 8>{});  break;
        case 16: decodeOK = decodeBlocks (std::integral_constant<int, 16>{}); break;
        case 24: decodeOK = decodeBlocks (std::integral_constant<int, 24>{}); break;
        case 32: decodeOK = decodeBlocks (std::integral_constant<int, 32>{}); break;
        default: assert (false); return false;
    }

    if (! decodeOK)
        return false;

    // -----------------------------------------------------------
    // iXML CHUNK
    if (indexOfXMLChunk.found && indexOfXMLChunk.size > 0)
    {
        const size_t xmlOffset = indexOfXMLChunk.offset + 8;
        const size_t xmlSize = static_cast<size_t> (indexOfXMLChunk.size);

        if (xmlOffset + xmlSize <= fileSize)
        {
            iXMLChunk.resize (xmlSize);
            source.readAt (xmlOffset, reinterpret_cast<uint8_t*> (&iXMLChunk[0]), xmlSize);
        }
    }

    return true;
}

//=============================================================
template <class T>
bool AudioFile<T>::decodeAiffFile (const std::vector<uint8_t>& fileData)
{
    AudioFileDetail::MemoryByteSource source (fileData);
    return decodeAiffFromSource (source);
}

//=============================================================
template <class T>
template <class ByteSource>
bool AudioFile<T>::decodeAiffFromSource (ByteSource& source)
{
    const size_t fileSize = source.size();

    // -----------------------------------------------------------
    // HEADER CHUNK
    uint8_t formId[4];
    uint8_t formatId[4];

    if (! source.readAt (0, formId, 4) || ! source.readAt (8, formatId, 4))
    {
        reportError ("ERROR: this doesn't seem to be a valid AIFF file");
        return false;
    }

    const std::string formatString (reinterpret_cast<const char*> (formatId), 4);
    int audioFormat = formatString == "AIFF" ? AIFFAudioFormat::Uncompressed
                    : formatString == "AIFC" ? AIFFAudioFormat::Compressed
                    : AIFFAudioFormat::Error;

    // -----------------------------------------------------------
    // try and find the start points of key chunks
    AudioFileDetail::ChunkInfo indexOfCommChunk;
    AudioFileDetail::ChunkInfo indexOfSoundDataChunk;
    AudioFileDetail::ChunkInfo indexOfXMLChunk;

    AudioFileDetail::scanAudioChunks (source, 12, AudioFileDetail::IoEndianness::Big,
                                      "COMM", "SSND",
                                      indexOfCommChunk, indexOfSoundDataChunk, indexOfXMLChunk);

    // if we can't find the data or format chunks, or the IDs/formats don't seem to be as expected
    // then it is unlikely we'll able to read this file, so abort
    if (! indexOfSoundDataChunk.found || ! indexOfCommChunk.found || std::memcmp (formId, "FORM", 4) != 0 || audioFormat == AIFFAudioFormat::Error)
    {
        reportError ("ERROR: this doesn't seem to be a valid AIFF file");
        return false;
    }

    // -----------------------------------------------------------
    // COMM CHUNK
    const size_t p = indexOfCommChunk.offset;
    uint8_t commHeader[18];

    if (! source.readAt (p + 8, commHeader, sizeof (commHeader)))
    {
        reportError ("ERROR: this doesn't seem to be a valid AIFF file");
        return false;
    }

    int16_t numChannels = AudioFileDetail::loadInt16 (commHeader + 0, AudioFileDetail::IoEndianness::Big);
    int32_t numSamplesPerChannel = AudioFileDetail::loadInt32 (commHeader + 2, AudioFileDetail::IoEndianness::Big);
    bitDepth = static_cast<int> (AudioFileDetail::loadInt16 (commHeader + 6, AudioFileDetail::IoEndianness::Big));
    sampleRate = static_cast<uint32_t> (AiffUtilities::decodeAiffSampleRate (commHeader + 8));

    if (bitDepth > sizeof (T) * 8)
    {
        std::string message = "ERROR: you are trying to read a ";
        message += std::to_string (bitDepth);
        message += "-bit file using a ";
        message += std::to_string (sizeof (T) * 8);
        message += "-bit sample type";
        reportError (message);
        return false;
    }

    // check the sample rate was properly decoded
    if (sampleRate == 0)
    {
        reportError ("ERROR: this AIFF file has an unsupported sample rate");
        return false;
    }

    // check the number of channels is mono or stereo
    if (numChannels < 1 || numChannels > 2)
    {
        reportError ("ERROR: this AIFF file seems to be neither mono nor stereo (perhaps multi-track, or corrupted?)");
        return false;
    }

    // check bit depth is either 8, 16, 24 or 32-bit
    if (bitDepth != 8 && bitDepth != 16 && bitDepth != 24 && bitDepth != 32)
    {
        reportError ("ERROR: this file has a bit depth that is not 8, 16, 24 or 32 bits");
        return false;
    }

    // -----------------------------------------------------------
    // SSND CHUNK
    const size_t s = indexOfSoundDataChunk.offset;
    uint8_t ssndHeader[16];

    if (! source.readAt (s, ssndHeader, sizeof (ssndHeader)))
    {
        reportError ("ERROR: the metadatafor this file doesn't seem right");
        return false;
    }

    int32_t soundDataChunkSize = AudioFileDetail::loadInt32 (ssndHeader + 4, AudioFileDetail::IoEndianness::Big);
    int32_t offset = AudioFileDetail::loadInt32 (ssndHeader + 8, AudioFileDetail::IoEndianness::Big);

    int numBytesPerSample = bitDepth / 8;
    int numBytesPerFrame = numBytesPerSample * static_cast<int> (numChannels);
    int64_t totalNumAudioSampleBytes = static_cast<int64_t> (numSamplesPerChannel) * static_cast<int64_t> (numBytesPerFrame);
    int64_t samplesStartIndexSigned = static_cast<int64_t> (s) + 16 + static_cast<int64_t> (offset);

    // sanity check the data
    if (numSamplesPerChannel < 0 || samplesStartIndexSigned < 0 ||
        static_cast<int64_t> (soundDataChunkSize) - 8 != totalNumAudioSampleBytes ||
        samplesStartIndexSigned + totalNumAudioSampleBytes > static_cast<int64_t> (fileSize))
    {
        reportError ("ERROR: the metadatafor this file doesn't seem right");
        return false;
    }

    const size_t samplesStartIndex = static_cast<size_t> (samplesStartIndexSigned);

    clearAudioBuffer();
    samples.resize (static_cast<size_t> (numChannels));

    for (int channel = 0; channel < numChannels; channel++)
        samples[channel].resize (static_cast<size_t> (numSamplesPerChannel));

    std::array<uint8_t, AudioFileDetail::kIoBlockBytes> block;
    const size_t totalFrames = static_cast<size_t> (numSamplesPerChannel);

    auto decodeBlocks = [&] (auto bitDepthTag) -> bool
    {
        constexpr int BD = decltype (bitDepthTag)::value;
        constexpr int bps = BD / 8;
        const int frameBytes = static_cast<int> (numChannels) * bps;
        const size_t framesPerBlock = AudioFileDetail::kIoBlockBytes / static_cast<size_t> (frameBytes);

        T* channelPointers[2];
        for (int channel = 0; channel < numChannels; channel++)
            channelPointers[channel] = samples[channel].data();

        size_t frameIndex = 0;

        while (frameIndex < totalFrames)
        {
            const size_t framesThisBlock = std::min (framesPerBlock, totalFrames - frameIndex);
            const size_t blockByteCount = framesThisBlock * static_cast<size_t> (frameBytes);
            const size_t blockOffset = samplesStartIndex + frameIndex * static_cast<size_t> (frameBytes);

            if (! source.readAt (blockOffset, block.data(), blockByteCount))
            {
                reportError ("ERROR: read file error as the metadata indicates more samples than there are in the file data");
                return false;
            }

            const uint8_t* base = block.data();

            for (size_t i = 0; i < framesThisBlock; i++)
            {
                for (int channel = 0; channel < numChannels; channel++)
                {
                    const size_t sampleIndex = i * static_cast<size_t> (frameBytes)
                                             + static_cast<size_t> (channel) * static_cast<size_t> (bps);
                    T sample;

                    if constexpr (BD == 8)
                    {
                        sample = AudioSampleConverter<T>::signedByteToSample (static_cast<int8_t> (base[sampleIndex]));
                    }
                    else if constexpr (BD == 16)
                    {
                        int16_t sampleAsInt = AudioFileDetail::loadInt16 (base + sampleIndex, AudioFileDetail::IoEndianness::Big);
                        sample = AudioSampleConverter<T>::sixteenBitIntToSample (sampleAsInt);
                    }
                    else if constexpr (BD == 24)
                    {
                        int32_t sampleAsInt = 0;
                        sampleAsInt = (base[sampleIndex] << 16) | (base[sampleIndex + 1] << 8) | base[sampleIndex + 2];

                        if (sampleAsInt & 0x800000) //  if the 24th bit is set, this is a negative number in 24-bit world
                            sampleAsInt = sampleAsInt | ~0xFFFFFF; // so make sure sign is extended to the 32 bit float

                        sample = AudioSampleConverter<T>::twentyFourBitIntToSample (sampleAsInt);
                    }
                    else // BD == 32
                    {
                        int32_t sampleAsInt = AudioFileDetail::loadInt32 (base + sampleIndex, AudioFileDetail::IoEndianness::Big);

                        if (audioFormat == AIFFAudioFormat::Compressed)
                        {
                            float floatValue;
                            memcpy (&floatValue, &sampleAsInt, sizeof (int32_t));
                            sample = static_cast<T> (floatValue);
                        }
                        else // assume PCM
                        {
                            sample = AudioSampleConverter<T>::thirtyTwoBitIntToSample (sampleAsInt);
                        }
                    }

                    channelPointers[channel][frameIndex + i] = sample;
                }
            }

            frameIndex += framesThisBlock;
        }

        return true;
    };

    bool decodeOK = false;

    switch (bitDepth)
    {
        case 8:  decodeOK = decodeBlocks (std::integral_constant<int, 8>{});  break;
        case 16: decodeOK = decodeBlocks (std::integral_constant<int, 16>{}); break;
        case 24: decodeOK = decodeBlocks (std::integral_constant<int, 24>{}); break;
        case 32: decodeOK = decodeBlocks (std::integral_constant<int, 32>{}); break;
        default: assert (false); return false;
    }

    if (! decodeOK)
        return false;

    // -----------------------------------------------------------
    // iXML CHUNK
    if (indexOfXMLChunk.found && indexOfXMLChunk.size > 0)
    {
        const size_t xmlOffset = indexOfXMLChunk.offset + 8;
        const size_t xmlSize = static_cast<size_t> (indexOfXMLChunk.size);

        if (xmlOffset + xmlSize <= fileSize)
        {
            iXMLChunk.resize (xmlSize);
            source.readAt (xmlOffset, reinterpret_cast<uint8_t*> (&iXMLChunk[0]), xmlSize);
        }
    }

    return true;
}

//=============================================================
template <class T>
uint32_t AudioFile<T>::getAiffSampleRate (const std::vector<uint8_t>& fileData, int sampleRateStartIndex)
{
    double sampleRate = AiffUtilities::decodeAiffSampleRate (&fileData[sampleRateStartIndex]);
    return static_cast<uint32_t> (sampleRate);
}

//=============================================================
template <class T>
void AudioFile<T>::addSampleRateToAiffData (std::vector<uint8_t>& fileData, uint32_t sampleRateToAdd)
{
    std::array<uint8_t, 10> sampleRateData;
    AiffUtilities::encodeAiffSampleRate (static_cast<double> (sampleRateToAdd), sampleRateData.data());
    fileData.insert (fileData.end(), sampleRateData.begin(), sampleRateData.end());
}

//=============================================================
template <class T>
bool AudioFile<T>::save (const std::string& filePath, AudioFileFormat format)
{
    if (format == AudioFileFormat::Wave)
        return saveWaveToFile (filePath);
    else if (format == AudioFileFormat::Aiff)
        return saveAiffToFile (filePath);

    return false;
}

//=============================================================
template <class T>
bool AudioFile<T>::saveWaveToFile (const std::string& filePath)
{
    AudioFileDetail::FileByteSink sink;

    // the original writeDataToFile returned false when the file could not be opened
    if (! sink.open (filePath))
        return false;

    if (! encodeWaveToSink (sink))
        return false;

    return sink.finish();
}

//=============================================================
template <class T>
bool AudioFile<T>::saveAiffToFile (const std::string& filePath)
{
    AudioFileDetail::FileByteSink sink;

    if (! sink.open (filePath))
        return false;

    if (! encodeAiffToSink (sink))
        return false;

    return sink.finish();
}

//=============================================================
template <class T>
bool AudioFile<T>::saveToMemory (std::vector<uint8_t>& fileData, AudioFileFormat format)
{
    if (format == AudioFileFormat::Wave)
    {
        return encodeWaveFile (fileData);
    }
    else if (format == AudioFileFormat::Aiff)
    {
        return encodeAiffFile (fileData);
    }
    
    return false;
}

//=============================================================
template <class T>
bool AudioFile<T>::encodeWaveFile (std::vector<uint8_t>& fileData)
{
    AudioFileDetail::VectorByteSink sink (fileData);
    return encodeWaveToSink (sink);
}

//=============================================================
template <class T>
template <class ByteSink>
bool AudioFile<T>::encodeWaveToSink (ByteSink& sink)
{
    int32_t dataChunkSize = getNumSamplesPerChannel() * (getNumChannels() * bitDepth / 8);
    int16_t audioFormat = bitDepth == 32 && std::is_floating_point_v<T> ? WavAudioFormat::IEEEFloat : WavAudioFormat::PCM;
    int32_t formatChunkSize = audioFormat == WavAudioFormat::PCM ? 16 : 18;
    int32_t iXMLChunkSize = static_cast<int32_t> (iXMLChunk.size());

    // -----------------------------------------------------------
    // HEADER CHUNK
    // The file size in bytes is the header chunk size (4, not counting RIFF and WAVE) + the format
    // chunk size (24) + the metadata part of the data chunk plus the actual data chunk size
    int32_t fileSizeInBytes = 4 + formatChunkSize + 8 + 8 + dataChunkSize;
    if (iXMLChunkSize > 0)
    {
        fileSizeInBytes += (8 + iXMLChunkSize);
    }

    sink.begin (static_cast<size_t> (fileSizeInBytes) + 8);

    AudioFileDetail::sinkPutId (sink, "RIFF");
    AudioFileDetail::sinkPutInt32 (sink, fileSizeInBytes, AudioFileDetail::IoEndianness::Little);
    AudioFileDetail::sinkPutId (sink, "WAVE");

    // -----------------------------------------------------------
    // FORMAT CHUNK
    AudioFileDetail::sinkPutId (sink, "fmt ");
    AudioFileDetail::sinkPutInt32 (sink, formatChunkSize, AudioFileDetail::IoEndianness::Little); // format chunk size (16 for PCM)
    AudioFileDetail::sinkPutInt16 (sink, audioFormat, AudioFileDetail::IoEndianness::Little); // audio format
    AudioFileDetail::sinkPutInt16 (sink, static_cast<int16_t> (getNumChannels()), AudioFileDetail::IoEndianness::Little); // num channels
    AudioFileDetail::sinkPutInt32 (sink, static_cast<int32_t> (sampleRate), AudioFileDetail::IoEndianness::Little); // sample rate

    int32_t numBytesPerSecond = static_cast<int32_t> ((getNumChannels() * sampleRate * bitDepth) / 8);
    AudioFileDetail::sinkPutInt32 (sink, numBytesPerSecond, AudioFileDetail::IoEndianness::Little);

    int16_t numBytesPerBlock = static_cast<int16_t> (getNumChannels() * (bitDepth / 8));
    AudioFileDetail::sinkPutInt16 (sink, numBytesPerBlock, AudioFileDetail::IoEndianness::Little);

    AudioFileDetail::sinkPutInt16 (sink, static_cast<int16_t> (bitDepth), AudioFileDetail::IoEndianness::Little);

    if (audioFormat == WavAudioFormat::IEEEFloat)
        AudioFileDetail::sinkPutInt16 (sink, 0, AudioFileDetail::IoEndianness::Little); // extension size

    // -----------------------------------------------------------
    // DATA CHUNK
    AudioFileDetail::sinkPutId (sink, "data");
    AudioFileDetail::sinkPutInt32 (sink, dataChunkSize, AudioFileDetail::IoEndianness::Little);

    const int numChannels = getNumChannels();
    const int numSamplesPerChannel = getNumSamplesPerChannel();

    // The bit depth is a compile-time constant inside each instantiation so
    // the conversion/packing loop has no per-sample depth dispatch.
    auto encodeSamples = [&] (auto bitDepthTag) -> bool
    {
        constexpr int BD = decltype (bitDepthTag)::value;

        for (int i = 0; i < numSamplesPerChannel; i++)
        {
            for (int channel = 0; channel < numChannels; channel++)
            {
                const T sampleValue = samples[channel][i];

                if constexpr (BD == 8)
                {
                    uint8_t byte = AudioSampleConverter<T>::sampleToUnsignedByte (sampleValue);
                    uint8_t* p = sink.reserve (1);
                    p[0] = byte;
                    sink.commit (1);
                }
                else if constexpr (BD == 16)
                {
                    int16_t sampleAsInt = AudioSampleConverter<T>::sampleToSixteenBitInt (sampleValue);
                    AudioFileDetail::sinkPutInt16 (sink, sampleAsInt, AudioFileDetail::IoEndianness::Little);
                }
                else if constexpr (BD == 24)
                {
                    int32_t sampleAsIntAgain = AudioSampleConverter<T>::sampleToTwentyFourBitInt (sampleValue);

                    uint8_t* p = sink.reserve (3);
                    p[2] = static_cast<uint8_t> ((sampleAsIntAgain >> 16) & 0xFF);
                    p[1] = static_cast<uint8_t> ((sampleAsIntAgain >>  8) & 0xFF);
                    p[0] = static_cast<uint8_t> (sampleAsIntAgain & 0xFF);
                    sink.commit (3);
                }
                else // BD == 32
                {
                    int32_t sampleAsInt = 0;

                    if (audioFormat == WavAudioFormat::IEEEFloat)
                    {
                        if constexpr (std::is_same_v<T, float>)
                        {
                            sampleAsInt = reinterpret_cast<int32_t&> (const_cast<T&> (sampleValue));
                        }
                        else if constexpr (std::is_same_v<T, double>)
                        {
                            auto sampleAsFloat = static_cast<float> (sampleValue);
                            float& referenceToSample = sampleAsFloat;
                            sampleAsInt = reinterpret_cast<int32_t&> (referenceToSample);
                        }
                    }
                    else // assume PCM
                    {
                        sampleAsInt = AudioSampleConverter<T>::sampleToThirtyTwoBitInt (sampleValue);
                    }

                    AudioFileDetail::sinkPutInt32 (sink, sampleAsInt, AudioFileDetail::IoEndianness::Little);
                }
            }
        }

        return true;
    };

    bool encodeOK = false;

    switch (bitDepth)
    {
        case 8:  encodeOK = encodeSamples (std::integral_constant<int, 8>{});  break;
        case 16: encodeOK = encodeSamples (std::integral_constant<int, 16>{}); break;
        case 24: encodeOK = encodeSamples (std::integral_constant<int, 24>{}); break;
        case 32: encodeOK = encodeSamples (std::integral_constant<int, 32>{}); break;
        default:
            assert (false && "Trying to write a file with unsupported bit depth");
            return false;
    }

    if (! encodeOK)
        return false;

    // -----------------------------------------------------------
    // iXML CHUNK
    if (iXMLChunkSize > 0)
    {
        AudioFileDetail::sinkPutId (sink, "iXML");
        AudioFileDetail::sinkPutInt32 (sink, iXMLChunkSize, AudioFileDetail::IoEndianness::Little);
        AudioFileDetail::sinkPutBytes (sink, reinterpret_cast<const uint8_t*> (iXMLChunk.data()),
                                       static_cast<size_t> (iXMLChunkSize));
    }

    // check that the various sizes we put in the metadata are correct
    if (fileSizeInBytes != static_cast<int32_t> (sink.bytesWritten() - 8) || dataChunkSize != (getNumSamplesPerChannel() * getNumChannels() * (bitDepth / 8)))
    {
        reportError ("ERROR: Incorrect file or data chunk size.");
        return false;
    }

    return sink.finish();
}

//=============================================================
template <class T>
bool AudioFile<T>::encodeAiffFile (std::vector<uint8_t>& fileData)
{
    AudioFileDetail::VectorByteSink sink (fileData);
    return encodeAiffToSink (sink);
}

//=============================================================
template <class T>
template <class ByteSink>
bool AudioFile<T>::encodeAiffToSink (ByteSink& sink)
{
    int32_t numBytesPerSample = bitDepth / 8;
    int32_t numBytesPerFrame = numBytesPerSample * getNumChannels();
    int32_t totalNumAudioSampleBytes = getNumSamplesPerChannel() * numBytesPerFrame;
    int32_t soundDataChunkSize = totalNumAudioSampleBytes + 8;
    int32_t iXMLChunkSize = static_cast<int32_t> (iXMLChunk.size());

    // -----------------------------------------------------------
    // HEADER CHUNK
    // The file size in bytes is the header chunk size (4, not counting FORM and AIFF) + the COMM
    // chunk size (26) + the metadata part of the SSND chunk plus the actual data chunk size
    int32_t fileSizeInBytes = 4 + 26 + 16 + totalNumAudioSampleBytes;
    if (iXMLChunkSize > 0)
    {
        fileSizeInBytes += (8 + iXMLChunkSize);
    }

    sink.begin (static_cast<size_t> (fileSizeInBytes) + 8);

    AudioFileDetail::sinkPutId (sink, "FORM");
    AudioFileDetail::sinkPutInt32 (sink, fileSizeInBytes, AudioFileDetail::IoEndianness::Big);
    AudioFileDetail::sinkPutId (sink, "AIFF");

    // -----------------------------------------------------------
    // COMM CHUNK
    AudioFileDetail::sinkPutId (sink, "COMM");
    AudioFileDetail::sinkPutInt32 (sink, 18, AudioFileDetail::IoEndianness::Big); // commChunkSize
    AudioFileDetail::sinkPutInt16 (sink, static_cast<int16_t> (getNumChannels()), AudioFileDetail::IoEndianness::Big); // num channels
    AudioFileDetail::sinkPutInt32 (sink, static_cast<int32_t> (getNumSamplesPerChannel()), AudioFileDetail::IoEndianness::Big); // num samples per channel
    AudioFileDetail::sinkPutInt16 (sink, static_cast<int16_t> (bitDepth), AudioFileDetail::IoEndianness::Big); // bit depth

    std::array<uint8_t, 10> sampleRateData;
    AiffUtilities::encodeAiffSampleRate (static_cast<double> (sampleRate), sampleRateData.data());
    AudioFileDetail::sinkPutBytes (sink, sampleRateData.data(), sampleRateData.size());

    // -----------------------------------------------------------
    // SSND CHUNK
    AudioFileDetail::sinkPutId (sink, "SSND");
    AudioFileDetail::sinkPutInt32 (sink, soundDataChunkSize, AudioFileDetail::IoEndianness::Big);
    AudioFileDetail::sinkPutInt32 (sink, 0, AudioFileDetail::IoEndianness::Big); // offset
    AudioFileDetail::sinkPutInt32 (sink, 0, AudioFileDetail::IoEndianness::Big); // block size

    const int numChannels = getNumChannels();
    const int numSamplesPerChannel = getNumSamplesPerChannel();

    auto encodeSamples = [&] (auto bitDepthTag) -> bool
    {
        constexpr int BD = decltype (bitDepthTag)::value;

        for (int i = 0; i < numSamplesPerChannel; i++)
        {
            for (int channel = 0; channel < numChannels; channel++)
            {
                const T sampleValue = samples[channel][i];

                if constexpr (BD == 8)
                {
                    uint8_t byte = static_cast<uint8_t> (AudioSampleConverter<T>::sampleToSignedByte (sampleValue));
                    uint8_t* p = sink.reserve (1);
                    p[0] = byte;
                    sink.commit (1);
                }
                else if constexpr (BD == 16)
                {
                    int16_t sampleAsInt = AudioSampleConverter<T>::sampleToSixteenBitInt (sampleValue);
                    AudioFileDetail::sinkPutInt16 (sink, sampleAsInt, AudioFileDetail::IoEndianness::Big);
                }
                else if constexpr (BD == 24)
                {
                    int32_t sampleAsIntAgain = AudioSampleConverter<T>::sampleToTwentyFourBitInt (sampleValue);

                    uint8_t* p = sink.reserve (3);
                    p[0] = static_cast<uint8_t> ((sampleAsIntAgain >> 16) & 0xFF);
                    p[1] = static_cast<uint8_t> ((sampleAsIntAgain >>  8) & 0xFF);
                    p[2] = static_cast<uint8_t> (sampleAsIntAgain & 0xFF);
                    sink.commit (3);
                }
                else // BD == 32
                {
                    // write samples as signed integers (no implementation yet for floating point, but looking at WAV implementation should help)
                    int32_t sampleAsInt = AudioSampleConverter<T>::sampleToThirtyTwoBitInt (sampleValue);
                    AudioFileDetail::sinkPutInt32 (sink, sampleAsInt, AudioFileDetail::IoEndianness::Big);
                }
            }
        }

        return true;
    };

    bool encodeOK = false;

    switch (bitDepth)
    {
        case 8:  encodeOK = encodeSamples (std::integral_constant<int, 8>{});  break;
        case 16: encodeOK = encodeSamples (std::integral_constant<int, 16>{}); break;
        case 24: encodeOK = encodeSamples (std::integral_constant<int, 24>{}); break;
        case 32: encodeOK = encodeSamples (std::integral_constant<int, 32>{}); break;
        default:
            assert (false && "Trying to write a file with unsupported bit depth");
            return false;
    }

    if (! encodeOK)
        return false;

    // -----------------------------------------------------------
    // iXML CHUNK
    if (iXMLChunkSize > 0)
    {
        AudioFileDetail::sinkPutId (sink, "iXML");
        AudioFileDetail::sinkPutInt32 (sink, iXMLChunkSize, AudioFileDetail::IoEndianness::Big);
        AudioFileDetail::sinkPutBytes (sink, reinterpret_cast<const uint8_t*> (iXMLChunk.data()),
                                       static_cast<size_t> (iXMLChunkSize));
    }

    // check that the various sizes we put in the metadata are correct
    if (fileSizeInBytes != static_cast<int32_t> (sink.bytesWritten() - 8) || soundDataChunkSize != getNumSamplesPerChannel() *  numBytesPerFrame + 8)
    {
        reportError ("ERROR: Incorrect file or data chunk size.");
        return false;
    }

    return sink.finish();
}

//=============================================================
template <class T>
bool AudioFile<T>::writeDataToFile (const std::vector<uint8_t>& fileData, std::string filePath)
{
    std::ofstream outputFile (filePath, std::ios::binary);

    if (!outputFile.is_open())
    {
        return false;
    }

    outputFile.write (reinterpret_cast<const char*> (fileData.data()), fileData.size());
    outputFile.close();
    return true;
}

//=============================================================
template <class T>
void AudioFile<T>::addStringToFileData (std::vector<uint8_t>& fileData, std::string s)
{
    for (size_t i = 0; i < s.length();i++)
        fileData.push_back (static_cast<uint8_t> (s[i]));
}

//=============================================================
template <class T>
void AudioFile<T>::addInt32ToFileData (std::vector<uint8_t>& fileData, int32_t i, Endianness endianness)
{
    uint8_t bytes[4];
    
    if (endianness == Endianness::LittleEndian)
    {
        bytes[3] = (i >> 24) & 0xFF;
        bytes[2] = (i >> 16) & 0xFF;
        bytes[1] = (i >> 8) & 0xFF;
        bytes[0] = i & 0xFF;
    }
    else
    {
        bytes[0] = (i >> 24) & 0xFF;
        bytes[1] = (i >> 16) & 0xFF;
        bytes[2] = (i >> 8) & 0xFF;
        bytes[3] = i & 0xFF;
    }
    
    for (int j = 0; j < 4; j++)
        fileData.push_back (bytes[j]);
}

//=============================================================
template <class T>
void AudioFile<T>::addInt16ToFileData (std::vector<uint8_t>& fileData, int16_t i, Endianness endianness)
{
    uint8_t bytes[2];
    
    if (endianness == Endianness::LittleEndian)
    {
        bytes[1] = (i >> 8) & 0xFF;
        bytes[0] = i & 0xFF;
    }
    else
    {
        bytes[0] = (i >> 8) & 0xFF;
        bytes[1] = i & 0xFF;
    }
    
    fileData.push_back (bytes[0]);
    fileData.push_back (bytes[1]);
}

//=============================================================
template <class T>
void AudioFile<T>::clearAudioBuffer()
{
    for (size_t i = 0; i < samples.size();i++)
    {
        samples[i].clear();
    }
    
    samples.clear();
}

//=============================================================
template <class T>
AudioFileFormat AudioFile<T>::determineAudioFileFormat (const std::vector<uint8_t>& fileData)
{
    if (fileData.size() < 4)
        return AudioFileFormat::Error;
    
    std::string header (fileData.begin(), fileData.begin() + 4);
    
    if (header == "RIFF")
        return AudioFileFormat::Wave;
    else if (header == "FORM")
        return AudioFileFormat::Aiff;
    else
        return AudioFileFormat::Error;
}

//=============================================================
template <class T>
int32_t AudioFile<T>::fourBytesToInt (const std::vector<uint8_t>& source, int startIndex, Endianness endianness)
{
    if (source.size() >= (startIndex + 4))
    {
        int32_t result;
        
        if (endianness == Endianness::LittleEndian)
            result = (source[startIndex + 3] << 24) | (source[startIndex + 2] << 16) | (source[startIndex + 1] << 8) | source[startIndex];
        else
            result = (source[startIndex] << 24) | (source[startIndex + 1] << 16) | (source[startIndex + 2] << 8) | source[startIndex + 3];
        
        return result;
    }
    else
    {
        assert (false && "Attempted to read four bytes from vector at position where out of bounds access would occur");
        return 0; // this is a dummy value as we don't have one to return
    }
}

//=============================================================
template <class T>
int16_t AudioFile<T>::twoBytesToInt (const std::vector<uint8_t>& source, int startIndex, Endianness endianness)
{
    int16_t result;
    
    if (endianness == Endianness::LittleEndian)
        result = (source[startIndex + 1] << 8) | source[startIndex];
    else
        result = (source[startIndex] << 8) | source[startIndex + 1];
    
    return result;
}

//=============================================================
template <class T>
int AudioFile<T>::getIndexOfChunk (const std::vector<uint8_t>& source, const std::string& chunkHeaderID, int startIndex, Endianness endianness)
{
    constexpr int dataLen = 4;
    
    if (chunkHeaderID.size() != dataLen)
    {
        assert (false && "Invalid chunk header ID string");
        return -1;
    }

    int i = startIndex;
    while (i < source.size() - dataLen)
    {
        if (memcmp (&source[i], chunkHeaderID.data(), dataLen) == 0)
        {
            return i;
        }

        i += dataLen;
        
        // If somehow we don't have 4 bytes left to read, then exit with -1
        if ((i + 4) >= source.size())
            return -1;
        
        int32_t chunkSize = fourBytesToInt (source, i, endianness);
        // Assume chunk size is invalid if it's greater than the number of bytes remaining in source
        if (chunkSize > (source.size() - i - dataLen) || (chunkSize < 0))
        {
            assert (false && "Invalid chunk size");
            return -1;
        }
        i += (dataLen + chunkSize);
    }

    return -1;
}

//=============================================================
template <class T>
void AudioFile<T>::reportError (const std::string& errorMessage)
{
    if (logErrorsToConsole)
        std::cerr << errorMessage << std::endl;
}

//=============================================================
template <typename SignedType>
typename std::make_unsigned<SignedType>::type convertSignedToUnsigned (SignedType signedValue)
{
    static_assert (std::is_signed<SignedType>::value, "The input value must be signed");
    
    typename std::make_unsigned<SignedType>::type unsignedValue = static_cast<typename std::make_unsigned<SignedType>::type> (1) + std::numeric_limits<SignedType>::max();
    
    unsignedValue += signedValue;
    return unsignedValue;
}

//=============================================================
enum SampleLimit
{
    SignedInt16_Min = -32768,
    SignedInt16_Max = 32767,
    UnsignedInt16_Min = 0,
    UnsignedInt16_Max = 65535,
    SignedInt24_Min = -8388608,
    SignedInt24_Max = 8388607,
    UnsignedInt24_Min = 0,
    UnsignedInt24_Max = 16777215
};

//=============================================================
template <class T>
T AudioSampleConverter<T>::thirtyTwoBitIntToSample (int32_t sample)
{
    if constexpr (std::is_floating_point<T>::value)
    {
        return static_cast<T> (sample) / static_cast<T> (std::numeric_limits<int32_t>::max());
    }
    else if (std::numeric_limits<T>::is_integer)
    {
        if constexpr (std::is_signed_v<T>)
			return static_cast<T> (sample);
        else
            return static_cast<T> (clamp (static_cast<T> (sample + 2147483648), 0, 4294967295));
    }
}

//=============================================================
template <class T>
int32_t AudioSampleConverter<T>::sampleToThirtyTwoBitInt (T sample)
{
    if constexpr (std::is_floating_point<T>::value)
    {
        // multiplying a float by a the max int32_t is problematic because
        // of roundng errors which can cause wrong values to come out, so
        // we use a different implementation here compared to other types
        if constexpr (std::is_same_v<T, float>)
        {
            if (sample >= 1.f)
                return std::numeric_limits<int32_t>::max();
            else if (sample <= -1.f)
                return std::numeric_limits<int32_t>::lowest() + 1; // starting at 1 preserves symmetry
            else
                return static_cast<int32_t> (sample * std::numeric_limits<int32_t>::max());
        }
        else
        {
            return static_cast<int32_t> (clamp (sample, -1., 1.) * std::numeric_limits<int32_t>::max());
        }
    }
    else
    {
        if constexpr (std::is_signed_v<T>)
            return static_cast<int32_t> (clamp (sample, -2147483648LL, 2147483647LL));
        else
            return static_cast<int32_t> (clamp (sample, 0, 4294967295) - 2147483648);
    }
}

//=============================================================
template <class T>
T AudioSampleConverter<T>::twentyFourBitIntToSample (int32_t sample)
{
    if constexpr (std::is_floating_point<T>::value)
    {
        return static_cast<T> (sample) / static_cast<T> (8388607.);
    }
    else if (std::numeric_limits<T>::is_integer)
    {
        if constexpr (std::is_signed_v<T>)
            return static_cast<T> (clamp (sample, SignedInt24_Min, SignedInt24_Max));
        else
            return static_cast<T> (clamp (sample + 8388608, UnsignedInt24_Min, UnsignedInt24_Max));
    }
}

//=============================================================
template <class T>
int32_t AudioSampleConverter<T>::sampleToTwentyFourBitInt (T sample)
{
    if constexpr (std::is_floating_point<T>::value)
    {
        sample = clamp (sample, -1., 1.);
        return static_cast<int32_t> (sample * static_cast<T> (8388607.));
    }
    else
    {
        if constexpr (std::is_signed_v<T>)
            return static_cast<int32_t> (clamp (sample, SignedInt24_Min, SignedInt24_Max));
        else
            return static_cast<int32_t> (clamp (sample, UnsignedInt24_Min, UnsignedInt24_Max) + SignedInt24_Min);
    }
}

//=============================================================
template <class T>
T AudioSampleConverter<T>::sixteenBitIntToSample (int16_t sample)
{
    if constexpr (std::is_floating_point<T>::value)
    {
        return static_cast<T> (sample) / static_cast<T> (32767.);
    }
    else if constexpr (std::numeric_limits<T>::is_integer)
    {
        if constexpr (std::is_signed_v<T>)
            return static_cast<T> (sample);
        else
            return static_cast<T> (convertSignedToUnsigned<int16_t> (sample));
    }
}

//=============================================================
template <class T>
int16_t AudioSampleConverter<T>::sampleToSixteenBitInt (T sample)
{
    if constexpr (std::is_floating_point<T>::value)
    {
        sample = clamp (sample, -1., 1.);
        return static_cast<int16_t> (sample * static_cast<T> (32767.));
    }
    else
    {
        if constexpr (std::is_signed_v<T>)
            return static_cast<int16_t> (clamp (sample, SignedInt16_Min, SignedInt16_Max));
        else
            return static_cast<int16_t> (clamp (sample, UnsignedInt16_Min, UnsignedInt16_Max) + SignedInt16_Min);
    }
}

//=============================================================
template <class T>
uint8_t AudioSampleConverter<T>::sampleToUnsignedByte (T sample)
{
    if constexpr (std::is_floating_point<T>::value)
    {
        sample = clamp (sample, -1., 1.);
        sample = (sample + static_cast<T> (1.)) / static_cast<T> (2.);
        return static_cast<uint8_t> (1 + (sample * 254));
    }
    else
    {
        if constexpr (std::is_signed_v<T>)
            return static_cast<uint8_t> (clamp (sample, -128, 127) + 128);
        else
            return static_cast<uint8_t> (clamp (sample, 0, 255));
    }
}

//=============================================================
template <class T>
int8_t AudioSampleConverter<T>::sampleToSignedByte (T sample)
{
    if constexpr (std::is_floating_point<T>::value)
    {
        sample = clamp (sample, -1., 1.);
        return static_cast<int8_t> (sample * static_cast<T> (0x7F));
    }
    else
    {
        if constexpr (std::is_signed_v<T>)
            return static_cast<int8_t> (clamp (sample, -128, 127));
        else
            return static_cast<int8_t> (clamp (sample, 0, 255) - 128);
    }
}

//=============================================================
template <class T>
T AudioSampleConverter<T>::unsignedByteToSample (uint8_t sample)
{
    if constexpr (std::is_floating_point<T>::value)
    {
        return static_cast<T> (sample - 128) / static_cast<T> (127.);
    }
    else if (std::numeric_limits<T>::is_integer)
    {
        if constexpr (std::is_unsigned_v<T>)
            return static_cast<T> (sample);
        else
            return static_cast<T> (sample - 128);
    }
}

//=============================================================
template <class T>
T AudioSampleConverter<T>::signedByteToSample (int8_t sample)
{
    if constexpr (std::is_floating_point<T>::value)
    {
        return static_cast<T> (sample) / static_cast<T> (127.);
    }
    else if constexpr (std::numeric_limits<T>::is_integer)
    {
        if constexpr (std::is_signed_v<T>)
            return static_cast<T> (sample);
        else
            return static_cast<T> (convertSignedToUnsigned<int8_t> (sample));
    }
}

//=============================================================
template <class T>
T AudioSampleConverter<T>::clamp (T value, T minValue, T maxValue)
{
    value = std::min (value, maxValue);
    value = std::max (value, minValue);
    return value;
}

//=============================================================
inline double AiffUtilities::decodeAiffSampleRate (const uint8_t* bytes)
{
    // Note: Sample rate is 80 bits made up of
    // * 1 sign bit
    // * 15 exponent bits
    // * 64 mantissa bits
    
    // ----------------------------------------------
    // Sign
    
    // Extract the sign (most significant bit of byte 0)
    int sign = (bytes[0] & 0x80) ? -1 : 1;
    
    // ----------------------------------------------
    // Exponent
    
    // byte 0: ignore the sign and shift the most significant bits to the left by one byte
    uint16_t msbShifted = (static_cast<uint16_t> (bytes[0] & 0x7F) << 8);
    
    // calculate exponent by combining byte 0 and byte 1 and subtract bias
    uint16_t exponent = (msbShifted | static_cast<uint16_t> (bytes[1])) - 16383;
    
    // ----------------------------------------------
    // Mantissa
    
    // Extract the mantissa (remaining 64 bits) by looping over the remaining
    // bytes and combining them while shifting the result to the left by
    // 8 bits each time
    uint64_t mantissa = 0;
    
    for (int i = 2; i < 10; ++i)
        mantissa = (mantissa << 8) | bytes[i];
    
    // Normalize the mantissa (implicit leading 1 for normalized values)
    double normalisedMantissa = static_cast<double> (mantissa) / (1ULL << 63);
    
    // ----------------------------------------------
    // Combine sign, exponent, and mantissa into a double
    
    return sign * std::ldexp (normalisedMantissa, exponent);
}

//=============================================================
inline void AiffUtilities::encodeAiffSampleRate (double sampleRate, uint8_t* bytes)
{
    // Determine the sign
    int sign = (sampleRate < 0) ? -1 : 1;
    
    if (sign == -1)
        sampleRate = -sampleRate;
    
    // Set most significant bit of byte 0 for the sign
    bytes[0] = (sign == -1) ? 0x80 : 0x00;
    
    // Calculate the exponent using logarithm (log base 2)
    int exponent = (log (sampleRate) / log (2.0));
    
    // Add bias to exponent for AIFF
    uint16_t biasedExponent = static_cast<uint16_t> (exponent + 16383);
    
    // Normalize the sample rate
    double normalizedSampleRate = sampleRate / pow (2.0, exponent);
    
    // Calculate the mantissa
    uint64_t mantissa = static_cast<uint64_t> (normalizedSampleRate * (1ULL << 63));
    
    // Pack the exponent into first two bytes of 10-byte AIFF format
    bytes[0] |= (biasedExponent >> 8) & 0x7F;   // Upper 7 bits of exponent
    bytes[1] = biasedExponent & 0xFF;           // Lower 8 bits of exponent
    
    // Put the mantissa into byte array
    for (int i = 0; i < 8; ++i)
        bytes[2 + i] = (mantissa >> (8 * (7 - i))) & 0xFF;
}

#if defined (_MSC_VER)
    __pragma(warning (pop))
#elif defined (__GNUC__)
    _Pragma("GCC diagnostic pop")
#endif

#endif /* AudioFile_h */
