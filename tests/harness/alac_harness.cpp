/*
 * ALAC hardening harness.
 *
 *   gen    <outfile>           build a corpus of valid, exact-size ALAC packets
 *   verify <infile>            decode every packet and compare against embedded PCM
 *   fuzz   <infile> <iters> [seed]
 *                              deterministic mutation fuzzing with exact-size buffers
 *
 * Every packet is stored in a heap allocation sized to exactly the packet length
 * (ASan places a redzone immediately after it), and every decoder output buffer is
 * sized to exactly the PCM length. There is deliberately no readable padding.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <time.h>
#include <vector>
#include <string>

extern "C" {
#include "ALACBitUtilities.h"
}
#include "ALACEncoder.h"
#include "ALACDecoder.h"
#include "ALACAudioTypes.h"

static const uint32_t MAGIC = 0x414C4346u; /* 'ALCF' */

struct Record {
    uint32_t bitDepth;
    uint32_t numChannels;
    uint32_t frameLength;
    uint32_t numSamples;
    std::vector<uint8_t> cookie;
    std::vector<uint8_t> packet;
    std::vector<uint8_t> pcm;
};

static void put32(FILE *f, uint32_t v)
{
    uint8_t b[4] = { (uint8_t)v, (uint8_t)(v >> 8), (uint8_t)(v >> 16), (uint8_t)(v >> 24) };
    fwrite(b, 1, 4, f);
}

static uint32_t get32(FILE *f)
{
    uint8_t b[4];
    if (fread(b, 1, 4, f) != 4) { fprintf(stderr, "short read\n"); exit(2); }
    return (uint32_t)b[0] | ((uint32_t)b[1] << 8) | ((uint32_t)b[2] << 16) | ((uint32_t)b[3] << 24);
}

static void putvec(FILE *f, const std::vector<uint8_t> &v)
{
    put32(f, (uint32_t)v.size());
    fwrite(v.data(), 1, v.size(), f);
}

static std::vector<uint8_t> getvec(FILE *f)
{
    uint32_t n = get32(f);
    std::vector<uint8_t> v(n);
    if (n && fread(v.data(), 1, n, f) != n) { fprintf(stderr, "short vec\n"); exit(2); }
    return v;
}

/* deterministic PRNG so corpus and fuzzing are reproducible */
struct Rng {
    uint64_t s;
    explicit Rng(uint64_t seed) : s(seed ? seed : 0x9e3779b97f4a7c15ull) {}
    uint32_t next() { s ^= s << 13; s ^= s >> 7; s ^= s << 17; return (uint32_t)(s >> 11); }
    uint32_t range(uint32_t n) { return n ? (next() % n) : 0; }
};

static uint32_t bytesPerSample(uint32_t bitDepth)
{
    /* 20-bit samples are stored left-justified in 3 bytes, like the CAF container */
    return (bitDepth + 7) / 8;
}

static uint32_t depthFlag(uint32_t bitDepth)
{
    switch (bitDepth) { case 16: return 1; case 20: return 2; case 24: return 3; default: return 4; }
}

