// SPDX-FileCopyrightText: © 2026 Team CharLS
// SPDX-License-Identifier: BSD-3-Clause

#include "pch.hpp" // IWYU pragma: keep

#include "charls/jpegls_stream_decoder.hpp"

#include "stream_decoder_debug.hpp"

#include "coding_parameters.hpp"
#include "constants.hpp"
#include "default_traits.hpp"
#include "golomb_lut.hpp"
#include "jpeg_marker_code.hpp"
#include "jpegls_algorithm.hpp"
#include "jpegls_preset_coding_parameters.hpp"
#include "jpegls_preset_parameters_type.hpp"
#include "lossless_traits.hpp"
#include "regular_mode_context.hpp"
#include "run_mode_context.hpp"
#include "scan_codec.hpp"
#include "util.hpp"

#include <algorithm>
#include <array>
#include <cstring>
#include <type_traits>

namespace charls {

using impl::throw_jpegls_error;
using std::byte;

namespace {

constexpr int32_t kCacheBits{static_cast<int32_t>(sizeof(size_t) * 8)};
constexpr int32_t kMaxReadableCacheBits{kCacheBits - 8};

// Resumable bit/byte reader backed by a small persistent byte queue.
//
// Each push interval is copied into the queue (so the caller may overwrite or release its
// buffer as soon as push returns). Bytes already consumed by the bit/raw readers are removed
// after every push; the queue therefore only holds the in-flight suffix of the latest chunk
// plus at most a partially read marker/coding action. The JPEG-LS bit cache
// (read_cache/valid_bits) is persistent across push calls and holds all bits copied out of
// consumed bytes.
class stream_bit_reader final
{
public:
    void append(const byte* data, const size_t size)
    {
        if (size != 0)
            queue_.insert(queue_.end(), data, data + size);
    }

    // Removes the already consumed prefix of the queue.
    void compact()
    {
        if (qpos_ != 0)
        {
            queue_.erase(queue_.begin(), queue_.begin() + static_cast<std::ptrdiff_t>(qpos_));
            qpos_ = 0;
        }
    }

    void set_final(const bool final_stream) noexcept
    {
        final_ = final_stream;
    }

    [[nodiscard]] bool is_final() const noexcept
    {
        return final_;
    }

    [[nodiscard]] size_t buffered_remaining() const noexcept
    {
        return queue_.size() - qpos_;
    }

    [[nodiscard]] uint8_t peek_raw() const noexcept
    {
        return std::to_integer<uint8_t>(queue_[qpos_]);
    }

    void advance_raw(const size_t count) noexcept
    {
        qpos_ += count;
    }

    // Reads one raw byte (marker/segment parsing). Returns false when the queue is exhausted
    // and more input may arrive. At end-of-stream this is a truncation error.
    [[nodiscard]] bool read_raw_byte(uint8_t& value)
    {
        if (qpos_ >= queue_.size())
        {
            if (final_)
                throw_jpegls_error(jpegls_errc::need_more_data);
            return false;
        }

        value = std::to_integer<uint8_t>(queue_[qpos_]);
        ++qpos_;
        return true;
    }

    void skip_bits(const int32_t bit_count) noexcept
    {
        valid_bits -= bit_count;
        read_cache = read_cache << bit_count;
    }

    [[nodiscard]] int32_t take_bits(const int32_t bit_count) noexcept
    {
        const auto result{static_cast<int32_t>(read_cache >> (kCacheBits - bit_count))};
        skip_bits(bit_count);
        return result;
    }

    [[nodiscard]] bool read_bit(bool& bit)
    {
        if (!ensure_bits(1))
            return false;

        bit = (read_cache >> (kCacheBits - 1)) != 0;
        skip_bits(1);
        return true;
    }

    [[nodiscard]] bool read_value(const int32_t bit_count, int32_t& value)
    {
        ASSERT(0 < bit_count && bit_count < 32);
        if (!ensure_bits(bit_count))
            return false;

        value = take_bits(bit_count);
        return true;
    }

    [[nodiscard]] bool peek_top_byte(uint8_t& value)
    {
        // Mirrors scan_decoder::peek_byte: fill best-effort and return the top cache byte.
        if (valid_bits < 8)
            fill_cache();

        if (valid_bits >= 8)
        {
            value = static_cast<uint8_t>(read_cache >> kMaxReadableCacheBits);
            return true;
        }

        // Fewer than 8 cached bits. At a definite marker the remaining bits are the tail of the
        // final code (the Golomb LUT matches a prefix code within them), so return the partial
        // top byte like the whole-frame decoder. Otherwise the missing bits are in a later chunk:
        // suspend and retry once more input arrives.
        if (marker_stop_ && valid_bits > 0)
        {
            value = static_cast<uint8_t>(read_cache >> kMaxReadableCacheBits);
            return true;
        }

        return false;
    }

    // Fills the cache with the same byte-at-a-time JPEG-LS rules as
    // scan_decoder::fill_read_cache (the optimistic fast path is an equivalent optimization).
    // The return value is intentionally ignored by callers, which re-inspect valid_bits; a
    // false result means the queue was temporarily exhausted.
    bool fill_cache()
    {
        marker_stop_ = false;
        for (;;)
        {
            const load_result result{load_one_byte()};
            if (result == load_result::need_input)
                return false;

            if (result == load_result::marker_stop)
                return true;

            if (valid_bits >= kMaxReadableCacheBits)
                return true;
        }
    }

    // Ensures at least bit_count valid bits are present.
    [[nodiscard]] bool ensure_bits(const int32_t bit_count)
    {
        if (valid_bits >= bit_count)
            return true;

        fill_cache();

        if (valid_bits >= bit_count)
            return true;

        // The cache cannot satisfy the request. A definite marker with too few cached bits
        // means the coding action runs into a marker (malformed stream); otherwise the queue is
        // temporarily empty (or an FF awaits its follower) and the caller must supply more input.
        if (marker_stop_)
            throw_jpegls_error(jpegls_errc::invalid_data);

        if (final_)
            throw_jpegls_error(jpegls_errc::need_more_data);

        return false;
    }

    // Cache state used by the restart/end checks that mirror scan_decoder.
    size_t read_cache{};
    int32_t valid_bits{};
    uint64_t* bytes_counter{};

private:
    enum class load_result
    {
        filled,
        need_input,
        marker_stop
    };

    [[nodiscard]] load_result load_one_byte()
    {
        if (qpos_ >= queue_.size())
            return load_result::need_input;

        const auto new_byte_value{std::to_integer<size_t>(queue_[qpos_])};

        // JPEG-LS bit stream rule: if FF is followed by a byte with the high bit set it is a
        // marker start. When FF is the last queued byte the discrimination needs the next chunk;
        // leave the FF in the queue and suspend.
        if (new_byte_value == std::to_integer<size_t>(jpeg_marker_start_byte))
        {
            if (qpos_ == queue_.size() - 1)
            {
                if (final_)
                {
                    marker_stop_ = true;
                    return load_result::marker_stop;
                }
                // Ambiguous FF at the chunk boundary: wait for the follower byte.
                marker_stop_ = false;
                return load_result::need_input;
            }

            if ((queue_[qpos_ + 1] & byte{0x80}) != byte{})
            {
                marker_stop_ = true;
                return load_result::marker_stop;
            }
        }

        read_cache |= new_byte_value << (kMaxReadableCacheBits - valid_bits);
        valid_bits += 8;
        ++qpos_;
        marker_stop_ = false;
        if (bytes_counter)
            ++*bytes_counter;

        if (new_byte_value == std::to_integer<size_t>(jpeg_marker_start_byte))
        {
            // The next bit after an 0xFF data byte is the stuffed zero bit, compensate.
            --valid_bits;
        }

        return load_result::filled;
    }

    std::vector<byte> queue_;
    size_t qpos_{};
    bool final_{};
    bool marker_stop_{};
};

enum class step_result
{
    progress,
    need_input,
    row_ready,
    scan_complete
};

class stream_row_decoder_base
{
public:
    virtual ~stream_row_decoder_base() = default;
    virtual step_result step(stream_bit_reader& reader) = 0;
    [[nodiscard]] virtual std::pair<const byte*, size_t> row_bytes() const = 0;
};

// Resumable one-row JPEG-LS decoder. The template parameters are the same trait types used by
// make_scan_codec, so the numerical rules are identical to the whole-frame decoder.
template<typename Traits>
class stream_row_decoder final : public stream_row_decoder_base
{
    using sample_type = typename Traits::sample_type;
    using pixel_type = typename Traits::pixel_type;

