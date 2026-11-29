/*****************************************************************
|
|    AP4 - Edited Sample Reader
|
|    Copyright 2002-2008 Axiomatic Systems, LLC
|
|
|    This file is part of Bento4/AP4 (MP4 Atom Processing Library).
|
|    Unless you have obtained Bento4 under a difference license,
|    this version of Bento4 is Bento4|GPL.
|    Bento4|GPL is free software; you can redistribute it and/or modify
|    it under the terms of the GNU General Public License as published by
|    the Free Software Foundation; either version 2, or (at your option)
|    any later version.
|
|    Bento4|GPL is distributed in the hope that it will be useful,
|    but WITHOUT ANY WARRANTY; without even the implied warranty of
|    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
|    GNU General Public License for more details.
|
|    You should have received a copy of the GNU General Public License
|    along with Bento4|GPL; see the file COPYING.  If not, write to the
|    Free Software Foundation, 59 Temple Place - Suite 330, Boston, MA
|    02111-1307, USA.
|
 ****************************************************************/

/*----------------------------------------------------------------------
|   includes
+---------------------------------------------------------------------*/
#include "Ap4EditedSampleReader.h"
#include "Ap4SampleSpool.h"
#include "Ap4Track.h"
#include "Ap4Sample.h"
#include "Ap4SampleTable.h"
#include "Ap4SampleDescription.h"
#include "Ap4ByteStream.h"
#include "Ap4ElstAtom.h"
#include "Ap4CttsAtom.h"
#include "Ap4TrakAtom.h"
#include "Ap4ContainerAtom.h"
#include "Ap4Atom.h"
#include "Ap4Utils.h"
#include <vector>
#include <algorithm>

/*----------------------------------------------------------------------
|   constants
+---------------------------------------------------------------------*/
static const AP4_Size AP4_EDITED_READER_BUFFER_SIZE = 65536;

/*----------------------------------------------------------------------
|   overflow-safe helpers
+---------------------------------------------------------------------*/
static AP4_UI64 AP4_EditedGcd(AP4_UI64 a, AP4_UI64 b)
{
    while (b) {
        AP4_UI64 t = a % b;
        a = b;
        b = t;
    }
    return a;
}

static bool AP4_EditedMulUI64(AP4_UI64 a, AP4_UI64 b, AP4_UI64& result)
{
    if (a != 0 && b > (~(AP4_UI64)0)/a) return false;
    result = a*b;
    return true;
}

static bool AP4_EditedAddUI64(AP4_UI64 a, AP4_UI64 b, AP4_UI64& result)
{
    if (b > (~(AP4_UI64)0)-a) return false;
    result = a+b;
    return true;
}

/*----------------------------------------------------------------------
|   internal structures
+---------------------------------------------------------------------*/
struct AP4_EditedSampleReaderEdit {
    AP4_UI32    m_EditIndex;
    bool        m_IsEmpty;
    AP4_UI64    m_MovieStart;    // common time scale
    AP4_UI64    m_MovieLength;   // common time scale
    AP4_UI64    m_MediaStart;    // common time scale (0 for an empty edit)
    AP4_UI64    m_MediaLength;   // common time scale (0 for an empty edit)
};

struct AP4_EditedSampleReaderItem {
    bool        m_IsGap;
    AP4_UI32    m_EditIndex;
    AP4_Ordinal m_SampleIndex;
    AP4_UI64    m_Begin;    // common time scale
    AP4_UI64    m_Duration; // common time scale
};

/*----------------------------------------------------------------------
|   AP4_EditedSampleReader::Impl
+---------------------------------------------------------------------*/
struct AP4_EditedSampleReader::Impl {
    Impl() :
        m_Track(NULL),
        m_Source(NULL),
        m_Scratch(NULL),
        m_Capacity(0),
        m_TimeScale(0),
        m_RequiredSpoolBytes(0),
        m_Frontier(0),
        m_PacketIndex(0),
        m_Spool(NULL),
        m_Failed(false),
        m_Error(AP4_SUCCESS)
    {
        m_TransferBuffer.resize(AP4_EDITED_READER_BUFFER_SIZE);
    }

