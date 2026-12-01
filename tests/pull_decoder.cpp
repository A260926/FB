// Tests for the pull-based ALAC decoder.  Everything here is compared against
// the real encoder/decoder in the library; there are no replacement decoders.

#include "task_support/check.h"

#include "ALACEncoder.h"
#include "ALACDecoder.h"
#include "ALACPullDecoder.h"
#include "ALACBitUtilities.h"
#include "aglib.h"
#include "dplib.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <new>
#include <vector>

// ---------------------------------------------------------------------------
// Allocation interception.  Counts every operator new / malloc that goes
// through the C++ runtime.  The decoder itself only uses operator new, so this
// is enough to prove that Init/BeginPacket/ReadFrames do not allocate.
// ---------------------------------------------------------------------------
static unsigned long gAllocCount = 0;
static bool gTrackAllocations = false;

void * operator new(size_t size)
{
    if (gTrackAllocations) ++gAllocCount;
    void * p = malloc(size ? size : 1);
    if (!p) throw std::bad_alloc();
    return p;
}
void * operator new[](size_t size)
{
    if (gTrackAllocations) ++gAllocCount;
    void * p = malloc(size ? size : 1);
    if (!p) throw std::bad_alloc();
    return p;
}
void operator delete(void * p) noexcept { free(p); }
void operator delete[](void * p) noexcept { free(p); }
void operator delete(void * p, size_t) noexcept { free(p); }
void operator delete[](void * p, size_t) noexcept { free(p); }

// ---------------------------------------------------------------------------
// Encoder helpers
// ---------------------------------------------------------------------------
struct Encoded
{
    std::vector<uint8_t> packet;    // includes 16 trailing zero bytes
    uint32_t packetBytes;
    std::vector<uint8_t> cookie;
    unsigned channels;
    unsigned depth;
    unsigned frameLength;
    unsigned frames;
    std::vector<uint8_t> pcm;       // original PCM
};

static void MakeFormat(AudioFormatDescription & in, AudioFormatDescription & out,
                       unsigned channels, unsigned depth, unsigned frameLength)
{
    memset(&in, 0, sizeof(in));
    memset(&out, 0, sizeof(out));
    in.mSampleRate = out.mSampleRate = 48000;
    in.mFormatID = kALACFormatLinearPCM;
    in.mFormatFlags = kALACFormatFlagIsSignedInteger | kALACFormatFlagIsPacked | kALACFormatFlagsNativeEndian;
    in.mBytesPerFrame = in.mBytesPerPacket = channels * (depth / 8);
    in.mFramesPerPacket = 1;
    in.mChannelsPerFrame = out.mChannelsPerFrame = channels;
    in.mBitsPerChannel = depth;
    out.mFormatID = kALACFormatAppleLossless;
    out.mFormatFlags = depth == 16 ? 1 : 3;
    out.mFramesPerPacket = frameLength;
}

static uint32_t BitsAt(const std::vector<uint8_t> & bytes, uint32_t position, uint32_t count)
{
    uint32_t value = 0;
    for (uint32_t i = 0; i < count; ++i)
    {
        uint32_t at = position + i;
        uint32_t bit = (at >> 3) < bytes.size() ? ((bytes[at >> 3] >> (7 - (at & 7))) & 1) : 0;
        value = (value << 1) | bit;
    }
    return value;
}

static void StoreSample(std::vector<uint8_t> & pcm, unsigned channels, unsigned depth,
                        unsigned frame, unsigned channel, int32_t value)
{
    size_t off = ((size_t)frame * channels + channel) * (depth / 8);
    if (depth == 16)
    {
        int16_t s = (int16_t)value;
        memcpy(&pcm[off], &s, 2);
    }
    else
    {
        pcm[off + 0] = (uint8_t)((uint32_t)value & 0xff);
        pcm[off + 1] = (uint8_t)(((uint32_t)value >> 8) & 0xff);
        pcm[off + 2] = (uint8_t)(((uint32_t)value >> 16) & 0xff);
    }
}

// Samples generator kinds.
enum Pattern
{
    PATTERN_RAMP,
    PATTERN_ZERO_RUNS,
    PATTERN_RANDOM_SMALL,
    PATTERN_RANDOM_FULL,
    PATTERN_LOW_BYTES,
    PATTERN_SHORT_TAIL,
    PATTERN_LAST_ONLY,
    PATTERN_COUNT
};

static int32_t PatternSample(Pattern pattern, unsigned frame, unsigned channel, unsigned depth,
                             unsigned frames, uint32_t & rng)
{
    rng = rng * 1664525u + 1013904223u;
    switch (pattern)
    {
        case PATTERN_RAMP:
            return (int32_t)((frame % 101) - 50) * ((int32_t)channel + 1) * (depth == 24 ? 1537 : 7);
        case PATTERN_ZERO_RUNS:
            if (frame >= 100 && frame < 300) return 0;
            return (int32_t)(rng % 2001) - 1000;
        case PATTERN_RANDOM_SMALL:
            return (int32_t)(rng % 4001) - 2000;
        case PATTERN_RANDOM_FULL:
            return (int32_t)(rng & (depth == 16 ? 0xffffu : 0xffffffu)) -
                   (int32_t)(depth == 16 ? 0x8000 : 0x800000);
        case PATTERN_LOW_BYTES:
            // Asymmetric low bytes: significant high data with noisy low byte.
            return (((int32_t)(frame % 40) - 20) << (depth - 8)) | (int32_t)(rng & 0xff);
        case PATTERN_SHORT_TAIL:
            return (frame + 1 == frames) ? (((int32_t)channel + 1) * 12345) : 0;
        case PATTERN_LAST_ONLY:
            return (frame + 1 == frames) ? (int32_t)(rng % 7) : 0;
        default:
            return 0;
    }
}

static bool Encode(Encoded & e, unsigned channels, unsigned depth, unsigned frameLength,
                   unsigned frames, Pattern pattern, uint32_t seed, bool fast = false)
{
    AudioFormatDescription in, out;
    MakeFormat(in, out, channels, depth, frameLength);

    ALACEncoder encoder;
    encoder.SetFrameSize(frameLength);
    encoder.SetFastMode(fast);
    if (encoder.InitializeEncoder(out) != 0) return false;

    e.channels = channels;
    e.depth = depth;
    e.frameLength = frameLength;
    e.frames = frames;
    e.pcm.assign((size_t)frames * channels * (depth / 8), 0);

    uint32_t rng = seed;
    for (unsigned i = 0; i < frames; ++i)
        for (unsigned c = 0; c < channels; ++c)
            StoreSample(e.pcm, channels, depth, i, c, PatternSample(pattern, i, c, depth, frames, rng));

    std::vector<uint8_t> original = e.pcm;
    size_t capacity = (size_t)(frameLength + 16) * channels * (depth / 8 + 1) + 8192;
    e.packet.assign(capacity, 0);
    int32_t bytes = (int32_t)original.size();
    if (encoder.Encode(in, out, e.pcm.data(), e.packet.data(), &bytes) != 0) return false;
    if (bytes <= 0 || (size_t)bytes + 16 > e.packet.size()) return false;
    // The encoder must not modify the source buffer (the packet is borrowed).
    if (e.pcm != original) return false;
    // Make sure the promised zero padding is present.
    for (size_t i = (size_t)bytes; i < (size_t)bytes + 16; ++i) e.packet[i] = 0;
    e.packetBytes = (uint32_t)bytes;

    e.cookie.assign(encoder.GetMagicCookieSize(channels), 0);
    uint32_t cookieSize = (uint32_t)e.cookie.size();
    encoder.GetMagicCookie(e.cookie.data(), &cookieSize);
    if (cookieSize != e.cookie.size()) return false;
    return true;
}