    static constexpr bool compound_pixels{!std::is_same_v<pixel_type, sample_type>};

    enum class pc
    {
        row_begin,
        scalar_eval,
        comp_eval,
        reg_start,
        reg_peek,
        g_unary_slow,
        g_branch,
        g_remainder,
        g_escape,
        g_unmap,
        reg_update,
        scalar_component_done,
        run_bit,
        run_remainder,
        run_rem_read,
        run_validate,
        run_fill,
        intr_start,
        intr_update,
        comp_reg_start,
        comp_intr_start,
        row_gather,
        row_post,
        rst_ff,
        rst_fill,
        rst_check
    };

    enum class golomb_action
    {
        regular,
        run_interruption
    };

public:
    stream_row_decoder(const charls::frame_info& frame, const jpegls_pc_parameters& pc_parameters,
                       const coding_parameters& parameters, const Traits& traits,
                       streaming_debug::stream_decoder_stats& debug_stats) :
        frame_{frame},
        parameters_{parameters},
        traits_{traits},
        t1_{pc_parameters.threshold1},
        t2_{pc_parameters.threshold2},
        t3_{pc_parameters.threshold3},
        width_{frame.width},
        reset_threshold_{static_cast<int32_t>(pc_parameters.reset_value)},
        restart_interval_{parameters.restart_interval == 0 ? frame.height : parameters.restart_interval},
        planes_{parameters.interleave_mode == interleave_mode::line ? static_cast<size_t>(frame.component_count) : 1U},
        component_count_{static_cast<int>(frame.component_count)},
        dbg_{debug_stats}
    {
        quantization_ = initialize_quantization_lut(traits_, t1_, t2_, t3_, quantization_lut_);
        initialize_contexts(traits_.range);

        const size_t stride{static_cast<size_t>(width_) + 2U};
        line_stride_ = stride;
        line_buffer_.assign(size_t{2} * planes_ * stride, pixel_type{});
        row_output_.assign(static_cast<size_t>(width_) * static_cast<size_t>(component_count_), sample_type{});
    }

    [[nodiscard]] std::pair<const byte*, size_t> row_bytes() const override
    {
        return {reinterpret_cast<const byte*>(row_output_.data()), row_output_.size() * sizeof(sample_type)};
    }

    [[nodiscard]] step_result step(stream_bit_reader& reader) override
    {
        reader_ = &reader;

        for (;;)
        {
            switch (pc_)
            {
            case pc::row_begin:
                begin_row();
                break;

            case pc::scalar_eval:
                scalar_eval();
                break;

            case pc::comp_eval:
                comp_eval();
                break;

            case pc::reg_start:
                reg_start();
                break;

            case pc::comp_reg_start:
                comp_reg_start();
                break;

            case pc::reg_peek:
                if (!reg_peek())
                    return step_result::need_input;
                break;

            case pc::g_unary_slow:
                if (!g_unary_slow())
                    return step_result::need_input;
                break;

            case pc::g_branch:
                g_branch();
                break;

            case pc::g_remainder:
                if (!g_remainder())
                    return step_result::need_input;
                break;

            case pc::g_escape:
                if (!g_escape())
                    return step_result::need_input;
                break;

            case pc::g_unmap:
                g_unmap();
                break;

            case pc::reg_update:
                reg_update();
                break;

            case pc::scalar_component_done:
                scalar_component_done();
                break;

            case pc::run_bit:
                if (!run_bit())
                    return step_result::need_input;
                break;

            case pc::run_remainder:
                run_remainder();
                break;

            case pc::run_rem_read:
                if (!run_rem_read())
                    return step_result::need_input;
                break;

            case pc::run_validate:
                run_validate();
                break;

            case pc::run_fill:
                run_fill();
                break;

            case pc::intr_start:
                intr_start();
                break;

            case pc::intr_update:
                intr_update();
                break;

            case pc::comp_intr_start:
                comp_intr_start();
                break;

            case pc::row_gather:
                gather_row();
                return step_result::row_ready;

            case pc::row_post:
                return row_post();

            case pc::rst_ff:
                if (!rst_ff())
                    return step_result::need_input;
                break;

            case pc::rst_fill:
                if (!rst_fill())
                    return step_result::need_input;
                break;

            case pc::rst_check:
                rst_check();
                break;
            }
        }
    }

private:
    void initialize_contexts(const int32_t range)
    {
        const regular_mode_context initial{range};
        for (auto& context : regular_contexts_)
            context = initial;

        run_contexts_[0] = run_mode_context(0, range);
        run_contexts_[1] = run_mode_context(1, range);
        run_indices_.fill(0);
    }

    [[nodiscard]] FORCE_INLINE int32_t quantize_gradient(const int32_t di) const noexcept
    {
        return *(quantization_ + di);
    }

    [[nodiscard]] int32_t context_id(const int32_t d1, const int32_t d2, const int32_t d3) const noexcept
    {
        return compute_context_id(quantize_gradient(d1), quantize_gradient(d2), quantize_gradient(d3));
    }

    [[nodiscard]] pixel_type* plane(const size_t base, const size_t component) noexcept
    {
        return line_buffer_.data() + base + component * line_stride_;
    }

    [[nodiscard]] const pixel_type* plane(const size_t base, const size_t component) const noexcept
    {
        return line_buffer_.data() + base + component * line_stride_;
    }

    void begin_row()
    {
        ++dbg_.row_starts;

        prev_base_ = 0;
        cur_base_ = planes_ * line_stride_;
        if ((row_index_ & 1U) == 1U)
            std::swap(prev_base_, cur_base_);

        comp_ = 0;
        x_ = 1;

        setup_plane_edges_and_predictors();

        pc_ = compound_pixels ? pc::comp_eval : pc::scalar_eval;
    }

    void setup_plane_edges_and_predictors()
    {
        if constexpr (compound_pixels)
        {
            // Sample-interleaved mode: one plane of compound pixels.
            auto* previous{plane(prev_base_, 0)};
            auto* current{plane(cur_base_, 0)};
            previous[width_ + 1] = previous[width_];
            current[0] = previous[1];
        }
        else
        {
            auto* previous{plane(prev_base_, static_cast<size_t>(comp_))};
            auto* current{plane(cur_base_, static_cast<size_t>(comp_))};
            previous[width_ + 1] = previous[width_];
            current[0] = previous[1];

            rb_ = static_cast<int32_t>(previous[0]);
            rd_ = static_cast<int32_t>(previous[1]);
        }
    }

    void scalar_eval()
    {
        if constexpr (!compound_pixels)
        {
        const auto* previous{plane(prev_base_, static_cast<size_t>(comp_))};
        auto* current{plane(cur_base_, static_cast<size_t>(comp_))};

        const int32_t ra{static_cast<int32_t>(current[x_ - 1])};
        const int32_t rc{rb_};
        rb_ = rd_;
        rd_ = static_cast<int32_t>(previous[x_ + 1]);

        const int32_t qs{context_id(rd_ - rb_, rb_ - rc, rc - ra)};
        reg_pred_ = compute_predicted_value(ra, rb_, rc);
        reg_qs_ = qs;
        reg_comp_k_ = -1; // scalar target

        if (qs != 0)
        {
            pc_ = pc::reg_start;
        }
        else
        {
            start_run(current[x_ - 1], width_ - (x_ - 1));
        }
        } // if constexpr (!compound_pixels)
    }

    void comp_eval()
    {
        const auto* previous{plane(prev_base_, 0)};
        auto* current{plane(cur_base_, 0)};

        const auto ra{current[x_ - 1]};
        const auto rc{previous[x_ - 1]};
        const auto rb{previous[x_]};
        const auto rd{previous[x_ + 1]};

        for (int k{}; k < component_count_; ++k)
        {
            const int32_t d1{sample_at(rd, k) - sample_at(rb, k)};
            const int32_t d2{sample_at(rb, k) - sample_at(rc, k)};
            const int32_t d3{sample_at(rc, k) - sample_at(ra, k)};
            cqs_[k] = context_id(d1, d2, d3);
            cpred_[k] = compute_predicted_value(sample_at(ra, k), sample_at(rb, k), sample_at(rc, k));
        }

        if (all_contexts_zero())
        {
            start_run(current[x_ - 1], width_ - (x_ - 1));
        }
        else
        {
            comp_reg_k_ = 0;
            pc_ = pc::comp_reg_start;
        }
    }

