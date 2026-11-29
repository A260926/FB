/*****************************************************************
|
|    AP4 - Edited Preview Verifier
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
|   This verifier is deliberately independent of the reader under test:
|   it re-opens the input file, recomputes the expected packet sequence
|   from the sample tables and the edit list, and compares the byte
|   level export produced by the EditedPreview example.
+---------------------------------------------------------------------*/

/*----------------------------------------------------------------------
|   includes
+---------------------------------------------------------------------*/
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <vector>
#include <algorithm>

#include "Ap4.h"

/*----------------------------------------------------------------------
|   helpers
+---------------------------------------------------------------------*/
static AP4_UI64 Gcd(AP4_UI64 a, AP4_UI64 b)
{
    while (b) { AP4_UI64 t = a%b; a = b; b = t; }
    return a;
}

static bool MulNoOverflow(AP4_UI64 a, AP4_UI64 b, AP4_UI64& r)
{
    if (a && b > (~(AP4_UI64)0)/a) return false;
    r = a*b;
    return true;
}

static bool AddNoOverflow(AP4_UI64 a, AP4_UI64 b, AP4_UI64& r)
{
    if (b > (~(AP4_UI64)0)-a) return false;
    r = a+b;
    return true;
}

struct ExpectPacket {
    bool        is_gap;
    AP4_UI32    edit_index;
    AP4_Ordinal sample_index;
    AP4_UI64    dts;
    AP4_SI64    cts;
    AP4_UI32    duration;
    AP4_UI64    movie_begin;
    AP4_UI64    movie_duration;
    std::vector<AP4_Byte> payload;
};

static bool ReadWholeFile(const char* path, std::vector<unsigned char>& data)
{
    FILE* f = fopen(path, "rb");
    if (!f) return false;
    fseek(f, 0, SEEK_END);
    long size = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (size < 0) { fclose(f); return false; }
    data.resize((size_t)size);
    if (size && fread(&data[0], 1, (size_t)size, f) != (size_t)size) {
        fclose(f);
        return false;
    }
    fclose(f);
    return true;
}