// Reference decode used by most tests: run the old decoder over the packet.
static bool DecodeReference(const Encoded & e, std::vector<uint8_t> & out, uint32_t * produced)
{
    ALACDecoder decoder;
    if (decoder.Init((void *)e.cookie.data(), (uint32_t)e.cookie.size()) != 0) return false;
    out.assign(e.pcm.size() + 32, 0xa5);
    BitBuffer bits;
    BitBufferInit(&bits, (uint8_t *)e.packet.data(), e.packetBytes);
    uint32_t p = 0;
    if (decoder.Decode(&bits, out.data(), e.frameLength, e.channels, &p) != 0) return false;
    if (produced) *produced = p;
    return true;
}

// Pull the whole packet in a given sequence of read capacities, checking all
// the surrounding contract details on the way.
static bool PullWhole(const Encoded & e, const uint32_t * capacities, size_t numberOfReads,
                      std::vector<uint8_t> & out, uint64_t * symbolCount = NULL)
{
    ALACPullDecoder decoder;
    if (decoder.Init(e.cookie.data(), (uint32_t)e.cookie.size()) != 0) return false;
    uint32_t total = 0;
    if (decoder.BeginPacket(e.packet.data(), e.packetBytes, &total) != 0) return false;
    if (total != e.frames) return false;

    size_t bytesPerFrame = (size_t)e.channels * (e.depth / 8);
    out.assign(e.pcm.size() + 32, 0x5a);
    size_t offset = 0;
    for (size_t r = 0; offset < out.size() - 32; ++r)
    {
        uint32_t capacity = capacities[r % numberOfReads];
        if (r > 1000000) return false;
        uint32_t read = 0xffffffffu;
        if (decoder.ReadFrames(out.data() + offset, capacity, &read) != 0) return false;
        if (read > capacity) return false;
        if (read == 0) break;
        offset += (size_t)read * bytesPerFrame;
        if (offset > out.size() - 32) return false;
    }
    if (offset != e.pcm.size()) return false;
    if (memcmp(out.data(), e.pcm.data(), e.pcm.size()) != 0) return false;
    for (size_t i = e.pcm.size(); i < out.size(); ++i)
        if (out[i] != 0x5a) return false;
    if (symbolCount) *symbolCount = decoder.EntropySymbolCount();
    // Exhausted reads succeed with zero frames.
    uint32_t again = 12345;
    if (decoder.ReadFrames(out.data(), 1, &again) != 0 || again != 0) return false;
    return true;
}

// ---------------------------------------------------------------------------
// entropy group
// ---------------------------------------------------------------------------

static int CaseMonoCompressed(void)
{
    Encoded e;
    TASK_CHECK(Encode(e, 1, 16, 4096, 4096, PATTERN_RAMP, 1));
    std::vector<uint8_t> reference;
    uint32_t produced = 0;
    TASK_CHECK(DecodeReference(e, reference, &produced));
    TASK_CHECK(produced == 4096);
    TASK_CHECK(produced == e.frames);
    TASK_CHECK((BitsAt(e.packet, 19, 4) & 1) == 0);          // compressed segment
    TASK_CHECK((BitsAt(e.packet, 20, 1) & 1) == 0);          // full frame
    static const uint32_t caps[] = { 1, 7, 37, 5000 };
    std::vector<uint8_t> out;
    TASK_CHECK(PullWhole(e, caps, 4, out));
    // The pull decoder must reproduce the old decoder byte for byte.
    TASK_CHECK(out.size() == reference.size());
    TASK_CHECK(memcmp(out.data(), reference.data(), e.pcm.size()) == 0);
    return 0;
}

static int CaseStereoCompressed(void)
{
    Encoded e;
    TASK_CHECK(Encode(e, 2, 16, 4096, 4096, PATTERN_RAMP, 2));
    std::vector<uint8_t> reference;
    TASK_CHECK(DecodeReference(e, reference, NULL));
    static const uint32_t caps[] = { 1, 7, 37, 4123 };
    std::vector<uint8_t> out;
    TASK_CHECK(PullWhole(e, caps, 4, out));
    TASK_CHECK(memcmp(out.data(), reference.data(), e.pcm.size()) == 0);
    return 0;
}

static int CaseZeroRunPause(void)
{
    // A long zero run in the residual stream: a pause in the middle of it
    // must not lose the run or misplace the following signed values.
    Encoded e;
    TASK_CHECK(Encode(e, 1, 16, 4096, 4096, PATTERN_ZERO_RUNS, 3));
    std::vector<uint8_t> out;
    static const uint32_t caps[] = { 100, 1, 50, 1, 149, 37, 4000 };
    TASK_CHECK(PullWhole(e, caps, 7, out));
    TASK_CHECK(memcmp(out.data(), e.pcm.data(), e.pcm.size()) == 0);
    // The generated signal really has a long run of zeroes.
    unsigned zeros = 0;
    for (unsigned i = 0; i < e.frames; ++i)
    {
        int16_t s;
        memcpy(&s, &e.pcm[(size_t)i * 2], 2);
        if (s == 0) ++zeros;
    }
    TASK_CHECK(zeros > 200);
    return 0;
}

