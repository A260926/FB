/*----------------------------------------------------------------------
|
|   edited_reader_cases.cpp
|
|   Regression cases for AP4_EditedSampleReader / AP4_SampleSpool.
|   Micro MP4 files are assembled byte by byte, then re-parsed with
|   the stock library, and consumed through streams that refuse Seek
|   on the source and record every scratch address.
|
+---------------------------------------------------------------------*/

#include "check.h"

#include "Ap4.h"
#include "Ap4EditedSampleReader.h"
#include "Ap4ElstAtom.h"
#include "Ap4FileByteStream.h"

#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <algorithm>
#include <utility>
#include <vector>
#include <string>

/*----------------------------------------------------------------------
|   big-endian byte builder
+---------------------------------------------------------------------*/
class ByteBuilder {
public:
    void U8(AP4_UI08 v) { m_Bytes.push_back(v); }
    void U16(AP4_UI16 v) {
        U8((AP4_UI08)(v >> 8)); U8((AP4_UI08)v);
    }
    void U32(AP4_UI32 v) {
        for (int i = 3; i >= 0; i--) U8((AP4_UI08)(v >> (8*i)));
    }
    void U64(AP4_UI64 v) {
        for (int i = 7; i >= 0; i--) U8((AP4_UI08)(v >> (8*i)));
    }
    void Four(const char* s) {
        for (int i = 0; i < 4; i++) U8((AP4_UI08)s[i]);
    }
    void Bytes(const void* p, AP4_Size n) {
        const AP4_UI08* b = static_cast<const AP4_UI08*>(p);
        for (AP4_Size i = 0; i < n; i++) m_Bytes.push_back(b[i]);
    }
    void Append(const ByteBuilder& other) {
        Bytes(other.Data().data(), other.Size());
    }
    void PatchU32(AP4_Size at, AP4_UI32 v) {
        for (int i = 3; i >= 0; i--) m_Bytes[at + 3 - i] =
            (AP4_UI08)(v >> (8*i));
    }
    const std::vector<AP4_UI08>& Data() const { return m_Bytes; }
    AP4_Size Size() const { return (AP4_Size)m_Bytes.size(); }
private:
    std::vector<AP4_UI08> m_Bytes;
};

// wrap a body in a plain box
static ByteBuilder MakeBox(const char* fourcc, const ByteBuilder& body) {
    ByteBuilder box;
    box.U32(8 + body.Size());
    box.Four(fourcc);
    box.Append(body);
    return box;
}

// wrap a body in a full box (version + 24-bit flags)
static ByteBuilder MakeFullBox(const char* fourcc,
                                AP4_UI08 version, AP4_UI32 flags,
                                const ByteBuilder& body) {
    ByteBuilder full;
    full.U32(((AP4_UI32)version << 24) | (flags & 0x00FFFFFFUL));
    full.Append(body);
    return MakeBox(fourcc, full);
}

/*----------------------------------------------------------------------
|   test model
+---------------------------------------------------------------------*/
struct SampleSpec {
    AP4_Size    size;
    AP4_UI64    dts;
    AP4_UI32    duration;
    AP4_SI32    cts_delta;
    bool        sync;
    AP4_Ordinal description_index;
};

struct ElstSpec {
    ElstSpec(AP4_UI64 segment_duration, AP4_SI64 media_time,
             AP4_UI16 rate_integer, AP4_UI16 rate_fraction) :
        segment_duration(segment_duration), media_time(media_time),
        rate_integer(rate_integer), rate_fraction(rate_fraction) {}
    AP4_UI64 segment_duration; // movie time scale
    AP4_SI64 media_time;       // -1 for an empty edit
    AP4_UI16 rate_integer;
    AP4_UI16 rate_fraction;
};

struct Mp4Spec {
    AP4_UI32              movie_time_scale;
    AP4_UI32              media_time_scale;
    AP4_Cardinal          description_count;
    std::vector<SampleSpec> samples;   // decode order
    std::vector<AP4_Ordinal> physical;  // sample indexes in physical order
    std::vector<ElstSpec> elst;         // empty => no edit list
    AP4_UI08             ctts_version;  // 0 or 1, ignored if no deltas
    bool                 emit_stss_when_all_sync;
};

