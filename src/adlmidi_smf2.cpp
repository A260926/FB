/*
 * libADLMIDI is a free Software MIDI synthesizer library with OPL3 emulation
 *
 * ADLMIDI Library API:   Copyright (c) 2015-2026 Vitaly Novichkov <admin@wohlnet.ru>
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 */

/**********************************************************************************
 *                     Layered Standard MIDI File format 2 player                *
 **********************************************************************************
 *
 * In the layered mode every track of a format 2 file is an independent sequence:
 *
 *  - each track starts at its own tick zero and keeps its own tempo map
 *    (starting from 500000 microseconds per quarter note);
 *  - a tempo change only affects the time conversion of its own track, from the
 *    tick where the event sits; when several tempo events share a tick, the last
 *    one in the in-track order wins for the time that follows that tick;
 *  - all tracks are mapped into one second-based timeline, and due events are
 *    dispatched by (time, original track index, in-track index);
 *  - a track that has ended does not stop the others, and the total length of
 *    the song is the maximum of the per-track end times plus the usual song
 *    tail;
 *  - events that are due at an instant are executed before the output sample of
 *    that instant.
 *
 * Every event is converted, once at load, into an integer position on a nominal
 * musical timeline measured in output frames at tempo 1.0. The target real
 * frame of an event is obtained from that timeline exactly once, when the event
 * becomes the next one to dispatch; from then on the delivered-frame counter is
 * compared with the stored target. The counter is an integer, so pulling audio
 * in arbitrary pieces can never accumulate rounding drift.
 *
 * The module is a pure scheduler: it parses, converts positions into real
 * output frames and delivers events through the sequencer's real-time MIDI
 * interface. It doesn't render audio and never opens a player per track.
 */

#include "adlmidi_smf2.hpp"

#include <cmath>
#include <cstring>
#include <string>

#include <cstdio>
#include "midiseq/midi_sequencer.h"

/**********************************************************************************
 *                              Constants and helpers                              *
 **********************************************************************************/

namespace
{

/*! Largest supported PPQN */
const uint32_t SMF2_MAX_PPQN = 9600;
/*! Largest supported number of tracks */
const size_t SMF2_MAX_TRACKS = 8;
/*! Default tempo, microseconds per quarter note */
const uint32_t SMF2_DEFAULT_TEMPO = 500000;
/*! Length of the song tail appended by the existing sequencer, in seconds */
const double SMF2_TAIL = 1.0;

/*! Read a big-endian unsigned value from a byte buffer */
uint64_t readBE(const uint8_t *p, size_t n)
{
    uint64_t v = 0;
    for(size_t i = 0; i < n; ++i)
        v = (v << 8) | p[i];
    return v;
}

/*! Read a big-endian variable-length quantity */
bool readVLQ(const uint8_t *&p, const uint8_t *end, uint64_t &out)
{
    uint64_t v = 0;
    unsigned count = 0;

    for(;;)
    {
        if(p >= end)
            return false;

        uint8_t b = *p++;

        if(count >= 7)
            return false; // Longer than any tick position we can trust

        v = (v << 7) | (b & 0x7F);
        ++count;

        if((b & 0x80) == 0)
            break;
    }

    out = v;
    return true;
}

/*!
 * \brief Conversion state of one track while building its nominal timeline
 */
struct Smf2Converter
{
    /*! Current tempo, microseconds per quarter note */
    uint32_t tempo;
    /*! Absolute tick already converted */
    uint64_t tick;
    /*! Seconds accumulated up to the converted tick */
    long double seconds;
    /*! Output sample rate */
    uint32_t rate;
    /*! Ticks per quarter note */
    uint32_t ppqn;

    Smf2Converter(uint32_t rate_, uint32_t ppqn_) :
        tempo(SMF2_DEFAULT_TEMPO), tick(0), seconds(0.0L),
        rate(rate_), ppqn(ppqn_)
    {}

    /*! Advance the conversion state up to dstTick with the current tempo */
    void advanceTo(uint64_t dstTick)
    {
        if(dstTick <= tick)
            return;

        uint64_t delta = dstTick - tick;
        seconds += static_cast<long double>(delta) *
                   static_cast<long double>(tempo) /
                   (static_cast<long double>(ppqn) * 1000000.0L);
        tick = dstTick;
    }

