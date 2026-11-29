/*
 * libADLMIDI is a free Software MIDI synthesizer library with OPL3 emulation
 *
 * Original ADLMIDI code: Copyright (c) 2010-2014 Joel Yliluoma <bisqwit@iki.fi>
 * ADLMIDI Library API:   Copyright (c) 2015-2026 Vitaly Novichkov <admin@wohlnet.ru>
 *
 * Library is based on the ADLMIDI, a MIDI player for Linux and Windows with OPL3 emulation:
 * http://iki.fi/bisqwit/source/adlmidi.html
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

#ifndef ADLMIDI_DISABLE_MIDI_SEQUENCER

// Rename class to avoid ABI collisions
#define BW_MidiSequencer AdlMidiSequencer
#define BWMIDI_ENABLE_OPL_MUSIC_SUPPORT
// Inlucde MIDI sequencer class implementation
#include "midiseq/midi_sequencer_impl.hpp"

#include "adlmidi_midiplay.hpp"
#include "adlmidi_opl3.hpp"
#include "adlmidi_private.hpp"
#include "chips/opl_chip_base.h"

/****************************************************
 *           Real-Time MIDI calls proxies           *
 ****************************************************/

#ifdef ENABLE_HW_OPL_DOS
void adl_seq_dpmi_lock_begin() {}
#endif

static void rtNoteOn(void *userdata, uint8_t channel, uint8_t note, uint8_t velocity)
{
    MIDIplay *context = reinterpret_cast<MIDIplay *>(userdata);
    context->realTime_NoteOn(channel, note, velocity);
}

static void rtNoteOff(void *userdata, uint8_t channel, uint8_t note)
{
    MIDIplay *context = reinterpret_cast<MIDIplay *>(userdata);
    context->realTime_NoteOff(channel, note);
}

static void rtNoteAfterTouch(void *userdata, uint8_t channel, uint8_t note, uint8_t atVal)
{
    MIDIplay *context = reinterpret_cast<MIDIplay *>(userdata);
    context->realTime_NoteAfterTouch(channel, note, atVal);
}

static void rtChannelAfterTouch(void *userdata, uint8_t channel, uint8_t atVal)
{
    MIDIplay *context = reinterpret_cast<MIDIplay *>(userdata);
    context->realTime_ChannelAfterTouch(channel, atVal);
}

static void rtControllerChange(void *userdata, uint8_t channel, uint8_t type, uint8_t value)
{
    MIDIplay *context = reinterpret_cast<MIDIplay *>(userdata);
    context->realTime_Controller(channel, type, value);
}

static void rtPatchChange(void *userdata, uint8_t channel, uint8_t patch)
{
    MIDIplay *context = reinterpret_cast<MIDIplay *>(userdata);
    context->realTime_PatchChange(channel, patch);
}

static void rtPitchBend(void *userdata, uint8_t channel, uint8_t msb, uint8_t lsb)
{
    MIDIplay *context = reinterpret_cast<MIDIplay *>(userdata);
    context->realTime_PitchBend(channel, msb, lsb);
}

static void rtSysEx(void *userdata, const uint8_t *msg, size_t size)
{
    MIDIplay *context = reinterpret_cast<MIDIplay *>(userdata);
    context->realTime_SysEx(msg, size);
}


/* NonStandard calls */
static void rtRawOPL(void *userdata, uint8_t reg, uint8_t value)
{
    MIDIplay *context = reinterpret_cast<MIDIplay *>(userdata);
    return context->realTime_rawOPL2(reg, value);
}

static void rtDeviceSwitch(void *userdata, size_t track, const char *data, size_t length)
{
    MIDIplay *context = reinterpret_cast<MIDIplay *>(userdata);
    context->realTime_deviceSwitch(track, data, length);
}

static size_t rtCurrentDevice(void *userdata, size_t track)
{
    MIDIplay *context = reinterpret_cast<MIDIplay *>(userdata);
    return context->realTime_currentDevice(track);
}

static void rtSongBegin(void *userdata)
{
    MIDIplay *context = reinterpret_cast<MIDIplay *>(userdata);
    return context->realTime_ResetState();
}

/* NonStandard calls End */


void MIDIplay::initSequencerInterface()
{
    BW_MidiRtInterface *seq = new BW_MidiRtInterface;
    m_sequencerInterface.reset(seq);

    std::memset(seq, 0, sizeof(BW_MidiRtInterface));

    seq->onDebugMessage             = hooks.onDebugMessage;
    seq->onDebugMessage_userData    = hooks.onDebugMessage_userData;

    /* MIDI Real-Time calls */
    seq->rtUserData = this;
    seq->rt_noteOn  = rtNoteOn;
    seq->rt_noteOff = rtNoteOff;
    seq->rt_noteAfterTouch = rtNoteAfterTouch;
    seq->rt_channelAfterTouch = rtChannelAfterTouch;
    seq->rt_controllerChange = rtControllerChange;
    seq->rt_patchChange = rtPatchChange;
    seq->rt_pitchBend = rtPitchBend;
    seq->rt_systemExclusive = rtSysEx;

    /* NonStandard calls */
    seq->rt_rawOPL = rtRawOPL;
    seq->rt_deviceSwitch = rtDeviceSwitch;
    seq->rt_currentDevice = rtCurrentDevice;

    seq->onSongStart = rtSongBegin;
    seq->onSongStart_userData = this;

    seq->onloopStart = hooks.onLoopStart;
    seq->onloopStart_userData = hooks.onLoopStart_userData;
    seq->onloopEnd = hooks.onLoopEnd;
    seq->onloopEnd_userData = hooks.onLoopEnd_userData;
    /* NonStandard calls End */

    m_sequencer->setInterface(seq);
}