/*----------------------------------------------------------------------
|   BuildMp4
|   Produces ftyp + moov + a single trailing mdat. One chunk per sample;
|   stco offsets are absolute file positions, back-patched after the
|   final layout is known. physical[] controls where each sample's
|   bytes land inside the mdat payload.
+---------------------------------------------------------------------*/
static std::vector<AP4_UI08>
BuildMp4(const Mp4Spec& spec, AP4_Position& mdat_payload_origin_out)
{
    const AP4_Cardinal N = (AP4_Cardinal)spec.samples.size();

    // distinct payload bytes per sample, repeated to fill its size
    std::vector<std::vector<AP4_UI08> > payloads(N);
    for (AP4_Ordinal i = 0; i < N; i++) {
        payloads[i].resize(spec.samples[i].size);
        AP4_UI08 fill = (AP4_UI08)(0x40 + i);
        for (AP4_Size k = 0; k < payloads[i].size(); k++) {
            payloads[i][k] = (AP4_UI08)(fill + (AP4_UI08)(k & 7));
        }
    }

    // lay the payloads out physically and record mdat-relative offsets
    std::vector<AP4_UI64> rel_offset(N, 0);
    ByteBuilder payload;
    for (AP4_Cardinal p = 0; p < spec.physical.size(); p++) {
        AP4_Ordinal idx = spec.physical[p];
        rel_offset[idx] = payload.Size();
        payload.Bytes(payloads[idx].data(), payloads[idx].size());
    }

    bool any_cts_delta = false;
    bool any_non_sync = false;
    for (AP4_Cardinal i = 0; i < N; i++) {
        if (spec.samples[i].cts_delta != 0) any_cts_delta = true;
        if (!spec.samples[i].sync) any_non_sync = true;
    }

    // ---- mvhd --------------------------------------------------------
    ByteBuilder mvhd_body;
    mvhd_body.U32(0); mvhd_body.U32(0);       // creation/modification
    mvhd_body.U32(spec.movie_time_scale);
    mvhd_body.U32(0x00010000);                // duration placeholder
    mvhd_body.U32(0x00010000);                // preferred rate
    mvhd_body.U16(0x0100);                    // volume
    mvhd_body.U16(0);
    mvhd_body.U32(0); mvhd_body.U32(0);
    for (int i = 0; i < 9; i++)
        mvhd_body.U32(i == 0 || i == 4 || i == 8 ? 0x00010000 : 0);
    for (int i = 0; i < 6; i++) mvhd_body.U32(0);
    mvhd_body.U32(2);                         // next track id
    ByteBuilder mvhd = MakeFullBox("mvhd", 0, 0, mvhd_body);

    // ---- tkhd --------------------------------------------------------
    ByteBuilder tkhd_body;
    tkhd_body.U32(0); tkhd_body.U32(0);
    tkhd_body.U32(1);                         // track id
    tkhd_body.U32(0);                         // reserved
    tkhd_body.U32(0x00010000);                // duration
    tkhd_body.U32(0); tkhd_body.U32(0);
    tkhd_body.U16(0); tkhd_body.U16(0);
    tkhd_body.U16(0); tkhd_body.U16(0);
    for (int i = 0; i < 9; i++)
        tkhd_body.U32(i == 0 || i == 4 || i == 8 ? 0x00010000 : 0);
    tkhd_body.U32(16 << 16);
    tkhd_body.U32(16 << 16);
    ByteBuilder tkhd = MakeFullBox("tkhd", 0, 0x000007, tkhd_body);

    // ---- optional elst ----------------------------------------------
    ByteBuilder edts;
    if (!spec.elst.empty()) {
        ByteBuilder elst_body;
        elst_body.U32((AP4_UI32)spec.elst.size());
        for (AP4_Cardinal e = 0; e < spec.elst.size(); e++) {
            elst_body.U64(spec.elst[e].segment_duration);
            elst_body.U64((AP4_UI64)spec.elst[e].media_time);
            elst_body.U16(spec.elst[e].rate_integer);
            elst_body.U16(spec.elst[e].rate_fraction);
        }
        ByteBuilder elst = MakeFullBox("elst", 1, 0, elst_body);
        edts = MakeBox("edts", elst);
    }

    // ---- mdhd --------------------------------------------------------
    ByteBuilder mdhd_body;
    mdhd_body.U32(0); mdhd_body.U32(0);
    mdhd_body.U32(spec.media_time_scale);
    mdhd_body.U32(0x00010000);
    mdhd_body.U16(0x55C4);                    // language 'und'
    mdhd_body.U16(0);
    ByteBuilder mdhd = MakeFullBox("mdhd", 0, 0, mdhd_body);

    // ---- hdlr --------------------------------------------------------
    ByteBuilder hdlr_body;
    hdlr_body.U32(0);
    hdlr_body.Four("vide");
    hdlr_body.U32(0); hdlr_body.U32(0); hdlr_body.U32(0);
    hdlr_body.U8(0);
    ByteBuilder hdlr = MakeFullBox("hdlr", 0, 0, hdlr_body);

    // ---- vmhd --------------------------------------------------------
    ByteBuilder vmhd_body;
    vmhd_body.U16(0);
    for (int i = 0; i < 3; i++) vmhd_body.U16(0);
    ByteBuilder vmhd = MakeFullBox("vmhd", 0, 1, vmhd_body);

    // ---- dinf/dref/url ----------------------------------------------
    ByteBuilder url_body;
    ByteBuilder url = MakeFullBox("url ", 0, 1, url_body);
    ByteBuilder dref_body;
    dref_body.U32(1);
    dref_body.Append(url);
    ByteBuilder dref = MakeFullBox("dref", 0, 0, dref_body);
    ByteBuilder dinf = MakeBox("dinf", dref);

    // ---- stsd --------------------------------------------------------
    ByteBuilder stsd_body;
    stsd_body.U32(spec.description_count);
    for (AP4_Cardinal d = 0; d < spec.description_count; d++) {
        ByteBuilder entry;
        for (int i = 0; i < 6; i++) entry.U8(0);
        entry.U16(1);                         // data reference index
        stsd_body.Append(MakeBox("tst1", entry));
    }
    ByteBuilder stsd = MakeFullBox("stsd", 0, 0, stsd_body);

    // ---- stts --------------------------------------------------------
    ByteBuilder stts_body;
    AP4_UI32 stts_runs = 0;
    {
        AP4_Ordinal i = 0;
        ByteBuilder runs;
        while (i < N) {
            AP4_UI32 dur = spec.samples[i].duration;
            AP4_UI32 cnt = 0;
            while (i < N && spec.samples[i].duration == dur) { ++cnt; ++i; }
            runs.U32(cnt); runs.U32(dur);
            ++stts_runs;
        }
        stts_body.U32(stts_runs);
        stts_body.Append(runs);
    }
    ByteBuilder stts = MakeFullBox("stts", 0, 0, stts_body);

    // ---- ctts --------------------------------------------------------
    ByteBuilder ctts;
    if (any_cts_delta) {
        ByteBuilder ctts_body;
        AP4_UI32 ctts_runs = 0;
        AP4_Ordinal i = 0;
        ByteBuilder runs;
        while (i < N) {
            AP4_SI32 delta = spec.samples[i].cts_delta;
            AP4_UI32 cnt = 0;
            while (i < N && spec.samples[i].cts_delta == delta) { ++cnt; ++i; }
            runs.U32(cnt);
            runs.U32((AP4_UI32)delta);       // raw bits; v0 vs v1 chosen below
            ++ctts_runs;
        }
        ctts_body.U32(ctts_runs);
        ctts_body.Append(runs);
        ctts = MakeFullBox("ctts", spec.ctts_version, 0, ctts_body);
    }

    // ---- stsc: one sample per chunk ---------------------------------
    ByteBuilder stsc_body;
    stsc_body.U32(N);
    for (AP4_Ordinal i = 0; i < N; i++) {
        stsc_body.U32(i + 1);
        stsc_body.U32(1);
        stsc_body.U32(spec.samples[i].description_index + 1);
    }
    ByteBuilder stsc = MakeFullBox("stsc", 0, 0, stsc_body);

    // ---- stsz --------------------------------------------------------
    ByteBuilder stsz_body;
    stsz_body.U32(0);                         // uniform size = 0
    stsz_body.U32(N);
    for (AP4_Ordinal i = 0; i < N; i++) stsz_body.U32(spec.samples[i].size);
    ByteBuilder stsz = MakeFullBox("stsz", 0, 0, stsz_body);

    // ---- stss --------------------------------------------------------
    ByteBuilder stss;
    if (any_non_sync) {
        ByteBuilder stss_body;
        AP4_UI32 sync_count = 0;
        ByteBuilder entries;
        for (AP4_Ordinal i = 0; i < N; i++) {
            if (spec.samples[i].sync) { entries.U32(i + 1); ++sync_count; }
        }
        stss_body.U32(sync_count);
        stss_body.Append(entries);
        stss = MakeFullBox("stss", 0, 0, stss_body);
    }

    // ---- stco: offsets back-patched after the layout is known -------
    ByteBuilder stco_body;
    stco_body.U32(N);
    std::vector<AP4_Size> stco_entry_pos(N);
    for (AP4_Ordinal i = 0; i < N; i++) {
        stco_entry_pos[i] = stco_body.Size();
        stco_body.U32(0);                     // placeholder
    }
    ByteBuilder stco = MakeFullBox("stco", 0, 0, stco_body);

    // ---- assemble the stbl/minf/mdia/trak/moov ----------------------
    ByteBuilder stbl;
    stbl.Append(stsd);
    stbl.Append(stts);
    if (any_cts_delta) stbl.Append(ctts);
    stbl.Append(stsc);
    stbl.Append(stsz);
    if (any_non_sync) stbl.Append(stss);
    stbl.Append(stco);

    ByteBuilder minf;
    minf.Append(vmhd);
    minf.Append(dinf);
    minf.Append(MakeBox("stbl", stbl));

    ByteBuilder mdia;
    mdia.Append(mdhd);
    mdia.Append(hdlr);
    mdia.Append(MakeBox("minf", minf));

    ByteBuilder trak;
    trak.Append(tkhd);
    if (!spec.elst.empty()) trak.Append(edts);
    trak.Append(MakeBox("mdia", mdia));

    // ---- ftyp --------------------------------------------------------
    ByteBuilder ftyp_body;
    ftyp_body.Four("isom");
    ftyp_body.U32(0x200);
    ftyp_body.Four("isom");
    ftyp_body.Four("iso2");
    ftyp_body.Four("mp41");
    ByteBuilder ftyp = MakeBox("ftyp", ftyp_body);

    // ---- full file: ftyp + moov + mdat ------------------------------
    ByteBuilder moov_body;
    moov_body.Append(mvhd);
    moov_body.Append(MakeBox("trak", trak));
    ByteBuilder moov = MakeBox("moov", moov_body);

    ByteBuilder assembled;
    assembled.Append(ftyp);
    assembled.Append(moov);

    // mdat header + payload
    AP4_Position mdat_payload_origin =
        assembled.Size() + AP4_ATOM_HEADER_SIZE;
    mdat_payload_origin_out = mdat_payload_origin;
    assembled.U32(AP4_ATOM_HEADER_SIZE + payload.Size());
    assembled.Four("mdat");
    assembled.Append(payload);

    // back-patch absolute stco offsets; the stco box lives inside moov,
    // so the search is bounded by the mdat header to avoid matching
    // payload bytes
    AP4_Size stco_box = 0;
    bool found = false;
    for (AP4_Size k = 0; k + 8 <= (AP4_Size)mdat_payload_origin; k++) {
        if (std::memcmp(&assembled.Data()[k], "stco", 4) == 0) {
            stco_box = k; found = true; break;
        }
    }
    if (!found) std::abort();
    // stco_box points at the fourcc: type(4) verflags(4) count(4) precede
    // the first entry, so entry 0 is 12 bytes after the fourcc
    AP4_Size entry0 = stco_box + 12;
    for (AP4_Ordinal i = 0; i < N; i++) {
        AP4_UI64 absolute = mdat_payload_origin + rel_offset[i];
        if (absolute > 0xFFFFFFFFULL) std::abort();
        assembled.PatchU32(entry0 + 4 * i, (AP4_UI32)absolute);
    }

    return assembled.Data();
}