/* fill a PCM frame buffer with one of several signal shapes */
static void fillSignal(std::vector<uint8_t> &pcm, uint32_t bitDepth, uint32_t ch,
                       uint32_t frames, int shape, Rng &rng)
{
    uint32_t bps = bytesPerSample(bitDepth);
    pcm.assign((size_t)frames * ch * bps, 0);
    int32_t maxv = (bitDepth >= 32) ? 0x7fffffff : ((1 << (bitDepth - 1)) - 1);
    int32_t minv = (bitDepth >= 32) ? (int32_t)0x80000000 : -(1 << (bitDepth - 1));

    for (uint32_t fr = 0; fr < frames; fr++) {
        for (uint32_t c = 0; c < ch; c++) {
            int32_t v = 0;
            uint32_t phase = fr + c * 137;
            switch (shape) {
                case 0: v = 0; break;                                            /* silence */
                case 1: v = (fr & 1) ? maxv : minv; break;                       /* square */
                case 2: v = (int32_t)((phase % 97) * (maxv / 97)) - maxv / 2; break; /* saw */
                case 3: {                                                        /* sine-ish */
                    double t = (double)phase / 64.0;
                    v = (int32_t)(0.9 * maxv * ((t - (int)t) - 0.5) * 2.0);
                    break;
                }
                case 4: v = (int32_t)(rng.next() & 0xffffffffu); break;          /* white noise */
                case 5: v = (phase % 256 < 2) ? maxv : 0; break;                 /* impulses */
                case 6: v = (c & 1) ? minv : maxv; break;                        /* channel split */
                case 7: v = (int32_t)(rng.next() % (1u << 12)) - (1 << 11); break; /* quiet noise */
                case 8: {
                    /* tone buried in a heavy noise floor: realistic field/vinyl capture.
                       Stays compressible (tonal component) but keeps the entropy coder busy. */
                    int32_t tone = (int32_t)(0.18 * maxv * ((phase % 64) < 32 ? 1 : -1));
                    int32_t noise = (int32_t)(rng.next() % (1u << (bitDepth > 16 ? bitDepth - 6 : 10)));
                    v = tone + (noise - (1 << (bitDepth > 16 ? bitDepth - 7 : 9)));
                    break;
                }
                case 9: {
                    /* dense filtered noise: high symbol rate but still compressed, not escaped */
                    static int32_t acc = 0;
                    int32_t w = (int32_t)(rng.next() % (1u << (bitDepth - 2))) - (1 << (bitDepth - 3));
                    acc = (acc + w) >> 1;
                    v = acc;
                    break;
                }
                default: v = minv + (int32_t)(rng.next() % (uint32_t)(maxv - minv));
            }
            if (bitDepth < 32) v <<= 0; /* values already clamped to the sample width */
            uint8_t *p = pcm.data() + ((size_t)fr * ch + c) * bps;
            /* native-endian container bytes: the encoder's mix routines read the
               input through native-width casts on this little-endian host */
            if (bps == 2) {
                p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8);
            } else if (bps == 4) {
                p[0] = (uint8_t)v;        p[1] = (uint8_t)(v >> 8);
                p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24);
            } else {
                uint32_t u = (bitDepth == 20) ? (uint32_t)v << 4 : (uint32_t)v;
                p[0] = (uint8_t)u; p[1] = (uint8_t)(u >> 8); p[2] = (uint8_t)(u >> 16);
            }
        }
    }
}

static int encodePacket(ALACEncoder &enc, uint32_t bitDepth, uint32_t ch, uint32_t frameLength,
                        uint32_t frames,
                        const std::vector<uint8_t> &pcm, Record &rec)
{
    uint32_t bps = bytesPerSample(bitDepth);
    uint32_t frameBytes = bps * ch;
    /* worst case is a full-length escaped (uncompressed) frame plus its header */
    uint32_t cap = frameLength * frameBytes + 1024;
    std::vector<uint8_t> out(cap, 0);
    int32_t ioBytes = (int32_t)(frames * frameBytes);

    AudioFormatDescription in{};
    in.mFormatID = kALACFormatLinearPCM;
    in.mFormatFlags = kALACFormatFlagIsSignedInteger | kALACFormatFlagIsPacked;
    in.mBytesPerPacket = in.mBytesPerFrame = frameBytes;
    in.mFramesPerPacket = 1;
    in.mChannelsPerFrame = ch;
    in.mBitsPerChannel = bitDepth;

    int32_t st = enc.Encode(in, in, const_cast<uint8_t *>(pcm.data()), out.data(), &ioBytes);
    if (st != ALAC_noErr || ioBytes <= 0)
        return -1;

    rec.packet.assign(out.data(), out.data() + ioBytes);
    rec.pcm = pcm;
    return 0;
}

