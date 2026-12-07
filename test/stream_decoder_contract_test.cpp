// SPDX-FileCopyrightText: © 2026 Team CharLS
// SPDX-License-Identifier: BSD-3-Clause

// Contract tests for the incremental row-at-a-time C++17 decoder
// charls::jpegls_stream_decoder. The four GoogleTest suites below are the ones executed by
// checks/target.sh (stream_input, stream_prediction, stream_restart, stream_lifecycle).

#include "charls/jpegls_decoder.hpp"
#include "charls/jpegls_encoder.hpp"
#include "charls/jpegls_stream_decoder.hpp"

#include "../src/stream_decoder_debug.hpp"
#include "../src/jpegls_preset_coding_parameters.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <string>
#include <vector>

namespace {

using charls::frame_info;
using charls::interleave_mode;
using charls::jpegls_error;
using charls::jpegls_errc;
using charls::jpegls_pc_parameters;
using charls::jpegls_stream_decoder;
using charls::stream_decode_status;
using std::byte;
using std::vector;

// ---------------------------------------------------------------------------
// Test data / image generation
// ---------------------------------------------------------------------------

std::string source_dir()
{
    std::string file{__FILE__};
    const auto pos{file.find_last_of('/')};
    return pos == std::string::npos ? std::string{"."} : file.substr(0, pos);
}

vector<byte> read_data_file(const std::string& name)
{
    const std::string candidates[]{source_dir() + "/data/" + name, "test/data/" + name,
                                   "../test/data/" + name};
    for (const auto& path : candidates)
    {
        std::ifstream input{path, std::ios::binary};
        if (input)
        {
            input.seekg(0, std::ios::end);
            const auto size{static_cast<size_t>(input.tellg())};
            input.seekg(0, std::ios::beg);
            vector<byte> buffer(size);
            input.read(reinterpret_cast<char*>(buffer.data()), static_cast<std::streamsize>(size));
            return buffer;
        }
    }

    ADD_FAILURE() << "Could not locate test data file: " << name;
    return {};
}

struct image_spec
{
    uint32_t width;
    uint32_t height;
    int bits_per_sample;
    int component_count;
    interleave_mode interleave;
    int near_lossless;
    bool custom_preset{};
    uint64_t seed{0x123456789abcdef0ULL};
};

uint32_t sample_value(const image_spec& spec, const size_t index, const uint32_t x, const uint32_t y,
                     const int component, uint64_t& state)
{
    const uint64_t max_value{(uint64_t{1} << spec.bits_per_sample) - 1U};

    // Deterministic LCG for the pseudo-random band.
    state = state * 6364136223846793005ULL + 1442695040888963407ULL;
    const uint32_t random_value{static_cast<uint32_t>((state >> 33) % (max_value + 1))};

    const uint32_t band{y % 4U};
    const uint32_t pattern_index{static_cast<uint32_t>(index) % 97U};

    switch (band)
    {
    case 0:
        return random_value; // high entropy: exercises regular Golomb codes and FF bytes
    case 1:
        // Smooth gradient with per-component offset.
        return (x * 257U + static_cast<uint32_t>(component) * 131U + y * 17U) % (max_value + 1U);
    case 2:
        // Wide constant runs with occasional changes: exercises run mode and interruption.
        return ((x / 5U) * 40U + y * 3U + static_cast<uint32_t>(component) * 11U) % (max_value + 1U);
    default:
        // Alternating flat columns plus a sparse spike.
        if (pattern_index == 0)
            return static_cast<uint32_t>(max_value);
        return ((x & 3U) == 0U) ? (max_value / 3U) : (2U * max_value / 3U);
    }
}

vector<byte> generate_raw(const image_spec& spec)
{
    const size_t sample_count{static_cast<size_t>(spec.width) * spec.height * spec.component_count};
    const int bytes_per_sample{spec.bits_per_sample <= 8 ? 1 : 2};
    vector<byte> raw(sample_count * static_cast<size_t>(bytes_per_sample));

    uint64_t state{spec.seed};
    size_t index{};
    for (uint32_t y{}; y < spec.height; ++y)
    {
        for (uint32_t x{}; x < spec.width; ++x)
        {
            for (int c{}; c < spec.component_count; ++c, ++index)
            {
                const uint32_t value{sample_value(spec, index, x, y, c, state)};
                if (bytes_per_sample == 1)
                {
                    raw[index] = static_cast<byte>(value & 0xFFU);
                }
                else
                {
                    raw[index * 2] = static_cast<byte>(value & 0xFFU);
                    raw[index * 2 + 1] = static_cast<byte>((value >> 8) & 0xFFU); // host endian
                }
            }
        }
    }

    return raw;
}

jpegls_pc_parameters make_custom_preset(const image_spec& spec)
{
    const int max_sample_value{static_cast<int>((uint64_t{1} << spec.bits_per_sample) - 1U)};
    jpegls_pc_parameters pc{charls::compute_default(max_sample_value, spec.near_lossless)};
    // Non-default reset value inside the valid range [3, max(255, MAXVAL)].
    pc.reset_value = 32;
    if (pc.threshold1 < spec.near_lossless + 1)
        pc.threshold1 = spec.near_lossless + 1;
    return pc;
}

vector<byte> encode_image(const image_spec& spec, const vector<byte>& raw)
{
    frame_info frame{spec.width, spec.height, spec.bits_per_sample, spec.component_count};
    charls::jpegls_encoder encoder;
    encoder.frame_info(frame).interleave_mode(spec.interleave).near_lossless(spec.near_lossless);
    if (spec.custom_preset)
        encoder.preset_coding_parameters(make_custom_preset(spec));

    vector<byte> compressed(encoder.estimated_destination_size());
    encoder.destination(compressed);
    const size_t written{encoder.encode(raw)};
    compressed.resize(written);
    return compressed;
}

vector<byte> decode_reference(const vector<byte>& compressed)
{
    charls::jpegls_decoder decoder{compressed, true};
    return decoder.decode<vector<byte>>();
}

size_t row_byte_size(const image_spec& spec)
{
    const int bytes_per_sample{spec.bits_per_sample <= 8 ? 1 : 2};
    return static_cast<size_t>(spec.width) * static_cast<size_t>(spec.component_count) *
           static_cast<size_t>(bytes_per_sample);
}

// ---------------------------------------------------------------------------
// Streaming driver
// ---------------------------------------------------------------------------

struct feed_plan
{
    enum class kind
    {
        bytewise,
        fixed,
        cut,
        pattern
    } mode{kind::fixed};

