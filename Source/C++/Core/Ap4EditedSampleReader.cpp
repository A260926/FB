/*****************************************************************
|
|    AP4 - Edited Sample Reader
|
*****************************************************************/

/*----------------------------------------------------------------------
|   includes
+---------------------------------------------------------------------*/
#include "Ap4EditedSampleReader.h"
#include "Ap4Track.h"
#include "Ap4Sample.h"
#include "Ap4ByteStream.h"
#include "Ap4TrakAtom.h"
#include "Ap4ContainerAtom.h"
#include "Ap4ElstAtom.h"
#include "Ap4CttsAtom.h"
#include "Ap4SampleDescription.h"

/*----------------------------------------------------------------------
|   local helpers
+---------------------------------------------------------------------*/
static const AP4_SI64 EDITED_READER_SI64_MAX =
    (AP4_SI64)(((AP4_UI64)1 << 63) - 1);
static const AP4_SI64 EDITED_READER_SI64_MIN =
    (AP4_SI64)((AP4_UI64)1 << 63);

static AP4_UI64
EditedReader_Gcd(AP4_UI64 a, AP4_UI64 b)
{
    while (b) {
        AP4_UI64 r = a % b;
        a = b;
        b = r;
    }
    return a;
}

static bool
EditedReader_MulOverflowU(AP4_UI64 a, AP4_UI64 b, AP4_UI64& result)
{
    if (a != 0 && b > AP4_UI64(-1) / a) return true;
    result = a * b;
    return false;
}

static bool
EditedReader_AddOverflowU(AP4_UI64 a, AP4_UI64 b, AP4_UI64& result)
{
    if (b > AP4_UI64(-1) - a) return true;
    result = a + b;
    return false;
}

// multiply a signed media-time value by an integer scale factor
static bool
EditedReader_MulOverflowS(AP4_SI64 a, AP4_UI64 b, AP4_SI64& result)
{
    if (a >= 0) {
        AP4_UI64 product = 0;
        if (EditedReader_MulOverflowU((AP4_UI64)a, b, product)) return true;
        if (product > (AP4_UI64)EDITED_READER_SI64_MAX) return true;
        result = (AP4_SI64)product;
    } else {
        AP4_UI64 magnitude = (AP4_UI64)(-a);
        AP4_UI64 product = 0;
        if (EditedReader_MulOverflowU(magnitude, b, product)) return true;
        if (product > (AP4_UI64)EDITED_READER_SI64_MAX + 1) return true;
        result = (AP4_SI64)(-product);
    }
    return false;
}

static bool
EditedReader_AddOverflowS(AP4_SI64 a, AP4_SI64 b, AP4_SI64& result)
{
    if (b >= 0) {
        if (a > EDITED_READER_SI64_MAX - b) return true;
    } else {
        if (a < EDITED_READER_SI64_MIN - b) return true;
    }
    result = a + b;
    return false;
}

/*----------------------------------------------------------------------
|   constructor
+---------------------------------------------------------------------*/
AP4_EditedSampleReader::AP4_EditedSampleReader(AP4_Track&      track,
                                               AP4_ByteStream& source,
                                               AP4_ByteStream& scratch,
                                               AP4_UI64        capacity) :
    m_Track(track),
    m_Source(source),
    m_Scratch(scratch),
    m_Capacity(capacity),
    m_CommonTimeScale(0),
    m_RequiredSpoolBytes(0),
    m_Spool(NULL),
    m_StepCursor(0),
    m_PhysicalCursor(0),
    m_PhysicalFrontier(0),
    m_FatalError(AP4_SUCCESS),
    m_Finished(false)
{
}

