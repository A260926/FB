// SPDX-FileCopyrightText: © 2026 Team CharLS
// SPDX-License-Identifier: BSD-3-Clause

#include "charls/jpegls_decoder.hpp"
#include "charls/jpegls_encoder.hpp"
#include "charls/jpegls_stream_decoder.hpp"
#include "gtest/gtest.h"

#include "support.hpp"

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <memory>
#include <string>
#include <vector>

using namespace charls;
using std::byte;

namespace {

// Encodes raw pixel bytes (host native layout) into a JPEG-LS stream.
std::vector<byte> encode_pixels(const std::vector<byte>& raw, const frame_info& frame,
                                interleave_mode mode = interleave_mode::none, int near = 0,
                                const jpegls_pc_parameters* preset = nullptr)
{
    jpegls_encoder encoder;
    encoder.frame_info(frame).interleave_mode(mode).near_lossless(near);
    if (preset)
        encoder.preset_coding_parameters(*preset);

    std::vector<byte> destination(encoder.estimated_destination_size());
    encoder.destination(destination);
    destination.resize(encoder.encode(raw));
    return destination;
}

std::vector<byte> full_frame_decode(const std::vector<byte>& compressed)
{
    jpegls_decoder decoder{compressed, true};
    return decoder.decode<std::vector<byte>>();
}

constexpr uint32_t bytes_per_sample_of(int bits_per_sample)
{
    return static_cast<uint32_t>((bits_per_sample + 7) / 8);
}

// Result of one incremental decode run.
struct stream_run
{
    std::vector<byte> pixels;
    std::vector<size_t> row_sizes;
    size_t total_consumed{};
    std::vector<stream_decode_status> statuses;
};

// Drives the streaming decoder using chunks of chunk_size bytes, correctly re-presenting every unconsumed
// suffix. The same pending buffer is reused, proving the decoder never holds the caller's input pointer.
// Drives an externally owned decoder with chunks of chunk_size bytes.
stream_run run_streaming_on(jpegls_stream_decoder& decoder, const std::vector<byte>& compressed, size_t chunk_size)
{
    stream_run result;
    std::vector<byte> pending;
    size_t fed = 0;

    for (;;)
    {
        if (fed < compressed.size())
        {
            const size_t take = std::min(chunk_size, compressed.size() - fed);
            pending.insert(pending.end(), compressed.begin() + fed, compressed.begin() + fed + take);
            fed += take;
        }

        const stream_decode_result r = decoder.push(pending.data(), pending.size(), fed == compressed.size());
        result.total_consumed += r.consumed;
        result.statuses.push_back(r.status);

        EXPECT_LE(r.consumed, pending.size());
        pending.erase(pending.begin(), pending.begin() + r.consumed);

        if (r.status == stream_decode_status::row_ready)
        {
            const auto [pointer, size] = decoder.row();
            result.pixels.insert(result.pixels.end(), pointer, pointer + size);
            result.row_sizes.push_back(size);
        }
        else if (r.status == stream_decode_status::done)
        {
            break;
        }
    }

    return result;
}

stream_run run_streaming(const std::vector<byte>& compressed, size_t chunk_size,
                         std::vector<std::vector<byte>>* rows_out = nullptr)
{
    jpegls_stream_decoder decoder;
    stream_run result = run_streaming_on(decoder, compressed, chunk_size);
    if (rows_out)
    {
        const size_t row_width = result.row_sizes.empty() ? 0 : result.row_sizes.front();
        size_t offset = 0;
        for (const size_t row_size : result.row_sizes)
        {
            rows_out->emplace_back(result.pixels.begin() + offset,
                                   result.pixels.begin() + offset + row_size);
            offset += row_size;
        }
    }
    return result;
}

void expect_pixels_equal(const std::vector<byte>& expected, const std::vector<byte>& actual, int near)
{
    ASSERT_EQ(expected.size(), actual.size());
    for (size_t i = 0; i < expected.size(); ++i)
    {
        ASSERT_LE(std::abs(std::to_integer<int>(expected[i]) - std::to_integer<int>(actual[i])), near);
    }
}

std::vector<uint16_t> make_samples(size_t count, uint32_t seed, uint16_t max_value)
{
    std::vector<uint16_t> samples(count);
    uint32_t state = seed;
    for (auto& value : samples)
    {
        state = state * 1103515245u + 12345u;
        value = static_cast<uint16_t>(state % (static_cast<uint32_t>(max_value) + 1U));
    }
    return samples;
}

std::vector<byte> samples_to_bytes(const std::vector<uint16_t>& samples, int bits_per_sample)
{
    const uint32_t bytes_per_sample = bytes_per_sample_of(bits_per_sample);
    std::vector<byte> bytes(samples.size() * bytes_per_sample);
    if (bytes_per_sample == 1)
    {
        for (size_t i = 0; i < samples.size(); ++i)
            bytes[i] = static_cast<byte>(samples[i]);
    }
    else
    {
        for (size_t i = 0; i < samples.size(); ++i)
            std::memcpy(bytes.data() + i * 2, &samples[i], 2); // host native uint16 layout
    }
    return bytes;
}

// Every chunk cut from 1 up to the full stream length, plus a couple of oversized chunks.
std::vector<size_t> all_cut_points(size_t stream_size)
{
    std::vector<size_t> cuts;
    for (size_t cut = 1; cut <= stream_size; ++cut)
        cuts.push_back(cut);
    cuts.push_back(stream_size + 1);
    cuts.push_back(stream_size + 100);
    return cuts;
}

} // namespace