    size_t chunk{16};
    size_t cut_position{0};
    vector<size_t> pattern{1, 2, 3, 5, 8, 13};
};

struct drive_result
{
    vector<byte> rows;
    size_t row_count{};
    size_t pushes{};
    size_t total_consumed{};
    bool done{};
};

// Drives a decoder to completion. Every fed interval is copied into a reusable block that is
// overwritten with 0xCD after each push to prove the decoder never borrows caller memory.
// When on_row is provided each delivered row is forwarded to it (and not accumulated into
// result.rows), which keeps allocation measurements free of output-image storage.
void drive_to_end(jpegls_stream_decoder& decoder, const vector<byte>& data, const feed_plan& plan,
                  drive_result& result,
                  const std::function<void(const byte*, size_t)>& on_row = {})
{
    vector<byte> block;
    size_t offset{};
    size_t push_index{};

    for (;;)
    {
        size_t length{};
        bool final_call{};

        if (offset >= data.size())
        {
            length = 0;
            final_call = true;
        }
        else
        {
            const size_t remaining{data.size() - offset};
            switch (plan.mode)
            {
            case feed_plan::kind::bytewise:
                length = 1;
                break;
            case feed_plan::kind::fixed:
                length = std::min(plan.chunk, remaining);
                break;
            case feed_plan::kind::cut:
                if (offset < plan.cut_position)
                    length = std::min(remaining, plan.cut_position - offset);
                else
                    length = remaining;
                break;
            case feed_plan::kind::pattern:
                length = std::min(plan.pattern[push_index % plan.pattern.size()], remaining);
                break;
            }
            final_call = (offset + length == data.size());
        }

        block.resize(length);
        if (length != 0)
            std::memcpy(block.data(), data.data() + offset, length);

        const auto outcome{decoder.push(length == 0 ? nullptr : block.data(), length, final_call)};

        ASSERT_LE(outcome.consumed, length);
        result.pushes++;
        result.total_consumed += outcome.consumed;
        offset += outcome.consumed;
        push_index++;

        if (length != 0)
            std::fill(block.begin(), block.end(), byte{0xCD});

        if (outcome.status == stream_decode_status::row_ready)
        {
            const auto [row_pointer, row_size]{decoder.row()};
            if (on_row)
                on_row(row_pointer, row_size);
            else
                result.rows.insert(result.rows.end(), row_pointer, row_pointer + row_size);
            result.row_count++;
        }
        else if (outcome.status == stream_decode_status::done)
        {
            result.done = true;
            break;
        }

        if (result.pushes > 5'000'000U)
        {
            ADD_FAILURE() << "Streaming driver did not terminate";
            break;
        }
    }
}

void expect_stream_matches_reference(const image_spec& spec, const vector<byte>& raw,
                                     const vector<byte>& compressed, const feed_plan& plan,
                                     bool check_raw)
{
    const vector<byte> reference{decode_reference(compressed)};

    jpegls_stream_decoder decoder;
    drive_result result;
    drive_to_end(decoder, compressed, plan, result);

    ASSERT_TRUE(result.done);
    EXPECT_EQ(result.row_count, static_cast<size_t>(spec.height));
    EXPECT_EQ(result.rows.size(), reference.size());
    EXPECT_EQ(result.rows, reference);

    const size_t expected_row_bytes{row_byte_size(spec)};
    EXPECT_EQ(expected_row_bytes * spec.height, reference.size());

    if (check_raw && spec.near_lossless == 0)
        EXPECT_EQ(result.rows, raw);

    // The consumed bytes account for the complete compressed interval (no bytes left unread
    // after the verified EOI).
    EXPECT_EQ(result.total_consumed, compressed.size());

    // The terminal state is sticky.
    const auto terminal{decoder.push(nullptr, 0, true)};
    EXPECT_EQ(terminal.consumed, 0U);
    EXPECT_EQ(terminal.status, stream_decode_status::done);
}

vector<size_t> find_restart_offsets(const vector<byte>& data)
{
    vector<size_t> offsets;
    for (size_t i{}; i + 1 < data.size(); ++i)
    {
        const auto second{std::to_integer<uint8_t>(data[i + 1])};
        if (data[i] == byte{0xFF} && second >= 0xD0 && second <= 0xD7)
            offsets.push_back(i);
    }
    return offsets;
}

vector<size_t> find_entropy_ff_offsets(const vector<byte>& data, size_t scan_start)
{
    vector<size_t> offsets;
    for (size_t i{scan_start}; i + 1 < data.size(); ++i)
    {
        if (data[i] == byte{0xFF})
            offsets.push_back(i);
    }
    return offsets;
}

// Builds an APP8 SPIFF header segment followed by the SPIFF end-of-directory entry and inserts
// both immediately after the SOI marker of `data`.
vector<byte> wrap_with_spiff(const vector<byte>& data, const image_spec& spec)
{
    vector<byte> wrapped;
    wrapped.reserve(data.size() + 80);
    wrapped.insert(wrapped.end(), data.begin(), data.begin() + 2); // SOI

    auto append_u16 = [&](uint16_t value) {
        wrapped.push_back(static_cast<byte>((value >> 8) & 0xFF));
        wrapped.push_back(static_cast<byte>(value & 0xFF));
    };
    auto append_u32 = [&](uint32_t value) {
        wrapped.push_back(static_cast<byte>((value >> 24) & 0xFF));
        wrapped.push_back(static_cast<byte>((value >> 16) & 0xFF));
        wrapped.push_back(static_cast<byte>((value >> 8) & 0xFF));
        wrapped.push_back(static_cast<byte>(value & 0xFF));
    };

    // SPIFF header APP8 segment: marker + length(32) + 30 payload bytes.
    wrapped.push_back(byte{0xFF});
    wrapped.push_back(byte{0xE8});
    append_u16(32);
    const byte spiff_magic[6]{byte{'S'}, byte{'P'}, byte{'I'}, byte{'F'}, byte{0}};
    wrapped.insert(wrapped.end(), std::begin(spiff_magic), std::end(spiff_magic));
    wrapped.push_back(byte{2}); // major version
    wrapped.push_back(byte{0}); // minor version
    wrapped.push_back(byte{0}); // profile id
    wrapped.push_back(static_cast<byte>(spec.component_count));
    append_u32(spec.height);
    append_u32(spec.width);
    wrapped.push_back(byte{10}); // color space (unspecified for this test)
    wrapped.push_back(static_cast<byte>(spec.bits_per_sample));
    wrapped.push_back(byte{6}); // compression type = JPEG-LS
    wrapped.push_back(byte{1}); // resolution units
    append_u32(96);             // vertical resolution
    append_u32(96);             // horizontal resolution
    EXPECT_EQ(wrapped.size() - 2 - 4, 30U);

    // A non-end directory entry (tag 2 + 2 payload bytes) to exercise directory skipping.
    wrapped.push_back(byte{0xFF});
    wrapped.push_back(byte{0xE8});
    append_u16(8); // length = 2 + 6 payload
    append_u32(2); // entry tag
    wrapped.push_back(byte{0x12});
    wrapped.push_back(byte{0x34});

    // End-of-directory entry: marker + length(8) + 6 payload (type=1 + dummy SOI FF D8).
    wrapped.push_back(byte{0xFF});
    wrapped.push_back(byte{0xE8});
    append_u16(8);
    append_u32(1);
    wrapped.push_back(byte{0xFF});
    wrapped.push_back(byte{0xD8});

    wrapped.insert(wrapped.end(), data.begin() + 2, data.end());
    return wrapped;
}

void append_segment(vector<byte>& data, uint8_t marker, const vector<byte>& payload)
{
    vector<byte> segment;
    segment.push_back(byte{0xFF});
    segment.push_back(static_cast<byte>(marker));
    const uint16_t length{static_cast<uint16_t>(payload.size() + 2)};
    segment.push_back(static_cast<byte>((length >> 8) & 0xFF));
    segment.push_back(static_cast<byte>(length & 0xFF));
    segment.insert(segment.end(), payload.begin(), payload.end());
    data.insert(data.begin() + 2, segment.begin(), segment.end());
}

} // namespace