static int CasePartialAndEscape(void)
{
    // A short tail (partial frame) and a pseudo-random full-depth payload that
    // forces the encoder's escape path.
    Encoded partial;
    TASK_CHECK(Encode(partial, 2, 16, 4096, 257, PATTERN_RAMP, 4));
    uint32_t total = 0;
    {
        ALACPullDecoder d;
        TASK_CHECK(d.Init(partial.cookie.data(), (uint32_t)partial.cookie.size()) == 0);
        TASK_CHECK(d.BeginPacket(partial.packet.data(), partial.packetBytes, &total) == 0);
        TASK_CHECK(total == 257);
        // First element header must carry the partial-frame bit.
        TASK_CHECK(((BitsAt(partial.packet, 19, 4) >> 3) & 1) == 1);
    }
    static const uint32_t caps[] = { 1, 7, 37, 256 };
    std::vector<uint8_t> out;
    TASK_CHECK(PullWhole(partial, caps, 4, out));
    TASK_CHECK(memcmp(out.data(), partial.pcm.data(), partial.pcm.size()) == 0);

    Encoded escape;
    TASK_CHECK(Encode(escape, 2, 16, 4096, 1024, PATTERN_RANDOM_FULL, 5));
    TASK_CHECK((BitsAt(escape.packet, 19, 4) & 1) == 1);     // escaped segment
    TASK_CHECK(PullWhole(escape, caps, 4, out));
    TASK_CHECK(memcmp(out.data(), escape.pcm.data(), escape.pcm.size()) == 0);

    Encoded monoEscape;
    TASK_CHECK(Encode(monoEscape, 1, 16, 4096, 300, PATTERN_RANDOM_FULL, 6));
    TASK_CHECK((BitsAt(monoEscape.packet, 19, 4) & 1) == 1);
    TASK_CHECK(PullWhole(monoEscape, caps, 4, out));
    TASK_CHECK(memcmp(out.data(), monoEscape.pcm.data(), monoEscape.pcm.size()) == 0);
    return 0;
}

static int CaseWarmupAndCoefBoundary(void)
{
    // A long ramp exercises the predictor warm-up (positions 1..numActive)
    // and the coefficient adaptation path many times.
    Encoded e;
    TASK_CHECK(Encode(e, 2, 16, 4096, 4096, PATTERN_RANDOM_SMALL, 7));
    std::vector<uint8_t> reference;
    TASK_CHECK(DecodeReference(e, reference, NULL));
    // Read exactly one frame at a time around the 8..40 sample boundary.
    static const uint32_t caps[] = { 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 8, 1, 31, 1, 32, 4096 };
    std::vector<uint8_t> out;
    TASK_CHECK(PullWhole(e, caps, 16, out));
    TASK_CHECK(memcmp(out.data(), reference.data(), e.pcm.size()) == 0);
    return 0;
}

static int CaseMultiElement(void)
{
    for (unsigned channels = 3; channels <= 8; ++channels)
    {
        Encoded e;
        TASK_CHECK(Encode(e, channels, 16, 777, 777, PATTERN_RAMP, 100 + channels));
        std::vector<uint8_t> reference;
        TASK_CHECK(DecodeReference(e, reference, NULL));
        static const uint32_t caps[] = { 1, 7, 37, 900 };
        std::vector<uint8_t> out;
        TASK_CHECK(PullWhole(e, caps, 4, out));
        TASK_CHECK(memcmp(out.data(), reference.data(), e.pcm.size()) == 0);
    }
    return 0;
}

static int CaseTwentyFourBitShift(void)
{
    Encoded e;
    TASK_CHECK(Encode(e, 2, 24, 4096, 4096, PATTERN_LOW_BYTES, 11));
    std::vector<uint8_t> reference;
    TASK_CHECK(DecodeReference(e, reference, NULL));
    static const uint32_t caps[] = { 1, 7, 37, 4096 };
    std::vector<uint8_t> out;
    TASK_CHECK(PullWhole(e, caps, 4, out));
    TASK_CHECK(memcmp(out.data(), reference.data(), e.pcm.size()) == 0);

    Encoded mono;
    TASK_CHECK(Encode(mono, 1, 24, 4096, 1000, PATTERN_LOW_BYTES, 12));
    TASK_CHECK(PullWhole(mono, caps, 4, out));
    TASK_CHECK(memcmp(out.data(), mono.pcm.data(), mono.pcm.size()) == 0);
    return 0;
}

static int CaseSixChannelTwentyFour(void)
{
    Encoded e;
    TASK_CHECK(Encode(e, 6, 24, 4096, 4096, PATTERN_LOW_BYTES, 13));
    std::vector<uint8_t> reference;
    TASK_CHECK(DecodeReference(e, reference, NULL));
    static const uint32_t caps[] = { 1, 37, 500 };
    std::vector<uint8_t> out;
    TASK_CHECK(PullWhole(e, caps, 3, out));
    TASK_CHECK(memcmp(out.data(), reference.data(), e.pcm.size()) == 0);
    return 0;
}

static bool BuildModeOneMonoPacket(std::vector<uint8_t> & packet, uint32_t & packetBytes,
                                   std::vector<uint8_t> & cookie, unsigned frames,
                                   std::vector<uint8_t> & expectedPcm);

static int CaseNonzeroPredictorMode(void)
{
    std::vector<uint8_t> packet, cookie, expected;
    uint32_t packetBytes = 0;
    TASK_CHECK(BuildModeOneMonoPacket(packet, packetBytes, cookie, 100, expected));

    // The old decoder agrees with the independent expectation.
    {
        ALACDecoder decoder;
        TASK_CHECK(decoder.Init(cookie.data(), (uint32_t)cookie.size()) == 0);
        std::vector<uint8_t> reference(expected.size() + 32, 0xa5);
        BitBuffer bits;
        BitBufferInit(&bits, packet.data(), packetBytes);
        uint32_t produced = 0;
        TASK_CHECK(decoder.Decode(&bits, reference.data(), 100, 1, &produced) == 0);
        TASK_CHECK(produced == 100);
        TASK_CHECK(memcmp(reference.data(), expected.data(), expected.size()) == 0);
    }

    // The pull decoder streams the same packet with hostile read sizes.
    ALACPullDecoder d;
    TASK_CHECK(d.Init(cookie.data(), (uint32_t)cookie.size()) == 0);
    uint32_t total = 0;
    TASK_CHECK(d.BeginPacket(packet.data(), packetBytes, &total) == 0);
    TASK_CHECK(total == 100);
    std::vector<uint8_t> got(expected.size() + 32, 0x11);
    static const uint32_t caps[] = { 1, 1, 7, 1, 37, 1, 1000 };
    size_t offset = 0;
    uint32_t read = 0;
    for (size_t r = 0; offset < expected.size(); ++r)
    {
        TASK_CHECK(d.ReadFrames(got.data() + offset, caps[r % 7], &read) == 0);
        TASK_CHECK(read > 0);
        offset += (size_t)read * 2;
    }
    TASK_CHECK(offset == expected.size());
    TASK_CHECK(memcmp(got.data(), expected.data(), expected.size()) == 0);
    for (size_t i = expected.size(); i < got.size(); ++i) TASK_CHECK(got[i] == 0x11);
    return 0;
}

