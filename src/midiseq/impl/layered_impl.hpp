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
 * ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE
 * POSSIBILITY OF SUCH DAMAGE.
 */

#pragma once
#ifndef BW_MIDISEQ_LAYERED_IMPL_HPP
#define BW_MIDISEQ_LAYERED_IMPL_HPP

#include <cstring>
#include <string>

#include "../midi_sequencer.hpp"
#include "../../adlmidi_smf2.hpp"
#include "common.hpp"

/**********************************************************************************
 *                             Layered SMF2 loading                               *
 **********************************************************************************/

bool BW_MidiSequencer::parseLayeredSMF(FileAndMemReader &fr)
{
    size_t size = fr.fileSize();
    std::vector<uint8_t> image(size);
    std::string error;
    AdlSMF2Data song;

    fr.seek(0, FileAndMemReader::SET);

    if(size > 0 && fr.read(&image[0], 1, size) != size)
    {
        m_errorString.set(fr.fileName().c_str());
        m_errorString.append(": Failed to read the SMF2 data!\n");
        return false;
    }

    if(!adl_smf2_parse(image.empty() ? NULL : &image[0], size,
                       m_layeredRate, song, error))
    {
        m_errorString.set(fr.fileName().c_str());
        m_errorString.append(": ");
        m_errorString.append(error.c_str());
        m_errorString.append("\n");
        return false;
    }

    /* Publish the success of the load. */
    m_layeredActive = true;
    m_layeredNeedsBegin = true;

    m_layered.tracks.swap(song.tracks);
    m_layered.bank.swap(song.bank);
    m_layered.tail = song.tail;
    m_layered.totalSeconds = song.totalSeconds;
    m_layered.totalFrames = song.totalFrames;
    m_layered.sampleRate = song.sampleRate;

    m_fullSongTimeLength = m_layered.totalSeconds;
    m_postSongWaitDelay = m_layered.tail;

    m_smfFormat = 2;
    m_format = Format_MIDI;
    m_loopEnabled = false;
    m_loopCount = -1;
    m_atEnd = false;

    /* Every track is a virtual port of the loaded song. */
    m_tracksCount = m_layered.tracks.size();
    m_currentPosition.clear();
    m_trackBeginPosition.clear();

    m_time.reset();
    adl_smf2_rewind(m_layered, m_tempoMultiplier);

    return true;
}

#endif /* BW_MIDISEQ_LAYERED_IMPL_HPP */