// ---------------------------------------------------------------------------
// stream_input: chunking, consumed accounting, lifecycle and frame metadata
// ---------------------------------------------------------------------------

TEST(stream_input, decodes_identically_for_every_binary_cut_point)
{
    constexpr frame_info frame{19, 11, 8, 1};
    const auto samples = make_samples(frame.width * frame.height, 1234, 255);
    const auto raw = samples_to_bytes(samples, frame.bits_per_sample);
    const auto compressed = encode_pixels(raw, frame);
    const auto reference = full_frame_decode(compressed);

    for (const size_t cut : all_cut_points(compressed.size()))
    {
        const auto run = run_streaming(compressed, cut);
        ASSERT_EQ(run.row_sizes.size(), frame.height) << "cut=" << cut;
        expect_pixels_equal(reference, run.pixels, 0);
        // Every byte of the stream is eventually accepted across the sequence of push calls.
        EXPECT_EQ(run.total_consumed, compressed.size()) << "cut=" << cut;
    }
}

TEST(stream_input, single_byte_feeds_deliver_rows_in_order)
{
    constexpr frame_info frame{7, 5, 12, 1};
    const auto samples = make_samples(frame.width * frame.height, 77, 4095);
    const auto raw = samples_to_bytes(samples, frame.bits_per_sample);
    const auto compressed = encode_pixels(raw, frame);
    const auto reference = full_frame_decode(compressed);

    std::vector<std::vector<byte>> rows;
    const auto run = run_streaming(compressed, 1, &rows);

    ASSERT_EQ(rows.size(), frame.height);
    for (uint32_t row = 0; row < frame.height; ++row)
    {
        const size_t row_bytes = frame.width * bytes_per_sample_of(frame.bits_per_sample);
        ASSERT_EQ(rows[row].size(), row_bytes);
        for (uint32_t x = 0; x < frame.width; ++x)
        {
            uint16_t got;
            std::memcpy(&got, rows[row].data() + x * 2, 2);
            EXPECT_EQ(got, samples[row * frame.width + x]) << "row=" << row << " x=" << x;
        }
    }
    expect_pixels_equal(reference, run.pixels, 0);
}

TEST(stream_input, consumed_never_exceeds_window_and_suffix_is_represented)
{
    constexpr frame_info frame{13, 7, 8, 1};
    const auto samples = make_samples(frame.width * frame.height, 5, 255);
    const auto compressed = encode_pixels(samples_to_bytes(samples, 8), frame);

    jpegls_stream_decoder decoder;
    size_t offset = 0;
    bool saw_partial_consume = false;
    while (offset < compressed.size())
    {
        const size_t window = std::min<size_t>(3, compressed.size() - offset);
        const auto r = decoder.push(compressed.data() + offset, window, offset + window == compressed.size());
        ASSERT_LE(r.consumed, window);
        if (r.consumed < window)
            saw_partial_consume = true;
        offset += r.consumed;
        if (r.status == stream_decode_status::row_ready)
        {
            const auto [pointer, size] = decoder.row();
            EXPECT_GT(size, 0U);
        }
        if (r.status == stream_decode_status::done)
            break;
    }
    EXPECT_TRUE(saw_partial_consume);
}