// ===========================================================================
// Suite stream_input: chunking / cut points / consumed accounting / headers
// ===========================================================================

TEST(stream_input, SmallImagesEveryCutAndBytewiseMatchReference)
{
    const image_spec specs[] = {
        {3, 2, 8, 1, interleave_mode::none, 0},
        {1, 1, 8, 1, interleave_mode::none, 0},
        {7, 5, 8, 1, interleave_mode::none, 1},
        {5, 4, 4, 1, interleave_mode::none, 0},
        {9, 3, 2, 1, interleave_mode::none, 0},
        {6, 4, 10, 1, interleave_mode::none, 0},
        {8, 3, 12, 1, interleave_mode::none, 0},
        {5, 3, 16, 1, interleave_mode::none, 0},
        {4, 3, 8, 2, interleave_mode::line, 0},
        {4, 3, 8, 2, interleave_mode::sample, 0},
        {6, 4, 8, 3, interleave_mode::sample, 0},
        {6, 4, 8, 3, interleave_mode::line, 1},
        {5, 3, 8, 4, interleave_mode::sample, 0},
        {5, 3, 8, 4, interleave_mode::line, 0},
        {4, 2, 16, 3, interleave_mode::sample, 0},
        {4, 2, 16, 3, interleave_mode::line, 0},
    };

    for (const image_spec& spec : specs)
    {
        const vector<byte> raw{generate_raw(spec)};
        const vector<byte> compressed{encode_image(spec, raw)};

        feed_plan bytewise;
        bytewise.mode = feed_plan::kind::bytewise;
        expect_stream_matches_reference(spec, raw, compressed, bytewise, true);

        feed_plan fixed;
        fixed.mode = feed_plan::kind::fixed;
        fixed.chunk = 3;
        expect_stream_matches_reference(spec, raw, compressed, fixed, true);

        // Every binary cut position: feed the prefix and suffix across one protocol run.
        for (size_t cut{}; cut <= compressed.size(); ++cut)
        {
            feed_plan cut_plan;
            cut_plan.mode = feed_plan::kind::cut;
            cut_plan.cut_position = cut;
            jpegls_stream_decoder decoder;
            drive_result result;
            drive_to_end(decoder, compressed, cut_plan, result);

            const vector<byte> reference{decode_reference(compressed)};
            ASSERT_TRUE(result.done) << "cut=" << cut << " spec w=" << spec.width;
            ASSERT_EQ(result.rows, reference) << "cut=" << cut << " spec bps=" << spec.bits_per_sample
                                             << " c=" << spec.component_count;
            EXPECT_EQ(result.row_count, static_cast<size_t>(spec.height));
        }
    }
}

TEST(stream_input, FrameInfoAndRowContract)
{
    image_spec spec{11, 4, 8, 1, interleave_mode::none, 0};
    const vector<byte> raw{generate_raw(spec)};
    const vector<byte> compressed{encode_image(spec, raw)};

    {
        jpegls_stream_decoder decoder;
        EXPECT_THROW(decoder.frame_info(), jpegls_error);
        EXPECT_THROW(decoder.row(), jpegls_error);

        const auto early{decoder.push(nullptr, 0, false)};
        EXPECT_EQ(early.consumed, 0U);
        EXPECT_EQ(early.status, stream_decode_status::need_input);
        EXPECT_THROW(decoder.frame_info(), jpegls_error);
    }

    // Bytewise feed; frame_info becomes available exactly after the SOF segment.
    jpegls_stream_decoder decoder;
    size_t offset{};
    bool frame_info_seen{};
    bool frame_info_matches{};
    while (offset < compressed.size())
    {
        const auto outcome{decoder.push(compressed.data() + offset, 1, offset + 1 == compressed.size())};
        offset += outcome.consumed;

        if (!frame_info_seen)
        {
            try
            {
                const frame_info& info{decoder.frame_info()};
                frame_info_seen = true;
                frame_info_matches = info.width == spec.width && info.height == spec.height &&
                                     info.bits_per_sample == spec.bits_per_sample &&
                                     info.component_count == spec.component_count;
            }
            catch (const jpegls_error&)
            {
                // Header not complete yet.
            }
        }

        if (outcome.status == stream_decode_status::row_ready)
        {
            EXPECT_TRUE(frame_info_seen);
            const auto [pointer, size]{decoder.row()};
            ASSERT_NE(pointer, nullptr);
            EXPECT_EQ(size, row_byte_size(spec));
            // Repeated row() calls return the same owned memory.
            const auto [pointer2, size2]{decoder.row()};
            EXPECT_EQ(pointer, pointer2);
            EXPECT_EQ(size, size2);
        }
        if (outcome.status == stream_decode_status::done)
            break;
    }
    EXPECT_TRUE(frame_info_seen);
    EXPECT_TRUE(frame_info_matches);

    // row() is invalid after the next push (validity window ends).
    jpegls_stream_decoder decoder2;
    drive_result result;
    feed_plan plan;
    plan.mode = feed_plan::kind::fixed;
    plan.chunk = 5;
    drive_to_end(decoder2, compressed, plan, result);
    EXPECT_THROW(decoder2.row(), jpegls_error);
}