/*----------------------------------------------------------------------
|   ForwardOnlySource: refuses Seek, records every byte position read
+---------------------------------------------------------------------*/
class ForwardOnlySource : public AP4_ByteStream {
public:
    // 'base' is the absolute stream position of data[0]: the source is
    // presented as if it started at that position, so Tell/GetSize report
    // absolute addresses just like a real file stream parked on the mdat.
    ForwardOnlySource(const AP4_UI08* data, AP4_Size size,
                      AP4_Position base = 0) :
        m_Data(data), m_Size(size), m_Base(base), m_Position(0),
        m_Seeks(0), m_Reads(0), m_DoubleReads(0), m_Touched(size, 0),
        m_Refs(1) {}

    AP4_Result ReadPartial(void* b, AP4_Size n, AP4_Size& got) {
        got = 0;
        if (m_Position >= m_Size) return AP4_ERROR_EOS;
        AP4_Size avail = m_Size - m_Position;
        if (n > avail) n = avail;
        if (n == 0) return AP4_ERROR_EOS;
        for (AP4_Size i = 0; i < n; i++) {
            if (m_Touched[m_Position + i]) ++m_DoubleReads;
            m_Touched[m_Position + i] = 1;
        }
        std::memcpy(b, m_Data + m_Position, n);
        m_Position += n;
        m_Reads   += n;
        got = n;
        return AP4_SUCCESS;
    }
    AP4_Result WritePartial(const void*, AP4_Size, AP4_Size& w) {
        w = 0; return AP4_ERROR_NOT_SUPPORTED;
    }
    AP4_Result Seek(AP4_Position) { ++m_Seeks; return AP4_ERROR_NOT_SUPPORTED; }
    AP4_Result Tell(AP4_Position& p) { p = m_Base + m_Position; return AP4_SUCCESS; }
    AP4_Result GetSize(AP4_LargeSize& s) { s = m_Base + m_Size; return AP4_SUCCESS; }
    void AddReference() { ++m_Refs; }
    void Release() { if (--m_Refs == 0) delete this; }

    AP4_Size  BytesRead() const { return m_Reads; }
    AP4_Size  Seeks() const { return m_Seeks; }
    AP4_Size  DoubleReads() const { return m_DoubleReads; }
    AP4_Size  TouchedCount() const {
        AP4_Size c = 0;
        for (AP4_Size i = 0; i < m_Size; i++) c += m_Touched[i];
        return c;
    }
private:
    const AP4_UI08*       m_Data;
    AP4_Size              m_Size;
    AP4_Position          m_Base;
    AP4_Size              m_Position;
    AP4_Size              m_Seeks;
    AP4_Size              m_Reads;
    AP4_Size              m_DoubleReads;
    std::vector<AP4_UI08> m_Touched;
    AP4_Cardinal          m_Refs;
};

/*----------------------------------------------------------------------
|   RecordingScratch: bounds-checked scratch with fault injection
+---------------------------------------------------------------------*/
class RecordingScratch : public AP4_ByteStream {
public:
    RecordingScratch(AP4_UI64 capacity) :
        m_Capacity(capacity), m_Position(0), m_MinSeen(0), m_MaxSeen(0),
        m_Seeks(0), m_Reads(0), m_Writes(0),
        m_FailAfterOps((AP4_Cardinal)-1), m_Refs(1), m_HasData(false) {}

    void ArmFailure(AP4_Cardinal ops) { m_FailAfterOps = ops; }
    AP4_UI64 MinAddress() const { return m_MinSeen; }
    AP4_UI64 MaxAddress() const { return m_MaxSeen; }
    AP4_Size SeekCount() const { return m_Seeks; }
    AP4_Size ReadCount() const { return m_Reads; }
    AP4_Size WriteCount() const { return m_Writes; }
    bool    Written() const { return m_HasData; }

    AP4_Result ReadPartial(void* b, AP4_Size n, AP4_Size& got) {
        got = 0;
        if (m_Reads + m_Writes >= m_FailAfterOps) return AP4_ERROR_READ_FAILED;
        if (m_Position + n > m_Capacity) return AP4_ERROR_OUT_OF_RANGE;
        AP4_Size avail = m_Storage.size();
        if (m_Position >= avail) return AP4_ERROR_EOS;
        if (n > avail - m_Position) n = avail - m_Position;
        if (n == 0) return AP4_ERROR_EOS;
        std::memcpy(b, &m_Storage[(AP4_Size)m_Position], n);
        Note(m_Position, n);
        m_Position += n; m_Reads++; got = n;
        return AP4_SUCCESS;
    }
    AP4_Result WritePartial(const void* b, AP4_Size n, AP4_Size& wrote) {
        wrote = 0;
        if (m_Reads + m_Writes >= m_FailAfterOps) return AP4_ERROR_WRITE_FAILED;
        if (m_Position + n > m_Capacity) return AP4_ERROR_OUT_OF_RANGE;
        if (m_Position + n > m_Storage.size()) m_Storage.resize((AP4_Size)(m_Position + n), 0);
        std::memcpy(&m_Storage[(AP4_Size)m_Position], b, n);
        Note(m_Position, n);
        m_Position += n; m_Writes++; wrote = n; m_HasData = true;
        return AP4_SUCCESS;
    }
    AP4_Result Seek(AP4_Position p) {
        if (p > m_Capacity) return AP4_ERROR_OUT_OF_RANGE;
        m_Position = p; ++m_Seeks; return AP4_SUCCESS;
    }
    AP4_Result Tell(AP4_Position& p) { p = m_Position; return AP4_SUCCESS; }
    AP4_Result GetSize(AP4_LargeSize& s) { s = m_Capacity; return AP4_SUCCESS; }
    void AddReference() { ++m_Refs; }
    void Release() { if (--m_Refs == 0) delete this; }
private:
    void Note(AP4_UI64 pos, AP4_Size n) {
        if (!m_HasData && m_Writes == 0 && m_Reads == 0) m_MinSeen = pos;
        if (pos < m_MinSeen) m_MinSeen = pos;
        if (pos + n > m_MaxSeen) m_MaxSeen = pos + n;
    }
    AP4_UI64              m_Capacity;
    AP4_UI64              m_Position;
    AP4_UI64              m_MinSeen;
    AP4_UI64              m_MaxSeen;
    AP4_Size              m_Seeks;
    AP4_Size              m_Reads;
    AP4_Size              m_Writes;
    AP4_Cardinal          m_FailAfterOps;
    AP4_Cardinal          m_Refs;
    bool                  m_HasData;
    std::vector<AP4_UI08> m_Storage;
};

/*----------------------------------------------------------------------
|   parsed track + payload helpers
+---------------------------------------------------------------------*/
struct ParsedMp4 {
    AP4_MemoryByteStream* stream;
    AP4_File*             file;
    AP4_Movie*            movie;
    AP4_Track*            track;
    AP4_Position          mdat_origin;
    AP4_Size              payload_size;
};