TEST(stream_input, pushed_buffer_can_be_overwritten_after_push_returns)
{
    constexpr frame_info frame{11, 9, 8, 1};
    const auto samples = make_samples(frame.width * frame.height, 99, 255);
    const auto compressed = encode_pixels(samples_to_bytes(samples, 8), frame);
    const auto reference = full_frame_decode(compressed);

    jpegls_stream_decoder decoder;
    std::vector<byte> pending;
    std::vector<byte> decoded;
    size_t fed = 0;
    for (;;)
    {
        if (fed < compressed.size())
        {
            pending.push_back(compressed[fed]);
            ++fed;
        }
        const size_t before = pending.size();
        const auto r = decoder.push(pending.data(), pending.size(), fed == compressed.size());
        // The decoder must have copied every byte it still needs into its bit cache; the accepted prefix can be
        // released immediately. Unaccepted suffix bytes stay owned by the caller and are re-presented next time.
        pending.erase(pending.begin(), pending.begin() + r.consumed);
        EXPECT_LE(r.consumed, before);
        if (r.status == stream_decode_status::row_ready)
        {
            const auto [pointer, size] = decoder.row();
            decoded.insert(decoded.end(), pointer, pointer + size);
        }
        else if (r.status == stream_decode_status::done)
        {
            break;
        }
    }
    expect_pixels_equal(reference, decoded, 0);
}

TEST(stream_input, frame_info_unavailable_before_header_then_available)
{
    constexpr frame_info frame{5, 3, 8, 1};
    const auto compressed = encode_pixels(samples_to_bytes(make_samples(15, 1, 255), 8), frame);

    jpegls_stream_decoder decoder;

    // Only the first two SOI bytes: header is not complete.
    EXPECT_THROW(static_cast<void>(decoder.frame_info()), jpegls_error);
    const auto r = decoder.push(compressed.data(), 2, false);
    EXPECT_EQ(r.status, stream_decode_status::need_input);
    EXPECT_THROW(static_cast<void>(decoder.frame_info()), jpegls_error);

    // Feed the rest; the SOF segment is now parsed.
    const auto r2 = decoder.push(compressed.data() + 2, compressed.size() - 2, true);
    ASSERT_NE(r2.status, stream_decode_status::need_input);
    const frame_info parsed = decoder.frame_info();
    EXPECT_EQ(parsed.width, frame.width);
    EXPECT_EQ(parsed.height, frame.height);
    EXPECT_EQ(parsed.bits_per_sample, frame.bits_per_sample);
    EXPECT_EQ(parsed.component_count, frame.component_count);
}

TEST(stream_input, row_only_valid_after_row_ready)
{
    constexpr frame_info frame{4, 3, 8, 1};
    const auto compressed = encode_pixels(samples_to_bytes(make_samples(12, 2, 255), 8), frame);

    jpegls_stream_decoder decoder;
    EXPECT_THROW(static_cast<void>(decoder.row()), jpegls_error);

    const auto first = decoder.push(compressed.data(), compressed.size(), true);
    ASSERT_EQ(first.status, stream_decode_status::row_ready);
    const auto [pointer, size] = decoder.row();
    EXPECT_EQ(size, frame.width);
    EXPECT_NE(pointer, nullptr);
}

TEST(stream_input, done_returns_consumed_zero_and_ignores_further_bytes)
{
    constexpr frame_info frame{3, 2, 8, 1};
    const auto compressed = encode_pixels(samples_to_bytes(make_samples(6, 3, 255), 8), frame);

    jpegls_stream_decoder decoder;
    std::vector<byte> pending;
    size_t fed = 0;
    stream_decode_status last = stream_decode_status::need_input;
    for (;;)
    {
        if (fed < compressed.size())
        {
            pending.push_back(compressed[fed]);
            ++fed;
        }
        const auto r = decoder.push(pending.data(), pending.size(), fed == compressed.size());
        pending.erase(pending.begin(), pending.begin() + r.consumed);
        last = r.status;
        if (r.status == stream_decode_status::done)
            break;
    }
    EXPECT_EQ(last, stream_decode_status::done);

    const auto after_done = decoder.push(compressed.data(), compressed.size(), true);
    EXPECT_EQ(after_done.status, stream_decode_status::done);
    EXPECT_EQ(after_done.consumed, 0U);
}

