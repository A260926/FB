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

#ifndef ADLMIDI_SMF2_HPP
#define ADLMIDI_SMF2_HPP

/*
 * Data model and scheduling primitives of the layered Standard MIDI File
 * format 2 player. The implementation lives in src/adlmidi_smf2.cpp and is
 * driven by the existing BW_MidiSequencer, which owns an AdlSMF2Data instance.
 *
 * In the layered mode each track of a format 2 file is an independent
 * sequence. Every event is converted, once, into an integer position on a
 * nominal musical timeline measured in output frames (each track uses its own
 * tempo map, starting from 500000 microseconds per quarter note). During
 * playback the clock maps that musical timeline onto real output frames
 * through the current tempo multiplier; an event always lands on the first
 * real frame that is not earlier than its instant, and the rounding is done
 * once when the event becomes the next one to dispatch. Advancing the clock is
 * a pure function of the integer delivered-frame counter and of the current
 * clock segment, so pulling audio in arbitrary pieces can't accumulate drift.
 */

#include <string>
#include <vector>
#include <stdint.h>
#include <stddef.h>

struct BW_MidiRtInterface;

/*! One parsed Standard MIDI File event of a layered track */
struct AdlSMF2Event
{
    /*! Absolute tick position inside the track */
    uint64_t tick;
    /*! Nominal musical position, in output frames (rounded up once at load) */
    uint64_t frame;
    /*! Offset of the payload inside AdlSMF2Data::bank (when inBank is set) */
    size_t bankOffset;
    /*! Payload length (bank data or inline data) */
    uint32_t dataSize;
    /*! Event type: 0x08..0x0E channel events, 0xF0/0xF7 SysEx, 0xFF meta */
    uint8_t type;
    /*! Meta event subtype (valid for type == 0xFF) */
    uint8_t subtype;
    /*! MIDI channel of the originating event (0..15) */
    uint8_t channel;
    /*! Inline payload for short events */
    uint8_t inlineData[5];
    /*! Length of the inline payload */
    uint8_t inlineSize;
    /*! Payload is stored in the shared data bank */
    uint8_t inBank;

    AdlSMF2Event() :
        tick(0), frame(0), bankOffset(0), dataSize(0),
        type(0), subtype(0), channel(0), inlineSize(0), inBank(0)
    {
        inlineData[0] = inlineData[1] = inlineData[2] = 0;
        inlineData[3] = inlineData[4] = 0;
    }
};

/*! One independently timed track of a layered SMF2 song */
struct AdlSMF2Track
{
    /*! Parsed events, in the original in-track order */
    std::vector<AdlSMF2Event> events;
    /*! Index of the next event to dispatch */
    size_t next;
    /*! Position of the track end in nominal musical frames */
    uint64_t endFrame;
    /*! Position of the track end in seconds */
    double endSeconds;

    AdlSMF2Track() :
        next(0), endFrame(0), endSeconds(0.0)
    {}
};

/*! Complete state of a layered SMF2 song and of its playback clock */
struct AdlSMF2Data
{
    /*! Tracks in the file order */
    std::vector<AdlSMF2Track> tracks;
    /*! Storage of long event payloads (SysEx, long meta events) */
    std::vector<uint8_t> bank;

    /*! Unified song tail (the existing post-song wait), in seconds */
    double tail;
    /*! Total song length in seconds: max track end plus tail */
    double totalSeconds;
    /*! Total song length in nominal musical frames */
    uint64_t totalFrames;
    /*! Output sample rate used to build the musical timeline */
    uint32_t sampleRate;

    /**** Playback clock ****/

    /*! Real output frames delivered since the begin of the song */
    uint64_t realPos;
    /*! Origin of the current tempo-multiplier segment, in real frames */
    uint64_t segReal;
    /*! Origin of the current tempo-multiplier segment, in musical frames */
    long double segMus;
    /*! Musical frame of the next event, or of the end when no events are left */
    uint64_t targetMus;
    /*! Real output frame at which the next event (or the end) is due */
    uint64_t targetReal;
    /*! Are there events left to dispatch? */
    bool hasNextEvent;
    /*! All events have been dispatched and only the tail is left */
    bool atEnd;
    /*! The whole song, tail included, has been delivered */
    bool finished;