    // ---- creation-time metadata (indices and counts only) ----
    std::vector<AP4_UI64> m_Offsets;
    std::vector<AP4_UI64> m_Sizes;
    std::vector<AP4_UI64> m_Cts;
    std::vector<AP4_UI64> m_Dts;
    std::vector<AP4_UI64> m_FrameStarts;
    std::vector<AP4_UI64> m_FrameEnds;
    std::vector<AP4_UI32> m_Durations;
    std::vector<AP4_UI32> m_Descriptions;
    std::vector<AP4_UI08> m_Syncs;
    std::vector<AP4_EditedSampleReaderItem> m_Plan;

    // ---- construction ----
    AP4_Track*      m_Track;
    AP4_ByteStream* m_Source;
    AP4_ByteStream* m_Scratch;
    AP4_UI64        m_Capacity;
    AP4_UI32        m_TimeScale;
    AP4_UI64        m_RequiredSpoolBytes;

    // ---- runtime state ----
    AP4_UI64         m_Frontier;        // absolute source offset of the read frontier
    AP4_UI64         m_PacketIndex;
    AP4_SampleSpool* m_Spool;
    std::vector<AP4_UI32> m_Remaining;
    std::vector<AP4_Byte> m_TransferBuffer; // single bounded buffer, max 64 KiB
    bool             m_Failed;
    AP4_Result       m_Error;

    AP4_Result Fail(AP4_Result result) {
        m_Failed = true;
        m_Error  = result;
        return result;
    }
};

/*----------------------------------------------------------------------
|   fill a gap packet
+---------------------------------------------------------------------*/
static void
AP4_EditedFillGap(AP4_EditedSampleReader::Packet& packet,
                  const AP4_EditedSampleReaderItem& item)
{
    packet.kind                = AP4_EditedSampleReader::GAP;
    packet.edit_index          = item.m_EditIndex;
    packet.source_sample_index = AP4_Ordinal(-1);
    packet.dts                 = 0;
    packet.cts                 = 0;
    packet.duration            = 0;
    packet.description_index   = 0;
    packet.sync                = false;
    packet.movie_begin         = item.m_Begin;
    packet.movie_duration      = item.m_Duration;
    packet.payload.SetDataSize(0);
}