    [[nodiscard]] static int32_t sample_at(const pixel_type& pixel, const int component) noexcept
    {
        if constexpr (std::is_same_v<pixel_type, pair<sample_type>>)
            return component == 0 ? pixel.v1 : pixel.v2;
        else if constexpr (std::is_same_v<pixel_type, triplet<sample_type>>)
        {
            switch (component)
            {
            case 0: return pixel.v1;
            case 1: return pixel.v2;
            default: return pixel.v3;
            }
        }
        else if constexpr (std::is_same_v<pixel_type, quad<sample_type>>)
        {
            switch (component)
            {
            case 0: return pixel.v1;
            case 1: return pixel.v2;
            case 2: return pixel.v3;
            default: return pixel.v4;
            }
        }
        else
        {
            static_assert(std::is_same_v<pixel_type, sample_type>);
            return static_cast<int32_t>(pixel);
        }
    }

    [[nodiscard]] static sample_type& sample_ref(pixel_type& pixel, const int component) noexcept
    {
        if constexpr (std::is_same_v<pixel_type, pair<sample_type>>)
            return component == 0 ? pixel.v1 : pixel.v2;
        else if constexpr (std::is_same_v<pixel_type, triplet<sample_type>>)
        {
            switch (component)
            {
            case 0: return pixel.v1;
            case 1: return pixel.v2;
            default: return pixel.v3;
            }
        }
        else if constexpr (std::is_same_v<pixel_type, quad<sample_type>>)
        {
            switch (component)
            {
            case 0: return pixel.v1;
            case 1: return pixel.v2;
            case 2: return pixel.v3;
            default: return pixel.v4;
            }
        }
        else
        {
            static_assert(std::is_same_v<pixel_type, sample_type>);
            return pixel;
        }
    }

    [[nodiscard]] bool all_contexts_zero() const noexcept
    {
        for (int k{}; k < component_count_; ++k)
        {
            if (cqs_[k] != 0)
                return false;
        }
        return true;
    }

    void comp_reg_start()
    {
        reg_qs_ = cqs_[comp_reg_k_];
        reg_pred_ = cpred_[comp_reg_k_];
        reg_comp_k_ = comp_reg_k_;
        pc_ = pc::reg_start;
    }

    void reg_start()
    {
        const int32_t sign{bit_wise_sign(reg_qs_)};
        reg_sign_ = sign;
        reg_ctx_index_ = apply_sign_for_index(reg_qs_, sign);

        regular_mode_context& context{regular_contexts_[reg_ctx_index_]};
        reg_corrected_ =
            traits_.correct_prediction(reg_pred_ + apply_sign(context.c(), reg_sign_));

        gk_ = context.compute_golomb_coding_parameter();
        g_action_ = golomb_action::regular;
        glimit_ = traits_.limit;
        gqbpp_ = traits_.quantized_bits_per_sample;

        pc_ = pc::reg_peek;
    }

    [[nodiscard]] bool reg_peek()
    {
        uint8_t top_byte{};
        if (!reader_->peek_top_byte(top_byte))
            return false;

        const golomb_code_match code{golomb_lut[static_cast<size_t>(gk_)].get(static_cast<size_t>(top_byte))};
        if (code.bit_count != 0)
        {
            reader_->skip_bits(code.bit_count);
            gerror_ = code.error_value;
            pc_ = pc::reg_update;
            return true;
        }

        gunary_ = 0;
        gunary_count_ = 0;
        pc_ = pc::g_unary_slow;
        return true;
    }

    // Resumable unary prefix decoder: reads one bit per state step so a Golomb prefix split
    // across input chunks is resumed without replaying any row.
    [[nodiscard]] bool g_unary_slow()
    {
        bool bit{};
        if (!reader_->read_bit(bit))
            return false;

        if (bit)
        {
            gunary_ = gunary_count_;
            pc_ = pc::g_branch;
        }
        else
        {
            ++gunary_count_;
        }
        return true;
    }

    void g_branch()
    {
        const int32_t escape_threshold{glimit_ - gqbpp_ - 1};
        if (gunary_ < escape_threshold)
        {
            if (gk_ == 0)
            {
                gvalue_ = gunary_;
                pc_ = pc::g_unmap;
            }
            else
            {
                pc_ = pc::g_remainder;
            }
        }
        else
        {
            pc_ = pc::g_escape;
        }
    }

    [[nodiscard]] bool g_remainder()
    {
        int32_t remainder{};
        if (!reader_->read_value(gk_, remainder))
            return false;

        gvalue_ = (gunary_ << gk_) + remainder;
        pc_ = pc::g_unmap;
        return true;
    }

    [[nodiscard]] bool g_escape()
    {
        int32_t value{};
        if (!reader_->read_value(gqbpp_, value))
            return false;

        gvalue_ = value + 1;
        pc_ = pc::g_unmap;
        return true;
    }

    void g_unmap()
    {
        if (g_action_ == golomb_action::regular)
        {
            gerror_ = unmap_error_value(gvalue_);
            if (UNLIKELY(std::abs(gerror_) > 65535))
                throw_jpegls_error(jpegls_errc::invalid_data);
            pc_ = pc::reg_update;
        }
        else
        {
            // Run-interruption: gvalue_ is the mapped error value (e_mapped).
            gerror_ = gvalue_;
            pc_ = pc::intr_update;
        }
    }

    void reg_update()
    {
        regular_mode_context& context{regular_contexts_[reg_ctx_index_]};
        int32_t error_value{gerror_};

        if (gk_ == 0)
            error_value = error_value ^ context.get_error_correction(traits_.near_lossless);

        context.update_variables_and_bias(error_value, traits_.near_lossless, reset_threshold_);
        error_value = apply_sign(error_value, reg_sign_);

        const sample_type reconstructed{traits_.compute_reconstructed_sample(reg_corrected_, error_value)};
        write_regular_sample(reconstructed);
        advance_after_regular();
    }

    void write_regular_sample(sample_type value)
    {
        if constexpr (compound_pixels)
        {
            auto* current{plane(cur_base_, 0)};
            sample_ref(current[x_], reg_comp_k_) = value;
        }
        else
        {
            auto* current{plane(cur_base_, static_cast<size_t>(comp_))};
            current[x_] = static_cast<pixel_type>(value);
        }
    }

    void advance_after_regular()
    {
        if (reg_comp_k_ < 0)
        {
            ++x_;
            pc_ = (x_ > width_) ? pc::scalar_component_done : pc::scalar_eval;
        }
        else
        {
            ++comp_reg_k_;
            if (comp_reg_k_ < component_count_)
                pc_ = pc::comp_reg_start;
            else
            {
                ++x_;
                pc_ = (x_ > width_) ? pc::row_gather : pc::comp_eval;
            }
        }
    }

    void scalar_component_done()
    {
        ++comp_;
        if (comp_ < planes_)
        {
            x_ = 1;
            setup_plane_edges_and_predictors();
            pc_ = pc::scalar_eval;
        }
        else
        {
            pc_ = pc::row_gather;
        }
    }

    void start_run(const pixel_type& ra, const size_t pixel_count)
    {
        run_ra_ = ra;
        run_start_x_ = x_;
        run_pixel_count_ = pixel_count;
        run_acc_ = 0;
        intr_comp_k_ = 0;
        pc_ = pc::run_bit;
    }

    [[nodiscard]] int32_t current_run_j() const noexcept
    {
        return j[run_indices_[comp_]];
    }

    [[nodiscard]] bool run_bit()
    {
        bool continuation{};
        if (!reader_->read_bit(continuation))
            return false;

        if (!continuation)
        {
            pc_ = pc::run_remainder;
            return true;
        }

        const int32_t j_value{current_run_j()};
        const size_t block_size{size_t{1} << j_value};
        const size_t count{std::min(block_size, run_pixel_count_ - run_acc_)};
        run_acc_ += count;

        if (count == block_size && run_indices_[comp_] < 31U)
            ++run_indices_[comp_];

        if (run_acc_ == run_pixel_count_)
            pc_ = pc::run_fill;

        return true;
    }

    void run_remainder()
    {
        if (run_acc_ != run_pixel_count_ && current_run_j() > 0)
            pc_ = pc::run_rem_read;
        else
            pc_ = pc::run_validate;
    }

    [[nodiscard]] bool run_rem_read()
    {
        int32_t remainder{};
        if (!reader_->read_value(current_run_j(), remainder))
            return false;

        run_acc_ += static_cast<size_t>(remainder);
        pc_ = pc::run_validate;
        return true;
    }

    void run_validate()
    {
        if (UNLIKELY(run_acc_ > run_pixel_count_))
            throw_jpegls_error(jpegls_errc::invalid_data);

        pc_ = pc::run_fill;
    }

