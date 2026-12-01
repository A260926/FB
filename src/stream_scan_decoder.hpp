// SPDX-FileCopyrightText: © 2026 Team CharLS
// SPDX-License-Identifier: BSD-3-Clause

#pragma once

#include "charls/jpegls_error.hpp"

#include "constants.hpp"
#include "copy_from_line_buffer.hpp"
#include "golomb_lut.hpp"
#include "sample_traits.hpp"
#include "scan_codec.hpp"
#include "stream_bit_reader.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

namespace charls {

/// <summary>
/// Type erased base for the resumable per-row JPEG-LS scan decoder.
/// </summary>
class stream_scan_codec
{
public:
    enum class step_result
    {
        need_input,
        row_ready,
        scan_ended
    };

    virtual ~stream_scan_codec() = default;

    /// <summary>
    /// Continues decoding until one row is ready, the entropy coded scan data ends or more input is required.
    /// need_more_data conditions from the bit reader are translated to step_result::need_input; all other
    /// jpegls_error exceptions propagate.
    /// </summary>
    virtual step_result step(stream_bit_reader& bit_reader, stream_byte_source& byte_source) = 0;

    [[nodiscard]]
    virtual const std::byte* row_data() const noexcept = 0;

    [[nodiscard]]
    virtual size_t row_size_bytes() const noexcept = 0;

    [[nodiscard]]
    static std::unique_ptr<stream_scan_codec> create(const frame_info& frame, const jpegls_pc_parameters& preset,
                                                      const coding_parameters& parameters);
};

namespace detail {

template<typename SampleType>
[[nodiscard]]
SampleType& pixel_component_ref(SampleType& value, const size_t) noexcept
{
    return value;
}

template<typename SampleType>
[[nodiscard]]
SampleType& pixel_component_ref(pair<SampleType>& value, const size_t component) noexcept
{
    return component == 0 ? value.v1 : value.v2;
}

template<typename SampleType>
[[nodiscard]]
SampleType& pixel_component_ref(triplet<SampleType>& value, const size_t component) noexcept
{
    switch (component)
    {
    case 0:
        return value.v1;
    case 1:
        return value.v2;
    default:
        return value.v3;
    }
}

template<typename SampleType>
[[nodiscard]]
SampleType& pixel_component_ref(quad<SampleType>& value, const size_t component) noexcept
{
    switch (component)
    {
    case 0:
        return value.v1;
    case 1:
        return value.v2;
    case 2:
        return value.v3;
    default:
        return value.v4;
    }
}

template<typename PixelType>
void set_edge_pixels(PixelType* previous_line, PixelType* current_line, const uint32_t width) noexcept
{
    // Initialize edge pixels used for prediction.
    previous_line[width + 1] = previous_line[width];
    current_line[0] = previous_line[1];
}

} // namespace detail

/// <summary>
/// Resumable scan decoder, structured like scan_decoder_impl but with every decoding action split so a
/// need_more_data condition can be resumed without replaying any already decoded sample.
/// All persistent state is bounded by the row width, the component count and the sample bit depth; decoded rows
/// are not accumulated.
/// </summary>
template<typename Traits>
class stream_scan_decoder final : public stream_scan_codec
{
    using sample_traits_type = sample_traits_t<Traits>;
    using sample_type = typename sample_traits_type::sample_type;
    using pixel_type = typename Traits::pixel_type;

public:
    stream_scan_decoder(const frame_info& frame, const jpegls_pc_parameters& preset_coding_parameters,
                        const coding_parameters& parameters, const Traits& traits) :
        frame_info_{frame},
        parameters_{parameters},
        width_{frame.width},
        reset_threshold_{static_cast<uint8_t>(preset_coding_parameters.reset_value)},
        sample_traits_{make_sample_traits(traits)},
        plane_count_{parameters.interleave_mode == interleave_mode::line
                         ? static_cast<size_t>(frame.component_count)
                         : 1U},
        pixel_stride_{width_ + 2U},
        line_buffer_(plane_count_ * pixel_stride_ * 2U),
        row_buffer_(static_cast<size_t>(frame.width) * frame.component_count * sizeof(sample_type))
    {
        quantization_ = initialize_quantization_lut(sample_traits_, preset_coding_parameters.threshold1,
                                                    preset_coding_parameters.threshold2,
                                                    preset_coding_parameters.threshold3, quantization_lut_);
        initialize_parameters(sample_traits_.range);

        copy_from_line_buffer_ = copy_from_line_buffer<sample_type>::get_copy_function(
            parameters.interleave_mode, frame.component_count, parameters.transformation);
    }