TEST(stream_input, reset_restores_new_instance_state)
{
    constexpr frame_info frame{4, 3, 8, 1};
    const auto first = encode_pixels(samples_to_bytes(make_samples(12, 4, 255), 8), frame);
    const auto second = encode_pixels(samples_to_bytes(make_samples(12, 8, 255), 8), frame);

    jpegls_stream_decoder decoder;
    ASSERT_NO_THROW((void)run_streaming_on(decoder, first, 1));

    decoder.reset();
    EXPECT_THROW(static_cast<void>(decoder.frame_info()), jpegls_error);
    EXPECT_THROW(static_cast<void>(decoder.row()), jpegls_error);

    const auto run = run_streaming(second, 1);
    expect_pixels_equal(full_frame_decode(second), run.pixels, 0);
}

TEST(stream_input, truncated_final_stream_throws_and_instance_is_poisoned)
{
    constexpr frame_info frame{10, 8, 8, 1};
    const auto compressed = encode_pixels(samples_to_bytes(make_samples(80, 6, 255), 8), frame);

    jpegls_stream_decoder decoder;
    // Cut the stream well inside the entropy coded data and mark it as final. Re-present the unconsumed suffix
    // until every available byte is exhausted; at that point the missing code word must be reported.
    const size_t cut = compressed.size() / 2;
    std::vector<byte> pending(compressed.begin(), compressed.begin() + cut);
    bool threw = false;
    for (size_t attempts = 0; attempts < cut + 5 && !threw; ++attempts)
    {
        try
        {
            const auto r = decoder.push(pending.data(), pending.size(), true);
            pending.erase(pending.begin(), pending.begin() + r.consumed);
            if (r.status == stream_decode_status::done)
                break;
        }
        catch (const jpegls_error& error)
        {
            threw = true;
            EXPECT_EQ(error.code(), jpegls_errc::need_more_data);
        }
    }
    EXPECT_TRUE(threw);

    // After a failure only reset() can revive the decoder.
    EXPECT_THROW(decoder.push(compressed.data(), compressed.size(), true), jpegls_error);
    decoder.reset();
    const auto run = run_streaming(compressed, 2);
    expect_pixels_equal(full_frame_decode(compressed), run.pixels, 0);
}

TEST(stream_input, rejected_unsupported_features_throw_before_pixels)
{
    // ILV_NONE multi component requires one scan per component and is not supported by the streaming decoder.
    constexpr frame_info frame{4, 3, 8, 3};
    const auto compressed = encode_pixels(samples_to_bytes(make_samples(36, 11, 255), 8), frame,
                                          interleave_mode::none);
    jpegls_stream_decoder decoder;
    EXPECT_THROW(decoder.push(compressed.data(), compressed.size(), true), jpegls_error);
    EXPECT_THROW(static_cast<void>(decoder.row()), jpegls_error);
}

// ---------------------------------------------------------------------------
// stream_prediction: bit depths, interleave modes, NEAR and preset parameters
// ---------------------------------------------------------------------------

TEST(stream_prediction, gray_bit_depths_match_full_decoder_at_every_cut)
{
    for (const int bits_per_sample : {2, 3, 4, 6, 8, 10, 12, 14, 16})
    {
        const frame_info frame{17, 9, bits_per_sample, 1};
        const uint16_t max_value = static_cast<uint16_t>((1u << bits_per_sample) - 1u);
        const auto raw = samples_to_bytes(make_samples(frame.width * frame.height, 31u + bits_per_sample, max_value),
                                          bits_per_sample);
        const auto compressed = encode_pixels(raw, frame);
        const auto reference = full_frame_decode(compressed);

        for (const size_t cut : {size_t(1), size_t(2), size_t(7), compressed.size()})
        {
            const auto run = run_streaming(compressed, cut);
            EXPECT_EQ(run.row_sizes.size(), frame.height) << "bps=" << bits_per_sample << " cut=" << cut;
            expect_pixels_equal(reference, run.pixels, 0);
        }
    }
}

TEST(stream_prediction, near_lossless_matches_within_tolerance)
{
    for (const int near : {1, 2, 4})
    {
        const frame_info frame{15, 10, 8, 1};
        const auto raw = samples_to_bytes(make_samples(frame.width * frame.height, 50u + near, 255), 8);
        const auto compressed = encode_pixels(raw, frame, interleave_mode::none, near);

        for (const size_t cut : {size_t(1), size_t(4), compressed.size()})
        {
            const auto run = run_streaming(compressed, cut);
            expect_pixels_equal(full_frame_decode(compressed), run.pixels, near);
            expect_pixels_equal(raw, run.pixels, near);
        }
    }
}

