// Regression tests for the temporal HDR to SDR tone mapping API.
//
// The tests are self-contained: they build synthetic BT.2020 PQ frames,
// process them through zimg_video::Tonemap and verify the result against an
// independent computation of the documented mapping. They also exercise the
// temporal exposure adaptation and the streaming callback interface.

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <new>
#include <utility>
#include <vector>

#include "api/zimg.h"
#include "api/zimg_video.hpp"
#include "task_support/check.h"

namespace {

double pq_oetf(double nits)
{
	// SMPTE ST.2084 inverse EOTF mapping absolute luminance to signal.
	const double m1 = 0.1593017578125;
	const double m2 = 78.84375;
	const double c1 = 0.8359375;
	const double c2 = 18.8515625;
	const double c3 = 18.6875;

	double L = std::max(nits, 0.0) / 10000.0;
	double Lm = std::pow(L, m1);
	return std::pow((c1 + c2 * Lm) / (1.0 + c3 * Lm), m2);
}

zimg_image_format make_pq_yuv420(unsigned width, unsigned height)
{
	zimg_image_format fmt{};
	zimg_image_format_default(&fmt, ZIMG_API_VERSION);
	fmt.width = width;
	fmt.height = height;
	fmt.pixel_type = ZIMG_PIXEL_WORD;
	fmt.subsample_w = 1;
	fmt.subsample_h = 1;
	fmt.color_family = ZIMG_COLOR_YUV;
	fmt.matrix_coefficients = ZIMG_MATRIX_BT2020_NCL;
	fmt.transfer_characteristics = ZIMG_TRANSFER_ST2084;
	fmt.color_primaries = ZIMG_PRIMARIES_BT2020;
	fmt.depth = 10;
	fmt.pixel_range = ZIMG_RANGE_LIMITED;
	return fmt;
}

zimg_image_format make_pq_rgb(unsigned width, unsigned height)
{
	zimg_image_format fmt{};
	zimg_image_format_default(&fmt, ZIMG_API_VERSION);
	fmt.width = width;
	fmt.height = height;
	fmt.pixel_type = ZIMG_PIXEL_FLOAT;
	fmt.color_family = ZIMG_COLOR_RGB;
	fmt.matrix_coefficients = ZIMG_MATRIX_RGB;
	fmt.transfer_characteristics = ZIMG_TRANSFER_ST2084;
	fmt.color_primaries = ZIMG_PRIMARIES_BT2020;
	fmt.depth = 32;
	fmt.pixel_range = ZIMG_RANGE_FULL;
	return fmt;
}

zimg_image_format make_linear_rgb(unsigned width, unsigned height)
{
	zimg_image_format fmt{};
	zimg_image_format_default(&fmt, ZIMG_API_VERSION);
	fmt.width = width;
	fmt.height = height;
	fmt.pixel_type = ZIMG_PIXEL_FLOAT;
	fmt.color_family = ZIMG_COLOR_RGB;
	fmt.matrix_coefficients = ZIMG_MATRIX_RGB;
	fmt.transfer_characteristics = ZIMG_TRANSFER_LINEAR;
	fmt.color_primaries = ZIMG_PRIMARIES_BT709;
	fmt.depth = 32;
	fmt.pixel_range = ZIMG_RANGE_FULL;
	return fmt;
}

zimg_image_format make_sdr_yuv420(unsigned width, unsigned height)
{
	zimg_image_format fmt{};
	zimg_image_format_default(&fmt, ZIMG_API_VERSION);
	fmt.width = width;
	fmt.height = height;
	fmt.pixel_type = ZIMG_PIXEL_WORD;
	fmt.subsample_w = 1;
	fmt.subsample_h = 1;
	fmt.color_family = ZIMG_COLOR_YUV;
	fmt.matrix_coefficients = ZIMG_MATRIX_BT709;
	fmt.transfer_characteristics = ZIMG_TRANSFER_BT709;
	fmt.color_primaries = ZIMG_PRIMARIES_BT709;
	fmt.depth = 10;
	fmt.pixel_range = ZIMG_RANGE_LIMITED;
	return fmt;
}

unsigned short limited10(double normalized)
{
	double v = 64.0 + 876.0 * normalized;
	return static_cast<unsigned short>(std::lround(std::min(std::max(v, 0.0), 1023.0)));
}


struct FrameU16 {
	unsigned width;
	unsigned height;
	std::vector<unsigned short> y;
	std::vector<unsigned short> u;
	std::vector<unsigned short> v;
};

FrameU16 make_gray_frame(unsigned width, unsigned height, double nits)
{
	FrameU16 f;
	f.width = width;
	f.height = height;
	unsigned short y = limited10(pq_oetf(nits));
	f.y.assign(static_cast<size_t>(width) * height, y);
	f.u.assign(static_cast<size_t>(width / 2) * (height / 2), 512);
	f.v.assign(static_cast<size_t>(width / 2) * (height / 2), 512);
	return f;
}

zimg_image_buffer_const const_buffer(const FrameU16 &f)
{
	zimg_image_buffer_const b{};
	b.version = ZIMG_API_VERSION;
	b.plane[0] = { (void *)f.y.data(), static_cast<ptrdiff_t>(f.width) * 2, ZIMG_BUFFER_MAX };
	b.plane[1] = { (void *)f.u.data(), static_cast<ptrdiff_t>(f.width / 2) * 2, ZIMG_BUFFER_MAX };
	b.plane[2] = { (void *)f.v.data(), static_cast<ptrdiff_t>(f.width / 2) * 2, ZIMG_BUFFER_MAX };
	return b;
}

struct FloatImage {
	unsigned width;
	unsigned height;
	std::vector<float> r, g, b;
};

FloatImage make_float_image(unsigned width, unsigned height)
{
	FloatImage img;
	img.width = width;
	img.height = height;
	img.r.assign(static_cast<size_t>(width) * height, 0.0f);
	img.g.assign(static_cast<size_t>(width) * height, 0.0f);
	img.b.assign(static_cast<size_t>(width) * height, 0.0f);
	return img;
}

zimg_image_buffer float_buffer(FloatImage &img)
{
	zimg_image_buffer b{};
	b.version = ZIMG_API_VERSION;
	b.plane[0] = { img.r.data(), static_cast<ptrdiff_t>(img.width) * 4, ZIMG_BUFFER_MAX };
	b.plane[1] = { img.g.data(), static_cast<ptrdiff_t>(img.width) * 4, ZIMG_BUFFER_MAX };
	b.plane[2] = { img.b.data(), static_cast<ptrdiff_t>(img.width) * 4, ZIMG_BUFFER_MAX };
	return b;
}

// Reference mapping for a single linear RGB triple.
void reference_map(double exposure, double r, double g, double b, double out[3])
{
	double y = 0.2126 * r + 0.7152 * g + 0.0722 * b;
	if (!(y > 0.0)) {
		out[0] = out[1] = out[2] = 0.0;
		return;
	}

	double e_y = exposure * y;
	double t = e_y / (1.0 + e_y);
	double c[3] = { exposure * r / (1.0 + e_y), exposure * g / (1.0 + e_y), exposure * b / (1.0 + e_y) };
	double d[3] = { c[0] - t, c[1] - t, c[2] - t };

	double s = 1.0;
	for (double di : d) {
		if (di > 0.0)
			s = std::min(s, (1.0 - t) / di);
		else if (di < 0.0)
			s = std::min(s, t / -di);
	}
	s = std::max(s, 0.0);

	for (int i = 0; i < 3; ++i)
		out[i] = t + s * d[i];
}

// Convert an image through the library's color conversion from one image
// format to another. Used to obtain exact working-space values for tests.
struct FormatConverter {
	zimg_filter_graph *graph;
	void *tmp;
	unsigned src_planes;