/*----------------------------------------------------------------------
|   destructor
+---------------------------------------------------------------------*/
AP4_EditedSampleReader::~AP4_EditedSampleReader()
{
    delete m_Spool;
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

    // only plain video tracks are within the supported profile
    if (track.GetType() != AP4_Track::TYPE_VIDEO) {
        return AP4_ERROR_NOT_SUPPORTED;
    }

    AP4_UI32 movie_time_scale = track.GetMovieTimeScale();
    AP4_UI32 media_time_scale = track.GetMediaTimeScale();
    if (movie_time_scale == 0 || media_time_scale == 0) {
        return AP4_ERROR_INVALID_FORMAT;
    }

    // the source must be positioned at the mdat payload origin
    AP4_Position mdat_origin = 0;
    AP4_Result result = source.Tell(mdat_origin);
    if (AP4_FAILED(result)) return result;
    AP4_LargeSize source_size = 0;
    result = source.GetSize(source_size);
    if (AP4_FAILED(result)) return result;
    if (source_size < mdat_origin) return AP4_ERROR_INVALID_FORMAT;
    AP4_UI64 mdat_payload_size = source_size - mdat_origin;

    AP4_Cardinal sample_count = track.GetSampleCount();
    AP4_Cardinal description_count = track.GetSampleDescriptionCount();
    if (description_count == 0 && sample_count != 0) {
        return AP4_ERROR_INVALID_FORMAT;
    }

    AP4_EditedSampleReader* self =
        new AP4_EditedSampleReader(track, source, scratch, capacity);
    if (self == NULL) return AP4_ERROR_OUT_OF_MEMORY;

    // common time base C: LCM of the movie and media time scales.
    // every time computation below is performed in C with exact integers
    AP4_UI64 gcd = EditedReader_Gcd(movie_time_scale, media_time_scale);
    AP4_UI64 common = 0;
    AP4_UI64 movie_step = (AP4_UI64)movie_time_scale / gcd;
    if (EditedReader_MulOverflowU((AP4_UI64)media_time_scale, movie_step,
                                  common)) {
        delete self;
        return AP4_ERROR_OUT_OF_RANGE;
    }
    AP4_UI64 factor_movie = common / movie_time_scale;
    AP4_UI64 factor_media = common / media_time_scale;
    self->m_CommonTimeScale = common;

    // ---- load all sample metadata ------------------------------------
    // ctts version 0 stores unsigned offsets that must fit in a signed
    // 32-bit value; version 1 is natively signed. Reject anything else
    // before a sample's unsigned field could be misinterpreted.
    if (track.UseTrakAtom()) {
        AP4_Atom* ctts_atom =
            track.UseTrakAtom()->FindChild("mdia/minf/stbl/ctts");
        AP4_CttsAtom* ctts = AP4_DYNAMIC_CAST(AP4_CttsAtom, ctts_atom);
        if (ctts && ctts->GetVersion() == 0) {
            for (AP4_Cardinal i = 0; i < sample_count; i++) {
                AP4_UI32 raw_offset = 0;
                AP4_Result ctts_result = ctts->GetCtsOffset(i + 1, raw_offset);
                if (AP4_FAILED(ctts_result)) {
                    delete self;
                    return ctts_result;
                }
                if (raw_offset > (AP4_UI32)0x7FFFFFFFUL) {
                    delete self;
                    return AP4_ERROR_OUT_OF_RANGE;
                }
            }
        }
    }

    result = self->m_Samples.SetItemCount(sample_count);
    if (AP4_FAILED(result)) { delete self; return result; }
    for (AP4_Ordinal i = 0; i < sample_count; i++) {
        AP4_Sample sample;
        result = track.GetSample(i, sample);
        if (AP4_FAILED(result)) { delete self; return result; }

        SampleInfo& info = self->m_Samples[i];
        if (sample.GetOffset() < mdat_origin) {
            delete self;
            return AP4_ERROR_INVALID_FORMAT;
        }
        info.relative_offset    = sample.GetOffset() - mdat_origin;
        info.size               = sample.GetSize();
        info.dts                = sample.GetDts();
        info.duration           = sample.GetDuration();
        info.description_index  = sample.GetDescriptionIndex();
        info.sync               = sample.IsSync();

        if (info.description_index >= description_count) {
            delete self;
            return AP4_ERROR_INVALID_FORMAT;
        }
        AP4_SampleDescription* description =
            track.GetSampleDescription(info.description_index);
        if (description == NULL ||
            description->GetType() == AP4_SampleDescription::TYPE_PROTECTED) {
            delete self;
            return AP4_ERROR_NOT_SUPPORTED;
        }

        // original media DTS must be representable as a signed value
        if (info.dts > (AP4_UI64)EDITED_READER_SI64_MAX) {
            delete self;
            return AP4_ERROR_OUT_OF_RANGE;
        }
        // signed composition time, valid for both ctts v0 and v1
        AP4_SI64 signed_dts   = (AP4_SI64)info.dts;
        AP4_SI32 signed_delta = (AP4_SI32)sample.GetCtsDelta();
        AP4_SI64 cts = 0;
        if (EditedReader_AddOverflowS(signed_dts, (AP4_SI64)signed_delta,
                                      cts)) {
            delete self;
            return AP4_ERROR_OUT_OF_RANGE;
        }
        info.cts = cts;

        // physical range must stay inside the mdat payload
        AP4_UI64 sample_end = 0;
        if (EditedReader_AddOverflowU(info.relative_offset, info.size,
                                      sample_end) ||
            sample_end > mdat_payload_size) {
            delete self;
            return AP4_ERROR_INVALID_FORMAT;
        }
    }

    // ---- physical ordering and overlap checks ------------------------
    result = self->m_PhysicalOrder.SetItemCount(sample_count);
    if (AP4_FAILED(result)) { delete self; return result; }
    for (AP4_Ordinal i = 0; i < sample_count; i++) {
        self->m_PhysicalOrder[i] = i;
    }
    // insertion sort by (relative_offset, index): inputs are small
    for (AP4_Ordinal i = 1; i < sample_count; i++) {
        AP4_Ordinal key = self->m_PhysicalOrder[i];
        AP4_UI64 key_offset = self->m_Samples[key].relative_offset;
        int j = (int)i - 1;
        while (j >= 0) {
            AP4_Ordinal other = self->m_PhysicalOrder[j];
            if (self->m_Samples[other].relative_offset <= key_offset) break;
            self->m_PhysicalOrder[j+1] = other;
            j--;
        }
        self->m_PhysicalOrder[j+1] = key;
    }
    // physical ranges must not overlap
    for (AP4_Ordinal i = 1; i < sample_count; i++) {
        const SampleInfo& prev = self->m_Samples[self->m_PhysicalOrder[i-1]];
        const SampleInfo& cur  = self->m_Samples[self->m_PhysicalOrder[i]];
        AP4_UI64 prev_end = prev.relative_offset + prev.size;
        if (prev_end > cur.relative_offset) {
            delete self;
            return AP4_ERROR_INVALID_FORMAT;
        }
    }

    // ---- edit list, all times expressed in the common base C ---------
    struct Edit {
        bool     is_gap;
        AP4_UI32 index;
        AP4_UI64 movie_begin;   // C
        AP4_UI64 movie_length;  // C
        AP4_SI64 media_begin;   // C
        AP4_SI64 media_end;     // C
    };
    AP4_Array<Edit> edits;

    AP4_ElstAtom* elst = NULL;
    if (track.UseTrakAtom()) {
        AP4_Atom* atom = track.UseTrakAtom()->FindChild("edts/elst");
        elst = AP4_DYNAMIC_CAST(AP4_ElstAtom, atom);
    }

    AP4_UI64 movie_cursor = 0;
    if (elst == NULL) {
        // no edit list: play the whole media track
        AP4_SI64 media_end_c = 0;
        for (AP4_Ordinal i = 0; i < sample_count; i++) {
            AP4_SI64 cts_c = 0;
            AP4_UI64 duration_c = 0;
            if (EditedReader_MulOverflowS(self->m_Samples[i].cts, factor_media,
                                          cts_c) ||
                EditedReader_MulOverflowU((AP4_UI64)self->m_Samples[i].duration,
                                          factor_media, duration_c) ||
                cts_c < 0) {
                delete self;
                return AP4_ERROR_OUT_OF_RANGE;
            }
            AP4_SI64 frame_end = 0;
            if (EditedReader_AddOverflowS(cts_c, (AP4_SI64)duration_c,
                                          frame_end)) {
                delete self;
                return AP4_ERROR_OUT_OF_RANGE;
            }
            if (frame_end > media_end_c) media_end_c = frame_end;
        }
        if (media_end_c < 0) media_end_c = 0;
        Edit edit;
        edit.is_gap       = false;
        edit.index        = 0;
        edit.movie_begin  = 0;
        edit.movie_length = (AP4_UI64)media_end_c;
        edit.media_begin  = 0;
        edit.media_end    = media_end_c;
        edits.Append(edit);
        movie_cursor = (AP4_UI64)media_end_c;
    } else {
        AP4_Cardinal entry_count = elst->GetEntries().ItemCount();
        for (AP4_Ordinal e = 0; e < entry_count; e++) {
            const AP4_ElstEntry& entry = elst->GetEntries()[e];
            if (entry.m_SegmentDuration == 0) {
                delete self;
                return AP4_ERROR_INVALID_FORMAT;
            }
            AP4_UI64 segment_c = 0;
            if (EditedReader_MulOverflowU(entry.m_SegmentDuration, factor_movie,
                                          segment_c)) {
                delete self;
                return AP4_ERROR_OUT_OF_RANGE;
            }
            AP4_UI64 next_cursor = 0;
            if (EditedReader_AddOverflowU(movie_cursor, segment_c,
                                          next_cursor)) {
                delete self;
                return AP4_ERROR_OUT_OF_RANGE;
            }

            Edit edit;
            edit.index        = e;
            edit.movie_begin  = movie_cursor;
            edit.movie_length = segment_c;

            if (entry.m_MediaTime == -1) {
                // empty edit: one GAP packet covering the full blank span
                edit.is_gap      = true;
                edit.media_begin = 0;
                edit.media_end   = 0;
            } else {
                if (entry.m_MediaTime < 0) {
                    delete self;
                    return AP4_ERROR_INVALID_FORMAT;
                }
                // unit rate only: both the integer and fraction halves
                // must encode exactly 1.0 (rejects e.g. 1.5x rate)
                if (entry.m_MediaRate != 1 ||
                    entry.m_MediaRateFraction != 0) {
                    delete self;
                    return AP4_ERROR_NOT_SUPPORTED;
                }
                AP4_SI64 media_begin_c = 0;
                if (EditedReader_MulOverflowS(entry.m_MediaTime, factor_media,
                                              media_begin_c) ||
                    media_begin_c < 0) {
                    delete self;
                    return AP4_ERROR_OUT_OF_RANGE;
                }
                AP4_SI64 media_end_c = 0;
                if (EditedReader_AddOverflowS(
                        media_begin_c, (AP4_SI64)segment_c, media_end_c)) {
                    delete self;
                    return AP4_ERROR_OUT_OF_RANGE;
                }
                edit.is_gap      = false;
                edit.media_begin = media_begin_c;
                edit.media_end   = media_end_c;
            }
            edits.Append(edit);
            movie_cursor = next_cursor;
        }
    }

    // ---- build the output step plan -----------------------------------
    for (AP4_Ordinal e = 0; e < edits.ItemCount(); e++) {
        const Edit& edit = edits[e];
        if (edit.is_gap) {
            Step step;
            step.is_gap         = true;
            step.edit_index     = edit.index;
            step.sample_index   = (AP4_Ordinal)-1;
            step.movie_begin    = edit.movie_begin;
            step.movie_duration = edit.movie_length;
            self->m_Steps.Append(step);
            continue;
        }

        // visible clips: intersection, in C, of each frame's CTS interval
        // [cts_c, cts_c+duration_c) with the edit media interval
        struct Clip {
            AP4_Ordinal sample_index;
            AP4_SI64    lo;
            AP4_SI64    hi;
        };
        AP4_Array<Clip> clips;
        for (AP4_Ordinal i = 0; i < sample_count; i++) {
            const SampleInfo& info = self->m_Samples[i];
            AP4_SI64 frame_lo = 0;
            AP4_UI64 duration_c = 0;
            if (EditedReader_MulOverflowS(info.cts, factor_media, frame_lo) ||
                EditedReader_MulOverflowU((AP4_UI64)info.duration,
                                          factor_media, duration_c)) {
                delete self;
                return AP4_ERROR_OUT_OF_RANGE;
            }
            AP4_SI64 frame_hi = 0;
            if (EditedReader_AddOverflowS(frame_lo, (AP4_SI64)duration_c,
                                          frame_hi)) {
                delete self;
                return AP4_ERROR_OUT_OF_RANGE;
            }
            AP4_SI64 lo = frame_lo > edit.media_begin
                        ? frame_lo : edit.media_begin;
            AP4_SI64 hi = frame_hi < edit.media_end
                        ? frame_hi : edit.media_end;
            if (hi <= lo) continue; // no intersection: not visible
            if (lo < edit.media_begin || hi > edit.media_end) {
                delete self;
                return AP4_ERROR_INVALID_FORMAT;
            }
            Clip clip;
            clip.sample_index = i;
            clip.lo          = lo;
            clip.hi          = hi;
            clips.Append(clip);
        }

        if (clips.ItemCount() == 0) {
            delete self;
            return AP4_ERROR_INVALID_FORMAT;
        }

        // order the visible frames by display interval start
        for (AP4_Ordinal i = 1; i < clips.ItemCount(); i++) {
            Clip key = clips[i];
            int j = (int)i - 1;
            while (j >= 0 && clips[j].lo > key.lo) {
                clips[j+1] = clips[j];
                j--;
            }
            clips[j+1] = key;
        }

        // the intersections must be non-overlapping and cover the cut
        AP4_SI64 covered = edit.media_begin;
        AP4_Ordinal min_visible = sample_count;
        AP4_Ordinal max_visible = 0;
        for (AP4_Ordinal i = 0; i < clips.ItemCount(); i++) {
            if (clips[i].lo != covered) { // gap or overlap inside the edit
                delete self;
                return AP4_ERROR_INVALID_FORMAT;
            }
            covered = clips[i].hi;
            AP4_Ordinal idx = clips[i].sample_index;
            if (idx < min_visible) min_visible = idx;
            if (idx > max_visible) max_visible = idx;
        }
        if (covered != edit.media_end) {
            delete self;
            return AP4_ERROR_INVALID_FORMAT;
        }

        // hidden roll: nearest sync at or before the earliest visible frame
        AP4_Ordinal roll_start = (AP4_Ordinal)-1;
        for (AP4_Ordinal i = min_visible + 1; i > 0; i--) {
            if (self->m_Samples[i-1].sync) { roll_start = i-1; break; }
        }
        if (roll_start == (AP4_Ordinal)-1) {
            delete self;
            return AP4_ERROR_INVALID_FORMAT; // no sync found
        }

        // emit one independently decodable chain, in decode order;
        // original DTS/CTS/duration are never modified
        for (AP4_Ordinal idx = roll_start; idx <= max_visible; idx++) {
            Step step;
            step.is_gap       = false;
            step.edit_index   = edit.index;
            step.sample_index = idx;

            AP4_SI64 window_lo = 0;
            AP4_SI64 window_hi = 0;
            bool visible = false;
            for (AP4_Ordinal c = 0; c < clips.ItemCount(); c++) {
                if (clips[c].sample_index == idx) {
                    window_lo = clips[c].lo;
                    window_hi = clips[c].hi;
                    visible = true;
                    break;
                }
            }
            if (visible) {
                step.movie_begin =
                    edit.movie_begin +
                    (AP4_UI64)(window_lo - edit.media_begin);
                step.movie_duration = (AP4_UI64)(window_hi - window_lo);
            } else {
                // hidden roll sample: decodable only, no visible window
                step.movie_begin    = 0;
                step.movie_duration = 0;
            }
            self->m_Steps.Append(step);
            self->m_Samples[idx].remaining_refs++;
        }
    }

    // ---- simulate the planned run to find the spool peak -------------
    AP4_Array<AP4_Cardinal> sim_refs;
    AP4_Array<bool>         sim_live;
    sim_refs.SetItemCount(sample_count);
    sim_live.SetItemCount(sample_count);
    for (AP4_Ordinal i = 0; i < sample_count; i++) {
        sim_refs[i] = self->m_Samples[i].remaining_refs;
        sim_live[i] = false;
    }
    AP4_Cardinal sim_physical = 0;
    AP4_UI64     live_bytes = 0;
    AP4_UI64     peak = 0;
    for (AP4_Cardinal s = 0; s < self->m_Steps.ItemCount(); s++) {
        const Step& step = self->m_Steps[s];
        if (step.is_gap) continue;
        const SampleInfo& target = self->m_Samples[step.sample_index];
        AP4_UI64 target_end = target.relative_offset + target.size;

        // advance the physical read frontier to the target's end,
        // parking every sample still referenced now or later
        while (sim_physical < sample_count) {
            AP4_Ordinal p = self->m_PhysicalOrder[sim_physical];
            const SampleInfo& phys = self->m_Samples[p];
            if (phys.relative_offset + phys.size > target_end) break;
            if (sim_refs[p] > 0) {
                sim_live[p] = true;
                live_bytes += phys.size;
            }
            sim_physical++;
        }
        if (live_bytes > peak) peak = live_bytes;

        // deliver, then drop one reference and release on the last use
        AP4_Ordinal idx = step.sample_index;
        if (sim_refs[idx] == 0) {
            delete self;
            return AP4_ERROR_INTERNAL;
        }
        sim_refs[idx]--;
        if (sim_refs[idx] == 0 && sim_live[idx]) {
            sim_live[idx] = false;
            live_bytes -= self->m_Samples[idx].size;
        }
    }
    self->m_RequiredSpoolBytes = peak;

    if (capacity < peak) {
        delete self;
        return AP4_ERROR_OUT_OF_RANGE;
    }

    self->m_Spool = new AP4_SampleSpool(scratch, capacity);
    if (self->m_Spool == NULL) {
        delete self;
        return AP4_ERROR_OUT_OF_MEMORY;
    }
    reader = self;
    return AP4_SUCCESS;
}