    void run_fill()
    {
        if constexpr (compound_pixels)
        {
            auto* current{plane(cur_base_, 0)};
            for (size_t i{}; i < run_acc_; ++i)
                current[run_start_x_ + i] = run_ra_;
        }
        else
        {
            auto* current{plane(cur_base_, static_cast<size_t>(comp_))};
            const auto value{static_cast<sample_type>(run_ra_)};
            for (size_t i{}; i < run_acc_; ++i)
                current[run_start_x_ + i] = static_cast<pixel_type>(value);
        }

        run_end_x_ = run_start_x_ + run_acc_;

        if (run_end_x_ - 1 == width_)
        {
            // The run reaches the last pixel of the row: no interruption symbol.
            x_ = run_end_x_;
            pc_ = compound_pixels ? pc::row_gather : pc::scalar_component_done;
            return;
        }

        // Run interruption at run_end_x_.
        if constexpr (compound_pixels)
        {
            intr_comp_k_ = 0;
            intr_context_index_ = 0;
            pc_ = pc::comp_intr_start;
        }
        else
        {
            const auto* previous{plane(prev_base_, static_cast<size_t>(comp_))};
            intr_ra_ = static_cast<int32_t>(run_ra_);
            intr_rb_ = static_cast<int32_t>(previous[run_end_x_]);
            intr_near_branch_ = std::abs(intr_ra_ - intr_rb_) <= traits_.near_lossless;
            intr_context_index_ = intr_near_branch_ ? 1 : 0;
            pc_ = pc::intr_start;
        }
    }

    void start_run_interruption_golomb(run_mode_context& context)
    {
        gk_ = context.compute_golomb_coding_parameter_checked();
        g_action_ = golomb_action::run_interruption;
        glimit_ = traits_.limit - current_run_j() - 1;
        gqbpp_ = traits_.quantized_bits_per_sample;
        gunary_ = 0;
        gunary_count_ = 0;
        pc_ = pc::g_unary_slow;
    }

    void intr_start()
    {
        start_run_interruption_golomb(run_contexts_[intr_context_index_]);
    }

    void comp_intr_start()
    {
        start_run_interruption_golomb(run_contexts_[0]);
    }

    void intr_update()
    {
        run_mode_context& context{run_contexts_[intr_context_index_]};
        const int32_t e_mapped{gvalue_};
        const int32_t error_value{context.compute_error_value(e_mapped + context.run_interruption_type(), gk_)};
        context.update_variables(error_value, e_mapped, reset_threshold_);

        if constexpr (compound_pixels)
        {
            const auto* previous{plane(prev_base_, 0)};
            const auto ra{run_ra_};
            const auto rb{previous[run_end_x_]};
            const int component{intr_comp_k_};
            const int32_t ra_sample{sample_at(ra, component)};
            const int32_t rb_sample{sample_at(rb, component)};
            const int32_t reconstructed{traits_.compute_reconstructed_sample(
                rb_sample, error_value * sign(rb_sample - ra_sample))};
            intr_values_[component] = static_cast<sample_type>(reconstructed);

            ++intr_comp_k_;
            if (intr_comp_k_ < component_count_)
            {
                pc_ = pc::comp_intr_start;
                return;
            }

            auto* current{plane(cur_base_, 0)};
            pixel_type interruption{};
            for (int k{}; k < component_count_; ++k)
                sample_ref(interruption, k) = intr_values_[k];
            current[run_end_x_] = interruption;

            if (run_indices_[comp_] > 0)
                --run_indices_[comp_];

            x_ = run_end_x_ + 1;
            pc_ = (x_ > width_) ? pc::row_gather : pc::comp_eval;
        }
        else
        {
            const int32_t reconstructed{
                intr_near_branch_
                    ? traits_.compute_reconstructed_sample(intr_ra_, error_value)
                    : traits_.compute_reconstructed_sample(intr_rb_, error_value * sign(intr_rb_ - intr_ra_))};

            auto* current{plane(cur_base_, static_cast<size_t>(comp_))};
            current[run_end_x_] = static_cast<pixel_type>(static_cast<sample_type>(reconstructed));

            if (run_indices_[comp_] > 0)
                --run_indices_[comp_];

            x_ = run_end_x_ + 1;
            if (x_ > width_)
            {
                pc_ = pc::scalar_component_done;
            }
            else
            {
                const auto* previous{plane(prev_base_, static_cast<size_t>(comp_))};
                rb_ = static_cast<int32_t>(previous[x_ - 1]);
                rd_ = static_cast<int32_t>(previous[x_]);
                pc_ = pc::scalar_eval;
            }
        }
    }

    void gather_row()
    {
        const size_t width{static_cast<size_t>(width_)};
        if constexpr (compound_pixels)
        {
            const auto* current{plane(cur_base_, 0)};
            for (size_t i{}; i < width; ++i)
            {
                const pixel_type& pixel{current[i + 1]};
                for (int k{}; k < component_count_; ++k)
                    row_output_[i * static_cast<size_t>(component_count_) + static_cast<size_t>(k)] = sample_at(pixel, k);
            }
        }
        else
        {
            for (int c{}; c < component_count_ && static_cast<size_t>(c) < planes_; ++c)
            {
                const auto* current{plane(cur_base_, static_cast<size_t>(c))};
                for (size_t i{}; i < width; ++i)
                    row_output_[i * static_cast<size_t>(component_count_) + static_cast<size_t>(c)] =
                        static_cast<sample_type>(current[i + 1]);
            }
        }

        ++dbg_.rows_delivered;
        pc_ = pc::row_post;
    }

    [[nodiscard]] step_result row_post()
    {
        ++row_index_;

        if (row_index_ == frame_.height)
            return step_result::scan_complete;

        if (restart_interval_ != 0 && (row_index_ % restart_interval_ == 0))
        {
            rst_expected_id_ = rst_counter_;
            pc_ = pc::rst_ff;
            return step_result::progress;
        }

        pc_ = pc::row_begin;
        return step_result::progress;
    }

    [[nodiscard]] bool rst_ff()
    {
        uint8_t value{};
        if (!reader_->read_raw_byte(value))
            return false;

        if (UNLIKELY(value != std::to_integer<uint8_t>(jpeg_marker_start_byte)))
            throw_jpegls_error(jpegls_errc::restart_marker_not_found);

        pc_ = pc::rst_fill;
        return true;
    }

    [[nodiscard]] bool rst_fill()
    {
        uint8_t value{};
        if (!reader_->read_raw_byte(value))
            return false;

        if (value == std::to_integer<uint8_t>(jpeg_marker_start_byte))
            return true; // preceding 0xFF fill bytes

        rst_code_ = value;
        pc_ = pc::rst_check;
        return true;
    }

    void rst_check()
    {
        const uint8_t expected{static_cast<uint8_t>(jpeg_restart_marker_base + rst_expected_id_)};
        if (UNLIKELY(rst_code_ != expected))
            throw_jpegls_error(jpegls_errc::restart_marker_not_found);

        rst_counter_ = (rst_counter_ + 1U) % jpeg_restart_marker_range;
        ++dbg_.restart_markers;

        // A restart marker separates prediction histories: reset all adaptive state,
        // run indices and prediction line buffers exactly like the whole-frame decoder.
        reader_->read_cache = 0;
        reader_->valid_bits = 0;
        initialize_contexts(traits_.range);
        std::fill(line_buffer_.begin(), line_buffer_.end(), pixel_type{});

        pc_ = pc::row_begin;
    }

    charls::frame_info frame_;
    coding_parameters parameters_;
    Traits traits_;
    int32_t t1_;
    int32_t t2_;
    int32_t t3_;
    uint32_t width_;
    int32_t reset_threshold_;
    uint32_t restart_interval_;
    size_t planes_;
    int component_count_;
    streaming_debug::stream_decoder_stats& dbg_;

    std::vector<int8_t> quantization_lut_;
    const int8_t* quantization_{};
    std::array<regular_mode_context, 365> regular_contexts_;
    std::array<run_mode_context, 2> run_contexts_;
    std::array<uint32_t, maximum_component_count_in_scan> run_indices_{};

    size_t line_stride_{};
    std::vector<pixel_type> line_buffer_;
    std::vector<sample_type> row_output_;

    stream_bit_reader* reader_{};
    pc pc_{pc::row_begin};
    uint32_t row_index_{};
    uint32_t rst_counter_{};
    uint32_t rst_expected_id_{};
    uint8_t rst_code_{};