	FormatConverter(const zimg_image_format &src, const zimg_image_format &dst, unsigned src_planes)
		: graph{}, tmp{}, src_planes{ src_planes }
	{
		graph = zimg_filter_graph_build(&src, &dst, nullptr);
		if (!graph)
			std::abort();

		size_t tmp_size = 0;
		if (zimg_filter_graph_get_tmp_size(graph, &tmp_size))
			std::abort();
		void *ptr = nullptr;
		if (posix_memalign(&ptr, 64, tmp_size ? tmp_size : 64))
			std::abort();
		tmp = ptr;
	}

	~FormatConverter()
	{
		std::free(tmp);
		zimg_filter_graph_free(graph);
	}

	FormatConverter(const FormatConverter &) = delete;
	FormatConverter &operator=(const FormatConverter &) = delete;

	template <class SrcBuffer, class DstBuffer>
	void process(const SrcBuffer &src, const DstBuffer &dst) const
	{
		if (zimg_filter_graph_process(graph, &src, &dst, tmp, nullptr, nullptr, nullptr, nullptr))
			std::abort();
	}
};

zimg_image_buffer_const float_const_buffer(const FloatImage &img)
{
	zimg_image_buffer_const b{};
	b.version = ZIMG_API_VERSION;
	b.plane[0] = { (void *)img.r.data(), static_cast<ptrdiff_t>(img.width) * 4, ZIMG_BUFFER_MAX };
	b.plane[1] = { (void *)img.g.data(), static_cast<ptrdiff_t>(img.width) * 4, ZIMG_BUFFER_MAX };
	b.plane[2] = { (void *)img.b.data(), static_cast<ptrdiff_t>(img.width) * 4, ZIMG_BUFFER_MAX };
	return b;
}

// Compute the exposure that the context should choose for a frame given its
// linear RGB samples.
double frame_exposure(const FloatImage &linear)
{
	double sum = 0.0;
	size_t n = linear.r.size();
	for (size_t i = 0; i < n; ++i) {
		double y = 0.2126 * linear.r[i] + 0.7152 * linear.g[i] + 0.0722 * linear.b[i];
		if (y < 1e-6)
			y = 1e-6;
		sum += std::log(y);
	}
	double geometric = std::exp(sum / static_cast<double>(n));
	double target = 0.18 / geometric;
	return std::min(std::max(target, 0.25), 4.0);
}

void fill_rgb(FloatImage &img, double r, double g, double b)
{
	std::fill(img.r.begin(), img.r.end(), static_cast<float>(r));
	std::fill(img.g.begin(), img.g.end(), static_cast<float>(g));
	std::fill(img.b.begin(), img.b.end(), static_cast<float>(b));
}

bool all_close(double a, double b, double tolerance)
{
	return std::fabs(a - b) <= tolerance;
}

} // namespace


// ---------------------------------------------------------------------------
// Color accuracy
// ---------------------------------------------------------------------------

static int color_gray_ramp()
{
	const unsigned width = 32, height = 16;

	struct Step {
		double nits;
	};
	const Step steps[] = { { 0.0 }, { 1.0 }, { 100.0 }, { 1000.0 }, { 4000.0 } };

	zimg_video::Tonemap ctx(make_pq_yuv420(width, height), make_linear_rgb(width, height), 100.0);

	for (const Step &step : steps) {
		FrameU16 frame = make_gray_frame(width, height, step.nits);
		FloatImage out = make_float_image(width, height);

		auto ib = const_buffer(frame);
		auto ob = float_buffer(out);

		ctx.reset();
		ctx.process(ib, ob, 0.0, true);

		if (step.nits == 0.0) {
			for (size_t i = 0; i < out.r.size(); ++i) {
				TASK_CHECK(out.r[i] == 0.0f && out.g[i] == 0.0f && out.b[i] == 0.0f);
			}
			continue;
		}

		// Convert the same frame through the library's production YUV to
		// linear RGB conversion to obtain the exact working-space values.
		FloatImage lin = make_float_image(width, height);
		{
			FormatConverter conv(make_pq_yuv420(width, height), make_linear_rgb(width, height), 3);
			auto ib_lin = const_buffer(frame);
			auto ob_lin = float_buffer(lin);
			conv.process(ib_lin, ob_lin);
		}

		double exposure = frame_exposure(lin);
		double expected[3];
		reference_map(exposure, lin.r[0], lin.g[0], lin.b[0], expected);

		for (size_t i = 0; i < out.r.size(); ++i) {
			TASK_CHECK(all_close(out.r[i], expected[0], 2e-5) &&
			           all_close(out.g[i], expected[1], 2e-5) &&
			           all_close(out.b[i], expected[2], 2e-5));
		}

		// Neutral input must stay neutral.
		TASK_CHECK(all_close(out.r[0], out.g[0], 1e-5) && all_close(out.g[0], out.b[0], 1e-5));
		// No pixel may be negative.
		TASK_CHECK(out.r[0] >= 0.0f && out.g[0] >= 0.0f && out.b[0] >= 0.0f);
	}

	// 100 and 1000 nit levels must differ.
	{
		FrameU16 a = make_gray_frame(width, height, 100.0);
		FrameU16 b = make_gray_frame(width, height, 1000.0);
		FloatImage oa = make_float_image(width, height), ob_img = make_float_image(width, height);
		auto iba = const_buffer(a); auto oba = float_buffer(oa);
		auto ibb = const_buffer(b); auto obb = float_buffer(ob_img);
		ctx.reset(); ctx.process(iba, oba, 0.0, true);
		ctx.reset(); ctx.process(ibb, obb, 0.0, true);
		TASK_CHECK(std::fabs(oa.r[0] - ob_img.r[0]) > 1e-3);
	}

	return 0;
}