    /*! Advance up to dstTick and return seconds and nominal frames */
    void convert(uint64_t dstTick, double &secondsOut, uint64_t &frameOut)
    {
        advanceTo(dstTick);
        secondsOut = static_cast<double>(seconds);
        frameOut = static_cast<uint64_t>(std::ceil(seconds *
                                         static_cast<long double>(rate)));
    }
};

/*! Check whether an event is a device/port switching meta event */
bool isForbiddenMeta(uint8_t subtype)
{
    /* 0x09 is the "device name"/port switch meta event, 0x21 is the "MIDI port"
     * meta event: both describe a port switch inside the input. */
    return subtype == 0x09 || subtype == 0x21;
}

/*! Check whether a meta event carries one of the loop markers of the sequencer */
bool isLoopMarker(const uint8_t *data, size_t len)
{
    static const char startTag[] = "loopstart";
    static const char endTag[] = "loopend";

    if(len == sizeof(startTag) - 1 && std::memcmp(data, startTag, len) == 0)
        return true;

    if(len == sizeof(endTag) - 1 && std::memcmp(data, endTag, len) == 0)
        return true;

    if(len > 10 && std::memcmp(data, "loopstart=", 10) == 0)
        return true;

    if(len > 8 && std::memcmp(data, "loopend=", 8) == 0)
        return true;

    return false;
}

/*!
 * \brief Parse the events of a single track into the track storage
 */
bool parseTrack(const uint8_t *data, size_t size, AdlSMF2Data &song,
                AdlSMF2Track &track, std::string &error)
{
    const uint8_t *p = data;
    const uint8_t *end = data + size;
    uint8_t runningStatus = 0;
    bool gotEndOfTrack = false;
    uint64_t tick = 0;

    while(p < end)
    {
        uint64_t delta = 0;
        if(!readVLQ(p, end, delta))
        {
            error = "SMF2: malformed variable-length value";
            return false;
        }

        tick += delta;

        if(p >= end)
        {
            error = "SMF2: truncated track data";
            return false;
        }

        AdlSMF2Event evt;
        evt.tick = tick;

        uint8_t status = *p;

        if(status < 0x80)
        {
            /* Running status: repeat the previous channel status */
            if(runningStatus < 0x80 || runningStatus >= 0xF0)
            {
                error = "SMF2: running status without a previous status";
                return false;
            }
            status = runningStatus;
        }
        else
            ++p;

        if(status >= 0xF0)
        {
            switch(status)
            {
            case 0xF0: /* SysEx, type 1 */
            case 0xF7: /* SysEx, type 2 (or an escaped event) */
            {
                uint64_t len64 = 0;
                if(!readVLQ(p, end, len64) || len64 > (uint64_t)(end - p))
                {
                    error = "SMF2: truncated SysEx event";
                    return false;
                }

                size_t len = static_cast<size_t>(len64);
                evt.type = (status == 0xF0) ? 0xF0 : 0xF7;
                evt.bankOffset = song.bank.size();
                evt.dataSize = static_cast<uint32_t>(len);
                evt.inBank = 1;
                song.bank.insert(song.bank.end(), p, p + len);
                p += len;
                break;
            }

            case 0xFF: /* Meta event */
            {
                if(p >= end)
                {
                    error = "SMF2: truncated meta event";
                    return false;
                }

                uint8_t subtype = *p++;
                uint64_t len64 = 0;
                if(!readVLQ(p, end, len64) || len64 > (uint64_t)(end - p))
                {
                    error = "SMF2: truncated meta event payload";
                    return false;
                }

                size_t len = static_cast<size_t>(len64);

                if(isForbiddenMeta(subtype))
                {
                    error = "SMF2: device/port switching meta events are not supported";
                    return false;
                }

                if((subtype == 0x06 || subtype == 0x07) && isLoopMarker(p, len))
                {
                    error = "SMF2: loop markers are not supported";
                    return false;
                }

                evt.type = 0xFF;
                evt.subtype = subtype;

                if(subtype == 0x2F) /* End of track */
                {
                    p += len;
                    gotEndOfTrack = true;
                    track.events.push_back(evt);
                    continue;
                }

                if(subtype == 0x51) /* Tempo change */
                {
                    if(len != 3)
                    {
                        error = "SMF2: malformed tempo event";
                        return false;
                    }
                    evt.inlineData[0] = p[0];
                    evt.inlineData[1] = p[1];
                    evt.inlineData[2] = p[2];
                    evt.inlineSize = 3;
                }
                else if(len <= sizeof(evt.inlineData))
                {
                    std::memcpy(evt.inlineData, p, len);
                    evt.inlineSize = static_cast<uint8_t>(len);
                }
                else
                {
                    evt.bankOffset = song.bank.size();
                    evt.dataSize = static_cast<uint32_t>(len);
                    evt.inBank = 1;
                    song.bank.insert(song.bank.end(), p, p + len);
                }

                p += len;
                track.events.push_back(evt);
                break;
            }

            default:
                /* F1..F6 and F8..FE are system common/realtime events, illegal
                 * in a standard MIDI file. */
                error = "SMF2: unsupported system event";
                return false;
            }

            if(gotEndOfTrack)
            {
                /* Anything that follows the end-of-track marker is padding. */
                break;
            }

            continue;
        }

        /* Channel voice event 0x80..0xEF */
        runningStatus = status;
        ++tick; /* placeholder to keep a not-used warning away */
        --tick;

        uint8_t type = (status >> 4) & 0x0F;
        size_t need;

        switch(type)
        {
        case 0x08: case 0x09: case 0x0A: case 0x0B: case 0x0E:
            need = 2;
            break;
        case 0x0C: case 0x0D:
            need = 1;
            break;
        default:
            error = "SMF2: unsupported channel event";
            return false;
        }

        if(need > (size_t)(end - p))
        {
            error = "SMF2: truncated channel event";
            return false;
        }

        evt.type = type;
        evt.channel = status & 0x0F;
        std::memcpy(evt.inlineData, p, need);
        evt.inlineSize = static_cast<uint8_t>(need);
        p += need;

        track.events.push_back(evt);
    }

    if(!gotEndOfTrack)
    {
        error = "SMF2: track has no end-of-track event";
        return false;
    }

    return true;
}

} // namespace

