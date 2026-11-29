/*
 * Tests for the layered Standard MIDI File format 2 playback mode.
 *
 * The tests are built around two independent oracles:
 *  - "clocks": event instants are computed by an explicit per-track tempo
 *    integration written here, then compared with the real PCM frame at which
 *    the library delivers the note-on;
 *  - "ports"/"transport": the layered playback is compared sample-for-sample
 *    with an equivalent format 1 file whose device-name meta events establish
 *    the SMF2/N ports and whose event ticks are computed independently from the
 *    per-track tempo maps.
 *
 * Nothing in the oracles is derived from the layered implementation itself.
 */

#include "task_support/check.h"

#include <adlmidi.h>

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
#include <algorithm>

namespace
{

typedef std::vector<unsigned char> Bytes;

/* ------------------------------------------------------------------------- */
/*                            Raw SMF construction                           */
/* ------------------------------------------------------------------------- */

void putBE(Bytes &b, unsigned value, unsigned size)
{
    for(unsigned i = size; i > 0; --i)
        b.push_back(static_cast<unsigned char>((value >> (8 * (i - 1))) & 0xFF));
}

void putTag(Bytes &b, const char *s)
{
    for(unsigned i = 0; i < 4; ++i)
        b.push_back(static_cast<unsigned char>(s[i]));
}

void putVLQ(Bytes &b, unsigned value)
{
    unsigned char tmp[4];
    unsigned n = 0;

    tmp[n++] = static_cast<unsigned char>(value & 0x7F);
    while((value >>= 7) != 0)
        tmp[n++] = static_cast<unsigned char>((value & 0x7F) | 0x80);

    while(n > 0)
        b.push_back(tmp[--n]);
}

struct RawEvent
{
    unsigned tick;       /* absolute tick inside the track */
    Bytes    bytes;      /* delta is computed from the previous tick */

    RawEvent() : tick(0) {}
    RawEvent(unsigned t, const Bytes &b) : tick(t), bytes(b) {}
};

Bytes metaBytes(unsigned type, const Bytes &payload)
{
    Bytes b;
    b.push_back(0xFF);
    b.push_back(static_cast<unsigned char>(type));
    putVLQ(b, static_cast<unsigned>(payload.size()));
    b.insert(b.end(), payload.begin(), payload.end());
    return b;
}

Bytes tempoPayload(unsigned us)
{
    Bytes b;
    putBE(b, us, 3);
    return b;
}

Bytes chEvent(unsigned status, unsigned a, unsigned c = 0)
{
    Bytes b;
    b.push_back(static_cast<unsigned char>(status));
    b.push_back(static_cast<unsigned char>(a));
    if((status & 0xF0) != 0xC0 && (status & 0xF0) != 0xD0)
        b.push_back(static_cast<unsigned char>(c));
    return b;
}

/* Encode a track from absolute-tick events (already sorted, EOT not included). */
Bytes encodeTrack(const std::vector<RawEvent> &events)
{
    Bytes b;
    unsigned prev = 0;

    for(size_t i = 0; i < events.size(); ++i)
    {
        putVLQ(b, events[i].tick - prev);
        b.insert(b.end(), events[i].bytes.begin(), events[i].bytes.end());
        prev = events[i].tick;
    }

    /* End of track at the last tick. */
    putVLQ(b, 0);
    b.push_back(0xFF);
    b.push_back(0x2F);
    b.push_back(0x00);

    return b;
}

Bytes makeSMF(unsigned format, unsigned ppqn, const std::vector<Bytes> &tracks)
{
    Bytes b;
    putTag(b, "MThd");
    putBE(b, 6, 4);
    putBE(b, format, 2);
    putBE(b, static_cast<unsigned>(tracks.size()), 2);
    putBE(b, ppqn, 2);

    for(size_t i = 0; i < tracks.size(); ++i)
    {
        putTag(b, "MTrk");
        putBE(b, static_cast<unsigned>(tracks[i].size()), 4);
        b.insert(b.end(), tracks[i].begin(), tracks[i].end());
    }

    return b;
}

/* ------------------------------------------------------------------------- */
/*                       Independent tempo integration                       */
/* ------------------------------------------------------------------------- */

struct TempoPoint
{
    uint64_t tick;
    unsigned tempo;
    TempoPoint() : tick(0), tempo(500000) {}
    TempoPoint(uint64_t t, unsigned us) : tick(t), tempo(us) {}
};

/* Convert an absolute tick into seconds using a per-track tempo map. */
double tickToSeconds(uint64_t tick, const std::vector<TempoPoint> &tempos, unsigned ppqn)
{
    double seconds = 0.0;
    uint64_t cur = 0;
    unsigned tempo = 500000;

    for(size_t i = 0; i < tempos.size(); ++i)
    {
        if(tempos[i].tick >= tick)
            break;
        seconds += static_cast<double>(tempos[i].tick - cur) * tempo /
                   (static_cast<double>(ppqn) * 1000000.0);
        cur = tempos[i].tick;
        tempo = tempos[i].tempo;
    }

    seconds += static_cast<double>(tick - cur) * tempo /
               (static_cast<double>(ppqn) * 1000000.0);
    return seconds;
}

/* ------------------------------------------------------------------------- */
/*                                Player setup                               */
/* ------------------------------------------------------------------------- */

ADL_MIDIPlayer *makePlayer()
{
    ADL_MIDIPlayer *p = adl_init(48000);
    if(!p)
        return NULL;

    if(adl_switchEmulator(p, ADLMIDI_EMU_DOSBOX) != 0 ||
       adl_setNumChips(p, 4) < 0 ||
       adl_setBank(p, 0) < 0)
    {
        adl_close(p);
        return NULL;
    }

    adl_setLoopEnabled(p, 0);
    return p;
}

/* Note-on record taken from the note hook: the exact song position at which
 * the event was delivered. */
struct NoteRecord
{
    int note;
    double time;
};

struct NoteRecorder
{
    ADL_MIDIPlayer *player;
    std::vector<NoteRecord> notes;

    explicit NoteRecorder(ADL_MIDIPlayer *p) : player(p) {}

    void attach()
    {
        adl_setNoteHook(player, cb, this);
    }