/*----------------------------------------------------------------------
|   AP4_EditedSampleReader::Create
+---------------------------------------------------------------------*/
AP4_Result
AP4_EditedSampleReader::Create(AP4_Track&               track,
                               AP4_ByteStream&          source,
                               AP4_ByteStream&          scratch,
                               AP4_UI64                 capacity,
                               AP4_EditedSampleReader*& reader)
{
    reader = NULL;
    if (track.GetType() != AP4_Track::TYPE_VIDEO) {
        return AP4_ERROR_INVALID_TRACK_TYPE;
    }
    if (track.GetSampleTable() == NULL) return AP4_ERROR_INVALID_FORMAT;

    AP4_EditedSampleReader* self = new AP4_EditedSampleReader();
    Impl* im = self->m_Impl;
    im->m_Track    = &track;
    im->m_Source   = &source;
    im->m_Scratch  = &scratch;
    im->m_Capacity = capacity;

    AP4_Result result;

    // ---- time scales ----
    AP4_UI32 media_ts = track.GetMediaTimeScale();
    AP4_UI32 movie_ts = track.GetMovieTimeScale();
    if (media_ts == 0 || movie_ts == 0) { delete self; return AP4_ERROR_INVALID_FORMAT; }
    AP4_UI64 gcd = AP4_EditedGcd(media_ts, movie_ts);
    if (gcd == 0) { delete self; return AP4_ERROR_INVALID_FORMAT; }
    AP4_UI64 lcm = 0;
    if (!AP4_EditedMulUI64(media_ts/gcd, movie_ts, lcm) ||
        lcm == 0 || lcm > 0xFFFFFFFFULL) {
        delete self;
        return AP4_ERROR_OUT_OF_RANGE;
    }
    im->m_TimeScale = (AP4_UI32)lcm;
    AP4_UI64 media_to_common = lcm/media_ts;
    AP4_UI64 movie_to_common = lcm/movie_ts;

    // ---- physical extent of the media data ----
    AP4_Position mdat_begin = 0;
    AP4_LargeSize file_size = 0;
    result = source.Tell(mdat_begin);
    if (AP4_FAILED(result)) { delete self; return result; }
    result = source.GetSize(file_size);
    if (AP4_FAILED(result)) { delete self; return result; }
    AP4_UI64 mdat_end = file_size;
    if ((AP4_UI64)mdat_begin > mdat_end) { delete self; return AP4_ERROR_INVALID_FORMAT; }

    // ---- sample descriptions: must all be present and unprotected ----
    AP4_Cardinal sd_count = track.GetSampleDescriptionCount();
    if (sd_count == 0) { delete self; return AP4_ERROR_INVALID_FORMAT; }
    for (AP4_Ordinal i=0; i<sd_count; i++) {
        AP4_SampleDescription* sd = track.GetSampleDescription(i);
        if (sd == NULL) { delete self; return AP4_ERROR_INVALID_FORMAT; }
        if (sd->GetType() == AP4_SampleDescription::TYPE_PROTECTED) {
            delete self;
            return AP4_ERROR_NOT_SUPPORTED;
        }
        AP4_UI32 format = sd->GetFormat();
        if (format == AP4_ATOM_TYPE_ENCV || format == AP4_ATOM_TYPE_ENCA) {
            delete self;
            return AP4_ERROR_NOT_SUPPORTED;
        }
    }

    // ---- ctts version: v0 offsets are unsigned, v1 offsets are signed ----
    bool ctts_signed = false;
    AP4_Atom* ctts_atom = track.UseTrakAtom() ?
        track.UseTrakAtom()->FindChild("mdia/minf/stbl/ctts") : NULL;
    if (ctts_atom) {
        AP4_CttsAtom* ctts = AP4_DYNAMIC_CAST(AP4_CttsAtom, ctts_atom);
        if (ctts == NULL) { delete self; return AP4_ERROR_INVALID_FORMAT; }
        ctts_signed = (ctts->GetVersion() == 1);
    }

    // ---- collect the sample metadata ----
    AP4_Cardinal sample_count = track.GetSampleCount();
    if (sample_count > 0x7FFFFFFF) { delete self; return AP4_ERROR_OUT_OF_RANGE; }
    im->m_Offsets.reserve(sample_count);
    im->m_Sizes.reserve(sample_count);
    im->m_Cts.reserve(sample_count);
    im->m_Dts.reserve(sample_count);
    im->m_FrameStarts.reserve(sample_count);
    im->m_FrameEnds.reserve(sample_count);
    im->m_Durations.reserve(sample_count);
    im->m_Descriptions.reserve(sample_count);
    im->m_Syncs.reserve(sample_count);

    for (AP4_Ordinal i=0; i<sample_count; i++) {
        AP4_Sample sample;
        result = track.GetSample(i, sample);
        if (AP4_FAILED(result)) { delete self; return AP4_ERROR_INVALID_FORMAT; }

        AP4_UI64 offset = sample.GetOffset();
        AP4_UI64 size   = sample.GetSize();
        AP4_UI64 end    = 0;
        if (!AP4_EditedAddUI64(offset, size, end)) { delete self; return AP4_ERROR_OUT_OF_RANGE; }
        if (size) {
            if (offset < (AP4_UI64)mdat_begin || end > mdat_end) {
                delete self;
                return AP4_ERROR_INVALID_FORMAT;
            }
        }

        AP4_UI64 dts = sample.GetDts();
        AP4_SI32 delta = (AP4_SI32)sample.GetCtsDelta();
        AP4_UI64 cts = 0;
        if (ctts_signed) {
            if (delta >= 0) {
                if (!AP4_EditedAddUI64(dts, (AP4_UI64)delta, cts)) {
                    delete self;
                    return AP4_ERROR_OUT_OF_RANGE;
                }
            } else {
                AP4_UI64 magnitude = (AP4_UI64)(-(AP4_SI64)delta);
                if (dts < magnitude) { delete self; return AP4_ERROR_OUT_OF_RANGE; }
                cts = dts-magnitude;
            }
        } else {
            // Version 0 offsets are unsigned; the library stores them in a
            // signed 32-bit field, so anything above INT32_MAX shows up here
            // as a negative delta and is rejected as an overflow.
            if (delta < 0) { delete self; return AP4_ERROR_OUT_OF_RANGE; }
            if (!AP4_EditedAddUI64(dts, (AP4_UI64)(AP4_UI32)delta, cts)) {
                delete self;
                return AP4_ERROR_OUT_OF_RANGE;
            }
        }
        if (cts > 0x7FFFFFFFFFFFFFFFULL) { delete self; return AP4_ERROR_OUT_OF_RANGE; }

        AP4_UI64 frame_start = 0;
        AP4_UI64 frame_len   = 0;
        AP4_UI64 frame_end   = 0;
        if (!AP4_EditedMulUI64(cts, media_to_common, frame_start) ||
            !AP4_EditedMulUI64(sample.GetDuration(), media_to_common, frame_len) ||
            !AP4_EditedAddUI64(frame_start, frame_len, frame_end)) {
            delete self;
            return AP4_ERROR_OUT_OF_RANGE;
        }

        AP4_Ordinal desc = sample.GetDescriptionIndex();
        if (desc >= sd_count) { delete self; return AP4_ERROR_INVALID_FORMAT; }

        im->m_Offsets.push_back(offset);
        im->m_Sizes.push_back(size);
        im->m_Cts.push_back(cts);
        im->m_Dts.push_back(dts);
        im->m_FrameStarts.push_back(frame_start);
        im->m_FrameEnds.push_back(frame_end);
        im->m_Durations.push_back(sample.GetDuration());
        im->m_Descriptions.push_back(desc);
        im->m_Syncs.push_back(sample.IsSync() ? 1 : 0);
    }

    // ---- physical layout: all inside the mdat, no overlaps ----
    {
        std::vector<AP4_Ordinal> order;
        order.reserve(sample_count);
        for (AP4_Ordinal i=0; i<sample_count; i++) order.push_back(i);
        std::sort(order.begin(), order.end(),
                  [&](AP4_Ordinal a, AP4_Ordinal b) {
                      if (im->m_Offsets[a] != im->m_Offsets[b]) {
                          return im->m_Offsets[a] < im->m_Offsets[b];
                      }
                      return a < b;
                  });
        AP4_UI64 prev_end = mdat_begin;
        for (size_t k=0; k<order.size(); k++) {
            AP4_Ordinal idx = order[k];
            if (im->m_Sizes[idx] == 0) continue;
            if (im->m_Offsets[idx] < prev_end) {
                delete self;
                return AP4_ERROR_INVALID_FORMAT;
            }
            prev_end = im->m_Offsets[idx]+im->m_Sizes[idx];
        }
    }

    // ---- build the edit list ----
    std::vector<AP4_EditedSampleReaderEdit> edits;
    AP4_ElstAtom* elst = NULL;
    AP4_Atom* edts = track.UseTrakAtom() ?
        track.UseTrakAtom()->GetChild(AP4_ATOM_TYPE_EDTS) : NULL;
    if (edts) {
        AP4_ContainerAtom* edts_container = AP4_DYNAMIC_CAST(AP4_ContainerAtom, edts);
        if (edts_container == NULL) { delete self; return AP4_ERROR_INVALID_FORMAT; }
        AP4_Atom* elst_atom = edts_container->GetChild(AP4_ATOM_TYPE_ELST);
        if (elst_atom) {
            elst = AP4_DYNAMIC_CAST(AP4_ElstAtom, elst_atom);
            if (elst == NULL) { delete self; return AP4_ERROR_INVALID_FORMAT; }
        }
    }

    AP4_UI64 movie_cursor = 0;
    if (elst == NULL) {
        // no edit list: play the whole track
        AP4_UI64 media_end = 0;
        for (AP4_Ordinal i=0; i<sample_count; i++) {
            if (im->m_FrameEnds[i] > media_end) media_end = im->m_FrameEnds[i];
        }
        if (sample_count != 0) {
            AP4_EditedSampleReaderEdit edit;
            edit.m_EditIndex   = 0;
            edit.m_IsEmpty     = false;
            edit.m_MovieStart  = 0;
            edit.m_MovieLength = media_end;
            edit.m_MediaStart  = 0;
            edit.m_MediaLength = media_end;
            edits.push_back(edit);
        }
        // A track with no samples and no edit list has nothing to play.
    } else {
        AP4_Array<AP4_ElstEntry>& entries = elst->GetEntries();
        for (AP4_Ordinal i=0; i<entries.ItemCount(); i++) {
            AP4_ElstEntry& entry = entries[i];
            if (entry.m_SegmentDuration == 0) { delete self; return AP4_ERROR_INVALID_FORMAT; }

            AP4_UI64 segment_common = 0;
            if (!AP4_EditedMulUI64(entry.m_SegmentDuration, movie_to_common, segment_common)) {
                delete self;
                return AP4_ERROR_OUT_OF_RANGE;
            }

            AP4_EditedSampleReaderEdit edit;
            edit.m_EditIndex   = i;
            edit.m_MovieStart  = movie_cursor;
            edit.m_MovieLength = segment_common;
            edit.m_IsEmpty     = (entry.m_MediaTime == -1);
            edit.m_MediaStart  = 0;
            edit.m_MediaLength = 0;

            if (edit.m_IsEmpty) {
                if (entry.m_MediaTime < -1) { delete self; return AP4_ERROR_INVALID_FORMAT; }
            } else {
                if (entry.m_MediaTime < 0) { delete self; return AP4_ERROR_INVALID_FORMAT; }
                if (entry.m_MediaRate != 1 || entry.m_MediaRateFraction != 0) {
                    delete self;
                    return AP4_ERROR_NOT_SUPPORTED;
                }
                AP4_UI64 media_start = 0;
                if (!AP4_EditedMulUI64((AP4_UI64)entry.m_MediaTime,
                                       media_to_common,
                                       media_start)) {
                    delete self;
                    return AP4_ERROR_OUT_OF_RANGE;
                }
                edit.m_MediaStart  = media_start;
                edit.m_MediaLength = segment_common;
            }

            if (!AP4_EditedAddUI64(movie_cursor, segment_common, movie_cursor)) {
                delete self;
                return AP4_ERROR_OUT_OF_RANGE;
            }
            edits.push_back(edit);
        }
        if (edits.empty()) { delete self; return AP4_ERROR_INVALID_FORMAT; }
    }

    // ---- build the delivery plan ----
    std::vector<AP4_Ordinal> visible;
    std::vector<AP4_Ordinal> by_start;
    for (size_t e=0; e<edits.size(); e++) {
        const AP4_EditedSampleReaderEdit& edit = edits[e];

        if (edit.m_IsEmpty) {
            AP4_EditedSampleReaderItem item;
            item.m_IsGap       = true;
            item.m_EditIndex   = edit.m_EditIndex;
            item.m_SampleIndex = AP4_Ordinal(-1);
            item.m_Begin       = edit.m_MovieStart;
            item.m_Duration    = edit.m_MovieLength;
            im->m_Plan.push_back(item);
            continue;
        }

        AP4_UI64 edit_start = edit.m_MediaStart;
        AP4_UI64 edit_end   = 0;
        if (!AP4_EditedAddUI64(edit.m_MediaStart, edit.m_MediaLength, edit_end)) {
            delete self;
            return AP4_ERROR_OUT_OF_RANGE;
        }

        // frames whose half-open presentation interval intersects the edit
        visible.clear();
        for (AP4_Ordinal i=0; i<sample_count; i++) {
            AP4_UI64 start = im->m_FrameStarts[i];
            AP4_UI64 end   = im->m_FrameEnds[i];
            if (end <= start) continue;
            if (start < edit_end && end > edit_start) visible.push_back(i);
        }
        if (visible.empty()) { delete self; return AP4_ERROR_INVALID_FORMAT; }

        // the visible intervals must not overlap and must cover the whole cut
        by_start = visible;
        std::sort(by_start.begin(), by_start.end(),
                  [&](AP4_Ordinal a, AP4_Ordinal b) {
                      if (im->m_FrameStarts[a] != im->m_FrameStarts[b]) {
                          return im->m_FrameStarts[a] < im->m_FrameStarts[b];
                      }
                      return a < b;
                  });
        AP4_UI64 cursor = im->m_FrameStarts[by_start[0]];
        if (cursor > edit_start) { delete self; return AP4_ERROR_INVALID_FORMAT; }
        for (size_t k=0; k<by_start.size(); k++) {
            AP4_Ordinal idx = by_start[k];
            AP4_UI64 start = im->m_FrameStarts[idx];
            AP4_UI64 end   = im->m_FrameEnds[idx];
            if (start > cursor) { delete self; return AP4_ERROR_INVALID_FORMAT; }
            if (k && start < im->m_FrameEnds[by_start[k-1]]) {
                delete self;
                return AP4_ERROR_INVALID_FORMAT;
            }
            if (end > cursor) cursor = end;
        }
        if (cursor < edit_end) { delete self; return AP4_ERROR_INVALID_FORMAT; }

        // earliest visible frame, and the closest sync at or before it
        AP4_Ordinal earliest = visible[0];
        for (size_t k=1; k<visible.size(); k++) {
            AP4_Ordinal idx = visible[k];
            if (im->m_FrameStarts[idx] < im->m_FrameStarts[earliest] ||
                (im->m_FrameStarts[idx] == im->m_FrameStarts[earliest] && idx < earliest)) {
                earliest = idx;
            }
        }
        AP4_Ordinal sync = AP4_Ordinal(-1);
        for (int i=(int)earliest; i>=0; i--) {
            if (im->m_Syncs[i]) { sync = (AP4_Ordinal)i; break; }
        }
        if (sync == AP4_Ordinal(-1)) { delete self; return AP4_ERROR_INVALID_FORMAT; }

        // last visible frame, in decode order
        AP4_Ordinal latest = visible[0];
        for (size_t k=1; k<visible.size(); k++) {
            if (visible[k] > latest) latest = visible[k];
        }

        std::vector<AP4_UI08> is_visible(sample_count, 0);
        for (size_t k=0; k<visible.size(); k++) is_visible[visible[k]] = 1;

        for (AP4_Ordinal idx=sync; idx<=latest; idx++) {
            AP4_EditedSampleReaderItem item;
            item.m_IsGap       = false;
            item.m_EditIndex   = edit.m_EditIndex;
            item.m_SampleIndex = idx;
            item.m_Begin       = 0;
            item.m_Duration    = 0;
            if (is_visible[idx]) {
                AP4_UI64 start = im->m_FrameStarts[idx];
                AP4_UI64 end   = im->m_FrameEnds[idx];
                if (start < edit_start) start = edit_start;
                if (end > edit_end)     end   = edit_end;
                if (end > start) {
                    // map the intersection onto the movie timeline
                    item.m_Begin    = edit.m_MovieStart + (start-edit_start);
                    item.m_Duration = end-start;
                }
            }
            im->m_Plan.push_back(item);
        }
    }

    // ---- simulate the delivery order to find the peak spool usage ----
    {
        std::vector<AP4_UI32> refs(sample_count, 0);
        for (size_t i=0; i<im->m_Plan.size(); i++) {
            if (im->m_Plan[i].m_IsGap) continue;
            AP4_Ordinal idx = im->m_Plan[i].m_SampleIndex;
            if (refs[idx] == 0xFFFFFFFFU) { delete self; return AP4_ERROR_OUT_OF_RANGE; }
            refs[idx]++;
        }

        std::vector<AP4_UI08> spooled(sample_count, 0);
        AP4_UI64 frontier = mdat_begin;
        AP4_UI64 live     = 0;
        AP4_UI64 peak     = 0;

        for (size_t i=0; i<im->m_Plan.size(); i++) {
            const AP4_EditedSampleReaderItem& item = im->m_Plan[i];
            if (item.m_IsGap) continue;
            AP4_Ordinal idx = item.m_SampleIndex;
            AP4_UI64 size = im->m_Sizes[idx];
            if (size == 0) {
                if (refs[idx]) refs[idx]--;
                continue;
            }

            AP4_UI64 sample_end = im->m_Offsets[idx]+size;
            AP4_UI64 new_frontier = sample_end > frontier ? sample_end : frontier;
            if (new_frontier > frontier) {
                for (AP4_Ordinal s=0; s<sample_count; s++) {
                    if (refs[s] == 0 || spooled[s]) continue;
                    if (im->m_Sizes[s] == 0) continue;
                    AP4_UI64 start = im->m_Offsets[s];
                    AP4_UI64 end   = start+im->m_Sizes[s];
                    if (start < new_frontier && end > frontier) {
                        spooled[s] = 1;
                        live += im->m_Sizes[s];
                    }
                }
                frontier = new_frontier;
            }
            if (live > peak) peak = live;

            if (refs[idx]) refs[idx]--;
            if (refs[idx] == 0 && spooled[idx]) {
                spooled[idx] = 0;
                live -= im->m_Sizes[idx];
            }
        }
        im->m_RequiredSpoolBytes = peak;
    }

    if (capacity < im->m_RequiredSpoolBytes) {
        delete self;
        return AP4_ERROR_OUT_OF_RANGE;
    }

    // ---- create the spool and runtime state (still without touching media) ----
    // The reader and the spool share one bounded transfer buffer, so the
    // working set outside the scratch stream stays at 64 KiB or less.
    im->m_Spool = new AP4_SampleSpool(scratch,
                                      capacity,
                                      &im->m_TransferBuffer[0],
                                      (AP4_Size)im->m_TransferBuffer.size());
    im->m_Frontier    = mdat_begin;
    im->m_PacketIndex = 0;
    im->m_Remaining.assign(sample_count, 0);
    for (size_t i=0; i<im->m_Plan.size(); i++) {
        if (im->m_Plan[i].m_IsGap) continue;
        im->m_Remaining[im->m_Plan[i].m_SampleIndex]++;
    }

    reader = self;
    return AP4_SUCCESS;
}

