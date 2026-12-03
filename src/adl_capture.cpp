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

#include "adl_capture.hh"
#include "adlmidi.h"

#ifndef ADLMIDI_HW_OPL
#   include "chips/opl_chip_base.h"
#   ifndef ADLMIDI_DISABLE_NUKED_EMULATOR
#       include "chips/nuked_opl3.h"
#       include "chips/nuked_opl3_v174.h"
#   endif
#   ifndef ADLMIDI_DISABLE_DOSBOX_EMULATOR
#       include "chips/dosbox_opl3.h"
#   endif
#   ifndef ADLMIDI_DISABLE_OPAL_EMULATOR
#       include "chips/opal_opl3.h"
#   endif
#   ifndef ADLMIDI_DISABLE_JAVA_EMULATOR
#       include "chips/java_opl3.h"
#   endif
#endif

#include <cstring>
#include <cstdlib>

std::string AdlCapture::s_lastError;

/* ---- little-endian (de)serialization ---------------------------------- */

void adlCapPutU16(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)(v & 0xFF);
    p[1] = (uint8_t)((v >> 8) & 0xFF);
}

void adlCapPutU32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v & 0xFF);
    p[1] = (uint8_t)((v >> 8) & 0xFF);
    p[2] = (uint8_t)((v >> 16) & 0xFF);
    p[3] = (uint8_t)((v >> 24) & 0xFF);
}

void adlCapPutU64(uint8_t *p, uint64_t v)
{
    for(int i = 0; i < 8; ++i)
        p[i] = (uint8_t)((v >> (8 * i)) & 0xFF);
}

uint16_t adlCapGetU16(const uint8_t *p)
{
    return (uint16_t)(p[0] | (p[1] << 8));
}

uint32_t adlCapGetU32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

uint64_t adlCapGetU64(const uint8_t *p)
{
    uint64_t v = 0;
    for(int i = 7; i >= 0; --i)
        v = (v << 8) | p[i];
    return v;
}

const char *AdlCapture::lastError()
{
    return s_lastError.c_str();
}

AdlCapture::AdlCapture() :
    m_fp(NULL),
    m_active(false),
    m_sampleRate(0),
    m_numChips(0),
    m_emulator(0),
    m_runAtPcmRate(0),
    m_clock(0),
    m_eventCount(0),
    m_lastEventFrame(0),
    m_order(0)
{
}

AdlCapture::~AdlCapture()
{
    if(m_active)
        stop();
}

/* ---- recorder ---------------------------------------------------------- */

bool AdlCapture::begin(FILE *fp,
                       uint32_t sampleRate, uint32_t numChips,
                       uint32_t emulator, uint32_t runAtPcmRate,
                       std::string &err)
{
    if(m_active)
    {
        err = "capture is already active";
        s_lastError = err;
        return false;
    }
    if(!fp)
    {
        err = "capture file is null";
        s_lastError = err;
        return false;
    }
    if(numChips < 1)
    {
        err = "capture requires at least one chip";
        s_lastError = err;
        return false;
    }

    m_fp = fp;
    m_sampleRate = sampleRate;
    m_numChips = numChips;
    m_emulator = emulator;
    m_runAtPcmRate = runAtPcmRate ? 1u : 0u;
    m_clock = 0;
    m_eventCount = 0;
    m_lastEventFrame = 0;
    m_order = 0;

    uint8_t hdr[ADL_CAP_HEADER_SIZE];
    std::memset(hdr, 0, sizeof(hdr));
    hdr[0] = (uint8_t)ADL_CAP_MAGIC0;
    hdr[1] = (uint8_t)ADL_CAP_MAGIC1;
    hdr[2] = (uint8_t)ADL_CAP_MAGIC2;
    hdr[3] = (uint8_t)ADL_CAP_MAGIC3;
    hdr[4] = (uint8_t)ADL_CAP_MAGIC4;
    hdr[5] = (uint8_t)ADL_CAP_MAGIC5;
    hdr[6] = (uint8_t)ADL_CAP_MAGIC6;
    hdr[7] = (uint8_t)ADL_CAP_MAGIC7;
    adlCapPutU32(hdr + 8,  ADL_CAP_VERSION);
    adlCapPutU32(hdr + 12, ADL_CAP_HEADER_SIZE);
    adlCapPutU32(hdr + 16, ADL_CAP_EVENT_SIZE);
    adlCapPutU32(hdr + 20, m_sampleRate);
    adlCapPutU32(hdr + 24, m_numChips);
    adlCapPutU32(hdr + 28, m_emulator);
    adlCapPutU32(hdr + 32, m_runAtPcmRate);
    /* totalFrames/eventCount stay zero until stop() */

    if(std::fwrite(hdr, 1, sizeof(hdr), m_fp) != sizeof(hdr))
    {
        err = "failed to write capture header";
        s_lastError = err;
        m_fp = NULL;
        return false;
    }

    m_active = true;
    return true;
}