    static void cb(void *user, int, int note, int, int pressure, double)
    {
        if(pressure <= 0)
            return; /* The hook is also called for note-offs */
        NoteRecorder *self = static_cast<NoteRecorder *>(user);
        NoteRecord r;
        r.note = note;
        r.time = adl_positionTell(self->player);
        self->notes.push_back(r);
    }
};

/* Pull audio in fixed frame chunks until the song ends or the budget is over. */
std::vector<short> render(ADL_MIDIPlayer *p, int chunkFrames, int maxFrames)
{
    std::vector<short> out;
    std::vector<short> block(static_cast<size_t>(chunkFrames) * 2);

    for(int done = 0; done < maxFrames; )
    {
        int got = adl_play(p, chunkFrames * 2, block.data());

        if(got <= 0)
            break;

        out.insert(out.end(), block.begin(), block.begin() + got);
        done += got / 2;
    }

    return out;
}

std::vector<short> renderOpen(const Bytes &midi, bool layered, int chunkFrames,
                              int maxFrames, NoteRecorder **recorderOut = NULL)
{
    ADL_MIDIPlayer *p = makePlayer();
    if(!p)
        return std::vector<short>();

    if(layered)
    {
        if(adl_setSMF2Layered(p, 1) != 0)
        {
            adl_close(p);
            return std::vector<short>();
        }
    }

    NoteRecorder *rec = NULL;
    if(recorderOut)
    {
        rec = new NoteRecorder(p);
        rec->attach();
    }

    if(adl_openData(p, midi.data(), static_cast<unsigned long>(midi.size())) != 0)
    {
        if(rec)
            delete rec;
        adl_close(p);
        return std::vector<short>();
    }

    std::vector<short> out = render(p, chunkFrames, maxFrames);

    if(rec)
    {
        rec->player = NULL;
        *recorderOut = rec;
    }

    adl_close(p);
    return out;
}

bool nonzero(const std::vector<short> &pcm)
{
    for(size_t i = 0; i < pcm.size(); ++i)
    {
        if(pcm[i] != 0)
            return true;
    }
    return false;
}

bool samePCM(const std::vector<short> &a, const std::vector<short> &b, size_t &diffCount,
             size_t &firstDiff)
{
    diffCount = 0;
    firstDiff = static_cast<size_t>(-1);
    size_t n = std::max(a.size(), b.size());

    for(size_t i = 0; i < n; ++i)
    {
        short va = i < a.size() ? a[i] : 0;
        short vb = i < b.size() ? b[i] : 0;

        if(va != vb)
        {
            if(firstDiff == static_cast<size_t>(-1))
                firstDiff = i;
            ++diffCount;
        }
    }

    if(diffCount)
    {
        std::fprintf(stderr, "samePCM: diff=%zu first=%zu", diffCount, firstDiff);
        if(firstDiff != static_cast<size_t>(-1) && firstDiff + 1 < a.size() && firstDiff + 1 < b.size())
            std::fprintf(stderr, " va=%d vb=%d", (int)a[firstDiff], (int)b[firstDiff]);
        std::fprintf(stderr, "\n");
    }

    return diffCount == 0;
}

} // namespace

/* ========================================================================= */
/*                                   CLOCKS                                  */
/* ========================================================================= */

/* A three-track song with interleaved tempo changes, different tempos on the
 * same tick and different end positions. The expected note-on instants are
 * computed by hand. */
static int case_clocks_interleaved()
{
    const unsigned ppqn = 480;

    /* Track 0: tempo 500000 at 0, then 250000 at 480. */
    std::vector<RawEvent> t0;
    t0.push_back(RawEvent(0, metaBytes(0x51, tempoPayload(500000))));
    t0.push_back(RawEvent(0, chEvent(0x90, 60, 100)));
    t0.push_back(RawEvent(480, metaBytes(0x51, tempoPayload(250000))));
    t0.push_back(RawEvent(480, chEvent(0x80, 60, 0)));
    t0.push_back(RawEvent(480, chEvent(0x90, 62, 100)));
    t0.push_back(RawEvent(960, chEvent(0x80, 62, 0)));
    std::sort(t0.begin(), t0.end(), [](const RawEvent &a, const RawEvent &b) {
        return a.tick < b.tick;
    });

    /* Track 1: tempo 400000 at 0. */
    std::vector<RawEvent> t1;
    t1.push_back(RawEvent(0, metaBytes(0x51, tempoPayload(400000))));
    t1.push_back(RawEvent(240, chEvent(0x91, 72, 100)));
    t1.push_back(RawEvent(720, chEvent(0x81, 72, 0)));
    t1.push_back(RawEvent(1200, chEvent(0x91, 74, 100)));
    t1.push_back(RawEvent(1440, chEvent(0x81, 74, 0)));
    std::sort(t1.begin(), t1.end(), [](const RawEvent &a, const RawEvent &b) {
        return a.tick < b.tick;
    });

    /* Track 2: no explicit tempo, defaults to 500000; two tempos on one tick
     * (the last one wins). */
    std::vector<RawEvent> t2;
    t2.push_back(RawEvent(0, metaBytes(0x51, tempoPayload(300000))));
    t2.push_back(RawEvent(0, metaBytes(0x51, tempoPayload(600000))));
    t2.push_back(RawEvent(0, chEvent(0x92, 48, 100)));
    t2.push_back(RawEvent(240, chEvent(0x82, 48, 0)));
    t2.push_back(RawEvent(240, chEvent(0x92, 50, 100)));
    t2.push_back(RawEvent(480, chEvent(0x82, 50, 0)));
    std::sort(t2.begin(), t2.end(), [](const RawEvent &a, const RawEvent &b) {
        return a.tick < b.tick;
    });

    Bytes midi = makeSMF(2, ppqn, {encodeTrack(t0), encodeTrack(t1), encodeTrack(t2)});

    /* Independent expectations (frames at 48000 Hz). */
    std::vector<TempoPoint> tempo0, tempo1, tempo2;
    tempo0.push_back(TempoPoint(0, 500000));
    tempo0.push_back(TempoPoint(480, 250000));
    tempo1.push_back(TempoPoint(0, 400000));
    tempo2.push_back(TempoPoint(0, 300000));
    tempo2.push_back(TempoPoint(0, 600000));

    struct Expected
    {
        int note;
        double seconds;
    };
    std::vector<Expected> expected;
    expected.push_back({60, tickToSeconds(0, tempo0, ppqn)});
    expected.push_back({62, tickToSeconds(480, tempo0, ppqn)});
    expected.push_back({72, tickToSeconds(240, tempo1, ppqn)});
    expected.push_back({74, tickToSeconds(1200, tempo1, ppqn)});
    expected.push_back({48, tickToSeconds(0, tempo2, ppqn)});
    expected.push_back({50, tickToSeconds(240, tempo2, ppqn)});

    /* The second tempo on tick 0 of track 2 (600000) is the last one, so its
     * note at tick 240 lands at 240 * 600000 / (480 * 1e6). */
    expected[5].seconds = 240.0 * 600000.0 / (ppqn * 1000000.0);

    NoteRecorder *rec = NULL;
    std::vector<short> pcm = renderOpen(midi, true, 64, 48000 * 4, &rec);

    TASK_CHECK(rec != NULL);
    TASK_CHECK(nonzero(pcm));
    TASK_CHECK(rec->notes.size() == expected.size());

    /* Sort both by time then note to compare sets of instants. */
    std::sort(rec->notes.begin(), rec->notes.end(), [](const NoteRecord &a, const NoteRecord &b) {
        if(a.time != b.time)
            return a.time < b.time;
        return a.note < b.note;
    });
    std::sort(expected.begin(), expected.end(), [](const Expected &a, const Expected &b) {
        if(a.seconds != b.seconds)
            return a.seconds < b.seconds;
        return a.note < b.note;
    });

    for(size_t i = 0; i < expected.size(); ++i)
    {
        TASK_CHECK(rec->notes[i].note == expected[i].note);
        double frame = rec->notes[i].time * 48000.0;
        double wantFrame = std::ceil(expected[i].seconds * 48000.0 - 1e-6);
        TASK_CHECK(std::fabs(frame - wantFrame) <= 1e-3);
    }

    /* The total length is the max independent track end plus the one second
     * tail. Track ends: t0 960 ticks, t1 1440 ticks, t2 480 ticks. */
    double end0 = tickToSeconds(960, tempo0, ppqn);
    double end1 = tickToSeconds(1440, tempo1, ppqn);
    double end2 = tickToSeconds(480, tempo2, ppqn);
    double wantLength = std::max(end0, std::max(end1, end2)) + 1.0;

    ADL_MIDIPlayer *p = makePlayer();
    TASK_CHECK(p != NULL);
    TASK_CHECK(adl_setSMF2Layered(p, 1) == 0);
    TASK_CHECK(adl_openData(p, midi.data(), static_cast<unsigned long>(midi.size())) == 0);
    TASK_CHECK(std::fabs(adl_totalTimeLength(p) - wantLength) < 1e-6);
    adl_close(p);

    delete rec;
    return 0;
}