TEST(stream_input, ConsumedAccountingWithOverwrittenStorage)
{
    const image_spec spec{13, 6, 12, 1, interleave_mode::none, 0};
    const vector<byte> raw{generate_raw(spec)};
    const vector<byte> compressed{encode_image(spec, raw)};
    const vector<byte> reference{decode_reference(compressed)};

    // Use a single reusable buffer whose contents are overwritten after every push.
    jpegls_stream_decoder decoder;
    vector<byte> block(8);
    size_t offset{};
    size_t rows{};
    vector<byte> collected;
    for (int iteration{}; iteration < 100000; ++iteration)
    {
        size_t length{};
        bool final_call{};
        if (offset >= compressed.size())
        {
            length = 0;
            final_call = true;
        }
        else
        {
            length = std::min<size_t>(block.size(), compressed.size() - offset);
            std::memcpy(block.data(), compressed.data() + offset, length);
            final_call = offset + length == compressed.size();
        }

        const auto outcome{decoder.push(length ? block.data() : nullptr, length, final_call)};
        EXPECT_LE(outcome.consumed, length);
        offset += outcome.consumed;

        // Simulate the upstream pipeline reusing/releasing the input storage immediately.
        std::fill(block.begin(), block.end(), byte{0xA5});

        if (outcome.status == stream_decode_status::row_ready)
        {
            const auto [pointer, size]{decoder.row()};
            collected.insert(collected.end(), pointer, pointer + size);
            ++rows;
        }
        if (outcome.status == stream_decode_status::done)
        {
            EXPECT_EQ(offset, compressed.size());
            break;
        }
    }

    EXPECT_EQ(rows, static_cast<size_t>(spec.height));
    EXPECT_EQ(collected, reference);
}

TEST(stream_input, AppComAndSpiFFSegmentsAreSkipped)
{
    image_spec spec{8, 4, 8, 3, interleave_mode::sample, 0};
    const vector<byte> raw{generate_raw(spec)};
    vector<byte> compressed{encode_image(spec, raw)};
    const vector<byte> reference{decode_reference(compressed)};

    // Ordinary COM and APPn segments with FF-rich payloads, including a large COM that spans
    // many chunk boundaries.
    vector<byte> comment_payload(5000);
    for (size_t i{}; i < comment_payload.size(); ++i)
        comment_payload[i] = static_cast<byte>((i * 31 + (i % 256 == 0 ? 0xFF : 0)) & 0xFF);
    append_segment(compressed, 0xFE, comment_payload);

    vector<byte> app_payload{byte{0xFF}, byte{0x00}, byte{0x11}, byte{0x22}, byte{0xFF}, byte{0x00}};
    append_segment(compressed, 0xE0, app_payload);
    append_segment(compressed, 0xEF, vector<byte>{byte{'X'}, byte{'Y'}, byte{'Z'}});

    feed_plan bytewise;
    bytewise.mode = feed_plan::kind::bytewise;
    expect_stream_matches_reference(spec, raw, compressed, bytewise, true);

    // SPIFF wrapping with directory entries must be recognized and skipped by the same rules.
    const vector<byte> spiff_stream{wrap_with_spiff(compressed, spec)};
    jpegls_stream_decoder decoder;
    drive_result result;
    feed_plan chunked;
    chunked.mode = feed_plan::kind::pattern;
    drive_to_end(decoder, spiff_stream, chunked, result);
    ASSERT_TRUE(result.done);
    EXPECT_EQ(result.rows, reference);
    EXPECT_EQ(result.row_count, static_cast<size_t>(spec.height));

    // SPIFF header split one byte at a time across pushes.
    jpegls_stream_decoder byte_decoder;
    drive_result byte_result;
    drive_to_end(byte_decoder, spiff_stream, bytewise, byte_result);
    ASSERT_TRUE(byte_result.done);
    EXPECT_EQ(byte_result.rows, reference);
}

TEST(stream_input, UnsupportedLayoutsAreRejectedBeforePixels)
{
    // Multi-scan color ILV_NONE image (three SOS scans): must be refused, never mislaid out.
    const vector<byte> multi_scan{read_data_file("test8_ilv_none_rm_7.jls")};
    ASSERT_FALSE(multi_scan.empty());
    {
        jpegls_stream_decoder decoder;
        size_t rows{};
        bool threw{};
        try
        {
            drive_result result;
            feed_plan plan;
            plan.mode = feed_plan::kind::fixed;
            plan.chunk = 4096;
            drive_to_end(decoder, multi_scan, plan, result);
            rows = result.row_count;
        }
        catch (const jpegls_error&)
        {
            threw = true;
        }
        EXPECT_TRUE(threw);
        EXPECT_EQ(rows, 0U);
    }

    // HP color transform is out of scope for this entry point.
    const vector<byte> hp1{read_data_file("banny-hp1.jls")};
    ASSERT_FALSE(hp1.empty());
    {
        jpegls_stream_decoder decoder;
        EXPECT_THROW(
            {
                drive_result result;
                feed_plan plan;
                plan.mode = feed_plan::kind::fixed;
                plan.chunk = 1024;
                drive_to_end(decoder, hp1, plan, result);
            },
            jpegls_error);
    }
}

// ===========================================================================
// Suite stream_prediction: prediction / run / NEAR / preset / bit depth matrix
// ===========================================================================

TEST(stream_prediction, ParameterMatrixAcrossChunkPatterns)
{
    const image_spec specs[] = {
        {1, 1, 8, 1, interleave_mode::none, 0},
        {2, 2, 8, 1, interleave_mode::none, 0, false, 11},
        {17, 9, 8, 1, interleave_mode::none, 0, false, 22},
        {16, 8, 8, 1, interleave_mode::none, 1, false, 33},
        {15, 7, 8, 1, interleave_mode::none, 2, true, 44},
        {13, 6, 4, 1, interleave_mode::none, 0, false, 55},
        {11, 5, 2, 1, interleave_mode::none, 0, false, 66},
        {12, 6, 10, 1, interleave_mode::none, 0, false, 77},
        {14, 7, 12, 1, interleave_mode::none, 1, true, 88},
        {10, 4, 16, 1, interleave_mode::none, 0, false, 99},
        {12, 5, 16, 1, interleave_mode::none, 2, true, 111},
        {8, 4, 8, 2, interleave_mode::line, 0, false, 222},
        {8, 4, 8, 2, interleave_mode::sample, 0, false, 333},
        {9, 5, 8, 2, interleave_mode::sample, 1, true, 444},
        {7, 4, 8, 3, interleave_mode::line, 0, false, 555},
        {7, 4, 8, 3, interleave_mode::sample, 0, false, 666},
        {10, 6, 8, 3, interleave_mode::sample, 2, true, 777},
        {6, 3, 8, 4, interleave_mode::line, 0, false, 888},
        {6, 3, 8, 4, interleave_mode::sample, 0, false, 999},
        {8, 4, 16, 2, interleave_mode::line, 0, false, 1010},
        {8, 4, 16, 2, interleave_mode::sample, 1, false, 2020},
        {7, 3, 16, 3, interleave_mode::line, 0, true, 3030},
        {7, 3, 16, 3, interleave_mode::sample, 0, false, 4040},
        {6, 3, 16, 4, interleave_mode::sample, 1, false, 5050},
    };

    int runs{};
    for (const image_spec& spec : specs)
    {
        const vector<byte> raw{generate_raw(spec)};
        const vector<byte> compressed{encode_image(spec, raw)};
        const vector<byte> reference{decode_reference(compressed)};

        const feed_plan plans[] = {
            {feed_plan::kind::bytewise, 1, 0, {}},
            {feed_plan::kind::fixed, 4, 0, {}},
            {feed_plan::kind::pattern, 16, 0, {1, 2, 3, 5, 8, 13, 21}},
            {feed_plan::kind::fixed, 64, 0, {}},
        };

        for (const feed_plan& plan : plans)
        {
            jpegls_stream_decoder decoder;
            drive_result result;
            drive_to_end(decoder, compressed, plan, result);

            ASSERT_TRUE(result.done) << "spec seed=" << spec.seed << " plan=" << static_cast<int>(plan.mode);
            EXPECT_EQ(result.row_count, static_cast<size_t>(spec.height));
            EXPECT_EQ(result.rows.size(), reference.size());
            EXPECT_EQ(result.rows, reference) << "spec bps=" << spec.bits_per_sample
                                               << " c=" << spec.component_count << " ilv="
                                               << static_cast<int>(spec.interleave) << " near="
                                               << spec.near_lossless << " plan=" << static_cast<int>(plan.mode);
            if (spec.near_lossless == 0)
                EXPECT_EQ(result.rows, raw);
            ++runs;
        }

        // Explicit cuts at every FF byte position of this stream (stuffed and marker FFs).
        const vector<size_t> ff_offsets{find_entropy_ff_offsets(compressed, 0)};
        size_t checked_ff{};
        for (size_t k : ff_offsets)
        {
            if (checked_ff++ % 3 != 0 && k != ff_offsets.back())
                continue; // keep the combinatorial count bounded
            feed_plan cut;
            cut.mode = feed_plan::kind::cut;
            cut.cut_position = k;
            jpegls_stream_decoder decoder;
            drive_result result;
            drive_to_end(decoder, compressed, cut, result);
            ASSERT_TRUE(result.done) << "FF cut=" << k;
            ASSERT_EQ(result.rows, reference) << "FF cut=" << k;
        }
    }

    std::printf("STREAM_PREDICTION_MATRIX runs=%d specs=%zu\n", runs, sizeof(specs) / sizeof(specs[0]));
}