/**********************************************************************************
 *                              Song parsing                                       *
 **********************************************************************************/

bool adl_smf2_parse(const void *mem, size_t size, uint32_t sampleRate,
                    AdlSMF2Data &song, std::string &error)
{
    const uint8_t *data = static_cast<const uint8_t *>(mem);
    const uint8_t *end = data + size;

    song.clear();
    song.sampleRate = sampleRate;

    /* Header */

    if(size < 14 || std::memcmp(data, "MThd", 4) != 0)
    {
        error = "SMF2: MThd signature is not found";
        return false;
    }

    uint64_t headerLength = readBE(data + 4, 4);
    if(headerLength < 6 || headerLength > (uint64_t)(size - 8))
    {
        error = "SMF2: invalid MThd header length";
        return false;
    }

    uint32_t format = static_cast<uint32_t>(readBE(data + 8, 2));
    uint32_t trackCount = static_cast<uint32_t>(readBE(data + 10, 2));
    uint32_t division = static_cast<uint32_t>(readBE(data + 12, 2));

    if(format != 2)
    {
        error = "SMF2: only format 2 files are supported by the layered mode";
        return false;
    }

    if((division & 0x8000) != 0)
    {
        error = "SMF2: SMPTE time division is not supported";
        return false;
    }

    if(division < 1 || division > SMF2_MAX_PPQN)
    {
        error = "SMF2: PPQN is out of the supported range (1..9600)";
        return false;
    }

    if(trackCount < 1 || trackCount > SMF2_MAX_TRACKS)
    {
        error = "SMF2: track count is out of the supported range (1..8)";
        return false;
    }

    /* Collect the tracks. The header may carry extra bytes. */

    const uint8_t *p = data + 8 + headerLength;
    song.tracks.resize(trackCount);

    for(uint32_t tk = 0; tk < trackCount; ++tk)
    {
        if((size_t)(end - p) < 8 || std::memcmp(p, "MTrk", 4) != 0)
        {
            error = "SMF2: MTrk signature is not found";
            return false;
        }

        uint64_t trackLength = readBE(p + 4, 4);
        p += 8;

        if(trackLength > (uint64_t)(end - p))
        {
            error = "SMF2: truncated track chunk";
            return false;
        }

        if(!parseTrack(p, static_cast<size_t>(trackLength), song, song.tracks[tk], error))
            return false;

        p += trackLength;
    }

    /* Build the per-track tempo maps and the nominal frame timeline. */

    double maxEndSeconds = 0.0;
    uint64_t maxEndFrames = 0;

    for(uint32_t tk = 0; tk < trackCount; ++tk)
    {
        AdlSMF2Track &track = song.tracks[tk];
        Smf2Converter conv(sampleRate, division);
        std::vector<AdlSMF2Event> &events = track.events;
        size_t tempoIndex = 0;

        for(size_t i = 0; i < events.size(); ++i)
        {
            AdlSMF2Event &evt = events[i];

            /* Tempos placed strictly before this event shape the interval that
             * leads up to the event's tick. A tempo placed exactly on the tick
             * only takes effect for the time that follows that tick, so it is
             * applied after the conversion of the events on the tick (below). */
            for(; tempoIndex < events.size(); ++tempoIndex)
            {
                const AdlSMF2Event &t = events[tempoIndex];
                if(!(t.type == 0xFF && t.subtype == 0x51))
                    continue;
                if(t.tick >= evt.tick)
                    break;
                conv.advanceTo(t.tick);
                conv.tempo = static_cast<uint32_t>(readBE(t.inlineData, 3));
                if(conv.tempo == 0)
                    conv.tempo = 1; /* A zero tempo would freeze the timeline */
            }

            double seconds = 0.0;
            uint64_t frame = 0;
            conv.convert(evt.tick, seconds, frame);
            evt.frame = frame;

            /* Consume every tempo placed at this tick; the last one on the tick
             * wins for the time that follows it. */
            for(; tempoIndex < events.size(); ++tempoIndex)
            {
                const AdlSMF2Event &t = events[tempoIndex];
                if(!(t.type == 0xFF && t.subtype == 0x51))
                    continue;
                if(t.tick > evt.tick)
                    break;
                conv.tempo = static_cast<uint32_t>(readBE(t.inlineData, 3));
                if(conv.tempo == 0)
                    conv.tempo = 1;
            }

            if(evt.type == 0xFF && evt.subtype == 0x2F)
            {
                track.endSeconds = seconds;
                track.endFrame = frame;
            }
        }

        if(track.events.empty())
        {
            track.endSeconds = 0.0;
            track.endFrame = 0;
        }

        if(track.endSeconds > maxEndSeconds)
            maxEndSeconds = track.endSeconds;

        if(track.endFrame > maxEndFrames)
            maxEndFrames = track.endFrame;
    }

    song.tail = SMF2_TAIL;
    song.totalSeconds = maxEndSeconds + song.tail;
    song.totalFrames = static_cast<uint64_t>(std::ceil(
        static_cast<long double>(song.totalSeconds) *
        static_cast<long double>(sampleRate)));

    return true;
}