static int genCorpus(const char *path)
{
    FILE *f = fopen(path, "wb");
    if (!f) { perror(path); return 2; }
    fwrite("ALCF", 1, 4, f);
    put32(f, 1u);

    const uint32_t depths[] = { 16, 20, 24, 32 };
    const uint32_t channels[] = { 1, 2 };
    /* encoder cookie frame sizes; the decoder sees smaller counts via partial frames */
    const uint32_t frameLens[] = { 4096, 256 };
    /* partial-frame sample counts, including the 1..few-sample corner cases */
    const uint32_t partials[] = { 1, 2, 3, 17, 33, 100, 513, 2000 };
    Rng rng(0x12345678u);
    uint32_t count = 0;

    for (uint32_t depth : depths) {
        for (uint32_t ch : channels) {
            for (uint32_t frameLen : frameLens) {
                for (int fast = 0; fast <= 1; fast++) {
                    ALACEncoder enc;
                    enc.SetFrameSize(frameLen);
                    AudioFormatDescription out{};
                    out.mFormatID = kALACFormatAppleLossless;
                    out.mFormatFlags = depthFlag(depth);
                    out.mChannelsPerFrame = ch;
                    out.mSampleRate = 44100.0;
                    out.mFramesPerPacket = frameLen;
                    if (enc.InitializeEncoder(out) != ALAC_noErr) { fprintf(stderr, "enc init fail\n"); return 2; }
                    enc.SetFastMode(fast != 0);

                    uint32_t cookieSize = enc.GetMagicCookieSize(ch);
                    std::vector<uint8_t> cookie(cookieSize, 0);
                    enc.GetMagicCookie(cookie.data(), &cookieSize);
                    cookie.resize(cookieSize);

                    /* full frame, every signal shape (includes noisy/field-like material) */
                    for (int shape = 0; shape < 10; shape++) {
                        std::vector<uint8_t> pcm;
                        fillSignal(pcm, depth, ch, frameLen, shape, rng);
                        Record rec;
                        rec.bitDepth = depth;
                        rec.numChannels = ch;
                        rec.frameLength = frameLen;
                        rec.numSamples = frameLen;
                        rec.cookie = cookie;
                        if (encodePacket(enc, depth, ch, frameLen, frameLen, pcm, rec) == 0) {
                            put32(f, rec.bitDepth);
                            put32(f, rec.numChannels);
                            put32(f, rec.frameLength);
                            put32(f, rec.numSamples);
                            putvec(f, rec.cookie);
                            putvec(f, rec.packet);
                            putvec(f, rec.pcm);
                            count++;
                        }
                    }

                    /* partial frames, including very short corner-case counts */
                    for (uint32_t pf : partials) {
                        if (pf >= frameLen) continue;
                        for (int shape = 0; shape < 3; shape++) {
                            std::vector<uint8_t> pcm;
                            fillSignal(pcm, depth, ch, pf, shape, rng);
                            Record rec;
                            rec.bitDepth = depth;
                            rec.numChannels = ch;
                            rec.frameLength = frameLen;
                            rec.numSamples = pf;
                            rec.cookie = cookie;
                            if (encodePacket(enc, depth, ch, frameLen, pf, pcm, rec) == 0) {
                                put32(f, rec.bitDepth);
                                put32(f, rec.numChannels);
                                put32(f, rec.frameLength);
                                put32(f, rec.numSamples);
                                putvec(f, rec.cookie);
                                putvec(f, rec.packet);
                                putvec(f, rec.pcm);
                                count++;
                            }
                        }
                    }
                }
            }
        }
    }

    fclose(f);
    printf("wrote %u records to %s\n", count, path);
    return 0;
}

static std::vector<Record> loadCorpus(const char *path)
{
    FILE *f = fopen(path, "rb");
    if (!f) { perror(path); exit(2); }
    char m[4];
    if (fread(m, 1, 4, f) != 4 || memcmp(m, "ALCF", 4) != 0) { fprintf(stderr, "bad magic\n"); exit(2); }
    (void)get32(f);
    std::vector<Record> recs;
    while (1) {
        Record r;
        if (fread(&r.bitDepth, 4, 1, f) != 1) break;
        r.bitDepth = (uint32_t)((uint8_t *)&r.bitDepth)[0]
                   | ((uint32_t)((uint8_t *)&r.bitDepth)[1] << 8)
                   | ((uint32_t)((uint8_t *)&r.bitDepth)[2] << 16)
                   | ((uint32_t)((uint8_t *)&r.bitDepth)[3] << 24);
        r.numChannels = get32(f);
        r.frameLength = get32(f);
        r.numSamples = get32(f);
        r.cookie = getvec(f);
        r.packet = getvec(f);
        r.pcm = getvec(f);
        recs.push_back(std::move(r));
    }
    fclose(f);
    return recs;
}