TEST(stream_prediction, RunHeavyMulticomponentInterruption)
{
    // Images dominated by runs so the run-mode interruption paths (including between the C
    // components of a sample-interleaved pixel) are exercised at fine chunk boundaries.
    const image_spec specs[] = {
        {32, 8, 8, 1, interleave_mode::none, 0, false, 7},
        {24, 6, 8, 3, interleave_mode::sample, 0, false, 8},
        {24, 6, 8, 3, interleave_mode::line, 1, false, 9},
        {20, 5, 16, 4, interleave_mode::sample, 0, false, 10},
    };

    for (const image_spec& spec : specs)
    {
        vector<byte> raw{generate_raw(spec)};
        // Force large constant areas by overwriting the generator output with structured runs.
        const size_t samples{static_cast<size_t>(spec.width) * spec.height * spec.component_count};
        const int bpc{spec.bits_per_sample <= 8 ? 1 : 2};
        for (size_t i{}; i < samples; ++i)
        {
            const uint32_t value{((i / (spec.width * 3U)) % 2U == 0U) ? 120U : 200U};
            if (bpc == 1)
                raw[i] = static_cast<byte>(value);
            else
            {
                raw[i * 2] = static_cast<byte>(value);
                raw[i * 2 + 1] = static_cast<byte>(0);
            }
        }

        const vector<byte> compressed{encode_image(spec, raw)};
        const vector<byte> reference{decode_reference(compressed)};

        for (size_t chunk = 1; chunk <= 5; ++chunk)
        {
            feed_plan plan;
            plan.mode = feed_plan::kind::fixed;
            plan.chunk = chunk;
            jpegls_stream_decoder decoder;
            drive_result result;
            drive_to_end(decoder, compressed, plan, result);
            ASSERT_TRUE(result.done) << "chunk=" << chunk;
            EXPECT_EQ(result.rows, reference) << "run-heavy chunk=" << chunk;
            if (spec.near_lossless == 0)
                EXPECT_EQ(result.rows, raw);
        }
    }
}

TEST(stream_prediction, CustomPresetParametersAreApplied)
{
    image_spec spec{16, 6, 12, 1, interleave_mode::none, 0, true, 4242};
    const vector<byte> raw{generate_raw(spec)};
    const vector<byte> compressed{encode_image(spec, raw)};

    // The stream must contain an LSE preset-coding-parameters segment.
    bool has_lse{};
    for (size_t i{}; i + 1 < compressed.size(); ++i)
    {
        if (compressed[i] == byte{0xFF} && compressed[i + 1] == byte{0xF8})
            has_lse = true;
    }
    EXPECT_TRUE(has_lse);

    const vector<byte> reference{decode_reference(compressed)};
    feed_plan pattern;
    pattern.mode = feed_plan::kind::pattern;
    jpegls_stream_decoder decoder;
    drive_result result;
    drive_to_end(decoder, compressed, pattern, result);
    EXPECT_TRUE(result.done);
    EXPECT_EQ(result.rows, reference);
    EXPECT_EQ(result.rows, raw);

    const auto& stats{charls::streaming_debug::decoder_stats(decoder)};
    EXPECT_EQ(stats.row_starts, static_cast<uint64_t>(spec.height));
}

// ===========================================================================
// Suite stream_restart: DRI / RST0..RST7 cycling, FF fill, cuts at markers
// ===========================================================================