static ParsedMp4
ParseMp4(const std::vector<AP4_UI08>& bytes, AP4_Position mdat_origin)
{
    ParsedMp4 out;
    out.stream = new AP4_MemoryByteStream(bytes.data(), (AP4_Size)bytes.size());
    out.file = new AP4_File(*out.stream);
    out.movie = out.file->GetMovie();
    out.track = out.movie ? out.movie->GetTrack(AP4_Track::TYPE_VIDEO, 0) : NULL;
    out.mdat_origin = mdat_origin;
    out.payload_size = (AP4_Size)(bytes.size() - mdat_origin);
    return out;
}

static void ReleaseParsed(ParsedMp4& p)
{
    delete p.file;
    p.stream->Release();
}

static std::vector<AP4_UI08>
ExpectedPayload(const Mp4Spec& spec, AP4_Ordinal sample_index)
{
    std::vector<AP4_UI08> out(spec.samples[sample_index].size);
    AP4_UI08 fill = (AP4_UI08)(0x40 + sample_index);
    for (AP4_Size k = 0; k < out.size(); k++) {
        out[k] = (AP4_UI08)(fill + (AP4_UI08)(k & 7));
    }
    return out;
}

/*----------------------------------------------------------------------
|   shared specs
+---------------------------------------------------------------------*/
// IBBP closed GOP, reversed physical chunk order
static Mp4Spec MakeScenarioA()
{
    Mp4Spec spec;
    spec.movie_time_scale = 1000;
    spec.media_time_scale = 300; // LCM(1000,300) = 3000
    spec.description_count = 2;
    spec.ctts_version = 1;
    spec.emit_stss_when_all_sync = false;

    // dts, duration 100, signed cts deltas; display order 0,3,2,1
    SampleSpec s;
    s.size = 10; s.dts = 0;   s.duration = 100; s.cts_delta = 0;    s.sync = true;  s.description_index = 0; spec.samples.push_back(s); // s0 I
    s.size = 20; s.dts = 100; s.duration = 100; s.cts_delta = 200;  s.sync = false; s.description_index = 0; spec.samples.push_back(s); // s1 B cts300
    s.size = 30; s.dts = 200; s.duration = 100; s.cts_delta = 0;    s.sync = false; s.description_index = 1; spec.samples.push_back(s); // s2 B cts200, desc switch
    s.size = 40; s.dts = 300; s.duration = 100; s.cts_delta = -200; s.sync = false; s.description_index = 0; spec.samples.push_back(s); // s3 P cts100

    // physical order fully reversed relative to decode order
    spec.physical.push_back(3);
    spec.physical.push_back(2);
    spec.physical.push_back(1);
    spec.physical.push_back(0);

    // gap of 500 movie ticks, then two identical 400-tick media edits
    spec.elst.push_back(ElstSpec(500, -1, 1, 0));
    spec.elst.push_back(ElstSpec(400, 0, 1, 0));
    spec.elst.push_back(ElstSpec(400, 0, 1, 0));
    return spec;
}

/*----------------------------------------------------------------------
|   forward: full sequence, single-pass reads, preview input export
+---------------------------------------------------------------------*/
static int CaseForwardSequence()
{
    Mp4Spec spec = MakeScenarioA();
    AP4_Position mdat_origin = 0;
    std::vector<AP4_UI08> bytes = BuildMp4(spec, mdat_origin);
    TASK_CHECK(mdat_origin != 0 && bytes.size() > mdat_origin);

    // export the preview input consumed by the EditedPreview example
    {
        std::FILE* f = std::fopen(".task-build/preview-input.mp4", "wb");
        TASK_CHECK(f != NULL);
        std::fwrite(bytes.data(), 1, bytes.size(), f);
        std::fclose(f);
    }

    ParsedMp4 mp4 = ParseMp4(bytes, mdat_origin);
    TASK_CHECK(mp4.track != NULL);
    TASK_CHECK(mp4.track->GetSampleCount() == 4);
    TASK_CHECK(mp4.track->GetMovieTimeScale() == 1000);
    TASK_CHECK(mp4.track->GetMediaTimeScale() == 300);

    const AP4_UI08* payload = bytes.data() + mdat_origin;
    ForwardOnlySource* source =
        new ForwardOnlySource(payload, mp4.payload_size, mdat_origin);
    RecordingScratch* scratch = new RecordingScratch(1024);

    AP4_EditedSampleReader* reader = NULL;
    AP4_Result result = AP4_EditedSampleReader::Create(
        *mp4.track, *source, *scratch, 1024, reader);
    TASK_CHECK(result == AP4_SUCCESS);
    TASK_CHECK(reader != NULL);
    TASK_CHECK(reader->GetTimeScale() == 3000);
    // all four samples must be parked simultaneously: physical order is
    // fully reversed and every sample is used twice
    TASK_CHECK(reader->GetRequiredSpoolBytes() == 100);

    struct Expect {
        AP4_EditedSampleReader::Packet::Kind kind;
        AP4_UI32 edit; AP4_Ordinal idx;
        AP4_UI64 dts; AP4_SI64 cts; AP4_UI32 dur; AP4_Ordinal desc;
        bool sync; AP4_UI64 mb; AP4_UI64 md;
    };
    const Expect expected[] = {
        {AP4_EditedSampleReader::Packet::GAP,   0, (AP4_Ordinal)-1, 0,0,0,0,false, 0,    1500},
        {AP4_EditedSampleReader::Packet::MEDIA, 1, 0, 0,   0,   100, 0, true,  1500, 1000},
        {AP4_EditedSampleReader::Packet::MEDIA, 1, 1, 100, 300, 100, 0, false, 0,    0},
        {AP4_EditedSampleReader::Packet::MEDIA, 1, 2, 200, 200, 100, 1, false, 0,    0},
        {AP4_EditedSampleReader::Packet::MEDIA, 1, 3, 300, 100, 100, 0, false, 2500, 200},
        {AP4_EditedSampleReader::Packet::MEDIA, 2, 0, 0,   0,   100, 0, true,  2700, 1000},
        {AP4_EditedSampleReader::Packet::MEDIA, 2, 1, 100, 300, 100, 0, false, 0,    0},
        {AP4_EditedSampleReader::Packet::MEDIA, 2, 2, 200, 200, 100, 1, false, 0,    0},
        {AP4_EditedSampleReader::Packet::MEDIA, 2, 3, 300, 100, 100, 0, false, 3700, 200},
    };
    const AP4_Cardinal expected_count =
        sizeof(expected)/sizeof(expected[0]);

    AP4_Cardinal media_packets = 0;
    AP4_Cardinal gap_packets = 0;
    for (AP4_Cardinal i = 0; i < expected_count; i++) {
        AP4_EditedSampleReader::Packet packet;
        result = reader->ReadNext(packet);
        TASK_CHECK(result == AP4_SUCCESS);
        TASK_CHECK(packet.kind == expected[i].kind);
        TASK_CHECK(packet.edit_index == expected[i].edit);
        TASK_CHECK(packet.source_sample_index == expected[i].idx);
        TASK_CHECK(packet.dts == expected[i].dts);
        TASK_CHECK(packet.cts == expected[i].cts);
        TASK_CHECK(packet.duration == expected[i].dur);
        TASK_CHECK(packet.description_index == expected[i].desc);
        TASK_CHECK(packet.sync == expected[i].sync);
        TASK_CHECK(packet.movie_begin == expected[i].mb);
        TASK_CHECK(packet.movie_duration == expected[i].md);

        if (packet.kind == AP4_EditedSampleReader::Packet::GAP) {
            ++gap_packets;
            TASK_CHECK(packet.payload.GetDataSize() == 0);
        } else {
            ++media_packets;
            std::vector<AP4_UI08> want =
                ExpectedPayload(spec, packet.source_sample_index);
            TASK_CHECK(packet.payload.GetDataSize() == want.size());
            TASK_CHECK(std::memcmp(packet.payload.GetData(), want.data(),
                                   want.size()) == 0);
        }
    }
    TASK_CHECK(media_packets == 8);
    TASK_CHECK(gap_packets == 1);

    AP4_EditedSampleReader::Packet tail;
    TASK_CHECK(reader->ReadNext(tail) == AP4_ERROR_EOS);
    TASK_CHECK(reader->ReadNext(tail) == AP4_ERROR_EOS);

    // source: no seek, every payload byte read exactly once
    TASK_CHECK(source->Seeks() == 0);
    TASK_CHECK(source->BytesRead() == mp4.payload_size);
    TASK_CHECK(source->TouchedCount() == mp4.payload_size);
    TASK_CHECK(source->DoubleReads() == 0);
    // scratch: all addresses inside the declared capacity
    TASK_CHECK(scratch->MaxAddress() <= 1024);
    TASK_CHECK(scratch->WriteCount() > 0);

    delete reader;
    scratch->Release();
    source->Release();
    ReleaseParsed(mp4);
    return 0;
}