    // Per-row cursor state.
    int comp_{};
    size_t x_{1};
    size_t prev_base_{};
    size_t cur_base_{};
    int32_t rb_{};
    int32_t rd_{};

    // Regular decode state.
    int32_t reg_qs_{};
    int32_t reg_pred_{};
    int32_t reg_corrected_{};
    int32_t reg_sign_{};
    size_t reg_ctx_index_{};
    int reg_comp_k_{-1};
    int comp_reg_k_{};
    int32_t cqs_[maximum_component_count_in_scan]{};
    int32_t cpred_[maximum_component_count_in_scan]{};

    // Golomb action state.
    golomb_action g_action_{golomb_action::regular};
    int32_t gk_{};
    int32_t glimit_{};
    int32_t gqbpp_{};
    int32_t gunary_{};
    int32_t gunary_count_{};
    int32_t gvalue_{};
    int32_t gerror_{};

    // Run action state.
    pixel_type run_ra_{};
    size_t run_start_x_{1};
    size_t run_pixel_count_{};
    size_t run_acc_{};
    size_t run_end_x_{};

    // Run interruption state.
    int intr_context_index_{};
    bool intr_near_branch_{};
    int32_t intr_ra_{};
    int32_t intr_rb_{};
    int intr_comp_k_{};
    sample_type intr_values_[maximum_component_count_in_scan]{};
};

// Selects the same trait types as make_scan_codec so the streaming decoder uses the identical
// numerical rules and optimized lossless specializations.
std::unique_ptr<stream_row_decoder_base> make_stream_row_decoder(const frame_info& frame,
                                                                const jpegls_pc_parameters& pc_parameters,
                                                                const coding_parameters& parameters,
                                                                streaming_debug::stream_decoder_stats& stats)
{
    auto make = [&](auto traits) -> std::unique_ptr<stream_row_decoder_base> {
        return std::make_unique<stream_row_decoder<decltype(traits)>>(frame, pc_parameters, parameters, traits, stats);
    };

    if (parameters.near_lossless == 0)
    {
        if (parameters.interleave_mode == interleave_mode::sample)
        {
            if (frame.bits_per_sample == 8)
            {
                switch (frame.component_count)
                {
                case 2: return make(lossless_traits<pair<uint8_t>, 8>());
                case 3: return make(lossless_traits<triplet<uint8_t>, 8>());
                default:
                    ASSERT(frame.component_count == 4);
                    return make(lossless_traits<quad<uint8_t>, 8>());
                }
            }

            if (frame.bits_per_sample == 16)
            {
                switch (frame.component_count)
                {
                case 2: return make(lossless_traits<pair<uint16_t>, 16>());
                case 3: return make(lossless_traits<triplet<uint16_t>, 16>());
                default:
                    ASSERT(frame.component_count == 4);
                    return make(lossless_traits<quad<uint16_t>, 16>());
                }
            }
        }
        else
        {
            switch (frame.bits_per_sample)
            {
            case 8: return make(lossless_traits<uint8_t, 8>());
            case 12: return make(lossless_traits<uint16_t, 12>());
            case 16: return make(lossless_traits<uint16_t, 16>());
            default: break;
            }
        }
    }

    const auto maximum_sample_value{calculate_maximum_bit_sample_value(frame.bits_per_sample)};

    if (frame.bits_per_sample <= 8)
    {
        if (parameters.interleave_mode == interleave_mode::sample)
        {
            if (frame.component_count == 2)
                return make(default_traits<uint8_t, pair<uint8_t>>(maximum_sample_value, parameters.near_lossless));
            if (frame.component_count == 3)
                return make(default_traits<uint8_t, triplet<uint8_t>>(maximum_sample_value, parameters.near_lossless));
            if (frame.component_count == 4)
                return make(default_traits<uint8_t, quad<uint8_t>>(maximum_sample_value, parameters.near_lossless));
        }

        return make(default_traits<uint8_t, uint8_t>(maximum_sample_value, parameters.near_lossless));
    }

    if (parameters.interleave_mode == interleave_mode::sample)
    {
        if (frame.component_count == 2)
            return make(default_traits<uint16_t, pair<uint16_t>>(maximum_sample_value, parameters.near_lossless));
        if (frame.component_count == 3)
            return make(default_traits<uint16_t, triplet<uint16_t>>(maximum_sample_value, parameters.near_lossless));
        if (frame.component_count == 4)
            return make(default_traits<uint16_t, quad<uint16_t>>(maximum_sample_value, parameters.near_lossless));
    }

    return make(default_traits<uint16_t, uint16_t>(maximum_sample_value, parameters.near_lossless));
}

} // namespace

// The public class implementation.
struct jpegls_stream_decoder::impl final
{
    enum class phase
    {
        header,
        scan,
        end_of_image,
        finished
    };

    enum class header_pc
    {
        soi_ff,
        soi_code,
        marker_ff,
        marker_code,
        marker_fill,
        length_hi,
        length_lo,
        segment_dispatch,
        segment_skip,
        sof_bps,
        sof_height,
        sof_width,
        sof_nc,
        sof_component_id,
        sof_sampling,
        sof_tqi,
        sos_ns,
        sos_component_id,
        sos_table_id,
        sos_near,
        sos_interleave,
        sos_ahal,
        lse_type,
        lse_pc_maxval,
        lse_pc_t1,
        lse_pc_t2,
        lse_pc_t3,
        lse_pc_reset,
        dri_field,
        app8_tag,
        app8_transform,
        spiff_version_high,
        spiff_skip,
        spiff_directory_type,
        spiff_directory_skip
    };

    enum class eoi_pc
    {
        start,
        read_first,
        read_padded,
        check_first_ff,
        marker_code,
        marker_fill,
        validate
    };

    stream_bit_reader reader;
    streaming_debug::stream_decoder_stats stats;
    std::unique_ptr<stream_row_decoder_base> row_decoder;
    std::pair<const byte*, size_t> row_view{};
    bool row_available{};

    charls::frame_info frame_info{};
    bool frame_ready{};

    coding_parameters parameters{0, 0, interleave_mode::none, color_transformation::none};
    jpegls_pc_parameters preset{};
    jpegls_pc_parameters validated_preset{};

    phase current_phase{phase::header};
    header_pc hpc{header_pc::soi_ff};
    eoi_pc epc{eoi_pc::start};

    bool final_latched{};
    bool spiff_directory_mode{};
    bool failed{};
    jpegls_errc failure_code{jpegls_errc::success};

    uint8_t marker_code{};
    uint16_t segment_length{};
    size_t segment_data_size{};
    size_t segment_position{};
    uint32_t field_accumulator{};
    int field_bytes{};
    int sof_component_index{};
    int sos_component_index{};
    uint8_t sof_component_ids[maximum_component_count]{};
    uint8_t sos_component_ids[maximum_component_count_in_scan]{};
    uint8_t sos_table_ids[maximum_component_count_in_scan]{};
    int sos_scan_component_count{};
    uint32_t dri_value{};
    uint8_t app8_tag_bytes[6]{};
    int app8_tag_index{};
    uint32_t spiff_directory_type{};
    uint8_t eoi_marker_code{};

    impl()
    {
        reader.bytes_counter = &stats.bit_cache_bytes;
    }

    void reset_state()
    {
        *this = impl{};
        reader.bytes_counter = &stats.bit_cache_bytes;
    }

    stream_decode_result push(const void* input, const size_t size, const bool final)
    {
        if (current_phase == phase::finished)
            return {0, stream_decode_status::done};

        if (failed)
            throw jpegls_error(failure_code);

        if (size != 0 && input == nullptr)
            throw_jpegls_error(jpegls_errc::invalid_argument);

        final_latched = final_latched || final;
        reader.set_final(final_latched);
        reader.append(static_cast<const byte*>(input), size);
        row_available = false;

        stream_decode_status status{stream_decode_status::need_input};
        try
        {
            status = run();
        }
        catch (...)
        {
            failed = true;
            failure_code = to_jpegls_errc();
            throw;
        }

        reader.compact();

        if (status == stream_decode_status::row_ready)
        {
            row_view = row_decoder->row_bytes();
            row_available = true;
        }

        // All bytes of this interval were copied into the decoder-owned queue and are counted
        // as received. Unprocessed suffix stays in the bounded queue for the next push.
        return {size, status};
    }

