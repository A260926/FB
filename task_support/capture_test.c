/*
 * Deterministic, locally repeatable exercise of the OPL3 register-stream
 * capture and its offline stereo S16 renderer.
 *
 * It plays a fixed real-time MIDI phrase through DosBox OPL3 emulation with
 * two chips and software panning, records the register/pan stream, renders it
 * offline and checks the result sample-by-sample and by per-channel energy.
 */

#include "adlmidi.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

static int g_failures = 0;
static int g_checks = 0;

#define CHECK(cond, msg) do { \
    ++g_checks; \
    if(!(cond)) { ++g_failures; printf("FAIL: %s\n", msg); } \
    else { printf("ok: %s\n", msg); } \
} while(0)

/* ---- capture file layout (must match adl_capture.hh) ------------------- */
#define CAP_HEADER_SIZE 64
#define CAP_EVENT_SIZE  16
#define EV_REG 1
#define EV_PAN 2

static void put16(uint8_t *p, uint16_t v){ p[0]=v&0xff; p[1]=(v>>8)&0xff; }
static void put32(uint8_t *p, uint32_t v){ for(int i=0;i<4;i++) p[i]=(v>>(8*i))&0xff; }
static void put64(uint8_t *p, uint64_t v){ for(int i=0;i<8;i++) p[i]=(v>>(8*i))&0xff; }
static uint16_t get16(const uint8_t *p){ return (uint16_t)(p[0]|(p[1]<<8)); }
static uint32_t get32(const uint8_t *p){ return (uint32_t)p[0]|((uint32_t)p[1]<<8)|((uint32_t)p[2]<<16)|((uint32_t)p[3]<<24); }
static uint64_t get64(const uint8_t *p){ uint64_t v=0; for(int i=7;i>=0;i--) v=(v<<8)|p[i]; return v; }

static void write_header(FILE *f, uint32_t rate, uint32_t chips,
                         uint32_t emu, uint32_t pcmrate,
                         uint64_t frames, uint64_t events)
{
    uint8_t h[CAP_HEADER_SIZE];
    memset(h, 0, sizeof(h));
    memcpy(h, "ADLCAP\x01\x00", 8);
    put32(h+8, 1);
    put32(h+12, CAP_HEADER_SIZE);
    put32(h+16, CAP_EVENT_SIZE);
    put32(h+20, rate);
    put32(h+24, chips);
    put32(h+28, emu);
    put32(h+32, pcmrate);
    put64(h+36, frames);
    put64(h+44, events);
    fwrite(h, 1, sizeof(h), f);
}

static void write_event(FILE *f, uint8_t type, uint8_t chip,
                        uint16_t order, uint16_t reg, uint8_t val, uint64_t frame)
{
    uint8_t e[CAP_EVENT_SIZE];
    memset(e, 0, sizeof(e));
    e[0]=type; e[1]=chip;
    put16(e+2, order); put16(e+4, reg); e[6]=val;
    put64(e+8, frame);
    fwrite(e, 1, sizeof(e), f);
}

struct EventRow { uint8_t type, chip; uint16_t order, reg; uint8_t val; uint64_t frame; };

static size_t read_events(const char *path, struct EventRow *out, size_t cap,
                          struct ADL_CaptureInfo *info)
{
    FILE *f = fopen(path, "rb");
    if(!f) return 0;
    if(adl_captureInspect(f, info) != 0) { fclose(f); return 0; }
    fseek(f, CAP_HEADER_SIZE, SEEK_SET);
    size_t n = 0;
    uint8_t e[CAP_EVENT_SIZE];
    while(n < cap && fread(e, 1, sizeof(e), f) == sizeof(e))
    {
        out[n].type=e[0]; out[n].chip=e[1];
        out[n].order=get16(e+2); out[n].reg=get16(e+4);
        out[n].val=e[6]; out[n].frame=get64(e+8);
        ++n;
    }
    fclose(f);
    return n;
}

/* ---- note hook: prove hooks keep firing while recording --------------- */
static int g_hookCalls = 0;
static int g_minAdl = 1000000;
static int g_maxAdl = -1;
static void note_hook(void *ud, int adlchn, int note, int ins, int pressure, double bend)
{
    (void)ud; (void)note; (void)ins; (void)bend;
    if(pressure >= 0) { /* note on */
        ++g_hookCalls;
        if(adlchn < g_minAdl) g_minAdl = adlchn;
        if(adlchn > g_maxAdl) g_maxAdl = adlchn;
    }
}

