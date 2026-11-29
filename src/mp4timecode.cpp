/*
 * The contents of this file are subject to the Mozilla Public
 * License Version 1.1 (the "License"); you may not use this file
 * except in compliance with the License. You may obtain a copy of
 * the License at http://www.mozilla.org/MPL/
 *
 * Software distributed under the License is distributed on an "AS
 * IS" basis, WITHOUT WARRANTY OF ANY KIND, either express or
 * implied. See the License for the specific language governing
 * rights and limitations under the License.
 */

#include "src/impl.h"

#include <cstdio>
#include <cstring>

namespace mp4v2 {
namespace impl {

///////////////////////////////////////////////////////////////////////////////

// Exact, unsigned rational arithmetic. Every time conversion in this file
// stays rational until the single, explicitly documented floor() step; no
// floating point and no premature truncation to an integer tick is used.
struct TcRational {
    uint64_t num;
    uint64_t den; // always strictly positive

    static uint64_t gcd64(uint64_t a, uint64_t b) {
        while (b) {
            uint64_t t = a % b;
            a = b;
            b = t;
        }
        return a ? a : 1;
    }

    static bool mulOverflow(uint64_t a, uint64_t b, uint64_t* result) {
        if (a != 0 && b > UINT64_MAX / a)
            return true;
        *result = a * b;
        return false;
    }

    TcRational() : num(0), den(1) {}

    TcRational(uint64_t n, uint64_t d) {
        if (d == 0)
            throw new EXCEPTION("timecode: zero denominator");
        const uint64_t g = gcd64(n, d);
        num = n / g;
        den = d / g;
    }

    static bool add(const TcRational& a, const TcRational& b, TcRational* out) {
        uint64_t nd, dd;
        if (mulOverflow(a.num, b.den, &nd) ||
                mulOverflow(a.den, b.den, &dd))
            return true;
        uint64_t cross;
        if (mulOverflow(b.num, a.den, &cross))
            return true;
        if (cross > UINT64_MAX - nd)
            return true;
        *out = TcRational(nd + cross, dd);
        return false;
    }

    static bool multiply(const TcRational& a, const TcRational& b,
                         TcRational* out) {
        uint64_t n, d;
        if (mulOverflow(a.num, b.num, &n) ||
                mulOverflow(a.den, b.den, &d))
            return true;
        *out = TcRational(n, d);
        return false;
    }

    // floor(num / den) for an already positive rational
    static uint64_t floorOf(uint64_t n, uint64_t d) {
        return n / d;
    }
};

// schoolbook 64x64 -> 128 bit multiply, portable C++
static void tcMul64(uint64_t a, uint64_t b, uint64_t* hi, uint64_t* lo) {
    const uint64_t aLo = a & 0xFFFFFFFFu;
    const uint64_t aHi = a >> 32;
    const uint64_t bLo = b & 0xFFFFFFFFu;
    const uint64_t bHi = b >> 32;

    const uint64_t ll = aLo * bLo;
    const uint64_t lh = aLo * bHi;
    const uint64_t hl = aHi * bLo;
    const uint64_t hh = aHi * bHi;

    const uint64_t mid = (ll >> 32) + (lh & 0xFFFFFFFFu) +
                         (hl & 0xFFFFFFFFu);
    *hi = hh + (lh >> 32) + (hl >> 32) + (mid >> 32);
    *lo = (mid << 32) | (ll & 0xFFFFFFFFu);
}

// compare two unsigned products without overflowing
static int tcCompareProducts(uint64_t a, uint64_t b,
                             uint64_t c, uint64_t d) {
    uint64_t abHi, abLo, cdHi, cdLo;
    tcMul64(a, b, &abHi, &abLo);
    tcMul64(c, d, &cdHi, &cdLo);
    if (abHi != cdHi)
        return abHi < cdHi ? -1 : 1;
    if (abLo != cdLo)
        return abLo < cdLo ? -1 : 1;
    return 0;
}

static inline int tcCompare(const TcRational& a, const TcRational& b) {
    return tcCompareProducts(a.num, b.den, b.num, a.den);
}

static inline bool tcLess(const TcRational& a, const TcRational& b) {
    return tcCompare(a, b) < 0;
}

static inline bool tcLessEqual(const TcRational& a, const TcRational& b) {
    return tcCompare(a, b) <= 0;
}

// a - b, valid only when a >= b; reports failure on overflow
static bool tcSubtract(const TcRational& a, const TcRational& b,
                       TcRational* out) {
    uint64_t leftNum, rightNum, den;
    if (TcRational::mulOverflow(a.num, b.den, &leftNum) ||
            TcRational::mulOverflow(b.num, a.den, &rightNum) ||
            TcRational::mulOverflow(a.den, b.den, &den))
        return false;
    if (rightNum > leftNum)
        return false;
    *out = TcRational(leftNum - rightNum, den);
    return true;
}

///////////////////////////////////////////////////////////////////////////////

// Parsed QuickTime timecode sample description.
struct TmcdDescription {
    uint32_t flags;
    uint32_t timeScale;
    uint32_t frameDuration;
    uint8_t  numFrames;
    bool     dropFrame;
    bool     wrap24Hour;
};

///////////////////////////////////////////////////////////////////////////////

// Read-only resolver. It walks the existing track/sample/edit structures and
// uses the ordinary sample read path; it never opens, scans or writes the
// file itself.
class MP4VideoTimeCodeReader {
public:
    MP4VideoTimeCodeReader(MP4File& file)
        : m_file(file)
        , m_videoTrack(NULL)
        , m_tcTrack(NULL) {
    }