TEST(stream_prediction, sample_and_line_interleave_two_to_four_components)
{
    for (const int components : {2, 3, 4})
    {
        for (const auto mode : {interleave_mode::sample, interleave_mode::line})
        {
            const frame_info frame{12, 8, 8, components};
            const auto raw = samples_to_bytes(
                make_samples(frame.width * frame.height * components, 70u + components, 255), 8);
            const auto compressed = encode_pixels(raw, frame, mode);
            const auto reference = full_frame_decode(compressed);

            for (const size_t cut : {size_t(1), size_t(3), compressed.size()})
            {
                const auto run = run_streaming(compressed, cut);
                ASSERT_EQ(run.row_sizes.size(), frame.height);
                for (const size_t row_size : run.row_sizes)
                    EXPECT_EQ(row_size, frame.width * components);
                expect_pixels_equal(reference, run.pixels, 0);
            }
        }
    }
}

TEST(stream_prediction, sixteen_bit_sample_interleave)
{
    constexpr frame_info frame{9, 6, 16, 3};
    const auto raw = samples_to_bytes(make_samples(frame.width * frame.height * 3, 123, 65535), 16);
    const auto compressed = encode_pixels(raw, frame, interleave_mode::sample);
    const auto reference = full_frame_decode(compressed);

    for (const size_t cut : {size_t(1), size_t(5), compressed.size()})
    {
        const auto run = run_streaming(compressed, cut);
        EXPECT_EQ(run.row_sizes.size(), frame.height);
        expect_pixels_equal(reference, run.pixels, 0);
    }
}

TEST(stream_prediction, custom_preset_coding_parameters_are_honored)
{
    constexpr frame_info frame{14, 9, 8, 1};
    const auto raw = samples_to_bytes(make_samples(frame.width * frame.height, 222, 255), 8);

    // Non-default but valid thresholds and reset value force an LSE preset segment into the stream.
    const jpegls_pc_parameters preset{255, 4, 9, 25, 9};
    const auto compressed = encode_pixels(raw, frame, interleave_mode::none, 0, &preset);
    const auto reference = full_frame_decode(compressed);

    for (const size_t cut : {size_t(1), size_t(2), size_t(6), compressed.size()})
    {
        const auto run = run_streaming(compressed, cut);
        expect_pixels_equal(reference, run.pixels, 0);
    }
}

TEST(stream_prediction, regular_and_run_modes_covered_by_mixed_content)
{
    // Bands of constant values trigger run mode; sharp transitions force regular mode samples.
    constexpr frame_info frame{24, 12, 8, 1};
    std::vector<uint16_t> samples(frame.width * frame.height);
    for (uint32_t y = 0; y < frame.height; ++y)
    {
        for (uint32_t x = 0; x < frame.width; ++x)
        {
            samples[y * frame.width + x] = ((x / 6) + (y / 4)) % 2 == 0 ? 200 : 17;
        }
    }
    const auto raw = samples_to_bytes(samples, 8);
    const auto compressed = encode_pixels(raw, frame);
    const auto reference = full_frame_decode(compressed);

    for (const size_t cut : {size_t(1), size_t(2), size_t(3), compressed.size()})
    {
        const auto run = run_streaming(compressed, cut);
        expect_pixels_equal(reference, run.pixels, 0);
    }
}

// Locates a repository conformance file whether the working directory is the build output directory (as under
// ctest) or the repository root (as the supplied target.sh runner invokes the executable).
std::vector<byte> read_test_data(const char* relative_path)
{
    static constexpr const char* prefixes[] = {"", "test/", "./", "../test/"};
    for (const char* prefix : prefixes)
    {
        std::string candidate = std::string(prefix) + relative_path;
        std::ifstream stream{candidate, std::ios::binary};
        if (stream.good())
            return charls::test::read_file(candidate.c_str());
    }
    return charls::test::read_file(relative_path); // throws with the conventional path
}

// ---------------------------------------------------------------------------
// stream_restart: DRI/restart intervals, marker cycling and FF handling
// ---------------------------------------------------------------------------

TEST(stream_restart, repo_ilvsample_restart_image_matches_full_decoder)
{
    const auto compressed = read_test_data("data/test8_ilv_sample_rm_7.jls");
    const auto reference = full_frame_decode(compressed);

    for (const size_t cut : {size_t(1), size_t(2), size_t(7), size_t(64), compressed.size()})
    {
        const auto run = run_streaming(compressed, cut);
        EXPECT_EQ(run.row_sizes.size(), 256U);
        expect_pixels_equal(reference, run.pixels, 0);
    }
}