    step_result step(stream_bit_reader& bit_reader, stream_byte_source& /*byte_source*/) override
    {
        bit_reader_ = &bit_reader;

        try
        {
            for (;;)
            {
                if (post_row_action_ == post_row_action::restart)
                {
                    process_restart_marker();
                    post_row_action_ = post_row_action::decode;
                }

                if (post_row_action_ == post_row_action::end)
                {
                    if (!bit_reader_->end_entropy_data())
                        return step_result::need_input;

                    return step_result::scan_ended;
                }

                decode_next_row();
                copy_line_buffer_to_row();
                ++line_;

                if (line_ == frame_info_.height)
                {
                    post_row_action_ = post_row_action::end;
                }
                else if (restart_interval_ != 0 && (line_ % restart_interval_) == 0)
                {
                    post_row_action_ = post_row_action::restart;
                }

                return step_result::row_ready;
            }
        }
        catch (const jpegls_error& error)
        {
            if (error.code() == jpegls_errc::need_more_data)
            {
                bit_reader_ = nullptr;
                return step_result::need_input;
            }

            throw;
        }
    }

    [[nodiscard]]
    const std::byte* row_data() const noexcept override
    {
        return row_buffer_.data();
    }

    [[nodiscard]]
    size_t row_size_bytes() const noexcept override
    {
        return row_buffer_.size();
    }

private:
    enum class post_row_action
    {
        decode,
        restart,
        end
    };

    enum class run_phase
    {
        none,
        prefix,
        remainder,
        interruption,
        finish
    };

    // A limited Golomb decoding action that can be suspended and resumed across push calls. Every phase only
    // consumes bits that are fully decoded, so a suspension never replays a prefix or updates a statistic twice.
    enum class golomb_phase
    {
        idle,
        unary,
        golomb_remainder,
        escape_remainder
    };

    // Self-contained resumable Golomb state. Regular samples and run-interruption samples are independent actions,
    // so each keeps its own state; a suspension in one must never be interpreted as a pending action in the other.
    struct golomb_state
    {
        golomb_phase phase{golomb_phase::idle};
        int32_t unary_count{};
        int32_t remainder_bits{};
    };

    void initialize_parameters(const int32_t range) noexcept
    {
        const regular_mode_context context_initial_value(range);
        for (auto& context : regular_mode_contexts_)
        {
            context = context_initial_value;
        }

        run_mode_contexts_[0] = run_mode_context(0, range);
        run_mode_contexts_[1] = run_mode_context(1, range);
        run_index_ = 0;
    }

    FORCE_INLINE int32_t quantize_gradient(const int32_t di) const noexcept
    {
        return *(quantization_ + di);
    }