/**********************************************************************************
 *                              Scheduling                                         *
 **********************************************************************************/

void adl_smf2_refresh(AdlSMF2Data &song, double multiplier)
{
    uint64_t bestFrame = 0;
    bool found = false;

    for(size_t tk = 0; tk < song.tracks.size(); ++tk)
    {
        const AdlSMF2Track &track = song.tracks[tk];
        if(track.next >= track.events.size())
            continue;

        uint64_t frame = track.events[track.next].frame;

        if(!found || frame < bestFrame)
        {
            found = true;
            bestFrame = frame;
        }
    }

    song.hasNextEvent = found;
    song.targetMus = found ? bestFrame : song.totalFrames;
    song.atEnd = !found;

    /* Real target is derived from the current clock segment. An instant that
     * doesn't land on an integer frame is rounded up to the first frame that is
     * not earlier than it. */
    long double delta = static_cast<long double>(song.targetMus) - song.segMus;
    song.targetReal = song.segReal +
        static_cast<uint64_t>(std::ceil(delta / static_cast<long double>(multiplier)));
}

uint64_t adl_smf2_framesUntilTarget(const AdlSMF2Data &song)
{
    if(song.targetReal <= song.realPos)
        return 0;
    return song.targetReal - song.realPos;
}

bool adl_smf2_due(const AdlSMF2Data &song)
{
    return song.realPos >= song.targetReal;
}