    bool query(MP4TrackId videoTrackId, MP4Timestamp movieWhen,
               MP4VideoTimeCode* out) {
        if (out == NULL)
            return false;

        m_movieTimeScale = m_file.GetTimeScale();
        if (m_movieTimeScale == 0)
            return false;

        if (!selectTracks(videoTrackId))
            return false;

        MP4SampleId videoSampleId;
        TcRational anchorMovieTime;
        if (!selectVideoFrame(TcRational(movieWhen, m_movieTimeScale),
                              &videoSampleId, &anchorMovieTime))
            return false;

        MP4SampleId counterSampleId;
        TcRational tcMediaTime;
        if (!selectCounterSample(anchorMovieTime,
                                 &counterSampleId, &tcMediaTime))
            return false;

        TmcdDescription desc;
        if (!loadDescription(counterSampleId, &desc))
            return false;

        uint32_t counterValue;
        if (!readCounterValue(counterSampleId, &counterValue))
            return false;

        MP4Timestamp counterDts;
        if (!sampleDts(m_tcTrack, counterSampleId, &counterDts))
            return false;

        uint64_t frameNumber;
        if (!computeFrameNumber(desc, tcMediaTime, counterDts,
                                counterValue, &frameNumber))
            return false;

        char label[16];
        if (!formatLabel(desc, frameNumber, label))
            return false;

        out->videoSampleId     = videoSampleId;
        out->timeCodeTrackId   = m_tcTrack->GetId();
        out->timeCodeSampleId  = counterSampleId;
        out->frameNumber       = frameNumber;
        std::memcpy(out->text, label, sizeof(label));
        return true;
    }

private:
    MP4File&  m_file;
    uint32_t  m_movieTimeScale;
    MP4Track* m_videoTrack;
    MP4Track* m_tcTrack;

    // ---- association -----------------------------------------------------

    bool selectTracks(MP4TrackId videoTrackId) {
        try {
            m_videoTrack = m_file.GetTrack(videoTrackId);
        } catch (...) {
            return false;
        }
        if (m_videoTrack == NULL ||
                !strequal(m_videoTrack->GetType(), MP4_VIDEO_TRACK_TYPE))
            return false;

        if (m_videoTrack->GetTimeScale() == 0)
            return false;

        MP4Atom* trefTmcd =
            m_videoTrack->GetTrakAtom().FindAtom("trak.tref.tmcd");
        if (trefTmcd == NULL)
            return false;

        MP4Integer32Property* countProperty = NULL;
        MP4Integer32Property* idProperty = NULL;
        if (!trefTmcd->FindProperty(
                    "tmcd.entryCount",
                    (MP4Property**)&countProperty) ||
                !trefTmcd->FindProperty(
                    "tmcd.entries.trackId",
                    (MP4Property**)&idProperty))
            return false;

        // exactly one associated timecode track, no more, no less
        if (countProperty->GetCount() != 1 ||
                countProperty->GetValue() != 1)
            return false;

        const MP4TrackId tcTrackId = idProperty->GetValue(0);
        if (tcTrackId == MP4_INVALID_TRACK_ID)
            return false;

        try {
            m_tcTrack = m_file.GetTrack(tcTrackId);
        } catch (...) {
            return false;
        }
        if (m_tcTrack == NULL || m_tcTrack == m_videoTrack)
            return false;

        if (!strequal(m_tcTrack->GetType(), "tmcd"))
            return false;

        if (m_tcTrack->GetTimeScale() == 0)
            return false;

        // negative composition offsets are out of scope on either track
        if (hasNegativeCtts(m_videoTrack) || hasNegativeCtts(m_tcTrack))
            return false;

        // counter coverage is defined on stts DTS intervals; a timecode
        // track carrying its own composition offsets has no defined meaning
        if (hasAnyCttsOffset(m_tcTrack))
            return false;

        if (!tablesAreConsistent(m_videoTrack) ||
                !tablesAreConsistent(m_tcTrack))
            return false;

        return true;
    }