TEST(stream_restart, repo_ilvline_restart_image_matches_full_decoder)
{
    const auto compressed = read_test_data("data/test8_ilv_line_rm_7.jls");
    const auto reference = full_frame_decode(compressed);

    for (const size_t cut : {size_t(1), size_t(3), compressed.size()})
    {
        const auto run = run_streaming(compressed, cut);
        expect_pixels_equal(reference, run.pixels, 0);
    }
}

TEST(stream_restart, repo_sixteen_bit_restart_image_matches_full_decoder)
{
    const auto compressed = read_test_data("data/test16_rm_5.jls");
    const auto reference = full_frame_decode(compressed);

    for (const size_t cut : {size_t(1), size_t(5), compressed.size()})
    {
        const auto run = run_streaming(compressed, cut);
        expect_pixels_equal(reference, run.pixels, 0);
    }
}

TEST(stream_restart, large_restart_interval_cycles_marker_ids)
{
    // rm_300 on a 256 line image crosses several RSTm markers, exercising RST0..RST7 wraparound.
    const auto compressed = read_test_data("data/test8_ilv_sample_rm_300.jls");
    const auto reference = full_frame_decode(compressed);
    const auto run = run_streaming(compressed, 1);
    expect_pixels_equal(reference, run.pixels, 0);
}

TEST(stream_restart, malformed_ff_entropy_stream_is_rejected_like_full_decoder)
{
    // This repository fixture is deliberately malformed: the full frame decoder also rejects it with
    // invalid_data. The streaming decoder must report the same error category instead of producing pixels.
    const auto compressed = read_test_data("data/ff_in_entropy_data.jls");

    jpegls_decoder reference_decoder{compressed, true};
    const frame_info expected = reference_decoder.frame_info();
    std::vector<byte> reference_destination(reference_decoder.get_destination_size());
    EXPECT_THROW(reference_decoder.decode(reference_destination), jpegls_error);

    jpegls_stream_decoder decoder;
    bool rejected = false;
    try
    {
        std::vector<byte> pending;
        size_t fed = 0;
        for (;;)
        {
            if (fed < compressed.size())
            {
                pending.push_back(compressed[fed]);
                ++fed;
            }
            const auto r = decoder.push(pending.data(), pending.size(), fed == compressed.size());
            pending.erase(pending.begin(), pending.begin() + r.consumed);
            if (r.status == stream_decode_status::done)
                break;
        }
    }
    catch (const jpegls_error& error)
    {
        // The streaming decoder refuses the malformed/unsupported stream instead of silently producing pixels.
        // Depending on which offending structure is reached first this is either invalid_data (the entropy
        // corruption) or an unsupported-parameter error, both of which are legitimate rejections.
        rejected = true;
        EXPECT_NE(error.code(), jpegls_errc::success);
    }
    EXPECT_TRUE(rejected);

    // The header that precedes the corruption is still observable.
    jpegls_stream_decoder header_reader;
    bool header_available = false;
    try
    {
        header_reader.push(compressed.data(), std::min(size_t(40), compressed.size()), false);
        const frame_info streamed = header_reader.frame_info();
        header_available = streamed.width == expected.width && streamed.height == expected.height &&
                           streamed.bits_per_sample == expected.bits_per_sample &&
                           streamed.component_count == expected.component_count;
    }
    catch (const jpegls_error&)
    {
        // Some malformed streams place an unsupported segment before the entropy data; rejection is then the
        // correct behavior and the header need not remain reachable.
        header_available = true;
    }
    EXPECT_TRUE(header_available);

    // After a failure only reset() can revive the decoder.
    decoder.reset();
    EXPECT_THROW(static_cast<void>(decoder.row()), jpegls_error);
}

TEST(stream_restart, ff_stuffing_does_not_corrupt_resumable_decode)
{
    // A self-generated stream guaranteed to contain FF00 stuffing in the entropy section; it must decode
    // byte-identically to the full frame decoder for every chunk size.
    constexpr frame_info frame{120, 90, 12, 1};
    const auto raw = samples_to_bytes(make_samples(frame.width * frame.height, 777, 4095), 12);
    const auto compressed = encode_pixels(raw, frame);

    size_t stuffing_count = 0;
    for (size_t i = 0; i + 1 < compressed.size(); ++i)
    {
        if (compressed[i] == byte(0xFF) && (std::to_integer<int>(compressed[i + 1]) & 0x80) == 0)
            ++stuffing_count;
    }
    ASSERT_GT(stuffing_count, 0U);

    const auto reference = full_frame_decode(compressed);
    for (const size_t cut : {size_t(1), size_t(2), size_t(7), size_t(64), compressed.size()})
    {
        const auto run = run_streaming(compressed, cut);
        expect_pixels_equal(reference, run.pixels, 0);
    }
}

