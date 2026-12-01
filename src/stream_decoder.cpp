// SPDX-FileCopyrightText: © 2026 Team CharLS
// SPDX-License-Identifier: BSD-3-Clause

#include "pch.hpp" // IWYU pragma: keep

#include "charls/jpegls_stream_decoder.hpp"

#include "default_traits.hpp"
#include "jpeg_marker_code.hpp"
#include "jpegls_algorithm.hpp"
#include "jpegls_preset_coding_parameters.hpp"
#include "jpegls_preset_parameters_type.hpp"
#include "lossless_traits.hpp"
#include "stream_bit_reader.hpp"
#include "stream_byte_source.hpp"
#include "stream_scan_decoder.hpp"
#include "util.hpp"

#include <array>
#include <memory>
#include <utility>
#include <vector>

namespace charls {

using impl::throw_jpegls_error;
using std::byte;
using std::unique_ptr;

namespace {

constexpr uint8_t spiff_tag_size{6};

[[nodiscard]]
bool is_restart_marker(const uint8_t marker) noexcept
{
    return marker >= jpeg_restart_marker_base && marker < jpeg_restart_marker_base + jpeg_restart_marker_range;
}

[[nodiscard]]
bool is_known_unsupported_sof_marker(const uint8_t marker) noexcept
{
    switch (marker)
    {
    case 0xC0:
    case 0xC1:
    case 0xC2:
    case 0xC3:
    case 0xC5:
    case 0xC6:
    case 0xC7:
    case 0xC9:
    case 0xCA:
    case 0xCB:
    case 0xF9:
        return true;
    default:
        return false;
    }
}

template<typename Traits>
[[nodiscard]]
unique_ptr<stream_scan_codec> make_stream_codec(const frame_info& frame, const jpegls_pc_parameters& preset,
                                                 const coding_parameters& parameters, const Traits& traits)
{
    return std::make_unique<stream_scan_decoder<Traits>>(frame, preset, parameters, traits);
}

/// <summary>Sequential reader over a fully accumulated marker segment payload.</summary>
class segment_payload_reader final
{
public:
    explicit segment_payload_reader(const std::vector<byte>& payload) noexcept : payload_{payload}
    {
    }

    [[nodiscard]]
    byte read_byte()
    {
        if (index_ == payload_.size())
            throw_jpegls_error(jpegls_errc::invalid_marker_segment_size);

        return payload_[index_++];
    }

    [[nodiscard]]
    uint16_t read_uint16()
    {
        if (payload_.size() - index_ < 2)
            throw_jpegls_error(jpegls_errc::invalid_marker_segment_size);

        const auto high{std::to_integer<uint16_t>(payload_[index_])};
        const auto low{std::to_integer<uint16_t>(payload_[index_ + 1])};
        index_ += 2;
        return static_cast<uint16_t>((high << 8U) | low);
    }

    void skip(const size_t byte_count)
    {
        if (payload_.size() - index_ < byte_count)
            throw_jpegls_error(jpegls_errc::invalid_marker_segment_size);

        index_ += byte_count;
    }

    [[nodiscard]]
    size_t remaining() const noexcept
    {
        return payload_.size() - index_;
    }