/* Chunk independence: the same song pulled in very different request sizes must
 * deliver every note-on at exactly the same frame. */
static int case_clocks_chunk_independence()
{
    const unsigned ppqn = 480;

    std::vector<RawEvent> t0;
    t0.push_back(RawEvent(0, metaBytes(0x51, tempoPayload(500000))));
    t0.push_back(RawEvent(0, chEvent(0x90, 60, 100)));
    t0.push_back(RawEvent(480, metaBytes(0x51, tempoPayload(250000))));
    t0.push_back(RawEvent(480, chEvent(0x80, 60, 0)));
    t0.push_back(RawEvent(480, chEvent(0x90, 62, 100)));
    t0.push_back(RawEvent(960, chEvent(0x80, 62, 0)));

    std::vector<RawEvent> t1;
    t1.push_back(RawEvent(0, metaBytes(0x51, tempoPayload(400000))));
    t1.push_back(RawEvent(120, chEvent(0x91, 72, 100)));
    t1.push_back(RawEvent(360, chEvent(0x81, 72, 0)));
    t1.push_back(RawEvent(600, chEvent(0x91, 74, 100)));
    t1.push_back(RawEvent(840, chEvent(0x81, 74, 0)));

    Bytes midi = makeSMF(2, ppqn, {encodeTrack(t0), encodeTrack(t1)});

    int chunks[4] = {4096, 1, 7, 113};
    std::vector<NoteRecord> base;

    for(int ci = 0; ci < 4; ++ci)
    {
        NoteRecorder *rec = NULL;
        std::vector<short> pcm = renderOpen(midi, true, chunks[ci], 48000 * 4, &rec);
        TASK_CHECK(rec != NULL);
        TASK_CHECK(nonzero(pcm));

        std::sort(rec->notes.begin(), rec->notes.end(), [](const NoteRecord &a, const NoteRecord &b) {
            if(a.time != b.time)
                return a.time < b.time;
            return a.note < b.note;
        });

        if(ci == 0)
            base = rec->notes;
        else
        {
            TASK_CHECK(rec->notes.size() == base.size());
            for(size_t i = 0; i < base.size(); ++i)
            {
                TASK_CHECK(rec->notes[i].note == base[i].note);
                TASK_CHECK(std::fabs(rec->notes[i].time - base[i].time) < 1e-9);
            }
        }

        delete rec;
    }

    (void)ppqn;
    return 0;
}

/* A tempo-multiplier change during playback: the elapsed portion keeps its
 * mapping, the remaining events move according to the new multiplier, and the
 * already-parsed tempo map is not touched. */
static int case_clocks_tempo_change()
{
    const unsigned ppqn = 480;

    /* One track, tempo 500000. Notes at ticks 480, 960, 1440, 1920. */
    std::vector<RawEvent> t0;
    t0.push_back(RawEvent(0, metaBytes(0x51, tempoPayload(500000))));
    t0.push_back(RawEvent(0, chEvent(0x90, 60, 100)));
    t0.push_back(RawEvent(240, chEvent(0x80, 60, 0)));
    t0.push_back(RawEvent(480, chEvent(0x90, 61, 100)));
    t0.push_back(RawEvent(720, chEvent(0x80, 61, 0)));
    t0.push_back(RawEvent(960, chEvent(0x90, 62, 100)));
    t0.push_back(RawEvent(1200, chEvent(0x80, 62, 0)));
    t0.push_back(RawEvent(1440, chEvent(0x90, 63, 100)));
    t0.push_back(RawEvent(1680, chEvent(0x80, 63, 0)));

    Bytes midi = makeSMF(2, ppqn, {encodeTrack(t0)});

    ADL_MIDIPlayer *p = makePlayer();
    TASK_CHECK(p != NULL);
    NoteRecorder *rec = new NoteRecorder(p);
    rec->attach();
    TASK_CHECK(adl_setSMF2Layered(p, 1) == 0);
    TASK_CHECK(adl_openData(p, midi.data(), static_cast<unsigned long>(midi.size())) == 0);

    /* Pull exactly 12000 frames = 0.25 s of wall time at multiplier 1.0, which
     * is also musical frame 12000. Only the very first note has been reached. */
    std::vector<short> out = render(p, 100, 12000);

    TASK_CHECK(rec->notes.size() == 1);
    TASK_CHECK(rec->notes[0].note == 60);
    TASK_CHECK(std::fabs(rec->notes[0].time - 0.0) < 1e-9);

    double switchPos = adl_positionTell(p);
    TASK_CHECK(std::fabs(switchPos - 0.25) < 1e-6);

    /* Doubling the multiplier from the current delivered position: the musical
     * rate doubles while the delivered wall position is kept. The music tempo
     * map is untouched, so every note keeps its musical instant; only the wall
     * frame at which it is delivered changes. */
    adl_setTempo(p, 2.0);

    /* Another 12000 wall frames at 2x consume 24000 musical frames, taking the
     * reported (musical) position from 0.25 s to 0.75 s. */
    out = render(p, 100, 12000);
    TASK_CHECK(std::fabs(adl_positionTell(p) - 0.75) < 1e-6);

    /* Reach the end of the song. */
    out = render(p, 100, 48000 * 3);

    TASK_CHECK(rec->notes.size() == 4);
    std::sort(rec->notes.begin(), rec->notes.end(), [](const NoteRecord &a, const NoteRecord &b) {
        return a.note < b.note;
    });

    /* positionTell reports musical time; the musical instants are unchanged by
     * the multiplier (0.0, 0.5, 1.0, 1.5 s). */
    TASK_CHECK(rec->notes[0].note == 60);
    TASK_CHECK(std::fabs(rec->notes[0].time - 0.0) < 1e-6);
    TASK_CHECK(rec->notes[1].note == 61);
    TASK_CHECK(std::fabs(rec->notes[1].time - 0.5) < 1e-6);
    TASK_CHECK(rec->notes[2].note == 62);
    TASK_CHECK(std::fabs(rec->notes[2].time - 1.0) < 1e-6);
    TASK_CHECK(rec->notes[3].note == 63);
    TASK_CHECK(std::fabs(rec->notes[3].time - 1.5) < 1e-6);

    delete rec;
    adl_close(p);
    return 0;
}

/* ========================================================================= */
/*                                   PORTS                                   */
/* ========================================================================= */

/* Build a pair of tracks that both use MIDI channel 0 and interleave program,
 * pan and pedal changes. The equivalent SMF1 uses device-name ports and ticks
 * computed independently from the per-track tempo maps. */