    static bool hasAnyCttsOffset(MP4Track* track) {
        if (track->m_pCttsCountProperty == NULL)
            return false;
        const uint32_t count = track->m_pCttsCountProperty->GetValue();
        for (uint32_t i = 0; i < count; i++) {
            if (track->m_pCttsSampleOffsetProperty->GetValue(i) != 0)
                return true;
        }
        return false;
    }

    static bool hasNegativeCtts(MP4Track* track) {
        if (track->m_pCttsCountProperty == NULL ||
                track->m_pCttsCountProperty->GetValue() == 0)
            return false;

        // version-0 ctts offsets are signed 32-bit values; version-1 uses
        // unsigned offsets and can never be negative
        MP4Atom* ctts =
            track->GetTrakAtom().FindAtom("trak.mdia.minf.stbl.ctts");
        if (ctts != NULL) {
            MP4Integer8Property* versionProperty = NULL;
            if (ctts->FindProperty("*.version",
                                   (MP4Property**)&versionProperty) &&
                    versionProperty != NULL &&
                    versionProperty->GetValue() != 0)
                return false;
        }

        const uint32_t count = track->m_pCttsCountProperty->GetValue();
        for (uint32_t i = 0; i < count; i++) {
            if (track->m_pCttsSampleOffsetProperty->GetValue(i) >
                    static_cast<uint32_t>(INT32_MAX))
                return true;
        }
        return false;
    }

    static bool tablesAreConsistent(MP4Track* track) {
        const uint32_t numSamples = track->GetNumberOfSamples();
        if (numSamples == 0)
            return false;

        // stts entries must account for every sample with a positive delta
        uint64_t sttsSamples = 0;
        const uint32_t numStts = track->m_pSttsCountProperty->GetValue();
        if (numStts == 0)
            return false;
        for (uint32_t i = 0; i < numStts; i++) {
            const uint32_t runCount =
                track->m_pSttsSampleCountProperty->GetValue(i);
            const uint32_t runDelta =
                track->m_pSttsSampleDeltaProperty->GetValue(i);
            if (runCount == 0 || runDelta == 0)
                return false;
            sttsSamples += runCount;
            if (sttsSamples > numSamples)
                return false;
        }
        if (sttsSamples != numSamples)
            return false;

        // every stsc description index must resolve to an stsd entry
        MP4Atom* stsd =
            track->GetTrakAtom().FindAtom("trak.mdia.minf.stbl.stsd");
        if (stsd == NULL)
            return false;
        const uint32_t numDescriptions = stsd->GetNumberOfChildAtoms();
        if (numDescriptions == 0)
            return false;

        const uint32_t numStsc = track->m_pStscCountProperty->GetValue();
        if (numStsc == 0)
            return false;
        for (uint32_t i = 0; i < numStsc; i++) {
            const uint32_t descIndex =
                track->m_pStscSampleDescrIndexProperty->GetValue(i);
            if (descIndex == 0 || descIndex > numDescriptions)
                return false;
        }
        return true;
    }

    // ---- raw sample timing ----------------------------------------------