    /// <summary>
    /// Resumes decoding a mapped (unsigned) Golomb error value.
    /// Returns true with the value when the code is complete; throws need_more_data when the window ends inside
    /// the code, leaving the phase ready to continue with the next push.
    /// </summary>
    bool resume_mapped_error_value(golomb_state& state, const int32_t k, const int32_t limit,
                                   const int32_t quantized_bits_per_pixel, int32_t& mapped_error_value)
    {
        if (state.phase == golomb_phase::idle)
        {
            // The lookup table only holds complete codes of up to 8 bits; consult it when a full byte is buffered.
            if (bit_reader_->valid_bits() >= 8)
            {
                if (const golomb_code_match code = golomb_lut[static_cast<size_t>(k)].get(peek_byte());
                    code.bit_count != 0)
                {
                    skip_bits(code.bit_count);
                    // The table stores the signed error value; convert back to the mapped value used below.
                    mapped_error_value = map_error_value(code.error_value);
                    return true;
                }
            }

            state.unary_count = 0;
            state.phase = golomb_phase::unary;
        }

        if (state.phase == golomb_phase::unary)
        {
            // Each leading zero is a fully completed bit; the terminating one bit ends the unary prefix.
            while (read_bit() == 0)
            {
                ++state.unary_count;
            }

            if (state.unary_count < limit - quantized_bits_per_pixel - 1)
            {
                if (k == 0)
                {
                    mapped_error_value = state.unary_count;
                    state.phase = golomb_phase::idle;
                    return true;
                }

                state.remainder_bits = k;
                state.phase = golomb_phase::golomb_remainder;
            }
            else
            {
                // Escape code: the mapped error value - 1 follows using quantized_bits_per_pixel bits.
                state.remainder_bits = quantized_bits_per_pixel;
                state.phase = golomb_phase::escape_remainder;
            }
        }

        // read_value is atomic: on need_more_data it consumes nothing, so the same remainder is re-read on resume.
        const int32_t remainder{read_value(state.remainder_bits)};

        if (state.phase == golomb_phase::golomb_remainder)
        {
            mapped_error_value = (state.unary_count << k) + remainder;
        }
        else
        {
            mapped_error_value = remainder + 1;
        }

        state.phase = golomb_phase::idle;
        return true;
    }

    FORCE_INLINE sample_type decode_regular(const int32_t qs, const int32_t predicted)
    {
        const int32_t sign{bit_wise_sign(qs)};
        regular_mode_context& context{regular_mode_contexts_[apply_sign_for_index(qs, sign)]};

        // Everything up to the resumable Golomb action is deterministic and side effect free, so re-entering this
        // function after a suspension reproduces identical values without touching the statistics.
        const int32_t corrected_prediction{sample_traits_.correct_prediction(predicted + apply_sign(context.c(), sign))};
        const int32_t k{context.compute_golomb_coding_parameter()};

        int32_t mapped_error_value;
        resume_mapped_error_value(regular_golomb_, k, sample_traits_.limit,
                                  sample_traits_.quantized_bits_per_sample, mapped_error_value);

        int32_t error_value{unmap_error_value(mapped_error_value)};
        if (UNLIKELY(std::abs(error_value) > 65535))
            impl::throw_jpegls_error(jpegls_errc::invalid_data);

        if (k == 0)
        {
            error_value = error_value ^ context.get_error_correction(sample_traits_.near_lossless);
        }

        // Reached only once per sample, after the complete code word has been decoded.
        context.update_variables_and_bias(error_value, sample_traits_.near_lossless, reset_threshold_);
        error_value = apply_sign(error_value, sign);
        return sample_traits_.compute_reconstructed_sample(corrected_prediction, error_value);
    }

    [[nodiscard]]
    int32_t decode_run_interruption_error(run_mode_context& context)
    {
        const int32_t k{context.compute_golomb_coding_parameter_checked()};

        int32_t e_mapped_error_value;
        resume_mapped_error_value(run_golomb_, k, sample_traits_.limit - j[run_index_] - 1,
                                  sample_traits_.quantized_bits_per_sample, e_mapped_error_value);

        const int32_t error_value{context.compute_error_value(e_mapped_error_value + context.run_interruption_type(), k)};
        context.update_variables(error_value, e_mapped_error_value, reset_threshold_);
        return error_value;
    }