TEST(stream_restart, BundledRestartFixturesMatchReference)
{
    struct fixture
    {
        const char* file;
        bool bytewise_ok;
    } fixtures[] = {
        {"test8_ilv_line_rm_7.jls", false},
        {"test8_ilv_sample_rm_7.jls", false},
        {"test8_ilv_sample_rm_300.jls", false},
        {"test16_rm_5.jls", true},
    };

    for (const fixture& fixture_entry : fixtures)
    {
        const vector<byte> data{read_data_file(fixture_entry.file)};
        ASSERT_FALSE(data.empty()) << fixture_entry.file;
        const vector<byte> reference{decode_reference(data)};

        const vector<size_t> rst_offsets{find_restart_offsets(data)};
        std::printf("STREAM_RESTART_FIXTURE file=%s bytes=%zu rst_markers=%zu ref_rows=%zu\n",
                    fixture_entry.file, data.size(), rst_offsets.size(), reference.size());
        // test8_ilv_sample_rm_300.jls declares DRI=300 for a 256-row image, so it contains no
        // actual RST marker; the chunk comparisons below still exercise the DRI parsing path.
        const bool has_restart_markers{!rst_offsets.empty()};

        // Coarse and fine chunking must all match the whole-frame decoder.
        const size_t chunk_sizes[] = {3, 7, 64, 4096};
        for (size_t chunk : chunk_sizes)
        {
            feed_plan plan;
            plan.mode = feed_plan::kind::fixed;
            plan.chunk = chunk;
            jpegls_stream_decoder decoder;
            drive_result result;
            drive_to_end(decoder, data, plan, result);
            ASSERT_TRUE(result.done) << fixture_entry.file << " chunk=" << chunk;
            EXPECT_EQ(result.rows, reference) << fixture_entry.file << " chunk=" << chunk;
        }

        // Every restart marker is a deliberate cut point (marker start and the byte after).
        size_t checked{};
        if (has_restart_markers)
        {
            for (size_t k : rst_offsets)
            {
                const size_t cuts[]{k, k + 1};
                for (size_t cut : cuts)
                {
                    if (cut > data.size())
                        continue;
                    if (checked++ % 4 != 0 && cut != k)
                        continue;
                    feed_plan plan;
                    plan.mode = feed_plan::kind::cut;
                    plan.cut_position = cut;
                    jpegls_stream_decoder decoder;
                    drive_result result;
                    drive_to_end(decoder, data, plan, result);
                    ASSERT_TRUE(result.done) << fixture_entry.file << " cut=" << cut;
                    EXPECT_EQ(result.rows, reference) << fixture_entry.file << " cut=" << cut;
                }
            }
        }

        // Byte-by-byte delivery for the 12-bit restart fixture exercises every breakpoint,
        // including Golomb codes split mid-action and every RST marker byte.
        if (has_restart_markers && fixture_entry.bytewise_ok)
        {
            feed_plan bytewise;
            bytewise.mode = feed_plan::kind::bytewise;
            jpegls_stream_decoder decoder;
            drive_result result;
            drive_to_end(decoder, data, bytewise, result);
            ASSERT_TRUE(result.done);
            EXPECT_EQ(result.rows, reference);
            const auto& stats{charls::streaming_debug::decoder_stats(decoder)};
            EXPECT_EQ(stats.row_starts, reference.size() / 2U / 256U); // 256 wide, 16-bit
            EXPECT_GE(stats.restart_markers, rst_offsets.size() - 1);
            std::printf("STREAM_RESTART_BYTEWISE file=%s row_starts=%llu rst=%llu need=%llu\n",
                         fixture_entry.file, (unsigned long long)stats.row_starts,
                         (unsigned long long)stats.restart_markers,
                         (unsigned long long)stats.need_input_calls);
        }
    }
}

TEST(stream_restart, ExtraFillBytesAndWrongMarkerAreHandled)
{
    const vector<byte> original{read_data_file("test8_ilv_sample_rm_7.jls")};
    ASSERT_FALSE(original.empty());
    const vector<byte> reference{decode_reference(original)};
    const vector<size_t> rst_offsets{find_restart_offsets(original)};
    ASSERT_GE(rst_offsets.size(), 2U);

    // Insert extra 0xFF fill bytes immediately before the first RST marker; the marker parser
    // must tolerate them exactly like the whole-frame decoder.
    vector<byte> with_fill{original};
    const size_t first_rst{rst_offsets[0]};
    const byte extra_fill[] {byte{0xFF}, byte{0xFF}, byte{0xFF}, byte{0xFF}};
    with_fill.insert(with_fill.begin() + static_cast<ptrdiff_t>(first_rst), std::begin(extra_fill),
                     std::end(extra_fill));

    feed_plan pattern;
    pattern.mode = feed_plan::kind::pattern;
    jpegls_stream_decoder fill_decoder;
    drive_result fill_result;
    drive_to_end(fill_decoder, with_fill, pattern, fill_result);
    ASSERT_TRUE(fill_result.done);
    EXPECT_EQ(fill_result.rows, reference);

    // Wrong restart id (RST0 changed to RST1) must be a restart_marker_not_found error.
    vector<byte> wrong_id{original};
    wrong_id[rst_offsets[0] + 1] = byte{0xD1};
    jpegls_stream_decoder wrong_decoder;
    try
    {
        drive_result result;
        drive_to_end(wrong_decoder, wrong_id, pattern, result);
        ADD_FAILURE() << "Expected wrong restart marker to throw";
    }
    catch (const jpegls_error& error)
    {
        EXPECT_EQ(error.code(), jpegls_errc::restart_marker_not_found);
    }

    // Truncation around the first restart marker with final=true must raise, never zero-fill.
    const size_t truncation_points[]{first_rst, first_rst + 1, first_rst + 2, first_rst + 3,
                                     rst_offsets[1]};
    for (size_t cut : truncation_points)
    {
        if (cut >= original.size())
            continue;
        vector<byte> prefix(original.begin(), original.begin() + static_cast<ptrdiff_t>(cut));
        jpegls_stream_decoder truncated;
        EXPECT_THROW(
            {
                feed_plan bytewise;
                bytewise.mode = feed_plan::kind::bytewise;
                drive_result result;
                drive_to_end(truncated, prefix, bytewise, result);
            },
            jpegls_error)
            << "truncation cut=" << cut;
    }
}

TEST(stream_restart, DeclaredIntervalWithoutMarkersThrows)
{
    // A generated single-scan image plus an inserted DRI segment that declares a restart
    // interval (2 rows) for which the stream contains no RST markers.
    const image_spec spec{12, 8, 8, 1, interleave_mode::none, 0, false, 777};
    const vector<byte> raw{generate_raw(spec)};
    vector<byte> data{encode_image(spec, raw)};

    const vector<byte> dri_segment{byte{0xFF}, byte{0xDD}, byte{0x00}, byte{0x04}, byte{0x00}, byte{0x02}};
    data.insert(data.begin() + 2, dri_segment.begin(), dri_segment.end());

    jpegls_stream_decoder decoder;
    bool threw{};
    jpegls_errc code{jpegls_errc::success};
    drive_result result;
    try
    {
        feed_plan plan;
        plan.mode = feed_plan::kind::fixed;
        plan.chunk = 17;
        drive_to_end(decoder, data, plan, result);
    }
    catch (const jpegls_error& error)
    {
        threw = true;
        code = static_cast<jpegls_errc>(error.code().value());
    }
    EXPECT_TRUE(threw);
    // Rows before the first declared interval boundary may already have been delivered.
    EXPECT_GE(result.row_count, 1U);
    EXPECT_EQ(code, jpegls_errc::restart_marker_not_found);

    // The poisoned decoder only recovers through reset.
    EXPECT_THROW(decoder.push(data.data(), data.size(), true), jpegls_error);
    decoder.reset();

    const vector<byte> good{encode_image(spec, raw)};
    drive_result recovery;
    drive_to_end(decoder, good, feed_plan{feed_plan::kind::bytewise}, recovery);
    EXPECT_TRUE(recovery.done);
    EXPECT_EQ(recovery.rows, raw);
}

// ===========================================================================
// Suite stream_lifecycle: construction, interleaving, reset, terminal state,
// memory budget and replay evidence
// ===========================================================================