    // DTS and duration of a 1-based sample, straight from stts.
    bool sampleDtsAndDuration(MP4Track* track, MP4SampleId sampleId,
                               MP4Timestamp* dts, MP4Duration* duration) {
        if (sampleId == MP4_INVALID_SAMPLE_ID)
            return false;

        const uint32_t numStts = track->m_pSttsCountProperty->GetValue();
        MP4SampleId runFirst = 1;
        MP4Timestamp elapsed = 0;

        for (uint32_t i = 0; i < numStts; i++) {
            const uint32_t runCount =
                track->m_pSttsSampleCountProperty->GetValue(i);
            const uint32_t runDelta =
                track->m_pSttsSampleDeltaProperty->GetValue(i);
            if (sampleId < runFirst + runCount) {
                const uint32_t offset = sampleId - runFirst;
                *dts = elapsed + static_cast<MP4Timestamp>(offset) * runDelta;
                *duration = runDelta;
                return true;
            }
            runFirst += runCount;
            elapsed += static_cast<MP4Timestamp>(runCount) * runDelta;
        }
        return false;
    }

    bool sampleDts(MP4Track* track, MP4SampleId sampleId,
                   MP4Timestamp* dts) {
        MP4Duration duration;
        return sampleDtsAndDuration(track, sampleId, dts, &duration);
    }

    MP4Duration sampleCtts(MP4Track* track, MP4SampleId sampleId) {
        if (track->m_pCttsCountProperty == NULL ||
                track->m_pCttsCountProperty->GetValue() == 0)
            return 0;
        return track->GetSampleRenderingOffset(sampleId);
    }

    // ---- edit lists ------------------------------------------------------

    struct EditEntry {
        MP4Duration segmentDuration; // track timescale units
        int64_t      mediaTime;      // -1 marks an empty edit
        int16_t      mediaRate;
    };

    bool loadEdits(MP4Track* track, vector<EditEntry>* entries) {
        entries->clear();
        if (track->m_pElstCountProperty == NULL)
            return true; // no edit list: media starts at time zero

        const uint32_t count = track->m_pElstCountProperty->GetValue();
        if (count == 0)
            return true;

        const bool wideMediaTime =
            track->m_pElstMediaTimeProperty->GetType() == Integer64Property;

        for (uint32_t i = 0; i < count; i++) {
            EditEntry entry;
            entry.segmentDuration =
                track->m_pElstDurationProperty->GetValue(i);
            entry.mediaRate =
                static_cast<int16_t>(track->m_pElstRateProperty->GetValue(i));

            const uint64_t rawMediaTime =
                track->m_pElstMediaTimeProperty->GetValue(i);
            if (wideMediaTime) {
                if (rawMediaTime == UINT64_MAX)
                    entry.mediaTime = -1;
                else if (rawMediaTime >
                         static_cast<uint64_t>(INT64_MAX))
                    return false;
                else
                    entry.mediaTime = static_cast<int64_t>(rawMediaTime);
            } else {
                if (rawMediaTime == UINT32_MAX)
                    entry.mediaTime = -1;
                else
                    entry.mediaTime = static_cast<int64_t>(rawMediaTime);
            }

            if (entry.segmentDuration == 0)
                return false;                       // malformed table
            if (entry.mediaRate != 1)
                return false;                       // dwell/other rates unsupported
            if (entry.mediaTime < 0 && entry.mediaTime != -1)
                return false;                       // only empty-edit -1 allowed
            entries->push_back(entry);
        }
        return true;
    }

    // ---- video frame selection (PTS based) -------------------------------

    bool selectVideoFrame(const TcRational& movieWhen,
                          MP4SampleId* videoSampleId,
                          TcRational* anchorMovieTime) {
        vector<EditEntry> edits;
        if (!loadEdits(m_videoTrack, &edits))
            return false;

        const uint32_t trackTimeScale = m_videoTrack->GetTimeScale();
        const uint32_t numSamples = m_videoTrack->GetNumberOfSamples();

        TcRational editStart(0, 1);

        if (edits.empty()) {
            // no edits: track media time zero maps to movie time zero
            return pickVideoFrame(TcRational(0, 1), movieWhen,
                                  trackTimeScale, numSamples,
                                  TcRational(0, 1),
                                  videoSampleId, anchorMovieTime);
        }

        for (uint32_t e = 0; e < edits.size(); e++) {
            TcRational editDuration(edits[e].segmentDuration, trackTimeScale);
            TcRational editEnd;
            if (TcRational::add(editStart, editDuration, &editEnd))
                return false;

            // half-open segment [editStart, editEnd)
            if (tcLess(movieWhen, editEnd)) {
                if (edits[e].mediaTime == -1)
                    return false; // query lands in an empty edit

                TcRational mediaStart(edits[e].mediaTime, trackTimeScale);
                return pickVideoFrame(editStart, movieWhen,
                                      trackTimeScale, numSamples,
                                      mediaStart,
                                      videoSampleId, anchorMovieTime);
            }
            editStart = editEnd;
        }
        return false; // after the visible track timeline
    }