double MIDIplay::Tick(double s, double granularity)
{
    MidiSequencer &seqr = *m_sequencer;
    double ret = seqr.Tick(s, granularity);

    // s *= seqr.getTempoMultiplier();
    // TickIterators(s);

    return ret;
}

#ifndef ADLMIDI_HW_OPL
extern int adl_playSendStereoAudio(int samples_requested, ssize_t in_size,
                                   int32_t *in, ssize_t out_pos,
                                   ADL_UInt8 *left, ADL_UInt8 *right,
                                   const ADLMIDI_AudioFormat *format);
#endif

int MIDIplay::playLayered(int sampleCount, ADL_UInt8 *out_left, ADL_UInt8 *out_right,
                          const ADLMIDI_AudioFormat *format)
{
    MidiSequencer &seqr = *m_sequencer;
    Setup &setup = m_setup;

    const uint64_t maxFrames = 512; /* Same granularity as the ordinary pump */
    ssize_t gotten_len = 0;
    int framesLeft = sampleCount / 2;

    while(framesLeft > 0)
    {
        if(seqr.layeredFinished())
            break;

        if(seqr.layeredBeginPending())
            seqr.layeredBegin();

        /* Execute everything due at the current real position before producing
         * a single sample of it. */
        seqr.layeredDispatchDue();

        /* Distance to the next boundary: the next event, or the end of the
         * silence tail. */
        uint64_t boundary;

        if(seqr.layeredHasPending())
            boundary = seqr.layeredFramesToNext();
        else
        {
            boundary = seqr.layeredTailLeft();

            if(boundary == 0)
            {
                seqr.layeredMarkFinished();
                break;
            }
        }

        if(boundary == 0)
        {
            /* An event is due exactly here; dispatch it (no-op if already done
             * above) and re-evaluate. */
            if(!seqr.layeredDispatchDue())
            {
                /* Guard against a stuck clock. */
                seqr.layeredAdvance(1);
            }
            continue;
        }

        /* Never render past the boundary, so an event always executes before
         * the first sample of its own instant and never before samples that
         * precede it. The interval is also capped at the usual pump size. */
        uint64_t step = boundary < maxFrames ? boundary : maxFrames;
        int gen = (step < static_cast<uint64_t>(framesLeft))
                    ? static_cast<int>(step) : framesLeft;

        if(layeredRenderFrameRange(gen, gotten_len, out_left, out_right, format) == -1)
            return 0;

        framesLeft -= gen;
        gotten_len += static_cast<ssize_t>(gen) * 2;

        /* Advance by exactly the samples produced; the remaining distance is
         * recomputed on the next iteration, so no rounding is carried over. */
        seqr.layeredAdvance(static_cast<uint64_t>(gen));
        seqr.layeredDispatchDue();
        TickIterators(static_cast<double>(gen) / static_cast<double>(setup.PCM_RATE));
    }

    return static_cast<int>(gotten_len);
}

int MIDIplay::layeredRenderFrameRange(int frames, ssize_t outPos,
                                      ADL_UInt8 *outLeft, ADL_UInt8 *outRight,
                                      const ADLMIDI_AudioFormat *format)
{
    Synth &synth = *m_synth;
    int remaining = frames;
    ssize_t pos = outPos;

    while(remaining > 0)
    {
        int chunk = remaining > 512 ? 512 : remaining;
        int32_t *out_buf = m_outBuf;
        size_t phys = static_cast<size_t>(chunk) * 2;

        std::memset(out_buf, 0, phys * sizeof(out_buf[0]));

        unsigned int chips = synth.m_numChips;

        if(chips == 1)
            synth.m_chips[0]->generate32(out_buf, static_cast<size_t>(chunk));
        else
        {
            for(size_t card = 0; card < chips; ++card)
                synth.m_chips[card]->generateAndMix32(out_buf, static_cast<size_t>(chunk));
        }

        if(adl_playSendStereoAudio(static_cast<int>(pos + phys), chunk, out_buf,
                                   pos, outLeft, outRight, format) == -1)
            return -1;

        pos += static_cast<ssize_t>(phys);
        remaining -= chunk;
    }

    return 0;
}

#ifdef ENABLE_HW_OPL_DOS
void adl_seq_dpmi_lock_end() {}
#endif

#endif /* ADLMIDI_DISABLE_MIDI_SEQUENCER */