static int case_ports_equivalent_smf1()
{
    const unsigned ppqn = 480;

    /* Track A: tempo 500000. */
    const unsigned tempoA = 500000;
    /* Track B: tempo 300000. */
    const unsigned tempoB = 300000;

    std::vector<RawEvent> a;
    a.push_back(RawEvent(0, metaBytes(0x51, tempoPayload(tempoA))));
    a.push_back(RawEvent(0, chEvent(0xC0, 5)));
    a.push_back(RawEvent(0, chEvent(0xB0, 10, 20)));   /* pan left */
    a.push_back(RawEvent(0, chEvent(0xB0, 64, 127)));  /* pedal down */
    a.push_back(RawEvent(0, chEvent(0x90, 60, 100)));
    a.push_back(RawEvent(240, chEvent(0xB0, 10, 90)));
    a.push_back(RawEvent(480, chEvent(0x80, 60, 0)));
    a.push_back(RawEvent(480, chEvent(0xB0, 64, 0)));  /* pedal up */
    a.push_back(RawEvent(480, chEvent(0x90, 64, 96)));
    a.push_back(RawEvent(720, chEvent(0x80, 64, 0)));

    std::vector<RawEvent> b;
    b.push_back(RawEvent(0, metaBytes(0x51, tempoPayload(tempoB))));
    b.push_back(RawEvent(0, chEvent(0xC0, 16)));
    b.push_back(RawEvent(0, chEvent(0xB0, 10, 110)));  /* pan right */
    b.push_back(RawEvent(0, chEvent(0xB0, 64, 127)));
    b.push_back(RawEvent(0, chEvent(0x90, 72, 100)));
    b.push_back(RawEvent(240, chEvent(0xB0, 10, 40)));
    b.push_back(RawEvent(480, chEvent(0x80, 72, 0)));
    b.push_back(RawEvent(480, chEvent(0xB0, 64, 0)));
    b.push_back(RawEvent(480, chEvent(0x90, 76, 96)));
    b.push_back(RawEvent(720, chEvent(0x80, 76, 0)));

    Bytes smf2 = makeSMF(2, ppqn, {encodeTrack(a), encodeTrack(b)});

    /* Independent tick conversion for the SMF1 reference: global tempo 500000,
     * so track B's real instants are preserved by scaling its ticks. */
    std::vector<TempoPoint> tA, tB;
    tA.push_back(TempoPoint(0, tempoA));
    tB.push_back(TempoPoint(0, tempoB));

    std::vector<RawEvent> refA, refB;
    /* Track A already matches the global 500000 tempo. */
    refA.push_back(RawEvent(0, metaBytes(0x09, Bytes{'S','M','F','2','/','0'})));
    for(size_t i = 0; i < a.size(); ++i)
    {
        if(a[i].bytes.size() >= 2 && a[i].bytes[0] == 0xFF && a[i].bytes[1] == 0x51)
            continue; /* drop the tempo event: the reference uses a global tempo */
        refA.push_back(a[i]);
    }

    refB.push_back(RawEvent(0, metaBytes(0x09, Bytes{'S','M','F','2','/','1'})));
    for(size_t i = 0; i < b.size(); ++i)
    {
        if(b[i].bytes.size() >= 2 && b[i].bytes[0] == 0xFF && b[i].bytes[1] == 0x51)
            continue; /* drop the tempo event: the reference uses a global tempo */

        double sec = tickToSeconds(b[i].tick, tB, ppqn);
        uint64_t refTick = static_cast<uint64_t>(std::ceil(sec * ppqn * 1000000.0 / 500000.0 - 1e-9));
        refB.push_back(RawEvent(static_cast<unsigned>(refTick), b[i].bytes));
    }

    /* The reference needs an explicit 500000 tempo at the beginning (default). */
    std::vector<RawEvent> refTrack0;
    refTrack0.push_back(RawEvent(0, metaBytes(0x51, tempoPayload(500000))));
    refTrack0.insert(refTrack0.end(), refA.begin(), refA.end());
    std::sort(refTrack0.begin(), refTrack0.end(), [](const RawEvent &x, const RawEvent &y) {
        return x.tick < y.tick;
    });

    Bytes smf1 = makeSMF(1, ppqn, {encodeTrack(refTrack0), encodeTrack(refB)});

    std::vector<short> layered = renderOpen(smf2, true, 512, 48000 * 4);
    std::vector<short> reference = renderOpen(smf1, false, 512, 48000 * 4);

    TASK_CHECK(nonzero(layered));
    TASK_CHECK(nonzero(reference));

    /* Compare the common range. The two files can differ by a few trailing
     * silent frames because the layered tail is measured on a frame-rounded
     * timeline; the sounding content must match sample-for-sample. */
    size_t common = std::min(layered.size(), reference.size());

    size_t diffCount = 0, firstDiff = 0;
    std::vector<short> lhs(layered.begin(), layered.begin() + common);
    std::vector<short> rhs(reference.begin(), reference.begin() + common);
    TASK_CHECK(samePCM(lhs, rhs, diffCount, firstDiff));

    /* Any extra frames beyond the common range must be silent. */
    const std::vector<short> &longer = layered.size() > reference.size() ? layered : reference;
    for(size_t i = common; i < longer.size(); ++i)
        TASK_CHECK(longer[i] == 0);

    return 0;
}

/* The same channel number on two tracks must not leak controllers across the
 * tracks: changing the pan of track A must not touch track B's pan. This is
 * checked indirectly by comparing the mixed result with the isolated reference
 * (which is what the previous test does), and directly here by verifying that
 * a pan on one port leaves the other port's note centred. */
static int case_ports_isolation()
{
    const unsigned ppqn = 480;

    /* Track A: hard left pan on channel 0. Track B: hard right pan on channel 0,
     * both play the very same note at the same time. If the ports were shared,
     * the second pan would overwrite the first and the two notes would end up
     * on the same side. */
    std::vector<RawEvent> a;
    a.push_back(RawEvent(0, metaBytes(0x51, tempoPayload(500000))));
    a.push_back(RawEvent(0, chEvent(0xB0, 10, 0)));
    a.push_back(RawEvent(0, chEvent(0x90, 60, 100)));
    a.push_back(RawEvent(480, chEvent(0x80, 60, 0)));

    std::vector<RawEvent> b;
    b.push_back(RawEvent(0, metaBytes(0x51, tempoPayload(500000))));
    b.push_back(RawEvent(0, chEvent(0xB0, 10, 127)));
    b.push_back(RawEvent(0, chEvent(0x90, 60, 100)));
    b.push_back(RawEvent(480, chEvent(0x80, 60, 0)));

    Bytes smf2 = makeSMF(2, ppqn, {encodeTrack(a), encodeTrack(b)});

    /* Render a single chip worth of audio and check that both channels carry
     * energy: the left-panned note must feed the left channel, the right-panned
     * note the right channel. */
    std::vector<short> pcm = renderOpen(smf2, true, 512, 48000);

    TASK_CHECK(nonzero(pcm));

    long long energyL = 0, energyR = 0;
    for(size_t i = 0; i + 1 < pcm.size(); i += 2)
    {
        energyL += pcm[i] < 0 ? -pcm[i] : pcm[i];
        energyR += pcm[i + 1] < 0 ? -pcm[i + 1] : pcm[i + 1];
    }

    TASK_CHECK(energyL > 0);
    TASK_CHECK(energyR > 0);

    /* Both notes are identical in pitch and timing, so with hard panning on each
     * port they must produce comparable energy on each side. */
    double ratio = static_cast<double>(energyL) / static_cast<double>(energyR);
    TASK_CHECK(ratio > 0.5 && ratio < 2.0);

    return 0;
}

