// Regression cases for AP4_EditedSampleReader.
//
// The MP4 files used below are assembled by hand as a tiny closed-GOP video
// track (moov followed by a single mdat at the end of the file), then parsed
// back with the stock Bento4 atom machinery.  A forward-only source stream
// (which rejects Seek) and an address-tracking scratch stream exercise the
// reader exactly as the fast-start preview use case would.

#include "Ap4.h"
#include "Ap4EditedSampleReader.h"
#include "Ap4SampleSpool.h"
#include "Ap4AtomSampleTable.h"
#include "check.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>
#include <vector>

// ---------------------------------------------------------------------------
// byte helpers
// ---------------------------------------------------------------------------
typedef std::vector<unsigned char> Bytes;

static void Put8(Bytes& b, unsigned v)  { b.push_back((unsigned char)(v & 0xFF)); }
static void Put16(Bytes& b, unsigned v) { Put8(b, v>>8); Put8(b, v); }
static void Put24(Bytes& b, unsigned v) { Put8(b, v>>16); Put8(b, v>>8); Put8(b, v); }
static void Put32(Bytes& b, unsigned long v) {
    Put8(b, (unsigned)(v>>24)); Put8(b, (unsigned)(v>>16));
    Put8(b, (unsigned)(v>>8));  Put8(b, (unsigned)v);
}
static void Put64(Bytes& b, unsigned long long v) {
    Put32(b, (unsigned long)(v>>32)); Put32(b, (unsigned long)v);
}
static void PutStr(Bytes& b, const char* s) {
    for (int i=0; i<4; i++) Put8(b, s[i] ? (unsigned char)s[i] : 0);
}
static void PutBytes(Bytes& b, const void* p, size_t n) {
    const unsigned char* q = (const unsigned char*)p;
    b.insert(b.end(), q, q+n);
}

static Bytes Box(const char* type, const Bytes& payload) {
    Bytes b;
    Put32(b, (unsigned long)(8+payload.size()));
    PutStr(b, type);
    b.insert(b.end(), payload.begin(), payload.end());
    return b;
}

static Bytes FullBox(const char* type, unsigned version, unsigned flags, const Bytes& payload) {
    Bytes body;
    Put8(body, version);
    Put24(body, flags);
    body.insert(body.end(), payload.begin(), payload.end());
    return Box(type, body);
}

static Bytes Concat(const Bytes& a, const Bytes& b) {
    Bytes r = a;
    r.insert(r.end(), b.begin(), b.end());
    return r;
}

// ---------------------------------------------------------------------------
// test streams
// ---------------------------------------------------------------------------
class ForwardSource : public AP4_ByteStream {
public:
    ForwardSource(const Bytes& data) :
        m_Data(data), m_Position(0), m_Seeks(0), m_References(1) {}

    AP4_Result ReadPartial(void* buffer, AP4_Size bytes_to_read, AP4_Size& bytes_read) {
        bytes_read = 0;
        if (m_Position >= m_Data.size()) return AP4_ERROR_EOS;
        size_t available = m_Data.size()-m_Position;
        size_t chunk = available < bytes_to_read ? available : bytes_to_read;
        std::memcpy(buffer, &m_Data[m_Position], chunk);
        m_Position += chunk;
        bytes_read = (AP4_Size)chunk;
        return AP4_SUCCESS;
    }
    AP4_Result WritePartial(const void*, AP4_Size, AP4_Size& bytes_written) {
        bytes_written = 0;
        return AP4_ERROR_NOT_SUPPORTED;
    }
    AP4_Result Seek(AP4_Position) { ++m_Seeks; return AP4_ERROR_NOT_SUPPORTED; }
    AP4_Result Tell(AP4_Position& position) { position = m_Position; return AP4_SUCCESS; }
    AP4_Result GetSize(AP4_LargeSize& size) { size = m_Data.size(); return AP4_SUCCESS; }
    void AddReference() { ++m_References; }
    void Release() { if (--m_References == 0) delete this; }

    AP4_Position GetPosition() const { return m_Position; }
    unsigned GetSeeks() const { return m_Seeks; }
    const Bytes& GetData() const { return m_Data; }

    // call before releasing
    unsigned Seeks() const { return m_Seeks; }

private:
    Bytes           m_Data;
    AP4_Position    m_Position;
    unsigned        m_Seeks;
    unsigned        m_References;
};

class TrackingScratch : public AP4_ByteStream {
public:
    TrackingScratch(AP4_UI64 capacity) :
        m_Capacity(capacity), m_Position(0), m_References(1), m_Violation(false) {}
    ~TrackingScratch() {}

    AP4_Result ReadPartial(void* buffer, AP4_Size bytes_to_read, AP4_Size& bytes_read) {
        bytes_read = 0;
        if (m_Position > m_Data.size()) { m_Violation = true; return AP4_ERROR_READ_FAILED; }
        size_t available = m_Data.size()-(size_t)m_Position;
        size_t chunk = available < bytes_to_read ? available : bytes_to_read;
        if (chunk) std::memcpy(buffer, &m_Data[(size_t)m_Position], chunk);
        m_Position += chunk;
        bytes_read = (AP4_Size)chunk;
        if (chunk == 0) return bytes_to_read ? AP4_ERROR_EOS : AP4_SUCCESS;
        return AP4_SUCCESS;
    }
    AP4_Result WritePartial(const void* buffer, AP4_Size bytes_to_write, AP4_Size& bytes_written) {
        bytes_written = 0;
        if (m_Position+bytes_to_write > m_Capacity) {
            m_Violation = true;
            return AP4_ERROR_OUT_OF_RANGE;
        }
        if (m_Position+bytes_to_write > m_Data.size()) {
            m_Data.resize((size_t)(m_Position+bytes_to_write));
        }
        std::memcpy(&m_Data[(size_t)m_Position], buffer, bytes_to_write);
        m_Position += bytes_to_write;
        bytes_written = bytes_to_write;
        return AP4_SUCCESS;
    }
    AP4_Result Seek(AP4_Position position) {
        if (position > m_Capacity) { m_Violation = true; return AP4_ERROR_OUT_OF_RANGE; }
        m_Position = position;
        return AP4_SUCCESS;
    }
    AP4_Result Tell(AP4_Position& position) { position = m_Position; return AP4_SUCCESS; }
    AP4_Result GetSize(AP4_LargeSize& size) { size = m_Data.size(); return AP4_SUCCESS; }
    void AddReference() { ++m_References; }
    void Release() { if (--m_References == 0) delete this; }

    bool   Violated() const { return m_Violation; }
    AP4_UI64 Capacity() const { return m_Capacity; }
    size_t Size() const { return m_Data.size(); }

private:
    AP4_UI64        m_Capacity;
    Bytes           m_Data;
    AP4_Position    m_Position;
    unsigned        m_References;
    bool            m_Violation;
};

// ---------------------------------------------------------------------------
// synthetic MP4 description
// ---------------------------------------------------------------------------
struct TestSample {
    int             dts_units;   // in media time scale
    unsigned        duration;
    int             cts_offset;  // signed composition offset
    bool            sync;
    unsigned        size;
    unsigned        desc;        // 0-based sample description index
    unsigned        chunk;       // chunk index (0-based)
    unsigned        chunk_pos;   // position inside the chunk (informational)
    unsigned char   fill;
};

struct EditSpec {
    unsigned long long segment_duration; // movie time scale
    long long          media_time;
    unsigned short     rate;
    unsigned short     rate_fraction;
};

struct MovieSpec {
    unsigned          media_timescale;
    unsigned          movie_timescale;
    std::vector<TestSample> samples;
    std::vector<EditSpec>   edits;         // empty => no elst
    unsigned          descriptor_count;    // number of sample descriptions
    bool              write_elst;          // whether to emit edts/elst
    int               ctts_version;        // -1 = no ctts, 0/1 otherwise
    bool              force_ctts;          // emit ctts even with zero offsets
    // permutations: chunk order is determined by the order in `chunks`
    std::vector<unsigned> chunk_order;     // list of physical chunk slots
};

// Chunk addressing is intentionally non-monotonic in the sample table below:
// chunk_offsets[i] gives the byte offset of chunk i inside the mdat payload,
// and the sample order may point at chunks in any order.
struct BuiltMovie {
    Bytes   file;
    Bytes   mdat_payload;
    std::vector<unsigned> chunk_offsets;   // relative to mdat payload start
    unsigned mdat_offset;                  // absolute file offset of payload
    unsigned sample_count;
};