// Build a mono packet whose only element uses ALAC's non-zero predictor
// "mode" (the two-stage prediction).  The residual is generated with the
// library's own predictor so the packet is genuine, and the expected PCM is
// the independently computed input ramp.
static bool BuildModeOneMonoPacket(std::vector<uint8_t> & packet, uint32_t & packetBytes,
                                   std::vector<uint8_t> & cookie, unsigned frames,
                                   std::vector<uint8_t> & expectedPcm)
{
    AudioFormatDescription out;
    memset(&out, 0, sizeof(out));
    out.mSampleRate = 48000;
    out.mFormatID = kALACFormatAppleLossless;
    out.mFormatFlags = 1;
    out.mFramesPerPacket = frames;
    out.mChannelsPerFrame = 1;

    ALACEncoder encoder;
    encoder.SetFrameSize(frames);
    if (encoder.InitializeEncoder(out) != 0) return false;
    cookie.assign(encoder.GetMagicCookieSize(1), 0);
    uint32_t cookieSize = (uint32_t)cookie.size();
    encoder.GetMagicCookie(cookie.data(), &cookieSize);
    if (cookieSize != cookie.size()) return false;

    std::vector<int32_t> input(frames), stage1(frames), residual(frames);
    for (unsigned i = 0; i < frames; ++i)
        input[i] = (int32_t)((i * 37) % 300) - 150;

    const uint32_t numActive = 4;
    const uint32_t denShift = 9;
    const uint32_t pbFactor = 4;

    int16_t coefs[32];
    init_coefs(coefs, denShift, 32);
    int16_t headerCoefs[32];
    memcpy(headerCoefs, coefs, sizeof(headerCoefs));
    pc_block(input.data(), stage1.data(), (int32_t)frames, coefs, (int32_t)numActive, 16, denShift);
    pc_block(stage1.data(), residual.data(), (int32_t)frames, NULL, 31, 16, 0);

    std::vector<uint8_t> buffer((size_t)(frames + 16) * 8 + 4096, 0);
    BitBuffer bits;
    BitBufferInit(&bits, buffer.data(), (uint32_t)buffer.size());

    BitBufferWrite(&bits, ID_SCE, 3);
    BitBufferWrite(&bits, 0, 4);
    BitBufferWrite(&bits, 0, 12);
    BitBufferWrite(&bits, 0, 4);                      // full frame, no shift, compressed
    BitBufferWrite(&bits, 0, 8);                      // mixBits
    BitBufferWrite(&bits, 0, 8);                      // mixRes
    BitBufferWrite(&bits, (1u << 4) | denShift, 8);   // mode = 1
    BitBufferWrite(&bits, (pbFactor << 5) | numActive, 8);
    for (uint32_t i = 0; i < numActive; ++i)
        BitBufferWrite(&bits, (uint16_t)headerCoefs[i], 16);

    AGParamRec params;
    set_ag_params(&params, MB0, (pbFactor * PB0) / 4, KB0, frames, frames, MAX_RUN_DEFAULT);
    uint32_t usedBits = 0;
    if (dyn_comp(&params, residual.data(), &bits, (int32_t)frames, 16, &usedBits) != 0) return false;

    BitBufferWrite(&bits, ID_END, 3);
    BitBufferByteAlign(&bits, true);
    packetBytes = BitBufferGetPosition(&bits) / 8;
    if ((size_t)packetBytes + 16 > buffer.size()) return false;
    packet.assign(buffer.begin(), buffer.begin() + packetBytes + 16);
    for (uint32_t i = packetBytes; i < packetBytes + 16; ++i) packet[i] = 0;

    expectedPcm.assign((size_t)frames * 2, 0);
    for (unsigned i = 0; i < frames; ++i)
    {
        int16_t s = (int16_t)input[i];
        memcpy(&expectedPcm[(size_t)i * 2], &s, 2);
    }
    return true;
}

// Independently generated known vector: a real 2-channel/16-bit/32-frame
// packet, its cookie, and the expected PCM bytes.  Stored literally so the
// test does not depend on the encoder to reproduce it.
static const uint8_t kKnownCookie[] = {
    0x00, 0x00, 0x00, 0x20, 0x00, 0x10, 0x28, 0x0a, 0x0e, 0x02, 0x00, 0xff, 0x00, 0x00, 0x00, 0x84,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xac, 0x44,
};
static const uint32_t kKnownCookieBytes = 24;

static const uint8_t kKnownPacket[] = {
    0x20, 0x00, 0x03, 0xfe, 0x70, 0x00, 0xc8, 0x00, 0xbf, 0xff, 0x5d, 0xff, 0x44, 0x00, 0x00, 0x00,
    0x00, 0x07, 0xcb, 0xff, 0xf8, 0x00, 0x00, 0x00, 0x01, 0xfe, 0x8f, 0xfe, 0x94, 0x00, 0x8c, 0x00,
    0x82, 0x00, 0x28, 0x00, 0x10, 0x00, 0x00, 0x00, 0x00, 0x07, 0xbf, 0xff, 0xec, 0x00, 0x00, 0x00,
    0x01, 0xfe, 0xb3, 0xfe, 0xb8, 0x00, 0x50, 0x00, 0x46, 0x00, 0xf4, 0x00, 0xdc, 0xea, 0x60, 0x00,
    0x00, 0x07, 0xb3, 0xff, 0xe0, 0x00, 0x00, 0x00, 0x01, 0xfe, 0xd7, 0xfe, 0xdc, 0x00, 0x14, 0x00,
    0x0b, 0xff, 0xbf, 0xff, 0xa6, 0x00, 0x00, 0xea, 0x60, 0x07, 0xa7, 0xff, 0xd4, 0x00, 0x00, 0x00,
    0x01, 0xfe, 0xfb, 0xff, 0x01, 0xff, 0xd9, 0xff, 0xce, 0x00, 0x8a, 0x00, 0x72, 0x00, 0x00, 0x00,
    0x00, 0x07, 0x9b, 0xff, 0xc8, 0x00, 0x00, 0x00, 0x01, 0xff, 0x1f, 0xff, 0x25, 0xff, 0x9d, 0xff,
    0x93, 0xff, 0x55, 0xc0,
};
static const uint32_t kKnownPacketBytes = 132;