void AdlCapture::writeEvent(uint32_t chip, uint8_t type, uint16_t reg, uint8_t val)
{
    if(!m_active)
        return;

    if(m_clock != m_lastEventFrame || m_eventCount == 0)
    {
        m_order = 0;
        m_lastEventFrame = m_clock;
    }

    uint8_t ev[ADL_CAP_EVENT_SIZE];
    std::memset(ev, 0, sizeof(ev));
    ev[0] = type;
    ev[1] = (uint8_t)chip;
    adlCapPutU16(ev + 2, m_order);
    adlCapPutU16(ev + 4, reg);
    ev[6] = val;
    /* ev[7] reserved */
    adlCapPutU64(ev + 8, m_clock);

    if(std::fwrite(ev, 1, sizeof(ev), m_fp) != sizeof(ev))
    {
        /* Keep the failure sticky: further writes are skipped. */
        s_lastError = "failed to write capture event";
        return;
    }
    ++m_eventCount;
    ++m_order;
}

void AdlCapture::logReg(uint32_t chip, uint16_t reg, uint8_t val)
{
    writeEvent(chip, ADL_CAP_EV_REG, reg, val);
}

void AdlCapture::logPan(uint32_t chip, uint16_t reg, uint8_t val)
{
    writeEvent(chip, ADL_CAP_EV_PAN, reg, val);
}

void AdlCapture::advanceFrames(uint64_t frames)
{
    m_clock += frames;
}

void AdlCapture::stop()
{
    if(!m_active)
        return;
    m_active = false;

    uint8_t hdr[ADL_CAP_HEADER_SIZE];
    std::memset(hdr, 0, sizeof(hdr));
    hdr[0] = (uint8_t)ADL_CAP_MAGIC0;
    hdr[1] = (uint8_t)ADL_CAP_MAGIC1;
    hdr[2] = (uint8_t)ADL_CAP_MAGIC2;
    hdr[3] = (uint8_t)ADL_CAP_MAGIC3;
    hdr[4] = (uint8_t)ADL_CAP_MAGIC4;
    hdr[5] = (uint8_t)ADL_CAP_MAGIC5;
    hdr[6] = (uint8_t)ADL_CAP_MAGIC6;
    hdr[7] = (uint8_t)ADL_CAP_MAGIC7;
    adlCapPutU32(hdr + 8,  ADL_CAP_VERSION);
    adlCapPutU32(hdr + 12, ADL_CAP_HEADER_SIZE);
    adlCapPutU32(hdr + 16, ADL_CAP_EVENT_SIZE);
    adlCapPutU32(hdr + 20, m_sampleRate);
    adlCapPutU32(hdr + 24, m_numChips);
    adlCapPutU32(hdr + 28, m_emulator);
    adlCapPutU32(hdr + 32, m_runAtPcmRate);
    adlCapPutU64(hdr + 36, m_clock);
    adlCapPutU64(hdr + 44, m_eventCount);

    if(std::fseek(m_fp, 0, SEEK_SET) == 0)
        std::fwrite(hdr, 1, sizeof(hdr), m_fp);
    std::fflush(m_fp);
    m_fp = NULL;
}

/* ---- inspection -------------------------------------------------------- */

static bool readHeader(FILE *fp, ADL_CaptureInfoData &info,
                       uint32_t &flags, std::string &err)
{
    uint8_t hdr[ADL_CAP_HEADER_SIZE];
    if(std::fseek(fp, 0, SEEK_SET) != 0)
    {
        err = "cannot rewind capture file";
        return false;
    }
    if(std::fread(hdr, 1, sizeof(hdr), fp) != sizeof(hdr))
    {
        err = "capture header is truncated";
        return false;
    }

    static const unsigned char magic[8] =
    {
        ADL_CAP_MAGIC0, ADL_CAP_MAGIC1, ADL_CAP_MAGIC2, ADL_CAP_MAGIC3,
        ADL_CAP_MAGIC4, ADL_CAP_MAGIC5, ADL_CAP_MAGIC6, ADL_CAP_MAGIC7
    };
    if(std::memcmp(hdr, magic, 8) != 0)
    {
        err = "not an ADL capture file (bad magic)";
        return false;
    }
    if(adlCapGetU32(hdr + 8) != ADL_CAP_VERSION)
    {
        err = "unsupported capture version";
        return false;
    }
    if(adlCapGetU32(hdr + 12) != ADL_CAP_HEADER_SIZE ||
       adlCapGetU32(hdr + 16) != ADL_CAP_EVENT_SIZE)
    {
        err = "unsupported capture layout";
        return false;
    }

    info.sampleRate  = adlCapGetU32(hdr + 20);
    info.numChips    = adlCapGetU32(hdr + 24);
    info.emulator    = adlCapGetU32(hdr + 28);
    flags            = adlCapGetU32(hdr + 32);
    info.runAtPcmRate = flags & 1u;
    info.totalFrames = adlCapGetU64(hdr + 36);
    info.eventCount  = adlCapGetU64(hdr + 44);

    if(info.sampleRate == 0 || info.numChips == 0)
    {
        err = "capture header has invalid rate/chip count";
        return false;
    }
    return true;
}