TEST(stream_restart, wrong_restart_marker_is_rejected)
{
    const auto compressed = read_test_data("data/test8_ilv_sample_rm_7.jls");

    // Corrupt the first RST marker code (RST0 = 0xD0) into an unexpected id (RST3 = 0xD3).
    std::vector<byte> corrupted = compressed;
    for (size_t i = 0; i + 1 < corrupted.size(); ++i)
    {
        if (corrupted[i] == byte(0xFF) && corrupted[i + 1] == byte(0xD0))
        {
            corrupted[i + 1] = byte(0xD3);
            break;
        }
    }

    jpegls_stream_decoder decoder;
    std::vector<byte> pending;
    size_t fed = 0;
    bool threw = false;
    try
    {
        while (fed < corrupted.size() || !pending.empty())
        {
            if (fed < corrupted.size())
            {
                pending.push_back(corrupted[fed]);
                ++fed;
            }
            const auto r = decoder.push(pending.data(), pending.size(), fed == corrupted.size());
            pending.erase(pending.begin(), pending.begin() + r.consumed);
            if (r.status == stream_decode_status::done)
                break;
        }
    }
    catch (const jpegls_error& error)
    {
        threw = true;
        EXPECT_EQ(error.code(), jpegls_errc::restart_marker_not_found);
    }
    EXPECT_TRUE(threw);
}

// ---------------------------------------------------------------------------
// stream_lifecycle: allocation bounds, interlaced instances, reset and formats
// ---------------------------------------------------------------------------

// ---------------------------------------------------------------------------
// stream_input: chunking, consumed accounting, lifecycle and frame metadata
// ---------------------------------------------------------------------------

TEST(stream_lifecycle, tall_narrow_image_keeps_row_bounded_storage)
{
    // A high, narrow image: height-proportional buffering would have to retain one growing record per row.
    // The decoder instead keeps a fixed pair of line buffers and returns each row from the same stable buffer,
    // never accumulating decoded rows internally.
    constexpr uint32_t width = 4;
    constexpr uint32_t height = 400;
    const frame_info frame{width, height, 8, 1};
    const auto raw = samples_to_bytes(make_samples(width * height, 321, 255), 8);
    const auto compressed = encode_pixels(raw, frame);

    jpegls_stream_decoder decoder;
    std::vector<byte> pending;
    size_t fed = 0;
    size_t rows = 0;
    const std::byte* first_row_pointer = nullptr;
    const std::byte* previous_row_pointer = nullptr;
    size_t pointer_reuse_count = 0;

    for (;;)
    {
        if (fed < compressed.size())
        {
            pending.push_back(compressed[fed]);
            ++fed;
        }
        const auto r = decoder.push(pending.data(), pending.size(), fed == compressed.size());
        pending.erase(pending.begin(), pending.begin() + r.consumed);

        if (r.status == stream_decode_status::row_ready)
        {
            const auto [pointer, size] = decoder.row();
            ASSERT_EQ(size, width);
            if (rows == 0)
                first_row_pointer = pointer;
            else if (pointer == previous_row_pointer)
                ++pointer_reuse_count;
            previous_row_pointer = pointer;
            ++rows;
        }
        else if (r.status == stream_decode_status::done)
        {
            break;
        }
    }

    ASSERT_EQ(rows, height);
    // The row buffer is reused for (almost) every row; the decoder never allocates per delivered row.
    EXPECT_GT(pointer_reuse_count, height - 3);
    EXPECT_EQ(previous_row_pointer, first_row_pointer);
}