    void ensure_fully_consumed() const
    {
        if (index_ != payload_.size())
            throw_jpegls_error(jpegls_errc::invalid_marker_segment_size);
    }

private:
    const std::vector<byte>& payload_;
    size_t index_{};
};

} // namespace

unique_ptr<stream_scan_codec> stream_scan_codec::create(const frame_info& frame, const jpegls_pc_parameters& preset,
                                                        const coding_parameters& parameters)
{
#ifndef DISABLE_SPECIALIZATIONS

    // Optimized lossless versions common formats, same selection as make_scan_codec.
    if (parameters.near_lossless == 0)
    {
        if (parameters.interleave_mode == interleave_mode::sample)
        {
            if (frame.bits_per_sample == 8)
            {
                switch (frame.component_count)
                {
                case 2:
                    return make_stream_codec(frame, preset, parameters, lossless_traits<pair<uint8_t>, 8>());
                case 3:
                    return make_stream_codec(frame, preset, parameters, lossless_traits<triplet<uint8_t>, 8>());
                default:
                    return make_stream_codec(frame, preset, parameters, lossless_traits<quad<uint8_t>, 8>());
                }
            }

            if (frame.bits_per_sample == 16)
            {
                switch (frame.component_count)
            {
                case 2:
                    return make_stream_codec(frame, preset, parameters, lossless_traits<pair<uint16_t>, 16>());
                case 3:
                    return make_stream_codec(frame, preset, parameters, lossless_traits<triplet<uint16_t>, 16>());
                default:
                    return make_stream_codec(frame, preset, parameters, lossless_traits<quad<uint16_t>, 16>());
                }
            }
        }
        else
        {
            switch (frame.bits_per_sample)
            {
            case 8:
                return make_stream_codec(frame, preset, parameters, lossless_traits<uint8_t, 8>());
            case 12:
                return make_stream_codec(frame, preset, parameters, lossless_traits<uint16_t, 12>());
            case 16:
                return make_stream_codec(frame, preset, parameters, lossless_traits<uint16_t, 16>());
            default:
                break;
            }
        }
    }

#endif

    const int32_t maximum_sample_value{calculate_maximum_bit_sample_value(frame.bits_per_sample)};

    if (frame.bits_per_sample <= 8)
    {
        if (parameters.interleave_mode == interleave_mode::sample)
        {
            if (frame.component_count == 2)
                return make_stream_codec(frame, preset, parameters,
                                         default_traits<uint8_t, pair<uint8_t>>(maximum_sample_value,
                                                                                parameters.near_lossless));
            if (frame.component_count == 3)
                return make_stream_codec(frame, preset, parameters,
                                         default_traits<uint8_t, triplet<uint8_t>>(maximum_sample_value,
                                                                                   parameters.near_lossless));
            if (frame.component_count == 4)
                return make_stream_codec(frame, preset, parameters,
                                         default_traits<uint8_t, quad<uint8_t>>(maximum_sample_value,
                                                                                parameters.near_lossless));
        }

        return make_stream_codec(frame, preset, parameters,
                                 default_traits<uint8_t, uint8_t>(maximum_sample_value, parameters.near_lossless));
    }

    if (parameters.interleave_mode == interleave_mode::sample)
    {
        if (frame.component_count == 2)
            return make_stream_codec(frame, preset, parameters,
                                     default_traits<uint16_t, pair<uint16_t>>(maximum_sample_value,
                                                                              parameters.near_lossless));
        if (frame.component_count == 3)
            return make_stream_codec(frame, preset, parameters,
                                     default_traits<uint16_t, triplet<uint16_t>>(maximum_sample_value,
                                                                                 parameters.near_lossless));
        if (frame.component_count == 4)
            return make_stream_codec(frame, preset, parameters,
                                     default_traits<uint16_t, quad<uint16_t>>(maximum_sample_value,
                                                                              parameters.near_lossless));
    }

    return make_stream_codec(frame, preset, parameters,
                             default_traits<uint16_t, uint16_t>(maximum_sample_value, parameters.near_lossless));
}

class jpegls_stream_decoder::impl
{
public:
    impl() = default;

    stream_decode_result push(const void* input, const size_t size, const bool final)
    {
        if (phase_ == phase::done)
            return {0, stream_decode_status::done};

        if (phase_ == phase::failed)
            throw_jpegls_error(jpegls_errc::invalid_operation);

        if (size != 0 && input == nullptr)
            throw_jpegls_error(jpegls_errc::invalid_argument);

        final_seen_ = final_seen_ || final;
        row_valid_ = false;
        byte_source_.set_window(static_cast<const byte*>(input), size, final);

        stream_decode_status status;
        try
        {
            status = process();
        }
        catch (const jpegls_error& error)
        {
            if (error.code() == jpegls_errc::need_more_data)
            {
                status = stream_decode_status::need_input;
            }
            else
            {
                phase_ = phase::failed;
                byte_source_.detach_window();
                throw;
            }
        }
        catch (...)
        {
            phase_ = phase::failed;
            byte_source_.detach_window();
            throw;
        }

        const size_t consumed{byte_source_.consumed()};
        const bool window_exhausted{byte_source_.available_suffix() == 0};
        byte_source_.detach_window();

        if (status == stream_decode_status::need_input && final_seen_ && window_exhausted)
        {
            // The stream ends before a complete code word, restart marker or EOI marker could be decoded.
            phase_ = phase::failed;
            throw_jpegls_error(jpegls_errc::need_more_data);
        }

        if (status == stream_decode_status::row_ready)
            row_valid_ = true;

        if (status == stream_decode_status::done)
            phase_ = phase::done;

        return {consumed, status};
    }