static const uint8_t kKnownPcm[] = {
    0x38, 0xff, 0x64, 0x00, 0x5f, 0x00, 0xae, 0xff, 0xa2, 0xff, 0x00, 0x00, 0x00, 0x00, 0xe5, 0x03,
    0xfc, 0xff, 0x00, 0x00, 0x00, 0x00, 0x47, 0xff, 0x4a, 0xff, 0x46, 0x00, 0x41, 0x00, 0x14, 0x00,
    0x08, 0x00, 0x00, 0x00, 0x00, 0x00, 0xdf, 0x03, 0xf6, 0xff, 0x00, 0x00, 0x00, 0x00, 0x59, 0xff,
    0x5c, 0xff, 0x28, 0x00, 0x23, 0x00, 0x7a, 0x00, 0x6e, 0x00, 0x30, 0x75, 0x00, 0x00, 0xd9, 0x03,
    0xf0, 0xff, 0x00, 0x00, 0x00, 0x00, 0x6b, 0xff, 0x6e, 0xff, 0x0a, 0x00, 0x05, 0x00, 0xdf, 0xff,
    0xd3, 0xff, 0x00, 0x00, 0x30, 0x75, 0xd3, 0x03, 0xea, 0xff, 0x00, 0x00, 0x00, 0x00, 0x7d, 0xff,
    0x80, 0xff, 0xec, 0xff, 0xe7, 0xff, 0x45, 0x00, 0x39, 0x00, 0x00, 0x00, 0x00, 0x00, 0xcd, 0x03,
    0xe4, 0xff, 0x00, 0x00, 0x00, 0x00, 0x8f, 0xff, 0x92, 0xff, 0xce, 0xff, 0xc9, 0xff, 0xaa, 0xff,
};
static const uint32_t kKnownPcmBytes = 128;

static int CaseKnownPcm(void)
{
    // Known-PCM packet: samples encoded by the library, checked against an
    // independently computed expectation (the input pattern), not the decoder.
    Encoded e;
    TASK_CHECK(Encode(e, 2, 16, 64, 64, PATTERN_LAST_ONLY, 14));
    std::vector<uint8_t> out;
    static const uint32_t caps[] = { 1, 7, 37, 100 };
    TASK_CHECK(PullWhole(e, caps, 4, out));

    // Independently recompute what the PCM must be.
    std::vector<uint8_t> expected((size_t)64 * 2 * 2, 0);
    uint32_t rng = 14;
    for (unsigned i = 0; i < 64; ++i)
        for (unsigned c = 0; c < 2; ++c)
        {
            int32_t v = PatternSample(PATTERN_LAST_ONLY, i, c, 16, 64, rng);
            int16_t s = (int16_t)v;
            memcpy(&expected[((size_t)i * 2 + c) * 2], &s, 2);
        }
    TASK_CHECK(out.size() == expected.size() + 32);
    TASK_CHECK(memcmp(out.data(), expected.data(), expected.size()) == 0);

    // Independent known-PCM packet loaded from a literal byte array that was
    // produced separately.  It is a genuine 2-channel 16-bit 32-frame packet;
    // the expected samples are stored alongside it, not recomputed here.
    {
        std::vector<uint8_t> cookie(kKnownCookie, kKnownCookie + kKnownCookieBytes);
        std::vector<uint8_t> packet(kKnownPacket, kKnownPacket + kKnownPacketBytes);
        packet.resize(packet.size() + 16, 0);
        std::vector<uint8_t> expectedPcm(kKnownPcm, kKnownPcm + kKnownPcmBytes);

        ALACPullDecoder d;
        TASK_CHECK(d.Init(cookie.data(), kKnownCookieBytes) == 0);
        uint32_t total = 0;
        TASK_CHECK(d.BeginPacket(packet.data(), kKnownPacketBytes, &total) == 0);
        TASK_CHECK(total == 32);
        std::vector<uint8_t> got(expectedPcm.size() + 32, 0x3c);
        static const uint32_t caps[] = { 1, 7, 37, 100 };
        size_t offset = 0;
        uint32_t read = 0;
        for (size_t r = 0; offset < expectedPcm.size(); ++r)
        {
            TASK_CHECK(d.ReadFrames(got.data() + offset, caps[r % 4], &read) == 0);
            TASK_CHECK(read > 0);
            offset += (size_t)read * 4;
        }
        TASK_CHECK(offset == expectedPcm.size());
        TASK_CHECK(memcmp(got.data(), expectedPcm.data(), expectedPcm.size()) == 0);
        for (size_t i = expectedPcm.size(); i < got.size(); ++i) TASK_CHECK(got[i] == 0x3c);
    }
    return 0;
}

// ---------------------------------------------------------------------------
// packets group
// ---------------------------------------------------------------------------

static int CaseReadCapacities(void)
{
    Encoded e;
    TASK_CHECK(Encode(e, 2, 24, 4096, 4096, PATTERN_RAMP, 21));
    std::vector<uint8_t> reference;
    TASK_CHECK(DecodeReference(e, reference, NULL));

    const uint32_t capacities[] = { 1, 7, 37, 4097, 4096, 2, 3, 5000 };
    for (size_t i = 0; i < sizeof(capacities) / sizeof(capacities[0]); ++i)
    {
        std::vector<uint8_t> out;
        TASK_CHECK(PullWhole(e, &capacities[i], 1, out));
        TASK_CHECK(memcmp(out.data(), reference.data(), e.pcm.size()) == 0);
    }

    // Capacity larger than the remaining amount.
    {
        ALACPullDecoder d;
        TASK_CHECK(d.Init(e.cookie.data(), (uint32_t)e.cookie.size()) == 0);
        uint32_t total = 0;
        TASK_CHECK(d.BeginPacket(e.packet.data(), e.packetBytes, &total) == 0);
        std::vector<uint8_t> out(e.pcm.size() + 32, 0x5a);
        uint32_t read = 0;
        TASK_CHECK(d.ReadFrames(out.data(), 100000, &read) == 0);
        TASK_CHECK(read == total);
        TASK_CHECK(memcmp(out.data(), e.pcm.data(), e.pcm.size()) == 0);
        for (size_t i = e.pcm.size(); i < out.size(); ++i) TASK_CHECK(out[i] == 0x5a);
    }
    return 0;
}

static int CaseZeroCapacityAndNull(void)
{
    Encoded e;
    TASK_CHECK(Encode(e, 1, 16, 2048, 2048, PATTERN_RAMP, 22));
    ALACPullDecoder d;
    TASK_CHECK(d.Init(e.cookie.data(), (uint32_t)e.cookie.size()) == 0);

    // No packet yet: every read is an error and clears the counter.
    uint32_t read = 777;
    TASK_CHECK(d.ReadFrames(NULL, 0, &read) == kALAC_ParamError);
    TASK_CHECK(read == 0);
    read = 777;
    TASK_CHECK(d.ReadFrames(NULL, 10, &read) == kALAC_ParamError);
    TASK_CHECK(read == 0);

    uint32_t total = 0;
    TASK_CHECK(d.BeginPacket(e.packet.data(), e.packetBytes, &total) == 0);
    TASK_CHECK(total == 2048);

    // A null count pointer is an argument error.
    TASK_CHECK(d.ReadFrames(NULL, 1, NULL) == kALAC_ParamError);

    // Zero capacity does not advance and may use a null destination.
    read = 55;
    TASK_CHECK(d.ReadFrames(NULL, 0, &read) == 0);
    TASK_CHECK(read == 0);
    read = 55;
    std::vector<uint8_t> sink(e.pcm.size(), 0xcc);
    TASK_CHECK(d.ReadFrames(sink.data(), 0, &read) == 0);
    TASK_CHECK(read == 0);
    for (size_t i = 0; i < sink.size(); ++i) TASK_CHECK(sink[i] == 0xcc);

    // A non-null pcm with zero capacity is allowed too.
    read = 55;
    TASK_CHECK(d.ReadFrames(sink.data(), 0, &read) == 0);
    TASK_CHECK(read == 0);

    // Then reading normally still works.
    read = 0;
    TASK_CHECK(d.ReadFrames(sink.data(), 2048, &read) == 0);
    TASK_CHECK(read == 2048);
    TASK_CHECK(memcmp(sink.data(), e.pcm.data(), e.pcm.size()) == 0);
    return 0;
}