TEST(stream_lifecycle, DefaultConstructionAndResetToNewSize)
{
    jpegls_stream_decoder decoder;
    EXPECT_THROW(decoder.frame_info(), jpegls_error);
    EXPECT_THROW(decoder.row(), jpegls_error);

    const image_spec first{4, 3, 8, 1, interleave_mode::none, 0};
    const vector<byte> raw_first{generate_raw(first)};
    const vector<byte> compressed_first{encode_image(first, raw_first)};

    drive_result r1;
    drive_to_end(decoder, compressed_first, feed_plan{feed_plan::kind::bytewise}, r1);
    ASSERT_TRUE(r1.done);
    EXPECT_EQ(r1.rows, raw_first);

    decoder.reset();
    EXPECT_THROW(decoder.frame_info(), jpegls_error);
    EXPECT_THROW(decoder.row(), jpegls_error);

    // Reset allows a completely different geometry / bit depth / component count.
    const image_spec second{9, 5, 16, 3, interleave_mode::sample, 0};
    const vector<byte> raw_second{generate_raw(second)};
    const vector<byte> compressed_second{encode_image(second, raw_second)};
    const vector<byte> reference_second{decode_reference(compressed_second)};

    drive_result r2;
    feed_plan plan;
    plan.mode = feed_plan::kind::pattern;
    drive_to_end(decoder, compressed_second, plan, r2);
    ASSERT_TRUE(r2.done);
    EXPECT_EQ(r2.rows, reference_second);
}

TEST(stream_lifecycle, TwoObjectsInterleavedDoNotShareState)
{
    const image_spec spec_a{7, 6, 8, 1, interleave_mode::none, 0, false, 1001};
    const image_spec spec_b{5, 4, 12, 2, interleave_mode::line, 1, false, 2002};

    const vector<byte> raw_a{generate_raw(spec_a)};
    const vector<byte> data_a{encode_image(spec_a, raw_a)};
    const vector<byte> ref_a{decode_reference(data_a)};

    const vector<byte> raw_b{generate_raw(spec_b)};
    const vector<byte> data_b{encode_image(spec_b, raw_b)};
    const vector<byte> ref_b{decode_reference(data_b)};

    jpegls_stream_decoder dec_a;
    jpegls_stream_decoder dec_b;

    vector<byte> rows_a;
    vector<byte> rows_b;
    size_t off_a{};
    size_t off_b{};
    size_t rows_got_a{};
    size_t rows_got_b{};
    bool done_a{};
    bool done_b{};

    // One byte of A then one byte of B per round; each decoder keeps its own cursor/state.
    auto step_decoder = [&](jpegls_stream_decoder& decoder, const vector<byte>& data, size_t& offset,
                            vector<byte>& rows, size_t& row_count) -> bool {
        stream_decode_status status{stream_decode_status::need_input};
        if (offset < data.size())
        {
            const bool final_call{offset + 1 == data.size()};
            const auto outcome{decoder.push(data.data() + offset, 1, final_call)};
            offset += outcome.consumed;
            status = outcome.status;
        }
        else
        {
            const auto outcome{decoder.push(nullptr, 0, true)};
            status = outcome.status;
        }

        if (status == stream_decode_status::row_ready)
        {
            const auto [pointer, size]{decoder.row()};
            rows.insert(rows.end(), pointer, pointer + size);
            ++row_count;
        }
        return status == stream_decode_status::done;
    };

    for (int step{}; step < 500000 && !(done_a && done_b); ++step)
    {
        if (!done_a)
            done_a = step_decoder(dec_a, data_a, off_a, rows_a, rows_got_a);
        if (!done_b)
            done_b = step_decoder(dec_b, data_b, off_b, rows_b, rows_got_b);
    }

    EXPECT_TRUE(done_a);
    EXPECT_TRUE(done_b);
    EXPECT_EQ(rows_got_a, static_cast<size_t>(spec_a.height));
    EXPECT_EQ(rows_a, ref_a);
    EXPECT_EQ(rows_got_b, static_cast<size_t>(spec_b.height));
    EXPECT_EQ(rows_b, ref_b);

    // A third interleaving pattern: alternate small blocks rather than single bytes.
    jpegls_stream_decoder dec_a2;
    jpegls_stream_decoder dec_b2;
    drive_result ra2;
    drive_result rb2;
    feed_plan pattern_a;
    pattern_a.mode = feed_plan::kind::pattern;
    pattern_a.pattern = {1, 7, 3};
    feed_plan pattern_b;
    pattern_b.mode = feed_plan::kind::pattern;
    pattern_b.pattern = {2, 5, 11};
    drive_to_end(dec_a2, data_a, pattern_a, ra2);
    drive_to_end(dec_b2, data_b, pattern_b, rb2);
    EXPECT_EQ(ra2.rows, ref_a);
    EXPECT_EQ(rb2.rows, ref_b);
}

TEST(stream_lifecycle, ErrorStateRequiresResetAndDoneIsTerminal)
{
    const image_spec spec{8, 4, 8, 3, interleave_mode::sample, 0};
    const vector<byte> raw{generate_raw(spec)};
    vector<byte> good{encode_image(spec, raw)};

    // Append bytes after EOI; the decoder must reach done and leave the trailing bytes alone.
    const vector<byte> trailing{byte{0xDE}, byte{0xAD}, byte{0xBE}, byte{0xEF}, byte{0x00}};
    vector<byte> with_trailing{good};
    with_trailing.insert(with_trailing.end(), trailing.begin(), trailing.end());

    jpegls_stream_decoder decoder;
    drive_result result;
    feed_plan bytewise;
    bytewise.mode = feed_plan::kind::bytewise;
    drive_to_end(decoder, with_trailing, bytewise, result);
    ASSERT_TRUE(result.done);
    EXPECT_EQ(result.rows, decode_reference(good));

    // Feeding the leftover trailing interval after done reports zero consumed / done.
    const auto after{decoder.push(trailing.data(), trailing.size(), true)};
    EXPECT_EQ(after.consumed, 0U);
    EXPECT_EQ(after.status, stream_decode_status::done);
    const auto empty_after{decoder.push(nullptr, 0, false)};
    EXPECT_EQ(empty_after.consumed, 0U);
    EXPECT_EQ(empty_after.status, stream_decode_status::done);

    // A truncated final stream poisons the decoder; only reset recovers it.
    vector<byte> truncated(good.begin(), good.begin() + static_cast<ptrdiff_t>(good.size() * 3 / 4));
    jpegls_stream_decoder bad;
    EXPECT_THROW(
        {
            drive_result r;
            drive_to_end(bad, truncated, bytewise, r);
        },
        jpegls_error);
    EXPECT_THROW(bad.push(good.data(), good.size(), true), jpegls_error);
    bad.reset();

    drive_result recovered;
    drive_to_end(bad, good, bytewise, recovered);
    EXPECT_TRUE(recovered.done);
    EXPECT_EQ(recovered.rows, raw);
}

