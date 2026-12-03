// Tests for the optional parallel multi-band receiver (GGWaveParallelRx).
//
// Two non-overlapping GGWave protocol parameter sets are used:
//   group 0: [DT] Fastest with freqStart = 24  (FFT bins 24..55)
//   group 1: [DT] Fastest with freqStart = 72  (FFT bins 72..103)
// so the two installations can emit at the same time over one PCM stream.
//
// The test encodes two variable-length messages with the existing encoder,
// offsets and mixes them, and checks packet identity, completion order,
// block-size handling, single-channel operation, incompatible configurations,
// resampling / 16-bit input and an interference control case.

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <string>
#include <vector>

#include "ggwave/ggwave.h"

namespace {

int g_failures = 0;
int g_checks   = 0;

void check(bool condition, const std::string & message) {
    ++g_checks;
    if (condition) {
        std::cout << "  [ok] " << message << '\n';
    } else {
        ++g_failures;
        std::cout << "  [FAIL] " << message << '\n';
    }
}

constexpr GGWave::ProtocolId kProtocol = GGWAVE_PROTOCOL_DT_FASTEST;
constexpr int kFreqStart0 = 24;
constexpr int kFreqStart1 = 72;
constexpr int kVolume = 25;

// one analysis frame is 1024 float samples; decode() expects blocks that
// contain at least a full frame, like the documented streaming interface
constexpr int kFrameBytesF32 = 1024*(int) sizeof(float);

struct Encoded {
    std::vector<uint8_t> bytes;
    int                  sampleSize = 0;
    float                sampleRate = 0.0f;
    int                  samplesPerFrame = 0;
};

// Encode one variable-length message, temporarily overriding the global Tx
// protocol freqStart so the waveform lands in the requested band.
Encoded encodeMessage(const std::string & payload, int freqStart,
                      float sampleRateInp, float sampleRateOut, float sampleRate,
                      GGWave::SampleFormat format) {
    auto parameters = GGWave::getDefaultParameters();
    parameters.payloadLength   = -1;
    parameters.sampleRateInp   = sampleRateInp;
    parameters.sampleRateOut   = sampleRateOut;
    parameters.sampleRate      = sampleRate;
    parameters.sampleFormatInp = format;
    parameters.sampleFormatOut = format;
    parameters.operatingMode   = GGWAVE_OPERATING_MODE_TX;

    const int savedFreqStart = GGWave::Protocols::tx()[kProtocol].freqStart;
    GGWave::Protocols::tx()[kProtocol].freqStart = (int16_t) freqStart;

    GGWave encoder(parameters);
    encoder.init(payload.c_str(), kProtocol, kVolume);
    const uint32_t nBytes = encoder.encode();

    GGWave::Protocols::tx()[kProtocol].freqStart = (int16_t) savedFreqStart;

    Encoded result;
    const auto * first = static_cast<const uint8_t *>(encoder.txWaveform());
    result.bytes.assign(first, first + nBytes);
    result.sampleSize = encoder.sampleSizeOut();
    result.sampleRate = sampleRateOut;
    result.samplesPerFrame = encoder.samplesPerFrame();
    return result;
}

GGWaveParallelRx::GroupConfig makeConfig(int freqStart,
                                         float sampleRateInp = 48000.0f,
                                         float sampleRate = 48000.0f,
                                         GGWave::SampleFormat format = GGWAVE_SAMPLE_FORMAT_F32) {
    auto parameters = GGWave::getDefaultParameters();
    parameters.payloadLength   = -1;
    parameters.sampleRateInp   = sampleRateInp;
    parameters.sampleRateOut   = sampleRateInp;
    parameters.sampleRate      = sampleRate;
    parameters.sampleFormatInp = format;
    parameters.sampleFormatOut = format;
    parameters.operatingMode   = GGWAVE_OPERATING_MODE_RX;
    parameters.soundMarkerThreshold = 3.0f;

    return { parameters, kProtocol, freqStart };
}

// Mix two float waveforms: group 1 starts offsetSamples after group 0.
std::vector<float> mixF32(const Encoded & a, const Encoded & b, int offsetSamples,
                          int band1JammerBins = 0) {
    const auto * sa = reinterpret_cast<const float *>(a.bytes.data());
    const auto * sb = reinterpret_cast<const float *>(b.bytes.data());
    const int na = (int) (a.bytes.size()/sizeof(float));
    const int nb = (int) (b.bytes.size()/sizeof(float));
    const int total = std::max(na, offsetSamples + nb) + 32*a.samplesPerFrame;

    std::vector<float> mixed(total, 0.0f);
    for (int i = 0; i < na; ++i) mixed[i] += sa[i];
    for (int i = 0; i < nb; ++i) mixed[offsetSamples + i] += sb[i];

    if (band1JammerBins > 0) {
        // loud narrow-band jammer inside group 1's band only; group 0's bins
        // (24..55) are never touched
        const float hzPerBin = 48000.0f/a.samplesPerFrame;
        for (int i = 0; i < total; ++i) {
            float v = 0.0f;
            for (int j = 0; j < band1JammerBins; ++j) {
                const int bin = kFreqStart1 + 2 + 8*j;
                const float phase = 2.0f*3.14159265f*bin*hzPerBin*i/48000.0f;
                v += 0.7f*sinf(phase);
            }
            mixed[i] += v;
        }
    }

    return mixed;
}

std::vector<GGWaveParallelRx::Packet>
streamF32(GGWaveParallelRx & rx, const std::vector<float> & mixed, int blockBytes) {
    std::vector<GGWaveParallelRx::Packet> packets;
    const auto * base = reinterpret_cast<const uint8_t *>(mixed.data());
    uint32_t totalBytes = (uint32_t)(mixed.size()*sizeof(float));

    for (uint32_t off = 0; off < totalBytes; ) {
        const uint32_t n = std::min((uint32_t) blockBytes, totalBytes - off);
        const void * views[GGWaveParallelRx::kMaxGroups];
        uint32_t sizes[GGWaveParallelRx::kMaxGroups];
        for (int g = 0; g < rx.numGroups(); ++g) {
            views[g] = base + off;
            sizes[g] = n;
        }
        rx.decode(views, sizes);
        rx.takePackets(packets);
        off += n;
    }
    return packets;
}

std::string packetData(const GGWaveParallelRx::Packet & p) {
    return std::string(p.data.begin(), p.data.end());
}

void printPackets(const std::vector<GGWaveParallelRx::Packet> & packets) {
    for (const auto & p : packets) {
        std::cout << "    packet group=" << p.groupId
                  << " protocol=" << p.protocolId
                  << " frame=" << p.frame
                  << " data='" << packetData(p) << "'\n";
    }
}

// 1. Two different-length messages, overlapping in time, default block size.
void testBasic() {
    std::cout << "test: basic parallel decode of two variable-length messages\n";
    const std::string msg0 = "A";
    const std::string msg1 = "station-beta-payload-0123456789";

    const auto sig0 = encodeMessage(msg0, kFreqStart0, 48000, 48000, 48000, GGWAVE_SAMPLE_FORMAT_F32);
    const auto sig1 = encodeMessage(msg1, kFreqStart1, 48000, 48000, 48000, GGWAVE_SAMPLE_FORMAT_F32);
    const int offset = 20*sig0.samplesPerFrame;
    auto mixed = mixF32(sig0, sig1, offset);

    auto configs = std::vector<GGWaveParallelRx::GroupConfig>{
        makeConfig(kFreqStart0), makeConfig(kFreqStart1) };
    GGWaveParallelRx * rx = GGWaveParallelRx::create(configs.data(), 2);
    check(rx != nullptr, "parallel receiver created for disjoint bands");

    auto packets = streamF32(*rx, mixed, kFrameBytesF32);
    printPackets(packets);
    check(packets.size() == 2, "both groups produced one packet");
    if (packets.size() == 2) {
        check(packetData(packets[0]) == msg0 && packets[0].groupId == 0,
              "group 0 packet identity is the short message");
        check(packetData(packets[1]) == msg1 && packets[1].groupId == 1,
              "group 1 packet identity is the long message");
        check(packets[0].protocolId == kProtocol && packets[1].protocolId == kProtocol,
              "packets carry the protocol id");
        check(packets[0].frame < packets[1].frame,
              "completion frames report the real order (short message first)");
    }
    delete rx;
}

// 2. Same stream decoded with several input block sizes.
void testBlockSizes() {
    std::cout << "test: different input block sizes\n";
    const std::string msg0 = "cue-1";
    const std::string msg1 = "the-quick-brown-fox-jumps-over";

    const auto sig0 = encodeMessage(msg0, kFreqStart0, 48000, 48000, 48000, GGWAVE_SAMPLE_FORMAT_F32);
    const auto sig1 = encodeMessage(msg1, kFreqStart1, 48000, 48000, 48000, GGWAVE_SAMPLE_FORMAT_F32);
    auto mixed = mixF32(sig0, sig1, 11*sig0.samplesPerFrame);

    // GGWave::decode keeps frame alignment only for blocks that are whole
    // multiples of an analysis frame (the documented streaming contract), so
    // the block sizes vary in whole-frame steps from one frame up.
    for (int blockBytes : { kFrameBytesF32, 2*kFrameBytesF32, 4*kFrameBytesF32,
                            8*kFrameBytesF32, 16*kFrameBytesF32 }) {
        auto configs = std::vector<GGWaveParallelRx::GroupConfig>{
            makeConfig(kFreqStart0), makeConfig(kFreqStart1) };
        GGWaveParallelRx * rx = GGWaveParallelRx::create(configs.data(), 2);
        auto packets = streamF32(*rx, mixed, blockBytes);
        const bool ok = packets.size() == 2 &&
                        packetData(packets[0]) == msg0 &&
                        packetData(packets[1]) == msg1;
        check(ok, "block size " + std::to_string(blockBytes) + " bytes decodes both messages");
        delete rx;
    }
}

// 3. Completion order follows the analysis frames; ties use config order.
void testOrdering() {
    std::cout << "test: completion order and same-frame tie breaking\n";

    // 3a. group 0 sends a long message first, group 1 a short one later:
    //     group 1 must finish first even though it is configured second.
    {
        const std::string longMsg  = "alpha-" + std::string(74, 'L'); // 80 bytes, ~377 frames
        const std::string shortMsg = "z";                              // ~50 frames
        const auto sig0 = encodeMessage(longMsg,  kFreqStart0, 48000, 48000, 48000, GGWAVE_SAMPLE_FORMAT_F32);
        const auto sig1 = encodeMessage(shortMsg, kFreqStart1, 48000, 48000, 48000, GGWAVE_SAMPLE_FORMAT_F32);
        auto mixed = mixF32(sig0, sig1, 60*sig0.samplesPerFrame);

        auto configs = std::vector<GGWaveParallelRx::GroupConfig>{
            makeConfig(kFreqStart0), makeConfig(kFreqStart1) };
        GGWaveParallelRx * rx = GGWaveParallelRx::create(configs.data(), 2);
        auto packets = streamF32(*rx, mixed, 2*kFrameBytesF32);
        printPackets(packets);
        check(packets.size() == 2, "reversed-order run produced two packets");
        if (packets.size() == 2) {
            check(packets[0].groupId == 1 && packetData(packets[0]) == shortMsg,
                  "later-starting short message of group 1 is taken first");
            check(packets[1].groupId == 0 && packetData(packets[1]) == longMsg,
                  "long message of group 0 is taken second");
            check(packets[0].frame < packets[1].frame, "frame positions explain the order");
        }
        delete rx;
    }

    // 3b. equal-length messages started at the same time complete on the same
    //     frame: ties are resolved by configuration order.
    {
        const std::string msg0 = "same-length-000";
        const std::string msg1 = "same-length-111";
        const auto sig0 = encodeMessage(msg0, kFreqStart0, 48000, 48000, 48000, GGWAVE_SAMPLE_FORMAT_F32);
        const auto sig1 = encodeMessage(msg1, kFreqStart1, 48000, 48000, 48000, GGWAVE_SAMPLE_FORMAT_F32);
        auto mixed = mixF32(sig0, sig1, 0);

        auto configs = std::vector<GGWaveParallelRx::GroupConfig>{
            makeConfig(kFreqStart0), makeConfig(kFreqStart1) };
        GGWaveParallelRx * rx = GGWaveParallelRx::create(configs.data(), 2);
        auto packets = streamF32(*rx, mixed, kFrameBytesF32);
        printPackets(packets);
        check(packets.size() == 2, "same-frame run produced two packets");
        if (packets.size() == 2) {
            check(packets[0].frame == packets[1].frame,
                  "both groups completed on the same analysis frame");
            check(packets[0].groupId == 0 && packets[1].groupId == 1,
                  "same-frame packets are ordered by configuration order");
        }
        delete rx;
    }
}

// 4. Only one installation transmits: exactly one packet comes out.
void testSingleChannel() {
    std::cout << "test: only one of the two bands carries a signal\n";
    const std::string msg1 = "lone-transmission-7";

    const auto sig1 = encodeMessage(msg1, kFreqStart1, 48000, 48000, 48000, GGWAVE_SAMPLE_FORMAT_F32);
    const int total = (int)(sig1.bytes.size()/sizeof(float)) + 32*sig1.samplesPerFrame;
    std::vector<float> mixed(total, 0.0f);
    const auto * s1 = reinterpret_cast<const float *>(sig1.bytes.data());
    for (size_t i = 0; i < sig1.bytes.size()/sizeof(float); ++i) mixed[i] += s1[i];

    auto configs = std::vector<GGWaveParallelRx::GroupConfig>{
        makeConfig(kFreqStart0), makeConfig(kFreqStart1) };
    GGWaveParallelRx * rx = GGWaveParallelRx::create(configs.data(), 2);
    auto packets = streamF32(*rx, mixed, kFrameBytesF32);
    printPackets(packets);
    check(packets.size() == 1, "exactly one packet received");
    if (packets.size() == 1) {
        check(packets[0].groupId == 1 && packetData(packets[0]) == msg1,
              "the single packet belongs to group 1 with the right payload");
    }
    delete rx;
}

// 5. Incompatible frequency configurations must be rejected, including the
//    actual marker and data bins.
void testIncompatible() {
    std::cout << "test: incompatible configurations are rejected\n";
    {
        auto configs = std::vector<GGWaveParallelRx::GroupConfig>{
            makeConfig(kFreqStart0), makeConfig(kFreqStart0) };
        GGWaveParallelRx * rx = GGWaveParallelRx::create(configs.data(), 2);
        check(rx == nullptr, "identical bands rejected (shared marker and data bins)");
        delete rx;
    }
    {
        // group 1 starts 16 bins later: data bins of a 1-byte protocol span 32
        // bins, so the bands still overlap
        auto configs = std::vector<GGWaveParallelRx::GroupConfig>{
            makeConfig(kFreqStart0), makeConfig(kFreqStart0 + 16) };
        GGWaveParallelRx * rx = GGWaveParallelRx::create(configs.data(), 2);
        check(rx == nullptr, "partially overlapping bands rejected");
        delete rx;
    }
    {
        // different FFT grids cannot be compared bin-by-bin
        auto cfg0 = makeConfig(kFreqStart0);
        auto cfg1 = makeConfig(kFreqStart1);
        cfg1.parameters.samplesPerFrame = 512;
        auto configs = std::vector<GGWaveParallelRx::GroupConfig>{ cfg0, cfg1 };
        GGWaveParallelRx * rx = GGWaveParallelRx::create(configs.data(), 2);
        check(rx == nullptr, "mismatched samplesPerFrame rejected");
        delete rx;
    }
    {
        // the disjoint pair itself must still pass
        auto configs = std::vector<GGWaveParallelRx::GroupConfig>{
            makeConfig(kFreqStart0), makeConfig(kFreqStart1) };
        GGWaveParallelRx * rx = GGWaveParallelRx::create(configs.data(), 2);
        check(rx != nullptr, "disjoint bands accepted");

        const auto bins0 = GGWaveParallelRx::groupBins(configs[0].parameters,
                                                       GGWave::Protocols::kDefault()[kProtocol]);
        check(bins0.markerBins.size() == 32 && bins0.dataBins.size() == 32,
              "group bin check covers 32 marker and 32 data bins for this protocol");
        check(bins0.markerBins.front() == kFreqStart0 && bins0.markerBins.back() == kFreqStart0 + 31,
              "marker bins match the frequencies actually used by the markers");
        delete rx;
    }
}

// 6. Resampling and 16-bit integer input: each group still converts and
//    resamples on its own.
void testResampledI16() {
    std::cout << "test: 24 kHz I16 input resampled to the 48 kHz analysis rate\n";
    const std::string msg0 = "i16-low-00";
    const std::string msg1 = "i16-high-1111";

    // encode at 24 kHz I16, analysis rate stays 48 kHz so bin indices match
    const auto sig0 = encodeMessage(msg0, kFreqStart0, 48000.0f, 24000.0f, 48000.0f, GGWAVE_SAMPLE_FORMAT_I16);
    const auto sig1 = encodeMessage(msg1, kFreqStart1, 48000.0f, 24000.0f, 48000.0f, GGWAVE_SAMPLE_FORMAT_I16);
    check(sig0.sampleSize == (int) sizeof(int16_t), "encoder produced 16-bit samples");

    const int n0 = (int)(sig0.bytes.size()/sizeof(int16_t));
    const int n1 = (int)(sig1.bytes.size()/sizeof(int16_t));
    const int offset = 17*sig0.samplesPerFrame/2; // frames refer to the analysis rate
    const int total = std::max(n0, offset + n1) + 32*(sig0.samplesPerFrame/2);

    std::vector<int16_t> mixed(total, 0);
    const auto * s0 = reinterpret_cast<const int16_t *>(sig0.bytes.data());
    const auto * s1 = reinterpret_cast<const int16_t *>(sig1.bytes.data());
    for (int i = 0; i < n0; ++i) {
        int32_t v = (int32_t) mixed[i] + s0[i]/2;
        mixed[i] = (int16_t) std::max(-32768, std::min(32767, v));
    }
    for (int i = 0; i < n1; ++i) {
        int32_t v = (int32_t) mixed[offset + i] + s1[i]/2;
        mixed[offset + i] = (int16_t) std::max(-32768, std::min(32767, v));
    }

    auto configs = std::vector<GGWaveParallelRx::GroupConfig>{
        makeConfig(kFreqStart0, 24000.0f, 48000.0f, GGWAVE_SAMPLE_FORMAT_I16),
        makeConfig(kFreqStart1, 24000.0f, 48000.0f, GGWAVE_SAMPLE_FORMAT_I16) };
    GGWaveParallelRx * rx = GGWaveParallelRx::create(configs.data(), 2);
    check(rx != nullptr, "resampled I16 parallel receiver created");

    std::vector<GGWaveParallelRx::Packet> packets;
    // whole input frames (at 24 kHz one frame is 512 samples); the decoder
    // resamples them to its 1024-sample analysis frames
    const int blockBytes = 1024*sizeof(int16_t);
    const auto * base = reinterpret_cast<const uint8_t *>(mixed.data());
    uint32_t totalBytes = (uint32_t)(mixed.size()*sizeof(int16_t));
    for (uint32_t off = 0; off < totalBytes; ) {
        const uint32_t n = std::min((uint32_t) blockBytes, totalBytes - off);
        const void * views[GGWaveParallelRx::kMaxGroups];
        uint32_t sizes[GGWaveParallelRx::kMaxGroups];
        for (int g = 0; g < rx->numGroups(); ++g) {
            views[g] = base + off;
            sizes[g] = n;
        }
        rx->decode(views, sizes);
        rx->takePackets(packets);
        off += n;
    }
    printPackets(packets);
    check(packets.size() == 2, "both messages decoded through resampled I16 input");
    if (packets.size() == 2) {
        check(packetData(packets[0]) == msg0 && packets[0].groupId == 0,
              "group 0 payload survives format conversion and resampling");
        check(packetData(packets[1]) == msg1 && packets[1].groupId == 1,
              "group 1 payload survives format conversion and resampling");
    }
    delete rx;
}

// 7. Interference control: a jammer confined to group 1's band breaks that
//    group while group 0 still decodes; without the jammer both decode.
void testInterference() {
    std::cout << "test: in-band interference breaks one group only\n";
    const std::string msg0 = "survives-0000";
    const std::string msg1 = "jammed-11111111";

    const auto sig0 = encodeMessage(msg0, kFreqStart0, 48000, 48000, 48000, GGWAVE_SAMPLE_FORMAT_F32);
    const auto sig1 = encodeMessage(msg1, kFreqStart1, 48000, 48000, 48000, GGWAVE_SAMPLE_FORMAT_F32);
    const int offset = 9*sig0.samplesPerFrame;

    {
        auto mixed = mixF32(sig0, sig1, offset, /*band1JammerBins=*/4);
        auto configs = std::vector<GGWaveParallelRx::GroupConfig>{
            makeConfig(kFreqStart0), makeConfig(kFreqStart1) };
        GGWaveParallelRx * rx = GGWaveParallelRx::create(configs.data(), 2);
        auto packets = streamF32(*rx, mixed, kFrameBytesF32);
        printPackets(packets);
        bool group0Ok = false;
        bool group1Present = false;
        for (const auto & p : packets) {
            if (p.groupId == 0 && packetData(p) == msg0) group0Ok = true;
            if (p.groupId == 1) group1Present = true;
        }
        check(group0Ok, "group 0 still decodes under interference on group 1");
        check(!group1Present, "group 1 fails to produce a packet under in-band jamming");
        delete rx;
    }
    {
        // control: the same signals without jamming both decode
        auto mixed = mixF32(sig0, sig1, offset, 0);
        auto configs = std::vector<GGWaveParallelRx::GroupConfig>{
            makeConfig(kFreqStart0), makeConfig(kFreqStart1) };
        GGWaveParallelRx * rx = GGWaveParallelRx::create(configs.data(), 2);
        auto packets = streamF32(*rx, mixed, kFrameBytesF32);
        check(packets.size() == 2, "control run without jammer decodes both groups");
        delete rx;
    }
}

// 8. Taking a finished group's packet must not clear the other group's
//    frame history: receivers keep advancing on subsequent audio.
void testHistoryKept() {
    std::cout << "test: taking packets does not reset the receivers' frame history\n";
    const std::string msg0 = "short";
    const std::string msg1 = "a-much-longer-message-that-finishes-well-after-group-zero";

    const auto sig0 = encodeMessage(msg0, kFreqStart0, 48000, 48000, 48000, GGWAVE_SAMPLE_FORMAT_F32);
    const auto sig1 = encodeMessage(msg1, kFreqStart1, 48000, 48000, 48000, GGWAVE_SAMPLE_FORMAT_F32);
    auto mixed = mixF32(sig0, sig1, 5*sig0.samplesPerFrame);

    auto configs = std::vector<GGWaveParallelRx::GroupConfig>{
        makeConfig(kFreqStart0), makeConfig(kFreqStart1) };
    GGWaveParallelRx * rx = GGWaveParallelRx::create(configs.data(), 2);

    std::vector<GGWaveParallelRx::Packet> packets;
    const int blockBytes = kFrameBytesF32;
    const auto * base = reinterpret_cast<const uint8_t *>(mixed.data());
    uint32_t totalBytes = (uint32_t)(mixed.size()*sizeof(float));
    bool tookEarly = false;
    for (uint32_t off = 0; off < totalBytes; ) {
        const uint32_t n = std::min((uint32_t) blockBytes, totalBytes - off);
        const void * views[GGWaveParallelRx::kMaxGroups];
        uint32_t sizes[GGWaveParallelRx::kMaxGroups];
        for (int g = 0; g < rx->numGroups(); ++g) {
            views[g] = base + off;
            sizes[g] = n;
        }
        rx->decode(views, sizes);

        std::vector<GGWaveParallelRx::Packet> step;
        rx->takePackets(step);
        for (auto & p : step) {
            packets.push_back(std::move(p));
            if (p.groupId == 0) tookEarly = true;
        }
        off += n;
    }

    check(tookEarly, "group 0 packet was taken before group 1 finished");
    check(packets.size() == 2, "group 1 frame history survived and its packet arrived later");
    if (packets.size() == 2) {
        check(packetData(packets[1]) == msg1 && packets[1].groupId == 1,
              "late group 1 packet keeps its identity");
        check(packets[1].frame > packets[0].frame, "late packet reports a later analysis frame");
    }

    // after draining, both receivers still process new audio frames
    const int64_t frameBefore = rx->group(1).rxFrameCount();
    std::vector<float> silence(16*1024, 0.0f);
    const void * views[GGWaveParallelRx::kMaxGroups];
    uint32_t sizes[GGWaveParallelRx::kMaxGroups];
    for (int g = 0; g < rx->numGroups(); ++g) {
        views[g] = silence.data();
        sizes[g] = (uint32_t) silence.size()*sizeof(float);
    }
    rx->decode(views, sizes);
    check(rx->group(1).rxFrameCount() > frameBefore,
          "receiver keeps analyzing frames after its queue was drained");
    delete rx;
}

// 9. Back-to-back packets in one band are both kept when polling is deferred.
void testBackToBackQueue() {
    std::cout << "test: queued back-to-back packets survive deferred polling\n";
    const std::string msgA = "first-packet";
    const std::string msgB = "second-packet-longer";

    const auto sigA = encodeMessage(msgA, kFreqStart0, 48000, 48000, 48000, GGWAVE_SAMPLE_FORMAT_F32);
    const auto sigB = encodeMessage(msgB, kFreqStart0, 48000, 48000, 48000, GGWAVE_SAMPLE_FORMAT_F32);

    const int na = (int)(sigA.bytes.size()/sizeof(float));
    const int nb = (int)(sigB.bytes.size()/sizeof(float));
    const int gap = 24*sigA.samplesPerFrame;
    std::vector<float> mixed(na + gap + nb + 16*sigA.samplesPerFrame, 0.0f);
    const auto * sa = reinterpret_cast<const float *>(sigA.bytes.data());
    const auto * sb = reinterpret_cast<const float *>(sigB.bytes.data());
    for (int i = 0; i < na; ++i) mixed[i] = sa[i];
    for (int i = 0; i < nb; ++i) mixed[na + gap + i] = sb[i];

    auto configs = std::vector<GGWaveParallelRx::GroupConfig>{
        makeConfig(kFreqStart0), makeConfig(kFreqStart1) };
    GGWaveParallelRx * rx = GGWaveParallelRx::create(configs.data(), 2);

    // feed the whole stream without draining the output queue in between
    const auto * base = reinterpret_cast<const uint8_t *>(mixed.data());
    uint32_t totalBytes = (uint32_t)(mixed.size()*sizeof(float));
    for (uint32_t off = 0; off < totalBytes; off += kFrameBytesF32) {
        const uint32_t n = std::min((uint32_t) kFrameBytesF32, totalBytes - off);
        const void * views[GGWaveParallelRx::kMaxGroups];
        uint32_t sizes[GGWaveParallelRx::kMaxGroups];
        for (int g = 0; g < rx->numGroups(); ++g) {
            views[g] = base + off;
            sizes[g] = n;
        }
        rx->decode(views, sizes);
    }

    std::vector<GGWaveParallelRx::Packet> packets;
    rx->takePackets(packets);
    printPackets(packets);
    check(packets.size() == 2, "both back-to-back packets of group 0 were queued");
    if (packets.size() == 2) {
        check(packets[0].groupId == 0 && packetData(packets[0]) == msgA,
              "first queued packet keeps its identity");
        check(packets[1].groupId == 0 && packetData(packets[1]) == msgB,
              "second queued packet keeps its identity");
        check(packets[0].frame < packets[1].frame,
              "queued packets remain ordered by completion frame");
    }
    delete rx;
}

// 10. The legacy C interface keeps working unchanged.
void testLegacyCInterface() {
    std::cout << "test: legacy single-band C interface\n";
    auto parameters = ggwave_getDefaultParameters();
    parameters.soundMarkerThreshold = 3.0f;
    ggwave_Instance instance = ggwave_init(parameters);
    check(instance >= 0, "ggwave_init returns a valid instance");

    const char * payload = "legacy-c";
    const int nWaveBytes = ggwave_encode(instance, payload, (int) strlen(payload),
                                         GGWAVE_PROTOCOL_DT_FASTEST, 25, nullptr, 1);
    check(nWaveBytes > 0, "ggwave_encode query reports waveform size");
    std::vector<char> wave(nWaveBytes);
    const int encoded = ggwave_encode(instance, payload, (int) strlen(payload),
                                      GGWAVE_PROTOCOL_DT_FASTEST, 25, wave.data(), 0);
    check(encoded == nWaveBytes, "ggwave_encode produces the waveform");

    char out[256];
    int ret = 0;
    const int frameBytes = 1024*(int) sizeof(float);
    for (int off = 0; off < encoded && ret <= 0; off += frameBytes) {
        const int n = std::min(frameBytes, encoded - off);
        ret = ggwave_decode(instance, wave.data() + off, n, out);
    }
    check(ret == (int) strlen(payload) && std::string(out, ret) == payload,
          "ggwave_decode returns the original payload");
    ggwave_free(instance);
}

} // namespace

int main() {
    GGWave::setLogFile(nullptr);

    testBasic();
    testBlockSizes();
    testOrdering();
    testSingleChannel();
    testIncompatible();
    testResampledI16();
    testInterference();
    testHistoryKept();
    testBackToBackQueue();
    testLegacyCInterface();

    std::cout << '\n' << (g_checks - g_failures) << '/' << g_checks
              << " checks passed\n";
    if (g_failures != 0) {
        std::cout << g_failures << " FAILURES\n";
        return 1;
    }
    std::cout << "ALL PARALLEL RX TESTS PASSED\n";
    return 0;
}