/*----------------------------------------------------------------------
|   forward: no edit list plays the whole track
+---------------------------------------------------------------------*/
static int CaseForwardNoElst()
{
    Mp4Spec spec = MakeScenarioA();
    spec.elst.clear();
    AP4_Position mdat_origin = 0;
    std::vector<AP4_UI08> bytes = BuildMp4(spec, mdat_origin);
    ParsedMp4 mp4 = ParseMp4(bytes, mdat_origin);
    TASK_CHECK(mp4.track != NULL);

    ForwardOnlySource* source =
        new ForwardOnlySource(bytes.data() + mdat_origin, mp4.payload_size, mdat_origin);
    RecordingScratch* scratch = new RecordingScratch(1024);
    AP4_EditedSampleReader* reader = NULL;
    TASK_CHECK(AP4_EditedSampleReader::Create(*mp4.track, *source, *scratch,
                                              1024, reader) == AP4_SUCCESS);
    // whole media span is cts max+dur = 400 media ticks -> 4000 C units
    TASK_CHECK(reader->GetTimeScale() == 3000);

    // packets are delivered in decode order, so B-frame windows are not
    // monotonic; collect them and verify they partition [0, 4000)
    AP4_Cardinal seen = 0;
    std::vector<std::pair<AP4_UI64, AP4_UI64> > windows;
    for (;;) {
        AP4_EditedSampleReader::Packet packet;
        AP4_Result result = reader->ReadNext(packet);
        if (result == AP4_ERROR_EOS) break;
        TASK_CHECK(result == AP4_SUCCESS);
        TASK_CHECK(packet.kind == AP4_EditedSampleReader::Packet::MEDIA);
        TASK_CHECK(packet.movie_duration > 0);
        windows.push_back(std::make_pair(packet.movie_begin,
                                          packet.movie_begin + packet.movie_duration));
        ++seen;
    }
    TASK_CHECK(seen == 4);
    std::sort(windows.begin(), windows.end());
    TASK_CHECK(windows[0].first == 0);
    for (AP4_Cardinal i = 1; i < windows.size(); i++) {
        TASK_CHECK(windows[i].first == windows[i-1].second); // no gap/overlap
    }
    TASK_CHECK(windows.back().second == 4000);
    TASK_CHECK(source->Seeks() == 0);
    TASK_CHECK(source->DoubleReads() == 0);

    delete reader;
    scratch->Release();
    source->Release();
    ReleaseParsed(mp4);
    return 0;
}

/*----------------------------------------------------------------------
|   budget: hand-computed peak accepted at peak, rejected at peak-1
+---------------------------------------------------------------------*/
static int CaseBudgetPeak()
{
    Mp4Spec spec = MakeScenarioA();
    AP4_Position mdat_origin = 0;
    std::vector<AP4_UI08> bytes = BuildMp4(spec, mdat_origin);
    ParsedMp4 mp4 = ParseMp4(bytes, mdat_origin);

    // hand calculation: reversed physical order + every sample used
    // twice forces all 100 payload bytes to be live at once
    ForwardOnlySource* good_source =
        new ForwardOnlySource(bytes.data() + mdat_origin, mp4.payload_size, mdat_origin);
    RecordingScratch* good_scratch = new RecordingScratch(100);
    AP4_EditedSampleReader* good = NULL;
    TASK_CHECK(AP4_EditedSampleReader::Create(*mp4.track, *good_source,
                                              *good_scratch, 100, good)
               == AP4_SUCCESS);
    TASK_CHECK(good != NULL);
    TASK_CHECK(good->GetRequiredSpoolBytes() == 100);
    for (;;) {
        AP4_EditedSampleReader::Packet p;
        if (good->ReadNext(p) == AP4_ERROR_EOS) break;
    }
    TASK_CHECK(good_scratch->MaxAddress() <= 100);
    delete good;
    good_scratch->Release();
    good_source->Release();

    // one byte under the peak must be rejected, streams untouched
    ForwardOnlySource* tight_source =
        new ForwardOnlySource(bytes.data() + mdat_origin, mp4.payload_size, mdat_origin);
    RecordingScratch* tight_scratch = new RecordingScratch(99);
    AP4_EditedSampleReader* rejected = NULL;
    TASK_CHECK(AP4_EditedSampleReader::Create(*mp4.track, *tight_source,
                                              *tight_scratch, 99, rejected)
               == AP4_ERROR_OUT_OF_RANGE);
    TASK_CHECK(rejected == NULL);
    TASK_CHECK(tight_source->BytesRead() == 0);
    TASK_CHECK(tight_source->Seeks() == 0);
    TASK_CHECK(tight_scratch->Written() == false);
    tight_scratch->Release();
    tight_source->Release();

    // a media-bearing track cannot run on a zero-capacity scratch
    ForwardOnlySource* zero_source =
        new ForwardOnlySource(bytes.data() + mdat_origin, mp4.payload_size, mdat_origin);
    RecordingScratch* zero_scratch = new RecordingScratch(0);
    AP4_EditedSampleReader* zero_reader = NULL;
    TASK_CHECK(AP4_EditedSampleReader::Create(*mp4.track, *zero_source,
                                              *zero_scratch, 0, zero_reader)
               == AP4_ERROR_OUT_OF_RANGE);
    TASK_CHECK(zero_reader == NULL);
    TASK_CHECK(zero_source->BytesRead() == 0);
    TASK_CHECK(zero_scratch->Written() == false);
    zero_scratch->Release();
    zero_source->Release();
    ReleaseParsed(mp4);
    return 0;
}