/* decode one record into an exact-size output buffer; returns decoder status.
   Output geometry is taken from the decoder's live config, exactly as a real
   caller that sized its buffer from the negotiated magic cookie would. */
static int32_t decodeRecord(const Record &r, ALACDecoder &dec, std::vector<uint8_t> &out, uint32_t *outFrames)
{
    /* a caller asks for at most frameLength frames and config.channelCount channels */
    uint32_t cfgChannels = dec.mConfig.numChannels;
    uint32_t cfgDepth = dec.mConfig.bitDepth;
    uint32_t cfgFrame = dec.mConfig.frameLength;
    uint32_t reqSamples = r.numSamples < cfgFrame ? r.numSamples : cfgFrame;
    uint32_t bps = bytesPerSample(cfgDepth);
    out.assign((size_t)reqSamples * cfgChannels * bps, 0xCC);

    /* exact-size packet allocation: no padding bytes whatsoever */
    uint8_t *pkt = (uint8_t *)malloc(r.packet.size() ? r.packet.size() : 1);
    memcpy(pkt, r.packet.data(), r.packet.size());

    BitBuffer bb;
    BitBufferInit(&bb, pkt, (uint32_t)r.packet.size());

    uint32_t frames = 0;
    int32_t st = dec.Decode(&bb, out.data(), reqSamples, cfgChannels, &frames);
    if (outFrames) *outFrames = frames;
    free(pkt);
    return st;
}

static int verifyCorpus(const char *path)
{
    std::vector<Record> recs = loadCorpus(path);
    uint32_t pass = 0, fail = 0;
    for (const Record &r : recs) {
        ALACDecoder dec;
        if (dec.Init((void *)r.cookie.data(), (uint32_t)r.cookie.size()) != ALAC_noErr) {
            fprintf(stderr, "record %u: Init rejected valid cookie (depth=%u ch=%u)\n",
                    fail, r.bitDepth, r.numChannels);
            fail++;
            continue;
        }
        std::vector<uint8_t> out;
        uint32_t frames = 0;
        int32_t st = decodeRecord(r, dec, out, &frames);
        if (st != ALAC_noErr) {
            fprintf(stderr, "record %u: Decode rejected valid packet (st=%d depth=%u ch=%u len=%u)\n",
                    fail, st, r.bitDepth, r.numChannels, r.numSamples);
            fail++;
            continue;
        }
        if (frames != r.numSamples || out != r.pcm) {
            fprintf(stderr, "record %u: PCM mismatch depth=%u ch=%u frames=%u/%u\n",
                    fail, r.bitDepth, r.numChannels, frames, r.numSamples);
            size_t first = 0;
            while (first < out.size() && first < r.pcm.size() && out[first] == r.pcm[first]) first++;
            fprintf(stderr, "   first diff byte %zu: got %02x want %02x (outSize=%zu pcmSize=%zu pktSize=%zu)\n",
                    first, first < out.size() ? out[first] : 0,
                    first < r.pcm.size() ? r.pcm[first] : 0,
                    out.size(), r.pcm.size(), r.packet.size());
            fail++;
            if (fail >= 4) break;
            continue;
        }
        pass++;
    }
    printf("verify: %u passed, %u failed (of %u)\n", pass, fail, (uint32_t)recs.size());
    return fail ? 1 : 0;
}