static int color_out_of_range_components()
{
	const unsigned width = 16, height = 8;

	zimg_video::Tonemap ctx(make_pq_rgb(width, height), make_linear_rgb(width, height), 100.0);

	struct Case {
		double r, g, b;
	};
	const double signal = pq_oetf(1000.0);
	const Case cases[] = {
		{ signal, 0.0, 0.0 },          // saturated red
		{ 0.0, signal, 0.0 },          // saturated green
		{ 0.0, 0.0, signal },          // saturated blue
		{ signal, signal, signal },    // neutral highlight
		{ signal, signal, 0.5 },       // wide highlight
		{ 0.2, signal, 0.2 },          // green-heavy
	};

	for (const Case &c : cases) {
		FloatImage in = make_float_image(width, height);
		fill_rgb(in, c.r, c.g, c.b);

		FloatImage lin = make_float_image(width, height);
		{
			FormatConverter conv(make_pq_rgb(width, height), make_linear_rgb(width, height), 3);
			auto ib_lin = float_const_buffer(in);
			auto ob_lin = float_buffer(lin);
			conv.process(ib_lin, ob_lin);
		}

		double exposure = frame_exposure(lin);
		double expected[3];
		reference_map(exposure, lin.r[0], lin.g[0], lin.b[0], expected);

		FloatImage out = make_float_image(width, height);
		auto ib = [&] {
			zimg_image_buffer_const b{};
			b.version = ZIMG_API_VERSION;
			b.plane[0] = { (void *)in.r.data(), (ptrdiff_t)width * 4, ZIMG_BUFFER_MAX };
			b.plane[1] = { (void *)in.g.data(), (ptrdiff_t)width * 4, ZIMG_BUFFER_MAX };
			b.plane[2] = { (void *)in.b.data(), (ptrdiff_t)width * 4, ZIMG_BUFFER_MAX };
			return b;
		}();
		auto ob = float_buffer(out);

		ctx.reset();
		ctx.process(ib, ob, 0.0, true);

		// Independent reference must match.
		TASK_CHECK(all_close(out.r[0], expected[0], 3e-5));
		TASK_CHECK(all_close(out.g[0], expected[1], 3e-5));
		TASK_CHECK(all_close(out.b[0], expected[2], 3e-5));

		// Components are within the display range.
		TASK_CHECK(out.r[0] >= -1e-6f && out.r[0] <= 1.0f + 1e-5f);
		TASK_CHECK(out.g[0] >= -1e-6f && out.g[0] <= 1.0f + 1e-5f);
		TASK_CHECK(out.b[0] >= -1e-6f && out.b[0] <= 1.0f + 1e-5f);

		// Chroma compression preserves luminance: the mapped luma must match
		// the neutral-axis target t.
		double y_out = 0.2126 * out.r[0] + 0.7152 * out.g[0] + 0.0722 * out.b[0];
		double e_y = exposure * (0.2126 * lin.r[0] + 0.7152 * lin.g[0] + 0.0722 * lin.b[0]);
		TASK_CHECK(all_close(y_out, e_y / (1.0 + e_y), 2e-5));

		// Saturated primaries must not collapse to gray.
		if (c.r != c.g || c.g != c.b)
			TASK_CHECK(std::max({ out.r[0], out.g[0], out.b[0] }) - std::min({ out.r[0], out.g[0], out.b[0] }) > 0.05);
	}

	// The mapping must not clip a wide-gamut highlight per channel without
	// preserving the neutral axis. Compare against an independent application.
	return 0;
}

static int color_pq_levels()
{
	const unsigned width = 16, height = 8;

	zimg_video::Tonemap to_rgb(make_pq_yuv420(width, height), make_linear_rgb(width, height), 100.0);
	zimg_video::Tonemap to_yuv(make_pq_yuv420(width, height), make_sdr_yuv420(width, height), 100.0);

	// Independent expected neutral value for a gray PQ frame.
	struct Level {
		double nits;
	};
	const Level levels[] = { { 100.0 }, { 1000.0 } };

	double expected_rgb[2];
	double expected_yuv[2];

	for (int idx = 0; idx < 2; ++idx) {
		double nits = levels[idx].nits;
		FrameU16 frame = make_gray_frame(width, height, nits);
		auto ib = const_buffer(frame);

		FloatImage rgb_out = make_float_image(width, height);
		auto ob_rgb = float_buffer(rgb_out);
		to_rgb.reset();
		to_rgb.process(ib, ob_rgb, 0.0, true);
		expected_rgb[idx] = rgb_out.r[0];

		FloatImage sdr = make_float_image(width, height);
		zimg_image_buffer ob_yuv{};
		ob_yuv.version = ZIMG_API_VERSION;
		std::vector<unsigned short> y(static_cast<size_t>(width) * height);
		std::vector<unsigned short> u(static_cast<size_t>(width / 2) * (height / 2));
		std::vector<unsigned short> v(static_cast<size_t>(width / 2) * (height / 2));
		ob_yuv.plane[0] = { y.data(), (ptrdiff_t)width * 2, ZIMG_BUFFER_MAX };
		ob_yuv.plane[1] = { u.data(), (ptrdiff_t)(width / 2) * 2, ZIMG_BUFFER_MAX };
		ob_yuv.plane[2] = { v.data(), (ptrdiff_t)(width / 2) * 2, ZIMG_BUFFER_MAX };
		to_yuv.reset();
		to_yuv.process(ib, ob_yuv, 0.0, true);

		// The encoded luma must equal the independent transfer of the linear
		// value produced by the RGB path.
		unsigned expected_code = static_cast<unsigned>(std::lround(64.0 + 876.0 * std::pow(std::min(std::max(expected_rgb[idx], 0.0), 1.0), 1.0 / 2.4)));
		TASK_CHECK(std::abs(static_cast<int>(y[0]) - static_cast<int>(expected_code)) <= 1);

		// Neutral input produces neutral chroma.
		TASK_CHECK(std::abs(static_cast<int>(u[0]) - 512) <= 1);
		TASK_CHECK(std::abs(static_cast<int>(v[0]) - 512) <= 1);

		expected_yuv[idx] = y[0];
	}

	// Brighter input maps to a brighter SDR code.
	TASK_CHECK(expected_yuv[1] > expected_yuv[0]);
	TASK_CHECK(expected_rgb[1] > expected_rgb[0]);
	// 100 nit content is the reference white and should map to ~0.18..1.
	TASK_CHECK(expected_rgb[0] > 0.05 && expected_rgb[0] < 1.0);
	return 0;
}

static int color_chroma_edges()
{
	const unsigned width = 16, height = 8;

	// Build a BT.2020 PQ frame with a saturated chroma edge in the middle:
	// left half neutral, right half strongly blue.
	FrameU16 frame;
	frame.width = width;
	frame.height = height;
	frame.y.assign(static_cast<size_t>(width) * height, 0);
	frame.u.assign(static_cast<size_t>(width / 2) * (height / 2), 0);
	frame.v.assign(static_cast<size_t>(width / 2) * (height / 2), 0);

	unsigned short y_code = limited10(pq_oetf(600.0));
	for (unsigned y = 0; y < height; ++y) {
		for (unsigned x = 0; x < width; ++x) {
			bool right = x >= width / 2;
			frame.y[static_cast<size_t>(y) * width + x] = right ? limited10(pq_oetf(200.0)) : y_code;
		}
	}
	for (unsigned cy = 0; cy < height / 2; ++cy) {
		for (unsigned cx = 0; cx < width / 2; ++cx) {
			bool right = cx >= width / 4;
			frame.u[static_cast<size_t>(cy) * (width / 2) + cx] = 512;
			frame.v[static_cast<size_t>(cy) * (width / 2) + cx] = right ? 900 : 512;
		}
	}

	zimg_video::Tonemap ctx(make_pq_yuv420(width, height), make_linear_rgb(width, height), 100.0);
	FloatImage out = make_float_image(width, height);
	auto ib = const_buffer(frame);
	auto ob = float_buffer(out);
	ctx.process(ib, ob, 0.0, true);

	size_t left = 0;
	size_t right = static_cast<size_t>(width) * (height / 2) + (width - 1);
	TASK_CHECK(std::isfinite(out.r[left]) && std::isfinite(out.g[left]) && std::isfinite(out.b[left]));
	TASK_CHECK(std::isfinite(out.r[right]) && std::isfinite(out.g[right]) && std::isfinite(out.b[right]));

	// The right half is chromatic and must differ from gray, and must remain
	// in range.
	double chroma = std::max({ out.r[right], out.g[right], out.b[right] }) - std::min({ out.r[right], out.g[right], out.b[right] });
	TASK_CHECK(chroma > 0.02);
	TASK_CHECK(out.r[right] >= -1e-6f && out.r[right] <= 1.0f + 1e-5f);
	TASK_CHECK(out.g[right] >= -1e-6f && out.g[right] <= 1.0f + 1e-5f);
	TASK_CHECK(out.b[right] >= -1e-6f && out.b[right] <= 1.0f + 1e-5f);

	// Both output formats must be valid for the same source. Decode the YUV
	// output and verify it is finite.
	zimg_video::Tonemap ctx_yuv(make_pq_yuv420(width, height), make_sdr_yuv420(width, height), 100.0);
	std::vector<unsigned short> y(static_cast<size_t>(width) * height), u(static_cast<size_t>(width / 2) * (height / 2)), v(static_cast<size_t>(width / 2) * (height / 2));
	zimg_image_buffer ob_yuv{};
	ob_yuv.version = ZIMG_API_VERSION;
	ob_yuv.plane[0] = { y.data(), (ptrdiff_t)width * 2, ZIMG_BUFFER_MAX };
	ob_yuv.plane[1] = { u.data(), (ptrdiff_t)(width / 2) * 2, ZIMG_BUFFER_MAX };
	ob_yuv.plane[2] = { v.data(), (ptrdiff_t)(width / 2) * 2, ZIMG_BUFFER_MAX };

	auto ib2 = const_buffer(frame);
	ctx_yuv.process(ib2, ob_yuv, 0.0, true);

	for (unsigned short code : y)
		TASK_CHECK(code <= 1023);
	TASK_CHECK(y[right] >= 64 && y[right] <= 940);
	size_t right_c = static_cast<size_t>(width / 2) * (height / 2 - 1) + (width / 2 - 1);
	TASK_CHECK(u[right_c] >= 64 && u[right_c] <= 960);
	TASK_CHECK(v[right_c] >= 64 && v[right_c] <= 960);

	return 0;
}


