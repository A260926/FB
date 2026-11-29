/*
 * Task tests for MP4GetVideoTimeCode.
 *
 * Every fixture here is synthesized in-process from raw boxes so the tests
 * stay independent of any platform timecode support. The files combine
 * B-frame display ordering, per-track edit lists (empty, repeated and
 * reversed segments), mismatched timescales, stsd description switches,
 * counter jumps, drop-frame boundaries and the 24-hour wrap.
 */

#include <mp4v2/mp4v2.h>

#include "task_support/check.h"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

namespace {

using B = std::vector<uint8_t>;

void u32(B& b, uint32_t x) {
    for (int i = 3; i >= 0; --i) b.push_back((x >> (i * 8)) & 255);
}
void u16(B& b, uint16_t x) {
    b.push_back(x >> 8);
    b.push_back(x & 255);
}
void i16(B& b, int16_t x) { u16(b, static_cast<uint16_t>(x)); }
void put(B& b, const B& x) { b.insert(b.end(), x.begin(), x.end()); }
B box(const char* t, B b) {
    B o;
    u32(o, uint32_t(b.size() + 8));
    o.insert(o.end(), t, t + 4);
    put(o, b);
    return o;
}
B full(const char* t, B b, uint32_t vf = 0) {
    B o;
    u32(o, vf);
    put(o, b);
    return box(t, o);
}
B cat(std::initializer_list<B> xs) {
    B b;
    for (const auto& x : xs) put(b, x);
    return b;
}
B matrix() {
    B b;
    u32(b, 65536); u32(b, 0); u32(b, 0);
    u32(b, 0); u32(b, 65536); u32(b, 0);
    u32(b, 0); u32(b, 0); u32(b, 0x40000000);
    return b;
}

struct Edit {
    uint32_t duration;
    uint32_t mediaTime; // 0xFFFFFFFF == empty edit
    uint16_t rate;      // normally 1
};

struct TcDesc {
    uint32_t flags;
    uint32_t timeScale;
    uint32_t frameDuration;
    uint8_t  numFrames;
    bool     extension; // append a source-name style extension
};

struct TcChunk {
    std::vector<uint32_t> counters;
    uint32_t              delta;
    uint32_t              descIndex; // 1-based stsd index
};

struct MovSpec {
    uint32_t movieTimeScale = 1000;

    // video track
    uint32_t videoTimeScale = 1000;
    std::vector<uint32_t> videoDeltas;
    std::vector<uint32_t> videoCtts;          // size 0 disables ctts
    std::vector<Edit>     videoEdits;         // empty vector == no edit list
    bool                  videoZeroTimeScale = false;
    bool                  videoZeroDelta = false;
    bool                  negativeCtts = false;
    bool                  videoRateTwo = false;

    // timecode track
    uint32_t tcTimeScale = 1000;
    std::vector<TcChunk> tcChunks;
    std::vector<TcDesc>  tcDescs;
    std::vector<Edit>    tcEdits;
    bool                 tcBadStscIndex = false;
    bool                 tcExternalRef = false;
    bool                 tcCtts = false;