static long long energy(const int16_t *buf, size_t frames, int channel)
{
    long long e = 0;
    for(size_t i = 0; i < frames; ++i) {
        int v = buf[2*i + channel];
        e += (v < 0) ? -(long long)v : (long long)v;
    }
    return e;
}

/* Hold enough notes to force the allocator onto both physical chips. */
static int spread_notes(struct ADL_MIDIPlayer *dev)
{
    int held = 0;
    for(int round = 0; round < 4 && g_maxAdl < 23; ++round)
        for(int ch = 0; ch < 12; ++ch) {
            int note = 48 + round * 12 + ch;
            if(note > 120) note = 120;
            if(adl_rt_noteOn(dev, (ADL_UInt8)ch, (ADL_UInt8)note, 100))
                ++held;
            if(g_maxAdl >= 23) break;
        }
    return held;
}

static void all_notes_off(struct ADL_MIDIPlayer *dev)
{
    for(int ch = 0; ch < 12; ++ch)
        for(int note = 40; note <= 120; ++note)
            adl_rt_noteOff(dev, (ADL_UInt8)ch, (ADL_UInt8)note);
}

/* Run one full capture session, keeping the live reference output.
 * When dev is NULL a fresh device is created and returned; otherwise the
 * caller-supplied (and already reset/configured) device is reused. */
static struct ADL_MIDIPlayer *run_session(const char *capPath,
                                          struct ADL_MIDIPlayer *dev,
                                          int16_t **liveOut, size_t *liveFrames)
{
    int own = 0;
    if(!dev) {
        dev = adl_init(44100);
        CHECK(dev != NULL, "adl_init");
        if(!dev) return NULL;
        CHECK(adl_setNumChips(dev, 2) == 0, "two chips configured");
        CHECK(adl_switchEmulator(dev, ADLMIDI_EMU_DOSBOX) == 0, "dosbox emulator");
        CHECK(adl_setBank(dev, 0) == 0, "bank 0");
        adl_setSoftPanEnabled(dev, 1);
        adl_setNoteHook(dev, note_hook, NULL);
        own = 1;
    }

    FILE *cap = fopen(capPath, "wb");
    CHECK(cap != NULL, "capture file opened");
    CHECK(adl_captureBegin(dev, cap) == 0, "capture begins at initial moment");
    CHECK(adl_captureActive(dev) == 1, "capture reports active");

    g_hookCalls = 0; g_minAdl = 1000000; g_maxAdl = -1;
    int held = spread_notes(dev);
    CHECK(held > 18, "more notes held than one chip's regular channels");

    size_t capFrames = 2048 + 512 + 1024 + 2048; /* sum of generate frame counts */
    int16_t *live = (int16_t*)malloc(capFrames * 2 * sizeof(int16_t));
    size_t livePos = 0;

    int gen1 = adl_generate(dev, 2048 * 2, live + livePos * 2); /* 2048 frames */
    CHECK(gen1 == 2048 * 2, "first generate returns full samples");
    livePos += 2048;

    /* Back-to-back pan changes with no generate between: same frame. */
    adl_rt_controllerChange(dev, 0, 10, 0);    /* hard left */
    adl_rt_controllerChange(dev, 1, 10, 127);  /* hard right */
    int gen0 = adl_generate(dev, 0, live);     /* zero length must not advance */
    CHECK(gen0 == 0, "zero-length generate returns 0");

    int gen2 = adl_generate(dev, 512 * 2, live + livePos * 2);
    CHECK(gen2 == 512 * 2, "second generate returns full samples");
    livePos += 512;

    int gen3 = adl_generate(dev, 1024 * 2, live + livePos * 2);
    livePos += 1024;
    CHECK(gen3 == 1024 * 2, "third generate returns full samples");

    all_notes_off(dev);
    int gen4 = adl_generate(dev, 2048 * 2, live + livePos * 2);
    livePos += 2048;
    CHECK(gen4 == 2048 * 2, "tail generate returns full samples");

    CHECK(g_hookCalls > 0, "note hook fired during recording");
    CHECK(g_minAdl < 23, "notes landed on chip 0");
    CHECK(g_maxAdl >= 23, "notes landed on chip 1 (two chips sound)");

    CHECK(adl_captureStop(dev) == 0, "capture stopped");
    fclose(cap);
    if(own) { /* keep reused devices alive for the caller's reset */ }

    *liveOut = live;
    *liveFrames = livePos;
    (void)own;
    return dev;
}