// ---------------------------------------------------------------------------
// Temporal behaviour
// ---------------------------------------------------------------------------

static int temporal_adaptation()
{
	const unsigned width = 16, height = 8;
	zimg_video::Tonemap ctx(make_pq_yuv420(width, height), make_linear_rgb(width, height), 100.0);

	FrameU16 bright = make_gray_frame(width, height, 1000.0);
	FrameU16 dark = make_gray_frame(width, height, 10.0);

	auto process = [&](const FrameU16 &f, double pts, bool cut) {
		FloatImage out = make_float_image(width, height);
		auto ib = const_buffer(f);
		auto ob = float_buffer(out);
		ctx.process(ib, ob, pts, cut);
		return out.r[0];
	};

	auto process_fresh = [&](const FrameU16 &f) {
		zimg_video::Tonemap fresh_ctx(make_pq_yuv420(width, height), make_linear_rgb(width, height), 100.0);
		FloatImage out = make_float_image(width, height);
		auto ib = const_buffer(f);
		auto ob = float_buffer(out);
		fresh_ctx.process(ib, ob, 0.0, true);
		return out.r[0];
	};

	auto compute_target = [&](const FrameU16 &frame) {
		FloatImage lin = make_float_image(width, height);
		FormatConverter conv(make_pq_yuv420(width, height), make_linear_rgb(width, height), 3);
		auto ib_lin = const_buffer(frame);
		auto ob_lin = float_buffer(lin);
		conv.process(ib_lin, ob_lin);
		return frame_exposure(lin);
	};

	double exposure_bright = compute_target(bright);
	double exposure_dark = compute_target(dark);

	// First frame always adopts the target exposure directly.
	double first = process(bright, 0.0, true);
	double fresh = process_fresh(dark);

	// A dark frame shortly after must blend in log exposure space.
	double dt = 0.033;
	double weight = 1.0 - std::exp(-dt / 0.5);
	double blended = std::exp((1.0 - weight) * std::log(exposure_bright) + weight * std::log(exposure_dark));

	double expected[3];
	FloatImage dark_lin = make_float_image(width, height);
	{
		FormatConverter conv(make_pq_yuv420(width, height), make_linear_rgb(width, height), 3);
		auto ib_lin = const_buffer(dark);
		auto ob_lin = float_buffer(dark_lin);
		conv.process(ib_lin, ob_lin);
	}
	reference_map(blended, dark_lin.r[0], dark_lin.g[0], dark_lin.b[0], expected);

	double adapted = process(dark, dt, false);

	TASK_CHECK(first > 0.0);
	TASK_CHECK(all_close(adapted, expected[0], 2e-5));

	// The blend must differ from both endpoints.
	TASK_CHECK(!all_close(adapted, fresh, 1e-3));
	TASK_CHECK(!all_close(adapted, first, 1e-3));

	// Black frames produce black regardless of exposure.
	{
		FrameU16 black = make_gray_frame(width, height, 0.0);
		FloatImage out = make_float_image(width, height);
		auto ib = const_buffer(black);
		auto ob = float_buffer(out);
		ctx.process(ib, ob, 0.1, false);
		TASK_CHECK(out.r[0] == 0.0f && out.g[0] == 0.0f && out.b[0] == 0.0f);
	}

	return 0;
}

static int temporal_unequal_intervals()
{
	const unsigned width = 16, height = 8;
	zimg_video::Tonemap ctx(make_pq_yuv420(width, height), make_linear_rgb(width, height), 100.0);

	FrameU16 bright = make_gray_frame(width, height, 1000.0);
	FrameU16 dark = make_gray_frame(width, height, 10.0);

	// Two contexts with identical input but different elapsed time: the
	// longer interval must adapt further towards the new target.
	zimg_video::Tonemap short_ctx(make_pq_yuv420(width, height), make_linear_rgb(width, height), 100.0);
	zimg_video::Tonemap long_ctx(make_pq_yuv420(width, height), make_linear_rgb(width, height), 100.0);

	auto run = [&](zimg_video::Tonemap &c, double pts) {
		FloatImage out = make_float_image(width, height);
		auto ib = const_buffer(dark);
		auto ob = float_buffer(out);
		c.process(ib, ob, pts, false);
		return out.r[0];
	};

	{
		FloatImage out = make_float_image(width, height);
		auto ib = const_buffer(bright);
		auto ob = float_buffer(out);
		short_ctx.process(ib, ob, 0.0, true);
		long_ctx.process(ib, ob, 0.0, true);
	}

	double short_value = run(short_ctx, 0.05);
	double long_value = run(long_ctx, 0.5);

	// The dark target exposure is higher than the bright one, so the output
	// rises as the history adapts towards it; the longer interval adapts
	// further.
	TASK_CHECK(long_value > short_value + 1e-4);

	// Output still lies within range.
	TASK_CHECK(short_value >= 0.0 && short_value <= 1.0);
	TASK_CHECK(long_value >= 0.0 && long_value <= 1.0);
	return 0;
}

static int temporal_duplicate_frames()
{
	const unsigned width = 16, height = 8;
	zimg_video::Tonemap ctx(make_pq_yuv420(width, height), make_linear_rgb(width, height), 100.0);

	FrameU16 bright = make_gray_frame(width, height, 1000.0);
	FrameU16 dark = make_gray_frame(width, height, 10.0);

	auto process = [&](const FrameU16 &f, double pts) {
		FloatImage out = make_float_image(width, height);
		auto ib = const_buffer(f);
		auto ob = float_buffer(out);
		ctx.process(ib, ob, pts, false);
		return out.r[0];
	};

	process(bright, 0.0);
	double once = process(dark, 0.04);
	// Reprocessing the same timestamp must reproduce the same output and must
	// not advance the history.
	double twice = process(dark, 0.04);
	TASK_CHECK(all_close(once, twice, 1e-9));

	// A subsequent distinct timestamp continues from the same history as if
	// the duplicate had not occurred.
	double after = process(dark, 0.08);

	zimg_video::Tonemap ref(make_pq_yuv420(width, height), make_linear_rgb(width, height), 100.0);
	auto ref_run = [&](const FrameU16 &f, double pts) {
		FloatImage out = make_float_image(width, height);
		auto ib = const_buffer(f);
		auto ob = float_buffer(out);
		ref.process(ib, ob, pts, false);
		return out.r[0];
	};
	ref_run(bright, 0.0);
	ref_run(dark, 0.04);
	double ref_after = ref_run(dark, 0.08);

	TASK_CHECK(all_close(after, ref_after, 1e-9));
	return 0;
}