    [[nodiscard]]
    const charls::frame_info& frame_info() const
    {
        if (!header_complete_)
            throw_jpegls_error(jpegls_errc::invalid_operation);

        return frame_info_;
    }

    [[nodiscard]]
    std::pair<const byte*, size_t> row() const
    {
        if (!row_valid_ || !codec_)
            throw_jpegls_error(jpegls_errc::invalid_operation);

        return {codec_->row_data(), codec_->row_size_bytes()};
    }

    void reset() noexcept
    {
        this->~impl();
        new (this) impl();
    }

private:
    enum class phase
    {
        start,
        header,
        scan,
        end_of_image,
        done,
        failed
    };

    enum class header_state
    {
        start_of_image,
        marker,
        segment_length,
        segment_payload,
        dispatch_segment
    };

    stream_decode_status process()
    {
        for (;;)
        {
            switch (phase_)
            {
            case phase::start:
                read_start_of_image();
                phase_ = phase::header;
                header_state_ = header_state::marker;
                break;

            case phase::header:
                parse_header_until_scan();
                if (phase_ == phase::scan)
                    break;
                return stream_decode_status::need_input;

            case phase::scan:
                switch (codec_->step(bit_reader_, byte_source_))
                {
                case stream_scan_codec::step_result::row_ready:
                    return stream_decode_status::row_ready;

                case stream_scan_codec::step_result::need_input:
                    return stream_decode_status::need_input;

                case stream_scan_codec::step_result::scan_ended:
                    phase_ = phase::end_of_image;
                    break;
                }
                break;

            case phase::end_of_image:
                if (read_end_of_image_marker())
                {
                    phase_ = phase::done;
                    return stream_decode_status::done;
                }

                return stream_decode_status::need_input;

            case phase::done:
                return stream_decode_status::done;

            case phase::failed:
                throw_jpegls_error(jpegls_errc::invalid_operation);
            }
        }
    }

    void read_start_of_image()
    {
        if (!marker_ff_pending_)
        {
            if (byte_source_.read_byte() != jpeg_marker_start_byte)
                throw_jpegls_error(jpegls_errc::start_of_image_marker_not_found);

            marker_ff_pending_ = true;
        }

        if (std::to_integer<uint8_t>(byte_source_.read_byte()) !=
            static_cast<uint8_t>(jpeg_marker_code::start_of_image))
        {
            throw_jpegls_error(jpegls_errc::start_of_image_marker_not_found);
        }

        marker_ff_pending_ = false;
    }

    void parse_header_until_scan()
    {
        for (;;)
        {
            switch (header_state_)
            {
            case header_state::marker:
                read_next_marker();

                if (marker_ == static_cast<uint8_t>(jpeg_marker_code::end_of_image))
                    throw_jpegls_error(jpegls_errc::unexpected_end_of_image_marker);

                validate_marker(marker_);

                if (marker_ == static_cast<uint8_t>(jpeg_marker_code::start_of_scan))
                {
                    header_state_ = header_state::segment_length;
                    break;
                }

                header_state_ = header_state::segment_length;
                break;

            case header_state::segment_length: {
                const uint16_t segment_size{byte_source_.read_uint16()};
                if (segment_size < 2)
                    throw_jpegls_error(jpegls_errc::invalid_marker_segment_size);

                segment_remaining_ = segment_size - 2U;
                segment_buffer_.clear();
                header_state_ = header_state::segment_payload;
                break;
            }

            case header_state::segment_payload:
                accumulate_segment_payload();
                header_state_ = header_state::dispatch_segment;
                break;

            case header_state::dispatch_segment:
                dispatch_segment();
                if (phase_ == phase::scan)
                    return;

                header_state_ = header_state::marker;
                break;

            case header_state::start_of_image:
                unreachable();
            }
        }
    }