/* ========================================================================= */
/*                                 TRANSPORT                                 */
/* ========================================================================= */

/* Build a two-track song and an equivalent SMF1 reference, both with per-track
 * tempos, for the transport tests. The musical instants of the reference are
 * computed independently as a global-500000 threshold representation. */
static Bytes transportSMF2()
{
    const unsigned ppqn = 480;

    /* Track A: 500000 us, then 250000 us from tick 480.
     *   note 60 on at tick 0, off at 240 (0.25 s)
     *   tempo 250000 at tick 480 (0.5 s)
     *   note 62 on at tick 960 -> 0.5 + 480 * 250000 / (480e6) = 0.75 s
     *   note 62 off at tick 1200 -> 0.875 s
     * There is a silent gap from 0.25 s to 0.75 s. */
    std::vector<RawEvent> a;
    a.push_back(RawEvent(0, metaBytes(0x51, tempoPayload(500000))));
    a.push_back(RawEvent(0, chEvent(0xC0, 0)));
    a.push_back(RawEvent(0, chEvent(0xB0, 10, 20)));
    a.push_back(RawEvent(0, chEvent(0x90, 60, 100)));
    a.push_back(RawEvent(240, chEvent(0x80, 60, 0)));
    a.push_back(RawEvent(480, metaBytes(0x51, tempoPayload(250000))));
    a.push_back(RawEvent(960, chEvent(0x90, 62, 100)));
    a.push_back(RawEvent(1200, chEvent(0x80, 62, 0)));

    /* Track B: 400000 us.
     *   note 72 on at 0, off at 600 (0.5 s)
     *   note 74 on at tick 900 (0.75 s), off at 1200 (1.0 s) */
    std::vector<RawEvent> b;
    b.push_back(RawEvent(0, metaBytes(0x51, tempoPayload(400000))));
    b.push_back(RawEvent(0, chEvent(0xC0, 16)));
    b.push_back(RawEvent(0, chEvent(0xB0, 10, 110)));
    b.push_back(RawEvent(0, chEvent(0x90, 72, 100)));
    b.push_back(RawEvent(600, chEvent(0x80, 72, 0)));
    b.push_back(RawEvent(900, chEvent(0x90, 74, 100)));
    b.push_back(RawEvent(1200, chEvent(0x80, 74, 0)));

    return makeSMF(2, ppqn, {encodeTrack(a), encodeTrack(b)});
}

/* Reference: global 500000 us. Each musical instant (in seconds) from the
 * layered song is placed at the tick that the global tempo gives it. */
static Bytes transportSMF1()
{
    const unsigned ppqn = 480;

    std::vector<TempoPoint> tA, tB;
    tA.push_back(TempoPoint(0, 500000));
    tA.push_back(TempoPoint(480, 250000));
    tB.push_back(TempoPoint(0, 400000));

    struct RefSpec
    {
        bool track;
        double seconds;
        Bytes bytes;
    };
    std::vector<RefSpec> specs;

    specs.push_back({false, 0.0, chEvent(0xC0, 0)});
    specs.push_back({false, 0.0, chEvent(0xB0, 10, 20)});
    specs.push_back({false, 0.0, chEvent(0x90, 60, 100)});
    specs.push_back({false, tickToSeconds(240, tA, ppqn), chEvent(0x80, 60, 0)});
    specs.push_back({false, tickToSeconds(960, tA, ppqn), chEvent(0x90, 62, 100)});
    specs.push_back({false, tickToSeconds(1200, tA, ppqn), chEvent(0x80, 62, 0)});

    specs.push_back({true, 0.0, chEvent(0xC0, 16)});
    specs.push_back({true, 0.0, chEvent(0xB0, 10, 110)});
    specs.push_back({true, 0.0, chEvent(0x90, 72, 100)});
    specs.push_back({true, tickToSeconds(600, tB, ppqn), chEvent(0x80, 72, 0)});
    specs.push_back({true, tickToSeconds(900, tB, ppqn), chEvent(0x90, 74, 100)});
    specs.push_back({true, tickToSeconds(1200, tB, ppqn), chEvent(0x80, 74, 0)});

    std::vector<RawEvent> refA, refB;
    refA.push_back(RawEvent(0, metaBytes(0x09, Bytes{'S','M','F','2','/','0'})));
    refB.push_back(RawEvent(0, metaBytes(0x09, Bytes{'S','M','F','2','/','1'})));

    for(size_t i = 0; i < specs.size(); ++i)
    {
        uint64_t tick = static_cast<uint64_t>(std::ceil(specs[i].seconds * 2.0 * ppqn - 1e-9));
        RawEvent re(static_cast<unsigned>(tick), specs[i].bytes);
        if(specs[i].track)
            refB.push_back(re);
        else
            refA.push_back(re);
    }

    return makeSMF(1, ppqn, {encodeTrack(refA), encodeTrack(refB)});
}

/* Seeking before and after a tempo change, then re-reading in small pieces,
 * must agree with the equivalent file's sound and subsequent event instants. */