    [[nodiscard]]
    sample_type decode_run_interruption_pixel(const int32_t ra, const int32_t rb)
    {
        if (std::abs(ra - rb) <= sample_traits_.near_lossless)
        {
            const int32_t error_value{decode_run_interruption_error(run_mode_contexts_[1])};
            return static_cast<sample_type>(sample_traits_.compute_reconstructed_sample(ra, error_value));
        }

        const int32_t error_value{decode_run_interruption_error(run_mode_contexts_[0])};
        return static_cast<sample_type>(sample_traits_.compute_reconstructed_sample(rb, error_value * sign(rb - ra)));
    }

    [[nodiscard]]
    sample_type decode_run_interruption_component(const int32_t ra, const int32_t rb)
    {
        const int32_t error_value{decode_run_interruption_error(run_mode_contexts_[0])};
        return sample_traits_.compute_reconstructed_sample(rb, error_value * sign(rb - ra));
    }

    // -- bit reader forwarding --

    FORCE_INLINE uintptr_t read_bit()
    {
        return bit_reader_->read_bit();
    }

    FORCE_INLINE void skip_bits(const int32_t bit_count) noexcept
    {
        bit_reader_->skip_bits(bit_count);
    }

    FORCE_INLINE int32_t read_value(const int32_t bit_count)
    {
        return bit_reader_->read_value(bit_count);
    }

    FORCE_INLINE size_t peek_byte()
    {
        return bit_reader_->peek_byte();
    }

    // -- row level state machine --

    void decode_next_row()
    {
        if (component_ == 0 && sample_index_ == 0)
        {
            start_row();
        }

        while (component_ < plane_count_)
        {
            // On a fresh component load its persisted run index. When resuming the same component after a
            // suspension, sample_index_ is already past the start: keep the in-flight run_index_, otherwise the
            // line-start value persisted below would roll back every increment made before the suspension.
            if (sample_index_ == 0)
            {
                run_index_ = run_index_storage_[component_];
            }

            pixel_type* plane_previous{previous_base_ + component_ * pixel_stride_};
            pixel_type* plane_current{current_base_ + component_ * pixel_stride_};

            if (sample_index_ == 0)
            {
                detail::set_edge_pixels(plane_previous, plane_current, width_);
                sample_index_ = 1;
            }

            decode_line(plane_previous, plane_current);

            run_index_storage_[component_] = run_index_;
            ++component_;
            sample_index_ = 0;
            sub_sample_ = 0;
        }

        component_ = 0;
        sample_index_ = 0;
        sub_sample_ = 0;
    }

    void start_row()
    {
        auto* base{line_buffer_.data()};
        previous_base_ = base;
        current_base_ = base + plane_count_ * pixel_stride_;
        if ((line_ & 1U) == 1U)
        {
            std::swap(previous_base_, current_base_);
        }
    }

    void copy_line_buffer_to_row()
    {
        copy_from_line_buffer_(current_base_ + 1, row_buffer_.data(), width_);
    }

    void decode_line(pixel_type* previous_line, pixel_type* current_line)
    {
        if constexpr (std::is_same_v<pixel_type, sample_type>)
        {
            decode_sample_line(previous_line, current_line);
        }
        else if constexpr (std::is_same_v<pixel_type, pair<sample_type>>)
        {
            decode_pair_line(previous_line, current_line);
        }
        else if constexpr (std::is_same_v<pixel_type, triplet<sample_type>>)
        {
            decode_triplet_line(previous_line, current_line);
        }
        else
        {
            static_assert(std::is_same_v<pixel_type, quad<sample_type>>);
            decode_quad_line(previous_line, current_line);
        }
    }

