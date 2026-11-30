#ifndef ZIMG_VIDEO_HPP_
#define ZIMG_VIDEO_HPP_

#include <cstddef>
#include <memory>

#include "zimg.h"

/**
 * Video processing extensions.
 *
 * The interfaces in this header are implemented in C++ and are not part of
 * the C ABI. Unlike the stateless filter graph interface, the processing
 * context maintains state across calls, which allows operations that depend
 * on the temporal relationship between frames.
 */
namespace zimg_video {

/**
 * Temporal HDR to SDR tone mapping.
 *
 * The context accepts one of the following progressive, alpha-less input
 * formats whose dimensions match the output:
 *
 *   - BT.2020 PQ (ST.2084), 10-bit limited-range YUV 4:2:0 (WORD pixels).
 *   - BT.2020 PQ (ST.2084), full-range floating point RGB.
 *
 * and produces one of:
 *
 *   - BT.709 full-range floating point linear RGB.
 *   - BT.709 10-bit limited-range YUV 4:2:0 (WORD pixels).
 *
 * The source is converted to linear RGB in the output primaries, analyzed to
 * derive a scene exposure, tone mapped, and then encoded into the output
 * format. The exposure is adapted over time and may be reset by calling
 * {@link reset}.
 *
 * Processing does not allocate memory after construction. Pixel working
 * memory is bounded by the image width and the row buffering requirements of
 * the underlying filter graph.
 */
class Tonemap {
public:
	/** Callback type, identical to the C API. */
	typedef zimg_filter_graph_callback callback_type;

	/**
	 * Construct a tone mapping context.
	 *
	 * @param src source image format
	 * @param dst destination image format
	 * @param target_peak_nits absolute luminance represented by 1.0 in the
	 *        linear working space, in cd/m^2
	 * @throw std::invalid_argument if the format pair or peak luminance is not
	 *        supported
	 */
	Tonemap(const zimg_image_format &src, const zimg_image_format &dst, double target_peak_nits = 100.0);

	~Tonemap();

	Tonemap(const Tonemap &) = delete;

	Tonemap &operator=(const Tonemap &) = delete;

	/**
	 * Process one frame.
	 *
	 * Timestamps must be finite, non-negative, and non-decreasing. Calling
	 * with the same timestamp as the previous successful frame reprocesses the
	 * frame with the exposure that was already in effect without advancing the
	 * exposure history.
	 *
	 * If the function throws, no exposure state is committed, so the same
	 * frame may be re-submitted. Pixels already written to the destination
	 * buffer are not reverted.
	 *
	 * @param src source image buffer
	 * @param dst destination image buffer
	 * @param pts_seconds presentation timestamp in seconds
	 * @param scene_cut true if the frame begins a new scene
	 * @param unpack_cb user-defined input callback, may be NULL
	 * @param unpack_user private data for callback
	 * @param pack_cb user-defined output callback, may be NULL
	 * @param pack_user private data for callback
	 * @throw std::invalid_argument if the timestamp is invalid
	 * @throw std::runtime_error if a user callback fails or processing fails
	 */
	void process(const zimg_image_buffer_const &src, const zimg_image_buffer &dst, double pts_seconds, bool scene_cut,
	             callback_type unpack_cb = nullptr, void *unpack_user = nullptr,
	             callback_type pack_cb = nullptr, void *pack_user = nullptr);

	/**
	 * Query the minimum number of lines that must be retained in the source
	 * buffer.
	 *
	 * @return number of lines
	 */
	unsigned input_buffering() const;

	/**
	 * Query the minimum number of lines that must be retained in the
	 * destination buffer.
	 *
	 * @return number of lines
	 */
	unsigned output_buffering() const;

	/**
	 * Query the size of the internal pixel working memory in bytes.
	 *
	 * The returned value depends on the image width and on the row buffering
	 * requirements of the filters, but not on the image height.
	 *
	 * @return number of bytes
	 */
	size_t scratch_bytes() const;

	/**
	 * Clear the exposure history.
	 *
	 * The next frame is treated as the first frame of a new sequence.
	 */
	void reset();

private:
	struct impl;

	std::unique_ptr<impl> m_impl;
};

} // namespace zimg_video

#endif // ZIMG_VIDEO_HPP_