    // association: raw tref.tmcd entries; empty vector omits the box
    std::vector<uint32_t> trefIds;
    bool                  extraTcTrack = false;
};

B hdlr(const char* type) {
    B b;
    u32(b, 0);                 // version/flags
    u32(b, 0);                 // reserved
    b.insert(b.end(), type, type + 4);
    b.resize(b.size() + 13, 0); // reserved 12 + empty name
    return box("hdlr", b);
}

B sttsBox(const std::vector<uint32_t>& deltas, bool forceZero) {
    B b;
    u32(b, uint32_t(deltas.size()));
    for (size_t i = 0; i < deltas.size(); ++i) {
        u32(b, 1);
        u32(b, forceZero && i == 0 ? 0 : deltas[i]);
    }
    return full("stts", b);
}

B cttsBox(const std::vector<uint32_t>& offsets, bool negative) {
    B b;
    u32(b, uint32_t(offsets.size()));
    for (size_t i = 0; i < offsets.size(); ++i) {
        u32(b, 1);
        u32(b, negative && i == 0 ? 0xFFFFFFFEu : offsets[i]);
    }
    return full("ctts", b);
}

B stszBox(uint32_t sampleCount, uint32_t fixedSize) {
    B b;
    u32(b, fixedSize);
    u32(b, sampleCount);
    if (fixedSize == 0)
        for (uint32_t i = 0; i < sampleCount; ++i) u32(b, 4);
    return full("stsz", b);
}

B stcoBox(const std::vector<uint32_t>& offsets) {
    B b;
    u32(b, uint32_t(offsets.size()));
    for (uint32_t o : offsets) u32(b, o);
    return full("stco", b);
}

B elstBox(const std::vector<Edit>& edits, bool rateTwo) {
    B b;
    u32(b, uint32_t(edits.size()));
    for (size_t i = 0; i < edits.size(); ++i) {
        u32(b, edits[i].duration);
        u32(b, edits[i].mediaTime);
        i16(b, rateTwo && i == 0 ? 2 : static_cast<int16_t>(edits[i].rate));
        i16(b, 0);
    }
    return full("elst", b);
}

B tmcdEntry(const TcDesc& d, uint16_t dref, bool external) {
    B e(6, 0);                  // reserved
    u16(e, external ? 2 : dref);
    u32(e, d.flags);
    u32(e, d.timeScale);
    u32(e, d.frameDuration);
    e.push_back(d.numFrames);
    e.push_back(0);
    if (d.extension) {
        // arbitrary source-name style extension, must be preserved verbatim
        B name = cat({B{0xDE, 0xAD}, B{0xBE, 0xEF}});
        put(e, box("name", name));
    }
    return box("tmcd", e);
}

B videoStsd() {
    B entry(6, 0);
    u16(entry, 1);                 // data reference index
    entry.resize(entry.size() + 16, 0);
    u16(entry, 16);                // width
    u16(entry, 16);                // height
    entry.resize(entry.size() + 14, 0);
    entry.resize(entry.size() + 32, 0); // compressor name counted string
    u16(entry, 0x18);              // depth
    u16(entry, 0xFFFF);            // color table id
    B sd;
    u32(sd, 1);
    put(sd, box("avc1", entry));
    return full("stsd", sd);
}

B tcStsd(const std::vector<TcDesc>& descs, bool external) {
    B sd;
    u32(sd, uint32_t(descs.size()));
    for (const TcDesc& d : descs)
        put(sd, tmcdEntry(d, 1, external));
    return full("stsd", sd);
}

B drefBox(bool external) {
    B di;
    u32(di, 1);
    if (external) {
        B url;
        const char* loc = "file:///nonexistent/timecode.mov";
        url.insert(url.end(), loc, loc + std::strlen(loc) + 1);
        put(di, full("url ", url, 0)); // flags 0: external location
    } else {
        put(di, full("url ", B(), 1));  // flag 1: self contained
    }
    return box("dinf", full("dref", di));
}

uint32_t sumDeltas(const std::vector<uint32_t>& d) {
    uint64_t s = 0;
    for (uint32_t x : d) s += x;
    return static_cast<uint32_t>(s);
}

B videoTrak(const MovSpec& spec, uint32_t dataOffset,
            uint32_t sampleCount) {
    B tk;
    u32(tk, 0); u32(tk, 0);
    u32(tk, 1);                 // track id
    u32(tk, 0);
    u32(tk, 160);               // duration
    u32(tk, 0); u32(tk, 0);     // reserved 8 bytes
    u16(tk, 0);                 // layer
    u16(tk, 0);                 // alternate group
    u16(tk, 0);                 // volume
    u16(tk, 0);                 // reserved
    put(tk, matrix());
    u32(tk, 16u << 16); u32(tk, 16u << 16);

    B md;
    u32(md, 0);                 // creation time
    u32(md, 0);                 // modification time
    u32(md, spec.videoZeroTimeScale ? 0u : spec.videoTimeScale);
    u32(md, sumDeltas(spec.videoDeltas));
    u16(md, 0x55C4); u16(md, 0);

    B stbl = cat({
        videoStsd(),
        sttsBox(spec.videoDeltas, spec.videoZeroDelta),
        full("stsc", [sampleCount]{ B b; u32(b,1); u32(b,1); u32(b,sampleCount); u32(b,1); return b; }()),
        stszBox(sampleCount, 0),
        stcoBox(std::vector<uint32_t>{dataOffset})
    });
    if (!spec.videoCtts.empty())
        put(stbl, cttsBox(spec.videoCtts, spec.negativeCtts));

    B minf = cat({
        full("vmhd", B(8, 0), 1),
        drefBox(false),
        box("stbl", stbl)
    });

    B tr = cat({
        full("tkhd", tk, 3),
        box("mdia", cat({full("mdhd", md), hdlr("vide"), box("minf", minf)}))
    });
    if (!spec.videoEdits.empty())
        put(tr, box("edts", elstBox(spec.videoEdits, spec.videoRateTwo)));
    if (!spec.trefIds.empty()) {
        B tm;
        for (uint32_t id : spec.trefIds) u32(tm, id);
        put(tr, box("tref", box("tmcd", tm)));
    }
    return box("trak", tr);
}

B tcTrak(const MovSpec& spec, MP4TrackId trackId,
         const std::vector<uint32_t>& chunkOffsets,
         uint32_t totalSamples, uint32_t mediaDuration,
         bool externalRef) {
    B tk;
    u32(tk, 0); u32(tk, 0);
    u32(tk, trackId);
    u32(tk, 0);
    u32(tk, 160);
    u32(tk, 0); u32(tk, 0);
    u16(tk, 0);
    u16(tk, 0);
    u16(tk, 0);
    u16(tk, 0);
    put(tk, matrix());
    u32(tk, 0); u32(tk, 0);

    B md;
    u32(md, 0);
    u32(md, 0);
    u32(md, spec.tcTimeScale);
    u32(md, mediaDuration);
    u16(md, 0x55C4); u16(md, 0);

    std::vector<uint32_t> deltas;
    B stsc;
    u32(stsc, uint32_t(spec.tcChunks.size()));
    uint32_t chunkNo = 1;
    for (const TcChunk& c : spec.tcChunks) {
        u32(stsc, chunkNo++);
        u32(stsc, uint32_t(c.counters.size()));
        u32(stsc, spec.tcBadStscIndex ? 99u : c.descIndex);
        for (size_t i = 0; i < c.counters.size(); ++i)
            deltas.push_back(c.delta);
    }

    B stbl = cat({
        tcStsd(spec.tcDescs, externalRef),
        sttsBox(deltas, false),
        full("stsc", stsc),
        stszBox(totalSamples, 0),
        stcoBox(chunkOffsets)
    });
    if (spec.tcCtts) {
        B c;
        u32(c, totalSamples);
        for (uint32_t i = 0; i < totalSamples; ++i) {
            u32(c, 1);
            u32(c, i == 0 ? 1u : 0u);
        }
        put(stbl, full("ctts", c));
    }

    B minf = cat({
        full("nmhd", B()),
        drefBox(externalRef),
        box("stbl", stbl)
    });

    B tr = cat({
        full("tkhd", tk, 0),
        box("mdia", cat({full("mdhd", md), hdlr("tmcd"), box("minf", minf)}))
    });
    if (!spec.tcEdits.empty())
        put(tr, box("edts", elstBox(spec.tcEdits, false)));
    return box("trak", tr);
}

std::string buildMov(const MovSpec& spec, const char* tag) {
    const char* tmp = std::getenv("TMPDIR");
    std::ostringstream path;
    path << (tmp ? tmp : ".") << "/mp4v2_tc_" << tag << ".mov";

    uint32_t videoSamples = uint32_t(spec.videoDeltas.size());
    uint32_t tcSamples = 0;
    for (const TcChunk& c : spec.tcChunks)
        tcSamples += uint32_t(c.counters.size());

    B ftyp = box("ftyp",
                 B{'i','s','o','m',0,0,0,0,'i','s','o','m','q','t',' ',' '});

    B payload;
    for (uint32_t i = 0; i < videoSamples; ++i) {
        payload.push_back('V');
        payload.push_back('0');
        payload.push_back('0');
        payload.push_back(char('1' + (i % 9)));
    }
    std::vector<uint32_t> tcOffsets;
    const uint32_t base = uint32_t(ftyp.size()) + 8;
    uint32_t tcCursor = base + uint32_t(payload.size());
    for (const TcChunk& c : spec.tcChunks) {
        tcOffsets.push_back(tcCursor);
        for (uint32_t counter : c.counters) {
            u32(payload, counter);
            tcCursor += 4;
        }
    }

    B mv;
    u32(mv, 0); u32(mv, 0);
    u32(mv, spec.movieTimeScale);
    u32(mv, 160);
    u32(mv, 65536);
    u32(mv, 0x01000000);
    u32(mv, 0); u32(mv, 0);
    put(mv, matrix());
    mv.resize(mv.size() + 24, 0);
    u32(mv, 2 + (spec.extraTcTrack ? 1 : 0));

    B tracks;
    put(tracks, videoTrak(spec, base, videoSamples));
    put(tracks, tcTrak(spec, 2, tcOffsets, tcSamples,
                       sumDeltas([&]{
                           std::vector<uint32_t> d;
                           for (const TcChunk& c : spec.tcChunks)
                               for (size_t i = 0; i < c.counters.size(); ++i)
                                   d.push_back(c.delta);
                           return d;
                       }()),
                       spec.tcExternalRef));
    if (spec.extraTcTrack) {
        MovSpec extra = spec;
        extra.tcEdits.clear();
        put(tracks, tcTrak(extra, 3, tcOffsets, tcSamples,
                           sumDeltas([&]{
                               std::vector<uint32_t> d;
                               for (const TcChunk& c : spec.tcChunks)
                                   for (size_t i = 0; i < c.counters.size(); ++i)
                                       d.push_back(c.delta);
                               return d;
                           }()),
                           spec.tcExternalRef));
    }

    B file = cat({
        ftyp,
        box("mdat", payload),
        box("moov", cat({full("mvhd", mv), tracks}))
    });

    std::ofstream out(path.str(), std::ios::binary | std::ios::trunc);
    out.write(reinterpret_cast<const char*>(file.data()),
              std::streamsize(file.size()));
    return path.str();
}

bool readAll(const std::string& path, B* out) {
    std::ifstream in(path, std::ios::binary);
    if (!in) return false;
    *out = B((std::istreambuf_iterator<char>(in)),
             std::istreambuf_iterator<char>());
    return true;
}

MP4VideoTimeCode sentinel() {
    MP4VideoTimeCode tc;
    std::memset(&tc, 0xAB, sizeof(tc));
    return tc;
}

// destination for calls whose result content is intentionally ignored
MP4VideoTimeCode& scratchTc() {
    static MP4VideoTimeCode tc;
    return tc;
}

// ---------------------------------------------------------------
// association group
// ---------------------------------------------------------------

int assoc_unique() {
    MP4LogSetLevel(MP4_LOG_NONE);
    MovSpec s;
    s.movieTimeScale = 1000;
    s.videoTimeScale = 1000;
    s.videoDeltas = {100, 100, 100, 100};
    s.tcTimeScale = 1000;
    s.tcDescs = {{0, 25, 1, 25, false}};
    s.tcChunks = {{{1000}, 1000, 1}};
    s.trefIds = {2};
    const std::string path = buildMov(s, "assoc_unique");

    MP4FileHandle h = MP4Read(path.c_str());
    TASK_CHECK(h != MP4_INVALID_FILE_HANDLE);

    MP4VideoTimeCode tc{};
    TASK_CHECK(MP4GetVideoTimeCode(h, 1, 0, &tc));
    TASK_CHECK(tc.videoSampleId == 1);
    TASK_CHECK(tc.timeCodeTrackId == 2);
    TASK_CHECK(tc.timeCodeSampleId == 1);
    TASK_CHECK(tc.frameNumber == 1000);
    TASK_CHECK(std::strcmp(tc.text, "00:00:40:00") == 0);

    // ordinary sample read must return the raw 4-byte counter payload
    uint8_t* p = NULL;
    uint32_t n = 0;
    TASK_CHECK(MP4ReadSample(h, 2, 1, &p, &n));
    TASK_CHECK(n == 4);
    TASK_CHECK(p[0] == 0 && p[1] == 0 && p[2] == 0x03 && p[3] == 0xE8);
    MP4Free(p);

    // the typed description is visible through the regular property API
    uint64_t flags = 0, ts = 0, fd = 0, nf = 0, dref = 0;
    TASK_CHECK(MP4GetTrackIntegerProperty(
                   h, 2, "mdia.minf.stbl.stsd.tmcd.flags", &flags));
    TASK_CHECK(MP4GetTrackIntegerProperty(
                   h, 2, "mdia.minf.stbl.stsd.tmcd.timeScale", &ts));
    TASK_CHECK(MP4GetTrackIntegerProperty(
                   h, 2, "mdia.minf.stbl.stsd.tmcd.frameDuration", &fd));
    TASK_CHECK(MP4GetTrackIntegerProperty(
                   h, 2, "mdia.minf.stbl.stsd.tmcd.numFrames", &nf));
    TASK_CHECK(MP4GetTrackIntegerProperty(
                   h, 2, "mdia.minf.stbl.stsd.tmcd.dataReferenceIndex", &dref));
    TASK_CHECK(flags == 0 && ts == 25 && fd == 1 && nf == 25 && dref == 1);
    MP4Close(h);
    return 0;
}

int assoc_two_refs() {
    MP4LogSetLevel(MP4_LOG_NONE);
    MovSpec s;
    s.videoDeltas = {100, 100};
    s.tcDescs = {{0, 25, 1, 25, false}};
    s.tcChunks = {{{0}, 1000, 1}};
    s.trefIds = {2, 3};
    s.extraTcTrack = true;
    const std::string path = buildMov(s, "assoc_two");

    MP4FileHandle h = MP4Read(path.c_str());
    TASK_CHECK(h != MP4_INVALID_FILE_HANDLE);
    MP4VideoTimeCode tc = sentinel();
    TASK_CHECK(!MP4GetVideoTimeCode(h, 1, 0, &tc));
    TASK_CHECK(tc.videoSampleId == 0xABABABABu);
    MP4Close(h);
    return 0;
}

int assoc_bad_ref() {
    MP4LogSetLevel(MP4_LOG_NONE);
    MovSpec s;
    s.videoDeltas = {100, 100};
    s.tcDescs = {{0, 25, 1, 25, false}};
    s.tcChunks = {{{0}, 1000, 1}};
    s.trefIds = {99};
    const std::string path = buildMov(s, "assoc_bad");

    MP4FileHandle h = MP4Read(path.c_str());
    TASK_CHECK(h != MP4_INVALID_FILE_HANDLE);
    MP4VideoTimeCode tc = sentinel();
    TASK_CHECK(!MP4GetVideoTimeCode(h, 1, 0, &tc));
    TASK_CHECK(tc.timeCodeTrackId == 0xABABABABu);
    MP4Close(h);
    return 0;
}

int assoc_no_tref() {
    MP4LogSetLevel(MP4_LOG_NONE);
    MovSpec s;
    s.videoDeltas = {100, 100};
    s.tcDescs = {{0, 25, 1, 25, false}};
    s.tcChunks = {{{0}, 1000, 1}};
    const std::string path = buildMov(s, "assoc_none");

    MP4FileHandle h = MP4Read(path.c_str());
    TASK_CHECK(h != MP4_INVALID_FILE_HANDLE);
    MP4VideoTimeCode tc = sentinel();
    TASK_CHECK(!MP4GetVideoTimeCode(h, 1, 0, &tc));
    MP4Close(h);
    return 0;
}

int assoc_desc_switch() {
    MP4LogSetLevel(MP4_LOG_NONE);
    MovSpec s;
    s.videoTimeScale = 1000;
    s.videoDeltas = {100, 100, 100, 100};
    s.tcTimeScale = 1000;
    s.tcDescs = {{0, 25, 1, 25, true}, {0, 30, 1, 30, false}};
    s.tcChunks = {
        {{1000}, 200, 1},            // chunk 1, description 1 (25 fps)
        {{5000}, 800, 2}             // chunk 2, description 2 (30 fps)
    };
    s.trefIds = {2};
    const std::string path = buildMov(s, "assoc_switch");

    MP4FileHandle h = MP4Read(path.c_str());
    TASK_CHECK(h != MP4_INVALID_FILE_HANDLE);

    MP4VideoTimeCode a{};
    TASK_CHECK(MP4GetVideoTimeCode(h, 1, 100, &a));
    TASK_CHECK(a.timeCodeSampleId == 1);
    TASK_CHECK(a.frameNumber == 1002); // 1000 + floor(100*25/1000)
    TASK_CHECK(std::strcmp(a.text, "00:00:40:02") == 0);

    MP4VideoTimeCode b{};
    TASK_CHECK(MP4GetVideoTimeCode(h, 1, 300, &b));
    TASK_CHECK(b.timeCodeSampleId == 2);
    TASK_CHECK(b.frameNumber == 5003); // 5000 + floor(100*30/1000)
    TASK_CHECK(std::strcmp(b.text, "00:02:46:23") == 0);

    uint8_t* p = NULL;
    uint32_t n = 0;
    TASK_CHECK(MP4ReadSample(h, 2, 2, &p, &n));
    TASK_CHECK(n == 4 && p[3] == 0x88); // 5000 == 0x1388
    MP4Free(p);
    MP4Close(h);
    return 0;
}

// ---------------------------------------------------------------
// projection group
// ---------------------------------------------------------------

int proj_bframe_pts() {
    MP4LogSetLevel(MP4_LOG_NONE);
    MovSpec s;
    s.videoTimeScale = 1000;
    // decode order I,B,B,P with composition offsets reordering display
    s.videoDeltas = {100, 100, 100, 100};
    s.videoCtts = {300, 0, 0, 100};
    s.tcTimeScale = 1000;
    s.tcDescs = {{0, 25, 1, 25, false}};
    s.tcChunks = {{{0}, 1000, 1}};
    s.trefIds = {2};
    const std::string path = buildMov(s, "proj_bframe");

    MP4FileHandle h = MP4Read(path.c_str());
    TASK_CHECK(h != MP4_INVALID_FILE_HANDLE);

    // PTS intervals: s2 [100,200), s3 [200,300), s1 [300,400), s4 [400,500)
    MP4VideoTimeCode a{};
    TASK_CHECK(MP4GetVideoTimeCode(h, 1, 100, &a));
    TASK_CHECK(a.videoSampleId == 2); // not sample 1, which DTS selection would pick

    MP4VideoTimeCode b{};
    TASK_CHECK(MP4GetVideoTimeCode(h, 1, 300, &b));
    TASK_CHECK(b.videoSampleId == 1);

    MP4VideoTimeCode c{};
    TASK_CHECK(MP4GetVideoTimeCode(h, 1, 450, &c));
    TASK_CHECK(c.videoSampleId == 4);

    TASK_CHECK(!MP4GetVideoTimeCode(h, 1, 0, &scratchTc()));
    TASK_CHECK(!MP4GetVideoTimeCode(h, 1, 500, &scratchTc()));
    MP4Close(h);
    return 0;
}

int proj_anchor_stable() {
    MP4LogSetLevel(MP4_LOG_NONE);
    MovSpec s;
    s.videoDeltas = {100, 100, 100, 100};
    s.tcDescs = {{0, 25, 1, 25, false}};
    s.tcChunks = {{{0}, 1000, 1}};
    s.trefIds = {2};
    const std::string path = buildMov(s, "proj_anchor");

    MP4FileHandle h = MP4Read(path.c_str());
    TASK_CHECK(h != MP4_INVALID_FILE_HANDLE);
    MP4VideoTimeCode first{};
    TASK_CHECK(MP4GetVideoTimeCode(h, 1, 201, &first));
    for (MP4Timestamp tick = 201; tick < 300; ++tick) {
        MP4VideoTimeCode cur{};
        TASK_CHECK(MP4GetVideoTimeCode(h, 1, tick, &cur));
        TASK_CHECK(cur.videoSampleId == first.videoSampleId);
        TASK_CHECK(cur.frameNumber == first.frameNumber);
        TASK_CHECK(std::strcmp(cur.text, first.text) == 0);
    }
    MP4Close(h);
    return 0;
}

int proj_video_edits() {
    MP4LogSetLevel(MP4_LOG_NONE);
    MovSpec s;
    s.videoTimeScale = 1000;
    s.videoDeltas = {100, 100, 100, 100};
    // empty, forward, reversed repeat, forward again
    s.videoEdits = {
        {50, 0xFFFFFFFFu, 1},
        {100, 200, 1},
        {100, 0, 1},
        {100, 200, 1}
    };
    s.tcTimeScale = 500;
    s.tcDescs = {{0, 25, 1, 25, false}};
    s.tcChunks = {{{100}, 250, 1}, {{2000}, 750, 1}};
    s.tcEdits = {
        {25, 0xFFFFFFFFu, 1},
        {500, 500, 1}
    };
    s.trefIds = {2};
    const std::string path = buildMov(s, "proj_vedits");

    MP4FileHandle h = MP4Read(path.c_str());
    TASK_CHECK(h != MP4_INVALID_FILE_HANDLE);

    MP4VideoTimeCode tc = sentinel();
    TASK_CHECK(!MP4GetVideoTimeCode(h, 1, 25, &tc)); // empty edit
    TASK_CHECK(tc.videoSampleId == 0xABABABABu);

    MP4VideoTimeCode a{};
    TASK_CHECK(MP4GetVideoTimeCode(h, 1, 60, &a));
    TASK_CHECK(a.videoSampleId == 3);               // media 210
    TASK_CHECK(a.timeCodeSampleId == 2);
    TASK_CHECK(a.frameNumber == 2012);              // 2000 + floor(250*25/500)
    TASK_CHECK(std::strcmp(a.text, "00:01:20:12") == 0);

    MP4VideoTimeCode b{};
    TASK_CHECK(MP4GetVideoTimeCode(h, 1, 150, &b));
    TASK_CHECK(b.videoSampleId == 1);               // media 0 region
    TASK_CHECK(b.frameNumber == 2015);
    TASK_CHECK(std::strcmp(b.text, "00:01:20:15") == 0);

    MP4VideoTimeCode c{};
    TASK_CHECK(MP4GetVideoTimeCode(h, 1, 250, &c));
    TASK_CHECK(c.videoSampleId == 3);
    TASK_CHECK(c.frameNumber == 2017);

    TASK_CHECK(!MP4GetVideoTimeCode(h, 1, 350, &scratchTc()));
    MP4Close(h);
    return 0;
}

int proj_rational_boundary() {
    MP4LogSetLevel(MP4_LOG_NONE);
    MovSpec s;
    // frame 16 starts at media tick 15*1001 = 15015 (ts 30000), i.e. at
    // exactly movie tick 1001 with a 2000-tick movie timescale
    s.movieTimeScale = 2000;
    s.videoTimeScale = 30000;
    s.videoDeltas.assign(40, 1001);
    s.tcTimeScale = 24000;
    s.tcDescs = {{0, 24, 1, 24, false}};
    s.tcChunks = {{{0}, 60000, 1}};
    s.trefIds = {2};
    const std::string path = buildMov(s, "proj_rational");

    MP4FileHandle h = MP4Read(path.c_str());
    TASK_CHECK(h != MP4_INVALID_FILE_HANDLE);

    MP4VideoTimeCode a{};
    TASK_CHECK(MP4GetVideoTimeCode(h, 1, 999, &a));
    MP4VideoTimeCode b{};
    TASK_CHECK(MP4GetVideoTimeCode(h, 1, 1000, &b));
    TASK_CHECK(a.videoSampleId == 15);
    TASK_CHECK(b.videoSampleId == 15);
    TASK_CHECK(a.frameNumber == 11);
    TASK_CHECK(b.frameNumber == 11);
    TASK_CHECK(std::strcmp(a.text, "00:00:00:11") == 0);

    // exact rational boundary: the half-open frame edge flips the selection
    MP4VideoTimeCode c{};
    TASK_CHECK(MP4GetVideoTimeCode(h, 1, 1001, &c));
    TASK_CHECK(c.videoSampleId == 16);
    TASK_CHECK(c.frameNumber == 12);
    MP4Close(h);
    return 0;
}

// ---------------------------------------------------------------
// counter group
// ---------------------------------------------------------------

int counter_jump_and_payload() {
    MP4LogSetLevel(MP4_LOG_NONE);
    MovSpec s;
    s.videoDeltas = {100, 100, 100, 100, 100, 100};
    s.tcDescs = {{0, 25, 1, 25, false}};
    // counter boundaries deliberately misaligned with frame edges
    s.tcChunks = {{{1000, 7777}, 250, 1}};
    s.trefIds = {2};
    const std::string path = buildMov(s, "counter_jump");

    MP4FileHandle h = MP4Read(path.c_str());
    TASK_CHECK(h != MP4_INVALID_FILE_HANDLE);

    MP4VideoTimeCode a{};
    TASK_CHECK(MP4GetVideoTimeCode(h, 1, 0, &a));
    TASK_CHECK(a.timeCodeSampleId == 1);
    TASK_CHECK(a.frameNumber == 1000);

    MP4VideoTimeCode b{};
    TASK_CHECK(MP4GetVideoTimeCode(h, 1, 350, &b));
    TASK_CHECK(b.timeCodeSampleId == 2);
    // frame 4 is anchored at tick 300; counter 2 starts at tick 250, so
    // 7777 + floor((300-250)*25/1000) = 7778
    TASK_CHECK(b.frameNumber == 7778);

    uint8_t* p1 = NULL; uint32_t n1 = 0;
    uint8_t* p2 = NULL; uint32_t n2 = 0;
    TASK_CHECK(MP4ReadSample(h, 2, 1, &p1, &n1));
    TASK_CHECK(MP4ReadSample(h, 2, 2, &p2, &n2));
    TASK_CHECK(n1 == 4 && n2 == 4);
    TASK_CHECK(p1[3] == 0xE8);                 // 1000 == 0x03E8
    TASK_CHECK(p2[0] == 0 && p2[1] == 0 &&
               p2[2] == 0x1E && p2[3] == 0x61); // 7777 == 0x1E61
    MP4Free(p1);
    MP4Free(p2);
    MP4Close(h);
    return 0;
}

int counter_formats() {
    MP4LogSetLevel(MP4_LOG_NONE);
    static const uint8_t nf[] = {24, 25, 30, 50, 60};
    for (int k = 0; k < 5; ++k) {
        MovSpec s;
        s.videoDeltas = {100, 100};
        s.tcDescs = {{0, nf[k], 1, nf[k], false}};
        s.tcChunks = {{{0}, 1000, 1}};
        s.trefIds = {2};
        const std::string path = buildMov(
            s, (std::string("counter_fmt") + char('0' + k)).c_str());
        MP4FileHandle h = MP4Read(path.c_str());
        TASK_CHECK(h != MP4_INVALID_FILE_HANDLE);
        MP4VideoTimeCode tc{};
        TASK_CHECK(MP4GetVideoTimeCode(h, 1, 0, &tc));
        TASK_CHECK(tc.frameNumber == 0);
        TASK_CHECK(std::strcmp(tc.text, "00:00:00:00") == 0);
        MP4Close(h);
    }
    return 0;
}

int counter_dropframe_2997() {
    MP4LogSetLevel(MP4_LOG_NONE);
    MovSpec s;
    s.movieTimeScale = 30000;
    s.videoTimeScale = 30000;
    s.videoDeltas.assign(18200, 1001);
    s.tcTimeScale = 30000;
    s.tcDescs = {{0x20000000u, 30000, 1001, 30, false}};
    s.tcChunks = {{{0}, 30000 * 1001, 1}};
    s.trefIds = {2};
    const std::string path = buildMov(s, "counter_df2997");

    MP4FileHandle h = MP4Read(path.c_str());
    TASK_CHECK(h != MP4_INVALID_FILE_HANDLE);

    struct Point { uint32_t frame; const char* label; };
    const Point points[] = {
        {0, "00:00:00;00"},
        {1799, "00:00:59;29"},
        {1800, "00:01:00;02"},
        {17982, "00:10:00;00"}
    };
    for (size_t i = 0; i < sizeof(points) / sizeof(points[0]); ++i) {
        MP4VideoTimeCode tc{};
        const MP4Timestamp tick = points[i].frame * 1001;
        TASK_CHECK(MP4GetVideoTimeCode(h, 1, tick, &tc));
        TASK_CHECK(tc.frameNumber == points[i].frame);
        TASK_CHECK(std::strcmp(tc.text, points[i].label) == 0);
    }
    MP4Close(h);
    return 0;
}

int counter_dropframe_5994() {
    MP4LogSetLevel(MP4_LOG_NONE);
    MovSpec s;
    s.movieTimeScale = 60000;
    s.videoTimeScale = 60000;
    s.videoDeltas.assign(36200, 1001);
    s.tcTimeScale = 60000;
    s.tcDescs = {{0x20000000u, 60000, 1001, 60, false}};
    s.tcChunks = {{{0}, 60000 * 1001, 1}};
    s.trefIds = {2};
    const std::string path = buildMov(s, "counter_df5994");

    MP4FileHandle h = MP4Read(path.c_str());
    TASK_CHECK(h != MP4_INVALID_FILE_HANDLE);

    MP4VideoTimeCode a{};
    TASK_CHECK(MP4GetVideoTimeCode(h, 1, 3600 * 1001, &a));
    TASK_CHECK(a.frameNumber == 3600);
    TASK_CHECK(std::strcmp(a.text, "00:01:00;04") == 0);

    MP4VideoTimeCode b{};
    TASK_CHECK(MP4GetVideoTimeCode(h, 1, 35964 * 1001, &b));
    TASK_CHECK(b.frameNumber == 35964);
    TASK_CHECK(std::strcmp(b.text, "00:10:00;00") == 0);
    MP4Close(h);
    return 0;
}

int counter_wrap24() {
    MP4LogSetLevel(MP4_LOG_NONE);
    const uint64_t oneDayPlus5 = 25u * 86400u + 5u;

    MovSpec wrapped;
    wrapped.videoDeltas = {100, 100};
    wrapped.tcDescs = {{0x40000000u, 25, 1, 25, false}};
    wrapped.tcChunks = {{{uint32_t(oneDayPlus5)}, 1000, 1}};
    wrapped.trefIds = {2};
    const std::string p1 = buildMov(wrapped, "counter_wrap");

    MP4FileHandle h1 = MP4Read(p1.c_str());
    TASK_CHECK(h1 != MP4_INVALID_FILE_HANDLE);
    MP4VideoTimeCode tc{};
    TASK_CHECK(MP4GetVideoTimeCode(h1, 1, 0, &tc));
    TASK_CHECK(tc.frameNumber == oneDayPlus5); // full value retained
    TASK_CHECK(std::strcmp(tc.text, "00:00:00:05") == 0);
    MP4Close(h1);

    MovSpec plain = wrapped;
    plain.tcDescs = {{0, 25, 1, 25, false}};
    const std::string p2 = buildMov(plain, "counter_nowrap");
    MP4FileHandle h2 = MP4Read(p2.c_str());
    TASK_CHECK(h2 != MP4_INVALID_FILE_HANDLE);
    MP4VideoTimeCode reject = sentinel();
    TASK_CHECK(!MP4GetVideoTimeCode(h2, 1, 0, &reject));
    TASK_CHECK(reject.frameNumber == 0xABABABABABABABABull);
    MP4Close(h2);
    return 0;
}

int counter_file_unchanged() {
    MP4LogSetLevel(MP4_LOG_NONE);
    MovSpec s;
    s.videoDeltas = {100, 100, 100, 100};
    s.tcDescs = {{0, 25, 1, 25, true}}; // extension bytes must survive
    s.tcChunks = {{{1000}, 1000, 1}};
    s.trefIds = {2};
    const std::string path = buildMov(s, "counter_ro");

    B before;
    TASK_CHECK(readAll(path, &before));

    MP4FileHandle h = MP4Read(path.c_str());
    TASK_CHECK(h != MP4_INVALID_FILE_HANDLE);
    for (MP4Timestamp tick = 0; tick < 400; tick += 37) {
        MP4VideoTimeCode tc{};
        TASK_CHECK(MP4GetVideoTimeCode(h, 1, tick, &tc) || tick >= 400);
    }
    MP4Close(h);

    B after;
    TASK_CHECK(readAll(path, &after));
    TASK_CHECK(before == after);
    return 0;
}

// ---------------------------------------------------------------
// reject group
// ---------------------------------------------------------------

int reject_empty_and_past_end() {
    MP4LogSetLevel(MP4_LOG_NONE);
    MovSpec s;
    s.videoDeltas = {100, 100};
    s.videoEdits = {{50, 0xFFFFFFFFu, 1}, {200, 0, 1}};
    s.tcDescs = {{0, 25, 1, 25, false}};
    s.tcChunks = {{{0}, 1000, 1}};
    s.trefIds = {2};
    const std::string path = buildMov(s, "reject_empty");

    MP4FileHandle h = MP4Read(path.c_str());
    TASK_CHECK(h != MP4_INVALID_FILE_HANDLE);
    MP4VideoTimeCode tc = sentinel();
    TASK_CHECK(!MP4GetVideoTimeCode(h, 1, 25, &tc));
    TASK_CHECK(tc.videoSampleId == 0xABABABABu);
    TASK_CHECK(!MP4GetVideoTimeCode(h, 1, 1000, &tc));
    TASK_CHECK(tc.text[0] == char(0xAB));
    MP4Close(h);
    return 0;
}

int reject_no_counter_coverage() {
    MP4LogSetLevel(MP4_LOG_NONE);
    MovSpec s;
    s.videoDeltas = {100, 100, 100, 100};
    s.tcChunks = {{{0}, 1, 1}}; // counter only spans one tc tick
    s.tcDescs = {{0, 25, 1, 25, false}};
    s.trefIds = {2};
    const std::string path = buildMov(s, "reject_nocounter");

    MP4FileHandle h = MP4Read(path.c_str());
    TASK_CHECK(h != MP4_INVALID_FILE_HANDLE);
    MP4VideoTimeCode first{};
    TASK_CHECK(MP4GetVideoTimeCode(h, 1, 0, &first)); // first tick covered
    MP4VideoTimeCode tc = sentinel();
    TASK_CHECK(!MP4GetVideoTimeCode(h, 1, 100, &tc));
    TASK_CHECK(tc.timeCodeSampleId == 0xABABABABu); // out untouched
    MP4Close(h);
    return 0;
}

int reject_bad_tables() {
    MP4LogSetLevel(MP4_LOG_NONE);

    MovSpec zeroDelta;
    zeroDelta.videoDeltas = {100, 100};
    zeroDelta.videoZeroDelta = true;
    zeroDelta.tcDescs = {{0, 25, 1, 25, false}};
    zeroDelta.tcChunks = {{{0}, 1000, 1}};
    zeroDelta.trefIds = {2};
    MP4FileHandle h1 = MP4Read(buildMov(zeroDelta, "reject_zd").c_str());
    TASK_CHECK(h1 != MP4_INVALID_FILE_HANDLE);
    TASK_CHECK(!MP4GetVideoTimeCode(h1, 1, 0, &scratchTc()));
    MP4Close(h1);

    MovSpec badStsc;
    badStsc.videoDeltas = {100, 100};
    badStsc.tcDescs = {{0, 25, 1, 25, false}};
    badStsc.tcChunks = {{{0}, 1000, 1}};
    badStsc.tcBadStscIndex = true;
    badStsc.trefIds = {2};
    MP4FileHandle h2 = MP4Read(buildMov(badStsc, "reject_stsc").c_str());
    TASK_CHECK(h2 != MP4_INVALID_FILE_HANDLE);
    TASK_CHECK(!MP4GetVideoTimeCode(h2, 1, 0, &scratchTc()));
    MP4Close(h2);

    MovSpec zeroTs;
    zeroTs.videoDeltas = {100, 100};
    zeroTs.videoZeroTimeScale = true;
    zeroTs.tcDescs = {{0, 25, 1, 25, false}};
    zeroTs.tcChunks = {{{0}, 1000, 1}};
    zeroTs.trefIds = {2};
    MP4FileHandle h3 = MP4Read(buildMov(zeroTs, "reject_zts").c_str());
    TASK_CHECK(h3 != MP4_INVALID_FILE_HANDLE);
    TASK_CHECK(!MP4GetVideoTimeCode(h3, 1, 0, &scratchTc()));
    MP4Close(h3);
    return 0;
}

int reject_rate_two() {
    MP4LogSetLevel(MP4_LOG_NONE);
    MovSpec s;
    s.videoDeltas = {100, 100};
    s.videoEdits = {{200, 0, 1}};
    s.videoRateTwo = true;
    s.tcDescs = {{0, 25, 1, 25, false}};
    s.tcChunks = {{{0}, 1000, 1}};
    s.trefIds = {2};
    MP4FileHandle h = MP4Read(buildMov(s, "reject_rate").c_str());
    TASK_CHECK(h != MP4_INVALID_FILE_HANDLE);
    TASK_CHECK(!MP4GetVideoTimeCode(h, 1, 0, &scratchTc()));
    MP4Close(h);
    return 0;
}

int reject_bad_descriptions() {
    MP4LogSetLevel(MP4_LOG_NONE);

    // unsupported integer rate (23 fps)
    MovSpec badRate;
    badRate.videoDeltas = {100, 100};
    badRate.tcDescs = {{0, 23, 1, 23, false}};
    badRate.tcChunks = {{{0}, 1000, 1}};
    badRate.trefIds = {2};
    MP4FileHandle h1 = MP4Read(buildMov(badRate, "reject_23").c_str());
    TASK_CHECK(h1 != MP4_INVALID_FILE_HANDLE);
    TASK_CHECK(!MP4GetVideoTimeCode(h1, 1, 0, &scratchTc()));
    MP4Close(h1);

    // drop frame with unsupported parameters
    MovSpec badDf;
    badDf.videoDeltas = {100, 100};
    badDf.tcDescs = {{0x20000000u, 25, 1, 25, false}};
    badDf.tcChunks = {{{0}, 1000, 1}};
    badDf.trefIds = {2};
    MP4FileHandle h2 = MP4Read(buildMov(badDf, "reject_df").c_str());
    TASK_CHECK(h2 != MP4_INVALID_FILE_HANDLE);
    TASK_CHECK(!MP4GetVideoTimeCode(h2, 1, 0, &scratchTc()));
    MP4Close(h2);

    // counter flag set
    MovSpec counter;
    counter.videoDeltas = {100, 100};
    counter.tcDescs = {{0x80000000u, 25, 1, 25, false}};
    counter.tcChunks = {{{0}, 1000, 1}};
    counter.trefIds = {2};
    MP4FileHandle h3 = MP4Read(buildMov(counter, "reject_counter").c_str());
    TASK_CHECK(h3 != MP4_INVALID_FILE_HANDLE);
    TASK_CHECK(!MP4GetVideoTimeCode(h3, 1, 0, &scratchTc()));
    MP4Close(h3);
    return 0;
}

int reject_negative_ctts() {
    MP4LogSetLevel(MP4_LOG_NONE);
    MovSpec s;
    s.videoDeltas = {100, 100, 100};
    s.videoCtts = {0, 0, 0};
    s.negativeCtts = true;
    s.tcDescs = {{0, 25, 1, 25, false}};
    s.tcChunks = {{{0}, 1000, 1}};
    s.trefIds = {2};
    MP4FileHandle h = MP4Read(buildMov(s, "reject_ctts").c_str());
    TASK_CHECK(h != MP4_INVALID_FILE_HANDLE);
    TASK_CHECK(!MP4GetVideoTimeCode(h, 1, 0, &scratchTc()));
    MP4Close(h);
    return 0;
}

int reject_external_reference() {
    MP4LogSetLevel(MP4_LOG_NONE);
    MovSpec s;
    s.videoDeltas = {100, 100};
    s.tcDescs = {{0, 25, 1, 25, false}};
    s.tcChunks = {{{0}, 1000, 1}};
    s.tcExternalRef = true;
    s.trefIds = {2};
    MP4FileHandle h = MP4Read(buildMov(s, "reject_ext").c_str());
    TASK_CHECK(h != MP4_INVALID_FILE_HANDLE);
    TASK_CHECK(!MP4GetVideoTimeCode(h, 1, 0, &scratchTc()));
    MP4Close(h);
    return 0;
}

int reject_tmcd_ctts() {
    MP4LogSetLevel(MP4_LOG_NONE);
    MovSpec s;
    s.videoDeltas = {100, 100};
    s.tcDescs = {{0, 25, 1, 25, false}};
    s.tcChunks = {{{0}, 1000, 1}};
    s.tcCtts = true;
    s.trefIds = {2};
    MP4FileHandle h = MP4Read(buildMov(s, "reject_tcctts").c_str());
    TASK_CHECK(h != MP4_INVALID_FILE_HANDLE);
    TASK_CHECK(!MP4GetVideoTimeCode(h, 1, 0, &scratchTc()));
    MP4Close(h);
    return 0;
}

int reject_then_retry() {
    MP4LogSetLevel(MP4_LOG_NONE);
    MovSpec s;
    s.videoDeltas = {100, 100, 100, 100};
    s.videoEdits = {{50, 0xFFFFFFFFu, 1}, {400, 0, 1}};
    s.tcDescs = {{0, 25, 1, 25, false}};
    s.tcChunks = {{{4242}, 1000, 1}};
    s.trefIds = {2};
    MP4FileHandle h = MP4Read(buildMov(s, "reject_retry").c_str());
    TASK_CHECK(h != MP4_INVALID_FILE_HANDLE);

    MP4VideoTimeCode tc = sentinel();
    TASK_CHECK(!MP4GetVideoTimeCode(h, 1, 10, &tc)); // empty edit
    TASK_CHECK(tc.frameNumber == 0xABABABABABABABABull);

    TASK_CHECK(MP4GetVideoTimeCode(h, 1, 100, &tc)); // works afterwards
    // anchor at media tick 50: 4242 + floor(50*25/1000) = 4243
    TASK_CHECK(tc.frameNumber == 4243);
    TASK_CHECK(std::strcmp(tc.text, "00:02:49:18") == 0);
    MP4Close(h);
    return 0;
}

} // namespace