    FORCE_INLINE void decode_sample_line(pixel_type* previous_line, pixel_type* current_line)
    {
        // Neighbours are addressed directly by sample index, so re-entering this loop at the same sample after a
        // suspension recomputes identical ra/rb/rc/rd without any rolling state being advanced twice.
        while (sample_index_ <= width_)
        {
            const uint32_t index{sample_index_};
            const int32_t ra{current_line[index - 1]};
            const int32_t rb{previous_line[index]};
            const int32_t rc{previous_line[index - 1]};
            const int32_t rd{previous_line[index + 1]};

            if (const int32_t qs{compute_context_id(quantize_gradient(rd - rb), quantize_gradient(rb - rc),
                                                     quantize_gradient(rc - ra))};
                qs != 0)
            {
                current_line[index] = decode_regular(qs, compute_predicted_value(ra, rb, rc));
                ++sample_index_;
            }
            else
            {
                sample_index_ += decode_run_mode(previous_line, current_line, index);
            }
        }
    }

    void decode_pair_line(pixel_type* previous_line, pixel_type* current_line)
    {
        while (sample_index_ <= width_)
        {
            const pair<sample_type> ra{current_line[sample_index_ - 1]};
            const pair<sample_type> rc{previous_line[sample_index_ - 1]};
            const pair<sample_type> rb{previous_line[sample_index_]};
            const pair<sample_type> rd{previous_line[sample_index_ + 1]};

            const int32_t qs1{compute_context_id(quantize_gradient(rd.v1 - rb.v1), quantize_gradient(rb.v1 - rc.v1),
                                                  quantize_gradient(rc.v1 - ra.v1))};
            const int32_t qs2{compute_context_id(quantize_gradient(rd.v2 - rb.v2), quantize_gradient(rb.v2 - rc.v2),
                                                  quantize_gradient(rc.v2 - ra.v2))};

            if (qs1 == 0 && qs2 == 0)
            {
                sample_index_ += decode_run_mode(previous_line, current_line, sample_index_);
            }
            else
            {
                if (sub_sample_ == 0)
                {
                    partial_[0] = decode_regular(qs1, compute_predicted_value(ra.v1, rb.v1, rc.v1));
                    sub_sample_ = 1;
                }
                partial_[1] = decode_regular(qs2, compute_predicted_value(ra.v2, rb.v2, rc.v2));
                current_line[sample_index_] = {static_cast<sample_type>(partial_[0]),
                                                static_cast<sample_type>(partial_[1])};
                sub_sample_ = 0;
                ++sample_index_;
            }
        }
    }

    void decode_triplet_line(pixel_type* previous_line, pixel_type* current_line)
    {
        while (sample_index_ <= width_)
        {
            const triplet<sample_type> ra{current_line[sample_index_ - 1]};
            const triplet<sample_type> rc{previous_line[sample_index_ - 1]};
            const triplet<sample_type> rb{previous_line[sample_index_]};
            const triplet<sample_type> rd{previous_line[sample_index_ + 1]};

            const int32_t qs1{compute_context_id(quantize_gradient(rd.v1 - rb.v1), quantize_gradient(rb.v1 - rc.v1),
                                                  quantize_gradient(rc.v1 - ra.v1))};
            const int32_t qs2{compute_context_id(quantize_gradient(rd.v2 - rb.v2), quantize_gradient(rb.v2 - rc.v2),
                                                  quantize_gradient(rc.v2 - ra.v2))};
            const int32_t qs3{compute_context_id(quantize_gradient(rd.v3 - rb.v3), quantize_gradient(rb.v3 - rc.v3),
                                                  quantize_gradient(rc.v3 - ra.v3))};

            if (qs1 == 0 && qs2 == 0 && qs3 == 0)
            {
                sample_index_ += decode_run_mode(previous_line, current_line, sample_index_);
            }
            else
            {
                decode_compound_regular<3>(
                    current_line,
                    {qs1, qs2, qs3},
                    {compute_predicted_value(ra.v1, rb.v1, rc.v1), compute_predicted_value(ra.v2, rb.v2, rc.v2),
                     compute_predicted_value(ra.v3, rb.v3, rc.v3)});
            }
        }
    }