/*----------------------------------------------------------------------
|   skip_bytes (forward-only, using the caller's bounded transfer buffer)
+---------------------------------------------------------------------*/
static AP4_Result
AP4_EditedSkipBytes(AP4_ByteStream& source,
                    AP4_UI64        count,
                    AP4_Byte*       buffer,
                    AP4_Size        buffer_size)
{
    if (count == 0) return AP4_SUCCESS;
    while (count) {
        AP4_Size chunk = buffer_size;
        if ((AP4_UI64)chunk > count) chunk = (AP4_Size)count;
        AP4_Size got = 0;
        AP4_Result result = source.ReadPartial(buffer, chunk, got);
        if (AP4_FAILED(result)) {
            // a short source is a read failure, never a clean end of media
            return result == AP4_ERROR_EOS ? AP4_ERROR_READ_FAILED : result;
        }
        if (got == 0 || got > chunk) return AP4_ERROR_READ_FAILED;
        count -= got;
    }
    return AP4_SUCCESS;
}

/*----------------------------------------------------------------------
|   AP4_EditedSampleReader::ReadNext
+---------------------------------------------------------------------*/
AP4_Result
AP4_EditedSampleReader::ReadNext(Packet& packet)
{
    Impl* im = m_Impl;
    if (im->m_Failed) return im->m_Error;
    if (im->m_PacketIndex >= im->m_Plan.size()) return AP4_ERROR_EOS;

    const AP4_EditedSampleReaderItem& item = im->m_Plan[(size_t)im->m_PacketIndex];

    if (item.m_IsGap) {
        AP4_EditedFillGap(packet, item);
        im->m_PacketIndex++;
        return AP4_SUCCESS;
    }

    AP4_Ordinal idx  = item.m_SampleIndex;
    AP4_UI64    size = im->m_Sizes[idx];

    if (size) {
        // advance the physical read frontier to the end of this sample,
        // spooling everything that still has a current or future reference
        AP4_UI64 sample_end   = im->m_Offsets[idx]+size;
        AP4_UI64 new_frontier = sample_end > im->m_Frontier ? sample_end : im->m_Frontier;

        if (new_frontier > im->m_Frontier) {
            std::vector<AP4_Ordinal> candidates;
            for (AP4_Ordinal s=0; s<im->m_Remaining.size(); s++) {
                if (im->m_Remaining[s] == 0 || im->m_Spool->IsStored(s)) continue;
                if (im->m_Sizes[s] == 0) continue;
                AP4_UI64 start = im->m_Offsets[s];
                AP4_UI64 end   = start+im->m_Sizes[s];
                if (start < new_frontier && end > im->m_Frontier) {
                    candidates.push_back(s);
                }
            }
            std::sort(candidates.begin(), candidates.end(),
                      [&](AP4_Ordinal a, AP4_Ordinal b) {
                          return im->m_Offsets[a] < im->m_Offsets[b];
                      });

            AP4_UI64 cursor = im->m_Frontier;
            AP4_Byte* transfer = &im->m_TransferBuffer[0];
            AP4_Size  transfer_size = (AP4_Size)im->m_TransferBuffer.size();
            for (size_t k=0; k<candidates.size(); k++) {
                AP4_Ordinal s = candidates[k];
                AP4_UI64 start = im->m_Offsets[s];
                if (start < cursor) return im->Fail(AP4_ERROR_INTERNAL);
                if (start > cursor) {
                    AP4_Result r = AP4_EditedSkipBytes(*im->m_Source, start-cursor,
                                                       transfer, transfer_size);
                    if (AP4_FAILED(r)) return im->Fail(r);
                    cursor = start;
                }
                AP4_Result r = im->m_Spool->Store(s, im->m_Sizes[s], *im->m_Source);
                if (AP4_FAILED(r)) return im->Fail(r);
                cursor = start+im->m_Sizes[s];
            }
            if (cursor < new_frontier) {
                AP4_Result r = AP4_EditedSkipBytes(*im->m_Source, new_frontier-cursor,
                                                   transfer, transfer_size);
                if (AP4_FAILED(r)) return im->Fail(r);
            }
            im->m_Frontier = new_frontier;
        }

        // this sample is always spooled by the step above (it has a reference)
        if (!im->m_Spool->IsStored(idx)) return im->Fail(AP4_ERROR_INTERNAL);
        AP4_Result r = im->m_Spool->Read(idx, packet.payload);
        if (AP4_FAILED(r)) return im->Fail(r);
    } else {
        packet.payload.SetDataSize(0);
    }

    packet.kind                = MEDIA;
    packet.edit_index          = item.m_EditIndex;
    packet.source_sample_index = idx;
    packet.dts                 = im->m_Dts[idx];
    packet.cts                 = (AP4_SI64)im->m_Cts[idx];
    packet.duration            = im->m_Durations[idx];
    packet.description_index   = im->m_Descriptions[idx];
    packet.sync                = im->m_Syncs[idx] != 0;
    packet.movie_begin         = item.m_Begin;
    packet.movie_duration      = item.m_Duration;

    if (im->m_Remaining[idx]) im->m_Remaining[idx]--;
    if (im->m_Remaining[idx] == 0) im->m_Spool->Release(idx);

    im->m_PacketIndex++;
    return AP4_SUCCESS;
}

/*----------------------------------------------------------------------
|   AP4_EditedSampleReader::GetTimeScale
+---------------------------------------------------------------------*/
AP4_UI32
AP4_EditedSampleReader::GetTimeScale() const
{
    return m_Impl->m_TimeScale;
}

/*----------------------------------------------------------------------
|   AP4_EditedSampleReader::GetRequiredSpoolBytes
+---------------------------------------------------------------------*/
AP4_UI64
AP4_EditedSampleReader::GetRequiredSpoolBytes() const
{
    return m_Impl->m_RequiredSpoolBytes;
}

/*----------------------------------------------------------------------
|   AP4_EditedSampleReader::AP4_EditedSampleReader
+---------------------------------------------------------------------*/
AP4_EditedSampleReader::AP4_EditedSampleReader() :
    m_Impl(new Impl())
{
}

/*----------------------------------------------------------------------
|   AP4_EditedSampleReader::~AP4_EditedSampleReader
+---------------------------------------------------------------------*/
AP4_EditedSampleReader::~AP4_EditedSampleReader()
{
    delete m_Impl->m_Spool;
    delete m_Impl;
}