static BuiltMovie BuildMovie(const MovieSpec& spec)
{
    BuiltMovie out;
    unsigned sample_count = (unsigned)spec.samples.size();
    out.sample_count = sample_count;

    // ---- lay out chunks in physical order ----
    // group samples by chunk index, preserving sample order within a chunk
    std::map<unsigned, std::vector<unsigned> > chunks;
    for (unsigned i=0; i<sample_count; i++) {
        chunks[spec.samples[i].chunk].push_back(i);
    }

    // assign each chunk a physical slot following chunk_order (or natural order)
    std::vector<unsigned> chunk_ids;
    for (std::map<unsigned, std::vector<unsigned> >::iterator it=chunks.begin();
         it != chunks.end(); ++it) {
        chunk_ids.push_back(it->first);
    }
    std::vector<unsigned> physical = chunk_ids;
    if (!spec.chunk_order.empty()) physical = spec.chunk_order;

    // build payload
    Bytes payload;
    std::map<unsigned, unsigned> chunk_offset_in_payload;
    unsigned sample_cursor = 0;
    // For each physical slot, write the bytes of the samples that belong to
    // the chunk that occupies that slot.
    for (size_t slot=0; slot<physical.size(); slot++) {
        unsigned cid = physical[slot];
        std::vector<unsigned>& members = chunks[cid];
        chunk_offset_in_payload[cid] = (unsigned)payload.size();
        for (size_t k=0; k<members.size(); k++) {
            const TestSample& s = spec.samples[members[k]];
            for (unsigned b=0; b<s.size; b++) {
                payload.push_back((unsigned char)(s.fill+b));
            }
            sample_cursor++;
        }
    }
    (void)sample_cursor;
    out.mdat_payload = payload;

    // ---- ftyp ----
    Bytes ftyp_payload;
    PutStr(ftyp_payload, "isom");
    Put32(ftyp_payload, 0x200);
    PutStr(ftyp_payload, "isom");
    Bytes ftyp = Box("ftyp", ftyp_payload);

    // ---- moov ----
    Bytes mvhd_payload;
    Put32(mvhd_payload, 0);            // creation
    Put32(mvhd_payload, 0);            // modification
    Put32(mvhd_payload, spec.movie_timescale);
    Put32(mvhd_payload, 100000);       // duration (ignored by the reader)
    Put32(mvhd_payload, 0x00010000);   // rate
    Put16(mvhd_payload, 0x0100);       // volume
    for (int i=0; i<10; i++) Put8(mvhd_payload, 0);
    for (int i=0; i<9; i++) Put32(mvhd_payload, i==0||i==4 ? 0x00010000 : (i==8?0x40000000:0));
    for (int i=0; i<24; i++) Put8(mvhd_payload, 0);
    Put32(mvhd_payload, 2);            // next track id
    Bytes mvhd = FullBox("mvhd", 0, 0, mvhd_payload);

    // tkhd
    Bytes tkhd_payload;
    Put32(tkhd_payload, 0);
    Put32(tkhd_payload, 0);
    Put32(tkhd_payload, 1);            // track id
    Put32(tkhd_payload, 0);
    Put32(tkhd_payload, 100000);       // duration
    Put32(tkhd_payload, 0);            // reserved
    Put32(tkhd_payload, 0);            // reserved
    Put16(tkhd_payload, 0);            // layer
    Put16(tkhd_payload, 0);            // alternate group
    Put16(tkhd_payload, 0);            // volume
    Put16(tkhd_payload, 0);            // reserved
    for (int i=0; i<9; i++) Put32(tkhd_payload, i==0||i==4 ? 0x00010000 : (i==8?0x40000000:0));
    Put32(tkhd_payload, 320<<16);      // width
    Put32(tkhd_payload, 240<<16);      // height
    Bytes tkhd = FullBox("tkhd", 0, 0x000007, tkhd_payload);

    // edts/elst
    Bytes edts;
    if (spec.write_elst) {
        Bytes elst_payload;
        Put32(elst_payload, (unsigned long)spec.edits.size());
        for (size_t i=0; i<spec.edits.size(); i++) {
            Put32(elst_payload, (unsigned long)spec.edits[i].segment_duration);
            Put32(elst_payload, (unsigned long)(unsigned int)spec.edits[i].media_time);
            Put16(elst_payload, spec.edits[i].rate);
            Put16(elst_payload, spec.edits[i].rate_fraction);
        }
        // version 1 if any segment duration exceeds 32 bits
        Bytes elst = FullBox("elst", 0, 0, elst_payload);
        edts = Box("edts", elst);
    }

    // mdhd
    Bytes mdhd_payload;
    Put32(mdhd_payload, 0);
    Put32(mdhd_payload, 0);
    Put32(mdhd_payload, spec.media_timescale);
    Put32(mdhd_payload, 100000);       // media duration
    Put16(mdhd_payload, 0x55C4);       // language "und"
    Put16(mdhd_payload, 0);
    Bytes mdhd = FullBox("mdhd", 0, 0, mdhd_payload);

    // hdlr
    Bytes hdlr_payload;
    Put32(hdlr_payload, 0);
    PutStr(hdlr_payload, "vide");
    Put32(hdlr_payload, 0);
    Put32(hdlr_payload, 0);
    Put32(hdlr_payload, 0);
    PutBytes(hdlr_payload, "VideoHandler", 13);
    Put8(hdlr_payload, 0);
    Bytes hdlr = FullBox("hdlr", 0, 0, hdlr_payload);

    // vmhd
    Bytes vmhd_payload;
    Put16(vmhd_payload, 0);
    Put16(vmhd_payload, 0); Put16(vmhd_payload, 0); Put16(vmhd_payload, 0);
    Bytes vmhd = FullBox("vmhd", 0, 1, vmhd_payload);

    // dinf/dref/url
    Bytes url_payload;
    Bytes url = FullBox("url ", 0, 1, url_payload);
    Bytes dref_payload;
    Put32(dref_payload, 1);
    dref_payload.insert(dref_payload.end(), url.begin(), url.end());
    Bytes dref = FullBox("dref", 0, 0, dref_payload);
    Bytes dinf = Box("dinf", dref);

    // stsd with one or more unknown visual entries
    Bytes stsd_entries;
    unsigned desc_count = spec.descriptor_count ? spec.descriptor_count : 1;
    for (unsigned d=0; d<desc_count; d++) {
        Bytes entry;
        Put32(entry, 0);                  // size placeholder
        char fourcc[5] = { 't', 's', 't', (char)('0'+d), 0 };
        if (d > 9) fourcc[3] = 'x';
        PutStr(entry, fourcc);
        for (int i=0; i<6; i++) Put8(entry, 0);   // reserved
        Put16(entry, 1);                          // data reference index
        Put16(entry, 0); Put16(entry, 0);
        for (int i=0; i<12; i++) Put8(entry, 0);
        Put16(entry, 320);
        Put16(entry, 240);
        Put32(entry, 0x00480000);
        Put32(entry, 0x00480000);
        Put32(entry, 0);
        Put16(entry, 1);
        for (int i=0; i<32; i++) Put8(entry, 0);
        Put16(entry, 24);
        Put16(entry, 0xFFFF);
        Bytes sized;
        Put32(sized, (unsigned long)entry.size());
        sized.insert(sized.end(), entry.begin()+4, entry.end());
        stsd_entries.insert(stsd_entries.end(), sized.begin(), sized.end());
    }
    Bytes stsd_body;
    Put32(stsd_body, desc_count);
    stsd_body.insert(stsd_body.end(), stsd_entries.begin(), stsd_entries.end());
    Bytes stsd = FullBox("stsd", 0, 0, stsd_body);

    // stts
    Bytes stts_body;
    // one entry per sample to keep it simple (variable durations allowed)
    Put32(stts_body, sample_count);
    for (unsigned i=0; i<sample_count; i++) {
        Put32(stts_body, 1);
        Put32(stts_body, spec.samples[i].duration);
    }
    Bytes stts = FullBox("stts", 0, 0, stts_body);

    // ctts
    Bytes ctts;
    if (spec.ctts_version >= 0) {
        Bytes ctts_body;
        Put32(ctts_body, sample_count);
        for (unsigned i=0; i<sample_count; i++) {
            Put32(ctts_body, 1);
            Put32(ctts_body, (unsigned long)(unsigned int)spec.samples[i].cts_offset);
        }
        ctts = FullBox("ctts", spec.ctts_version, 0, ctts_body);
    }

    // stss (only if not all samples are sync)
    bool all_sync = true;
    for (unsigned i=0; i<sample_count; i++) if (!spec.samples[i].sync) all_sync = false;
    Bytes stss;
    if (!all_sync) {
        Bytes stss_body;
        std::vector<unsigned> sync_samples;
        for (unsigned i=0; i<sample_count; i++) {
            if (spec.samples[i].sync) sync_samples.push_back(i+1);
        }
        Put32(stss_body, (unsigned long)sync_samples.size());
        for (size_t i=0; i<sync_samples.size(); i++) Put32(stss_body, sync_samples[i]);
        stss = FullBox("stss", 0, 0, stss_body);
    }

    // stsc: one entry per chunk; chunk samples per chunk derived from the map
    Bytes stsc_body;
    Put32(stsc_body, (unsigned long)chunk_ids.size());
    unsigned chunk_number = 1;
    for (size_t i=0; i<chunk_ids.size(); i++) {
        unsigned cid = chunk_ids[i];
        unsigned first_sample = 0;
        // first sample index (1-based) of this chunk
        for (std::map<unsigned, std::vector<unsigned> >::iterator it=chunks.begin();
             it != chunks.end(); ++it) {
            if (it->first < cid) first_sample += (unsigned)it->second.size();
        }
        (void)first_sample;
        // the sample description index is 1-based and follows the first
        // member sample of the chunk
        AP4_Ordinal desc_index = chunks[cid].empty() ?
            1 : spec.samples[chunks[cid][0]].desc+1;
        Put32(stsc_body, chunk_number);
        Put32(stsc_body, (unsigned long)chunks[cid].size());
        Put32(stsc_body, desc_index);
        chunk_number++;
    }
    Bytes stsc = FullBox("stsc", 0, 0, stsc_body);

    // stsz
    Bytes stsz_body;
    Put32(stsz_body, 0);
    Put32(stsz_body, sample_count);
    for (unsigned i=0; i<sample_count; i++) Put32(stsz_body, spec.samples[i].size);
    Bytes stsz = FullBox("stsz", 0, 0, stsz_body);

    // stco (absolute offsets; patched later once the moov size is known)
    Bytes stco_placeholder;
    for (size_t i=0; i<chunk_ids.size(); i++) Put32(stco_placeholder, 0);
    Bytes stco_body;
    Put32(stco_body, (unsigned long)chunk_ids.size());
    stco_body.insert(stco_body.end(), stco_placeholder.begin(), stco_placeholder.end());
    Bytes stco = FullBox("stco", 0, 0, stco_body);

    Bytes stbl = Concat(Concat(Concat(Concat(Concat(Concat(stsd, stts), ctts), stss), stsc), stsz), stco);
    Bytes minf = Concat(Concat(vmhd, dinf), Box("stbl", stbl));
    Bytes mdia = Concat(Concat(mdhd, hdlr), Box("minf", minf));
    Bytes trak = Box("trak", Concat(Concat(tkhd, edts), Box("mdia", mdia)));
    Bytes moov = Box("moov", Concat(mvhd, trak));

    // assemble the file: ftyp + moov + mdat
    unsigned mdat_header = 8;
    unsigned mdat_offset = (unsigned)(ftyp.size()+moov.size()+mdat_header);
    out.mdat_offset = mdat_offset;

    // patch the stco offsets now that we know the mdat payload position
    // stco is the last child of stbl, which is the last child of minf
    size_t stco_payload_pos = 0;
    {
        // find the "stco" fourcc in the moov bytes (last occurrence)
        for (size_t i=0; i+4<=moov.size(); i++) {
            if (moov[i]=='s'&&moov[i+1]=='t'&&moov[i+2]=='c'&&moov[i+3]=='o') {
                stco_payload_pos = i+4;   // after the fourcc
            }
        }
    }
    // patch: version/flags (4), entry count (4), then offsets
    AP4_UI32 base = (AP4_UI32)(mdat_offset);
    for (size_t i=0; i<chunk_ids.size(); i++) {
        unsigned cid = chunk_ids[i];
        AP4_UI32 off = base+chunk_offset_in_payload[cid];
        size_t p = stco_payload_pos+8+i*4;
        moov[p+0] = (unsigned char)((off>>24)&0xFF);
        moov[p+1] = (unsigned char)((off>>16)&0xFF);
        moov[p+2] = (unsigned char)((off>>8)&0xFF);
        moov[p+3] = (unsigned char)(off&0xFF);
        out.chunk_offsets.push_back(off);
    }

    Bytes mdat;
    Put32(mdat, (unsigned long)(8+payload.size()));
    PutStr(mdat, "mdat");
    mdat.insert(mdat.end(), payload.begin(), payload.end());

    out.file = Concat(Concat(ftyp, moov), mdat);
    return out;
}