static int fuzzCorpus(const char *path, uint32_t iters, uint32_t seed)
{
    std::vector<Record> recs = loadCorpus(path);
    if (recs.empty()) { fprintf(stderr, "empty corpus\n"); return 2; }
    Rng rng(seed);
    uint32_t crashes = 0, successes = 0, errors = 0;
    uint32_t kindOk[6] = {0}, kindRun[6] = {0};

    for (uint32_t it = 0; it < iters; it++) {
        Record r = recs[rng.range((uint32_t)recs.size())];

        /* mutate a copy: bit flips, byte splats, truncations, header damage */
        uint32_t kind = rng.range(6);
        kindRun[kind]++;
        if (kind == 0 && r.packet.size() > 1) {
            r.packet.resize(1 + rng.range((uint32_t)r.packet.size())); /* truncate */
        } else if (kind == 1 && r.packet.size() > 0) {
            r.packet[rng.range((uint32_t)r.packet.size())] ^= (uint8_t)(1u << rng.range(8));
        } else if (kind == 2 && r.packet.size() > 0) {
            r.packet[rng.range((uint32_t)r.packet.size())] = (uint8_t)rng.next();
        } else if (kind == 3 && r.packet.size() > 2) {
            uint32_t pos = rng.range((uint32_t)r.packet.size() - 1);
            r.packet[pos] = 0xff; r.packet[pos + 1] = 0xff;
        } else if (kind == 4 && r.cookie.size() >= 24) {
            r.cookie[5 + rng.range(8)] = (uint8_t)rng.next(); /* damage config fields */
        } else if (!r.packet.empty()) {
            for (uint32_t k = 0; k < 1 + rng.range(4); k++)
                r.packet[rng.range((uint32_t)r.packet.size())] ^= (uint8_t)rng.next();
        }

        ALACDecoder dec;
        int32_t ist = dec.Init((void *)r.cookie.data(), (uint32_t)r.cookie.size());
        if (ist != ALAC_noErr)
            continue; /* rejected at Init is fine */

        std::vector<uint8_t> out;
        uint32_t frames = 0;
        int32_t st = decodeRecord(r, dec, out, &frames);
        if (st == ALAC_noErr) {
            successes++; kindOk[kind]++;
            /* A truncated packet may only "succeed" when no frame bytes were lost,
               in which case the decoded PCM must equal the reference exactly. */
            if (kind == 0 && (out != r.pcm || frames != r.numSamples)) {
                fprintf(stderr, "SILENT CORRUPTION: truncation returned success with wrong PCM"
                                " (depth=%u ch=%u frames=%u/%u pkt=%zu/%zu)\n",
                        r.bitDepth, r.numChannels, frames, r.numSamples,
                        r.packet.size(), r.pcm.size());
                return 3;
            }
        } else errors++;
        (void)crashes;
    }
    printf("fuzz: %u iters, %u clean errors, %u successes (no crashes/hangs)\n",
           iters, errors, successes);
    const char *names[6] = {"truncate", "bitflip", "bytesplat", "ff-splat", "cookie-dmg", "multiflip"};
    for (int k = 0; k < 6; k++)
        printf("  %-10s: %u runs, %u successes\n", names[k], kindRun[k], kindOk[k]);
    return 0;
}

static int edgeCases()
{
    /* one known-good record supplies a valid cookie and frame geometry */
    ALACEncoder enc;
    enc.SetFrameSize(4096);
    AudioFormatDescription out{};
    out.mFormatID = kALACFormatAppleLossless;
    out.mFormatFlags = 1;
    out.mChannelsPerFrame = 2;
    out.mSampleRate = 44100.0;
    out.mFramesPerPacket = 4096;
    if (enc.InitializeEncoder(out) != ALAC_noErr) return 2;
    uint32_t cookieSize = enc.GetMagicCookieSize(2);
    std::vector<uint8_t> cookie(cookieSize, 0);
    enc.GetMagicCookie(cookie.data(), &cookieSize);

    const uint32_t N = 4096, CH = 2;
    std::vector<uint8_t> cases[12];
    cases[0] = {};                                   /* empty packet */
    cases[1] = {0};                                  /* single zero byte */
    cases[2] = {0xFF};                               /* single 0xff byte */
    cases[3] = std::vector<uint8_t>(8, 0);           /* all-zero short packet */
    cases[4] = std::vector<uint8_t>(8, 0xFF);        /* all-ones short packet */
    cases[5] = std::vector<uint8_t>(64, 0xFF);       /* long all-ones: runaway prefixes */
    cases[6].assign(4096, 0);                        /* large zero packet */
    /* ID_CCE (tag 2) and ID_PCE (tag 5) unsupported elements, padded with ones */
    cases[7] = std::vector<uint8_t>(32, 0xFF); cases[7][0] = 0x40;
    cases[8] = std::vector<uint8_t>(32, 0xFF); cases[8][0] = 0xA0;
    /* SCE with bytesShifted=3 (illegal) */
    cases[9] = std::vector<uint8_t>(32, 0); cases[9][0] = 0x06;
    /* SCE partial frame claiming an enormous sample count */
    cases[10] = std::vector<uint8_t>(40, 0);
    cases[10][0] = 0x01; cases[10][1] = 0xF0; cases[10][2] = 0xFF; cases[10][3] = 0xFF;
    /* FIL element whose declared fill runs past the packet end */
    cases[11] = std::vector<uint8_t>(8, 0); cases[11][0] = 0xC7;

    uint32_t bad = 0;
    for (int t = 0; t < 12; t++) {
        ALACDecoder dec;
        if (dec.Init(cookie.data(), (uint32_t)cookie.size()) != ALAC_noErr) { bad++; continue; }

        uint8_t *pkt = (uint8_t *)malloc(cases[t].size() ? cases[t].size() : 1);
        if (!cases[t].empty()) memcpy(pkt, cases[t].data(), cases[t].size());
        BitBuffer bb;
        BitBufferInit(&bb, pkt, (uint32_t)cases[t].size());

        std::vector<uint8_t> pcm((size_t)N * CH * 2, 0xCC);
        uint32_t frames = 0xDEAD;
        int32_t st = dec.Decode(&bb, pcm.data(), N, CH, &frames);
        if (st == ALAC_noErr) {
            fprintf(stderr, "edge %d: malformed packet unexpectedly succeeded\n", t);
            bad++;
        }
        free(pkt);
    }
    printf("edge: %d/12 malformed packets rejected cleanly\n", 12 - bad);
    return bad ? 1 : 0;
}