    void read_next_marker()
    {
        if (!marker_ff_pending_)
        {
            if (byte_source_.read_byte() != jpeg_marker_start_byte)
                throw_jpegls_error(jpegls_errc::jpeg_marker_start_byte_not_found);

            marker_ff_pending_ = true;
        }

        uint8_t code;
        do
        {
            // If the chunk ends here the 0xFF fill bytes already accepted stay accounted for; the next push
            // continues reading the marker code without replaying them.
            code = std::to_integer<uint8_t>(byte_source_.read_byte());
        } while (code == std::to_integer<uint8_t>(jpeg_marker_start_byte));

        marker_ff_pending_ = false;
        marker_ = code;
    }

    void accumulate_segment_payload()
    {
        if (segment_remaining_ == 0)
            return;

        const size_t available{byte_source_.available_suffix()};
        const size_t byte_count{std::min(available, segment_remaining_)};
        const size_t old_size{segment_buffer_.size()};
        segment_buffer_.resize(old_size + byte_count);

        for (size_t i{}; i != byte_count; ++i)
        {
            segment_buffer_[old_size + i] = byte_source_.read_byte();
        }

        segment_remaining_ -= byte_count;

        if (segment_remaining_ != 0)
            throw_jpegls_error(jpegls_errc::need_more_data);
    }

    void validate_marker(const uint8_t marker) const
    {
        switch (static_cast<jpeg_marker_code>(marker))
        {
        case jpeg_marker_code::start_of_scan:
            return;

        case jpeg_marker_code::start_of_frame_jpegls:
            if (sof_seen_)
                throw_jpegls_error(jpegls_errc::duplicate_start_of_frame_marker);
            return;

        case jpeg_marker_code::define_restart_interval:
        case jpeg_marker_code::jpegls_preset_parameters:
        case jpeg_marker_code::comment:
        case jpeg_marker_code::application_data0:
        case jpeg_marker_code::application_data1:
        case jpeg_marker_code::application_data2:
        case jpeg_marker_code::application_data3:
        case jpeg_marker_code::application_data4:
        case jpeg_marker_code::application_data5:
        case jpeg_marker_code::application_data6:
        case jpeg_marker_code::application_data7:
        case jpeg_marker_code::application_data8:
        case jpeg_marker_code::application_data9:
        case jpeg_marker_code::application_data10:
        case jpeg_marker_code::application_data11:
        case jpeg_marker_code::application_data12:
        case jpeg_marker_code::application_data13:
        case jpeg_marker_code::application_data14:
        case jpeg_marker_code::application_data15:
            return;

        case jpeg_marker_code::define_number_of_lines:
            // DNL is not supported: dimensions must be known from the SOF segment.
            throw_jpegls_error(jpegls_errc::parameter_value_not_supported);

        case jpeg_marker_code::start_of_image:
            throw_jpegls_error(jpegls_errc::duplicate_start_of_image_marker);

        case jpeg_marker_code::end_of_image:
            throw_jpegls_error(jpegls_errc::unexpected_end_of_image_marker);

        default:
            break;
        }

        if (is_known_unsupported_sof_marker(marker))
            throw_jpegls_error(jpegls_errc::encoding_not_supported);

        if (is_restart_marker(marker))
            throw_jpegls_error(jpegls_errc::unexpected_restart_marker);

        throw_jpegls_error(jpegls_errc::unknown_jpeg_marker_found);
    }