/*----------------------------------------------------------------------
|   build_expected
+---------------------------------------------------------------------*/
static AP4_Result
BuildExpected(AP4_Track& track, std::vector<ExpectPacket>& packets)
{
    AP4_UI32 media_ts = track.GetMediaTimeScale();
    AP4_UI32 movie_ts = track.GetMovieTimeScale();
    if (media_ts == 0 || movie_ts == 0) return AP4_ERROR_INVALID_FORMAT;
    AP4_UI64 gcd = Gcd(media_ts, movie_ts);
    AP4_UI64 lcm = 0;
    if (!MulNoOverflow(media_ts/gcd, movie_ts, lcm)) return AP4_ERROR_OUT_OF_RANGE;
    AP4_UI64 m2c = lcm/media_ts;
    AP4_UI64 mv2c = lcm/movie_ts;

    AP4_Cardinal count = track.GetSampleCount();

    // ctts version
    bool ctts_signed = false;
    AP4_Atom* ctts_atom = track.UseTrakAtom() ?
        track.UseTrakAtom()->FindChild("mdia/minf/stbl/ctts") : NULL;
    if (ctts_atom) {
        AP4_CttsAtom* ctts = AP4_DYNAMIC_CAST(AP4_CttsAtom, ctts_atom);
        if (ctts) ctts_signed = (ctts->GetVersion() == 1);
    }

    std::vector<AP4_UI64> sample_start(count), sample_end(count);
    std::vector<AP4_UI64> dts(count), cts(count);
    std::vector<AP4_UI32> dur(count);
    std::vector<AP4_UI08> sync(count);
    for (AP4_Ordinal i=0; i<count; i++) {
        AP4_Sample sample;
        if (AP4_FAILED(track.GetSample(i, sample))) return AP4_ERROR_INVALID_FORMAT;
        AP4_SI32 delta = (AP4_SI32)sample.GetCtsDelta();
        AP4_UI64 c;
        if (ctts_signed) {
            if (delta >= 0) c = sample.GetDts()+(AP4_UI64)delta;
            else c = sample.GetDts()-(AP4_UI64)(-(AP4_SI64)delta);
        } else {
            c = sample.GetDts()+(AP4_UI64)(AP4_UI32)delta;
        }
        AP4_UI64 start = 0, len = 0, end = 0;
        if (!MulNoOverflow(c, m2c, start)) return AP4_ERROR_OUT_OF_RANGE;
        if (!MulNoOverflow(sample.GetDuration(), m2c, len)) return AP4_ERROR_OUT_OF_RANGE;
        if (!AddNoOverflow(start, len, end)) return AP4_ERROR_OUT_OF_RANGE;
        dts[i]        = sample.GetDts();
        cts[i]        = c;
        dur[i]        = sample.GetDuration();
        sample_start[i] = start;
        sample_end[i]   = end;
        sync[i]       = sample.IsSync() ? 1 : 0;
    }

    struct Edit {
        bool     is_empty;
        AP4_UI64 movie_start;
        AP4_UI64 movie_len;
        AP4_UI64 media_start;
        AP4_UI64 media_len;
        AP4_UI32 index;
    };
    std::vector<Edit> edits;

    AP4_ElstAtom* elst = NULL;
    AP4_Atom* edts = track.UseTrakAtom() ?
        track.UseTrakAtom()->GetChild(AP4_ATOM_TYPE_EDTS) : NULL;
    if (edts) {
        AP4_ContainerAtom* c = AP4_DYNAMIC_CAST(AP4_ContainerAtom, edts);
        if (c) {
            AP4_Atom* a = c->GetChild(AP4_ATOM_TYPE_ELST);
            if (a) elst = AP4_DYNAMIC_CAST(AP4_ElstAtom, a);
        }
    }

    AP4_UI64 movie_cursor = 0;
    if (elst == NULL) {
        // no edit list: a non-empty track plays in full, an empty one has
        // nothing to deliver
        if (count != 0) {
            AP4_UI64 media_end = 0;
            for (AP4_Ordinal i=0; i<count; i++) {
                if (sample_end[i] > media_end) media_end = sample_end[i];
            }
            Edit e;
            e.is_empty    = false;
            e.movie_start = 0;
            e.movie_len   = media_end;
            e.media_start = 0;
            e.media_len   = media_end;
            e.index       = 0;
            edits.push_back(e);
        }
    } else {
        AP4_Array<AP4_ElstEntry>& entries = elst->GetEntries();
        for (AP4_Ordinal i=0; i<entries.ItemCount(); i++) {
            AP4_ElstEntry& entry = entries[i];
            AP4_UI64 segment = 0;
            if (!MulNoOverflow(entry.m_SegmentDuration, mv2c, segment)) {
                return AP4_ERROR_OUT_OF_RANGE;
            }
            Edit e;
            e.index       = i;
            e.movie_start = movie_cursor;
            e.movie_len   = segment;
            e.is_empty    = (entry.m_MediaTime == -1);
            e.media_start = 0;
            e.media_len   = 0;
            if (!e.is_empty) {
                AP4_UI64 ms = 0;
                if (!MulNoOverflow((AP4_UI64)entry.m_MediaTime, m2c, ms)) {
                    return AP4_ERROR_OUT_OF_RANGE;
                }
                e.media_start = ms;
                e.media_len   = segment;
            }
            movie_cursor += segment;
            edits.push_back(e);
        }
    }

    for (size_t ei=0; ei<edits.size(); ei++) {
        Edit& edit = edits[ei];
        if (edit.is_empty) {
            ExpectPacket p;
            p.is_gap         = true;
            p.edit_index     = edit.index;
            p.sample_index   = AP4_Ordinal(-1);
            p.dts            = 0;
            p.cts            = 0;
            p.duration       = 0;
            p.movie_begin    = edit.movie_start;
            p.movie_duration = edit.movie_len;
            packets.push_back(p);
            continue;
        }
        AP4_UI64 edit_start = edit.media_start;
        AP4_UI64 edit_end   = edit.media_start+edit.media_len;

        std::vector<AP4_Ordinal> visible;
        for (AP4_Ordinal i=0; i<count; i++) {
            if (sample_end[i] <= sample_start[i]) continue;
            if (sample_start[i] < edit_end && sample_end[i] > edit_start) {
                visible.push_back(i);
            }
        }
        if (visible.empty()) return AP4_ERROR_INVALID_FORMAT;

        AP4_Ordinal earliest = visible[0];
        for (size_t k=1; k<visible.size(); k++) {
            AP4_Ordinal idx = visible[k];
            if (sample_start[idx] < sample_start[earliest] ||
                (sample_start[idx] == sample_start[earliest] && idx < earliest)) {
                earliest = idx;
            }
        }
        AP4_Ordinal sync_idx = AP4_Ordinal(-1);
        for (int i=(int)earliest; i>=0; i--) {
            if (sync[i]) { sync_idx = (AP4_Ordinal)i; break; }
        }
        if (sync_idx == AP4_Ordinal(-1)) return AP4_ERROR_INVALID_FORMAT;

        AP4_Ordinal latest = visible[0];
        for (size_t k=1; k<visible.size(); k++) {
            if (visible[k] > latest) latest = visible[k];
        }
        std::vector<AP4_UI08> vis(count, 0);
        for (size_t k=0; k<visible.size(); k++) vis[visible[k]] = 1;

        for (AP4_Ordinal i=sync_idx; i<=latest; i++) {
            ExpectPacket p;
            p.is_gap       = false;
            p.edit_index   = edit.index;
            p.sample_index = i;
            p.dts          = dts[i];
            p.cts          = (AP4_SI64)cts[i];
            p.duration     = dur[i];
            p.movie_begin  = 0;
            p.movie_duration = 0;
            if (vis[i]) {
                AP4_UI64 start = sample_start[i];
                AP4_UI64 end   = sample_end[i];
                if (start < edit_start) start = edit_start;
                if (end > edit_end) end = edit_end;
                if (end > start) {
                    p.movie_begin    = edit.movie_start+(start-edit_start);
                    p.movie_duration = end-start;
                }
            }

            // payload, read independently from the original sample
            AP4_Sample sample;
            if (AP4_FAILED(track.GetSample(i, sample))) return AP4_ERROR_INVALID_FORMAT;
            AP4_DataBuffer data;
            if (AP4_FAILED(sample.ReadData(data))) return AP4_ERROR_INVALID_FORMAT;
            p.payload.assign(data.GetData(), data.GetData()+data.GetDataSize());
            packets.push_back(p);
        }
    }

    return AP4_SUCCESS;
}