static double nowSeconds()
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec + (double)ts.tv_nsec * 1e-9;
}

/* CPU time consumed by this thread only: immune to scheduling/other-load noise */
static double threadCpuSeconds()
{
    struct timespec ts;
    clock_gettime(CLOCK_THREAD_CPUTIME_ID, &ts);
    return (double)ts.tv_sec + (double)ts.tv_nsec * 1e-9;
}

/* Timed decode over the corpus. Decoder construction/Init and every buffer
   allocation happen before the timed region, so the number reflects pure
   packet-decode cost. All packet and output buffers are exact-size.
   fullOnly=1 restricts the timed set to full-length frames (the production
   case), excluding small partial frames whose per-call overhead differs. */
static int benchCorpus(const char *path, uint32_t rounds, int fullOnly)
{
    std::vector<Record> recs = loadCorpus(path);
    if (recs.empty()) { fprintf(stderr, "empty corpus\n"); return 2; }
    if (fullOnly) {
        std::vector<Record> full;
        for (const Record &r : recs)
            if (r.numSamples == r.frameLength) full.push_back(r);
        recs.swap(full);
    }
    if (getenv("BENCH_DEPTH")) {
        uint32_t wantDepth = (uint32_t)strtoul(getenv("BENCH_DEPTH"), NULL, 10);
        std::vector<Record> sel;
        for (const Record &r : recs) if (r.bitDepth == wantDepth) sel.push_back(r);
        recs.swap(sel);
    }
    if (getenv("BENCH_CH")) {
        uint32_t wantCh = (uint32_t)strtoul(getenv("BENCH_CH"), NULL, 10);
        std::vector<Record> sel;
        for (const Record &r : recs) if (r.numChannels == wantCh) sel.push_back(r);
        recs.swap(sel);
    }
    /* high-entropy (incompressible) frames approximate noisy field/vinyl material:
       select packets whose payload is at least this fraction of raw PCM size */
    if (getenv("BENCH_MINRATIO")) {
        double minRatio = strtod(getenv("BENCH_MINRATIO"), NULL);
        std::vector<Record> sel;
        for (const Record &r : recs)
            if ((double)r.packet.size() >= minRatio * (double)r.pcm.size()) sel.push_back(r);
        recs.swap(sel);
    }
    if (recs.empty()) { fprintf(stderr, "no matching records\n"); return 2; }

    struct Slot {
        ALACDecoder *dec;
        uint8_t *pkt;
        uint8_t *out;
        size_t pktSize, outSize;
        BitBuffer bb;
        uint32_t samples, channels;
    };
    std::vector<Slot> slots(recs.size());
    for (size_t i = 0; i < recs.size(); i++) {
        const Record &r = recs[i];
        Slot &s = slots[i];
        s.dec = new ALACDecoder();
        if (s.dec->Init((void *)r.cookie.data(), (uint32_t)r.cookie.size()) != ALAC_noErr) return 2;
        s.samples = r.numSamples < s.dec->mConfig.frameLength ? r.numSamples : s.dec->mConfig.frameLength;
        s.channels = s.dec->mConfig.numChannels;
        s.pktSize = r.packet.size();
        s.outSize = (size_t)s.samples * s.channels * bytesPerSample(s.dec->mConfig.bitDepth);
        s.pkt = (uint8_t *)malloc(s.pktSize ? s.pktSize : 1);
        s.out = (uint8_t *)malloc(s.outSize);
        memcpy(s.pkt, r.packet.data(), s.pktSize);
    }

    auto runOnce = [&]() -> int {
        volatile uint32_t sink = 0;
        for (const Slot &s : slots) {
            BitBufferInit(const_cast<BitBuffer *>(&s.bb), const_cast<uint8_t *>(s.pkt), (uint32_t)s.pktSize);
            uint32_t frames = 0;
            int32_t st = s.dec->Decode(const_cast<BitBuffer *>(&s.bb),
                                       const_cast<uint8_t *>(s.out), s.samples, s.channels, &frames);
            if (st != ALAC_noErr) return -1;
            sink += s.out[0];
        }
        (void)sink;
        return 0;
    };

    if (runOnce() != 0) { fprintf(stderr, "warmup failure\n"); return 2; }

    double best = 1e300;
    for (uint32_t t = 0; t < 5; t++) {
        double t0 = threadCpuSeconds();
        for (uint32_t rd = 0; rd < rounds; rd++)
            if (runOnce() != 0) { fprintf(stderr, "decode failure\n"); return 2; }
        double e = threadCpuSeconds() - t0;
        if (e < best) best = e;
    }

    uint64_t totalPcmBytes = 0, totalPktBytes = 0;
    for (const Record &r : recs) { totalPcmBytes += r.pcm.size(); totalPktBytes += r.packet.size(); }
    double pcmMB = (double)totalPcmBytes * rounds / (1024.0 * 1024.0);
    double pktMB = (double)totalPktBytes * rounds / (1024.0 * 1024.0);
    printf("bench%s: %u rounds x5 (best %.4f s cpu), %.1f MB/s PCM out, %.1f MB/s packet in\n",
           fullOnly ? "(full-frames)" : "", rounds, best, pcmMB / best, pktMB / best);

    for (Slot &s : slots) { delete s.dec; free(s.pkt); free(s.out); }
    return 0;
}

