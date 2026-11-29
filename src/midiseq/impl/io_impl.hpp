
/*
 * BW_Midi_Sequencer - MIDI Sequencer for C++
 *
 * Copyright (c) 2015-2026 Vitaly Novichkov <admin@wohlnet.ru>
 *
 * Permission is hereby granted, free of charge, to any person obtaining
 * a copy of this software and associated documentation files (the "Software"),
 * to deal in the Software without restriction, including without limitation the
 * rights to use, copy, modify, merge, publish, distribute, sublicense, and/or
 * sell copies of the Software, and to permit persons to whom the Software is
 * furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included
 * in all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND,
 * EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES
 * OF MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT.
 * IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM,
 * DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE,
 * ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER
 * DEALINGS IN THE SOFTWARE.
 */

#pragma once
#ifndef BW_MIDISEQ_IO_IMPL_HPP
#define BW_MIDISEQ_IO_IMPL_HPP

#include <cstring>
#include <assert.h>

#include "../midi_sequencer.hpp"



static void layeredMakeBeginState(BW_MidiSequencer *seq, const BW_MidiRtInterface *iface)
{
    /* Install the ports of every track and reset the whole MIDI state once. */
    adl_smf2_installPorts(iface, seq->layeredTrackCount());

    if(iface->onSongStart)
        iface->onSongStart(iface->onSongStart_userData);
}

bool BW_MidiSequencer::layeredBeginPending() const
{
    return m_layeredNeedsBegin;
}

void BW_MidiSequencer::layeredBegin()
{
    m_layeredNeedsBegin = false;
    layeredMakeBeginState(this, m_interface);
}

bool BW_MidiSequencer::layeredDispatchDue()
{
    bool any = false;

    if(m_layeredNeedsBegin)
    {
        m_layeredNeedsBegin = false;
        layeredMakeBeginState(this, m_interface);
    }

    while(m_layered.hasNextEvent && adl_smf2_due(m_layered))
    {
        size_t tk = 0, ev = 0;
        if(!adl_smf2_pick(m_layered, tk, ev))
            break;

        adl_smf2_dispatch(m_interface, m_layered, tk,
                          m_layered.tracks[tk].events[ev], false);
        m_layered.tracks[tk].next = ev + 1;
        any = true;

        adl_smf2_refresh(m_layered, m_tempoMultiplier);
    }

    return any;
}

uint64_t BW_MidiSequencer::layeredFramesToNext() const
{
    return adl_smf2_framesUntilTarget(m_layered);
}

bool BW_MidiSequencer::layeredHasPending() const
{
    return m_layered.hasNextEvent;
}

uint64_t BW_MidiSequencer::layeredTailLeft() const
{
    if(m_layered.targetReal > m_layered.realPos)
        return m_layered.targetReal - m_layered.realPos;
    return 0;
}

void BW_MidiSequencer::layeredAdvance(uint64_t frames)
{
    adl_smf2_advance(m_layered, frames);
}

bool BW_MidiSequencer::layeredFinished() const
{
    return m_layered.finished;
}

void BW_MidiSequencer::layeredMarkFinished()
{
    m_layered.finished = true;
}