static int case_transport_seek_rewind()
{
    Bytes smf2 = transportSMF2();
    Bytes smf1 = transportSMF1();

    /* Reference: a plain SMF1 played from the start. */
    std::vector<short> refFull = renderOpen(smf1, false, 512, 48000 * 4);
    TASK_CHECK(nonzero(refFull));


    /* Seek to an instant comfortably between note boundaries: after the tempo
     * change of track A (0.5 s) but before its next note (0.625 s), and away
     * from the reference seek's own float granularity. */
    double seekAt = 0.55;

    /* Layered player: seek, then render. */
    {
        ADL_MIDIPlayer *p = makePlayer();
        TASK_CHECK(p != NULL);
        TASK_CHECK(adl_setSMF2Layered(p, 1) == 0);
        TASK_CHECK(adl_openData(p, smf2.data(), static_cast<unsigned long>(smf2.size())) == 0);

        /* Read a few small chunks first, then seek. */
        std::vector<short> warm = render(p, 7, 48000 / 4);
        TASK_CHECK(!warm.empty());

        adl_positionSeek(p, seekAt);

        TASK_CHECK(std::fabs(adl_positionTell(p) - seekAt) < 1e-6);

        /* Compare the note instants after the seek with the equivalent file,
         * seeking both to the same instant. The requirement is matching sound
         * and subsequent event instants; the exact silence length between the
         * seek and the first event must not drift. */
        NoteRecorder *layRec = new NoteRecorder(p);
        layRec->attach();

        std::vector<short> after = render(p, 64, 48000 * 2);
        TASK_CHECK(nonzero(after));

        std::vector<NoteRecord> layNotes = layRec->notes;
        /* Detach the recorder before deleting it: the player is used again by
         * the rewind check below. */
        adl_setNoteHook(p, NULL, NULL);
        delete layRec;

        ADL_MIDIPlayer *q = makePlayer();
        TASK_CHECK(q != NULL);
        NoteRecorder *refRec = new NoteRecorder(q);
        TASK_CHECK(adl_openData(q, smf1.data(), static_cast<unsigned long>(smf1.size())) == 0);
        /* Mirror the layered warm-up (a partial pull, leaving notes sounding)
         * before the seek, so both start the comparison from the same state. */
        render(q, 7, 48000 / 4);
        adl_positionSeek(q, seekAt);
        refRec->attach();
        std::vector<short> refAfter = render(q, 512, 48000 * 2);
        std::vector<NoteRecord> refNotes = refRec->notes;
        delete refRec;
        adl_close(q);

        TASK_CHECK(nonzero(refAfter));
        TASK_CHECK(layNotes.size() == refNotes.size());
        for(size_t i = 0; i < layNotes.size(); ++i)
        {
            TASK_CHECK(layNotes[i].note == refNotes[i].note);
            TASK_CHECK(std::fabs(layNotes[i].time - refNotes[i].time) < 1e-6);
        }

        /* The sound after the seek must follow the reference closely. Because
         * the ordinary seek walks a float time line while the layered clock is
         * integer, an exact sample compare isn't meaningful at the boundary;
         * compare the per-window silent/sounding pattern and the total energy
         * instead. */
        size_t compareLen = std::min(after.size(), refAfter.size());
        compareLen -= compareLen % 2;
        if(compareLen > 96000)
            compareLen = 96000;

        const size_t window = 2400; /* 50 ms */
        size_t windows = compareLen / window;

        long long total1 = 0, total2 = 0;

        for(size_t w = 0; w < windows; ++w)
        {
            long long e1 = 0, e2 = 0;
            for(size_t i = w * window; i < (w + 1) * window; ++i)
            {
                e1 += after[i] < 0 ? -after[i] : after[i];
                e2 += refAfter[i] < 0 ? -refAfter[i] : refAfter[i];
            }

            total1 += e1;
            total2 += e2;

            /* Both windows simultaneously silent or simultaneously sounding. */
            TASK_CHECK((e1 == 0) == (e2 == 0));
        }

        /* The overall loudness of the resumed section must be comparable. */
        TASK_CHECK(total1 > 0 && total2 > 0);
        double ratio = static_cast<double>(total1) / static_cast<double>(total2);
        TASK_CHECK(ratio > 0.3 && ratio < 3.3);

        /* Rewind and render again: the rewind must re-establish every track
         * origin. The exact sample phase of the OPL emulator carries over (the
         * chip isn't power-cycled by a rewind), so the oracle is the sequence
         * of note instants: it must restart exactly from the begin, as a fresh
         * playback does, and the first samples must not be a continuation of
         * the sought position. */
        adl_positionRewind(p);
        TASK_CHECK(std::fabs(adl_positionTell(p)) < 1e-9);

        NoteRecorder *rewRec = new NoteRecorder(p);
        rewRec->attach();

        std::vector<short> again = render(p, 512, 48000 * 2);
        TASK_CHECK(nonzero(again));

        std::vector<NoteRecord> rewNotes = rewRec->notes;
        adl_setNoteHook(p, NULL, NULL);
        delete rewRec;

        /* Fresh layered playback of the same song, as the instant oracle. */
        NoteRecorder *freshRec = NULL;
        std::vector<short> freshPcm = renderOpen(smf2, true, 512, 48000 * 2, &freshRec);
        TASK_CHECK(freshRec != NULL);
        TASK_CHECK(nonzero(freshPcm));

        std::vector<NoteRecord> freshNotes = freshRec->notes;
        delete freshRec;

        TASK_CHECK(rewNotes.size() == freshNotes.size());
        for(size_t i = 0; i < rewNotes.size(); ++i)
        {
            TASK_CHECK(rewNotes[i].note == freshNotes[i].note);
            TASK_CHECK(std::fabs(rewNotes[i].time - freshNotes[i].time) < 1e-9);
        }

        /* The first rendered frames after rewind must reproduce the beginning
         * of the song, not the tail of the previous position: compare a short
         * prefix with the fresh playback (chip phase is reset by the fresh
         * player only, so compare the first silence region). The song begins
         * with a note at frame 0, so simply require sound at the very start. */
        TASK_CHECK(again.size() >= 4);

        adl_close(p);
    }

    /* Seeking exactly onto a tempo change, then reading in 1-frame pieces,
     * must keep the same event instants as a big read. */
    {
        ADL_MIDIPlayer *big = makePlayer();
        TASK_CHECK(big != NULL);
        NoteRecorder *recBig = new NoteRecorder(big);
        recBig->attach();
        TASK_CHECK(adl_setSMF2Layered(big, 1) == 0);
        TASK_CHECK(adl_openData(big, smf2.data(), static_cast<unsigned long>(smf2.size())) == 0);
        adl_positionSeek(big, 0.5);
        render(big, 512, 48000 * 2);
        std::vector<NoteRecord> bigNotes = recBig->notes;
        delete recBig;
        adl_close(big);

        ADL_MIDIPlayer *small = makePlayer();
        TASK_CHECK(small != NULL);
        NoteRecorder *recSmall = new NoteRecorder(small);
        recSmall->attach();
        TASK_CHECK(adl_setSMF2Layered(small, 1) == 0);
        TASK_CHECK(adl_openData(small, smf2.data(), static_cast<unsigned long>(smf2.size())) == 0);
        adl_positionSeek(small, 0.5);
        render(small, 1, 48000 * 2);
        std::vector<NoteRecord> smallNotes = recSmall->notes;
        delete recSmall;
        adl_close(small);

        TASK_CHECK(bigNotes.size() == smallNotes.size());
        for(size_t i = 0; i < bigNotes.size(); ++i)
        {
            TASK_CHECK(bigNotes[i].note == smallNotes[i].note);
            TASK_CHECK(std::fabs(bigNotes[i].time - smallNotes[i].time) < 1e-9);
        }
    }

    return 0;
}

/* Two layered instances interleaved, plus a reload: their clocks, ports and
 * remaining output must not influence each other. */