bool adl_smf2_pick(const AdlSMF2Data &song, size_t &trackIndex, size_t &eventIndex)
{
    uint64_t bestFrame = 0;
    bool found = false;
    size_t bestTrack = 0;

    for(size_t tk = 0; tk < song.tracks.size(); ++tk)
    {
        const AdlSMF2Track &track = song.tracks[tk];
        if(track.next >= track.events.size())
            continue;

        uint64_t frame = track.events[track.next].frame;

        if(!found || frame < bestFrame)
        {
            found = true;
            bestFrame = frame;
            bestTrack = tk;
        }
    }

    if(!found)
        return false;

    trackIndex = bestTrack;
    eventIndex = song.tracks[bestTrack].next;
    return true;
}

void adl_smf2_advance(AdlSMF2Data &song, uint64_t frames)
{
    song.realPos += frames;
}

double adl_smf2_tell(const AdlSMF2Data &song, double multiplier)
{
    /* positionTell mirrors the ordinary sequencer: it reports the musical
     * position, which advances at the tempo multiplier rate. */
    long double currentMus = static_cast<long double>(song.segMus) +
        static_cast<long double>(song.realPos - song.segReal) *
        static_cast<long double>(multiplier);

    if(currentMus < 0.0L)
        return 0.0;

    return static_cast<double>(currentMus / static_cast<long double>(song.sampleRate));
}

void adl_smf2_setTempo(AdlSMF2Data &song, double oldMultiplier, double newMultiplier)
{
    long double currentMus = static_cast<long double>(song.segMus) +
        static_cast<long double>(song.realPos - song.segReal) *
        static_cast<long double>(oldMultiplier);

    song.segReal = song.realPos;
    song.segMus = currentMus;

    long double delta = static_cast<long double>(song.targetMus) - song.segMus;
    song.targetReal = song.segReal +
        static_cast<uint64_t>(std::ceil(delta / static_cast<long double>(newMultiplier)));
}

void adl_smf2_rewind(AdlSMF2Data &song, double multiplier)
{
    for(size_t tk = 0; tk < song.tracks.size(); ++tk)
        song.tracks[tk].next = 0;

    song.realPos = 0;
    song.segReal = 0;
    song.segMus = 0.0L;
    song.finished = false;

    adl_smf2_refresh(song, multiplier);
}

void adl_smf2_seekPosition(AdlSMF2Data &song, double seconds, double multiplier)
{
    if(seconds < 0.0)
        seconds = 0.0;

    /* Convert the destination instant into nominal musical frames. The seek
     * round-trips through the nominal timeline, which is independent of the
     * current tempo multiplier. A small epsilon absorbs the binary rounding of
     * the seconds value so an exact frame boundary is not pushed one frame
     * late. */
    uint64_t musical = static_cast<uint64_t>(std::ceil(
        static_cast<long double>(seconds) *
        static_cast<long double>(song.sampleRate) - 1e-6L));

    /* Every track keeps its own tempo map; restore each cursor independently,
     * keeping the first event that is at or after the destination instant. */
    for(size_t tk = 0; tk < song.tracks.size(); ++tk)
    {
        AdlSMF2Track &track = song.tracks[tk];
        size_t i = 0;

        while(i < track.events.size() && track.events[i].frame < musical)
            ++i;

        track.next = i;
    }

    song.realPos = musical;
    song.segReal = musical;
    song.segMus = static_cast<long double>(musical);
    song.finished = false;

    adl_smf2_refresh(song, multiplier);

    if(song.targetReal < song.realPos)
        song.targetReal = song.realPos;
}

/**********************************************************************************
 *                              Dispatch                                          *
 **********************************************************************************/