    bool pickVideoFrame(const TcRational& editStart,
                        const TcRational& movieWhen,
                        uint32_t trackTimeScale,
                        uint32_t numSamples,
                        const TcRational& editMediaStart,
                        MP4SampleId* videoSampleId,
                        TcRational* anchorMovieTime) {
        TcRational localOffset;
        if (!tcSubtract(movieWhen, editStart, &localOffset))
            return false;

        TcRational mediaWhen;
        if (TcRational::add(editMediaStart, localOffset, &mediaWhen))
            return false;

        for (MP4SampleId sid = 1; sid <= numSamples; sid++) {
            MP4Timestamp dts;
            MP4Duration duration;
            if (!sampleDtsAndDuration(m_videoTrack, sid, &dts, &duration))
                return false;

            const MP4Duration ctts = sampleCtts(m_videoTrack, sid);
            if (dts > UINT64_MAX - ctts)
                return false;
            const MP4Timestamp ptsStart = dts + ctts;
            if (duration > UINT64_MAX - ptsStart)
                return false;

            const TcRational frameStart(ptsStart, trackTimeScale);
            const TcRational frameEnd(ptsStart + duration, trackTimeScale);

            // display intervals are guaranteed non-overlapping inside an edit
            if (tcLessEqual(frameStart, mediaWhen) &&
                    tcLess(mediaWhen, frameEnd)) {
                *videoSampleId = sid;

                // anchor at the left end of the frame's *visible* interval,
                // so every query inside the same frame yields one answer
                TcRational startInEdit(0, 1);
                if (tcLess(editMediaStart, frameStart)) {
                    if (!tcSubtract(frameStart, editMediaStart,
                                    &startInEdit))
                        return false;
                }

                TcRational anchor;
                if (TcRational::add(editStart, startInEdit, &anchor))
                    return false;
                *anchorMovieTime = anchor;
                return true;
            }
        }
        return false; // edit points outside every sample
    }

    // ---- timecode counter selection --------------------------------------

    bool selectCounterSample(const TcRational& anchorMovieTime,
                             MP4SampleId* counterSampleId,
                             TcRational* tcMediaTime) {
        vector<EditEntry> edits;
        if (!loadEdits(m_tcTrack, &edits))
            return false;

        const uint32_t trackTimeScale = m_tcTrack->GetTimeScale();
        const uint32_t numSamples = m_tcTrack->GetNumberOfSamples();

        TcRational mediaStart(0, 1);

        if (!edits.empty()) {
            TcRational editStart(0, 1);
            bool covered = false;
            for (uint32_t e = 0; e < edits.size(); e++) {
                TcRational editDuration(edits[e].segmentDuration,
                                        trackTimeScale);
                TcRational editEnd;
                if (TcRational::add(editStart, editDuration, &editEnd))
                    return false;

                if (tcLess(anchorMovieTime, editEnd)) {
                    if (edits[e].mediaTime == -1)
                        return false; // empty edit at the anchor position
                    mediaStart = TcRational(edits[e].mediaTime,
                                            trackTimeScale);
                    TcRational local;
                    if (!tcSubtract(anchorMovieTime, editStart, &local))
                        return false;
                    if (TcRational::add(mediaStart, local, tcMediaTime))
                        return false;
                    covered = true;
                    break;
                }
                editStart = editEnd;
            }
            if (!covered)
                return false;
        } else {
            // no edits: media time zero maps to movie time zero
            *tcMediaTime = anchorMovieTime;
        }

        for (MP4SampleId sid = 1; sid <= numSamples; sid++) {
            MP4Timestamp dts;
            MP4Duration duration;
            if (!sampleDtsAndDuration(m_tcTrack, sid, &dts, &duration))
                return false;
            if (duration > UINT64_MAX - dts)
                return false;

            const TcRational sampleStart(dts, trackTimeScale);
            const TcRational sampleEnd(dts + duration, trackTimeScale);
            if (tcLessEqual(sampleStart, *tcMediaTime) &&
                    tcLess(*tcMediaTime, sampleEnd)) {
                *counterSampleId = sid;
                return true;
            }
        }
        return false; // no counter covers the anchor
    }