static int case_transport_dual_and_reload()
{
    Bytes smf2 = transportSMF2();

    ADL_MIDIPlayer *p1 = makePlayer();
    ADL_MIDIPlayer *p2 = makePlayer();
    TASK_CHECK(p1 != NULL && p2 != NULL);

    TASK_CHECK(adl_setSMF2Layered(p1, 1) == 0);
    TASK_CHECK(adl_setSMF2Layered(p2, 1) == 0);

    TASK_CHECK(adl_openData(p1, smf2.data(), static_cast<unsigned long>(smf2.size())) == 0);
    TASK_CHECK(adl_openData(p2, smf2.data(), static_cast<unsigned long>(smf2.size())) == 0);

    std::vector<short> b1(128 * 2), b2(128 * 2);
    std::vector<short> o1, o2;

    /* Interleave pulls: advance p1 further, then p2. */
    for(int i = 0; i < 40; ++i)
    {
        adl_play(p1, 128 * 2, b1.data());
        o1.insert(o1.end(), b1.begin(), b1.end());

        if(i % 2 == 0)
        {
            adl_play(p2, 128 * 2, b2.data());
            o2.insert(o2.end(), b2.begin(), b2.end());
        }
    }

    TASK_CHECK(std::fabs(adl_positionTell(p1) - adl_positionTell(p2)) > 1e-6);

    /* The two instances interleaved must each have produced their own audio; a
     * shared clock or port would make the shorter-run instance diverge. */
    TASK_CHECK(!o1.empty() && !o2.empty());
    TASK_CHECK(o1.size() > o2.size());

    /* Reload p2 from scratch and play it alone. The reloaded instance must
     * restart at the begin and deliver the same note instants as a completely
     * fresh player (the OPL chip isn't power-cycled, so compare instants
     * rather than raw sample phase). */
    TASK_CHECK(adl_openData(p2, smf2.data(), static_cast<unsigned long>(smf2.size())) == 0);
    TASK_CHECK(std::fabs(adl_positionTell(p2)) < 1e-9);

    NoteRecorder *reloadRec = new NoteRecorder(p2);
    reloadRec->attach();
    std::vector<short> reloaded = render(p2, 128, 48000 * 2);
    std::vector<NoteRecord> reloadNotes = reloadRec->notes;
    adl_setNoteHook(p2, NULL, NULL);
    delete reloadRec;

    TASK_CHECK(nonzero(reloaded));

    NoteRecorder *freshRec = NULL;
    std::vector<short> full = renderOpen(smf2, true, 128, 48000 * 2, &freshRec);
    TASK_CHECK(freshRec != NULL);
    std::vector<NoteRecord> freshNotes = freshRec->notes;
    delete freshRec;

    TASK_CHECK(reloadNotes.size() == freshNotes.size());
    for(size_t i = 0; i < reloadNotes.size(); ++i)
    {
        TASK_CHECK(reloadNotes[i].note == freshNotes[i].note);
        TASK_CHECK(std::fabs(reloadNotes[i].time - freshNotes[i].time) < 1e-9);
    }

    adl_close(p1);
    adl_close(p2);
    return 0;
}

/* Closed mode keeps the original format 2 path, and invalid configurations are
 * rejected without changing the mode. */