// decode a built movie with the stock library; returns the video track, and
// an owned AP4_File.  Stream is intentionally a memory stream for decoding.
struct DecodedMovie {
    AP4_File*     file;
    AP4_Movie*    movie;
    AP4_Track*    track;
    AP4_ByteStream* stream;
    DecodedMovie() : file(NULL), movie(NULL), track(NULL), stream(NULL) {}
};

static bool DecodeMovie(const Bytes& data, DecodedMovie& decoded)
{
    decoded.stream = new AP4_MemoryByteStream(&data[0], (AP4_Size)data.size());
    decoded.file   = new AP4_File(*decoded.stream, false);
    decoded.movie  = decoded.file->GetMovie();
    if (!decoded.movie) return false;
    decoded.track  = decoded.movie->GetTrack((AP4_UI32)1);
    return decoded.track != NULL;
}

static void FreeDecoded(DecodedMovie& decoded)
{
    delete decoded.file;
    decoded.stream->Release();
}

// The library attaches samples to the stream used during decoding.  For the
// reader we want the source to be the forward-only stream positioned at the
// mdat payload.  We therefore decode with the memory stream, then re-point
// every sample at the forward stream.  This mirrors how a preview program
// would hand the reader a stream over an already-open pipe.
static void RepointSamples(AP4_Track* track, AP4_ByteStream& source)
{
    AP4_Cardinal count = track->GetSampleCount();
    for (AP4_Ordinal i=0; i<count; i++) {
        AP4_Sample sample;
        if (AP4_SUCCEEDED(track->GetSample(i, sample))) {
            AP4_ByteStream* old = sample.GetDataStream();
            sample.SetDataStream(source);
            if (old) old->Release();
            // note: the sample table keeps its own reference to the old stream
        }
    }
    // The atom sample table's copy of the stream is not directly mutable; we
    // instead use a re-owning approach below when a forward stream is needed.
}

// helper: build a forward source whose view starts at the mdat payload
static ForwardSource* MakeForwardAt(const BuiltMovie& movie)
{
    Bytes view;
    // the source handed to the reader is positioned at the mdat payload, but
    // still reports the absolute file size (as a real fast-start reader would)
    view = movie.file;
    ForwardSource* source = new ForwardSource(view);
    source->Seek(0); // rejected; ignore
    return source;
}

// Since ForwardSource rejects Seek, create one already positioned at the mdat
// payload by giving it a prefix and skipping through it at construction.
class PositionedForwardSource : public AP4_ByteStream {
public:
    PositionedForwardSource(const Bytes& file, AP4_Position start) :
        m_Data(file), m_Position(start), m_Seeks(0), m_References(1) {}
    AP4_Result ReadPartial(void* buffer, AP4_Size n, AP4_Size& got) {
        got = 0;
        if (m_Position >= m_Data.size()) return AP4_ERROR_EOS;
        size_t available = m_Data.size()-(size_t)m_Position;
        size_t chunk = available < n ? available : n;
        std::memcpy(buffer, &m_Data[(size_t)m_Position], chunk);
        m_Position += chunk;
        got = (AP4_Size)chunk;
        return AP4_SUCCESS;
    }
    AP4_Result WritePartial(const void*, AP4_Size, AP4_Size& got) {
        got = 0; return AP4_ERROR_NOT_SUPPORTED;
    }
    AP4_Result Seek(AP4_Position) { ++m_Seeks; return AP4_ERROR_NOT_SUPPORTED; }
    AP4_Result Tell(AP4_Position& p) { p = m_Position; return AP4_SUCCESS; }
    AP4_Result GetSize(AP4_LargeSize& s) { s = m_Data.size(); return AP4_SUCCESS; }
    void AddReference() { ++m_References; }
    void Release() { if (--m_References == 0) delete this; }
    unsigned Seeks() const { return m_Seeks; }
    AP4_Position Position() const { return m_Position; }
private:
    Bytes        m_Data;
    AP4_Position m_Position;
    unsigned     m_Seeks;
    unsigned     m_References;
};

// A source that reports the full logical size but can only deliver bytes up
// to a cut point.  This models a pipe that dies mid-stream and lets the tests
// exercise short reads without failing the factory-time range checks.
class TruncatedSource : public AP4_ByteStream {
public:
    TruncatedSource(const Bytes& file, AP4_Position start, AP4_Position cut) :
        m_Data(file), m_Position(start), m_Cut(cut), m_Seeks(0), m_References(1) {}
    AP4_Result ReadPartial(void* buffer, AP4_Size n, AP4_Size& got) {
        got = 0;
        if (m_Position >= m_Cut) return AP4_ERROR_EOS;
        size_t available = (size_t)(m_Cut-m_Position);
        size_t chunk = available < n ? available : n;
        std::memcpy(buffer, &m_Data[(size_t)m_Position], chunk);
        m_Position += chunk;
        got = (AP4_Size)chunk;
        return AP4_SUCCESS;
    }
    AP4_Result WritePartial(const void*, AP4_Size, AP4_Size& got) {
        got = 0; return AP4_ERROR_NOT_SUPPORTED;
    }
    AP4_Result Seek(AP4_Position) { ++m_Seeks; return AP4_ERROR_NOT_SUPPORTED; }
    AP4_Result Tell(AP4_Position& p) { p = m_Position; return AP4_SUCCESS; }
    AP4_Result GetSize(AP4_LargeSize& s) { s = m_Data.size(); return AP4_SUCCESS; }
    void AddReference() { ++m_References; }
    void Release() { if (--m_References == 0) delete this; }
    unsigned Seeks() const { return m_Seeks; }
    AP4_Position Position() const { return m_Position; }
private:
    Bytes        m_Data;
    AP4_Position m_Position;
    AP4_Position m_Cut;
    unsigned     m_Seeks;
    unsigned     m_References;
};