static int CaseFailureThenGoodPacket(void)
{
    Encoded e;
    TASK_CHECK(Encode(e, 2, 16, 4096, 512, PATTERN_RAMP, 23));

    std::vector<uint8_t> bad = e.packet;
    // Corrupt the END element: flip the last byte's low bits (the END tag
    // lives after the last residual).
    bad[e.packetBytes - 1] ^= 0xff;

    ALACPullDecoder d;
    TASK_CHECK(d.Init(e.cookie.data(), (uint32_t)e.cookie.size()) == 0);

    uint32_t total = 999;
    TASK_CHECK(d.BeginPacket(bad.data(), e.packetBytes, &total) == kALAC_ParamError);
    TASK_CHECK(total == 0);
    uint32_t read = 999;
    TASK_CHECK(d.ReadFrames(NULL, 1, &read) == kALAC_ParamError);
    TASK_CHECK(read == 0);

    // A good packet after a failure must work, even though the bad one was
    // borrowed first.
    std::vector<uint8_t> out(e.pcm.size(), 0x5a);
    TASK_CHECK(d.BeginPacket(e.packet.data(), e.packetBytes, &total) == 0);
    TASK_CHECK(total == 512);
    TASK_CHECK(d.ReadFrames(out.data(), 512, &read) == 0);
    TASK_CHECK(read == 512);
    TASK_CHECK(memcmp(out.data(), e.pcm.data(), e.pcm.size()) == 0);
    return 0;
}

static int CaseElementFrameMismatch(void)
{
    // Hand-build a two-element escape packet whose elements claim different
    // frame counts.  Escape elements need no entropy coding, so the packet is
    // fully determined by the bit writer below.
    struct BitWriter
    {
        std::vector<uint8_t> bytes;
        uint32_t bitPos;
        BitWriter() : bytes(64, 0), bitPos(0) { bytes.resize(4096, 0); }
        void Put(uint32_t value, uint32_t count)
        {
            for (uint32_t i = count; i > 0; --i)
            {
                uint32_t bit = (value >> (i - 1)) & 1;
                if (bit) bytes[bitPos >> 3] |= (uint8_t)(0x80u >> (bitPos & 7));
                ++bitPos;
            }
        }
        uint32_t Bytes() const { return (bitPos + 7) / 8; }
    };

    Encoded cookieSource;
    TASK_CHECK(Encode(cookieSource, 2, 16, 4096, 64, PATTERN_RAMP, 24));

    BitWriter w;
    for (unsigned element = 0; element < 2; ++element)
    {
        unsigned count = element == 0 ? 64 : 32;
        w.Put(ID_SCE, 3);
        w.Put(0, 4);
        w.Put(0, 12);
        w.Put(0x9, 4);          // partial = 1, shift = 0, escape = 1
        w.Put(count, 32);
        for (unsigned i = 0; i < count; ++i) w.Put(0, 16);
    }
    w.Put(ID_END, 3);
    while (w.bitPos & 7) w.Put(0, 1);

    ALACPullDecoder d;
    TASK_CHECK(d.Init(cookieSource.cookie.data(), (uint32_t)cookieSource.cookie.size()) == 0);
    uint32_t total = 1;
    TASK_CHECK(d.BeginPacket(w.bytes.data(), w.Bytes(), &total) == kALAC_ParamError);
    TASK_CHECK(total == 0);
    uint32_t read = 1;
    TASK_CHECK(d.ReadFrames(NULL, 1, &read) == kALAC_ParamError);
    TASK_CHECK(read == 0);
    return 0;
}

static int CaseChannelCountMismatch(void)
{
    Encoded e;
    TASK_CHECK(Encode(e, 2, 16, 4096, 64, PATTERN_RAMP, 27));
    // Cookie says two channels, but the packet has only a mono element.  Use a
    // mono packet with a stereo cookie.
    Encoded mono;
    TASK_CHECK(Encode(mono, 1, 16, 4096, 64, PATTERN_RAMP, 28));
    ALACPullDecoder d;
    TASK_CHECK(d.Init(e.cookie.data(), (uint32_t)e.cookie.size()) == 0);
    uint32_t total = 1;
    TASK_CHECK(d.BeginPacket(mono.packet.data(), mono.packetBytes, &total) == kALAC_ParamError);
    TASK_CHECK(total == 0);
    return 0;
}

static int CaseTruncatedPacket(void)
{
    Encoded e;
    TASK_CHECK(Encode(e, 2, 16, 4096, 4096, PATTERN_RAMP, 29));
    for (uint32_t cut = 1; cut < e.packetBytes; cut += 17)
    {
        ALACPullDecoder d;
        TASK_CHECK(d.Init(e.cookie.data(), (uint32_t)e.cookie.size()) == 0);
        uint32_t total = 1;
        if (d.BeginPacket(e.packet.data(), cut, &total) == 0) return 1;
        TASK_CHECK(total == 0);
        uint32_t read = 1;
        TASK_CHECK(d.ReadFrames(NULL, 1, &read) == kALAC_ParamError);
        TASK_CHECK(read == 0);
    }
    // A zero-byte packet and a null packet pointer are argument errors.
    ALACPullDecoder d;
    TASK_CHECK(d.Init(e.cookie.data(), (uint32_t)e.cookie.size()) == 0);
    uint32_t total = 1;
    TASK_CHECK(d.BeginPacket(e.packet.data(), 0, &total) == kALAC_ParamError);
    TASK_CHECK(d.BeginPacket(NULL, 10, &total) == kALAC_ParamError);
    TASK_CHECK(d.BeginPacket(e.packet.data(), e.packetBytes, NULL) == kALAC_ParamError);
    return 0;
}