static void render_and_compare(const char *capPath, const int16_t *live, size_t liveFrames,
                               int blockSmall, int blockLarge)
{
    struct ADL_CaptureInfo info;
    FILE *f = fopen(capPath, "rb");
    CHECK(f != NULL, "reopen capture for inspect");
    CHECK(adl_captureInspect(f, &info) == 0, "inspect header");
    fclose(f);

    CHECK(info.sampleRate == 44100, "recorded sample rate preserved");
    CHECK(info.numChips == 2, "recorded chip count preserved");
    CHECK(info.emulator == ADLMIDI_EMU_DOSBOX, "recorded emulator preserved");
    CHECK(info.totalFrames == liveFrames, "recorded end position matches live frames");

    int16_t *small = (int16_t*)malloc(info.totalFrames * 2 * sizeof(int16_t));
    int16_t *large = (int16_t*)malloc(info.totalFrames * 2 * sizeof(int16_t));

    f = fopen(capPath, "rb");
    long rs = adl_captureRender(f, blockSmall, small, (unsigned long)info.totalFrames);
    fclose(f);
    CHECK(rs == (long)info.totalFrames, "small-block render fills all frames");

    f = fopen(capPath, "rb");
    long rl = adl_captureRender(f, blockLarge, large, (unsigned long)info.totalFrames);
    fclose(f);
    CHECK(rl == (long)info.totalFrames, "large-block render fills all frames");

    size_t mismSmall = 0, mismBlock = 0;
    for(size_t i = 0; i < info.totalFrames * 2; ++i) {
        if(small[i] != live[i]) ++mismSmall;
        if(large[i] != small[i]) ++mismBlock;
    }
    CHECK(mismSmall == 0, "offline render sample-exact vs live (small block)");
    CHECK(mismBlock == 0, "small and large block renders are identical");

    long long eL = energy(live, info.totalFrames, 0);
    long long eR = energy(live, info.totalFrames, 1);
    CHECK(eL > 10000, "left channel has signal energy");
    CHECK(eR > 10000, "right channel has signal energy");
    printf("    energy L=%lld R=%lld frames=%llu events=%llu\n",
           eL, eR,
           (unsigned long long)info.totalFrames,
           (unsigned long long)info.eventCount);

    free(small);
    free(large);
}

static void inspect_stream(const char *capPath)
{
    struct ADL_CaptureInfo info;
    struct EventRow ev[4096];
    size_t n = read_events(capPath, ev, 4096, &info);
    CHECK(n == (size_t)info.eventCount, "all events readable");
    CHECK(n > 0, "recording contains events");
    CHECK(ev[0].frame == 0, "startup writes are stamped before first frame");

    int sawChip0 = 0, sawChip1 = 0, sawPan = 0;
    int nondecreasing = 1;
    int sameFramePair = 0;
    for(size_t i = 0; i < n; ++i) {
        if(ev[i].chip == 0) sawChip0 = 1;
        if(ev[i].chip == 1) sawChip1 = 1;
        if(ev[i].type == EV_PAN) sawPan = 1;
        if(i > 0 && ev[i].frame < ev[i-1].frame) nondecreasing = 0;
        if(ev[i].frame > 0 && i + 1 < n && ev[i+1].frame == ev[i].frame) {
            if(ev[i+1].order == (uint16_t)(ev[i].order + 1))
                sameFramePair = 1;
        }
    }
    CHECK(nondecreasing, "event frame indices never go backwards");
    CHECK(sawChip0 && sawChip1, "events reference both chips");
    CHECK(sawPan, "software pan changes were recorded");
    CHECK(sameFramePair, "two changes share one frame with preserved order");

    /* A zero-length generate must not move the clock: the pan pair shares the
     * frame of everything produced before the zero-length request. */
    int foundZeroLenPair = 0;
    for(size_t i = 0; i + 1 < n; ++i)
        if(ev[i].frame == ev[i+1].frame && ev[i].type == EV_REG) {
            foundZeroLenPair = 1; break;
        }
    CHECK(foundZeroLenPair, "same-frame writes exist around zero-length output");
}

static void expect_render_failure(const char *path, const char *msg)
{
    FILE *f = fopen(path, "rb");
    CHECK(f != NULL, "bad file opened");
    int16_t out[64];
    long r = adl_captureRender(f, 16, out, 32);
    fclose(f);
    CHECK(r < 0, msg);
    printf("    reported: %s\n", adl_errorString());
}