// ---------------------------------------------------------------------------
// spec constructors
// ---------------------------------------------------------------------------
static MovieSpec MakeBasicSpec()
{
    MovieSpec spec;
    spec.media_timescale  = 30000;
    spec.movie_timescale  = 1000;
    spec.descriptor_count = 1;
    spec.write_elst       = false;
    spec.ctts_version     = 1;
    spec.force_ctts       = true;
    // 6 samples, closed GOP: sample 0 sync, samples 1..5 non-sync.
    // Decoding order 0..5 with B frames; the signed composition offsets
    // yield the disjoint presentation intervals
    //   s0 [0,3000) s2 [3000,6000) s1 [6000,9000)
    //   s4 [9000,12000) s3 [12000,15000) s5 [15000,18000)
    int dts[]     = {0, 3000, 6000, 9000, 12000, 15000};
    unsigned dur[]= {3000, 3000, 3000, 3000, 3000, 3000};
    int delta[]   = {0, 3000, -3000, 3000, -3000, 0};
    bool sync[]   = {true, false, false, false, false, false};
    unsigned sz[] = {11, 7, 13, 5, 9, 17};
    unsigned chunk[] = {0, 1, 2, 3, 4, 5};
    for (int i=0; i<6; i++) {
        TestSample s;
        s.dts_units = dts[i];
        s.duration  = dur[i];
        s.cts_offset= delta[i];
        s.sync      = sync[i];
        s.size      = sz[i];
        s.desc      = 0;
        s.chunk     = chunk[i];
        s.chunk_pos = 0;
        s.fill      = (unsigned char)(0x10+i);
        spec.samples.push_back(s);
    }
    return spec;
}

static void AddChunkPermutation(MovieSpec& spec, const unsigned* order, unsigned n)
{
    spec.chunk_order.assign(order, order+n);
}

// count MEDIA/GAP packets and check the full sequence
struct ExpectedPacket {
    bool        gap;
    AP4_UI32    edit;
    AP4_Ordinal sample;
    AP4_UI64    dts;
    AP4_SI64    cts;
    AP4_UI32    duration;
    AP4_UI64    begin;
    AP4_UI64    length;
    Bytes       payload;
};

struct TestState {
    std::vector<ExpectedPacket> expected;
    std::vector<unsigned>       spool_peaks;
};

// Read everything from a prepared reader, verifying against expectations.
static bool DrainAndCheck(AP4_EditedSampleReader* reader,
                          const std::vector<ExpectedPacket>& expected,
                          AP4_UI64* observed_peak)
{
    AP4_EditedSampleReader::Packet packet;
    size_t i = 0;
    while (true) {
        AP4_Result result = reader->ReadNext(packet);
        if (result == AP4_ERROR_EOS) break;
        if (result != AP4_SUCCESS) return false;
        if (i >= expected.size()) return false;
        const ExpectedPacket& e = expected[i];
        if (packet.kind == AP4_EditedSampleReader::GAP) {
            if (!e.gap) return false;
            if (packet.source_sample_index != AP4_Ordinal(-1)) return false;
            if (packet.payload.GetDataSize() != 0) return false;
        } else {
            if (e.gap) return false;
            if (packet.source_sample_index != e.sample) return false;
            if (packet.dts != e.dts) return false;
            if (packet.cts != e.cts) return false;
            if (packet.duration != e.duration) return false;
            if (packet.payload.GetDataSize() != e.payload.size()) return false;
            if (!e.payload.empty() &&
                std::memcmp(packet.payload.GetData(), &e.payload[0], e.payload.size()) != 0) {
                return false;
            }
        }
        if (packet.edit_index != e.edit) return false;
        if (packet.movie_begin != e.begin) return false;
        if (packet.movie_duration != e.length) return false;
        ++i;
    }
    if (i != expected.size()) return false;
    if (observed_peak) *observed_peak = reader->GetRequiredSpoolBytes();
    return true;
}

// Independently compute the expected sequence.  This duplicates the reader's
// specification on purpose: tests must not trust the implementation.
static bool ComputeExpected(const MovieSpec& spec,
                            AP4_Track* track,
                            std::vector<ExpectedPacket>& expected,
                            AP4_UI64& peak)
{
    AP4_UI32 media_ts = track->GetMediaTimeScale();
    AP4_UI32 movie_ts = track->GetMovieTimeScale();
    AP4_UI64 g = 1;
    {
        AP4_UI64 a = media_ts, b = movie_ts;
        while (b) { AP4_UI64 t = a%b; a = b; b = t; }
        g = a;
    }
    AP4_UI64 lcm = (AP4_UI64)(media_ts/g)*movie_ts;
    AP4_UI64 m2c = lcm/media_ts;
    AP4_UI64 mv2c = lcm/movie_ts;

    unsigned n = (unsigned)spec.samples.size();
    std::vector<AP4_UI64> fs(n), fe(n), dts(n), cts(n);
    std::vector<AP4_UI32> dur(n);
    std::vector<AP4_UI08> sync(n);
    for (unsigned i=0; i<n; i++) {
        // sample CTs as the reader defines it: ctts v0 unsigned, v1 signed
        AP4_SI64 delta = (AP4_SI64)spec.samples[i].cts_offset;
        AP4_UI64 d = (AP4_UI64)spec.samples[i].dts_units;
        AP4_UI64 c;
        // v1 offsets are signed; v0 offsets are unsigned
        if (spec.ctts_version == 1) {
            c = delta >= 0 ? d+(AP4_UI64)delta : d-(AP4_UI64)(-delta);
        } else {
            c = d+(AP4_UI64)(AP4_UI32)delta;
        }
        dts[i] = d;
        cts[i] = c;
        dur[i] = spec.samples[i].duration;
        fs[i]  = c*m2c;
        fe[i]  = fs[i]+(AP4_UI64)dur[i]*m2c;
        sync[i]= spec.samples[i].sync ? 1 : 0;
    }

    struct E { bool empty; AP4_UI64 mstart, mlen, sstart, slen; AP4_UI32 index; };
    std::vector<E> edits;
    if (spec.write_elst) {
        AP4_UI64 cursor = 0;
        for (size_t i=0; i<spec.edits.size(); i++) {
            E e;
            e.index  = (AP4_UI32)i;
            e.empty  = (spec.edits[i].media_time == -1);
            e.mstart = cursor;
            e.mlen   = (AP4_UI64)spec.edits[i].segment_duration*mv2c;
            e.sstart = 0;
            e.slen   = 0;
            if (!e.empty) {
                e.sstart = (AP4_UI64)spec.edits[i].media_time*m2c;
                e.slen   = e.mlen;
            }
            cursor += e.mlen;
            edits.push_back(e);
        }
    } else {
        // no edit list: a non-empty track plays in full, an empty one is silent
        if (n != 0) {
            AP4_UI64 media_end = 0;
            for (unsigned i=0; i<n; i++) if (fe[i] > media_end) media_end = fe[i];
            E e;
            e.index  = 0;
            e.empty  = false;
            e.mstart = 0;
            e.mlen   = media_end;
            e.sstart = 0;
            e.slen   = media_end;
            edits.push_back(e);
        }
    }

    expected.clear();
    for (size_t ei=0; ei<edits.size(); ei++) {
        E& e = edits[ei];
        if (e.empty) {
            ExpectedPacket p;
            p.gap    = true;
            p.edit   = e.index;
            p.sample = AP4_Ordinal(-1);
            p.dts    = 0;
            p.cts    = 0;
            p.duration = 0;
            p.begin  = e.mstart;
            p.length = e.mlen;
            expected.push_back(p);
            continue;
        }
        AP4_UI64 es = e.sstart;
        AP4_UI64 ee = e.sstart+e.slen;
        std::vector<unsigned> vis, by_start;
        for (unsigned i=0; i<n; i++) {
            if (fe[i] <= fs[i]) continue;
            if (fs[i] < ee && fe[i] > es) vis.push_back(i);
        }
        if (vis.empty()) return false;
        by_start = vis;
        std::sort(by_start.begin(), by_start.end(),
                  [&](unsigned a, unsigned b) {
                      if (fs[a] != fs[b]) return fs[a] < fs[b];
                      return a < b;
                  });
        AP4_UI64 cursor = fs[by_start[0]];
        for (size_t k=0; k<by_start.size(); k++) {
            if (k && fs[by_start[k]] < fe[by_start[k-1]]) return false;
            if (fs[by_start[k]] > cursor) return false;
            if (fe[by_start[k]] > cursor) cursor = fe[by_start[k]];
        }
        if (cursor < ee) return false;
        unsigned earliest = vis[0];
        for (size_t k=1; k<vis.size(); k++) {
            if (fs[vis[k]] < fs[earliest] || (fs[vis[k]] == fs[earliest] && vis[k] < earliest)) {
                earliest = vis[k];
            }
        }
        int si = -1;
        for (int i=(int)earliest; i>=0; i--) if (sync[i]) { si = i; break; }
        if (si < 0) return false;
        unsigned latest = vis[0];
        for (size_t k=1; k<vis.size(); k++) if (vis[k] > latest) latest = vis[k];
        std::vector<AP4_UI08> isvis(n, 0);
        for (size_t k=0; k<vis.size(); k++) isvis[vis[k]] = 1;
        for (unsigned i=(unsigned)si; i<=latest; i++) {
            ExpectedPacket p;
            p.gap = false;
            p.edit = e.index;
            p.sample = i;
            p.dts = dts[i];
            p.cts = (AP4_SI64)cts[i];
            p.duration = dur[i];
            p.begin = 0;
            p.length = 0;
            if (isvis[i]) {
                AP4_UI64 a = fs[i] < es ? es : fs[i];
                AP4_UI64 b = fe[i] > ee ? ee : fe[i];
                if (b > a) {
                    p.begin = e.mstart+(a-es);
                    p.length = b-a;
                }
            }
            const TestSample& s = spec.samples[i];
            p.payload.resize(s.size);
            for (unsigned k=0; k<s.size; k++) p.payload[k] = (unsigned char)(s.fill+k);
            expected.push_back(p);
        }
    }

    // simulate spool usage to derive the peak (same rule as the reader),
    // using the physical byte layout reported by the decoded track
    std::vector<AP4_UI32> refs(n, 0);
    for (size_t i=0; i<expected.size(); i++) {
        if (!expected[i].gap) refs[expected[i].sample]++;
    }
    std::vector<AP4_UI64> off(n), sz(n);
    {
        for (unsigned i=0; i<n; i++) {
            AP4_Sample sample;
            if (AP4_FAILED(track->GetSample(i, sample))) return false;
            off[i] = sample.GetOffset();
            sz[i]  = sample.GetSize();
        }
    }
    std::vector<AP4_UI08> spooled(n, 0);
    AP4_UI64 frontier = 0, live = 0, pk = 0;
    for (size_t i=0; i<expected.size(); i++) {
        if (expected[i].gap) continue;
        unsigned idx = expected[i].sample;
        AP4_UI64 end = off[idx]+sz[idx];
        AP4_UI64 nf  = end > frontier ? end : frontier;
        if (nf > frontier) {
            for (unsigned s=0; s<n; s++) {
                if (refs[s]==0 || spooled[s] || sz[s]==0) continue;
                if (off[s] < nf && off[s]+sz[s] > frontier) {
                    spooled[s] = 1; live += sz[s];
                }
            }
            frontier = nf;
        }
        if (live > pk) pk = live;
        if (refs[idx]) refs[idx]--;
        if (refs[idx]==0 && spooled[idx]) { spooled[idx]=0; live -= sz[idx]; }
    }
    peak = pk;
    return true;
}

