// z.lib example code for the temporal HDR to SDR tone mapping API.
//
// Generates a short synthetic BT.2020 PQ sequence, tone maps it to BT.709
// linear RGB with temporal exposure adaptation, and writes the result as a
// binary PPM image showing the last frame.

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <stdexcept>
#include <vector>

#include "api/zimg.h"
#include "api/zimg_video.hpp"

namespace {

constexpr unsigned WIDTH = 128;
constexpr unsigned HEIGHT = 96;
constexpr unsigned NUM_FRAMES = 4;

// SMPTE ST.2084 inverse EOTF.
double pq_encode(double nits)
{
	const double m1 = 0.1593017578125;
	const double m2 = 78.84375;
	const double c1 = 0.8359375;
	const double c2 = 18.8515625;
	const double c3 = 18.6875;

	double L = std::max(nits, 0.0) / 10000.0;
	double Lm = std::pow(L, m1);
	return std::pow((c1 + c2 * Lm) / (1.0 + c3 * Lm), m2);
}

unsigned short limited10(double normalized)
{
	double v = 64.0 + 876.0 * normalized;
	return static_cast<unsigned short>(std::lround(std::min(std::max(v, 0.0), 1023.0)));
}

// Linear BT.709 RGB encoded into BT.709 10-bit limited-range YUV, matching the
// encoding used by the production path.
void rgb_to_yuv709(double r, double g, double b, unsigned short *y, unsigned short *u, unsigned short *v)
{
	double er = std::pow(std::max(r, 0.0), 1.0 / 2.4);
	double eg = std::pow(std::max(g, 0.0), 1.0 / 2.4);
	double eb = std::pow(std::max(b, 0.0), 1.0 / 2.4);

	double luma = 0.2126 * er + 0.7152 * eg + 0.0722 * eb;
	double cb = (eb - luma) / 1.8556;
	double cr = (er - luma) / 1.5748;

	*y = limited10(luma);
	*u = limited10(cb * 0.5 + 0.5);
	*v = limited10(cr * 0.5 + 0.5);
}

struct Frame {
	std::vector<unsigned short> y;
	std::vector<unsigned short> u;
	std::vector<unsigned short> v;
};

zimg_image_format source_format()
{
	zimg_image_format fmt{};
	zimg_image_format_default(&fmt, ZIMG_API_VERSION);
	fmt.width = WIDTH;
	fmt.height = HEIGHT;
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

zimg_image_format destination_format()
{
	zimg_image_format fmt{};
	zimg_image_format_default(&fmt, ZIMG_API_VERSION);
	fmt.width = WIDTH;
	fmt.height = HEIGHT;
	fmt.pixel_type = ZIMG_PIXEL_FLOAT;
	fmt.color_family = ZIMG_COLOR_RGB;
	fmt.matrix_coefficients = ZIMG_MATRIX_RGB;
	fmt.transfer_characteristics = ZIMG_TRANSFER_LINEAR;
	fmt.color_primaries = ZIMG_PRIMARIES_BT709;
	fmt.depth = 32;
	fmt.pixel_range = ZIMG_RANGE_FULL;
	return fmt;
}

// Build a frame with a moving bright highlight over a dim background, with
// slowly varying luminance so that the temporal adaptation is exercised.
Frame make_frame(unsigned index)
{
	Frame frame;
	frame.y.assign(static_cast<size_t>(WIDTH) * HEIGHT, 0);
	frame.u.assign(static_cast<size_t>(WIDTH / 2) * (HEIGHT / 2), 0);
	frame.v.assign(static_cast<size_t>(WIDTH / 2) * (HEIGHT / 2), 0);

	for (unsigned i = 0; i < HEIGHT; ++i) {
		double step = static_cast<double>(i) / HEIGHT;
		// Background luminance rises over the sequence.
		double background_nits = 20.0 + 180.0 * step * (1.0 + index * 0.25);

		for (unsigned j = 0; j < WIDTH; ++j) {
			double x = static_cast<double>(j) / WIDTH;
			double y = static_cast<double>(i) / HEIGHT;

			// A diagonal band of very bright, slightly colored highlights.
			double dx = x - (0.25 + 0.15 * index);
			double dy = y - (0.5 + 0.1 * std::sin(index * 1.0));
			double band = std::exp(-(dx * dx + dy * dy) * 40.0);

			double nits = background_nits + band * (1000.0 + 300.0 * index);
			double signal = pq_encode(nits);

			frame.y[static_cast<size_t>(i) * WIDTH + j] = limited10(signal);
		}
	}

	for (unsigned i = 0; i < HEIGHT / 2; ++i) {
		for (unsigned j = 0; j < WIDTH / 2; ++j) {
			double x = static_cast<double>(j) / (WIDTH / 2);
			double y = static_cast<double>(i) / (HEIGHT / 2);
			double dx = x - (0.25 + 0.15 * index);
			double dy = y - (0.5 + 0.1 * std::sin(index * 1.0));
			double band = std::exp(-(dx * dx + dy * dy) * 10.0);

			// Slight blue tint in the highlight.
			size_t pos = static_cast<size_t>(i) * (WIDTH / 2) + j;
			frame.u[pos] = limited10(0.5 + band * 0.15);
			frame.v[pos] = limited10(0.5 + band * 0.05);
		}
	}

	return frame;
}

zimg_image_buffer_const source_buffer(const Frame &frame)
{
	zimg_image_buffer_const buf{};
	buf.version = ZIMG_API_VERSION;
	buf.plane[0] = { (void *)frame.y.data(), static_cast<ptrdiff_t>(WIDTH) * 2, ZIMG_BUFFER_MAX };
	buf.plane[1] = { (void *)frame.u.data(), static_cast<ptrdiff_t>(WIDTH / 2) * 2, ZIMG_BUFFER_MAX };
	buf.plane[2] = { (void *)frame.v.data(), static_cast<ptrdiff_t>(WIDTH / 2) * 2, ZIMG_BUFFER_MAX };
	return buf;
}

zimg_image_buffer destination_buffer(std::vector<float> &r, std::vector<float> &g, std::vector<float> &b)
{
	zimg_image_buffer buf{};
	buf.version = ZIMG_API_VERSION;
	buf.plane[0] = { r.data(), static_cast<ptrdiff_t>(WIDTH) * 4, ZIMG_BUFFER_MAX };
	buf.plane[1] = { g.data(), static_cast<ptrdiff_t>(WIDTH) * 4, ZIMG_BUFFER_MAX };
	buf.plane[2] = { b.data(), static_cast<ptrdiff_t>(WIDTH) * 4, ZIMG_BUFFER_MAX };
	return buf;
}

void write_ppm(const char *path, const std::vector<float> &r, const std::vector<float> &g, const std::vector<float> &b)
{
	std::FILE *fp = std::fopen(path, "wb");
	if (!fp)
		throw std::runtime_error{ "cannot open output file" };

	std::fprintf(fp, "P6\n%u %u\n255\n", WIDTH, HEIGHT);
	for (size_t i = 0; i < r.size(); ++i) {
		unsigned char px[3];
		px[0] = static_cast<unsigned char>(std::lround(255.0 * std::min(std::max(r[i], 0.0f), 1.0f)));
		px[1] = static_cast<unsigned char>(std::lround(255.0 * std::min(std::max(g[i], 0.0f), 1.0f)));
		px[2] = static_cast<unsigned char>(std::lround(255.0 * std::min(std::max(b[i], 0.0f), 1.0f)));
		std::fwrite(px, 1, 3, fp);
	}

	std::fclose(fp);
}

} // namespace


int main()
{
	try {
		zimg_video::Tonemap tonemap{ source_format(), destination_format(), 100.0 };

		std::vector<float> r(static_cast<size_t>(WIDTH) * HEIGHT), g(r.size()), b(r.size());

		double frame_time = 1.0 / 24.0;

		for (unsigned index = 0; index < NUM_FRAMES; ++index) {
			Frame frame = make_frame(index);
			auto src = source_buffer(frame);
			auto dst = destination_buffer(r, g, b);

			// The first frame is the start of a scene.
			tonemap.process(src, dst, index * frame_time, index == 0);

			// Each processed frame must contain meaningful variation, not a
			// constant (clipped) image.
			float min_value = r[0], max_value = r[0];
			for (size_t i = 0; i < r.size(); ++i) {
				float value = 0.2126f * r[i] + 0.7152f * g[i] + 0.0722f * b[i];
				if (!std::isfinite(value))
					throw std::runtime_error{ "non-finite pixel produced" };
				min_value = std::min(min_value, value);
				max_value = std::max(max_value, value);
			}
			if (max_value - min_value < 1e-3)
				throw std::runtime_error{ "output frame is constant" };
		}

		write_ppm(".task-build/video_sdr.ppm", r, g, b);

		std::printf("VIDEO_TONEMAP_DEMO frames=%u\n", NUM_FRAMES);
	} catch (const std::exception &e) {
		std::fprintf(stderr, "error: %s\n", e.what());
		return 1;
	}

	return 0;
}