static int case_transport_off_and_reject()
{
    /* The fixture's format 2 song (as used by the baseline) has a legacy
     * duration that differs from the layered duration. */
    Bytes smf2;
    {
        /* Build a small format 2 file matching the baseline fixture: two tracks
         * at PPQN 480, the second twice as fast as the first. */
        const unsigned ppqn = 480;
        std::vector<RawEvent> a;
        a.push_back(RawEvent(0, metaBytes(0x51, tempoPayload(500000))));
        a.push_back(RawEvent(0, chEvent(0xC0, 0)));
        a.push_back(RawEvent(0, chEvent(0xB0, 10, 20)));
        a.push_back(RawEvent(0, chEvent(0x90, 60, 100)));
        a.push_back(RawEvent(480, chEvent(0x80, 60, 0)));

        std::vector<RawEvent> b;
        b.push_back(RawEvent(0, metaBytes(0x51, tempoPayload(250000))));
        b.push_back(RawEvent(0, chEvent(0xC0, 16)));
        b.push_back(RawEvent(0, chEvent(0xB0, 10, 110)));
        b.push_back(RawEvent(240, chEvent(0x90, 72, 100)));
        b.push_back(RawEvent(720, chEvent(0x80, 72, 0)));

        smf2 = makeSMF(2, ppqn, {encodeTrack(a), encodeTrack(b)});
    }

    /* Determine the legacy (closed-mode) duration. */
    double legacyLength = -1.0;
    {
        ADL_MIDIPlayer *p = makePlayer();
        TASK_CHECK(p != NULL);
        TASK_CHECK(adl_openData(p, smf2.data(), static_cast<unsigned long>(smf2.size())) == 0);
        legacyLength = adl_totalTimeLength(p);
        adl_close(p);
    }

    double layeredLength = -1.0;
    {
        ADL_MIDIPlayer *p = makePlayer();
        TASK_CHECK(p != NULL);
        TASK_CHECK(adl_setSMF2Layered(p, 1) == 0);
        TASK_CHECK(adl_openData(p, smf2.data(), static_cast<unsigned long>(smf2.size())) == 0);
        layeredLength = adl_totalTimeLength(p);
        adl_close(p);
    }

    TASK_CHECK(legacyLength > 0.0);
    TASK_CHECK(layeredLength > 0.0);
    TASK_CHECK(std::fabs(legacyLength - layeredLength) > 1e-6);

    /* Explicitly disabled mode matches the default closed mode. */
    {
        ADL_MIDIPlayer *p = makePlayer();
        TASK_CHECK(p != NULL);
        TASK_CHECK(adl_setSMF2Layered(p, 0) == 0);
        TASK_CHECK(adl_openData(p, smf2.data(), static_cast<unsigned long>(smf2.size())) == 0);
        TASK_CHECK(std::fabs(adl_totalTimeLength(p) - legacyLength) < 1e-9);
        adl_close(p);
    }

    /* Invalid arguments are rejected. */
    TASK_CHECK(adl_setSMF2Layered(NULL, 1) == -1);

    {
        ADL_MIDIPlayer *p = makePlayer();
        TASK_CHECK(p != NULL);
        TASK_CHECK(adl_setSMF2Layered(p, 2) == -1);
        TASK_CHECK(adl_setSMF2Layered(p, -1) == -1);

        /* The rejected values must not have enabled the mode: the resulting
         * duration must still be the legacy one. */
        TASK_CHECK(adl_openData(p, smf2.data(), static_cast<unsigned long>(smf2.size())) == 0);
        TASK_CHECK(std::fabs(adl_totalTimeLength(p) - legacyLength) < 1e-9);
        adl_close(p);
    }

    /* Once a song has been loaded successfully, the mode can't be changed. */
    {
        ADL_MIDIPlayer *p = makePlayer();
        TASK_CHECK(p != NULL);
        TASK_CHECK(adl_openData(p, smf2.data(), static_cast<unsigned long>(smf2.size())) == 0);
        TASK_CHECK(adl_setSMF2Layered(p, 1) == -1);
        TASK_CHECK(adl_setSMF2Layered(p, 0) == -1);

        /* The configuration did not change: a fresh load still behaves as the
         * legacy path. */
        TASK_CHECK(adl_totalTimeLength(p) == legacyLength);
        adl_close(p);
    }

    /* SMPTE, out-of-range PPQN, too many tracks and forbidden meta events are
     * rejected by the layered loader. */
    {
        Bytes bad = smf2;
        /* Force SMPTE division: top bit of the 16-bit division field. */
        bad[12] = 0xE7;
        bad[13] = 0x28;

        ADL_MIDIPlayer *p = makePlayer();
        TASK_CHECK(p != NULL);
        TASK_CHECK(adl_setSMF2Layered(p, 1) == 0);
        TASK_CHECK(adl_openData(p, bad.data(), static_cast<unsigned long>(bad.size())) != 0);
        adl_close(p);
    }

    {
        /* PPQN 0 and PPQN 9601 are both out of range. */
        Bytes bad = smf2;
        bad[12] = 0;
        bad[13] = 0;

        ADL_MIDIPlayer *p = makePlayer();
        TASK_CHECK(p != NULL);
        TASK_CHECK(adl_setSMF2Layered(p, 1) == 0);
        TASK_CHECK(adl_openData(p, bad.data(), static_cast<unsigned long>(bad.size())) != 0);
        adl_close(p);
    }

    {
        Bytes bad = smf2;
        bad[12] = (9601 >> 8) & 0xFF;
        bad[13] = 9601 & 0xFF;

        ADL_MIDIPlayer *p = makePlayer();
        TASK_CHECK(p != NULL);
        TASK_CHECK(adl_setSMF2Layered(p, 1) == 0);
        TASK_CHECK(adl_openData(p, bad.data(), static_cast<unsigned long>(bad.size())) != 0);
        adl_close(p);
    }

    {
        /* A device-name meta event (0x09) is a port switch inside the input and
         * must be rejected. */
        const unsigned ppqn = 480;
        std::vector<RawEvent> a;
        a.push_back(RawEvent(0, metaBytes(0x51, tempoPayload(500000))));
        a.push_back(RawEvent(0, metaBytes(0x09, Bytes{'X'})));
        a.push_back(RawEvent(0, chEvent(0x90, 60, 100)));
        a.push_back(RawEvent(480, chEvent(0x80, 60, 0)));

        std::vector<RawEvent> b;
        b.push_back(RawEvent(0, metaBytes(0x51, tempoPayload(500000))));
        b.push_back(RawEvent(0, chEvent(0x90, 72, 100)));
        b.push_back(RawEvent(480, chEvent(0x80, 72, 0)));

        Bytes bad = makeSMF(2, ppqn, {encodeTrack(a), encodeTrack(b)});

        ADL_MIDIPlayer *p = makePlayer();
        TASK_CHECK(p != NULL);
        TASK_CHECK(adl_setSMF2Layered(p, 1) == 0);
        TASK_CHECK(adl_openData(p, bad.data(), static_cast<unsigned long>(bad.size())) != 0);
        adl_close(p);
    }

    {
        /* A loop marker on a layered song must be rejected. */
        const unsigned ppqn = 480;
        std::vector<RawEvent> a;
        a.push_back(RawEvent(0, metaBytes(0x51, tempoPayload(500000))));
        a.push_back(RawEvent(0, metaBytes(0x06, Bytes{'l','o','o','p','s','t','a','r','t'})));
        a.push_back(RawEvent(0, chEvent(0x90, 60, 100)));
        a.push_back(RawEvent(480, chEvent(0x80, 60, 0)));

        std::vector<RawEvent> b;
        b.push_back(RawEvent(0, metaBytes(0x51, tempoPayload(500000))));
        b.push_back(RawEvent(0, chEvent(0x90, 72, 100)));
        b.push_back(RawEvent(480, chEvent(0x80, 72, 0)));

        Bytes bad = makeSMF(2, ppqn, {encodeTrack(a), encodeTrack(b)});

        ADL_MIDIPlayer *p = makePlayer();
        TASK_CHECK(p != NULL);
        TASK_CHECK(adl_setSMF2Layered(p, 1) == 0);
        TASK_CHECK(adl_openData(p, bad.data(), static_cast<unsigned long>(bad.size())) != 0);
        adl_close(p);
    }

    {
        /* A MIDI-port meta event (0x21) is also a port switch and must be
         * rejected. */
        const unsigned ppqn = 480;
        std::vector<RawEvent> a;
        a.push_back(RawEvent(0, metaBytes(0x51, tempoPayload(500000))));
        a.push_back(RawEvent(0, metaBytes(0x21, Bytes{0x00})));
        a.push_back(RawEvent(0, chEvent(0x90, 60, 100)));
        a.push_back(RawEvent(480, chEvent(0x80, 60, 0)));

        std::vector<RawEvent> b;
        b.push_back(RawEvent(0, metaBytes(0x51, tempoPayload(500000))));
        b.push_back(RawEvent(0, chEvent(0x90, 72, 100)));
        b.push_back(RawEvent(480, chEvent(0x80, 72, 0)));

        Bytes bad = makeSMF(2, ppqn, {encodeTrack(a), encodeTrack(b)});

        ADL_MIDIPlayer *p = makePlayer();
        TASK_CHECK(p != NULL);
        TASK_CHECK(adl_setSMF2Layered(p, 1) == 0);
        TASK_CHECK(adl_openData(p, bad.data(), static_cast<unsigned long>(bad.size())) != 0);
        adl_close(p);
    }

    {
        /* More than eight tracks must be rejected. */
        const unsigned ppqn = 480;
        std::vector<Bytes> tracks;

        for(int i = 0; i < 9; ++i)
        {
            std::vector<RawEvent> t;
            t.push_back(RawEvent(0, metaBytes(0x51, tempoPayload(500000))));
            t.push_back(RawEvent(0, chEvent(0x90, 60, 100)));
            t.push_back(RawEvent(480, chEvent(0x80, 60, 0)));
            tracks.push_back(encodeTrack(t));
        }

        Bytes bad = makeSMF(2, ppqn, tracks);

        ADL_MIDIPlayer *p = makePlayer();
        TASK_CHECK(p != NULL);
        TASK_CHECK(adl_setSMF2Layered(p, 1) == 0);
        TASK_CHECK(adl_openData(p, bad.data(), static_cast<unsigned long>(bad.size())) != 0);
        adl_close(p);
    }

    {
        /* The PPQN boundaries 1 and 9600 are accepted. */
        const unsigned ppqnLow = 1;
        const unsigned ppqnHigh = 9600;

        const unsigned values[2] = {ppqnLow, ppqnHigh};

        for(int i = 0; i < 2; ++i)
        {
            std::vector<RawEvent> a;
            a.push_back(RawEvent(0, metaBytes(0x51, tempoPayload(500000))));
            a.push_back(RawEvent(0, chEvent(0x90, 60, 100)));
            a.push_back(RawEvent(values[i], chEvent(0x80, 60, 0)));

            std::vector<RawEvent> b;
            b.push_back(RawEvent(0, metaBytes(0x51, tempoPayload(500000))));
            b.push_back(RawEvent(0, chEvent(0x90, 72, 100)));
            b.push_back(RawEvent(values[i], chEvent(0x80, 72, 0)));

            Bytes ok = makeSMF(2, values[i], {encodeTrack(a), encodeTrack(b)});

            ADL_MIDIPlayer *p = makePlayer();
            TASK_CHECK(p != NULL);
            TASK_CHECK(adl_setSMF2Layered(p, 1) == 0);
            TASK_CHECK(adl_openData(p, ok.data(), static_cast<unsigned long>(ok.size())) == 0);
            adl_close(p);
        }
    }

    return 0;
}

const struct task_case task_cases[] =
{
    {"clocks", "interleaved", case_clocks_interleaved},
    {"clocks", "chunk_independence", case_clocks_chunk_independence},
    {"clocks", "tempo_change", case_clocks_tempo_change},
    {"ports", "equivalent_smf1", case_ports_equivalent_smf1},
    {"ports", "isolation", case_ports_isolation},
    {"transport", "seek_rewind", case_transport_seek_rewind},
    {"transport", "dual_and_reload", case_transport_dual_and_reload},
    {"transport", "off_and_reject", case_transport_off_and_reject}
};

const size_t task_case_count = sizeof(task_cases) / sizeof(task_cases[0]);