// ---------------------------------------------------------------------------
// helpers to create a reader over a built movie
// ---------------------------------------------------------------------------
struct ReaderRig {
    DecodedMovie      decoded;
    PositionedForwardSource* source;
    TrackingScratch*  scratch;
    AP4_EditedSampleReader* reader;
    ReaderRig() : source(NULL), scratch(NULL), reader(NULL) {}
};

static bool CreateRig(const BuiltMovie& built,
                      AP4_UI64 capacity,
                      ReaderRig& rig)
{
    if (!DecodeMovie(built.file, rig.decoded)) return false;
    rig.source  = new PositionedForwardSource(built.file, built.mdat_offset);
    rig.scratch = new TrackingScratch(capacity);
    AP4_Result result = AP4_EditedSampleReader::Create(*rig.decoded.track,
                                                       *rig.source,
                                                       *rig.scratch,
                                                       capacity,
                                                       rig.reader);
    return result == AP4_SUCCESS && rig.reader != NULL;
}

static void DestroyRig(ReaderRig& rig)
{
    delete rig.reader;
    if (rig.scratch) rig.scratch->Release();
    if (rig.source) rig.source->Release();
    FreeDecoded(rig.decoded);
}

// ---------------------------------------------------------------------------
// forward cases
// ---------------------------------------------------------------------------
static int forward_basic()
{
    MovieSpec spec = MakeBasicSpec();
    // reverse physical chunk order: chunk 5 first, then 4, ... 0
    unsigned order[] = {5, 4, 3, 2, 1, 0};
    AddChunkPermutation(spec, order, 6);

    BuiltMovie built = BuildMovie(spec);
    ReaderRig rig;
    TASK_CHECK(DecodeMovie(built.file, rig.decoded));
    TASK_CHECK(rig.decoded.track != NULL);

    std::vector<ExpectedPacket> expected;
    AP4_UI64 peak = 0;
    TASK_CHECK(ComputeExpected(spec, rig.decoded.track, expected, peak));

    rig.source  = new PositionedForwardSource(built.file, built.mdat_offset);
    rig.scratch = new TrackingScratch(peak);
    AP4_EditedSampleReader* reader = NULL;
    AP4_Result result = AP4_EditedSampleReader::Create(*rig.decoded.track,
                                                       *rig.source,
                                                       *rig.scratch,
                                                       peak,
                                                       reader);
    TASK_CHECK(result == AP4_SUCCESS);
    TASK_CHECK(reader != NULL);
    TASK_CHECK(reader->GetRequiredSpoolBytes() == peak);
    TASK_CHECK(reader->GetTimeScale() == 30000);
    TASK_CHECK(rig.source->Seeks() == 0);
    TASK_CHECK(!rig.scratch->Violated());

    TASK_CHECK(DrainAndCheck(reader, expected, NULL));
    TASK_CHECK(rig.source->Seeks() == 0);
    TASK_CHECK(!rig.scratch->Violated());
    // repeated call after EOS
    AP4_EditedSampleReader::Packet packet;
    TASK_CHECK(reader->ReadNext(packet) == AP4_ERROR_EOS);
    TASK_CHECK(reader->ReadNext(packet) == AP4_ERROR_EOS);

    delete reader;
    rig.scratch->Release(); rig.scratch = NULL;
    rig.source->Release();  rig.source  = NULL;
    FreeDecoded(rig.decoded);

    return 0;
}

static int forward_repeated_edits()
{
    MovieSpec spec = MakeBasicSpec();
    unsigned order[] = {4, 5, 3, 1, 0, 2};
    AddChunkPermutation(spec, order, 6);
    spec.write_elst = true;

    // edit 0: media [0, 9000) -> movie segment 300ms (movie ts 1000, media 30000)
    // edit 1: same media again [0, 9000)
    // edit 2: media [3000, 9000)
    // edit 3: empty 200ms
    EditSpec e0; e0.segment_duration = 300; e0.media_time = 0;    e0.rate = 1; e0.rate_fraction = 0;
    EditSpec e1; e1.segment_duration = 300; e1.media_time = 0;    e1.rate = 1; e1.rate_fraction = 0;
    EditSpec e2; e2.segment_duration = 200; e2.media_time = 3000; e2.rate = 1; e2.rate_fraction = 0;
    EditSpec e3; e3.segment_duration = 200; e3.media_time = -1;   e3.rate = 1; e3.rate_fraction = 0;
    spec.edits.push_back(e0);
    spec.edits.push_back(e1);
    spec.edits.push_back(e2);
    spec.edits.push_back(e3);

    BuiltMovie built = BuildMovie(spec);
    ReaderRig rig;
    TASK_CHECK(DecodeMovie(built.file, rig.decoded));
    std::vector<ExpectedPacket> expected;
    AP4_UI64 peak = 0;
    TASK_CHECK(ComputeExpected(spec, rig.decoded.track, expected, peak));

    // at least one sample must appear twice across edits
    {
        std::map<unsigned,unsigned> count;
        for (size_t i=0; i<expected.size(); i++) if (!expected[i].gap) count[expected[i].sample]++;
        bool repeated = false;
        for (std::map<unsigned,unsigned>::iterator it=count.begin(); it!=count.end(); ++it) {
            if (it->second > 1) repeated = true;
        }
        TASK_CHECK(repeated);
    }

    rig.source  = new PositionedForwardSource(built.file, built.mdat_offset);
    rig.scratch = new TrackingScratch(peak);
    AP4_Result result = AP4_EditedSampleReader::Create(*rig.decoded.track,
                                                       *rig.source,
                                                       *rig.scratch,
                                                       peak,
                                                       rig.reader);
    TASK_CHECK(result == AP4_SUCCESS);
    TASK_CHECK(DrainAndCheck(rig.reader, expected, NULL));
    TASK_CHECK(rig.source->Seeks() == 0);
    TASK_CHECK(!rig.scratch->Violated());
    DestroyRig(rig);
    return 0;
}

// Write the preview input used by the EditedPreview example: a closed-GOP
// track with B frames, reversed physical chunks, a repeated edit and an empty
// edit.  This is regenerated by every forward run of the regression suite.
static int forward_preview_input()
{
    MovieSpec spec = MakeBasicSpec();
    unsigned order[] = {5, 4, 3, 2, 1, 0};
    AddChunkPermutation(spec, order, 6);
    spec.write_elst = true;
    EditSpec e0; e0.segment_duration = 200; e0.media_time = 0;    e0.rate = 1; e0.rate_fraction = 0;
    EditSpec e1; e1.segment_duration = 100; e1.media_time = -1;   e1.rate = 1; e1.rate_fraction = 0;
    EditSpec e2; e2.segment_duration = 200; e2.media_time = 3000; e2.rate = 1; e2.rate_fraction = 0;
    spec.edits.push_back(e0);
    spec.edits.push_back(e1);
    spec.edits.push_back(e2);

    BuiltMovie built = BuildMovie(spec);
    FILE* f = fopen(".task-build/preview-input.mp4", "wb");
    TASK_CHECK(f != NULL);
    if (f) {
        size_t wrote = fwrite(&built.file[0], 1, built.file.size(), f);
        fclose(f);
        TASK_CHECK(wrote == built.file.size());
    }

    // sanity: the written file decodes and the reader can plan it
    ReaderRig rig;
    TASK_CHECK(DecodeMovie(built.file, rig.decoded));
    std::vector<ExpectedPacket> expected;
    AP4_UI64 peak = 0;
    TASK_CHECK(ComputeExpected(spec, rig.decoded.track, expected, peak));
    bool has_gap = false;
    for (size_t i=0; i<expected.size(); i++) if (expected[i].gap) has_gap = true;
    TASK_CHECK(has_gap);

    rig.source  = new PositionedForwardSource(built.file, built.mdat_offset);
    rig.scratch = new TrackingScratch(peak ? peak : 1);
    AP4_Result result = AP4_EditedSampleReader::Create(*rig.decoded.track,
                                                       *rig.source,
                                                       *rig.scratch,
                                                       peak ? peak : 1,
                                                       rig.reader);
    TASK_CHECK(result == AP4_SUCCESS);
    TASK_CHECK(DrainAndCheck(rig.reader, expected, NULL));
    DestroyRig(rig);
    return 0;
}