double BW_MidiSequencer::Tick(double s, double granularity)
{
    assert(m_interface); // MIDI output interface must be defined!

    if(m_layeredActive)
    {
        if(m_layeredNeedsBegin)
        {
            m_layeredNeedsBegin = false;
            layeredMakeBeginState(this, m_interface);
        }

        /* Advance the unified clock by the requested amount of wall time,
         * dispatching everything that becomes due along the way. */
        double advance = s * m_tempoMultiplier;
        if(advance < 0.0)
            advance = 0.0;
        uint64_t frames = static_cast<uint64_t>(advance *
                             static_cast<double>(m_layeredRate) + 0.5);

        uint64_t stepped = 0;
        while(stepped < frames)
        {
            if(!m_layered.hasNextEvent)
                break;

            uint64_t toEvent = adl_smf2_framesUntilTarget(m_layered);
            uint64_t step = (toEvent < (frames - stepped)) ? toEvent : (frames - stepped);

            if(step == 0)
            {
                if(!layeredDispatchDue())
                    break;
                continue;
            }

            layeredDispatchDue();
            adl_smf2_advance(m_layered, step);
            stepped += step;
        }

        if(stepped < frames)
            adl_smf2_advance(m_layered, frames - stepped);

        layeredDispatchDue();

        if(!m_layered.finished && !m_layered.hasNextEvent &&
           m_layered.realPos >= m_layered.targetReal)
            m_layered.finished = true;

        if(m_layered.finished)
            return 0.0;

        if(m_layered.hasNextEvent)
            return static_cast<double>(adl_smf2_framesUntilTarget(m_layered)) /
                   static_cast<double>(m_layeredRate);

        uint64_t tailLeft = (m_layered.targetReal > m_layered.realPos) ?
                            (m_layered.targetReal - m_layered.realPos) : 0;
        return static_cast<double>(tailLeft) / static_cast<double>(m_layeredRate);
    }

    s *= m_tempoMultiplier;
#ifdef ENABLE_BEGIN_SILENCE_SKIPPING
    if(CurrentPositionNew.began)
#endif
        m_currentPosition.wait -= s;
    m_currentPosition.absTimePosition += s;

    int antiFreezeCounter = 10000; // Limit 10000 loops to avoid freezing
    while((m_currentPosition.wait <= granularity * 0.5) && (antiFreezeCounter > 0))
    {
        if(!processEvents())
            break;
        if(m_currentPosition.wait <= 0.0)
            antiFreezeCounter--;
    }

    if(antiFreezeCounter <= 0)
        m_currentPosition.wait += 1.0; /* Add extra 1 second when over 10000 events
                                          with zero delay are been detected */

    if(m_currentPosition.wait < 0.0) // Avoid negative delay value!
        return 0.0;

    return m_currentPosition.wait;
}


int BW_MidiSequencer::playStream(uint8_t *stream, size_t length)
{
    int count = 0;
    size_t samples = static_cast<size_t>(length / static_cast<size_t>(m_time.frameSize));
    size_t left = samples;
    size_t periodSize = 0;
    uint8_t *stream_pos = stream;

    assert(m_interface->onPcmRender);

    if(m_layeredActive)
    {
        /* Pull the layered clock frame by frame. Every output frame is
         * generated after all events that are due on or before it have been
         * dispatched, so event instants are sample exact and the split of the
         * request into arbitrary pieces can't move them. */
        while(left > 0)
        {
            if(m_layered.finished)
                break;

            if(m_layeredNeedsBegin)
            {
                m_layeredNeedsBegin = false;
                layeredMakeBeginState(this, m_interface);
            }

            /* Run every event due at the current instant. */
            while(adl_smf2_due(m_layered) && m_layered.hasNextEvent)
            {
                size_t tk = 0, ev = 0;
                if(!adl_smf2_pick(m_layered, tk, ev))
                    break;

                adl_smf2_dispatch(m_interface, m_layered, tk,
                                  m_layered.tracks[tk].events[ev], false);
                m_layered.tracks[tk].next = ev + 1;

                adl_smf2_refresh(m_layered, m_tempoMultiplier);
            }

            if(!m_layered.hasNextEvent)
            {
                /* All events are done. Emit the silence tail up to the total
                 * length, then report the end. */
                uint64_t tailFrames = (m_layered.targetReal > m_layered.realPos) ?
                                      (m_layered.targetReal - m_layered.realPos) : 0;

                if(tailFrames == 0)
                {
                    m_layered.finished = true;
                    break;
                }

                size_t gen = static_cast<size_t>(
                    tailFrames < static_cast<uint64_t>(left) ? tailFrames
                                                             : static_cast<uint64_t>(left));

                if(stream)
                {
                    m_interface->onPcmRender(m_interface->onPcmRender_userData,
                                             stream_pos, gen * m_time.frameSize);
                    stream_pos += gen * m_time.frameSize;
                }

                count += static_cast<int>(gen);
                left -= gen;
                adl_smf2_advance(m_layered, gen);
                continue;
            }

            /* Generate exactly one frame. The event that is due at this frame
             * has already been dispatched. */
            if(stream)
            {
                m_interface->onPcmRender(m_interface->onPcmRender_userData,
                                         stream_pos, m_time.frameSize);
                stream_pos += m_time.frameSize;
            }

            ++count;
            --left;
            adl_smf2_advance(m_layered, 1);
        }

        return count * static_cast<int>(m_time.frameSize);
    }

    while(left > 0)
    {
        const double leftDelay = left / double(m_time.sampleRate);
        const double maxDelay = m_time.timeRest < leftDelay ? m_time.timeRest : leftDelay;
        if((positionAtEnd()) && (m_time.delay <= 0.0))
            break; // Stop to fetch samples at reaching the song end with disabled loop

        m_time.timeRest -= maxDelay;
        periodSize = static_cast<size_t>(static_cast<double>(m_time.sampleRate) * maxDelay);

        if(stream)
        {
            size_t generateSize = periodSize > left ? static_cast<size_t>(left) : static_cast<size_t>(periodSize);
            m_interface->onPcmRender(m_interface->onPcmRender_userData, stream_pos, generateSize * m_time.frameSize);
            stream_pos += generateSize * m_time.frameSize;
            count += generateSize;
            left -= generateSize;
            assert(left <= samples);
        }

        if(m_time.timeRest <= 0.0)
        {
            m_time.delay = Tick(m_time.delay, m_time.minDelay);
            m_time.timeRest += m_time.delay;
        }
    }

    return count * static_cast<int>(m_time.frameSize);
}