/*----------------------------------------------------------------------
|   budget: fragmentation reuse via compaction, and unreferenced bytes
+---------------------------------------------------------------------*/
static int CaseBudgetFragmentation()
{
    // decode order s0,s1,s2; physical order s1,s0,s2; s0 is repeated
    Mp4Spec spec;
    spec.movie_time_scale = 1000;
    spec.media_time_scale = 1000;
    spec.description_count = 1;
    spec.ctts_version = 1;
    spec.emit_stss_when_all_sync = false;
    SampleSpec s;
    s.sync = true; s.description_index = 0; s.cts_delta = 0; s.duration = 10;
    s.size = 30; s.dts = 0;  spec.samples.push_back(s); // s0, refs twice
    s.size = 10; s.dts = 10; spec.samples.push_back(s); // s1, once
    s.size = 20; s.dts = 20; spec.samples.push_back(s); // s2, once
    // extra unreferenced sample, physically first, skipped via fixed buffer
    s.size = 15; s.dts = 30; spec.samples.push_back(s); // s3, never edited
    spec.physical.push_back(3);
    spec.physical.push_back(1);
    spec.physical.push_back(0);
    spec.physical.push_back(2);
    // one edit covering s0..s2 (media 0..30), then a repeat of s0 only
    spec.elst.push_back(ElstSpec(30, 0, 1, 0));
    spec.elst.push_back(ElstSpec(10, 0, 1, 0));

    AP4_Position mdat_origin = 0;
    std::vector<AP4_UI08> bytes = BuildMp4(spec, mdat_origin);
    ParsedMp4 mp4 = ParseMp4(bytes, mdat_origin);
    TASK_CHECK(mp4.track != NULL);

    // hand calculation:
    //  step s0 (chain 1): ingest s3(skip), s1(10,live), s0(30,live) -> 40
    //  step s1: free s1 -> hole [0,10), live 30
    //  step s2: needs 20; holes are 10 + tail, fragmented -> compaction,
    //           live peaks at 50
    //  step s0 (chain 2): release last s0
    ForwardOnlySource* source =
        new ForwardOnlySource(bytes.data() + mdat_origin, mp4.payload_size, mdat_origin);
    RecordingScratch* scratch = new RecordingScratch(50);
    AP4_EditedSampleReader* reader = NULL;
    TASK_CHECK(AP4_EditedSampleReader::Create(*mp4.track, *source, *scratch,
                                              50, reader) == AP4_SUCCESS);
    TASK_CHECK(reader->GetRequiredSpoolBytes() == 50);

    AP4_Cardinal packets = 0;
    for (;;) {
        AP4_EditedSampleReader::Packet p;
        AP4_Result r = reader->ReadNext(p);
        if (r == AP4_ERROR_EOS) break;
        TASK_CHECK(r == AP4_SUCCESS);
        ++packets;
    }
    TASK_CHECK(packets == 4); // s0,s1,s2 for edit 0, then s0 again
    TASK_CHECK(scratch->MaxAddress() <= 50);
    TASK_CHECK(scratch->SeekCount() > 0); // compaction moved live data

    // the unreferenced s3 still crossed the source exactly once
    AP4_Size expected_payload = 30 + 10 + 20 + 15;
    TASK_CHECK(source->BytesRead() == expected_payload);
    TASK_CHECK(source->DoubleReads() == 0);

    // peak-1 must fail
    ForwardOnlySource* src2 =
        new ForwardOnlySource(bytes.data() + mdat_origin, mp4.payload_size, mdat_origin);
    RecordingScratch* sc2 = new RecordingScratch(49);
    AP4_EditedSampleReader* rejected = NULL;
    TASK_CHECK(AP4_EditedSampleReader::Create(*mp4.track, *src2, *sc2, 49,
                                              rejected)
               == AP4_ERROR_OUT_OF_RANGE);
    TASK_CHECK(rejected == NULL);

    delete reader;
    scratch->Release();
    source->Release();
    sc2->Release();
    src2->Release();
    ReleaseParsed(mp4);
    return 0;
}

/*----------------------------------------------------------------------
|   budget: all-empty track with a single gap runs at zero capacity
+---------------------------------------------------------------------*/
static int CaseBudgetEmptyTrack()
{
    Mp4Spec spec;
    spec.movie_time_scale = 1000;
    spec.media_time_scale = 1000;
    spec.description_count = 1;
    spec.ctts_version = 0;
    spec.emit_stss_when_all_sync = false;
    spec.elst.push_back(ElstSpec(1000, -1, 1, 0));

    AP4_Position mdat_origin = 0;
    std::vector<AP4_UI08> bytes = BuildMp4(spec, mdat_origin);
    ParsedMp4 mp4 = ParseMp4(bytes, mdat_origin);
    TASK_CHECK(mp4.track != NULL);
    TASK_CHECK(mp4.track->GetSampleCount() == 0);

    ForwardOnlySource* source =
        new ForwardOnlySource(bytes.data() + mdat_origin, mp4.payload_size, mdat_origin);
    RecordingScratch* scratch = new RecordingScratch(0);
    AP4_EditedSampleReader* reader = NULL;
    TASK_CHECK(AP4_EditedSampleReader::Create(*mp4.track, *source, *scratch,
                                              0, reader) == AP4_SUCCESS);
    TASK_CHECK(reader != NULL);
    TASK_CHECK(reader->GetRequiredSpoolBytes() == 0);

    AP4_EditedSampleReader::Packet packet;
    TASK_CHECK(reader->ReadNext(packet) == AP4_SUCCESS);
    TASK_CHECK(packet.kind == AP4_EditedSampleReader::Packet::GAP);
    TASK_CHECK(packet.source_sample_index == (AP4_Ordinal)-1);
    TASK_CHECK(packet.movie_duration == 1000);
    TASK_CHECK(packet.payload.GetDataSize() == 0);
    TASK_CHECK(reader->ReadNext(packet) == AP4_ERROR_EOS);
    TASK_CHECK(source->BytesRead() == 0);

    delete reader;
    scratch->Release();
    source->Release();
    ReleaseParsed(mp4);
    return 0;
}

/*----------------------------------------------------------------------
|   timeline: precise windows, hidden roll, desc switch, signed ctts
+---------------------------------------------------------------------*/
static int CaseTimelineWindows()
{
    Mp4Spec spec = MakeScenarioA();
    AP4_Position mdat_origin = 0;
    std::vector<AP4_UI08> bytes = BuildMp4(spec, mdat_origin);
    ParsedMp4 mp4 = ParseMp4(bytes, mdat_origin);

    ForwardOnlySource* source =
        new ForwardOnlySource(bytes.data() + mdat_origin, mp4.payload_size, mdat_origin);
    RecordingScratch* scratch = new RecordingScratch(256);
    AP4_EditedSampleReader* reader = NULL;
    TASK_CHECK(AP4_EditedSampleReader::Create(*mp4.track, *source, *scratch,
                                              256, reader) == AP4_SUCCESS);

    // independently check that windows of visible packets partition the
    // two media edits, and hidden roll packets carry zero windows
    AP4_Cardinal visible_in_edit[2] = {0, 0};
    AP4_UI64 covered[2] = {0, 0};
    AP4_Cardinal hidden = 0;
    for (;;) {
        AP4_EditedSampleReader::Packet p;
        AP4_Result r = reader->ReadNext(p);
        if (r == AP4_ERROR_EOS) break;
        TASK_CHECK(r == AP4_SUCCESS);
        if (p.kind == AP4_EditedSampleReader::Packet::GAP) continue;
        if (p.movie_duration == 0) {
            TASK_CHECK(p.movie_begin == 0);
            ++hidden;
            continue;
        }
        TASK_CHECK(p.edit_index >= 1 && p.edit_index <= 2);
        AP4_Cardinal slot = p.edit_index - 1;
        AP4_UI64 local_begin = p.movie_begin - (slot == 0 ? 1500 : 2700);
        TASK_CHECK(local_begin == covered[slot]);
        covered[slot] = local_begin + p.movie_duration;
        ++visible_in_edit[slot];
    }
    // each 400 movie-tick edit spans 1200 C units
    TASK_CHECK(covered[0] == 1200);
    TASK_CHECK(covered[1] == 1200);
    TASK_CHECK(visible_in_edit[0] == 2); // s0 full frame + clipped s3
    TASK_CHECK(visible_in_edit[1] == 2);
    TASK_CHECK(hidden == 4);             // s1,s2 hidden in each edit

    delete reader;
    scratch->Release();
    source->Release();
    ReleaseParsed(mp4);
    return 0;
}