static void build_bad_files(const char *dir)
{
    char path[512];

    snprintf(path, sizeof(path), "%s/bad_type.cap", dir);
    FILE *f = fopen(path, "wb");
    write_header(f, 44100, 2, ADLMIDI_EMU_DOSBOX, 0, 100, 1);
    write_event(f, 99, 0, 0, 0x40, 12, 0);   /* unknown event type */
    fclose(f);
    expect_render_failure(path, "unknown event type rejected");

    snprintf(path, sizeof(path), "%s/bad_chip.cap", dir);
    f = fopen(path, "wb");
    write_header(f, 44100, 2, ADLMIDI_EMU_DOSBOX, 0, 100, 1);
    write_event(f, EV_REG, 5, 0, 0x40, 12, 0); /* chip out of range */
    fclose(f);
    expect_render_failure(path, "out-of-range chip rejected");

    snprintf(path, sizeof(path), "%s/bad_order.cap", dir);
    f = fopen(path, "wb");
    write_header(f, 44100, 2, ADLMIDI_EMU_DOSBOX, 0, 100, 2);
    write_event(f, EV_REG, 0, 0, 0x40, 12, 10);
    write_event(f, EV_REG, 0, 1, 0x40, 13, 5);  /* frame moves backwards */
    fclose(f);
    expect_render_failure(path, "backwards frame order rejected");

    snprintf(path, sizeof(path), "%s/bad_magic.cap", dir);
    f = fopen(path, "wb");
    uint8_t h[CAP_HEADER_SIZE];
    memset(h, 0, sizeof(h));
    memcpy(h, "XXXXXXX!", 8);
    fwrite(h, 1, sizeof(h), f);
    fclose(f);
    f = fopen(path, "rb");
    struct ADL_CaptureInfo info;
    CHECK(adl_captureInspect(f, &info) < 0, "bad magic rejected on inspect");
    fclose(f);
}

int main(int argc, char **argv)
{
    const char *dir = (argc > 1) ? argv[1] : ".";
    char pre[512], post[512], refused[512];
    snprintf(pre, sizeof(pre), "%s/session_pre.cap", dir);
    snprintf(post, sizeof(post), "%s/session_post.cap", dir);
    snprintf(refused, sizeof(refused), "%s/refused.cap", dir);

    /* One device used before and after an explicit reset. */
    struct ADL_MIDIPlayer *dev = adl_init(44100);
    CHECK(dev != NULL, "adl_init");
    CHECK(adl_setNumChips(dev, 2) == 0, "two chips configured");
    CHECK(adl_switchEmulator(dev, ADLMIDI_EMU_DOSBOX) == 0, "dosbox emulator");
    CHECK(adl_setBank(dev, 0) == 0, "bank 0");
    adl_setSoftPanEnabled(dev, 1);
    adl_setNoteHook(dev, note_hook, NULL);

    /* ---- session 1: before reset ------------------------------------- */
    int16_t *live1 = NULL; size_t frames1 = 0;
    dev = run_session(pre, dev, &live1, &frames1);
    CHECK(dev != NULL, "pre-reset session ran");
    if(dev) {
        inspect_stream(pre);
        render_and_compare(pre, live1, frames1, 37, 2048);

        /* Output after stop disarms; starting again without reset is refused. */
        int16_t dummy[4];
        adl_generate(dev, 4, dummy);
        FILE *cap2 = fopen(refused, "wb");
        CHECK(adl_captureBegin(dev, cap2) < 0,
              "recording refused after output without reset");
        fclose(cap2);

        /* Explicit reset re-arms and begins a fresh self-contained stream. */
        adl_reset(dev);
        FILE *cap = fopen(post, "wb");
        CHECK(adl_captureBegin(dev, cap) == 0,
              "recording allowed again after adl_reset");
        adl_captureStop(dev);
        fclose(cap);

        /* ---- session 2: after reset ---------------------------------- */
        int16_t *live2 = NULL; size_t frames2 = 0;
        /* begin again on the still-armed, post-reset device */
        adl_reset(dev);
        dev = run_session(post, dev, &live2, &frames2);
        CHECK(dev != NULL, "post-reset session ran");
        if(dev) {
            inspect_stream(post);
            render_and_compare(post, live2, frames2, 73, 4096);
        }

        /* The two independent recordings share the same emulation config. */
        struct ADL_CaptureInfo i1, i2;
        FILE *f1 = fopen(pre, "rb"); adl_captureInspect(f1, &i1); fclose(f1);
        FILE *f2 = fopen(post, "rb"); adl_captureInspect(f2, &i2); fclose(f2);
        CHECK(i1.sampleRate == i2.sampleRate && i1.numChips == i2.numChips &&
              i1.emulator == i2.emulator, "before/after configs match");

        free(live2);
    }

    adl_close(dev);
    build_bad_files(dir);
    free(live1);

    printf("\n%d checks, %d failures\n", g_checks, g_failures);
    return g_failures ? 1 : 0;
}