static int forward_description_switch()
{
    MovieSpec spec = MakeBasicSpec();
    spec.descriptor_count = 2;
    // alternate sample descriptions
    for (size_t i=0; i<spec.samples.size(); i++) {
        spec.samples[i].desc = (AP4_Ordinal)(i % 2);
    }
    BuiltMovie built = BuildMovie(spec);
    ReaderRig rig;
    TASK_CHECK(DecodeMovie(built.file, rig.decoded));
    std::vector<ExpectedPacket> expected;
    AP4_UI64 peak = 0;
    TASK_CHECK(ComputeExpected(spec, rig.decoded.track, expected, peak));

    rig.source  = new PositionedForwardSource(built.file, built.mdat_offset);
    rig.scratch = new TrackingScratch(peak ? peak : 1);
    AP4_Result result = AP4_EditedSampleReader::Create(*rig.decoded.track,
                                                       *rig.source,
                                                       *rig.scratch,
                                                       peak ? peak : 1,
                                                       rig.reader);
    TASK_CHECK(result == AP4_SUCCESS);
    // description indices must alternate 0,1,0,1...
    AP4_EditedSampleReader::Packet packet;
    size_t i = 0;
    while (rig.reader->ReadNext(packet) == AP4_SUCCESS) {
        if (packet.kind == AP4_EditedSampleReader::MEDIA) {
            TASK_CHECK(packet.description_index == (i % 2));
            ++i;
        }
    }
    TASK_CHECK(i == expected.size());
    DestroyRig(rig);
    return 0;
}

// ---------------------------------------------------------------------------
// budget cases
// ---------------------------------------------------------------------------
static int budget_peak_and_peak_minus_one()
{
    MovieSpec spec = MakeBasicSpec();
    // reverse physical order guarantees spooling
    unsigned order[] = {5, 4, 3, 2, 1, 0};
    AddChunkPermutation(spec, order, 6);
    spec.write_elst = true;
    EditSpec e0; e0.segment_duration = 200; e0.media_time = 0; e0.rate = 1; e0.rate_fraction = 0;
    spec.edits.push_back(e0);

    BuiltMovie built = BuildMovie(spec);
    ReaderRig rig;
    TASK_CHECK(DecodeMovie(built.file, rig.decoded));
    std::vector<ExpectedPacket> expected;
    AP4_UI64 peak = 0;
    TASK_CHECK(ComputeExpected(spec, rig.decoded.track, expected, peak));
    TASK_CHECK(peak > 0);

    // Hand-computed expectation for the chosen layout.  The edit window is
    // 200 movie units = 6000 media units, so it covers frames s0 [0,3000)
    // and s2 [3000,6000) exactly; the plan is the decode-order chain
    // s0 (visible), s1 (hidden pre-roll), s2 (visible).  Physical order is
    // chunks 5,4,3,2,1,0 (62 bytes), i.e. sample 5 first and sample 0 last.
    // The first read (s0 at absolute offset 51, end 62) pulls the three
    // referenced samples into the spool: s0=11, s1=7, s2=13, total 31.  s0
    // is then released, and the remaining reads reuse what is already
    // stored, so the peak is 31, not the whole 62-byte payload.
    {
        AP4_UI64 total = 0;
        for (size_t i=0; i<spec.samples.size(); i++) total += spec.samples[i].size;
        TASK_CHECK(total == 62);
        TASK_CHECK(peak == 31);
    }

    // peak - 1 must be rejected, with reader == NULL and source/scratch untouched
    {
        PositionedForwardSource* s = new PositionedForwardSource(built.file, built.mdat_offset);
        TrackingScratch* scratch = new TrackingScratch(peak-1);
        AP4_EditedSampleReader* r = (AP4_EditedSampleReader*)0x1;
        AP4_Result result = AP4_EditedSampleReader::Create(*rig.decoded.track,
                                                           *s, *scratch, peak-1, r);
        TASK_CHECK(result == AP4_ERROR_OUT_OF_RANGE);
        TASK_CHECK(r == NULL);
        TASK_CHECK(s->Position() == built.mdat_offset);
        TASK_CHECK(s->Seeks() == 0);
        TASK_CHECK(scratch->Size() == 0);
        s->Release(); scratch->Release();
    }

    // exact peak must work
    {
        rig.source  = new PositionedForwardSource(built.file, built.mdat_offset);
        rig.scratch = new TrackingScratch(peak);
        AP4_Result result = AP4_EditedSampleReader::Create(*rig.decoded.track,
                                                           *rig.source,
                                                           *rig.scratch,
                                                           peak,
                                                           rig.reader);
        TASK_CHECK(result == AP4_SUCCESS);
        TASK_CHECK(rig.reader->GetRequiredSpoolBytes() == peak);
        TASK_CHECK(DrainAndCheck(rig.reader, expected, NULL));
        TASK_CHECK(!rig.scratch->Violated());
        TASK_CHECK(rig.source->Seeks() == 0);
        // the scratch never grows beyond the capacity it was given
        TASK_CHECK((AP4_UI64)rig.scratch->Size() <= peak);
        DestroyRig(rig);
    }
    return 0;
}

static int budget_fragmented_reuse()
{
    // Force release-then-reuse: three edits over the same short window, with
    // the physical order reversed so the reader must compact and reuse gaps.
    MovieSpec spec = MakeBasicSpec();
    unsigned order[] = {5, 4, 3, 2, 1, 0};
    AddChunkPermutation(spec, order, 6);
    spec.write_elst = true;
    for (int i=0; i<4; i++) {
        EditSpec e;
        e.segment_duration = 100;
        e.media_time = 0;
        e.rate = 1;
        e.rate_fraction = 0;
        spec.edits.push_back(e);
    }

    BuiltMovie built = BuildMovie(spec);
    ReaderRig rig;
    TASK_CHECK(DecodeMovie(built.file, rig.decoded));
    std::vector<ExpectedPacket> expected;
    AP4_UI64 peak = 0;
    TASK_CHECK(ComputeExpected(spec, rig.decoded.track, expected, peak));

    rig.source  = new PositionedForwardSource(built.file, built.mdat_offset);
    rig.scratch = new TrackingScratch(peak);
    AP4_Result result = AP4_EditedSampleReader::Create(*rig.decoded.track,
                                                       *rig.source,
                                                       *rig.scratch,
                                                       peak,
                                                       rig.reader);
    TASK_CHECK(result == AP4_SUCCESS);
    TASK_CHECK(DrainAndCheck(rig.reader, expected, NULL));
    TASK_CHECK(!rig.scratch->Violated());
    TASK_CHECK(rig.source->Seeks() == 0);
    DestroyRig(rig);
    return 0;
}

static int budget_empty_track_no_elst()
{
    // A zero-sample track without an edit list has nothing to play: zero
    // capacity must be accepted and the very first ReadNext must report EOS.
    MovieSpec spec = MakeBasicSpec();
    spec.samples.clear();
    spec.descriptor_count = 1;
    spec.write_elst = false;

    BuiltMovie built = BuildMovie(spec);
    DecodedMovie decoded;
    TASK_CHECK(DecodeMovie(built.file, decoded));
    TASK_CHECK(decoded.track->GetSampleCount() == 0);

    PositionedForwardSource* source = new PositionedForwardSource(built.file, built.mdat_offset);
    TrackingScratch* scratch = new TrackingScratch(0);
    AP4_EditedSampleReader* reader = NULL;
    AP4_Result result = AP4_EditedSampleReader::Create(*decoded.track,
                                                       *source, *scratch, 0, reader);
    TASK_CHECK(result == AP4_SUCCESS);
    TASK_CHECK(reader != NULL);
    TASK_CHECK(reader->GetRequiredSpoolBytes() == 0);

    AP4_EditedSampleReader::Packet packet;
    TASK_CHECK(reader->ReadNext(packet) == AP4_ERROR_EOS);
    TASK_CHECK(reader->ReadNext(packet) == AP4_ERROR_EOS);
    TASK_CHECK(source->Seeks() == 0);

    delete reader;
    scratch->Release();
    source->Release();
    FreeDecoded(decoded);
    return 0;
}