int main(int argc, char **argv)
{
    if (argc < 3 && !(argc == 2 && strcmp(argv[1], "edge") == 0)) {
        fprintf(stderr, "usage: %s gen <outfile> | verify <corpus> | edge | fuzz <corpus> <iters> [seed] | bench <corpus> [rounds] [full]\n", argv[0]);
        return 2;
    }
    if (strcmp(argv[1], "gen") == 0)
        return genCorpus(argv[2]);
    if (strcmp(argv[1], "edge") == 0)
        return edgeCases();
    if (strcmp(argv[1], "verify") == 0)
        return verifyCorpus(argv[2]);
    if (strcmp(argv[1], "fuzz") == 0) {
        uint32_t iters = (uint32_t)strtoul(argv[3], NULL, 10);
        uint32_t seed = argc > 4 ? (uint32_t)strtoul(argv[4], NULL, 10) : 1u;
        return fuzzCorpus(argv[2], iters, seed);
    }
    if (strcmp(argv[1], "bench") == 0) {
        uint32_t rounds = argc > 3 ? (uint32_t)strtoul(argv[3], NULL, 10) : 20u;
        int fullOnly = argc > 4 && strcmp(argv[4], "full") == 0;
        return benchCorpus(argv[2], rounds, fullOnly);
    }
    fprintf(stderr, "unknown command %s\n", argv[1]);
    return 2;
}