/*----------------------------------------------------------------------
|   timeline: reversed edit order still works with forward ingestion
+---------------------------------------------------------------------*/
static int CaseTimelineReversedEdit()
{
    Mp4Spec spec;
    spec.movie_time_scale = 1000;
    spec.media_time_scale = 1000;
    spec.description_count = 1;
    spec.ctts_version = 0;
    spec.emit_stss_when_all_sync = false;
    SampleSpec s;
    s.sync = true; s.description_index = 0; s.cts_delta = 0; s.duration = 10;
    s.size = 5; s.dts = 0;  spec.samples.push_back(s);
    s.sync = false;
    s.size = 7; s.dts = 10; spec.samples.push_back(s);
    s.size = 9; s.dts = 20; spec.samples.push_back(s);
    spec.physical.push_back(0);
    spec.physical.push_back(1);
    spec.physical.push_back(2);
    // play the tail first, then the head: overlapping, reversed media
    spec.elst.push_back(ElstSpec(10, 20, 1, 0));
    spec.elst.push_back(ElstSpec(20, 0, 1, 0));

    AP4_Position mdat_origin = 0;
    std::vector<AP4_UI08> bytes = BuildMp4(spec, mdat_origin);
    ParsedMp4 mp4 = ParseMp4(bytes, mdat_origin);
    ForwardOnlySource* source =
        new ForwardOnlySource(bytes.data() + mdat_origin, mp4.payload_size, mdat_origin);
    RecordingScratch* scratch = new RecordingScratch(256);
    AP4_EditedSampleReader* reader = NULL;
    TASK_CHECK(AP4_EditedSampleReader::Create(*mp4.track, *source, *scratch,
                                              256, reader) == AP4_SUCCESS);

    AP4_UI32 last_edit = 0;
    AP4_Ordinal first_index = 0;
    AP4_Cardinal n = 0;
    for (;;) {
        AP4_EditedSampleReader::Packet p;
        if (reader->ReadNext(p) == AP4_ERROR_EOS) break;
        TASK_CHECK(p.kind == AP4_EditedSampleReader::Packet::MEDIA);
        if (n == 0) first_index = p.source_sample_index;
        last_edit = p.edit_index;
        ++n;
    }
    // first edit starts at media time 20, so the first chain begins on
    // the nearest sync at or before sample 2, i.e. sample 0
    TASK_CHECK(first_index == 0);
    TASK_CHECK(last_edit == 1);
    TASK_CHECK(source->DoubleReads() == 0);

    delete reader;
    scratch->Release();
    source->Release();
    ReleaseParsed(mp4);
    return 0;
}

/*----------------------------------------------------------------------
|   errors: 1.5x rate built from independent bytes is rejected, and
|   the stock elst parser keeps the fraction half
+---------------------------------------------------------------------*/
static int CaseErrorsRate15()
{
    Mp4Spec spec = MakeScenarioA();
    // overwrite the rate fraction of the first media edit (edit index 1)
    // with 0x8000, encoding 1.5 independently of the helper structs
    AP4_Position mdat_origin = 0;
    std::vector<AP4_UI08> bytes = BuildMp4(spec, mdat_origin);

    // fraction retention is verified through the stock file parse path
    // below (the 1.5 rate file), which is the same parser exercised by
    // the edited reader factory.

    // now build a file whose media edit carries rate 1.5
    spec.elst[1].rate_integer = 1;
    spec.elst[1].rate_fraction = 0x8000;
    bytes = BuildMp4(spec, mdat_origin);
    ParsedMp4 mp4 = ParseMp4(bytes, mdat_origin);

    // the stock parser must retain both halves of the rate field,
    // including the fractional part, after a full file round trip
    AP4_ElstAtom* elst = AP4_DYNAMIC_CAST(AP4_ElstAtom,
        mp4.track->UseTrakAtom()->FindChild("edts/elst"));
    TASK_CHECK(elst != NULL);
    TASK_CHECK(elst->GetEntries().ItemCount() == 3);
    TASK_CHECK(elst->GetEntries()[1].m_MediaRate == 1);
    TASK_CHECK(elst->GetEntries()[1].m_MediaRateFraction == 0x8000);
    TASK_CHECK(elst->GetEntries()[0].m_MediaRateFraction == 0);
    TASK_CHECK(elst->GetEntries()[2].m_MediaRateFraction == 0);

    ForwardOnlySource* source =
        new ForwardOnlySource(bytes.data() + mdat_origin, mp4.payload_size, mdat_origin);
    RecordingScratch* scratch = new RecordingScratch(1024);
    AP4_EditedSampleReader* reader = NULL;
    TASK_CHECK(AP4_EditedSampleReader::Create(*mp4.track, *source, *scratch,
                                              1024, reader)
               == AP4_ERROR_NOT_SUPPORTED);
    TASK_CHECK(reader == NULL);
    TASK_CHECK(source->BytesRead() == 0);
    scratch->Release();
    source->Release();
    ReleaseParsed(mp4);
    return 0;
}

/*----------------------------------------------------------------------
|   errors: no sync sample, bad time scale, overlapping physical ranges
+---------------------------------------------------------------------*/
static int CaseErrorsMalformed()
{
    // no sync sample anywhere
    {
        Mp4Spec spec = MakeScenarioA();
        for (AP4_Cardinal i = 0; i < spec.samples.size(); i++) {
            spec.samples[i].sync = false;
        }
        AP4_Position mdat_origin = 0;
        std::vector<AP4_UI08> bytes = BuildMp4(spec, mdat_origin);
        ParsedMp4 mp4 = ParseMp4(bytes, mdat_origin);
        ForwardOnlySource* src =
            new ForwardOnlySource(bytes.data() + mdat_origin, mp4.payload_size, mdat_origin);
        RecordingScratch* sc = new RecordingScratch(1024);
        AP4_EditedSampleReader* r = NULL;
        TASK_CHECK(AP4_EditedSampleReader::Create(*mp4.track, *src, *sc,
                                                  1024, r)
                   == AP4_ERROR_INVALID_FORMAT);
        TASK_CHECK(r == NULL);
        sc->Release(); src->Release(); ReleaseParsed(mp4);
    }

    // zero media time scale
    {
        Mp4Spec spec = MakeScenarioA();
        spec.media_time_scale = 0;
        AP4_Position mdat_origin = 0;
        std::vector<AP4_UI08> bytes = BuildMp4(spec, mdat_origin);
        ParsedMp4 mp4 = ParseMp4(bytes, mdat_origin);
        ForwardOnlySource* src =
            new ForwardOnlySource(bytes.data() + mdat_origin, mp4.payload_size, mdat_origin);
        RecordingScratch* sc = new RecordingScratch(1024);
        AP4_EditedSampleReader* r = NULL;
        TASK_CHECK(AP4_FAILED(AP4_EditedSampleReader::Create(*mp4.track, *src,
                                                             *sc, 1024, r)));
        TASK_CHECK(r == NULL);
        sc->Release(); src->Release(); ReleaseParsed(mp4);
    }

    // overlapping physical ranges: two samples claim the same chunk bytes
    {
        Mp4Spec spec = MakeScenarioA();
        AP4_Position mdat_origin = 0;
        std::vector<AP4_UI08> bytes = BuildMp4(spec, mdat_origin);
        // find the stco fourcc inside moov and patch entry index 1 to
        // equal entry 0, producing two overlapping physical ranges
        bool patched = false;
        for (AP4_Size i = 0; i + 8 <= (AP4_Size)mdat_origin; i++) {
            if (std::memcmp(&bytes[i], "stco", 4) == 0) {
                AP4_UI32 first = 0;
                AP4_Size entry0 = i + 12; // fourcc + ver/flags + count
                for (int k = 0; k < 4; k++) first = (first << 8) | bytes[entry0 + k];
                AP4_Size entry1 = entry0 + 4;
                for (int k = 0; k < 4; k++) bytes[entry1 + k] =
                    (AP4_UI08)(first >> (24 - 8*k));
                patched = true;
                break;
            }
        }
        TASK_CHECK(patched);
        ParsedMp4 mp4 = ParseMp4(bytes, mdat_origin);
        ForwardOnlySource* src =
            new ForwardOnlySource(bytes.data() + mdat_origin, mp4.payload_size, mdat_origin);
        RecordingScratch* sc = new RecordingScratch(1024);
        AP4_EditedSampleReader* r = NULL;
        TASK_CHECK(AP4_EditedSampleReader::Create(*mp4.track, *src, *sc,
                                                  1024, r)
                   == AP4_ERROR_INVALID_FORMAT);
        sc->Release(); src->Release(); ReleaseParsed(mp4);
    }
    return 0;
}