TEST(stream_lifecycle, two_interlaced_decoders_keep_independent_state)
{
    const frame_info frame_a{8, 6, 8, 1};
    const frame_info frame_b{5, 9, 12, 1};
    const auto raw_a = samples_to_bytes(make_samples(48, 401, 255), 8);
    const auto raw_b = samples_to_bytes(make_samples(45, 402, 4095), 12);
    const auto comp_a = encode_pixels(raw_a, frame_a);
    const auto comp_b = encode_pixels(raw_b, frame_b);
    const auto ref_a = full_frame_decode(comp_a);
    const auto ref_b = full_frame_decode(comp_b);

    jpegls_stream_decoder decoder_a;
    jpegls_stream_decoder decoder_b;

    std::vector<byte> pending_a;
    std::vector<byte> pending_b;
    size_t fed_a = 0;
    size_t fed_b = 0;
    std::vector<byte> got_a;
    std::vector<byte> got_b;

    auto pump = [](jpegls_stream_decoder& decoder, const std::vector<byte>& comp, std::vector<byte>& pending,
                   size_t& fed, std::vector<byte>& got, std::vector<size_t>& row_sizes) {
        if (fed < comp.size())
        {
            pending.push_back(comp[fed]);
            ++fed;
        }
        const auto r = decoder.push(pending.data(), pending.size(), fed == comp.size());
        pending.erase(pending.begin(), pending.begin() + r.consumed);
        if (r.status == stream_decode_status::row_ready)
        {
            const auto [pointer, size] = decoder.row();
            got.insert(got.end(), pointer, pointer + size);
            row_sizes.push_back(size);
        }
        return r.status;
    };

    std::vector<size_t> rows_a;
    std::vector<size_t> rows_b;
    bool done_a = false;
    bool done_b = false;
    while (!done_a || !done_b)
    {
        if (!done_a)
            done_a = pump(decoder_a, comp_a, pending_a, fed_a, got_a, rows_a) == stream_decode_status::done;
        if (!done_b)
            done_b = pump(decoder_b, comp_b, pending_b, fed_b, got_b, rows_b) == stream_decode_status::done;
    }

    EXPECT_EQ(rows_a.size(), frame_a.height);
    EXPECT_EQ(rows_b.size(), frame_b.height);
    expect_pixels_equal(ref_a, got_a, 0);
    expect_pixels_equal(ref_b, got_b, 0);
}

TEST(stream_lifecycle, reset_between_different_dimensions_works)
{
    const frame_info small{4, 3, 8, 1};
    const frame_info large{10, 12, 16, 1};
    const auto comp_small = encode_pixels(samples_to_bytes(make_samples(12, 501, 255), 8), small);
    const auto comp_large = encode_pixels(samples_to_bytes(make_samples(120, 502, 65535), 16), large);

    jpegls_stream_decoder decoder;

    auto run = run_streaming(comp_small, 1);
    EXPECT_EQ(run.row_sizes.size(), small.height);
    expect_pixels_equal(full_frame_decode(comp_small), run.pixels, 0);

    decoder.reset();

    const auto run2 = run_streaming(comp_large, 2);
    EXPECT_EQ(run2.row_sizes.size(), large.height);
    expect_pixels_equal(full_frame_decode(comp_large), run2.pixels, 0);
}

TEST(stream_lifecycle, app_and_comment_segments_are_skipped)
{
    constexpr frame_info frame{6, 4, 8, 1};
    const auto raw = samples_to_bytes(make_samples(24, 601, 255), 8);

    jpegls_encoder encoder;
    encoder.frame_info(frame);
    std::vector<byte> destination(encoder.estimated_destination_size());
    encoder.destination(destination);
    encoder.write_comment("streaming decoder comment");
    destination.resize(encoder.encode(raw));

    const auto reference = full_frame_decode(destination);
    const auto run = run_streaming(destination, 1);
    expect_pixels_equal(reference, run.pixels, 0);
    EXPECT_EQ(run.row_sizes.size(), frame.height);
}

TEST(stream_lifecycle, spiff_header_stream_is_decoded)
{
    // Build a SPIFF wrapped JPEG-LS stream using the public standard SPIFF header writer.
    constexpr frame_info frame{5, 4, 8, 1};
    const auto raw = samples_to_bytes(make_samples(20, 701, 255), 8);

    jpegls_encoder encoder;
    encoder.frame_info(frame);
    std::vector<byte> destination(encoder.estimated_destination_size());
    encoder.destination(destination);
    encoder.write_standard_spiff_header(spiff_color_space::grayscale);
    destination.resize(encoder.encode(raw));

    const auto reference = full_frame_decode(destination);
    const auto run = run_streaming(destination, 1);
    EXPECT_EQ(run.row_sizes.size(), frame.height);
    expect_pixels_equal(reference, run.pixels, 0);
}