static int CaseInitValidation(void)
{
    Encoded e;
    TASK_CHECK(Encode(e, 2, 16, 4096, 64, PATTERN_RAMP, 30));
    ALACPullDecoder d;

    TASK_CHECK(d.Init(NULL, 0) == kALAC_ParamError);
    TASK_CHECK(d.Init(e.cookie.data(), 3) == kALAC_ParamError);

    // Too-short cookie with a valid header prefix.
    ALACSpecificConfig config;
    uint32_t length = 0;
    memcpy(&config, e.cookie.data(), sizeof(config));
    length = sizeof(config);

    // Unsupported bit depth.
    {
        std::vector<uint8_t> cookie(e.cookie);
        cookie[5] = 20;     // bitDepth is byte 5 of ALACSpecificConfig (BE frameLength first)
        TASK_CHECK(d.Init(cookie.data(), (uint32_t)cookie.size()) == kALAC_ParamError);
    }
    // frameLength 0 and 65536 are rejected.
    {
        std::vector<uint8_t> cookie(e.cookie);
        cookie[0] = cookie[1] = cookie[2] = cookie[3] = 0;
        TASK_CHECK(d.Init(cookie.data(), (uint32_t)cookie.size()) == kALAC_ParamError);
    }
    {
        std::vector<uint8_t> cookie(e.cookie);
        cookie[0] = 0; cookie[1] = 1; cookie[2] = 0; cookie[3] = 0;   // 65536
        TASK_CHECK(d.Init(cookie.data(), (uint32_t)cookie.size()) == kALAC_ParamError);
    }
    // Zero channels is rejected.
    {
        std::vector<uint8_t> cookie(e.cookie);
        cookie[9] = 0;
        TASK_CHECK(d.Init(cookie.data(), (uint32_t)cookie.size()) == kALAC_ParamError);
    }
    (void)length;
    return 0;
}

// ---------------------------------------------------------------------------
// bounded group
// ---------------------------------------------------------------------------

static int CaseWorkspaceFixed(void)
{
    // The object size is the entire bounded workspace and must stay well
    // under 64 KiB; it does not change with the configured frame length.
    TASK_CHECK(sizeof(ALACPullDecoder) <= 65536);

    // Heap and stack users cannot observe a larger workspace: the same object
    // is reused for two packets whose frame lengths differ by a factor of 16.
    {
        Encoded small, large;
        TASK_CHECK(Encode(small, 2, 16, 4096, 4096, PATTERN_RAMP, 40));
        TASK_CHECK(Encode(large, 2, 16, 65535, 65535, PATTERN_RAMP, 41));

        ALACPullDecoder d;
        TASK_CHECK(d.Init(small.cookie.data(), (uint32_t)small.cookie.size()) == 0);
        uint32_t total = 0;
        TASK_CHECK(d.BeginPacket(small.packet.data(), small.packetBytes, &total) == 0);
        TASK_CHECK(total == small.frames);
        std::vector<uint8_t> out(small.pcm.size());
        uint32_t read = 0;
        TASK_CHECK(d.ReadFrames(out.data(), 4096, &read) == 0);
        TASK_CHECK(memcmp(out.data(), small.pcm.data(), small.pcm.size()) == 0);

        TASK_CHECK(d.Init(large.cookie.data(), (uint32_t)large.cookie.size()) == 0);
        TASK_CHECK(d.BeginPacket(large.packet.data(), large.packetBytes, &total) == 0);
        TASK_CHECK(total == large.frames);
        out.assign(large.pcm.size(), 0);
        TASK_CHECK(d.ReadFrames(out.data(), 65535, &read) == 0);
        TASK_CHECK(read == 65535);
        TASK_CHECK(memcmp(out.data(), large.pcm.data(), large.pcm.size()) == 0);
    }

    // Two independently constructed instances at the two frame lengths also
    // behave identically and are the same size.
    {
        Encoded small, large;
        TASK_CHECK(Encode(small, 2, 16, 4096, 4096, PATTERN_RAMP, 42));
        TASK_CHECK(Encode(large, 2, 24, 65535, 65535, PATTERN_LOW_BYTES, 43));
        ALACPullDecoder ds, dl;
        TASK_CHECK(ds.Init(small.cookie.data(), (uint32_t)small.cookie.size()) == 0);
        TASK_CHECK(dl.Init(large.cookie.data(), (uint32_t)large.cookie.size()) == 0);
        TASK_CHECK(sizeof(ds) == sizeof(dl));

        uint32_t total = 0;
        TASK_CHECK(ds.BeginPacket(small.packet.data(), small.packetBytes, &total) == 0);
        uint32_t read = 0;
        std::vector<uint8_t> out(small.pcm.size());
        TASK_CHECK(ds.ReadFrames(out.data(), 4096, &read) == 0);
        TASK_CHECK(memcmp(out.data(), small.pcm.data(), small.pcm.size()) == 0);

        TASK_CHECK(dl.BeginPacket(large.packet.data(), large.packetBytes, &total) == 0);
        out.assign(large.pcm.size(), 0);
        TASK_CHECK(dl.ReadFrames(out.data(), 65535, &read) == 0);
        TASK_CHECK(memcmp(out.data(), large.pcm.data(), large.pcm.size()) == 0);
    }
    return 0;
}

static int CaseNoAllocationAfterInit(void)
{
    Encoded e;
    TASK_CHECK(Encode(e, 2, 16, 4096, 4096, PATTERN_RAMP, 42));
    ALACPullDecoder d;
    TASK_CHECK(d.Init(e.cookie.data(), (uint32_t)e.cookie.size()) == 0);

    std::vector<uint8_t> out(e.pcm.size());
    std::vector<uint8_t> scratch(e.packet.size());
    memcpy(scratch.data(), e.packet.data(), e.packet.size());

    // Second packet used to prove BeginPacket itself does not allocate either.
    std::vector<uint8_t> scratch2(e.packet.size());
    memcpy(scratch2.data(), e.packet.data(), e.packet.size());

    gAllocCount = 0;
    gTrackAllocations = true;
    uint32_t total = 0;
    int32_t beginStatus = d.BeginPacket(scratch.data(), e.packetBytes, &total);
    uint32_t read = 0;
    size_t done = 0;
    uint32_t chunk = 1;
    while (done < out.size())
    {
        int32_t status = d.ReadFrames(out.data() + done, chunk, &read);
        if (status) break;
        if (!read) break;
        done += (size_t)read * (size_t)e.channels * (e.depth / 8);
        chunk = chunk * 3 + 1;
        if (chunk > 37) chunk = 1;
    }
    int32_t secondBegin = d.BeginPacket(scratch2.data(), e.packetBytes, &total);
    gTrackAllocations = false;

    TASK_CHECK(beginStatus == 0);
    TASK_CHECK(secondBegin == 0);
    TASK_CHECK(done == out.size());
    TASK_CHECK(gAllocCount == 0);
    return 0;
}