// Direct exercise of the spool allocator: a freed hole must be reused, and
// when no single hole fits but the total does, live entries must be compacted
// and moved rather than failing.
static int budget_spool_fragmentation()
{
    AP4_MemoryByteStream* scratch = new AP4_MemoryByteStream();
    AP4_SampleSpool spool(*scratch, 100);

    unsigned char a[60], b[20], c[50], d[30];
    for (int i=0; i<60; i++) a[i] = (unsigned char)(0xA0+i);
    for (int i=0; i<20; i++) b[i] = (unsigned char)(0xB0+i);
    for (int i=0; i<50; i++) c[i] = (unsigned char)(0xC0+i);
    for (int i=0; i<30; i++) d[i] = (unsigned char)(0xD0+i);

    AP4_MemoryByteStream* sa = new AP4_MemoryByteStream(a, sizeof(a));
    AP4_MemoryByteStream* sb = new AP4_MemoryByteStream(b, sizeof(b));
    AP4_MemoryByteStream* sc = new AP4_MemoryByteStream(c, sizeof(c));
    AP4_MemoryByteStream* sd = new AP4_MemoryByteStream(d, sizeof(d));

    TASK_CHECK(spool.Store(0, sizeof(a), *sa) == AP4_SUCCESS);
    TASK_CHECK(spool.Store(1, sizeof(b), *sb) == AP4_SUCCESS);
    TASK_CHECK(spool.GetLiveBytes() == 80);

    // release the first entry, creating a 60-byte hole at the front
    spool.Release(0);
    TASK_CHECK(spool.GetLiveBytes() == 20);
    TASK_CHECK(!spool.IsStored(0));

    // 50 bytes fit in the freed 60-byte hole: it must be reused
    TASK_CHECK(spool.Store(2, sizeof(c), *sc) == AP4_SUCCESS);
    TASK_CHECK(spool.GetLiveBytes() == 70);

    // 30 bytes do not fit in any remaining hole (10 + 20 bytes), but the
    // total does; compaction must make room and the move must preserve data
    TASK_CHECK(spool.Store(3, sizeof(d), *sd) == AP4_SUCCESS);
    TASK_CHECK(spool.GetLiveBytes() == 100);

    AP4_DataBuffer out;
    TASK_CHECK(spool.Read(1, out) == AP4_SUCCESS);
    TASK_CHECK(out.GetDataSize() == sizeof(b));
    TASK_CHECK(std::memcmp(out.GetData(), b, sizeof(b)) == 0);
    TASK_CHECK(spool.Read(2, out) == AP4_SUCCESS);
    TASK_CHECK(out.GetDataSize() == sizeof(c));
    TASK_CHECK(std::memcmp(out.GetData(), c, sizeof(c)) == 0);
    TASK_CHECK(spool.Read(3, out) == AP4_SUCCESS);
    TASK_CHECK(out.GetDataSize() == sizeof(d));
    TASK_CHECK(std::memcmp(out.GetData(), d, sizeof(d)) == 0);

    // capacity is a hard ceiling on live bytes
    unsigned char e[1] = { 0xEE };
    AP4_MemoryByteStream* se = new AP4_MemoryByteStream(e, sizeof(e));
    TASK_CHECK(spool.Store(4, sizeof(e), *se) == AP4_ERROR_OUT_OF_RANGE);

    se->Release();
    sa->Release();
    sb->Release();
    sc->Release();
    sd->Release();
    scratch->Release();
    return 0;
}

static int budget_all_empty_track_zero_capacity()
{
    // An elst consisting only of empty edits needs no media bytes at all.
    MovieSpec spec = MakeBasicSpec();
    spec.samples.clear();
    spec.descriptor_count = 1;
    spec.write_elst = true;
    EditSpec e0; e0.segment_duration = 500; e0.media_time = -1; e0.rate = 1; e0.rate_fraction = 0;
    EditSpec e1; e1.segment_duration = 250; e1.media_time = -1; e1.rate = 1; e1.rate_fraction = 0;
    spec.edits.push_back(e0);
    spec.edits.push_back(e1);

    BuiltMovie built = BuildMovie(spec);
    ReaderRig rig;
    TASK_CHECK(DecodeMovie(built.file, rig.decoded));
    std::vector<ExpectedPacket> expected;
    AP4_UI64 peak = 0;
    TASK_CHECK(ComputeExpected(spec, rig.decoded.track, expected, peak));
    TASK_CHECK(peak == 0);
    TASK_CHECK(expected.size() == 2);

    rig.source  = new PositionedForwardSource(built.file, built.mdat_offset);
    rig.scratch = new TrackingScratch(0);
    AP4_Result result = AP4_EditedSampleReader::Create(*rig.decoded.track,
                                                       *rig.source,
                                                       *rig.scratch,
                                                       0,
                                                       rig.reader);
    TASK_CHECK(result == AP4_SUCCESS);
    TASK_CHECK(rig.reader->GetRequiredSpoolBytes() == 0);
    TASK_CHECK(DrainAndCheck(rig.reader, expected, NULL));
    TASK_CHECK(!rig.scratch->Violated());
    DestroyRig(rig);
    return 0;
}

// ---------------------------------------------------------------------------
// timeline cases
// ---------------------------------------------------------------------------
static int timeline_signed_ctts_v1()
{
    MovieSpec spec = MakeBasicSpec();
    spec.ctts_version = 1;
    // Make the negative composition offsets explicit and check that the
    // original CTS values (including the ones below the DTS) survive.
    BuiltMovie built = BuildMovie(spec);
    ReaderRig rig;
    TASK_CHECK(DecodeMovie(built.file, rig.decoded));
    std::vector<ExpectedPacket> expected;
    AP4_UI64 peak = 0;
    TASK_CHECK(ComputeExpected(spec, rig.decoded.track, expected, peak));
    bool saw_negative = false;
    for (size_t i=0; i<expected.size(); i++) {
        if (!expected[i].gap && expected[i].cts < (AP4_SI64)expected[i].dts) saw_negative = true;
    }
    TASK_CHECK(saw_negative);

    rig.source  = new PositionedForwardSource(built.file, built.mdat_offset);
    rig.scratch = new TrackingScratch(peak ? peak : 1);
    AP4_Result result = AP4_EditedSampleReader::Create(*rig.decoded.track,
                                                       *rig.source,
                                                       *rig.scratch,
                                                       peak ? peak : 1,
                                                       rig.reader);
    TASK_CHECK(result == AP4_SUCCESS);
    TASK_CHECK(DrainAndCheck(rig.reader, expected, NULL));
    DestroyRig(rig);
    return 0;
}

static int timeline_elst_rates_and_windows()
{
    // lcm of 30000 and 90000 is 90000; movie/media windows must be exact
    MovieSpec spec = MakeBasicSpec();
    spec.media_timescale = 30000;
    spec.movie_timescale = 90000;
    spec.write_elst = true;
    EditSpec e0;
    e0.segment_duration = 9000;   // 100ms at 90k
    e0.media_time = 3000;
    e0.rate = 1;
    e0.rate_fraction = 0;
    spec.edits.push_back(e0);

    BuiltMovie built = BuildMovie(spec);
    ReaderRig rig;
    TASK_CHECK(DecodeMovie(built.file, rig.decoded));
    std::vector<ExpectedPacket> expected;
    AP4_UI64 peak = 0;
    TASK_CHECK(ComputeExpected(spec, rig.decoded.track, expected, peak));
    TASK_CHECK(!expected.empty());

    rig.source  = new PositionedForwardSource(built.file, built.mdat_offset);
    rig.scratch = new TrackingScratch(peak ? peak : 1);
    AP4_Result result = AP4_EditedSampleReader::Create(*rig.decoded.track,
                                                       *rig.source,
                                                       *rig.scratch,
                                                       peak ? peak : 1,
                                                       rig.reader);
    TASK_CHECK(result == AP4_SUCCESS);
    TASK_CHECK(rig.reader->GetTimeScale() == 90000);
    TASK_CHECK(DrainAndCheck(rig.reader, expected, NULL));
    DestroyRig(rig);
    return 0;
}

// ---------------------------------------------------------------------------
// errors cases
// ---------------------------------------------------------------------------
static int errors_rate_1_5_rejected()
{
    // build a file whose elst rate is 1.5 (integer 1, fraction 0x8000)
    MovieSpec spec = MakeBasicSpec();
    spec.write_elst = true;
    EditSpec e0;
    e0.segment_duration = 200;
    e0.media_time = 0;
    e0.rate = 1;
    e0.rate_fraction = 0x8000;
    spec.edits.push_back(e0);

    BuiltMovie built = BuildMovie(spec);
    ReaderRig rig;
    TASK_CHECK(DecodeMovie(built.file, rig.decoded));
    rig.source  = new PositionedForwardSource(built.file, built.mdat_offset);
    rig.scratch = new TrackingScratch(1024*1024);
    AP4_EditedSampleReader* reader = NULL;
    AP4_Result result = AP4_EditedSampleReader::Create(*rig.decoded.track,
                                                       *rig.source,
                                                       *rig.scratch,
                                                       1024*1024,
                                                       reader);
    TASK_CHECK(result == AP4_ERROR_NOT_SUPPORTED);
    TASK_CHECK(reader == NULL);
    TASK_CHECK(rig.source->Position() == built.mdat_offset);

    // the stock elst API still reads the fractional rate
    AP4_ElstAtom* elst = NULL;
    AP4_Atom* edts = rig.decoded.track->UseTrakAtom()->GetChild(AP4_ATOM_TYPE_EDTS);
    TASK_CHECK(edts != NULL);
    AP4_ContainerAtom* container = AP4_DYNAMIC_CAST(AP4_ContainerAtom, edts);
    TASK_CHECK(container != NULL);
    elst = AP4_DYNAMIC_CAST(AP4_ElstAtom, container->GetChild(AP4_ATOM_TYPE_ELST));
    TASK_CHECK(elst != NULL);
    TASK_CHECK(elst->GetEntries().ItemCount() == 1);
    TASK_CHECK(elst->GetEntries()[0].m_MediaRate == 1);
    TASK_CHECK(elst->GetEntries()[0].m_MediaRateFraction == 0x8000);

    rig.scratch->Release(); rig.scratch = NULL;
    rig.source->Release();  rig.source  = NULL;
    FreeDecoded(rig.decoded);
    return 0;
}