    // ---- description and payload -----------------------------------------

    bool loadDescription(MP4SampleId counterSampleId,
                         TmcdDescription* desc) {
        const uint32_t stscIndex =
            m_tcTrack->GetSampleStscIndex(counterSampleId);
        const uint32_t stsdIndex =
            m_tcTrack->m_pStscSampleDescrIndexProperty->GetValue(stscIndex);

        MP4Atom* stsd =
            m_tcTrack->GetTrakAtom().FindAtom(
                "trak.mdia.minf.stbl.stsd");
        if (stsd == NULL || stsdIndex == 0 ||
                stsdIndex > stsd->GetNumberOfChildAtoms())
            return false;

        MP4Atom* entry = stsd->GetChildAtom(stsdIndex - 1);
        if (entry == NULL || !strequal(entry->GetType(), "tmcd"))
            return false;

        MP4Integer16Property* drefProperty = NULL;
        MP4Integer32Property* flagsProperty = NULL;
        MP4Integer32Property* tsProperty = NULL;
        MP4Integer32Property* fdProperty = NULL;
        MP4Integer8Property*  nfProperty = NULL;

        if (!entry->FindProperty("*.dataReferenceIndex",
                                 (MP4Property**)&drefProperty) ||
                !entry->FindProperty("*.flags",
                                     (MP4Property**)&flagsProperty) ||
                !entry->FindProperty("*.timeScale",
                                     (MP4Property**)&tsProperty) ||
                !entry->FindProperty("*.frameDuration",
                                     (MP4Property**)&fdProperty) ||
                !entry->FindProperty("*.numFrames",
                                     (MP4Property**)&nfProperty))
            return false;

        if (!dataReferenceIsLocal(drefProperty->GetValue()))
            return false;

        desc->flags         = flagsProperty->GetValue();
        desc->timeScale     = tsProperty->GetValue();
        desc->frameDuration = fdProperty->GetValue();
        desc->numFrames     = nfProperty->GetValue();

        // Strict QuickTime layout (22 bytes) is authoritative when its
        // structural fields are usable; a valid-but-unsupported strict
        // description is rejected outright, never reinterpreted.
        if (descriptionStructurallyValid(*desc))
            return validateDescriptionRates(*desc);

        // Some writers place an extra u32 between flags and timeScale; accept
        // that shifted layout only when the strict layout is structurally
        // unusable and the shifted bytes fully validate.
        return loadShiftedDescription(entry, desc);
    }

    static bool descriptionStructurallyValid(const TmcdDescription& desc) {
        if (desc.timeScale == 0 || desc.frameDuration == 0 ||
                desc.numFrames == 0)
            return false;
        if (desc.flags & ~0xE0000000u)
            return false;
        // counter (non-timecode) samples are out of scope
        if (desc.flags & 0x80000000u)
            return false;
        return true;
    }

    bool validateDescriptionRates(TmcdDescription& desc) {
        desc.wrap24Hour = (desc.flags & 0x40000000u) != 0;
        desc.dropFrame  = (desc.flags & 0x20000000u) != 0;

        if (desc.dropFrame) {
            const bool df2997 =
                desc.timeScale == 30000u &&
                desc.frameDuration == 1001u &&
                desc.numFrames == 30u;
            const bool df5994 =
                desc.timeScale == 60000u &&
                desc.frameDuration == 1001u &&
                desc.numFrames == 60u;
            return df2997 || df5994;
        }

        // integer frame rate: timeScale / frameDuration == numFrames
        uint64_t product;
        if (TcRational::mulOverflow(desc.frameDuration,
                                    desc.numFrames, &product) ||
                product != desc.timeScale)
            return false;
        switch (desc.numFrames) {
            case 24:
            case 25:
            case 30:
            case 50:
            case 60:
                return true;
            default:
                return false;
        }
    }