    void dispatch_segment()
    {
        if (marker_ == static_cast<uint8_t>(jpeg_marker_code::start_of_scan))
        {
            parse_start_of_scan();
            phase_ = phase::scan;
            return;
        }

        switch (static_cast<jpeg_marker_code>(marker_))
        {
        case jpeg_marker_code::start_of_frame_jpegls:
            parse_start_of_frame();
            sof_seen_ = true;
            return;

        case jpeg_marker_code::jpegls_preset_parameters:
            parse_preset_parameters();
            return;

        case jpeg_marker_code::define_restart_interval:
            parse_restart_interval();
            return;

        case jpeg_marker_code::application_data8:
            parse_application_data8();
            return;

        case jpeg_marker_code::comment:
            return;

        default:
            if (marker_ >= static_cast<uint8_t>(jpeg_marker_code::application_data0) &&
                marker_ <= static_cast<uint8_t>(jpeg_marker_code::application_data15))
            {
                return; // Regular APP payloads are skipped.
            }

            unreachable();
        }
    }

    void parse_start_of_frame()
    {
        segment_payload_reader reader{segment_buffer_};

        if (segment_buffer_.size() < 6)
            throw_jpegls_error(jpegls_errc::invalid_marker_segment_size);

        const int32_t bits_per_sample{std::to_integer<int32_t>(reader.read_byte())};
        if (bits_per_sample < minimum_bits_per_sample || bits_per_sample > maximum_bits_per_sample)
            throw_jpegls_error(jpegls_errc::invalid_parameter_bits_per_sample);

        const uint32_t height{reader.read_uint16()};
        const uint32_t width{reader.read_uint16()};
        if (width == 0)
            throw_jpegls_error(jpegls_errc::invalid_parameter_width);
        if (height == 0)
        {
            // A zero height requires a DNL segment, which this streaming decoder does not support.
            throw_jpegls_error(jpegls_errc::parameter_value_not_supported);
        }

        const int32_t component_count{std::to_integer<int32_t>(reader.read_byte())};
        if (component_count == 0)
            throw_jpegls_error(jpegls_errc::invalid_parameter_component_count_sof);
        if (component_count > maximum_component_count_in_scan)
            throw_jpegls_error(jpegls_errc::parameter_value_not_supported);

        if (segment_buffer_.size() != static_cast<size_t>(6U + component_count * 3U))
            throw_jpegls_error(jpegls_errc::invalid_marker_segment_size);

        for (int32_t component{}; component != component_count; ++component)
        {
            reader.skip(1); // component identifier

            if (reader.read_byte() != std::byte{0x11})
                throw_jpegls_error(jpegls_errc::parameter_value_not_supported);

            reader.skip(1); // quantization table selector
        }

        reader.ensure_fully_consumed();
        frame_info_ = {width, height, bits_per_sample, component_count};
    }

    void parse_preset_parameters()
    {
        segment_payload_reader reader{segment_buffer_};

        if (segment_buffer_.empty())
            throw_jpegls_error(jpegls_errc::invalid_marker_segment_size);

        const auto type{static_cast<jpegls_preset_parameters_type>(std::to_integer<uint8_t>(reader.read_byte()))};

        switch (type)
        {
        case jpegls_preset_parameters_type::preset_coding_parameters: {
            if (reader.remaining() != 5U * sizeof(uint16_t))
                throw_jpegls_error(jpegls_errc::invalid_marker_segment_size);

            preset_coding_parameters_.maximum_sample_value = reader.read_uint16();
            preset_coding_parameters_.threshold1 = reader.read_uint16();
            preset_coding_parameters_.threshold2 = reader.read_uint16();
            preset_coding_parameters_.threshold3 = reader.read_uint16();
            preset_coding_parameters_.reset_value = reader.read_uint16();
            reader.ensure_fully_consumed();
            return;
        }

        case jpegls_preset_parameters_type::mapping_table_specification:
        case jpegls_preset_parameters_type::mapping_table_continuation:
            throw_jpegls_error(jpegls_errc::parameter_value_not_supported);

        case jpegls_preset_parameters_type::oversize_image_dimension:
            throw_jpegls_error(jpegls_errc::parameter_value_not_supported);
        }

        constexpr uint8_t last_extended_parameter{0xD};
        const uint8_t raw_type{static_cast<uint8_t>(type)};
        throw_jpegls_error(raw_type <= last_extended_parameter
                               ? jpegls_errc::jpegls_preset_extended_parameter_type_not_supported
                               : jpegls_errc::invalid_jpegls_preset_parameter_type);
    }