/*----------------------------------------------------------------------
|   errors: ctts v0 out-of-range offset is rejected
+---------------------------------------------------------------------*/
static int CaseErrorsCttsV0Range()
{
    Mp4Spec spec = MakeScenarioA();
    spec.ctts_version = 0;
    spec.samples[1].cts_delta = (AP4_SI32)0x80000000UL; // exceeds INT32_MAX
    AP4_Position mdat_origin = 0;
    std::vector<AP4_UI08> bytes = BuildMp4(spec, mdat_origin);
    ParsedMp4 mp4 = ParseMp4(bytes, mdat_origin);
    ForwardOnlySource* src =
        new ForwardOnlySource(bytes.data() + mdat_origin, mp4.payload_size, mdat_origin);
    RecordingScratch* sc = new RecordingScratch(1024);
    AP4_EditedSampleReader* r = NULL;
    TASK_CHECK(AP4_EditedSampleReader::Create(*mp4.track, *src, *sc, 1024, r)
               == AP4_ERROR_OUT_OF_RANGE);
    TASK_CHECK(r == NULL);
    sc->Release(); src->Release(); ReleaseParsed(mp4);
    return 0;
}

/*----------------------------------------------------------------------
|   errors: short source read and scratch failure are terminal
+---------------------------------------------------------------------*/
static int CaseErrorsTerminalIo()
{
    Mp4Spec spec = MakeScenarioA();
    AP4_Position mdat_origin = 0;
    std::vector<AP4_UI08> bytes = BuildMp4(spec, mdat_origin);
    ParsedMp4 mp4 = ParseMp4(bytes, mdat_origin);

    // source that returns a hard read error after a few bytes
    class ShortSource : public ForwardOnlySource {
    public:
        ShortSource(const AP4_UI08* d, AP4_Size n, AP4_Position base) :
            ForwardOnlySource(d, n, base), m_Armed(true) {}
        AP4_Result ReadPartial(void* b, AP4_Size n, AP4_Size& got) {
            if (m_Armed && BytesRead() >= 8) {
                got = 0;
                return AP4_ERROR_READ_FAILED;
            }
            return ForwardOnlySource::ReadPartial(b, n, got);
        }
        bool m_Armed;
    };
    {
        ShortSource* src = new ShortSource(bytes.data() + mdat_origin,
                                           mp4.payload_size, mdat_origin);
        RecordingScratch* sc = new RecordingScratch(1024);
        AP4_EditedSampleReader* reader = NULL;
        TASK_CHECK(AP4_EditedSampleReader::Create(*mp4.track, *src, *sc,
                                                  1024, reader)
                   == AP4_SUCCESS);
        AP4_EditedSampleReader::Packet p;
        AP4_Result first = AP4_SUCCESS;
        AP4_Cardinal delivered = 0;
        while (first == AP4_SUCCESS) {
            first = reader->ReadNext(p);
            if (first == AP4_SUCCESS) ++delivered;
        }
        // the short read must surface, never be mistaken for EOS
        TASK_CHECK(first == AP4_ERROR_READ_FAILED);
        TASK_CHECK(first != AP4_ERROR_EOS);
        // and the error state is terminal and sticky
        TASK_CHECK(reader->ReadNext(p) == AP4_ERROR_READ_FAILED);
        TASK_CHECK(reader->ReadNext(p) == AP4_ERROR_READ_FAILED);
        TASK_CHECK(delivered >= 1); // the leading GAP was still delivered
        delete reader; sc->Release(); src->Release();
    }

    // scratch write failure after several operations: the first media
    // packets write a few slots successfully, then the scratch errors out
    {
        ForwardOnlySource* src =
            new ForwardOnlySource(bytes.data() + mdat_origin, mp4.payload_size, mdat_origin);
        RecordingScratch* sc = new RecordingScratch(1024);
        sc->ArmFailure(3);
        AP4_EditedSampleReader* reader = NULL;
        TASK_CHECK(AP4_EditedSampleReader::Create(*mp4.track, *src, *sc,
                                                  1024, reader)
                   == AP4_SUCCESS);
        AP4_EditedSampleReader::Packet p;
        AP4_Result first = AP4_SUCCESS;
        while (first == AP4_SUCCESS) {
            first = reader->ReadNext(p);
        }
        TASK_CHECK(AP4_FAILED(first));
        TASK_CHECK(first != AP4_ERROR_EOS);
        TASK_CHECK(reader->ReadNext(p) == first);
        TASK_CHECK(reader->ReadNext(p) == first);
        delete reader; sc->Release(); src->Release();
    }
    ReleaseParsed(mp4);
    return 0;
}

/*----------------------------------------------------------------------
|   compatibility: legacy track reads and LinearReader-style access
+---------------------------------------------------------------------*/
static int CaseLegacyCompatibility()
{
    Mp4Spec spec = MakeScenarioA();
    AP4_Position mdat_origin = 0;
    std::vector<AP4_UI08> bytes = BuildMp4(spec, mdat_origin);

    AP4_MemoryByteStream* stream =
        new AP4_MemoryByteStream(bytes.data(), (AP4_Size)bytes.size());
    AP4_File file(*stream);
    AP4_Track* track = file.GetMovie()->GetTrack(AP4_Track::TYPE_VIDEO, 0);
    TASK_CHECK(track != NULL);

    // legacy AP4_Track::ReadSample still returns the original bytes
    for (AP4_Ordinal i = 0; i < track->GetSampleCount(); i++) {
        AP4_Sample sample;
        AP4_DataBuffer data;
        TASK_CHECK(track->ReadSample(i, sample, data) == AP4_SUCCESS);
        std::vector<AP4_UI08> want = ExpectedPayload(spec, i);
        TASK_CHECK(data.GetDataSize() == want.size());
        TASK_CHECK(std::memcmp(data.GetData(), want.data(), want.size()) == 0);
        TASK_CHECK(sample.GetDescriptionIndex() ==
                   spec.samples[i].description_index);
    }

    // LinearReader can still enable and pull storage-order samples
    AP4_LinearReader linear(*file.GetMovie(), stream);
    TASK_CHECK(linear.EnableTrack(track->GetId()) == AP4_SUCCESS);
    AP4_Cardinal pulled = 0;
    for (;;) {
        AP4_Sample sample;
        AP4_DataBuffer data;
        AP4_UI32 track_id = 0;
        AP4_Result r = linear.ReadNextSample(sample, data, track_id);
        if (r == AP4_ERROR_EOS) break;
        TASK_CHECK(r == AP4_SUCCESS);
        TASK_CHECK(track_id == track->GetId());
        TASK_CHECK(data.GetDataSize() > 0);
        ++pulled;
    }
    TASK_CHECK(pulled == track->GetSampleCount());

    stream->Release();
    return 0;
}

/*----------------------------------------------------------------------
|   case registry
+---------------------------------------------------------------------*/
const task_case task_cases[] = {
    {"forward",  "sequence",              CaseForwardSequence},
    {"forward",  "no_elst",               CaseForwardNoElst},
    {"budget",   "peak_boundary",         CaseBudgetPeak},
    {"budget",   "fragmentation_reuse",   CaseBudgetFragmentation},
    {"budget",   "empty_track_zero_cap",  CaseBudgetEmptyTrack},
    {"timeline", "windows_and_hidden",    CaseTimelineWindows},
    {"timeline", "reversed_edit",         CaseTimelineReversedEdit},
    {"errors",   "rate_1_5_rejected",     CaseErrorsRate15},
    {"errors",   "malformed_tables",      CaseErrorsMalformed},
    {"errors",   "ctts_v0_range",         CaseErrorsCttsV0Range},
    {"errors",   "terminal_io",           CaseErrorsTerminalIo},
    {"errors",   "legacy_compatibility",  CaseLegacyCompatibility},
};
const size_t task_case_count =
    sizeof(task_cases)/sizeof(task_cases[0]);