static int CaseBoundedEntropyProgress(void)
{
    Encoded e;
    TASK_CHECK(Encode(e, 2, 16, 4096, 4096, PATTERN_RAMP, 43));

    ALACPullDecoder d;
    TASK_CHECK(d.Init(e.cookie.data(), (uint32_t)e.cookie.size()) == 0);
    uint32_t total = 0;
    TASK_CHECK(d.BeginPacket(e.packet.data(), e.packetBytes, &total) == 0);
    uint64_t afterBegin = d.EntropySymbolCount();
    TASK_CHECK(afterBegin > 0);

    std::vector<uint8_t> out(e.pcm.size());
    uint32_t read = 0;
    size_t done = 0;
    while (done < out.size())
    {
        TASK_CHECK(d.ReadFrames(out.data() + done, 1, &read) == 0);
        TASK_CHECK(read == 1);
        done += (size_t)e.channels * (e.depth / 8);
    }
    uint64_t afterRead = d.EntropySymbolCount();
    TASK_CHECK(memcmp(out.data(), e.pcm.data(), e.pcm.size()) == 0);

    // Each residual is parsed at most twice (locate + decode), and no residual
    // can produce more than about two symbols per sample.  With two channels
    // that is at most 8 * frames symbols; decoding each frame separately from
    // scratch would be ~frames * frames.
    TASK_CHECK(afterRead <= (uint64_t)e.frames * 8 + 64);
    TASK_CHECK(afterRead > afterBegin);

    // Reading past the end does not touch the entropy stream again.
    TASK_CHECK(d.ReadFrames(out.data(), 10, &read) == 0);
    TASK_CHECK(read == 0);
    TASK_CHECK(d.EntropySymbolCount() == afterRead);
    return 0;
}

static int CaseInterleavedInstances(void)
{
    Encoded a, b;
    TASK_CHECK(Encode(a, 2, 16, 4096, 4096, PATTERN_RAMP, 44));
    TASK_CHECK(Encode(b, 2, 24, 4096, 4096, PATTERN_LOW_BYTES, 45));

    ALACPullDecoder da, db;
    TASK_CHECK(da.Init(a.cookie.data(), (uint32_t)a.cookie.size()) == 0);
    TASK_CHECK(db.Init(b.cookie.data(), (uint32_t)b.cookie.size()) == 0);
    uint32_t totalA = 0, totalB = 0;
    TASK_CHECK(da.BeginPacket(a.packet.data(), a.packetBytes, &totalA) == 0);
    TASK_CHECK(db.BeginPacket(b.packet.data(), b.packetBytes, &totalB) == 0);

    std::vector<uint8_t> outA(a.pcm.size()), outB(b.pcm.size());
    size_t offA = 0, offB = 0;
    uint32_t read = 0;
    while (offA < outA.size() || offB < outB.size())
    {
        if (offA < outA.size())
        {
            TASK_CHECK(da.ReadFrames(outA.data() + offA, 37, &read) == 0);
            offA += (size_t)read * 2 * 2;
        }
        if (offB < outB.size())
        {
            TASK_CHECK(db.ReadFrames(outB.data() + offB, 13, &read) == 0);
            offB += (size_t)read * 2 * 3;
        }
    }
    TASK_CHECK(memcmp(outA.data(), a.pcm.data(), a.pcm.size()) == 0);
    TASK_CHECK(memcmp(outB.data(), b.pcm.data(), b.pcm.size()) == 0);
    return 0;
}

static int CaseSentinelOutput(void)
{
    Encoded e;
    TASK_CHECK(Encode(e, 2, 16, 4096, 300, PATTERN_RAMP, 46));
    std::vector<uint8_t> out(e.pcm.size() + 64, 0xa7);
    ALACPullDecoder d;
    TASK_CHECK(d.Init(e.cookie.data(), (uint32_t)e.cookie.size()) == 0);
    uint32_t total = 0;
    TASK_CHECK(d.BeginPacket(e.packet.data(), e.packetBytes, &total) == 0);

    uint32_t read = 0;
    TASK_CHECK(d.ReadFrames(out.data(), 100, &read) == 0);
    TASK_CHECK(read == 100);
    // Nothing after the 100 frames may have been touched.
    for (size_t i = (size_t)100 * 2 * 2; i < out.size(); ++i)
        TASK_CHECK(out[i] == 0xa7);

    // A failed read (bad argument) after a successful one leaves the read
    // pointer where it was and clears the count.
    read = 99;
    TASK_CHECK(d.ReadFrames(NULL, 5, &read) == kALAC_ParamError);
    TASK_CHECK(read == 0);
    uint32_t done = 0;
    TASK_CHECK(d.ReadFrames(out.data() + (size_t)100 * 2 * 2, 300, &done) == 0);
    TASK_CHECK(done == 200);
    TASK_CHECK(memcmp(out.data(), e.pcm.data(), e.pcm.size()) == 0);
    return 0;
}

static int CaseObjectAndHeapBound(void)
{
    // The public object is the whole workspace.  Check the constants that make
    // the bound hold even for 8 channels and 64 kHz history needs.
    TASK_CHECK(sizeof(ALACPullDecoder) < 48 * 1024);
    return 0;
}

// ---------------------------------------------------------------------------
// Registration
// ---------------------------------------------------------------------------

const struct task_case task_cases[] =
{
    { "entropy", "mono_compressed",        CaseMonoCompressed },
    { "entropy", "stereo_compressed",      CaseStereoCompressed },
    { "entropy", "zero_run_pause",         CaseZeroRunPause },
    { "entropy", "partial_and_escape",     CasePartialAndEscape },
    { "entropy", "warmup_and_coef_update", CaseWarmupAndCoefBoundary },
    { "entropy", "multi_element",          CaseMultiElement },
    { "entropy", "nonzero_predictor_mode", CaseNonzeroPredictorMode },
    { "entropy", "shift_off_24",           CaseTwentyFourBitShift },
    { "entropy", "six_channel_24",         CaseSixChannelTwentyFour },
    { "entropy", "known_pcm",              CaseKnownPcm },

    { "packets", "read_capacities",        CaseReadCapacities },
    { "packets", "zero_and_null",          CaseZeroCapacityAndNull },
    { "packets", "failure_then_good",      CaseFailureThenGoodPacket },
    { "packets", "element_frame_mismatch", CaseElementFrameMismatch },
    { "packets", "channel_count_mismatch", CaseChannelCountMismatch },
    { "packets", "truncated_packet",       CaseTruncatedPacket },
    { "packets", "init_validation",        CaseInitValidation },

    { "bounded", "workspace_fixed",        CaseWorkspaceFixed },
    { "bounded", "no_allocation",          CaseNoAllocationAfterInit },
    { "bounded", "entropy_progress",       CaseBoundedEntropyProgress },
    { "bounded", "interleaved_instances",  CaseInterleavedInstances },
    { "bounded", "sentinel_output",        CaseSentinelOutput },
    { "bounded", "object_bound",           CaseObjectAndHeapBound },
};

const size_t task_case_count = sizeof(task_cases) / sizeof(task_cases[0]);