    AdlSMF2Data() :
        tail(1.0), totalSeconds(0.0), totalFrames(0), sampleRate(44100),
        realPos(0), segReal(0), segMus(0.0L), targetMus(0), targetReal(0),
        hasNextEvent(false), atEnd(false), finished(false)
    {}

    /*! Drop the loaded song and all playback state */
    void clear()
    {
        tracks.clear();
        bank.clear();
        tail = 1.0;
        totalSeconds = 0.0;
        totalFrames = 0;
        realPos = 0;
        segReal = 0;
        segMus = 0.0L;
        targetMus = 0;
        targetReal = 0;
        hasNextEvent = false;
        atEnd = false;
        finished = false;
    }
};

/**********************************************************************************
 *                                 Parsing                                        *
 **********************************************************************************/

/**
 * @brief Parse a format 2 Standard MIDI File into the layered data model
 * @param mem Pointer to the file image
 * @param size Size of the file image
 * @param sampleRate Output sample rate used to build the musical timeline
 * @param song Output data model
 * @param error Human-readable error description on failure
 * @return true on success
 *
 * Rejects SMPTE divisions, PPQN outside 1..9600, track counts outside 1..8,
 * loop markers and device/port switching meta events.
 */
bool adl_smf2_parse(const void *mem, size_t size, uint32_t sampleRate,
                    AdlSMF2Data &song, std::string &error);

/**********************************************************************************
 *                             Scheduling                                         *
 **********************************************************************************/

/**
 * @brief Recompute the next musical target from the per-track cursors
 * @param song Song state
 * @param multiplier Current tempo multiplier
 */
void adl_smf2_refresh(AdlSMF2Data &song, double multiplier);

/**
 * @brief Number of real output frames until the next event or the end
 */
uint64_t adl_smf2_framesUntilTarget(const AdlSMF2Data &song);

/**
 * @brief Is anything due at the current real position?
 */
bool adl_smf2_due(const AdlSMF2Data &song);

/**
 * @brief Pick the earliest pending event: time, then track, then in-track order
 * @return false when there are no pending events
 */
bool adl_smf2_pick(const AdlSMF2Data &song, size_t &trackIndex, size_t &eventIndex);

/**
 * @brief Advance the delivered-frame counter
 */
void adl_smf2_advance(AdlSMF2Data &song, uint64_t frames);

/**
 * @brief Current song position in seconds
 */
double adl_smf2_tell(const AdlSMF2Data &song, double multiplier);

/**
 * @brief Reopen the clock segment at the current position after a tempo change
 * @param oldMultiplier Tempo multiplier that was in effect before the change
 * @param newMultiplier Tempo multiplier that is in effect after the change
 */
void adl_smf2_setTempo(AdlSMF2Data &song, double oldMultiplier, double newMultiplier);

/**
 * @brief Rebuild the clock and track cursors at the begin of the song
 * @param multiplier Current tempo multiplier
 */
void adl_smf2_rewind(AdlSMF2Data &song, double multiplier);

/**
 * @brief Rebuild the clock and track cursors at the given song position
 * @param seconds Absolute song position in seconds
 * @param multiplier Current tempo multiplier
 *
 * Every cursor is left on the first event that is at or after the destination
 * instant, so a seek never consumes the event that belongs to the target
 * position. Events before the cursor are still available for the caller to
 * replay in order to restore the historical controller state.
 */
void adl_smf2_seekPosition(AdlSMF2Data &song, double seconds, double multiplier);

/**********************************************************************************
 *                              Dispatch                                          *
 **********************************************************************************/

/**
 * @brief Deliver one event to the real-time MIDI interface
 * @param iface MIDI interface owned by the sequencer
 * @param song Song data (payload bank)
 * @param track Track index (used to derive the port)
 * @param evt Event to deliver
 * @param isSeek Skip note-on events (seeking rules)
 */
void adl_smf2_dispatch(const BW_MidiRtInterface *iface, const AdlSMF2Data &song,
                       size_t track, const AdlSMF2Event &evt, bool isSeek);

/**
 * @brief Install the per-track ports ("SMF2/0", "SMF2/1", ...)
 * @param iface MIDI interface owned by the sequencer
 * @param trackCount Number of tracks
 */
void adl_smf2_installPorts(const BW_MidiRtInterface *iface, size_t trackCount);

#endif /* ADLMIDI_SMF2_HPP */