double BW_MidiSequencer::seek(double seconds, const double granularity)
{
    if(seconds < 0.0)
        return 0.0; // Seeking negative position is forbidden! :-P

    if(m_layeredActive)
    {
        if(seconds > m_layered.totalSeconds)
        {
            this->rewind();
            return 0.0;
        }

        /* Seek on the unified second timeline: each track restores its own
         * next event and its own tempo map, no global tempo is restored. */
        adl_smf2_seekPosition(m_layered, seconds, m_tempoMultiplier);

        /* Re-install the ports and reset the whole MIDI state once for the new
         * position (this also silences every voice on every port, the same way
         * the ordinary seek panics before restoring the controllers). */
        m_layeredNeedsBegin = false;
        layeredMakeBeginState(this, m_interface);

        /* Restore the controller state that was built up before the
         * destination, exactly like the ordinary seek: every event before the
         * destination is replayed with note-ons suppressed, and nothing at or
         * after the destination is consumed. Every track is restored on its own,
         * so no single global tempo is revived. */
        for(size_t tk = 0; tk < m_layered.tracks.size(); ++tk)
        {
            const AdlSMF2Track &track = m_layered.tracks[tk];

            for(size_t i = 0; i < track.next && i < track.events.size(); ++i)
            {
                const AdlSMF2Event &evt = track.events[i];
                adl_smf2_dispatch(m_interface, m_layered, tk, evt, true);
            }
        }

        m_time.reset();

        return static_cast<double>(adl_smf2_framesUntilTarget(m_layered)) /
               static_cast<double>(m_layeredRate);
    }

    const double granualityHalf = granularity * 0.5,
                 s = seconds; // m_setup.delay < m_setup.maxdelay ? m_setup.delay : m_setup.maxdelay;

    /* Attempt to go away out of song end must rewind position to begin */
    if(seconds > m_fullSongTimeLength)
    {
        this->rewind();
        return 0.0;
    }

    bool loopFlagState = m_loopEnabled;
    // Turn loop pooints off because it causes wrong position rememberin on a quick seek
    m_loopEnabled = false;

    /*
     * Seeking search is similar to regular ticking, except of next things:
     * - We don't processsing arpeggio and vibrato
     * - To keep correctness of the state after seek, begin every search from begin
     * - All sustaining notes must be killed
     * - Ignore Note-On events
     */
    this->rewind();

    /*
     * Set "loop Start" to false to prevent overwrite of loopStart position with
     * seek destinition position
     *
     * TODO: Detect & set loopStart position on load time to don't break loop while seeking
     */
    m_loop.caughtStart   = false;

    m_loop.temporaryBroken = (seconds >= m_loopEndTime);

    while((m_currentPosition.absTimePosition < seconds) &&
          (m_currentPosition.absTimePosition < m_fullSongTimeLength))
    {
        m_currentPosition.wait -= s;
        m_currentPosition.absTimePosition += s;
        int antiFreezeCounter = 10000; // Limit 10000 loops to avoid freezing
        double dstWait = m_currentPosition.wait + granualityHalf;
        while((m_currentPosition.wait <= granualityHalf)/*&& (antiFreezeCounter > 0)*/)
        {
            // std::fprintf(stderr, "wait = %g...\n", CurrentPosition.wait);
            if(!processEvents(true))
                break;
            // Avoid freeze because of no waiting increasing in more than 10000 cycles
            if(m_currentPosition.wait <= dstWait)
                antiFreezeCounter--;
            else
            {
                dstWait = m_currentPosition.wait + granualityHalf;
                antiFreezeCounter = 10000;
            }
        }
        if(antiFreezeCounter <= 0)
            m_currentPosition.wait += 1.0;/* Add extra 1 second when over 10000 events
                                             with zero delay are been detected */
    }

    if(m_currentPosition.wait < 0.0)
        m_currentPosition.wait = 0.0;

    if(m_atEnd)
    {
        this->rewind();
        m_loopEnabled = loopFlagState;
        return 0.0;
    }

    m_time.reset();
    m_time.delay = m_currentPosition.wait;

    m_loopEnabled = loopFlagState;
    return m_currentPosition.wait;
}