bool AdlCapture::inspectFile(FILE *fp, ADL_CaptureInfoData &info, std::string &err)
{
    long pos = std::ftell(fp);
    uint32_t flags = 0;
    bool ok = readHeader(fp, info, flags, err);
    if(ok)
        std::fseek(fp, pos, SEEK_SET);
    if(!ok)
        s_lastError = err;
    return ok;
}

#ifndef ADLMIDI_HW_OPL

static OPLChipBase *makeChip(uint32_t emulator)
{
    switch(emulator)
    {
#ifndef ADLMIDI_DISABLE_NUKED_EMULATOR
    case ADLMIDI_EMU_NUKED:
        return new NukedOPL3;
    case ADLMIDI_EMU_NUKED_174:
        return new NukedOPL3v174;
#endif
#ifndef ADLMIDI_DISABLE_DOSBOX_EMULATOR
    case ADLMIDI_EMU_DOSBOX:
        return new DosBoxOPL3;
#endif
#ifndef ADLMIDI_DISABLE_OPAL_EMULATOR
    case ADLMIDI_EMU_OPAL:
        return new OpalOPL3;
#endif
#ifndef ADLMIDI_DISABLE_JAVA_EMULATOR
    case ADLMIDI_EMU_JAVA:
        return new JavaOPL3;
#endif
    default:
        return NULL;
    }
}

static inline int32_t clampS16(int32_t x)
{
    if(x < -32768) return -32768;
    if(x >  32767) return  32767;
    return x;
}