    void parse_restart_interval()
    {
        segment_payload_reader reader{segment_buffer_};

        uint32_t restart_interval{};
        switch (segment_buffer_.size())
        {
        case 2:
            restart_interval = reader.read_uint16();
            break;
        case 3:
        case 4:
            for (size_t i{}; i != segment_buffer_.size(); ++i)
            {
                restart_interval = (restart_interval << 8U) | std::to_integer<uint32_t>(reader.read_byte());
            }
            break;
        default:
            throw_jpegls_error(jpegls_errc::invalid_marker_segment_size);
        }

        reader.ensure_fully_consumed();
        parameters_.restart_interval = restart_interval;
    }

    void parse_application_data8()
    {
        if (spiff_active_)
        {
            // Inside a SPIFF directory every entry must be an APP8 segment; only the end-of-directory entry ends it.
            if (segment_buffer_.size() == 6U)
            {
                uint32_t entry_type{};
                for (size_t i{}; i != 4U; ++i)
                {
                    entry_type = (entry_type << 8U) | std::to_integer<uint32_t>(segment_buffer_[i]);
                }

                if (entry_type == spiff_end_of_directory_entry_type &&
                    segment_buffer_[4] == jpeg_marker_start_byte &&
                    segment_buffer_[5] == std::byte{static_cast<uint8_t>(jpeg_marker_code::start_of_image)})
                {
                    spiff_active_ = false;
                    return;
                }
            }

            // A regular SPIFF directory entry; its payload is not retained.
            return;
        }

        if (!sof_seen_ && segment_buffer_.size() >= 30U)
        {
            static constexpr std::array<byte, spiff_tag_size> spiff_tag{
                byte{'S'}, byte{'P'}, byte{'I'}, byte{'F'}, byte{'F'}, byte{0}};

            bool tag_matches{true};
            for (size_t i{}; i != spiff_tag_size; ++i)
            {
                if (segment_buffer_[i] != spiff_tag[i])
                {
                    tag_matches = false;
                    break;
                }
            }

            if (tag_matches)
            {
                spiff_active_ = true;
                return;
            }
        }

        if (segment_buffer_.size() == 5U)
        {
            static constexpr std::array<byte, 4> mrfx_tag{byte{'m'}, byte{'r'}, byte{'f'}, byte{'x'}};

            bool tag_matches{true};
            for (size_t i{}; i != 4U; ++i)
            {
                if (segment_buffer_[i] != mrfx_tag[i])
                {
                    tag_matches = false;
                    break;
                }
            }

            if (tag_matches)
            {
                // HP color transformations are not supported by the streaming decoder.
                throw_jpegls_error(jpegls_errc::color_transform_not_supported);
            }
        }
    }

    void parse_start_of_scan()
    {
        segment_payload_reader reader{segment_buffer_};

        if (segment_buffer_.empty())
            throw_jpegls_error(jpegls_errc::invalid_marker_segment_size);

        const uint32_t scan_component_count{std::to_integer<uint32_t>(reader.read_byte())};
        if (scan_component_count < 1 || scan_component_count > maximum_component_count_in_scan ||
            scan_component_count != static_cast<uint32_t>(frame_info_.component_count))
        {
            throw_jpegls_error(jpegls_errc::parameter_value_not_supported);
        }

        if (segment_buffer_.size() != scan_component_count * 2U + 4U)
            throw_jpegls_error(jpegls_errc::invalid_marker_segment_size);

        for (uint32_t component{}; component != scan_component_count; ++component)
        {
            reader.skip(1); // component selector

            if (reader.read_byte() != byte{0})
            {
                // A nonzero mapping table selector requires mapping table support.
                throw_jpegls_error(jpegls_errc::parameter_value_not_supported);
            }
        }

        const int32_t near_lossless{std::to_integer<int32_t>(reader.read_byte())};
        if (near_lossless >
            compute_maximum_near_lossless(calculate_maximum_bit_sample_value(frame_info_.bits_per_sample)))
        {
            throw_jpegls_error(jpegls_errc::invalid_parameter_near_lossless);
        }

        const auto mode{static_cast<interleave_mode>(std::to_integer<int32_t>(reader.read_byte()))};
        if (mode != interleave_mode::none && mode != interleave_mode::line && mode != interleave_mode::sample)
            throw_jpegls_error(jpegls_errc::invalid_parameter_interleave_mode);

        if (scan_component_count == 1U && mode != interleave_mode::none)
            throw_jpegls_error(jpegls_errc::invalid_parameter_interleave_mode);

        if (scan_component_count > 1U && mode == interleave_mode::none)
            throw_jpegls_error(jpegls_errc::parameter_value_not_supported);

        const byte point_transform_byte{reader.read_byte()};
        if ((point_transform_byte & byte{0x0F}) != byte{0})
            throw_jpegls_error(jpegls_errc::parameter_value_not_supported);

        reader.ensure_fully_consumed();

        parameters_.near_lossless = near_lossless;
        parameters_.interleave_mode = mode;

        jpegls_pc_parameters validated_preset{};
        if (!is_valid(preset_coding_parameters_, calculate_maximum_bit_sample_value(frame_info_.bits_per_sample),
                      near_lossless, &validated_preset))
        {
            throw_jpegls_error(jpegls_errc::invalid_parameter_jpegls_preset_parameters);
        }

        header_complete_ = true;
        codec_ = stream_scan_codec::create(frame_info_, validated_preset, parameters_);
        segment_buffer_.clear();
        segment_buffer_.shrink_to_fit();
    }

