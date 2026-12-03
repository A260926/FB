/*
 * libADLMIDI is a free Software MIDI synthesizer library with OPL3 emulation
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 */

#ifndef ADL_CAPTURE_HH
#define ADL_CAPTURE_HH

#include <stdio.h>
#include <stdint.h>
#include <string>
#include <vector>

class OPLChipBase;

/*
 * Optional recorder of the register/pan stream that libADLMIDI hands to the
 * OPL3 emulators, together with the output frame clock at which every change
 * becomes effective. The same stream is replayed offline by renderFile() to
 * rebuild the exact stereo S16 output of the original run.
 *
 * The frame clock counts generated output frames (one frame = one stereo
 * sample pair). Writes performed before the first generated frame get frame
 * index 0 and are replayed before any frame is rendered; zero-length output
 * requests never advance the clock.
 */

/* On-disk format identifiers */
#define ADL_CAP_MAGIC0          'A'
#define ADL_CAP_MAGIC1          'D'
#define ADL_CAP_MAGIC2          'L'
#define ADL_CAP_MAGIC3          'C'
#define ADL_CAP_MAGIC4          'A'
#define ADL_CAP_MAGIC5          'P'
#define ADL_CAP_MAGIC6          0x01
#define ADL_CAP_MAGIC7          0x00

#define ADL_CAP_VERSION         1u
#define ADL_CAP_HEADER_SIZE     64u
#define ADL_CAP_EVENT_SIZE      16u

/* Event kinds */
#define ADL_CAP_EV_REG          1u  /* OPL3 register write */
#define ADL_CAP_EV_PAN          2u  /* emulator soft-pan write */

/* Public, fixed-layout description of a recording (mirrors ADL_CaptureInfo) */
struct ADL_CaptureInfoData
{
    uint32_t sampleRate;
    uint32_t numChips;
    uint32_t emulator;
    uint32_t runAtPcmRate;
    uint64_t totalFrames;
    uint64_t eventCount;
};

class AdlCapture
{
public:
    AdlCapture();
    ~AdlCapture();

    /* ---- Recorder side ------------------------------------------------ */

    /* Open a recording on an user-owned FILE*. Only valid while inactive. */
    bool begin(FILE *fp,
               uint32_t sampleRate, uint32_t numChips,
               uint32_t emulator, uint32_t runAtPcmRate,
               std::string &err);

    /* Finalize the header (frame/event counters). The caller owns the FILE*. */
    void stop();

    bool active() const { return m_active; }

    /* Funnels called by OPL3 for every change handed to an emulator. */
    void logReg(uint32_t chip, uint16_t reg, uint8_t val);
    void logPan(uint32_t chip, uint16_t reg, uint8_t val);

    /* Output frame clock, driven by the adl_generate*() loops. */
    void advanceFrames(uint64_t frames);
    uint64_t frameClock() const { return m_clock; }
    uint64_t totalFrames() const { return m_clock; }
    uint64_t eventCount() const { return m_eventCount; }

    /* ---- Offline renderer side --------------------------------------- */

    /* Render a whole recording into an interleaved stereo S16 buffer,
     * processing events in output-frame segments of frameBlock frames and
     * mixing every recorded chip exactly like the live generator does.
     * Renders at most outFrames frames; *framesWritten receives the count. */
    static bool renderFile(FILE *fp, int frameBlock,
                           int16_t *out, size_t outFrames,
                           uint64_t *framesWritten,
                           std::string &err);

    /* Read the recording header and count its events; restores fp position. */
    static bool inspectFile(FILE *fp, ADL_CaptureInfoData &info,
                            std::string &err);

    static const char *lastError();

private:
    void writeEvent(uint32_t chip, uint8_t type, uint16_t reg, uint8_t val);

    FILE     *m_fp;
    bool      m_active;
    uint32_t  m_sampleRate;
    uint32_t  m_numChips;
    uint32_t  m_emulator;
    uint32_t  m_runAtPcmRate;

    uint64_t  m_clock;          /* frames already generated */
    uint64_t  m_eventCount;
    uint64_t  m_lastEventFrame;
    uint16_t  m_order;          /* order of writes inside one frame */

    static std::string s_lastError;
};

/* Little-endian (de)serialization helpers, file-local to the translation unit */
void adlCapPutU16(uint8_t *p, uint16_t v);
void adlCapPutU32(uint8_t *p, uint32_t v);
void adlCapPutU64(uint8_t *p, uint64_t v);
uint16_t adlCapGetU16(const uint8_t *p);
uint32_t adlCapGetU32(const uint8_t *p);
uint64_t adlCapGetU64(const uint8_t *p);

#endif // ADL_CAPTURE_HH