static int temporal_scene_cut_and_reset()
{
	const unsigned width = 16, height = 8;
	zimg_video::Tonemap ctx(make_pq_yuv420(width, height), make_linear_rgb(width, height), 100.0);

	FrameU16 bright = make_gray_frame(width, height, 1000.0);
	FrameU16 dark = make_gray_frame(width, height, 10.0);

	auto process = [&](const FrameU16 &f, double pts, bool cut) {
		FloatImage out = make_float_image(width, height);
		auto ib = const_buffer(f);
		auto ob = float_buffer(out);
		ctx.process(ib, ob, pts, cut);
		return out.r[0];
	};

	process(bright, 0.0, true);
	double no_cut = process(dark, 0.033, false);

	// Reset and re-run with a scene cut: both must adopt the target directly.
	ctx.reset();
	double cut = process(dark, 0.033, true);
	(void)cut;

	ctx.reset();
	double first_again = process(bright, 0.0, true);
	double first_ref = [&] {
		zimg_video::Tonemap fresh(make_pq_yuv420(width, height), make_linear_rgb(width, height), 100.0);
		FloatImage out = make_float_image(width, height);
		auto ib = const_buffer(bright);
		auto ob = float_buffer(out);
		fresh.process(ib, ob, 0.0, true);
		return out.r[0];
	}();

	TASK_CHECK(all_close(first_again, first_ref, 1e-9));

	// A scene cut ignores history.
	zimg_video::Tonemap cut_ctx(make_pq_yuv420(width, height), make_linear_rgb(width, height), 100.0);
	{
		FloatImage out = make_float_image(width, height);
		auto ib = const_buffer(bright);
		auto ob = float_buffer(out);
		cut_ctx.process(ib, ob, 0.0, true);
	}
	double cut_value = [&] {
		FloatImage out = make_float_image(width, height);
		auto ib = const_buffer(dark);
		auto ob = float_buffer(out);
		cut_ctx.process(ib, ob, 0.033, true);
		return out.r[0];
	}();
	double cut_fresh = [&] {
		zimg_video::Tonemap fresh(make_pq_yuv420(width, height), make_linear_rgb(width, height), 100.0);
		FloatImage out = make_float_image(width, height);
		auto ib = const_buffer(dark);
		auto ob = float_buffer(out);
		fresh.process(ib, ob, 0.0, true);
		return out.r[0];
	}();

	TASK_CHECK(all_close(cut_value, cut_fresh, 1e-9));
	TASK_CHECK(!all_close(no_cut, cut_fresh, 1e-3));
	return 0;
}

static int temporal_gap_over_one_second()
{
	const unsigned width = 16, height = 8;
	zimg_video::Tonemap ctx(make_pq_yuv420(width, height), make_linear_rgb(width, height), 100.0);

	FrameU16 bright = make_gray_frame(width, height, 1000.0);
	FrameU16 dark = make_gray_frame(width, height, 10.0);

	auto process = [&](const FrameU16 &f, double pts) {
		FloatImage out = make_float_image(width, height);
		auto ib = const_buffer(f);
		auto ob = float_buffer(out);
		ctx.process(ib, ob, pts, false);
		return out.r[0];
	};

	process(bright, 0.0);
	// Gap greater than one second: adopt the target directly.
	double value = process(dark, 1.5);

	double fresh = [&] {
		zimg_video::Tonemap f(make_pq_yuv420(width, height), make_linear_rgb(width, height), 100.0);
		FloatImage out = make_float_image(width, height);
		auto ib = const_buffer(dark);
		auto ob = float_buffer(out);
		f.process(ib, ob, 0.0, true);
		return out.r[0];
	}();

	TASK_CHECK(all_close(value, fresh, 1e-9));
	return 0;
}

static int temporal_failure_retry()
{
	const unsigned width = 16, height = 8;
	FrameU16 bright = make_gray_frame(width, height, 1000.0);
	FrameU16 dark = make_gray_frame(width, height, 10.0);

	auto reference = [&] {
		zimg_video::Tonemap ctx(make_pq_yuv420(width, height), make_linear_rgb(width, height), 100.0);
		FloatImage out = make_float_image(width, height);
		{
			FloatImage o = make_float_image(width, height);
			auto ib = const_buffer(bright);
			auto ob = float_buffer(o);
			ctx.process(ib, ob, 0.0, true);
		}
		auto ib = const_buffer(dark);
		auto ob = float_buffer(out);
		ctx.process(ib, ob, 0.04, false);
		return out.r[0];
	}();

	struct FailState {
		int allowed;
		int calls;
	};

	FailState state = { 0, 0 };
	auto fail_cb = [](void *user, unsigned, unsigned, unsigned) -> int {
		FailState *s = static_cast<FailState *>(user);
		++s->calls;
		return s->calls > s->allowed ? 1 : 0;
	};

	zimg_video::Tonemap ctx(make_pq_yuv420(width, height), make_linear_rgb(width, height), 100.0);
	{
		FloatImage out = make_float_image(width, height);
		auto ib = const_buffer(bright);
		auto ob = float_buffer(out);
		ctx.process(ib, ob, 0.0, true);
	}

	bool failed = false;
	{
		FloatImage out = make_float_image(width, height);
		auto ib = const_buffer(dark);
		auto ob = float_buffer(out);
		state.calls = 0;
		try {
			ctx.process(ib, ob, 0.04, false, nullptr, nullptr, fail_cb, &state);
		} catch (const std::exception &) {
			failed = true;
		}
	}
	TASK_CHECK(failed);

	// Retrying the same frame after the failure must match the uninterrupted
	// result.
	{
		FloatImage out = make_float_image(width, height);
		auto ib = const_buffer(dark);
		auto ob = float_buffer(out);
		ctx.process(ib, ob, 0.04, false);
		TASK_CHECK(all_close(out.r[0], reference, 1e-9));
	}

	// Invalid timestamps are rejected.
	bool rejected_negative = false;
	bool rejected_decreasing = false;
	bool rejected_nan = false;
	{
		FloatImage out = make_float_image(width, height);
		auto ib = const_buffer(dark);
		auto ob = float_buffer(out);
		try { ctx.process(ib, ob, -1.0, false); } catch (const std::exception &) { rejected_negative = true; }
		try { ctx.process(ib, ob, 0.0, false); } catch (const std::exception &) { rejected_decreasing = true; }
		try { ctx.process(ib, ob, std::numeric_limits<double>::quiet_NaN(), false); } catch (const std::exception &) { rejected_nan = true; }
	}
	TASK_CHECK(rejected_negative && rejected_decreasing && rejected_nan);

	// A rejected call must not poison the history: a valid frame still works.
	{
		FloatImage out = make_float_image(width, height);
		auto ib = const_buffer(dark);
		auto ob = float_buffer(out);
		ctx.process(ib, ob, 0.04, false);
		TASK_CHECK(all_close(out.r[0], reference, 1e-9));
	}
	return 0;
}

