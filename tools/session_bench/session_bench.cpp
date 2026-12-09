// Exports a long multichannel take to WAV and AIFF, reloads it, and reports
// wall time and process peak RSS next to the file size.
#include "AudioFile.h"
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <sys/resource.h>

static double peakMiB()
{
    struct rusage ru;
    getrusage (RUSAGE_SELF, &ru);
#if defined(__APPLE__)
    return ru.ru_maxrss / (1024.0 * 1024.0);
#else
    return ru.ru_maxrss / 1024.0;
#endif
}

static double ms (std::chrono::steady_clock::time_point t0)
{
    return std::chrono::duration<double, std::milli> (std::chrono::steady_clock::now() - t0).count();
}

int main (int argc, char** argv)
{
    int channels = argc > 1 ? std::atoi (argv[1]) : 8;
    int seconds = argc > 2 ? std::atoi (argv[2]) : 60;
    int bitDepth = argc > 3 ? std::atoi (argv[3]) : 24;
    std::string format = argc > 4 ? argv[4] : "wav";
    std::string path = std::string (argc > 5 ? argv[5] : ".") + "/session_take." + (format == "aiff" ? "aif" : "wav");

    const int sampleRate = 48000;
    size_t numSamples = static_cast<size_t> (seconds) * sampleRate;

    AudioFile<float> take;
    take.setNumChannels (channels);
    take.setNumSamplesPerChannel (static_cast<int> (numSamples));
    take.setBitDepth (bitDepth);
    take.setSampleRate (sampleRate);

    uint32_t r = 12345;
    for (int c = 0; c < channels; c++)
        for (size_t i = 0; i < numSamples; i++)
        {
            r = r * 1664525u + 1013904223u;
            take.samples[c][i] = 0.8f * (static_cast<float> (r >> 8) / 8388608.0f - 1.0f);
        }

    double rawMiB = channels * static_cast<double> (numSamples) * sizeof (float) / (1024.0 * 1024.0);
    double before = peakMiB();

    auto t0 = std::chrono::steady_clock::now();
    bool saved = take.save (path, format == "aiff" ? AudioFileFormat::Aiff : AudioFileFormat::Wave);
    double saveMs = ms (t0);
    double afterSave = peakMiB();

    AudioFile<float> reloaded;
    t0 = std::chrono::steady_clock::now();
    bool loaded = reloaded.load (path);
    double loadMs = ms (t0);
    double afterLoad = peakMiB();

    FILE* f = std::fopen (path.c_str(), "rb");
    long fileBytes = 0;
    if (f) { std::fseek (f, 0, SEEK_END); fileBytes = std::ftell (f); std::fclose (f); }
    std::remove (path.c_str());

    std::printf ("take: %d ch x %d s @ %d Hz, %d-bit %s, file %.1f MiB, samples in memory %.1f MiB\n",
                 channels, seconds, sampleRate, bitDepth, format.c_str(), fileBytes / (1024.0 * 1024.0), rawMiB);
    std::printf ("save: %s %.1f ms   peak RSS %.1f -> %.1f MiB\n", saved ? "ok" : "FAILED", saveMs, before, afterSave);
    std::printf ("load: %s %.1f ms   peak RSS %.1f MiB\n", loaded ? "ok" : "FAILED", loadMs, afterLoad);
    return saved && loaded ? 0 : 1;
}