    bool read_end_of_image_marker()
    {
        if (!marker_ff_pending_)
        {
            if (byte_source_.available_suffix() == 0)
                return false;

            if (byte_source_.peek_byte() != jpeg_marker_start_byte)
                throw_jpegls_error(jpegls_errc::end_of_image_marker_not_found);

            static_cast<void>(byte_source_.read_byte());
        }

        marker_ff_pending_ = false;

        if (byte_source_.available_suffix() == 0)
        {
            marker_ff_pending_ = true;
            return false;
        }

        uint8_t code;
        do
        {
            if (byte_source_.available_suffix() == 0)
            {
                marker_ff_pending_ = true;
                return false;
            }

            code = std::to_integer<uint8_t>(byte_source_.read_byte());
        } while (code == std::to_integer<uint8_t>(jpeg_marker_start_byte));

        if (code != static_cast<uint8_t>(jpeg_marker_code::end_of_image))
            throw_jpegls_error(jpegls_errc::end_of_image_marker_not_found);

        return true;
    }

    stream_byte_source byte_source_;
    stream_bit_reader bit_reader_{byte_source_};
    unique_ptr<stream_scan_codec> codec_;

    phase phase_{phase::start};
    header_state header_state_{};
    charls::frame_info frame_info_{};
    coding_parameters parameters_{};
    jpegls_pc_parameters preset_coding_parameters_{};

    bool header_complete_{};
    bool row_valid_{};
    bool final_seen_{};
    bool sof_seen_{};
    bool spiff_active_{};
    bool marker_ff_pending_{};

    uint8_t marker_{};
    size_t segment_remaining_{};
    std::vector<byte> segment_buffer_;
};

jpegls_stream_decoder::jpegls_stream_decoder() : impl_{new impl{}}
{
}

jpegls_stream_decoder::~jpegls_stream_decoder()
{
    delete impl_;
}

jpegls_stream_decoder::jpegls_stream_decoder(jpegls_stream_decoder&& other) noexcept : impl_{other.impl_}
{
    other.impl_ = nullptr;
}

jpegls_stream_decoder& jpegls_stream_decoder::operator=(jpegls_stream_decoder&& other) noexcept
{
    if (this != &other)
    {
        delete impl_;
        impl_ = other.impl_;
        other.impl_ = nullptr;
    }
    return *this;
}

stream_decode_result jpegls_stream_decoder::push(const void* input, const size_t size, const bool final)
{
    return impl_->push(input, size, final);
}

const charls::frame_info& jpegls_stream_decoder::frame_info() const
{
    return impl_->frame_info();
}

std::pair<const byte*, size_t> jpegls_stream_decoder::row() const
{
    return impl_->row();
}

void jpegls_stream_decoder::reset() noexcept
{
    impl_->reset();
}

} // namespace charls