double BW_MidiSequencer::tell()
{
    if(m_layeredActive)
        return adl_smf2_tell(m_layered, m_tempoMultiplier);

    return m_currentPosition.absTimePosition;
}

double BW_MidiSequencer::timeLength()
{
    if(m_layeredActive)
        return m_layered.totalSeconds;

    return m_fullSongTimeLength;
}

double BW_MidiSequencer::getLoopStart()
{
    if(m_layeredActive)
        return -1.0;

    return m_loopStartTime;
}

double BW_MidiSequencer::getLoopEnd()
{
    if(m_layeredActive)
        return -1.0;

    return m_loopEndTime;
}

void BW_MidiSequencer::rewind()
{
    if(m_layeredActive)
    {
        adl_smf2_rewind(m_layered, m_tempoMultiplier);
        m_layeredNeedsBegin = true;
        m_time.reset();
        return;
    }

    m_currentPosition   = m_trackBeginPosition;
    m_atEnd             = false;

    m_loop.loopsCount = m_loopCount;
    m_loop.reset();
    m_loop.caughtStart  = true;
    m_loop.temporaryBroken = false;

    for(size_t tk = 0; tk < m_tracksCount; ++tk)
    {
        LoopState &loop = m_trackState[tk].loop;
        loop.reset();
        loop.temporaryBroken = false;
    }

    m_time.reset();

    // Clear any hanging timed notes
    duratedNoteClear();
    restoreSongState();
}

bool BW_MidiSequencer::positionAtEnd()
{
    if(m_layeredActive)
        return m_layered.finished;

    return m_atEnd;
}

double BW_MidiSequencer::getTempoMultiplier()
{
    return m_tempoMultiplier;
}

void BW_MidiSequencer::setTempo(double tempo)
{
    if(m_layeredActive)
        adl_smf2_setTempo(m_layered, m_tempoMultiplier, tempo);

    m_tempoMultiplier = tempo;
}

#endif /* BW_MIDISEQ_IO_IMPL_HPP */