/*! Deliver one short channel event to the real-time interface */
static void dispatchChannel(const BW_MidiRtInterface *iface, uint8_t channel,
                            const AdlSMF2Event &evt, bool isSeek)
{
    if(!iface)
        return;

    switch(evt.type)
    {
    case 0x08: /* Note off */
        if(isSeek)
            break; /* Seeking kills every sounding note, then ignores history */
        if(iface->rt_noteOff)
            iface->rt_noteOff(iface->rtUserData, channel, evt.inlineData[0]);
        if(iface->rt_noteOffVel)
            iface->rt_noteOffVel(iface->rtUserData, channel, evt.inlineData[0], evt.inlineData[1]);
        break;

    case 0x09: /* Note on (velocity 0 is a note off) */
        if(isSeek)
            break; /* History note-ons are ignored, including velocity-0 ones */
        if(evt.inlineData[1] == 0)
        {
            if(iface->rt_noteOff)
                iface->rt_noteOff(iface->rtUserData, channel, evt.inlineData[0]);
            if(iface->rt_noteOffVel)
                iface->rt_noteOffVel(iface->rtUserData, channel, evt.inlineData[0], 0);
        }
        else
        {
            if(iface->rt_noteOn)
                iface->rt_noteOn(iface->rtUserData, channel, evt.inlineData[0], evt.inlineData[1]);
        }
        break;

    case 0x0A: /* Note aftertouch */
        if(iface->rt_noteAfterTouch)
            iface->rt_noteAfterTouch(iface->rtUserData, channel, evt.inlineData[0], evt.inlineData[1]);
        break;

    case 0x0B: /* Controller change */
        if(iface->rt_controllerChange)
            iface->rt_controllerChange(iface->rtUserData, channel, evt.inlineData[0], evt.inlineData[1]);
        break;

    case 0x0C: /* Patch change */
        if(iface->rt_patchChange)
            iface->rt_patchChange(iface->rtUserData, channel, evt.inlineData[0]);
        break;

    case 0x0D: /* Channel aftertouch */
        if(iface->rt_channelAfterTouch)
            iface->rt_channelAfterTouch(iface->rtUserData, channel, evt.inlineData[0]);
        break;

    case 0x0E: /* Pitch bend */
        if(iface->rt_pitchBend)
            iface->rt_pitchBend(iface->rtUserData, channel, evt.inlineData[1], evt.inlineData[0]);
        break;

    default:
        break;
    }
}

void adl_smf2_installPorts(const BW_MidiRtInterface *iface, size_t trackCount)
{
    if(!iface || !iface->rt_deviceSwitch)
        return;

    for(size_t tk = 0; tk < trackCount; ++tk)
    {
        char name[32];
        snprintf(name, sizeof(name), "SMF2/%u", static_cast<unsigned>(tk));
        iface->rt_deviceSwitch(iface->rtUserData, tk, name,
                               std::strlen(name));
    }
}

void adl_smf2_dispatch(const BW_MidiRtInterface *iface, const AdlSMF2Data &song,
                       size_t track, const AdlSMF2Event &evt, bool isSeek)
{
    if(!iface)
        return;

    if(evt.type == 0xFF)
    {
        switch(evt.subtype)
        {
        case 0x2F: /* End of track: other tracks keep going */
        case 0x51: /* Tempo: baked into the per-track map, never forwarded */
            return;

        default:
            if(iface->rt_metaEvent)
            {
                const uint8_t *data = evt.inBank ? (&song.bank[0] + evt.bankOffset)
                                                 : evt.inlineData;
                iface->rt_metaEvent(iface->rtUserData, evt.subtype, data,
                                    evt.inBank ? evt.dataSize : evt.inlineSize);
            }
            return;
        }
    }

    if(evt.type == 0xF0 || evt.type == 0xF7)
    {
        if(iface->rt_systemExclusive)
        {
            const uint8_t *data = evt.inBank ? (&song.bank[0] + evt.bankOffset)
                                             : evt.inlineData;
            iface->rt_systemExclusive(iface->rtUserData, data,
                                      evt.inBank ? evt.dataSize : evt.inlineSize);
        }
        return;
    }

    /* Route the event through the port of its own track. The interface's
     * current-device hook returns the channel offset established for that
     * track by the port installation, so the same MIDI channel on two tracks
     * ends up in two independent channel states. */
    uint8_t channel = evt.channel;
    if(iface->rt_currentDevice)
        channel = static_cast<uint8_t>((evt.channel & 0x0F) +
            iface->rt_currentDevice(iface->rtUserData, track));

    dispatchChannel(iface, channel, evt, isSeek);
}