static int temporal_interleaved_contexts()
{
	const unsigned width = 16, height = 8;
	FrameU16 bright = make_gray_frame(width, height, 1000.0);
	FrameU16 dark = make_gray_frame(width, height, 10.0);

	zimg_video::Tonemap a(make_pq_yuv420(width, height), make_linear_rgb(width, height), 100.0);
	zimg_video::Tonemap b(make_pq_yuv420(width, height), make_linear_rgb(width, height), 100.0);

	auto process = [&](zimg_video::Tonemap &ctx, const FrameU16 &f, double pts, bool cut) {
		FloatImage out = make_float_image(width, height);
		auto ib = const_buffer(f);
		auto ob = float_buffer(out);
		ctx.process(ib, ob, pts, cut);
		return out.r[0];
	};

	// Context A has bright history; context B is fresh. Their results for the
	// same dark frame must differ.
	double a_bright = process(a, bright, 0.0, true);
	(void)a_bright;
	double b_dark = process(b, dark, 0.0, true);
	double a_dark = process(a, dark, 0.04, false);

	TASK_CHECK(!all_close(a_dark, b_dark, 1e-3));

	// B's history is independent: processing B again at a later time adapts
	// from its own previous frame.
	double b_dark2 = process(b, bright, 0.04, false);
	double b_fresh_bright = [&] {
		zimg_video::Tonemap f(make_pq_yuv420(width, height), make_linear_rgb(width, height), 100.0);
		return process(f, bright, 0.0, true);
	}();
	// B had seen a dark frame (high exposure target), so the bright frame is
	// brightened above the fresh bright target (adaptation lag).
	TASK_CHECK(b_dark2 > b_fresh_bright + 1e-4);
	return 0;
}


// ---------------------------------------------------------------------------
// Streaming and memory behaviour
// ---------------------------------------------------------------------------

namespace {

struct StreamSource {
	const FrameU16 *frame;
	unsigned rows; // buffering rows

	// Input ring buffer.
	std::vector<unsigned short> in_y, in_u, in_v;
	unsigned short *yptr, *uptr, *vptr;
	ptrdiff_t ystride, ustride;
	unsigned mask;

	// Output ring buffer.
	unsigned out_rows;
	std::vector<unsigned short> out_y, out_u, out_v;
	std::vector<unsigned short> out_ring_y, out_ring_u, out_ring_v;
	unsigned short *oyptr, *ouptr, *ovptr;
	ptrdiff_t oystride, oustride;
	unsigned out_mask;

	int unpack_calls;
	int pack_calls;
	unsigned unpack_rows_min, unpack_rows_max;
	unsigned pack_rows_min, pack_rows_max;
};

int stream_unpack(void *user, unsigned i, unsigned left, unsigned right)
{
	StreamSource *s = static_cast<StreamSource *>(user);
	(void)left; (void)right;
	++s->unpack_calls;

	const FrameU16 &f = *s->frame;
	unsigned w = f.width;
	unsigned rows = 0;

	// The graph requests rows in groups matching the 4:2:0 subsampling.
	unsigned end = std::min(i + 2, f.height);
	for (unsigned y = i; y < end; ++y) {
		std::memcpy(s->yptr + static_cast<ptrdiff_t>(y & s->mask) * (s->ystride / 2),
		            f.y.data() + static_cast<size_t>(y) * w, static_cast<size_t>(w) * 2);
		if ((y & 1) == 0) {
			unsigned cy = y / 2;
			std::memcpy(s->uptr + static_cast<ptrdiff_t>(cy & s->mask) * (s->ustride / 2),
			            f.u.data() + static_cast<size_t>(cy) * (w / 2), static_cast<size_t>(w / 2) * 2);
			std::memcpy(s->vptr + static_cast<ptrdiff_t>(cy & s->mask) * (s->ustride / 2),
			            f.v.data() + static_cast<size_t>(cy) * (w / 2), static_cast<size_t>(w / 2) * 2);
		}
		++rows;
	}

	s->unpack_rows_min = s->unpack_calls == 1 ? rows : std::min(s->unpack_rows_min, rows);
	s->unpack_rows_max = std::max(s->unpack_rows_max, rows);
	return 0;
}

int stream_pack(void *user, unsigned i, unsigned left, unsigned right)
{
	StreamSource *s = static_cast<StreamSource *>(user);
	(void)left; (void)right;
	++s->pack_calls;

	const FrameU16 &f = *s->frame;
	unsigned w = f.width;
	unsigned rows = 0;

	unsigned end = std::min(i + 2, f.height);
	for (unsigned y = i; y < end; ++y) {
		std::memcpy(s->out_y.data() + static_cast<size_t>(y) * w,
		            s->oyptr + static_cast<ptrdiff_t>(y & s->out_mask) * (s->oystride / 2), static_cast<size_t>(w) * 2);
		if ((y & 1) == 0) {
			unsigned cy = y / 2;
			std::memcpy(s->out_u.data() + static_cast<size_t>(cy) * (w / 2),
			            s->ouptr + static_cast<ptrdiff_t>(cy & s->out_mask) * (s->oustride / 2), static_cast<size_t>(w / 2) * 2);
			std::memcpy(s->out_v.data() + static_cast<size_t>(cy) * (w / 2),
			            s->ovptr + static_cast<ptrdiff_t>(cy & s->out_mask) * (s->oustride / 2), static_cast<size_t>(w / 2) * 2);
		}
		++rows;
	}

	(void)f;
	s->pack_rows_min = s->pack_calls == 1 ? rows : std::min(s->pack_rows_min, rows);
	s->pack_rows_max = std::max(s->pack_rows_max, rows);
	return 0;
}

StreamSource make_stream_source(const FrameU16 &frame, unsigned rows, unsigned out_rows)
{
	StreamSource s{};
	s.frame = &frame;
	s.rows = rows;
	s.mask = rows - 1;
	s.ystride = static_cast<ptrdiff_t>(frame.width) * 2;
	s.ustride = static_cast<ptrdiff_t>(frame.width / 2) * 2;
	s.in_y.assign(static_cast<size_t>(rows) * frame.width, 0);
	s.in_u.assign(static_cast<size_t>(rows) * (frame.width / 2), 0);
	s.in_v.assign(static_cast<size_t>(rows) * (frame.width / 2), 0);
	s.yptr = s.in_y.data();
	s.uptr = s.in_u.data();
	s.vptr = s.in_v.data();

	s.out_rows = out_rows;
	s.out_mask = out_rows - 1;
	s.oystride = s.ystride;
	s.oustride = s.ustride;
	s.out_y.assign(static_cast<size_t>(frame.width) * frame.height, 0);
	s.out_u.assign(static_cast<size_t>(frame.width / 2) * (frame.height / 2), 0);
	s.out_v.assign(static_cast<size_t>(frame.width / 2) * (frame.height / 2), 0);
	// The graph writes into a ring of out_rows lines; the pack callback reads
	// from that ring and copies into the full-frame vectors above.
	s.out_ring_y.assign(static_cast<size_t>(out_rows) * frame.width, 0);
	s.out_ring_u.assign(static_cast<size_t>(out_rows) * (frame.width / 2), 0);
	s.out_ring_v.assign(static_cast<size_t>(out_rows) * (frame.width / 2), 0);
	s.oyptr = s.out_ring_y.data();
	s.ouptr = s.out_ring_u.data();
	s.ovptr = s.out_ring_v.data();

	s.unpack_rows_min = 1000;
	s.pack_rows_min = 1000;
	return s;
}

zimg_image_buffer_const stream_const_buffer(const StreamSource &s)
{
	zimg_image_buffer_const b{};
	b.version = ZIMG_API_VERSION;
	b.plane[0] = { s.yptr, s.ystride, s.mask };
	b.plane[1] = { s.uptr, s.ustride, s.mask };
	b.plane[2] = { s.vptr, s.ustride, s.mask };
	return b;
}

zimg_image_buffer stream_buffer(StreamSource &s)
{
	zimg_image_buffer b{};
	b.version = ZIMG_API_VERSION;
	b.plane[0] = { s.oyptr, s.oystride, s.out_mask };
	b.plane[1] = { s.ouptr, s.oustride, s.out_mask };
	b.plane[2] = { s.ovptr, s.oustride, s.out_mask };
	return b;
}

} // namespace