/*----------------------------------------------------------------------
|   AP4_EditedSampleReader::ReadNext
+---------------------------------------------------------------------*/
AP4_Result
AP4_EditedSampleReader::ReadNext(Packet& packet)
{
    // the terminal error state is sticky
    if (AP4_FAILED(m_FatalError)) return m_FatalError;
    if (m_Finished) return AP4_ERROR_EOS;
    if (m_StepCursor >= m_Steps.ItemCount()) {
        m_Finished = true;
        return AP4_ERROR_EOS;
    }

    const Step& step = m_Steps[m_StepCursor];
    if (step.is_gap) {
        packet.kind                = Packet::GAP;
        packet.edit_index          = step.edit_index;
        packet.source_sample_index = (AP4_Ordinal)-1;
        packet.dts                 = 0;
        packet.cts                 = 0;
        packet.duration            = 0;
        packet.description_index   = 0;
        packet.sync                = false;
        packet.movie_begin         = step.movie_begin;
        packet.movie_duration      = step.movie_duration;
        packet.payload.SetDataSize(0);
        m_StepCursor++;
        return AP4_SUCCESS;
    }

    AP4_Ordinal sample_index = step.sample_index;
    SampleInfo& info = m_Samples[sample_index];
    AP4_UI64 target_end = info.relative_offset + info.size;

    // advance the physical frontier through the source exactly once
    while (m_PhysicalCursor < m_Samples.ItemCount()) {
        AP4_Ordinal p = m_PhysicalOrder[m_PhysicalCursor];
        SampleInfo& phys = m_Samples[p];
        AP4_UI64 phys_end = phys.relative_offset + phys.size;
        if (phys_end > target_end) break;

        // skip unreferenced padding between samples with the fixed buffer
        if (phys.relative_offset > m_PhysicalFrontier) {
            AP4_UI64 hole = phys.relative_offset - m_PhysicalFrontier;
            if (hole > 0xFFFFFFFFULL) {
                m_FatalError = AP4_ERROR_OUT_OF_RANGE;
                return m_FatalError;
            }
            AP4_Result r =
                m_Spool->Ingest(m_Source, p, (AP4_Size)hole, false);
            if (AP4_FAILED(r)) { m_FatalError = r; return r; }
            m_PhysicalFrontier += hole;
        }

        bool keep = phys.remaining_refs > 0;
        AP4_Result r = m_Spool->Ingest(m_Source, p, phys.size, keep);
        if (AP4_FAILED(r)) { m_FatalError = r; return r; }
        if (keep) phys.spool_live = true;
        m_PhysicalFrontier = phys_end;
        m_PhysicalCursor++;
    }

    // every ReadNext reads the payload back from scratch or source:
    // the previously returned packet buffer is never reused as a cache
    AP4_Result result = m_Spool->Load(sample_index, info.size, packet.payload);
    if (AP4_FAILED(result)) { m_FatalError = result; return result; }

    packet.kind                = Packet::MEDIA;
    packet.edit_index          = step.edit_index;
    packet.source_sample_index = sample_index;
    packet.dts                 = info.dts;
    packet.cts                 = info.cts;
    packet.duration            = info.duration;
    packet.description_index   = info.description_index;
    packet.sync                = info.sync;
    packet.movie_begin         = step.movie_begin;
    packet.movie_duration      = step.movie_duration;

    // consume one reference; release the slot on the last use
    if (info.remaining_refs == 0) {
        m_FatalError = AP4_ERROR_INTERNAL;
        return m_FatalError;
    }
    info.remaining_refs--;
    if (info.remaining_refs == 0 && info.spool_live) {
        result = m_Spool->Free(sample_index, info.size);
        if (AP4_FAILED(result)) { m_FatalError = result; return result; }
        info.spool_live = false;
    }

    m_StepCursor++;
    return AP4_SUCCESS;
}