    stream_decode_status run()
    {
        for (;;)
        {
            if (current_phase == phase::header)
            {
                if (!header_step())
                {
                    ++stats.need_input_calls;
                    return stream_decode_status::need_input;
                }
                continue;
            }

            if (current_phase == phase::scan)
            {
                const step_result result{row_decoder->step(reader)};
                if (result == step_result::need_input)
                {
                    ++stats.need_input_calls;
                    return stream_decode_status::need_input;
                }

                if (result == step_result::row_ready)
                    return stream_decode_status::row_ready;

                if (result == step_result::scan_complete)
                {
                    current_phase = phase::end_of_image;
                    epc = eoi_pc::start;
                }
                continue;
            }

            if (current_phase == phase::end_of_image)
            {
                if (!eoi_step())
                {
                    ++stats.need_input_calls;
                    return stream_decode_status::need_input;
                }
                continue;
            }

            return stream_decode_status::done;
        }
    }

    // Reads a big-endian field of exactly byte_count bytes with resumable state.
    bool read_field(const int byte_count, uint32_t& value)
    {
        while (field_bytes < byte_count)
        {
            uint8_t b{};
            if (!reader.read_raw_byte(b))
                return false;
            field_accumulator = (field_accumulator << 8) | b;
            ++field_bytes;
            ++segment_position;
        }

        value = field_accumulator;
        field_accumulator = 0;
        field_bytes = 0;
        return true;
    }

    bool consume_segment_payload(const size_t count)
    {
        const size_t available{reader.buffered_remaining()};
        const size_t take{std::min(count, available)};
        reader.advance_raw(take);
        segment_position += take;
        return segment_position >= segment_data_size;
    }

    bool header_step()
    {
        for (;;)
        {
            switch (hpc)
            {
            case header_pc::soi_ff:
            {
                uint8_t b{};
                if (!reader.read_raw_byte(b))
                    return false;
                if (UNLIKELY(b != std::to_integer<uint8_t>(jpeg_marker_start_byte)))
                    throw_jpegls_error(jpegls_errc::start_of_image_marker_not_found);
                hpc = header_pc::soi_code;
                break;
            }

            case header_pc::soi_code:
            {
                uint8_t b{};
                if (!reader.read_raw_byte(b))
                    return false;
                while (b == std::to_integer<uint8_t>(jpeg_marker_start_byte))
                {
                    if (!reader.read_raw_byte(b))
                        return false;
                }
                if (UNLIKELY(b != static_cast<uint8_t>(jpeg_marker_code::start_of_image)))
                    throw_jpegls_error(jpegls_errc::start_of_image_marker_not_found);
                hpc = header_pc::marker_ff;
                break;
            }

            case header_pc::marker_ff:
            {
                uint8_t b{};
                if (!reader.read_raw_byte(b))
                    return false;
                if (UNLIKELY(b != std::to_integer<uint8_t>(jpeg_marker_start_byte)))
                    throw_jpegls_error(jpegls_errc::jpeg_marker_start_byte_not_found);
                hpc = header_pc::marker_code;
                break;
            }

            case header_pc::marker_code:
            {
                uint8_t b{};
                if (!reader.read_raw_byte(b))
                    return false;
                if (b == std::to_integer<uint8_t>(jpeg_marker_start_byte))
                {
                    hpc = header_pc::marker_fill;
                    break;
                }
                marker_code = b;
                hpc = header_pc::length_hi;
                break;
            }

            case header_pc::marker_fill:
            {
                uint8_t b{};
                if (!reader.read_raw_byte(b))
                    return false;
                if (b == std::to_integer<uint8_t>(jpeg_marker_start_byte))
                    break; // more 0xFF fill bytes
                marker_code = b;
                hpc = header_pc::length_hi;
                break;
            }

            case header_pc::length_hi:
            {
                uint32_t value{};
                if (!read_field(1, value))
                    return false;
                segment_length = static_cast<uint16_t>(value << 8);
                hpc = header_pc::length_lo;
                break;
            }

            case header_pc::length_lo:
            {
                uint32_t value{};
                if (!read_field(1, value))
                    return false;
                segment_length = static_cast<uint16_t>(segment_length | value);
                if (UNLIKELY(segment_length < 2))
                    throw_jpegls_error(jpegls_errc::invalid_marker_segment_size);
                segment_data_size = static_cast<size_t>(segment_length - 2);
                segment_position = 0;
                field_accumulator = 0;
                field_bytes = 0;
                hpc = header_pc::segment_dispatch;
                break;
            }

            case header_pc::segment_dispatch:
                if (!dispatch_segment())
                    return false;
                break;

            case header_pc::segment_skip:
                if (!consume_segment_payload(segment_data_size - segment_position))
                    return false;
                hpc = header_pc::marker_ff;
                break;

            default:
                return parse_segment_field();
            }
        }
    }

    // Validates the marker like jpeg_stream_reader::validate_marker_code and starts the
    // segment-specific parse. Returns false when more input is needed.
    bool dispatch_segment()
    {
        const auto marker{static_cast<jpeg_marker_code>(marker_code)};

        if (spiff_directory_mode)
        {
            if (marker != jpeg_marker_code::application_data8)
                throw_jpegls_error(jpegls_errc::missing_end_of_spiff_directory);
            hpc = header_pc::spiff_directory_type;
            return true;
        }

        if (marker == jpeg_marker_code::end_of_image)
            throw_jpegls_error(jpegls_errc::unexpected_end_of_image_marker);

        switch (marker)
        {
        case jpeg_marker_code::start_of_scan:
            if (!frame_ready)
                throw_jpegls_error(jpegls_errc::unexpected_start_of_scan_marker);
            hpc = header_pc::sos_ns;
            return true;

        case jpeg_marker_code::start_of_frame_jpegls:
            if (frame_ready)
                throw_jpegls_error(jpegls_errc::duplicate_start_of_frame_marker);
            if (segment_data_size < 6)
                throw_jpegls_error(jpegls_errc::invalid_marker_segment_size);
            hpc = header_pc::sof_bps;
            return true;

        case jpeg_marker_code::define_restart_interval:
            if (segment_data_size == 2 || segment_data_size == 3 || segment_data_size == 4)
            {
                dri_value = 0;
                hpc = header_pc::dri_field;
                return true;
            }
            throw_jpegls_error(jpegls_errc::invalid_marker_segment_size);

        case jpeg_marker_code::jpegls_preset_parameters:
            if (segment_data_size < 1)
                throw_jpegls_error(jpegls_errc::invalid_marker_segment_size);
            hpc = header_pc::lse_type;
            return true;

        case jpeg_marker_code::comment:
        case jpeg_marker_code::application_data0:
        case jpeg_marker_code::application_data1:
        case jpeg_marker_code::application_data2:
        case jpeg_marker_code::application_data3:
        case jpeg_marker_code::application_data4:
        case jpeg_marker_code::application_data5:
        case jpeg_marker_code::application_data6:
        case jpeg_marker_code::application_data7:
        case jpeg_marker_code::application_data9:
        case jpeg_marker_code::application_data10:
        case jpeg_marker_code::application_data11:
        case jpeg_marker_code::application_data12:
        case jpeg_marker_code::application_data13:
        case jpeg_marker_code::application_data14:
        case jpeg_marker_code::application_data15:
            hpc = header_pc::segment_skip;
            return true;

        case jpeg_marker_code::application_data8:
            app8_tag_index = 0;
            hpc = header_pc::app8_tag;
            return true;

        case jpeg_marker_code::define_number_of_lines:
            // DNL is explicitly out of scope for the streaming entry point.
            throw_jpegls_error(jpegls_errc::unexpected_define_number_of_lines_marker);

        case jpeg_marker_code::start_of_image:
            throw_jpegls_error(jpegls_errc::duplicate_start_of_image_marker);

        default:
            break;
        }

        if (is_restart_marker(marker))
            throw_jpegls_error(jpegls_errc::unexpected_restart_marker);

        if (is_known_sof_marker(marker))
            throw_jpegls_error(jpegls_errc::encoding_not_supported);

        throw_jpegls_error(jpegls_errc::unknown_jpeg_marker_found);
    }

    [[nodiscard]] static bool is_restart_marker(const jpeg_marker_code marker) noexcept
    {
        const auto code{static_cast<uint8_t>(marker)};
        return code >= jpeg_restart_marker_base && code < jpeg_restart_marker_base + jpeg_restart_marker_range;
    }

    [[nodiscard]] static bool is_known_sof_marker(const jpeg_marker_code marker) noexcept
    {
        switch (static_cast<uint8_t>(marker))
        {
        case 0xC0: case 0xC1: case 0xC2: case 0xC3:
        case 0xC5: case 0xC6: case 0xC7:
        case 0xC9: case 0xCA: case 0xCB:
        case 0xF9:
            return true;
        default:
            return false;
        }
    }