    // Shifted variant: 8-byte atom header, then reserved(6), dref(2),
    // flags(4), an extra u32, timeScale(4), frameDuration(4), numFrames(1),
    // reserved(1) -- 34 bytes total. The bytes are pulled through the file's
    // ordinary sample-file IO; nothing is opened or rescanned.
    bool loadShiftedDescription(MP4Atom* entry, TmcdDescription* desc) {
        const uint64_t start = entry->GetStart();
        const uint64_t end = entry->GetEnd();
        if (end < start || end - start < 34)
            return false;

        uint8_t bytes[34];
        try {
            const uint64_t oldPos = m_file.GetPosition();
            m_file.SetPosition(start);
            m_file.ReadBytes(bytes, sizeof(bytes));
            m_file.SetPosition(oldPos);
        } catch (...) {
            return false;
        }

        const uint16_t dref =
            static_cast<uint16_t>((bytes[14] << 8) | bytes[15]);
        if (!dataReferenceIsLocal(dref))
            return false;

        desc->flags         = readBe32(bytes + 16);
        desc->timeScale     = readBe32(bytes + 24);
        desc->frameDuration = readBe32(bytes + 28);
        desc->numFrames     = bytes[32];

        if (!descriptionStructurallyValid(*desc))
            return false;
        return validateDescriptionRates(*desc);
    }

    static uint32_t readBe32(const uint8_t* p) {
        return (static_cast<uint32_t>(p[0]) << 24) |
               (static_cast<uint32_t>(p[1]) << 16) |
               (static_cast<uint32_t>(p[2]) << 8) |
               static_cast<uint32_t>(p[3]);
    }

    bool dataReferenceIsLocal(uint32_t dataReferenceIndex) {
        if (dataReferenceIndex == 0)
            return false;
        MP4Atom* dref =
            m_tcTrack->GetTrakAtom().FindAtom(
                "trak.mdia.minf.dinf.dref");
        if (dref == NULL ||
                dataReferenceIndex > dref->GetNumberOfChildAtoms())
            return false;
        MP4Atom* url = dref->GetChildAtom(dataReferenceIndex - 1);
        if (url == NULL || !strequal(url->GetType(), "url "))
            return false;
        // self-contained entries carry flag bit 0 and no location string
        return (url->GetFlags() & 1u) != 0;
    }

    bool readCounterValue(MP4SampleId counterSampleId,
                          uint32_t* counterValue) {
        uint8_t* buffer = NULL;
        uint32_t size = 0;
        try {
            m_file.ReadSample(m_tcTrack->GetId(), counterSampleId,
                              &buffer, &size, NULL, NULL, NULL, NULL);
        } catch (...) {
            return false;
        }
        if (buffer == NULL || size != 4) {
            if (buffer)
                MP4Free(buffer);
            return false;
        }
        *counterValue =
            (static_cast<uint32_t>(buffer[0]) << 24) |
            (static_cast<uint32_t>(buffer[1]) << 16) |
            (static_cast<uint32_t>(buffer[2]) << 8) |
            static_cast<uint32_t>(buffer[3]);
        MP4Free(buffer);
        return true;
    }

    // ---- frame number and label ------------------------------------------

    bool computeFrameNumber(const TmcdDescription& desc,
                            const TcRational& tcMediaTime,
                            MP4Timestamp counterDts,
                            uint32_t counterValue,
                            uint64_t* frameNumber) {
        const uint32_t tcTimeScale = m_tcTrack->GetTimeScale();

        // media time in tmcd track ticks (kept rational)
        TcRational mediaTicks;
        if (TcRational::multiply(tcMediaTime,
                                 TcRational(tcTimeScale, 1), &mediaTicks))
            return false;

        // distance of the anchor from the counter sample's DTS
        const TcRational counterStart(counterDts, 1);
        if (tcLess(mediaTicks, counterStart))
            return false;
        TcRational delta;
        if (!tcSubtract(mediaTicks, counterStart, &delta))
            return false;

        // floor(delta * desc.timeScale / (tcTimeScale * desc.frameDuration))
        uint64_t numerator;
        uint64_t denominator;
        if (TcRational::mulOverflow(delta.num, desc.timeScale, &numerator) ||
                TcRational::mulOverflow(delta.den, tcTimeScale,
                                        &denominator) ||
                TcRational::mulOverflow(denominator, desc.frameDuration,
                                        &denominator))
            return false;

        const uint64_t framesAfter =
            TcRational::floorOf(numerator, denominator);

        if (framesAfter > UINT64_MAX - counterValue)
            return false;
        *frameNumber = counterValue + framesAfter;
        return true;
    }