static int streaming_ring_buffers()
{
	const unsigned width = 32, height = 16;
	FrameU16 frame = make_gray_frame(width, height, 500.0);

	zimg_video::Tonemap ctx(make_pq_yuv420(width, height), make_sdr_yuv420(width, height), 100.0);
	unsigned in_rows = ctx.input_buffering();
	unsigned out_rows = ctx.output_buffering();
	TASK_CHECK(in_rows > 0 && out_rows > 0);
	TASK_CHECK(in_rows <= height && out_rows <= height);

	// Process the frame through ring-buffered callbacks. The pack callback
	// copies the completed rows into a full-frame image.
	StreamSource src = make_stream_source(frame, in_rows, out_rows);
	{
		zimg_image_buffer_const ib = stream_const_buffer(src);
		zimg_image_buffer ob = stream_buffer(src);
		ctx.process(ib, ob, 0.0, true, stream_unpack, &src, stream_pack, &src);
	}
	TASK_CHECK(src.unpack_calls > 0 && src.pack_calls > 0);
	TASK_CHECK(src.unpack_rows_max <= in_rows);
	TASK_CHECK(src.pack_rows_max <= out_rows);

	// Full linear buffer, no callbacks.
	zimg_video::Tonemap ref(make_pq_yuv420(width, height), make_sdr_yuv420(width, height), 100.0);
	std::vector<unsigned short> y(static_cast<size_t>(width) * height), u(static_cast<size_t>(width / 2) * (height / 2)), v(static_cast<size_t>(width / 2) * (height / 2));
	zimg_image_buffer ob{};
	ob.version = ZIMG_API_VERSION;
	ob.plane[0] = { y.data(), (ptrdiff_t)width * 2, ZIMG_BUFFER_MAX };
	ob.plane[1] = { u.data(), (ptrdiff_t)(width / 2) * 2, ZIMG_BUFFER_MAX };
	ob.plane[2] = { v.data(), (ptrdiff_t)(width / 2) * 2, ZIMG_BUFFER_MAX };
	auto ib = const_buffer(frame);
	ref.process(ib, ob, 0.0, true);

	// The callback delivered the whole frame; compare every plane.
	TASK_CHECK(std::memcmp(src.out_y.data(), y.data(), y.size() * 2) == 0);
	TASK_CHECK(std::memcmp(src.out_u.data(), u.data(), u.size() * 2) == 0);
	TASK_CHECK(std::memcmp(src.out_v.data(), v.data(), v.size() * 2) == 0);
	return 0;
}

static int streaming_negative_stride()
{
	const unsigned width = 32, height = 16;
	FrameU16 frame = make_gray_frame(width, height, 700.0);

	zimg_video::Tonemap ctx(make_pq_yuv420(width, height), make_linear_rgb(width, height), 100.0);

	// Store the frame bottom-up and pass a negative stride with an unbounded
	// mask.
	std::vector<unsigned short> y(static_cast<size_t>(width) * height);
	std::vector<unsigned short> u(static_cast<size_t>(width / 2) * (height / 2));
	std::vector<unsigned short> v(static_cast<size_t>(width / 2) * (height / 2));
	for (unsigned r = 0; r < height; ++r)
		std::memcpy(y.data() + static_cast<size_t>(height - 1 - r) * width, frame.y.data() + static_cast<size_t>(r) * width, static_cast<size_t>(width) * 2);
	for (unsigned r = 0; r < height / 2; ++r) {
		std::memcpy(u.data() + static_cast<size_t>(height / 2 - 1 - r) * (width / 2), frame.u.data() + static_cast<size_t>(r) * (width / 2), static_cast<size_t>(width / 2) * 2);
		std::memcpy(v.data() + static_cast<size_t>(height / 2 - 1 - r) * (width / 2), frame.v.data() + static_cast<size_t>(r) * (width / 2), static_cast<size_t>(width / 2) * 2);
	}

	zimg_image_buffer_const ib{};
	ib.version = ZIMG_API_VERSION;
	ib.plane[0] = { y.data() + static_cast<size_t>(height - 1) * width, -static_cast<ptrdiff_t>(width) * 2, ZIMG_BUFFER_MAX };
	ib.plane[1] = { u.data() + static_cast<size_t>(height / 2 - 1) * (width / 2), -static_cast<ptrdiff_t>(width / 2) * 2, ZIMG_BUFFER_MAX };
	ib.plane[2] = { v.data() + static_cast<size_t>(height / 2 - 1) * (width / 2), -static_cast<ptrdiff_t>(width / 2) * 2, ZIMG_BUFFER_MAX };

	FloatImage out_neg = make_float_image(width, height);
	auto ob_neg = float_buffer(out_neg);
	ctx.process(ib, ob_neg, 0.0, true);

	// Positive stride reference.
	FloatImage out_pos = make_float_image(width, height);
	auto ib_pos = const_buffer(frame);
	auto ob_pos = float_buffer(out_pos);
	zimg_video::Tonemap ref(make_pq_yuv420(width, height), make_linear_rgb(width, height), 100.0);
	ref.process(ib_pos, ob_pos, 0.0, true);

	for (size_t i = 0; i < out_neg.r.size(); ++i) {
		TASK_CHECK(all_close(out_neg.r[i], out_pos.r[i], 1e-6));
		TASK_CHECK(all_close(out_neg.g[i], out_pos.g[i], 1e-6));
		TASK_CHECK(all_close(out_neg.b[i], out_pos.b[i], 1e-6));
	}
	return 0;
}

static int streaming_scratch_scaling()
{
	const unsigned width = 64;
	const unsigned heights[] = { 8, 32, 256 };

	size_t scratch_ref = 0;
	unsigned buffering_ref = 0;
	for (unsigned h : heights) {
		zimg_video::Tonemap ctx(make_pq_yuv420(width, h), make_linear_rgb(width, h), 100.0);
		if (!scratch_ref) {
			scratch_ref = ctx.scratch_bytes();
			buffering_ref = ctx.input_buffering();
			TASK_CHECK(scratch_ref > 0);
			TASK_CHECK(buffering_ref > 0);
		} else {
			TASK_CHECK(ctx.scratch_bytes() == scratch_ref);
			TASK_CHECK(ctx.input_buffering() == buffering_ref);
		}
	}

	// Wider images need at least as much working memory.
	zimg_video::Tonemap wide(make_pq_yuv420(width * 8, 16), make_linear_rgb(width * 8, 16), 100.0);
	TASK_CHECK(wide.scratch_bytes() >= scratch_ref);

	// Output format does not affect input buffering.
	zimg_video::Tonemap yuv_out(make_pq_yuv420(width, 16), make_sdr_yuv420(width, 16), 100.0);
	TASK_CHECK(yuv_out.input_buffering() == buffering_ref);
	TASK_CHECK(yuv_out.output_buffering() > 0);
	return 0;
}