    void decode_quad_line(pixel_type* previous_line, pixel_type* current_line)
    {
        while (sample_index_ <= width_)
        {
            const quad<sample_type> ra{current_line[sample_index_ - 1]};
            const quad<sample_type> rc{previous_line[sample_index_ - 1]};
            const quad<sample_type> rb{previous_line[sample_index_]};
            const quad<sample_type> rd{previous_line[sample_index_ + 1]};

            const int32_t qs1{compute_context_id(quantize_gradient(rd.v1 - rb.v1), quantize_gradient(rb.v1 - rc.v1),
                                                  quantize_gradient(rc.v1 - ra.v1))};
            const int32_t qs2{compute_context_id(quantize_gradient(rd.v2 - rb.v2), quantize_gradient(rb.v2 - rc.v2),
                                                  quantize_gradient(rc.v2 - ra.v2))};
            const int32_t qs3{compute_context_id(quantize_gradient(rd.v3 - rb.v3), quantize_gradient(rb.v3 - rc.v3),
                                                  quantize_gradient(rc.v3 - ra.v3))};
            const int32_t qs4{compute_context_id(quantize_gradient(rd.v4 - rb.v4), quantize_gradient(rb.v4 - rc.v4),
                                                  quantize_gradient(rc.v4 - ra.v4))};

            if (qs1 == 0 && qs2 == 0 && qs3 == 0 && qs4 == 0)
            {
                sample_index_ += decode_run_mode(previous_line, current_line, sample_index_);
            }
            else
            {
                decode_compound_regular<4>(
                    current_line,
                    {qs1, qs2, qs3, qs4},
                    {compute_predicted_value(ra.v1, rb.v1, rc.v1), compute_predicted_value(ra.v2, rb.v2, rc.v2),
                     compute_predicted_value(ra.v3, rb.v3, rc.v3), compute_predicted_value(ra.v4, rb.v4, rc.v4)});
            }
        }
    }

    template<size_t ComponentCount>
    void decode_compound_regular(pixel_type* current_line, const std::array<int32_t, ComponentCount>& contexts,
                                 const std::array<int32_t, ComponentCount>& predictions)
    {
        for (size_t component{sub_sample_}; component < ComponentCount; ++component)
        {
            partial_[component] = decode_regular(contexts[component], predictions[component]);
            sub_sample_ = static_cast<uint32_t>(component + 1U);
        }

        for (size_t component{}; component < ComponentCount; ++component)
        {
            detail::pixel_component_ref(current_line[sample_index_], component) =
                static_cast<sample_type>(partial_[component]);
        }

        sub_sample_ = 0;
        ++sample_index_;
    }

    // -- resumable run mode --

    size_t decode_run_mode(pixel_type* previous_line, pixel_type* current_line, const size_t start_index)
    {
        const size_t pixel_count{width_ - (start_index - 1U)};

        if (run_phase_ == run_phase::none)
        {
            run_ra_ = current_line[start_index - 1];
            run_pixel_count_ = pixel_count;
            run_length_ = 0;
            run_phase_ = run_phase::prefix;
        }

        for (;;)
        {
            switch (run_phase_)
            {
            case run_phase::prefix:
            {
                const uintptr_t run_bit = read_bit();
                if (!run_bit)
                {
                    run_phase_ = j[run_index_] > 0 ? run_phase::remainder : run_phase::finish;
                    break;
                }

                {
                    const size_t full_count{size_t{1} << j[run_index_]};
                    const size_t count{std::min(full_count, run_pixel_count_ - run_length_)};
                    run_length_ += count;
                    if (count == full_count)
                    {
                        increment_run_index();
                    }

                    if (run_length_ == run_pixel_count_)
                    {
                        run_phase_ = run_phase::finish;
                    }
                }
                break;
            }

            case run_phase::remainder:
                run_length_ += read_value(j[run_index_]);
                run_phase_ = run_phase::finish;
                break;

            case run_phase::interruption:
                return finish_run_interruption(previous_line, current_line, start_index);

            case run_phase::finish:
                if (UNLIKELY(run_length_ > run_pixel_count_))
                    impl::throw_jpegls_error(jpegls_errc::invalid_data);

                // The run covers start_index .. start_index + run_length - 1; the ra sample at start_index - 1 was
                // already decoded and is not part of the run length.
                for (size_t i{}; i != run_length_; ++i)
                {
                    current_line[start_index + i] = run_ra_;
                }

                run_end_index_ = static_cast<uint32_t>(start_index + run_length_);
                if (run_end_index_ - 1U == width_)
                {
                    run_phase_ = run_phase::none;
                    return run_length_;
                }

                run_phase_ = run_phase::interruption;
                return finish_run_interruption(previous_line, current_line, start_index);

            case run_phase::none:
                unreachable();
            }
        }
    }