    // State-specific field parsing. Returns false when suspended; the PC and field
    // accumulator preserve all progress.
    bool parse_segment_field()
    {
        uint32_t value{};

        switch (hpc)
        {
        case header_pc::sof_bps:
            if (!read_field(1, value))
                return false;
            frame_info.bits_per_sample = static_cast<int32_t>(value);
            if (frame_info.bits_per_sample < minimum_bits_per_sample ||
                frame_info.bits_per_sample > maximum_bits_per_sample)
                throw_jpegls_error(jpegls_errc::invalid_parameter_bits_per_sample);
            hpc = header_pc::sof_height;
            return true;

        case header_pc::sof_height:
            if (!read_field(2, value))
                return false;
            if (value != 0 && (value < minimum_height || value > maximum_height))
                throw_jpegls_error(jpegls_errc::invalid_parameter_height);
            frame_info.height = value;
            hpc = header_pc::sof_width;
            return true;

        case header_pc::sof_width:
            if (!read_field(2, value))
                return false;
            if (value != 0 && (value < minimum_width || value > maximum_width))
                throw_jpegls_error(jpegls_errc::invalid_parameter_width);
            frame_info.width = value;
            hpc = header_pc::sof_nc;
            return true;

        case header_pc::sof_nc:
            if (!read_field(1, value))
                return false;
            frame_info.component_count = static_cast<int32_t>(value);
            if (frame_info.component_count == 0)
                throw_jpegls_error(jpegls_errc::invalid_parameter_component_count_sof);
            if (segment_data_size != static_cast<size_t>(6 + frame_info.component_count * 3))
                throw_jpegls_error(jpegls_errc::invalid_marker_segment_size);
            sof_component_index = 0;
            hpc = header_pc::sof_component_id;
            return true;

        case header_pc::sof_component_id:
            if (!read_field(1, value))
                return false;
            sof_component_ids[sof_component_index] = static_cast<uint8_t>(value);
            for (int i{}; i < sof_component_index; ++i)
            {
                if (sof_component_ids[i] == static_cast<uint8_t>(value))
                    throw_jpegls_error(jpegls_errc::duplicate_component_id_in_sof_segment);
            }
            hpc = header_pc::sof_sampling;
            return true;

        case header_pc::sof_sampling:
            if (!read_field(1, value))
                return false;
            if (UNLIKELY(value != 0x11))
                throw_jpegls_error(jpegls_errc::parameter_value_not_supported);
            hpc = header_pc::sof_tqi;
            return true;

        case header_pc::sof_tqi:
            if (!read_field(1, value))
                return false;
            ++sof_component_index;
            if (sof_component_index < frame_info.component_count)
            {
                hpc = header_pc::sof_component_id;
                return true;
            }
            frame_ready = true;
            hpc = header_pc::marker_ff;
            return true;

        case header_pc::sos_ns:
            if (!read_field(1, value))
                return false;
            sos_scan_component_count = static_cast<int>(value);
            if (sos_scan_component_count < 1 || sos_scan_component_count > maximum_component_count_in_scan ||
                sos_scan_component_count > frame_info.component_count)
                throw_jpegls_error(jpegls_errc::invalid_parameter_component_count_sos);
            if (segment_data_size != static_cast<size_t>(4 + sos_scan_component_count * 2))
                throw_jpegls_error(jpegls_errc::invalid_marker_segment_size);
            sos_component_index = 0;
            hpc = header_pc::sos_component_id;
            return true;

        case header_pc::sos_component_id:
            if (!read_field(1, value))
                return false;
            sos_component_ids[sos_component_index] = static_cast<uint8_t>(value);
            hpc = header_pc::sos_table_id;
            return true;

        case header_pc::sos_table_id:
            if (!read_field(1, value))
                return false;
            sos_table_ids[sos_component_index] = static_cast<uint8_t>(value);
            ++sos_component_index;
            if (sos_component_index < sos_scan_component_count)
            {
                hpc = header_pc::sos_component_id;
                return true;
            }
            hpc = header_pc::sos_near;
            return true;

        case header_pc::sos_near:
            if (!read_field(1, value))
                return false;
            parameters.near_lossless = static_cast<int32_t>(value);
            if (parameters.near_lossless > compute_maximum_near_lossless(calculate_maximum_bit_sample_value(
                                                 frame_info.bits_per_sample)))
                throw_jpegls_error(jpegls_errc::invalid_parameter_near_lossless);
            hpc = header_pc::sos_interleave;
            return true;

        case header_pc::sos_interleave:
            if (!read_field(1, value))
                return false;
            parameters.interleave_mode = static_cast<interleave_mode>(value);
            check_interleave_mode(parameters.interleave_mode, jpegls_errc::invalid_parameter_interleave_mode);
            if (sos_scan_component_count == 1 && parameters.interleave_mode != interleave_mode::none)
                throw_jpegls_error(jpegls_errc::invalid_parameter_interleave_mode);
            hpc = header_pc::sos_ahal;
            return true;

        case header_pc::sos_ahal:
            if (!read_field(1, value))
                return false;
            if (UNLIKELY((value & 0x0FU) != 0))
                throw_jpegls_error(jpegls_errc::parameter_value_not_supported);

            finish_sos();
            return true;

        case header_pc::lse_type:
            if (!read_field(1, value))
                return false;
            switch (static_cast<jpegls_preset_parameters_type>(value))
            {
            case jpegls_preset_parameters_type::preset_coding_parameters:
                if (segment_data_size != 1 + 5 * sizeof(uint16_t))
                    throw_jpegls_error(jpegls_errc::invalid_marker_segment_size);
                hpc = header_pc::lse_pc_maxval;
                return true;

            case jpegls_preset_parameters_type::mapping_table_specification:
            case jpegls_preset_parameters_type::mapping_table_continuation:
                throw_jpegls_error(jpegls_errc::parameter_value_not_supported);

            case jpegls_preset_parameters_type::oversize_image_dimension:
                throw_jpegls_error(jpegls_errc::parameter_value_not_supported);

            default:
                if (value <= 0x0D)
                    throw_jpegls_error(jpegls_errc::jpegls_preset_extended_parameter_type_not_supported);
                throw_jpegls_error(jpegls_errc::invalid_jpegls_preset_parameter_type);
            }

        case header_pc::lse_pc_maxval:
            if (!read_field(2, value))
                return false;
            preset.maximum_sample_value = static_cast<uint16_t>(value);
            hpc = header_pc::lse_pc_t1;
            return true;

        case header_pc::lse_pc_t1:
            if (!read_field(2, value))
                return false;
            preset.threshold1 = static_cast<uint16_t>(value);
            hpc = header_pc::lse_pc_t2;
            return true;

        case header_pc::lse_pc_t2:
            if (!read_field(2, value))
                return false;
            preset.threshold2 = static_cast<uint16_t>(value);
            hpc = header_pc::lse_pc_t3;
            return true;

        case header_pc::lse_pc_t3:
            if (!read_field(2, value))
                return false;
            preset.threshold3 = static_cast<uint16_t>(value);
            hpc = header_pc::lse_pc_reset;
            return true;

        case header_pc::lse_pc_reset:
            if (!read_field(2, value))
                return false;
            preset.reset_value = static_cast<uint16_t>(value);
            hpc = header_pc::marker_ff;
            return true;

        case header_pc::dri_field:
            if (!read_field(static_cast<int>(segment_data_size), dri_value))
                return false;
            parameters.restart_interval = dri_value;
            hpc = header_pc::marker_ff;
            return true;

        case header_pc::app8_tag:
        {
            int tag_length{};
            bool expect_mrfx{};
            if (segment_data_size == 5)
            {
                tag_length = 4;
                expect_mrfx = true;
            }
            else if (segment_data_size >= 6)
            {
                tag_length = 6;
                expect_mrfx = false; // probe for the SPIFF tag
            }
            else
            {
                hpc = header_pc::segment_skip;
                return true;
            }

            if (app8_tag_index < tag_length)
            {
                uint8_t b{};
                if (!reader.read_raw_byte(b))
                    return false;
                app8_tag_bytes[app8_tag_index++] = b;
                ++segment_position;
                return true;
            }

            if (expect_mrfx)
            {
                static constexpr byte mrfx_tag[4]{byte{'m'}, byte{'r'}, byte{'f'}, byte{'x'}};
                bool matches{true};
                for (int i{}; i < 4; ++i)
                {
                    if (app8_tag_bytes[i] != std::to_integer<uint8_t>(mrfx_tag[i]))
                        matches = false;
                }

                hpc = matches ? header_pc::app8_transform : header_pc::segment_skip;
                return true;
            }

            static constexpr byte spiff_tag[6]{byte{'S'}, byte{'P'}, byte{'I'}, byte{'F'}, byte{'F'}, byte{0}};
            bool matches{true};
            for (int i{}; i < 6; ++i)
            {
                if (app8_tag_bytes[i] != std::to_integer<uint8_t>(spiff_tag[i]))
                    matches = false;
            }

            if (matches)
                hpc = header_pc::spiff_version_high;
            else
                hpc = header_pc::segment_skip;
            return true;
        }

        case header_pc::app8_transform:
            if (!read_field(1, value))
                return false;
            if (value == static_cast<uint8_t>(color_transformation::none) ||
                value == static_cast<uint8_t>(color_transformation::hp1) ||
                value == static_cast<uint8_t>(color_transformation::hp2) ||
                value == static_cast<uint8_t>(color_transformation::hp3))
            {
                parameters.transformation = static_cast<color_transformation>(value);
            }
            else if (value == 4 || value == 5) // RgbAsYuvLossy / matrix transforms
            {
                throw_jpegls_error(jpegls_errc::color_transform_not_supported);
            }
            else
            {
                throw_jpegls_error(jpegls_errc::invalid_parameter_color_transformation);
            }
            hpc = header_pc::segment_skip;
            return true;

        case header_pc::spiff_version_high:
            if (!read_field(1, value))
                return false;
            if (value > spiff_major_revision_number)
            {
                // Unknown SPIFF version: treat the segment as ordinary APP8 data.
                hpc = header_pc::segment_skip;
                return true;
            }
            hpc = header_pc::spiff_skip;
            return true;

        case header_pc::spiff_skip:
            // Consume the rest of the SPIFF header payload; its values are not retained.
            if (!consume_segment_payload(segment_data_size - segment_position))
                return false;
            spiff_directory_mode = true;
            hpc = header_pc::marker_ff;
            return true;

        case header_pc::spiff_directory_type:
            if (segment_data_size < 4)
                throw_jpegls_error(jpegls_errc::invalid_marker_segment_size);
            if (!read_field(4, spiff_directory_type))
                return false;
            hpc = header_pc::spiff_directory_skip;
            return true;

        case header_pc::spiff_directory_skip:
            if (!consume_segment_payload(segment_data_size - segment_position))
                return false;
            if (spiff_directory_type == spiff_end_of_directory_entry_type)
                spiff_directory_mode = false;
            hpc = header_pc::marker_ff;
            return true;

        default:
            unreachable();
        }
    }