/*----------------------------------------------------------------------
|   main
+---------------------------------------------------------------------*/
int
main(int argc, char** argv)
{
    if (argc != 3) {
        fprintf(stderr, "usage: preview_verify <input.mp4> <output.bin>\n");
        return 1;
    }

    AP4_ByteStream* input = NULL;
    AP4_Result result = AP4_FileByteStream::Create(
        argv[1], AP4_FileByteStream::STREAM_MODE_READ, input);
    if (AP4_FAILED(result)) {
        fprintf(stderr, "verify: cannot open input\n");
        return 1;
    }
    AP4_File file(*input);
    AP4_Movie* movie = file.GetMovie();
    if (!movie) { fprintf(stderr, "verify: no movie\n"); input->Release(); return 1; }
    AP4_Track* track = movie->GetTrack(AP4_Track::TYPE_VIDEO);
    if (!track) { fprintf(stderr, "verify: no video track\n"); input->Release(); return 1; }

    std::vector<ExpectPacket> expected;
    result = BuildExpected(*track, expected);
    if (AP4_FAILED(result)) {
        fprintf(stderr, "verify: cannot build expectation (%s)\n", AP4_ResultText(result));
        input->Release();
        return 1;
    }

    std::vector<unsigned char> actual;
    if (!ReadWholeFile(argv[2], actual)) {
        fprintf(stderr, "verify: cannot read output\n");
        input->Release();
        return 1;
    }

    size_t offset = 0;
    size_t media_count = 0;
    for (size_t i=0; i<expected.size(); i++) {
        if (expected[i].is_gap) continue;
        ++media_count;

        // packet layout: sample(8) dts(8) cts(8) duration(4)
        //                movie_begin(8) movie_duration(8) payload_size(4)
        const size_t header_size = 48;
        if (offset+header_size > actual.size()) {
            fprintf(stderr, "verify: truncated output at packet %zu\n", i);
            input->Release();
            return 1;
        }
        const unsigned char* p = &actual[offset];
        AP4_UI64 sample_index = 0;
        AP4_UI64 dts = 0;
        AP4_UI64 cts = 0;
        AP4_UI32 duration = 0;
        AP4_UI64 movie_begin = 0;
        AP4_UI64 movie_duration = 0;
        AP4_UI32 payload_size = 0;
        for (int b=0; b<8; b++) sample_index  = (sample_index<<8)  | p[b];
        for (int b=0; b<8; b++) dts           = (dts<<8)           | p[8+b];
        for (int b=0; b<8; b++) cts           = (cts<<8)           | p[16+b];
        for (int b=0; b<4; b++) duration      = (duration<<8)      | p[24+b];
        for (int b=0; b<8; b++) movie_begin   = (movie_begin<<8)   | p[28+b];
        for (int b=0; b<8; b++) movie_duration= (movie_duration<<8)| p[36+b];
        for (int b=0; b<4; b++) payload_size  = (payload_size<<8)  | p[44+b];
        offset += header_size;
        if (offset+payload_size > actual.size()) {
            fprintf(stderr, "verify: truncated payload at packet %zu\n", i);
            input->Release();
            return 1;
        }

        if (sample_index != (AP4_UI64)expected[i].sample_index ||
            dts != expected[i].dts ||
            cts != (AP4_UI64)expected[i].cts ||
            duration != expected[i].duration ||
            movie_begin != expected[i].movie_begin ||
            movie_duration != expected[i].movie_duration ||
            payload_size != expected[i].payload.size() ||
            (payload_size && memcmp(p+header_size, &expected[i].payload[0],
                                    payload_size) != 0)) {
            fprintf(stderr, "verify: packet %zu does not match\n", i);
            input->Release();
            return 1;
        }
        offset += payload_size;
    }

    if (media_count == 0) {
        fprintf(stderr, "verify: no MEDIA packets\n");
        input->Release();
        return 1;
    }
    if (offset != actual.size()) {
        fprintf(stderr, "verify: trailing bytes in output\n");
        input->Release();
        return 1;
    }

    fprintf(stderr, "VERIFIED %zu MEDIA packets\n", media_count);
    input->Release();
    return 0;
}