    size_t finish_run_interruption(pixel_type* previous_line, pixel_type* current_line, const size_t start_index)
    {
        pixel_type rb{previous_line[run_end_index_]};

        if constexpr (std::is_same_v<pixel_type, sample_type>)
        {
            current_line[run_end_index_] = decode_run_interruption_pixel(run_ra_, rb);
        }
        else
        {
            constexpr size_t component_count{sizeof(pixel_type) / sizeof(sample_type)};
            for (size_t component{sub_sample_}; component < component_count; ++component)
            {
                detail::pixel_component_ref(current_line[run_end_index_], component) =
                    decode_run_interruption_component(detail::pixel_component_ref(run_ra_, component),
                                                       detail::pixel_component_ref(rb, component));
                sub_sample_ = static_cast<uint32_t>(component + 1U);
            }
        }

        sub_sample_ = 0;
        decrement_run_index();
        run_phase_ = run_phase::none;
        return run_end_index_ - start_index + 1U;
    }

    void increment_run_index() noexcept
    {
        if (run_index_ < 31U)
        {
            ++run_index_;
        }
    }

    void decrement_run_index() noexcept
    {
        if (run_index_ > 0)
        {
            --run_index_;
        }
    }

    // -- restart handling --

    void process_restart_marker()
    {
        bit_reader_->read_restart_marker(jpeg_restart_marker_base + restart_interval_counter_);
        restart_interval_counter_ = (restart_interval_counter_ + 1U) % jpeg_restart_marker_range;

        // After a restart marker it is required to reset the decoder.
        std::fill(run_index_storage_.begin(), run_index_storage_.end(), 0U);
        std::fill(line_buffer_.begin(), line_buffer_.end(), pixel_type{});
        initialize_parameters(sample_traits_.range);
    }

    frame_info frame_info_;
    coding_parameters parameters_;
    uint32_t width_;
    int32_t reset_threshold_{};
    sample_traits_type sample_traits_;
    size_t plane_count_;
    uint32_t pixel_stride_;
    copy_from_line_buffer_fn copy_from_line_buffer_{};

    std::array<regular_mode_context, 365> regular_mode_contexts_{};
    std::array<run_mode_context, 2> run_mode_contexts_{};
    const int8_t* quantization_{};
    std::vector<int8_t> quantization_lut_;

    std::vector<pixel_type> line_buffer_;
    std::vector<std::byte> row_buffer_;
    pixel_type* previous_base_{};
    pixel_type* current_base_{};

    uint32_t line_{};
    uint32_t component_{};
    uint32_t sample_index_{};
    uint32_t sub_sample_{};
    std::array<uint32_t, maximum_component_count_in_scan> run_index_storage_{};
    uint32_t run_index_{};
    uint32_t restart_interval_{parameters_.restart_interval};
    uint32_t restart_interval_counter_{};
    post_row_action post_row_action_{post_row_action::decode};

    run_phase run_phase_{run_phase::none};
    size_t run_length_{};
    size_t run_pixel_count_{};
    uint32_t run_end_index_{};
    pixel_type run_ra_{};
    std::array<int32_t, maximum_component_count_in_scan> partial_{};

    golomb_state regular_golomb_{};
    golomb_state run_golomb_{};

    stream_bit_reader* bit_reader_{};
};

} // namespace charls