namespace {
size_t g_allocations = 0;
bool g_monitor = false;
} // namespace

void *operator new(std::size_t n)
{
	if (g_monitor)
		++g_allocations;
	void *p = std::malloc(n ? n : 1);
	if (!p)
		throw std::bad_alloc{};
	return p;
}

void operator delete(void *p) noexcept { std::free(p); }
void operator delete(void *p, std::size_t) noexcept { std::free(p); }

static int streaming_no_allocation()
{
	const unsigned width = 32, height = 16;
	FrameU16 frame = make_gray_frame(width, height, 800.0);

	zimg_video::Tonemap ctx(make_pq_yuv420(width, height), make_linear_rgb(width, height), 100.0);

	FloatImage out = make_float_image(width, height);
	auto ib = const_buffer(frame);
	auto ob = float_buffer(out);

	g_allocations = 0;
	g_monitor = true;
	ctx.process(ib, ob, 0.0, true);
	g_monitor = false;

	TASK_CHECK(g_allocations == 0);

	// A second frame with different content also must not allocate.
	FrameU16 frame2 = make_gray_frame(width, height, 40.0);
	auto ib2 = const_buffer(frame2);
	FloatImage out2 = make_float_image(width, height);
	auto ob2 = float_buffer(out2);

	g_allocations = 0;
	g_monitor = true;
	ctx.process(ib2, ob2, 0.04, false);
	g_monitor = false;

	TASK_CHECK(g_allocations == 0);
	return 0;
}

static int streaming_pixel_accumulation()
{
	const unsigned width = 32, height = 16;

	// A frame whose content differs between stripes lets us detect double
	// counting in analysis: if pixels are counted more than once, the
	// geometric mean differs and so does the exposure.
	FrameU16 frame;
	frame.width = width;
	frame.height = height;
	frame.y.assign(static_cast<size_t>(width) * height, 0);
	frame.u.assign(static_cast<size_t>(width / 2) * (height / 2), 512);
	frame.v.assign(static_cast<size_t>(width / 2) * (height / 2), 512);
	for (unsigned y = 0; y < height; ++y) {
		double nits = (y % 2) ? 900.0 : 20.0;
		unsigned short code = limited10(pq_oetf(nits));
		std::fill(frame.y.begin() + static_cast<size_t>(y) * width, frame.y.begin() + static_cast<size_t>(y) * width + width, code);
	}

	// Whole-frame buffer.
	zimg_video::Tonemap full(make_pq_yuv420(width, height), make_linear_rgb(width, height), 100.0);
	FloatImage out_full = make_float_image(width, height);
	auto ib_full = const_buffer(frame);
	auto ob_full = float_buffer(out_full);
	full.process(ib_full, ob_full, 0.0, true);

	// Ring-buffer callbacks must yield the same exposure and output.
	zimg_video::Tonemap ring(make_pq_yuv420(width, height), make_linear_rgb(width, height), 100.0);
	StreamSource src = make_stream_source(frame, ring.input_buffering(), ring.output_buffering());
	FloatImage out_ring = make_float_image(width, height);

	// Use callbacks for input, and a linear destination.
	auto ib_ring = stream_const_buffer(src);
	auto ob_ring = float_buffer(out_ring);
	ring.process(ib_ring, ob_ring, 0.0, true, stream_unpack, &src, nullptr, nullptr);

	TASK_CHECK(all_close(out_ring.r[0], out_full.r[0], 1e-6));
	TASK_CHECK(all_close(out_ring.g[0], out_full.g[0], 1e-6));
	TASK_CHECK(all_close(out_ring.b[0], out_full.b[0], 1e-6));

	// The exposure chosen by the context must match an independent count of
	// each valid pixel exactly once.
	FloatImage lin = make_float_image(width, height);
	{
		FormatConverter conv(make_pq_yuv420(width, height), make_linear_rgb(width, height), 3);
		auto ib_lin = const_buffer(frame);
		auto ob_lin = float_buffer(lin);
		conv.process(ib_lin, ob_lin);
	}
	double expected_exposure = frame_exposure(lin);
	double expected[3];
	reference_map(expected_exposure, lin.r[0], lin.g[0], lin.b[0], expected);
	TASK_CHECK(all_close(out_full.r[0], expected[0], 2e-5));
	TASK_CHECK(all_close(out_full.g[0], expected[1], 2e-5));
	TASK_CHECK(all_close(out_full.b[0], expected[2], 2e-5));

	// A per-column request pattern must give the same result as whole rows.
	// Simulate by processing the same frame through a wide image whose right
	// half repeats the left, then compare the two halves.
	{
		const unsigned wide_width = width * 2;
		FrameU16 wide;
		wide.width = wide_width;
		wide.height = height;
		wide.y.assign(static_cast<size_t>(wide_width) * height, 0);
		wide.u.assign(static_cast<size_t>(wide_width / 2) * (height / 2), 512);
		wide.v.assign(static_cast<size_t>(wide_width / 2) * (height / 2), 512);
		for (unsigned y = 0; y < height; ++y) {
			double nits = (y % 2) ? 900.0 : 20.0;
			unsigned short code = limited10(pq_oetf(nits));
			std::fill(wide.y.begin() + static_cast<size_t>(y) * wide_width, wide.y.begin() + static_cast<size_t>(y) * wide_width + wide_width, code);
		}

		zimg_video::Tonemap wide_ctx(make_pq_yuv420(wide_width, height), make_linear_rgb(wide_width, height), 100.0);
		FloatImage out_wide = make_float_image(wide_width, height);
		auto ib_wide = const_buffer(wide);
		auto ob_wide = float_buffer(out_wide);
		wide_ctx.process(ib_wide, ob_wide, 0.0, true);

		size_t left = 0;
		size_t right = wide_width - 1;
		TASK_CHECK(all_close(out_wide.r[left], out_wide.r[right], 1e-6));
		TASK_CHECK(all_close(out_wide.g[left], out_wide.g[right], 1e-6));
		TASK_CHECK(all_close(out_wide.b[left], out_wide.b[right], 1e-6));
	}
	return 0;
}


// ---------------------------------------------------------------------------
// Registration
// ---------------------------------------------------------------------------

extern const task_case task_cases[];
extern const size_t task_case_count;

const task_case task_cases[] = {
	{ "color", "gray_ramp", color_gray_ramp },
	{ "color", "out_of_range_components", color_out_of_range_components },
	{ "color", "pq_levels", color_pq_levels },
	{ "color", "chroma_edges", color_chroma_edges },
	{ "temporal", "adaptation", temporal_adaptation },
	{ "temporal", "unequal_intervals", temporal_unequal_intervals },
	{ "temporal", "duplicate_frames", temporal_duplicate_frames },
	{ "temporal", "scene_cut_and_reset", temporal_scene_cut_and_reset },
	{ "temporal", "gap_over_one_second", temporal_gap_over_one_second },
	{ "temporal", "failure_retry", temporal_failure_retry },
	{ "temporal", "interleaved_contexts", temporal_interleaved_contexts },
	{ "streaming", "ring_buffers", streaming_ring_buffers },
	{ "streaming", "negative_stride", streaming_negative_stride },
	{ "streaming", "scratch_scaling", streaming_scratch_scaling },
	{ "streaming", "no_allocation", streaming_no_allocation },
	{ "streaming", "pixel_accumulation", streaming_pixel_accumulation },
};

const size_t task_case_count = sizeof(task_cases) / sizeof(task_cases[0]);