const struct task_case task_cases[] = {
    {"association", "unique_association",            assoc_unique},
    {"association", "two_tmcd_references_rejected", assoc_two_refs},
    {"association", "invalid_reference_rejected",   assoc_bad_ref},
    {"association", "missing_tref_rejected",        assoc_no_tref},
    {"association", "stsd_description_switch",      assoc_desc_switch},

    {"projection", "bframe_pts_selection",          proj_bframe_pts},
    {"projection", "anchor_stable_within_frame",    proj_anchor_stable},
    {"projection", "video_edit_segments",           proj_video_edits},
    {"projection", "rational_frame_boundaries",     proj_rational_boundary},

    {"counter", "counter_jump_and_raw_read",        counter_jump_and_payload},
    {"counter", "integer_rate_formats",             counter_formats},
    {"counter", "dropframe_2997_boundaries",        counter_dropframe_2997},
    {"counter", "dropframe_5994_boundaries",        counter_dropframe_5994},
    {"counter", "twenty_four_hour_wrap",            counter_wrap24},
    {"counter", "reads_leave_bytes_untouched",      counter_file_unchanged},

    {"reject", "empty_edit_and_past_end",           reject_empty_and_past_end},
    {"reject", "no_counter_coverage",               reject_no_counter_coverage},
    {"reject", "corrupt_sample_tables",             reject_bad_tables},
    {"reject", "non_unit_edit_rate",                reject_rate_two},
    {"reject", "unsupported_descriptions",          reject_bad_descriptions},
    {"reject", "negative_ctts_rejected",            reject_negative_ctts},
    {"reject", "external_data_reference",           reject_external_reference},
    {"reject", "tmcd_ctts_rejected",                reject_tmcd_ctts},
    {"reject", "failure_then_successful_retry",     reject_then_retry}
};

const size_t task_case_count =
    sizeof(task_cases) / sizeof(task_cases[0]);