bool AdlCapture::renderFile(FILE *fp, int frameBlock,
                            int16_t *out, size_t outFrames,
                            uint64_t *framesWritten,
                            std::string &err)
{
    if(framesWritten)
        *framesWritten = 0;
    if(!fp || !out)
    {
        err = "renderFile: null argument";
        s_lastError = err;
        return false;
    }
    if(frameBlock <= 0)
    {
        err = "renderFile: frame block must be positive";
        s_lastError = err;
        return false;
    }

    ADL_CaptureInfoData info;
    uint32_t flags = 0;
    if(!readHeader(fp, info, flags, err))
    {
        s_lastError = err;
        return false;
    }

    /* Build the same emulator set the recording was made with. */
    std::vector<OPLChipBase *> chips;
    for(uint32_t i = 0; i < info.numChips; ++i)
    {
        OPLChipBase *chip = makeChip(info.emulator);
        if(!chip)
        {
            err = "recording uses an emulator unavailable in this build";
            s_lastError = err;
            for(size_t k = 0; k < chips.size(); ++k)
                delete chips[k];
            return false;
        }
        chip->setChipId(i);
        chip->setRate(info.sampleRate);
        if(info.runAtPcmRate && chip->canRunAtPcmRate())
            chip->setRunningAtPcmRate(true);
        chips.push_back(chip);
    }

    const size_t block = (size_t)frameBlock;
    std::vector<int32_t> mixBuf(block * 2);

    uint64_t clock = 0;                 /* frames already rendered */
    uint64_t eventsApplied = 0;
    uint64_t lastFrame = 0;
    bool haveEvent = false;
    uint8_t ev[ADL_CAP_EVENT_SIZE];
    size_t outPos = 0;                  /* frames already written to out[] */

    bool ok = true;
    while(clock < info.totalFrames && outPos < outFrames)
    {
        /* Apply every event that becomes effective exactly at 'clock'.
         * Startup writes (frame 0) are therefore applied before the first
         * output frame, and same-frame events keep their stored order. */
        for(;;)
        {
            if(!haveEvent)
            {
                if(eventsApplied >= info.eventCount)
                    break;
                if(std::fread(ev, 1, sizeof(ev), fp) != sizeof(ev))
                {
                    err = "capture event stream is truncated";
                    ok = false;
                    break;
                }
                haveEvent = true;
            }

            uint8_t  type = ev[0];
            uint32_t chip = ev[1];
            uint16_t reg  = adlCapGetU16(ev + 4);
            uint8_t  val  = ev[6];
            uint64_t frame = adlCapGetU64(ev + 8);

            if(frame < lastFrame)
            {
                err = "capture event frame index moved backwards";
                ok = false;
                break;
            }
            if(frame > info.totalFrames)
            {
                err = "capture event frame index beyond recorded end";
                ok = false;
                break;
            }
            if(chip >= info.numChips)
            {
                err = "capture event references a chip outside the configuration";
                ok = false;
                break;
            }
            if(type != ADL_CAP_EV_REG && type != ADL_CAP_EV_PAN)
            {
                err = "capture event of unknown type";
                ok = false;
                break;
            }
            if(frame > clock)
                break; /* not effective yet; hold it for a later frame */

            if(type == ADL_CAP_EV_REG)
                chips[chip]->writeReg(reg, val);
            else
                chips[chip]->writePan(reg, val);

            lastFrame = frame;
            ++eventsApplied;
            haveEvent = false;
        }
        if(!ok)
            break;

        /* Stop the next generated run just before the next pending event so
         * it can be applied at its exact frame. The output is independent of
         * the chosen frameBlock: events are never applied across a boundary. */
        uint64_t untilEvent = info.totalFrames - clock;
        if(haveEvent)
        {
            uint64_t evFrame = adlCapGetU64(ev + 8);
            if(evFrame > clock && (evFrame - clock) < untilEvent)
                untilEvent = evFrame - clock;
        }

        uint64_t remain = info.totalFrames - clock;
        size_t thisBlock = block;
        if((uint64_t)thisBlock > remain)
            thisBlock = (size_t)remain;
        if((uint64_t)thisBlock > (outFrames - outPos))
            thisBlock = outFrames - outPos;
        if((uint64_t)thisBlock > untilEvent)
            thisBlock = (size_t)untilEvent;

        /* Render the segment, mixing chips exactly like adl_generate. */
        std::memset(&mixBuf[0], 0, thisBlock * 2 * sizeof(int32_t));
        if(chips.size() == 1)
            chips[0]->generate32(&mixBuf[0], thisBlock);
        else
            for(size_t c = 0; c < chips.size(); ++c)
                chips[c]->generateAndMix32(&mixBuf[0], thisBlock);

        for(size_t i = 0; i < thisBlock * 2; ++i)
            out[outPos * 2 + i] = (int16_t)clampS16(mixBuf[i]);

        outPos += thisBlock;
        clock += thisBlock;
    }

    /* Validate any trailing events (frame == totalFrames) without applying
     * them. A buffered event may already be held from the last segment. */
    if(ok)
    {
        while(eventsApplied < info.eventCount)
        {
            if(!haveEvent)
            {
                if(std::fread(ev, 1, sizeof(ev), fp) != sizeof(ev))
                {
                    err = "capture event stream is truncated";
                    ok = false;
                    break;
                }
                haveEvent = true;
            }
            uint32_t chip = ev[1];
            uint8_t  type = ev[0];
            uint64_t frame = adlCapGetU64(ev + 8);
            if(frame < lastFrame)
            {
                err = "capture event frame index moved backwards";
                ok = false;
                break;
            }
            if(frame > info.totalFrames)
            {
                err = "capture event frame index beyond recorded end";
                ok = false;
                break;
            }
            if(chip >= info.numChips)
            {
                err = "capture event references a chip outside the configuration";
                ok = false;
                break;
            }
            if(type != ADL_CAP_EV_REG && type != ADL_CAP_EV_PAN)
            {
                err = "capture event of unknown type";
                ok = false;
                break;
            }
            lastFrame = frame;
            ++eventsApplied;
            haveEvent = false;
        }
    }

    for(size_t k = 0; k < chips.size(); ++k)
        delete chips[k];

    if(ok && framesWritten)
        *framesWritten = clock;
    if(!ok)
        s_lastError = err;
    return ok;
}

#else /* ADLMIDI_HW_OPL */

bool AdlCapture::renderFile(FILE *, int, int16_t *, size_t,
                            uint64_t *, std::string &err)
{
    err = "offline render is not available on hardware OPL builds";
    s_lastError = err;
    return false;
}

#endif