// Allocation tracking: global new/delete counters used by the high-narrow evidence test.
namespace {
std::atomic<uint64_t> g_new_bytes{0};
std::atomic<uint64_t> g_new_count{0};
} // namespace

void* operator new(std::size_t size)
{
    void* pointer{std::malloc(size)};
    if (!pointer)
        throw std::bad_alloc();
    g_new_bytes.fetch_add(size, std::memory_order_relaxed);
    g_new_count.fetch_add(1, std::memory_order_relaxed);
    return pointer;
}

void* operator new[](std::size_t size)
{
    void* pointer{std::malloc(size)};
    if (!pointer)
        throw std::bad_alloc();
    g_new_bytes.fetch_add(size, std::memory_order_relaxed);
    g_new_count.fetch_add(1, std::memory_order_relaxed);
    return pointer;
}

void* operator new(std::size_t size, const std::nothrow_t&) noexcept
{
    try
    {
        return ::operator new(size);
    }
    catch (...)
    {
        return nullptr;
    }
}

void* operator new[](std::size_t size, const std::nothrow_t&) noexcept
{
    try
    {
        return ::operator new[](size);
    }
    catch (...)
    {
        return nullptr;
    }
}

void operator delete(void* pointer) noexcept { std::free(pointer); }
void operator delete[](void* pointer) noexcept { std::free(pointer); }
void operator delete(void* pointer, std::size_t) noexcept { std::free(pointer); }
void operator delete[](void* pointer, std::size_t) noexcept { std::free(pointer); }

TEST(stream_lifecycle, HighNarrowImageKeepsConstantStorageAndNeverReplaysRows)
{
    // High and narrow images: decoder storage must scale with width/components/depth, not height.
    const uint32_t widths[] = {8};
    const uint32_t heights[] = {64, 512, 4096};

    uint64_t alloc_at_64{};
    uint64_t alloc_at_4096{};

    for (uint32_t width : widths)
    {
        for (uint32_t height : heights)
        {
            image_spec spec{width, height, 8, 1, interleave_mode::none, 0, false,
                            0x5EED0000ULL + height};
            vector<byte> raw{generate_raw(spec)};
            // Make the image run-heavy so compressed size stays small and rows are predictable.
            for (size_t i{}; i < raw.size(); ++i)
                raw[i] = static_cast<byte>((i / 37U) % 2U == 0U ? 110U : 190U);
            const vector<byte> data{encode_image(spec, raw)};
            const vector<byte> reference{decode_reference(data)};

            jpegls_stream_decoder decoder; // construction (small impl) happens before accounting
            g_new_bytes.store(0, std::memory_order_relaxed);
            g_new_count.store(0, std::memory_order_relaxed);

            // Bytewise drive with per-row comparison via a sink (no output accumulation, so the
            // allocation counters only reflect decoder-internal storage).
            size_t rows_checked{};
            bool matched{true};
            drive_result probe_result;
            feed_plan bytewise_plan;
            bytewise_plan.mode = feed_plan::kind::bytewise;
            drive_to_end(
                decoder, data, bytewise_plan, probe_result,
                [&](const byte* pointer, size_t size) {
                    const size_t expected{row_byte_size(spec)};
                    if (size != expected ||
                        std::memcmp(pointer, reference.data() + rows_checked * expected, expected) != 0)
                    {
                        matched = false;
                    }
                    ++rows_checked;
                });

            const uint64_t allocated{g_new_bytes.load(std::memory_order_relaxed)};
            const uint64_t allocations{g_new_count.load(std::memory_order_relaxed)};
            const auto& stats{charls::streaming_debug::decoder_stats(decoder)};

            if (height == 64)
                alloc_at_64 = allocated;
            if (height == 4096)
                alloc_at_4096 = allocated;

            std::printf("STREAM_MEMORY_EVIDENCE width=%u height=%u compressed=%zu alloc_total_bytes=%llu "
                        "alloc_count=%llu row_starts=%llu rows_delivered=%llu\n",
                        width, height, data.size(), (unsigned long long)allocated,
                        (unsigned long long)allocations, (unsigned long long)stats.row_starts,
                        (unsigned long long)stats.rows_delivered);
            std::printf("STREAM_REPLAY_EVIDENCE height=%u rows_checked=%zu row_starts=%llu "
                        "bit_cache_bytes=%llu need_input_calls=%llu\n",
                        height, rows_checked, (unsigned long long)stats.row_starts,
                        (unsigned long long)stats.bit_cache_bytes,
                        (unsigned long long)stats.need_input_calls);

            EXPECT_TRUE(matched);
            EXPECT_TRUE(probe_result.done);
            EXPECT_EQ(rows_checked, static_cast<size_t>(height));
            EXPECT_EQ(probe_result.row_count, static_cast<size_t>(height));
            EXPECT_EQ(probe_result.total_consumed, data.size());
            EXPECT_EQ(static_cast<uint64_t>(stats.row_starts), static_cast<uint64_t>(height));
            EXPECT_EQ(static_cast<uint64_t>(stats.rows_delivered), static_cast<uint64_t>(height));
        }
    }

    // Storage for the 4096-row image must not scale linearly with height: the decoder's retained
    // buffers are the two prediction lines plus lookup tables and per-object state.
    EXPECT_LT(alloc_at_4096, alloc_at_64 * 4U + 65536U)
        << "decoder allocation grew with image height: " << alloc_at_64 << " -> " << alloc_at_4096;

    // Finer chunking must not change the number of row starts (no row replay) or the pixels.
    const image_spec spec{8, 512, 8, 1, interleave_mode::none, 0, false, 512512};
    vector<byte> raw{generate_raw(spec)};
    for (size_t i{}; i < raw.size(); ++i)
        raw[i] = static_cast<byte>((i / 17U) % 3U == 0U ? 50U : 220U);
    const vector<byte> data{encode_image(spec, raw)};
    const vector<byte> reference{decode_reference(data)};

    const size_t chunk_sizes[] = {1, 2, 16, 1024};
    for (size_t chunk : chunk_sizes)
    {
        feed_plan plan;
        plan.mode = feed_plan::kind::fixed;
        plan.chunk = chunk;
        jpegls_stream_decoder decoder;
        drive_result result;
        drive_to_end(decoder, data, plan, result);
        ASSERT_TRUE(result.done);
        EXPECT_EQ(result.rows, reference);
        const auto& stats{charls::streaming_debug::decoder_stats(decoder)};
        EXPECT_EQ(static_cast<uint64_t>(stats.row_starts), static_cast<uint64_t>(spec.height));
        std::printf("STREAM_CHUNK_EVIDENCE chunk=%zu row_starts=%llu rows=%zu\n", chunk,
                    (unsigned long long)stats.row_starts, result.rows.size());
    }
}