    // All header fields of the SOS segment are parsed; validate the supported feature set and
    // construct the row decoder. Unsupported layouts are rejected before any pixel is produced.
    void finish_sos()
    {
        if (UNLIKELY(frame_info.width < 1))
            throw_jpegls_error(jpegls_errc::invalid_parameter_width);

        if (UNLIKELY(frame_info.height < 1))
            throw_jpegls_error(jpegls_errc::parameter_value_not_supported); // DNL / unknown height

        if (UNLIKELY(frame_info.component_count < 1 || frame_info.component_count > maximum_component_count_in_scan))
            throw_jpegls_error(jpegls_errc::parameter_value_not_supported);

        // The streaming entry point supports single-scan images that cover all components.
        if (UNLIKELY(sos_scan_component_count != frame_info.component_count))
            throw_jpegls_error(jpegls_errc::parameter_value_not_supported); // multi-scan ILV_NONE

        if (frame_info.component_count >= 2 &&
            parameters.interleave_mode != interleave_mode::line &&
            parameters.interleave_mode != interleave_mode::sample)
            throw_jpegls_error(jpegls_errc::parameter_value_not_supported);

        if (UNLIKELY(parameters.transformation != color_transformation::none))
            throw_jpegls_error(jpegls_errc::color_transform_not_supported);

        if (UNLIKELY(!is_valid(preset, calculate_maximum_bit_sample_value(frame_info.bits_per_sample),
                               parameters.near_lossless, &validated_preset)))
            throw_jpegls_error(jpegls_errc::invalid_parameter_jpegls_preset_parameters);

        reader.read_cache = 0;
        reader.valid_bits = 0;
        reader.bytes_counter = &stats.bit_cache_bytes;

        row_decoder = make_stream_row_decoder(frame_info, validated_preset, parameters, stats);
        if (!row_decoder)
            throw std::bad_alloc();

        current_phase = phase::scan;
    }

    // Consumes and verifies the EOI marker after the last row. The bit cache already holds the
    // final entropy byte's padding bits; the marker itself is parsed from the raw byte queue,
    // mirroring jpeg_stream_reader::read_end_of_image (including one tolerated zero pad and
    // preceding 0xFF fill bytes).
    bool eoi_step()
    {
        uint8_t b{};

        switch (epc)
        {
        case eoi_pc::start:
            if (reader.buffered_remaining() == 0)
            {
                if (reader.is_final())
                    throw_jpegls_error(jpegls_errc::need_more_data);
                return false;
            }
            epc = eoi_pc::read_first;
            return true;

        case eoi_pc::read_first:
            if (!reader.read_raw_byte(b))
                return false;
            eoi_marker_code = b; // temporary: the first byte (expected 0xFF or a legacy 0x00 pad)
            epc = eoi_pc::check_first_ff;
            return true;

        case eoi_pc::check_first_ff:
            if (eoi_marker_code == 0x00)
            {
                // Tolerate a single legacy zero padding byte before EOI.
                epc = eoi_pc::read_padded;
                return true;
            }
            if (UNLIKELY(eoi_marker_code != std::to_integer<uint8_t>(jpeg_marker_start_byte)))
                throw_jpegls_error(jpegls_errc::end_of_image_marker_not_found);
            epc = eoi_pc::marker_code;
            return true;

        case eoi_pc::read_padded:
            if (!reader.read_raw_byte(b))
                return false;
            if (UNLIKELY(b != std::to_integer<uint8_t>(jpeg_marker_start_byte)))
                throw_jpegls_error(jpegls_errc::end_of_image_marker_not_found);
            epc = eoi_pc::marker_code;
            return true;

        case eoi_pc::marker_code:
            if (!reader.read_raw_byte(b))
                return false;
            if (b == std::to_integer<uint8_t>(jpeg_marker_start_byte))
            {
                epc = eoi_pc::marker_fill; // additional 0xFF fill bytes
                return true;
            }
            eoi_marker_code = b;
            epc = eoi_pc::validate;
            return true;

        case eoi_pc::marker_fill:
            if (!reader.read_raw_byte(b))
                return false;
            if (b == std::to_integer<uint8_t>(jpeg_marker_start_byte))
                return true; // preceding 0xFF fill bytes
            eoi_marker_code = b;
            epc = eoi_pc::validate;
            return true;

        case eoi_pc::validate:
            if (UNLIKELY(eoi_marker_code != static_cast<uint8_t>(jpeg_marker_code::end_of_image)))
                throw_jpegls_error(jpegls_errc::end_of_image_marker_not_found);

            current_phase = phase::finished;
            return true;
        }

        unreachable();
    }
};

// Public API.
jpegls_stream_decoder::jpegls_stream_decoder() :
    impl_{std::make_unique<impl>()}
{
}

jpegls_stream_decoder::~jpegls_stream_decoder() = default;

jpegls_stream_decoder::jpegls_stream_decoder(jpegls_stream_decoder&& other) noexcept = default;

jpegls_stream_decoder& jpegls_stream_decoder::operator=(jpegls_stream_decoder&& other) noexcept = default;

stream_decode_result jpegls_stream_decoder::push(const void* input, const size_t size, const bool final)
{
    return impl_->push(input, size, final);
}

const frame_info& jpegls_stream_decoder::frame_info() const
{
    if (UNLIKELY(!impl_->frame_ready))
        throw_jpegls_error(jpegls_errc::invalid_operation);
    return impl_->frame_info;
}

std::pair<const std::byte*, size_t> jpegls_stream_decoder::row() const
{
    if (UNLIKELY(!impl_->row_available))
        throw_jpegls_error(jpegls_errc::invalid_operation);
    return impl_->row_view;
}

void jpegls_stream_decoder::reset()
{
    impl_->reset_state();
}

namespace streaming_debug {

const stream_decoder_stats& decoder_stats(const jpegls_stream_decoder& decoder) noexcept
{
    return decoder.impl_->stats;
}

} // namespace streaming_debug

} // namespace charls