static int errors_short_read_terminal()
{
    // A source that reports EOS in the middle of the payload must produce an
    // error that sticks for subsequent calls, and must not be treated as EOS.
    MovieSpec spec = MakeBasicSpec();
    unsigned order[] = {5, 4, 3, 2, 1, 0};
    AddChunkPermutation(spec, order, 6);

    BuiltMovie built = BuildMovie(spec);
    DecodedMovie decoded;
    TASK_CHECK(DecodeMovie(built.file, decoded));

    // truncate the file just after the mdat header plus a few bytes
    AP4_Position cut = built.mdat_offset+3;

    TruncatedSource* source = new TruncatedSource(built.file, built.mdat_offset, cut);
    TrackingScratch* scratch = new TrackingScratch(1024*1024);
    AP4_EditedSampleReader* reader = NULL;
    AP4_Result result = AP4_EditedSampleReader::Create(*decoded.track,
                                                       *source,
                                                       *scratch,
                                                       1024*1024,
                                                       reader);
    TASK_CHECK(result == AP4_SUCCESS);
    TASK_CHECK(reader != NULL);

    AP4_Result first = AP4_SUCCESS;
    AP4_EditedSampleReader::Packet packet;
    first = reader->ReadNext(packet);
    TASK_CHECK(first != AP4_SUCCESS && first != AP4_ERROR_EOS);
    AP4_Result second = reader->ReadNext(packet);
    TASK_CHECK(second == first);

    delete reader;
    scratch->Release();
    source->Release();
    FreeDecoded(decoded);
    return 0;
}

static int errors_scratch_failure_terminal()
{
    // A scratch stream that fails writes during a spool operation must leave
    // the session in a terminal error state.
    MovieSpec spec = MakeBasicSpec();
    unsigned order[] = {5, 4, 3, 2, 1, 0};
    AddChunkPermutation(spec, order, 6);

    BuiltMovie built = BuildMovie(spec);
    DecodedMovie decoded;
    TASK_CHECK(DecodeMovie(built.file, decoded));

    class FailingScratch : public AP4_ByteStream {
    public:
        FailingScratch() : m_Position(0), m_References(1), m_Fail(false) {}
        AP4_Result ReadPartial(void* b, AP4_Size n, AP4_Size& got) {
            got = 0;
            if (m_Position >= m_Data.size()) return AP4_ERROR_EOS;
            size_t avail = m_Data.size()-(size_t)m_Position;
            size_t chunk = avail < n ? avail : n;
            std::memcpy(b, &m_Data[(size_t)m_Position], chunk);
            m_Position += chunk;
            got = (AP4_Size)chunk;
            return AP4_SUCCESS;
        }
        AP4_Result WritePartial(const void* b, AP4_Size n, AP4_Size& wrote) {
            wrote = 0;
            if (m_Fail) return AP4_ERROR_WRITE_FAILED;
            if (m_Position+n > m_Data.size()) m_Data.resize((size_t)(m_Position+n));
            std::memcpy(&m_Data[(size_t)m_Position], b, n);
            m_Position += n;
            wrote = n;
            return AP4_SUCCESS;
        }
        AP4_Result Seek(AP4_Position p) { m_Position = p; return AP4_SUCCESS; }
        AP4_Result Tell(AP4_Position& p) { p = m_Position; return AP4_SUCCESS; }
        AP4_Result GetSize(AP4_LargeSize& s) { s = m_Data.size(); return AP4_SUCCESS; }
        void AddReference() { ++m_References; }
        void Release() { if (--m_References == 0) delete this; }
        void FailWrites() { m_Fail = true; }
    private:
        Bytes        m_Data;
        AP4_Position m_Position;
        unsigned     m_References;
        bool         m_Fail;
    };

    PositionedForwardSource* source = new PositionedForwardSource(built.file, built.mdat_offset);
    FailingScratch* scratch = new FailingScratch();
    AP4_EditedSampleReader* reader = NULL;
    AP4_Result result = AP4_EditedSampleReader::Create(*decoded.track,
                                                       *source,
                                                       *scratch,
                                                       1024*1024,
                                                       reader);
    TASK_CHECK(result == AP4_SUCCESS);

    // the first packet will need to spool, so let a couple succeed, then fail
    scratch->FailWrites();
    AP4_Result first_error = AP4_SUCCESS;
    AP4_EditedSampleReader::Packet packet;
    for (int i=0; i<10; i++) {
        AP4_Result r = reader->ReadNext(packet);
        if (AP4_FAILED(r) && r != AP4_ERROR_EOS) { first_error = r; break; }
    }
    TASK_CHECK(first_error != AP4_SUCCESS);
    AP4_Result again = reader->ReadNext(packet);
    TASK_CHECK(again == first_error);

    delete reader;
    scratch->Release();
    source->Release();
    FreeDecoded(decoded);
    return 0;
}

static int errors_bad_physical_overlap()
{
    // Patch two chunk offsets to overlap in the built file, then re-decode.
    MovieSpec spec = MakeBasicSpec();
    spec.chunk_order.assign(6, 0);
    for (unsigned i=0; i<6; i++) spec.chunk_order[i] = i;
    BuiltMovie built = BuildMovie(spec);

    // find the stco entries and force two chunk offsets to overlap
    // (both chunk 0 and chunk 1 point at chunk 0's payload)
    // stco entries start after version/flags (4) + count (4)
    size_t stco_payload = 0;
    for (size_t i=0; i+4<=built.file.size(); i++) {
        if (built.file[i]=='s'&&built.file[i+1]=='t'&&built.file[i+2]=='c'&&built.file[i+3]=='o') {
            stco_payload = i+4;
        }
    }
    TASK_CHECK(stco_payload != 0);
    size_t first_entry = stco_payload+8;
    // copy the first 4-byte offset over the second
    for (int b=0; b<4; b++) built.file[first_entry+4+b] = built.file[first_entry+b];

    DecodedMovie decoded;
    TASK_CHECK(DecodeMovie(built.file, decoded));
    PositionedForwardSource* source = new PositionedForwardSource(built.file, built.mdat_offset);
    TrackingScratch* scratch = new TrackingScratch(1024*1024);
    AP4_EditedSampleReader* reader = NULL;
    AP4_Result result = AP4_EditedSampleReader::Create(*decoded.track,
                                                       *source, *scratch,
                                                       1024*1024, reader);
    TASK_CHECK(result == AP4_ERROR_INVALID_FORMAT);
    TASK_CHECK(reader == NULL);

    scratch->Release(); source->Release();
    FreeDecoded(decoded);
    return 0;
}

static int errors_old_reading_compatibility()
{
    // The pre-existing sample reading API must still work on the same file.
    MovieSpec spec = MakeBasicSpec();
    unsigned order[] = {5, 4, 3, 2, 1, 0};
    AddChunkPermutation(spec, order, 6);
    BuiltMovie built = BuildMovie(spec);

    DecodedMovie decoded;
    TASK_CHECK(DecodeMovie(built.file, decoded));
    TASK_CHECK(decoded.track->GetSampleCount() == 6);
    for (AP4_Ordinal i=0; i<6; i++) {
        AP4_Sample sample;
        AP4_DataBuffer data;
        TASK_CHECK(decoded.track->ReadSample(i, sample, data) == AP4_SUCCESS);
        const TestSample& s = spec.samples[i];
        TASK_CHECK(data.GetDataSize() == s.size);
        TASK_CHECK(std::memcmp(data.GetData(), &s.fill, 1) == 0);
    }
    FreeDecoded(decoded);
    return 0;
}

// ---------------------------------------------------------------------------
// registration
// ---------------------------------------------------------------------------
const struct task_case task_cases[] = {
    { "forward",  "basic",              forward_basic },
    { "forward",  "repeated_edits",     forward_repeated_edits },
    { "forward",  "preview_input",      forward_preview_input },
    { "forward",  "description_switch", forward_description_switch },
    { "budget",   "peak_and_minus_one", budget_peak_and_peak_minus_one },
    { "budget",   "fragmented_reuse",   budget_fragmented_reuse },
    { "budget",   "spool_fragmentation",budget_spool_fragmentation },
    { "budget",   "all_empty_zero",     budget_all_empty_track_zero_capacity },
    { "budget",   "empty_no_elst",      budget_empty_track_no_elst },
    { "timeline", "signed_ctts_v1",     timeline_signed_ctts_v1 },
    { "timeline", "elst_rates_windows", timeline_elst_rates_and_windows },
    { "errors",   "rate_1_5",           errors_rate_1_5_rejected },
    { "errors",   "short_read",         errors_short_read_terminal },
    { "errors",   "scratch_failure",    errors_scratch_failure_terminal },
    { "errors",   "physical_overlap",   errors_bad_physical_overlap },
    { "errors",   "old_reading",        errors_old_reading_compatibility },
};
const size_t task_case_count = sizeof(task_cases)/sizeof(task_cases[0]);