    static bool formatLabel(const TmcdDescription& desc,
                            uint64_t frameNumber, char* label) {
        uint64_t hours;
        uint64_t minutes;
        uint64_t seconds;
        uint64_t frames;

        if (desc.dropFrame) {
            const uint32_t nominalFps = desc.numFrames; // 30 or 60
            const uint64_t dropFrames = nominalFps / 15u; // 2 or 4
            const uint64_t firstMinuteFrames = nominalFps * 60u;
            const uint64_t framesPerMinute =
                firstMinuteFrames - dropFrames;
            const uint64_t framesPer10Minutes =
                firstMinuteFrames + 9u * framesPerMinute;
            const uint64_t framesPerDay = framesPer10Minutes * 144u;

            uint64_t n = frameNumber;
            if (desc.wrap24Hour)
                n %= framesPerDay;
            else if (n >= framesPerDay)
                return false; // hours would exceed two digits

            // minute zero keeps all its frames; each later minute drops
            // the first "dropFrames" frame numbers
            const uint64_t tenMinuteBlocks = n / framesPer10Minutes;
            const uint64_t rest = n % framesPer10Minutes;

            uint64_t minuteInBlock;
            uint64_t frameInMinute;
            if (rest < firstMinuteFrames) {
                minuteInBlock = 0;
                frameInMinute = rest;
            } else {
                const uint64_t later = rest - firstMinuteFrames;
                minuteInBlock = 1 + later / framesPerMinute;
                frameInMinute = later % framesPerMinute + dropFrames;
            }

            const uint64_t totalMinutes =
                tenMinuteBlocks * 10u + minuteInBlock;
            hours   = totalMinutes / 60u;
            minutes = totalMinutes % 60u;
            seconds = frameInMinute / nominalFps;
            frames  = frameInMinute % nominalFps;
        } else {
            const uint64_t fps = desc.numFrames;
            const uint64_t framesPerDay = fps * 86400u;

            uint64_t n = frameNumber;
            if (desc.wrap24Hour)
                n %= framesPerDay;
            else if (n >= framesPerDay)
                return false; // hours would exceed two digits

            frames  = n % fps;
            uint64_t totalSeconds = n / fps;
            seconds = totalSeconds % 60u;
            uint64_t totalMinutes = totalSeconds / 60u;
            minutes = totalMinutes % 60u;
            hours   = totalMinutes / 60u;
        }

        if (hours > 99 || minutes > 59 || seconds > 59 ||
                frames >= desc.numFrames)
            return false;

        const char frameSeparator = desc.dropFrame ? ';' : ':';
        const int written = std::snprintf(
            label, 16, "%02llu:%02llu:%02llu%c%02llu",
            static_cast<unsigned long long>(hours),
            static_cast<unsigned long long>(minutes),
            static_cast<unsigned long long>(seconds),
            frameSeparator,
            static_cast<unsigned long long>(frames));
        return written > 0 && written < 16;
    }
};

///////////////////////////////////////////////////////////////////////////////

}} // namespace mp4v2::impl

using namespace mp4v2::impl;

extern "C" {

bool MP4GetVideoTimeCode(
    MP4FileHandle     hFile,
    MP4TrackId        videoTrack,
    MP4Timestamp      movieWhen,
    MP4VideoTimeCode* out )
{
    if (!MP4_IS_VALID_FILE_HANDLE(hFile) || out == NULL)
        return false;

    try {
        MP4VideoTimeCodeReader reader(*static_cast<MP4File*>(hFile));
        return reader.query(videoTrack, movieWhen, out);
    }
    catch (Exception* x) {
        mp4v2::impl::log.errorf(*x);
        delete x;
    }
    catch (...) {
        mp4v2::impl::log.errorf("%s: failed", __FUNCTION__);
    }
    return false;
}

} // extern "C"
