// Task test suite for the three-input temporal deinterlacing graph.
//
// Registers the pixels / pipeline / buffering groups consumed by
// task_support/driver.c. The driver supplies main(); this file only defines
// task_cases and task_case_count and uses TASK_CHECK for assertions.

#include "task_support/check.h"

#include <zimg.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <new>
#include <thread>
#include <vector>

namespace {

/* -------------------------------------------------------------------------- */
/* Small aligned planar image helpers                                          */
/* -------------------------------------------------------------------------- */

struct Plane {
	unsigned w = 0;
	unsigned h = 0;
	unsigned bps = 1;
	unsigned pitch = 0; // bytes per row, 64-byte aligned
	void *data = nullptr;

	~Plane() { std::free(data); }
	Plane() = default;
	Plane(const Plane &) = delete;
	Plane &operator=(const Plane &) = delete;
	Plane(Plane &&other) noexcept
		: w(other.w), h(other.h), bps(other.bps), pitch(other.pitch), data(other.data)
	{
		other.data = nullptr;
	}
	Plane &operator=(Plane &&other) noexcept
	{
		if (this != &other) {
			std::free(data);
			w = other.w;
			h = other.h;
			bps = other.bps;
			pitch = other.pitch;
			data = other.data;
			other.data = nullptr;
		}
		return *this;
	}

	int get(unsigned y, unsigned x) const
	{
		if (bps == 1)
			return static_cast<const uint8_t *>(data)[static_cast<size_t>(y) * pitch + x];
		return static_cast<const uint16_t *>(data)[(static_cast<size_t>(y) * pitch) / 2 + x];
	}

	void set(unsigned y, unsigned x, int v)
	{
		if (bps == 1)
			static_cast<uint8_t *>(data)[static_cast<size_t>(y) * pitch + x] = static_cast<uint8_t>(v);
		else
			static_cast<uint16_t *>(data)[(static_cast<size_t>(y) * pitch) / 2 + x] = static_cast<uint16_t>(v);
	}

	void fill_byte(unsigned char c) { std::memset(data, c, static_cast<size_t>(pitch) * h + 64); }
};

struct Frame {
	Plane plane[3];

	Frame() = default;
	Frame(const Frame &) = delete;
	Frame &operator=(const Frame &) = delete;
	Frame(Frame &&) = default;
	Frame &operator=(Frame &&) = default;
};

void alloc_plane(Plane &pl, unsigned w, unsigned h, unsigned bps)
{
	pl.w = w;
	pl.h = h;
	pl.bps = bps;
	pl.pitch = static_cast<unsigned>((static_cast<size_t>(w) * bps + 63U) & ~static_cast<size_t>(63U));
	const size_t bytes = static_cast<size_t>(pl.pitch) * h + 64;
	void *ptr = nullptr;
	if (posix_memalign(&ptr, 64, bytes) != 0)
		std::abort();
	pl.data = ptr;
	std::memset(ptr, 0xCC, bytes);
}

// A full YUV frame; subsampling applies to planes 1 and 2.
Frame make_frame(unsigned w, unsigned h, unsigned bps, unsigned subsample_w = 0, unsigned subsample_h = 0)
{
	Frame f;
	for (unsigned p = 0; p < 3; ++p) {
		const unsigned pw = p == 0 ? w : (w >> subsample_w);
		const unsigned ph = p == 0 ? h : (h >> subsample_h);
		alloc_plane(f.plane[p], pw, ph, bps);
	}
	return f;
}

void *alloc_tmp(size_t n)
{
	void *ptr = nullptr;
	if (posix_memalign(&ptr, 64, n ? n : 64) != 0)
		std::abort();
	return ptr;
}

int clamp_col(int x, unsigned w)
{
	if (x < 0)
		return 0;
	if (static_cast<unsigned>(x) >= w)
		return static_cast<int>(w) - 1;
	return x;
}

int abs_i(int x) { return x < 0 ? -x : x; }

/* -------------------------------------------------------------------------- */
/* Independent integer reference of the fixed temporal rule                   */
/* -------------------------------------------------------------------------- */

constexpr int REF_D_ORDER[5] = { 0, -1, 1, -2, 2 };

void ref_neighbors(unsigned h, unsigned field, unsigned y, int &a, int &b)
{
	if ((y & 1U) == field) {
		a = static_cast<int>(y);
		b = static_cast<int>(y);
	} else {
		a = (y >= 1) ? static_cast<int>(y) - 1 : static_cast<int>(y) + 1;
		b = (y + 1 < h) ? static_cast<int>(y) + 1 : static_cast<int>(y) - 1;
	}
}

// Writes the reconstructed progressive frame into out (must be a full 4:4:4
// frame with the same dimensions and sample type as the inputs).
void reference_temporal(const Frame &prev, const Frame &cur, const Frame &next, Frame &out,
                        unsigned field, unsigned threshold8, unsigned depth)
{
	const unsigned w = prev.plane[0].w;
	const unsigned h = prev.plane[0].h;
	const int threshold = static_cast<int>(threshold8) << (depth == 10 ? 2 : 0);

	for (unsigned y = 0; y < h; ++y) {
		int a, b;
		ref_neighbors(h, field, y, a, b);
		const bool selected = ((y & 1U) == field);

		for (unsigned x = 0; x < w; ++x) {
			const int xi = static_cast<int>(x);

			const int m0 = abs_i(prev.plane[0].get(y, x) - next.plane[0].get(y, x));
			const int m1 = abs_i(cur.plane[0].get(a, x) - prev.plane[0].get(a, x));
			const int m2 = abs_i(cur.plane[0].get(b, x) - next.plane[0].get(b, x));
			const int motion = std::max(m0, std::max(m1, m2));

			unsigned code = 0;
			int d = 0;

			if (motion > threshold) {
				int best_cost = std::numeric_limits<int>::max();
				int best_k = 0;
				for (int k = 0; k < 5; ++k) {
					const int cand = REF_D_ORDER[k];
					int cost = 0;
					for (int j = -1; j <= 1; ++j) {
						const int x1 = clamp_col(xi + j - cand, w);
						const int x2 = clamp_col(xi + j + cand, w);
						cost += abs_i(cur.plane[0].get(a, x1) - cur.plane[0].get(b, x2));
					}
					if (cost < best_cost) {
						best_cost = cost;
						best_k = k;
					}
				}
				code = static_cast<unsigned>(best_k) + 1;
				d = REF_D_ORDER[best_k];
			}

			for (unsigned p = 0; p < 3; ++p) {
				if (selected || code == 0) {
					out.plane[p].set(y, x, cur.plane[p].get(y, x));
				} else {
					const int xa = clamp_col(xi - d, w);
					const int xb = clamp_col(xi + d, w);
					const int avg = (cur.plane[p].get(a, xa) + cur.plane[p].get(b, xb) + 1) >> 1;
					out.plane[p].set(y, x, avg);
				}
			}
		}
	}
}

/* -------------------------------------------------------------------------- */
/* zimg format / buffer helpers                                                */
/* -------------------------------------------------------------------------- */

zimg_image_format make_format(unsigned w, unsigned h, zimg_pixel_type_e pt, unsigned depth,
                              zimg_color_family_e family = ZIMG_COLOR_YUV,
                              unsigned subsample_w = 0, unsigned subsample_h = 0,
                              zimg_pixel_range_e range = ZIMG_RANGE_FULL,
                              zimg_matrix_coefficients_e matrix = ZIMG_MATRIX_UNSPECIFIED)
{
	zimg_image_format f;
	zimg_image_format_default(&f, ZIMG_API_VERSION);
	f.width = w;
	f.height = h;
	f.pixel_type = pt;
	f.depth = depth;
	f.subsample_w = subsample_w;
	f.subsample_h = subsample_h;
	f.color_family = family;
	f.pixel_range = range;
	f.matrix_coefficients = matrix;
	f.transfer_characteristics = ZIMG_TRANSFER_UNSPECIFIED;
	f.color_primaries = ZIMG_PRIMARIES_UNSPECIFIED;
	f.field_parity = ZIMG_FIELD_PROGRESSIVE;
	f.chroma_location = ZIMG_CHROMA_CENTER;
	return f;
}

zimg_graph_builder_params make_params(zimg_resample_filter_e luma = ZIMG_RESIZE_BILINEAR,
                                      zimg_resample_filter_e uv = ZIMG_RESIZE_BILINEAR)
{
	zimg_graph_builder_params p;
	zimg_graph_builder_params_default(&p, ZIMG_API_VERSION);
	p.resample_filter = luma;
	p.filter_param_a = NAN;
	p.filter_param_b = NAN;
	p.resample_filter_uv = uv;
	p.filter_param_a_uv = NAN;
	p.filter_param_b_uv = NAN;
	p.dither_type = ZIMG_DITHER_NONE;
	p.cpu_type = ZIMG_CPU_NONE;
	return p;
}

zimg_image_buffer_const const_buffer(const Frame &f)
{
	zimg_image_buffer_const b{};
	b.version = ZIMG_API_VERSION;
	for (int p = 0; p < 3; ++p) {
		b.plane[p].data = f.plane[p].data;
		b.plane[p].stride = static_cast<ptrdiff_t>(f.plane[p].pitch);
		b.plane[p].mask = ZIMG_BUFFER_MAX;
	}
	return b;
}

zimg_image_buffer mutable_buffer(Frame &f)
{
	zimg_image_buffer b{};
	b.version = ZIMG_API_VERSION;
	for (int p = 0; p < 3; ++p) {
		b.plane[p].data = f.plane[p].data;
		b.plane[p].stride = static_cast<ptrdiff_t>(f.plane[p].pitch);
		b.plane[p].mask = ZIMG_BUFFER_MAX;
	}
	return b;
}

zimg_temporal_graph *build_temporal(const zimg_image_format &src, const zimg_image_format &dst,
                                    const zimg_graph_builder_params &par, unsigned field, unsigned threshold)
{
	zimg_temporal_graph *g = nullptr;
	const zimg_error_code_e e = zimg_temporal_graph_build(&src, &dst, &par, field, threshold, &g);
	if (e != ZIMG_ERROR_SUCCESS || !g) {
		char msg[512] = {};
		zimg_get_last_error(msg, sizeof(msg));
		std::fprintf(stderr, "zimg_temporal_graph_build failed e=%d: %s\n", static_cast<int>(e), msg);
		return nullptr;
	}
	return g;
}

// Runs a temporal graph with full-frame, mask=MAX buffers and NULL callbacks.
zimg_error_code_e run_full(const zimg_temporal_graph *g, const Frame &prev, const Frame &cur,
                           const Frame &next, Frame &out, void *tmp)
{
	const zimg_image_buffer_const bp[3] = { const_buffer(prev), const_buffer(cur), const_buffer(next) };
	zimg_image_buffer ob = mutable_buffer(out);
	return zimg_temporal_graph_process(g, &bp[0], &bp[1], &bp[2], &ob, tmp,
	                                   nullptr, nullptr, nullptr, nullptr,
	                                   nullptr, nullptr, nullptr, nullptr);
}

bool frames_equal(const Frame &a, const Frame &b, const char *tag, unsigned max_print = 8)
{
	bool ok = true;
	unsigned printed = 0;
	for (int p = 0; p < 3; ++p) {
		if (a.plane[p].w != b.plane[p].w || a.plane[p].h != b.plane[p].h || a.plane[p].bps != b.plane[p].bps) {
			std::fprintf(stderr, "%s: plane %d geometry mismatch\n", tag, p);
			task_check(0, "frame geometry", __FILE__, __LINE__);
			return false;
		}
		for (unsigned y = 0; y < a.plane[p].h; ++y) {
			for (unsigned x = 0; x < a.plane[p].w; ++x) {
				const int va = a.plane[p].get(y, x);
				const int vb = b.plane[p].get(y, x);
				task_check(va == vb, "sample equality", __FILE__, __LINE__);
				if (va != vb) {
					ok = false;
					if (printed < max_print) {
						std::fprintf(stderr, "%s mismatch p=%d x=%u y=%u got=%d exp=%d\n",
						             tag, p, x, y, va, vb);
						++printed;
					}
				}
			}
		}
	}
	return ok;
}

// Checks that the 0xCC canary padding inside every row was not overwritten.
bool padding_canaries_intact(const Frame &f)
{
	bool ok = true;
	for (int p = 0; p < 3; ++p) {
		const Plane &pl = f.plane[p];
		const unsigned valid_bytes = pl.w * pl.bps;
		for (unsigned y = 0; y < pl.h; ++y) {
			const unsigned char *row = static_cast<const unsigned char *>(pl.data) + static_cast<size_t>(y) * pl.pitch;
			for (unsigned k = valid_bytes; k < pl.pitch; ++k) {
				if (row[k] != 0xCC) {
					std::fprintf(stderr, "canary overwritten p=%d y=%u byte=%u value=0x%02X\n", p, y, k, row[k]);
					task_check(0, "padding canary", __FILE__, __LINE__);
					ok = false;
					return ok;
				}
			}
		}
	}
	return ok;
}

// Thread-safe comparison variant: counts mismatches and prints coordinates
// without touching the driver's global check counter.
unsigned frames_mismatch_count(const Frame &a, const Frame &b, const char *tag, unsigned max_print = 8)
{
	unsigned mismatches = 0;
	unsigned printed = 0;
	for (int p = 0; p < 3; ++p) {
		if (a.plane[p].w != b.plane[p].w || a.plane[p].h != b.plane[p].h || a.plane[p].bps != b.plane[p].bps) {
			std::fprintf(stderr, "%s: plane %d geometry mismatch\n", tag, p);
			return 1u + mismatches;
		}
		for (unsigned y = 0; y < a.plane[p].h; ++y) {
			for (unsigned x = 0; x < a.plane[p].w; ++x) {
				const int va = a.plane[p].get(y, x);
				const int vb = b.plane[p].get(y, x);
				if (va != vb) {
					++mismatches;
					if (printed < max_print) {
						std::fprintf(stderr, "%s mismatch p=%d x=%u y=%u ref=%d out=%d\n",
						             tag, p, x, y, va, vb);
						++printed;
					}
				}
			}
		}
	}
	return mismatches;
}

bool padding_canaries_intact_quiet(const Frame &f, const char *tag)
{
	for (int p = 0; p < 3; ++p) {
		const Plane &pl = f.plane[p];
		const unsigned valid_bytes = pl.w * pl.bps;
		for (unsigned y = 0; y < pl.h; ++y) {
			const unsigned char *row = static_cast<const unsigned char *>(pl.data) + static_cast<size_t>(y) * pl.pitch;
			for (unsigned k = valid_bytes; k < pl.pitch; ++k) {
				if (row[k] != 0xCC) {
					std::fprintf(stderr, "%s: canary overwritten p=%d y=%u byte=%u value=0x%02X\n",
					             tag, p, y, k, row[k]);
					return false;
				}
			}
		}
	}
	return true;
}

/* -------------------------------------------------------------------------- */
/* Deterministic non-flat three-frame video generator                          */
/* -------------------------------------------------------------------------- */

// Rich integer pattern: moving diagonal edge plus independent chroma texture.
void generate_video(Frame &prev, Frame &cur, Frame &next, unsigned depth, unsigned seed_shift)
{
	const unsigned w = prev.plane[0].w;
	const unsigned h = prev.plane[0].h;
	const int maxv = depth == 10 ? 1023 : 255;
	const int scale = depth == 10 ? 4 : 1; // keep 8-bit-shaped variation visible at 10 bits

	for (unsigned y = 0; y < h; ++y) {
		for (unsigned x = 0; x < w; ++x) {
			const int diagonal = ((static_cast<int>(x) + 2 * static_cast<int>(y) + seed_shift) % 9) < 4 ? 1 : 0;
			const int ybase = (40 + diagonal * 150 + static_cast<int>(x) * 3 + static_cast<int>(y) * 5) * scale;
			prev.plane[0].set(y, x, std::min(maxv, ybase + 10 * scale));
			cur.plane[0].set(y, x, std::min(maxv, ybase + 34 * scale));
			next.plane[0].set(y, x, std::min(maxv, ybase + 58 * scale));

			const int ubase = (110 + static_cast<int>(x) * 7 - static_cast<int>(y) * 3 + 17) * scale;
			const int vbase = (170 - static_cast<int>(x) * 5 + static_cast<int>(y) * 6 + 29) * scale;
			prev.plane[1].set(y, x, std::min(maxv, ubase + 3 * scale));
			cur.plane[1].set(y, x, std::min(maxv, ubase + 9 * scale));
			next.plane[1].set(y, x, std::min(maxv, ubase + 15 * scale));
			prev.plane[2].set(y, x, std::min(maxv, vbase + 4 * scale));
			cur.plane[2].set(y, x, std::min(maxv, vbase + 12 * scale));
			next.plane[2].set(y, x, std::min(maxv, vbase + 20 * scale));
		}
	}
}

/* -------------------------------------------------------------------------- */
/* Ring-buffer callback infrastructure                                         */
/* -------------------------------------------------------------------------- */

struct RequestLog {
	std::vector<unsigned> rows[3];
	std::vector<std::pair<unsigned, unsigned>> spans[3];
};

struct RingUser {
	int source = 0;
	const Frame *full = nullptr;
	unsigned mask = 0;
	unsigned ring_pitch = 0;
	void *ring[3] = { nullptr, nullptr, nullptr };
	RequestLog *log = nullptr;
	std::atomic<int> fail{ 0 };
	unsigned fail_calls = 0;
	unsigned calls = 0;
};

int ring_unpack_callback(void *user, unsigned i, unsigned left, unsigned right)
{
	RingUser *u = static_cast<RingUser *>(user);
	if (u->fail.load(std::memory_order_relaxed)) {
		++u->fail_calls;
		return 1;
	}

	u->log->rows[u->source].push_back(i);
	u->log->spans[u->source].push_back({ left, right });

	for (int p = 0; p < 3; ++p) {
		const Plane &src_pl = u->full->plane[p];
		const unsigned slot = i & u->mask;
		unsigned char *dst = static_cast<unsigned char *>(u->ring[p]) + static_cast<size_t>(slot) * u->ring_pitch;
		const unsigned char *src = static_cast<const unsigned char *>(src_pl.data)
		                          + static_cast<size_t>(i) * src_pl.pitch
		                          + static_cast<size_t>(left) * src_pl.bps;
		std::memcpy(dst + static_cast<size_t>(left) * src_pl.bps,
		            src, static_cast<size_t>(right - left) * src_pl.bps);
	}
	++u->calls;
	return 0;
}

struct PackUser {
	Frame *dst = nullptr;
	unsigned mask = 0;
	unsigned ring_pitch = 0;
	const void *ring[3] = { nullptr, nullptr, nullptr };
	std::atomic<int> fail{ 0 };
	unsigned fail_calls = 0;
};

int ring_pack_callback(void *user, unsigned i, unsigned left, unsigned right)
{
	PackUser *u = static_cast<PackUser *>(user);
	if (u->fail.load(std::memory_order_relaxed)) {
		++u->fail_calls;
		return 1;
	}
	for (int p = 0; p < 3; ++p) {
		const Plane &dst_pl = u->dst->plane[p];
		const unsigned slot = i & u->mask;
		const unsigned char *src = static_cast<const unsigned char *>(u->ring[p])
		                         + static_cast<size_t>(slot) * u->ring_pitch;
		unsigned char *dst = static_cast<unsigned char *>(dst_pl.data) + static_cast<size_t>(i) * dst_pl.pitch;
		std::memcpy(dst + static_cast<size_t>(left) * dst_pl.bps,
		            src + static_cast<size_t>(left) * dst_pl.bps,
		            static_cast<size_t>(right - left) * dst_pl.bps);
	}
	return 0;
}

// Allocates one minimal ring per source plane and fills the zimg buffers.
struct RingSources {
	unsigned need[3] = { 0, 0, 0 };
	std::vector<void *> mem;
	zimg_image_buffer_const buf[3]{};
	RingUser users[3];
	RequestLog log;

	~RingSources() { for (void *p : mem) std::free(p); }
};

bool setup_ring_sources(RingSources &rs, zimg_temporal_graph *g, const Frame frames[3])
{
	if (zimg_temporal_graph_get_input_buffering(g, rs.need) != ZIMG_ERROR_SUCCESS)
		return false;

	for (unsigned f = 0; f < 3; ++f) {
		const unsigned rows = rs.need[f];
		if (rows == 0 || rows > 1024)
			return false;
		rs.users[f].source = static_cast<int>(f);
		rs.users[f].full = &frames[f];
		rs.users[f].mask = rows - 1;
		rs.users[f].log = &rs.log;
		rs.users[f].ring_pitch = frames[f].plane[0].pitch;

		rs.buf[f].version = ZIMG_API_VERSION;
		for (int p = 0; p < 3; ++p) {
			void *mem = nullptr;
			const size_t bytes = static_cast<size_t>(frames[f].plane[p].pitch) * rows + 64;
			if (posix_memalign(&mem, 64, bytes) != 0)
				return false;
			rs.mem.push_back(mem);
			rs.users[f].ring[p] = mem;
			rs.buf[f].plane[p].data = mem;
			rs.buf[f].plane[p].stride = static_cast<ptrdiff_t>(frames[f].plane[p].pitch);
			rs.buf[f].plane[p].mask = rs.users[f].mask;
		}
	}
	return true;
}

/* -------------------------------------------------------------------------- */
/* Allocation interception for the no-alloc-during-process check              */
/* -------------------------------------------------------------------------- */

std::atomic<long> g_new_calls{ 0 };
std::atomic<bool> g_count_new{ false };

} // namespace

// Strong overrides interpose the C++ allocations of the statically linked
// library objects as well. The counting gate stays off except around the
// measured process call.
void *operator new(std::size_t n)
{
	if (g_count_new.load(std::memory_order_relaxed))
		g_new_calls.fetch_add(1, std::memory_order_relaxed);
	void *p = std::malloc(n ? n : 1);
	if (!p)
		throw std::bad_alloc();
	return p;
}

void *operator new[](std::size_t n)
{
	return ::operator new(n);
}

void operator delete(void *p) noexcept { std::free(p); }
void operator delete[](void *p) noexcept { std::free(p); }
void operator delete(void *p, std::size_t) noexcept { std::free(p); }
void operator delete[](void *p, std::size_t) noexcept { std::free(p); }

namespace {

/* -------------------------------------------------------------------------- */
/* pixels group                                                                */
/* -------------------------------------------------------------------------- */

// Runs the new graph with an identity 444 destination and compares the full
// output against the independent reference. Returns false on any mismatch.
bool pixel_graph_check(const Frame &prev, const Frame &cur, const Frame &next,
                       unsigned field, unsigned threshold, unsigned depth,
                       const Frame &ref, Frame &out, const char *tag)
{
	const unsigned w = prev.plane[0].w;
	const unsigned h = prev.plane[0].h;
	const zimg_pixel_type_e pt = prev.plane[0].bps == 1 ? ZIMG_PIXEL_BYTE : ZIMG_PIXEL_WORD;

	const zimg_image_format src = make_format(w, h, pt, depth);
	const zimg_image_format dst = src;
	const zimg_graph_builder_params par = make_params(ZIMG_RESIZE_POINT, ZIMG_RESIZE_POINT);

	zimg_temporal_graph *g = build_temporal(src, dst, par, field, threshold);
	if (!g)
		return false;

	size_t tmp_size = 0;
	if (zimg_temporal_graph_get_tmp_size(g, &tmp_size) != ZIMG_ERROR_SUCCESS) {
		zimg_temporal_graph_free(g);
		return false;
	}
	void *tmp = alloc_tmp(tmp_size);

	const zimg_error_code_e e = run_full(g, prev, cur, next, out, tmp);
	std::free(tmp);
	zimg_temporal_graph_free(g);

	if (e != ZIMG_ERROR_SUCCESS) {
		char msg[512] = {};
		zimg_get_last_error(msg, sizeof(msg));
		std::fprintf(stderr, "%s: process failed e=%d: %s\n", tag, static_cast<int>(e), msg);
		return false;
	}

	const bool pixels_ok = frames_equal(ref, out, tag);
	const bool canaries_ok = padding_canaries_intact(out);
	if (!canaries_ok)
		std::fprintf(stderr, "%s: output padding canaries damaged\n", tag);
	return pixels_ok && canaries_ok;
}

int case_pixels_static_weave_byte(void)
{
	const unsigned w = 32, h = 16;
	Frame prev = make_frame(w, h, 1);
	Frame cur = make_frame(w, h, 1);
	Frame next = make_frame(w, h, 1);
	generate_video(prev, cur, next, 8, 0);
	// Static triple: all three frames are identical non-flat content.
	for (int p = 0; p < 3; ++p)
		std::memcpy(cur.plane[p].data, prev.plane[p].data, static_cast<size_t>(prev.plane[p].pitch) * h);
	next = make_frame(w, h, 1);
	for (int p = 0; p < 3; ++p)
		std::memcpy(next.plane[p].data, prev.plane[p].data, static_cast<size_t>(prev.plane[p].pitch) * h);

	for (unsigned field = 0; field < 2; ++field) {
		Frame ref = make_frame(w, h, 1);
		reference_temporal(prev, cur, next, ref, field, 0, 8);
		Frame out = make_frame(w, h, 1);
		TASK_CHECK(pixel_graph_check(prev, cur, next, field, 0, 8, ref, out, "static_byte"));
		// Static weaving must reproduce current exactly, selected rows included.
		TASK_CHECK(frames_equal(cur, out, "static_byte==current"));
	}
	return 0;
}

int case_pixels_static_weave_word10(void)
{
	const unsigned w = 24, h = 12;
	Frame prev = make_frame(w, h, 2);
	Frame cur = make_frame(w, h, 2);
	Frame next = make_frame(w, h, 2);
	generate_video(prev, cur, next, 10, 3);
	for (int p = 0; p < 3; ++p) {
		std::memcpy(cur.plane[p].data, prev.plane[p].data, static_cast<size_t>(prev.plane[p].pitch) * h);
		std::memcpy(next.plane[p].data, prev.plane[p].data, static_cast<size_t>(prev.plane[p].pitch) * h);
	}

	for (unsigned field = 0; field < 2; ++field) {
		Frame ref = make_frame(w, h, 2);
		reference_temporal(prev, cur, next, ref, field, 12, 10);
		Frame out = make_frame(w, h, 2);
		TASK_CHECK(pixel_graph_check(prev, cur, next, field, 12, 10, ref, out, "static_word10"));
		TASK_CHECK(frames_equal(cur, out, "static_word10==current"));
		// Values above 255 must survive the integer path.
		bool high_seen = false;
		for (unsigned y = 0; y < h && !high_seen; ++y)
			for (unsigned x = 0; x < w; ++x)
				if (out.plane[0].get(y, x) > 255) { high_seen = true; break; }
		TASK_CHECK(high_seen);
	}
	return 0;
}

int case_pixels_generated_motion_byte(void)
{
	const unsigned w = 40, h = 20;
	Frame prev = make_frame(w, h, 1);
	Frame cur = make_frame(w, h, 1);
	Frame next = make_frame(w, h, 1);
	generate_video(prev, cur, next, 8, 5);

	for (unsigned field = 0; field < 2; ++field) {
		for (unsigned thr : { 0U, 4U, 16U }) {
			Frame ref = make_frame(w, h, 1);
			reference_temporal(prev, cur, next, ref, field, thr, 8);
			Frame out = make_frame(w, h, 1);
			char tag[64];
			std::snprintf(tag, sizeof(tag), "gen_byte f=%u t=%u", field, thr);
			TASK_CHECK(pixel_graph_check(prev, cur, next, field, thr, 8, ref, out, tag));
		}
	}
	return 0;
}

int case_pixels_generated_motion_word10(void)
{
	const unsigned w = 36, h = 18;
	Frame prev = make_frame(w, h, 2);
	Frame cur = make_frame(w, h, 2);
	Frame next = make_frame(w, h, 2);
	generate_video(prev, cur, next, 10, 7);

	for (unsigned field = 0; field < 2; ++field) {
		Frame ref = make_frame(w, h, 2);
		reference_temporal(prev, cur, next, ref, field, 2, 10); // effective threshold 8
		Frame out = make_frame(w, h, 2);
		TASK_CHECK(pixel_graph_check(prev, cur, next, field, 2, 10, ref, out, "gen_word10"));
	}
	return 0;
}

// Threshold equality: M == T must take the static branch; M == T+1 moves.
int case_pixels_threshold_equality(void)
{
	const unsigned w = 8, h = 8;

	// 8-bit: target complement pixel (x=3,y=1), field=0 -> a=0, b=2.
	{
		Frame prev = make_frame(w, h, 1);
		Frame cur = make_frame(w, h, 1);
		Frame next = make_frame(w, h, 1);

		// Set all samples to a quiet background first.
		for (unsigned y = 0; y < h; ++y)
			for (unsigned x = 0; x < w; ++x)
				for (int p = 0; p < 3; ++p) {
					prev.plane[p].set(y, x, 100);
					cur.plane[p].set(y, x, 100);
					next.plane[p].set(y, x, 100);
				}

		// M at (3,1): term1 = |P(1,3)-N(1,3)| = 0;
		// term2 = |C(0,3)-P(0,3)| = |110-100| = 10;
		// term3 = |C(2,3)-N(2,3)| = 0.  M == 10.
		cur.plane[0].set(0, 3, 110);
		prev.plane[0].set(0, 3, 100);
		cur.plane[0].set(2, 3, 100);
		next.plane[0].set(2, 3, 100);
		cur.plane[0].set(1, 3, 77); // static-branch value at the missing pixel

		Frame ref10 = make_frame(w, h, 1);
		reference_temporal(prev, cur, next, ref10, 0, 10, 8);
		Frame out10 = make_frame(w, h, 1);
		TASK_CHECK(pixel_graph_check(prev, cur, next, 0, 10, 8, ref10, out10, "thr_eq_8bit_T10"));
		TASK_CHECK(out10.plane[0].get(1, 3) == 77); // equality -> adopt current

		Frame ref9 = make_frame(w, h, 1);
		reference_temporal(prev, cur, next, ref9, 0, 9, 8);
		Frame out9 = make_frame(w, h, 1);
		TASK_CHECK(pixel_graph_check(prev, cur, next, 0, 9, 8, ref9, out9, "thr_eq_8bit_T9"));
		TASK_CHECK(out9.plane[0].get(1, 3) == ref9.plane[0].get(1, 3));
		TASK_CHECK(ref9.plane[0].get(1, 3) != 77); // strictly over threshold moves
	}

	// 10-bit: threshold param 4 -> effective 16; engineer M == 16 with samples > 255.
	{
		Frame prev = make_frame(w, h, 2);
		Frame cur = make_frame(w, h, 2);
		Frame next = make_frame(w, h, 2);
		for (unsigned y = 0; y < h; ++y)
			for (unsigned x = 0; x < w; ++x)
				for (int p = 0; p < 3; ++p) {
					prev.plane[p].set(y, x, 400);
					cur.plane[p].set(y, x, 400);
					next.plane[p].set(y, x, 400);
				}

		cur.plane[0].set(0, 3, 300);
		prev.plane[0].set(0, 3, 284); // diff 16 == 4 << 2
		cur.plane[0].set(1, 3, 500);

		Frame ref = make_frame(w, h, 2);
		reference_temporal(prev, cur, next, ref, 0, 4, 10);
		Frame out = make_frame(w, h, 2);
		TASK_CHECK(pixel_graph_check(prev, cur, next, 0, 4, 10, ref, out, "thr_eq_10bit_T16"));
		TASK_CHECK(out.plane[0].get(1, 3) == 500); // M == threshold is still static
	}
	return 0;
}

// Explicit direction tie with the fixed candidate order 0,-1,1,-2,2.
int case_pixels_direction_tie(void)
{
	const unsigned w = 12, h = 10;
	Frame prev = make_frame(w, h, 1);
	Frame cur = make_frame(w, h, 1);
	Frame next = make_frame(w, h, 1);

	// Ramp rows for target complement y=3 (field 0): a=2, b=4, target x=6.
	// A[x] = 10*x, B[x] = 110 - 10*x. Cost(d=0) == cost(d=-1) == cost(d=-2)
	// at the target pixel (all 50), while d=+1/+2 cost 90. The first candidate
	// in iteration order, d=0, must win; the output is the d=0 average 55.
	for (unsigned x = 0; x < w; ++x) {
		cur.plane[0].set(2, x, 10 * static_cast<int>(x));
		cur.plane[0].set(4, x, 110 - 10 * static_cast<int>(x));
	}
	// Make M large at (6,3) so the moving branch is taken.
	for (unsigned y = 0; y < h; ++y)
		for (unsigned x = 0; x < w; ++x) {
			prev.plane[0].set(y, x, 0);
			next.plane[0].set(y, x, 255);
			cur.plane[0].set(y, x, cur.plane[0].get(y, x)); // keep ramp rows, default rest
		}
	// Restore the ramp rows after the default loop.
	for (unsigned x = 0; x < w; ++x) {
		cur.plane[0].set(2, x, 10 * static_cast<int>(x));
		cur.plane[0].set(4, x, 110 - 10 * static_cast<int>(x));
	}
	// Give chroma neutral constant values so chroma cannot influence anything.
	for (unsigned y = 0; y < h; ++y)
		for (unsigned x = 0; x < w; ++x)
			for (int p = 1; p < 3; ++p) {
				prev.plane[p].set(y, x, 128);
				cur.plane[p].set(y, x, 128);
				next.plane[p].set(y, x, 128);
			}

	Frame ref = make_frame(w, h, 1);
	reference_temporal(prev, cur, next, ref, 0, 0, 8);
	Frame out = make_frame(w, h, 1);
	TASK_CHECK(pixel_graph_check(prev, cur, next, 0, 0, 8, ref, out, "direction_tie"));
	TASK_CHECK(out.plane[0].get(3, 6) == 55); // d=0 won the multi-way tie

	// The reference independently chooses the same tie winner.
	int best_cost = std::numeric_limits<int>::max();
	int best_k = 0;
	const int xi = 6, y = 3, a = 2, b = 4;
	for (int k = 0; k < 5; ++k) {
		const int d = REF_D_ORDER[k];
		int cost = 0;
		for (int j = -1; j <= 1; ++j) {
			const int x1 = clamp_col(xi + j - d, w);
			const int x2 = clamp_col(xi + j + d, w);
			cost += abs_i(cur.plane[0].get(a, x1) - cur.plane[0].get(b, x2));
		}
		if (cost < best_cost) { best_cost = cost; best_k = k; }
	}
	TASK_CHECK(best_k == 0);
	return 0;
}

// Minimum dimensions and boundary clamping for both field selections.
int case_pixels_boundaries(void)
{
	const unsigned sizes[][2] = { { 4, 4 }, { 5, 6 }, { 8, 4 } };
	for (const auto &sz : sizes) {
		const unsigned w = sz[0], h = sz[1];
		Frame prev = make_frame(w, h, 1);
		Frame cur = make_frame(w, h, 1);
		Frame next = make_frame(w, h, 1);
		generate_video(prev, cur, next, 8, w + h);

		for (unsigned field = 0; field < 2; ++field) {
			Frame ref = make_frame(w, h, 1);
			reference_temporal(prev, cur, next, ref, field, 3, 8);
			Frame out = make_frame(w, h, 1);
			char tag[64];
			std::snprintf(tag, sizeof(tag), "boundary %ux%u f=%u", w, h, field);
			TASK_CHECK(pixel_graph_check(prev, cur, next, field, 3, 8, ref, out, tag));

			// Selected rows must be untouched at every boundary row.
			for (unsigned y = 0; y < h; ++y) {
				if ((y & 1U) != field)
					continue;
				for (int p = 0; p < 3; ++p)
					for (unsigned x = 0; x < w; ++x)
						TASK_CHECK(out.plane[p].get(y, x) == cur.plane[p].get(y, x));
			}
		}
	}
	return 0;
}

// Luma is static across time; chroma carries strong motion. A correct
// implementation judges motion/direction from luma only and copies current
// chroma verbatim.
int case_pixels_chroma_only_motion(void)
{
	const unsigned w = 16, h = 8;
	Frame prev = make_frame(w, h, 1);
	Frame cur = make_frame(w, h, 1);
	Frame next = make_frame(w, h, 1);

	// Identical luma in all three frames (but non-flat across rows/columns).
	for (unsigned y = 0; y < h; ++y)
		for (unsigned x = 0; x < w; ++x)
			prev.plane[0].set(y, x, (x * 11 + y * 37) & 255);
	for (unsigned y = 0; y < h; ++y)
		for (unsigned x = 0; x < w; ++x) {
			cur.plane[0].set(y, x, prev.plane[0].get(y, x));
			next.plane[0].set(y, x, prev.plane[0].get(y, x));
		}

	// Strong, differing chroma textures in time and between planes.
	for (unsigned y = 0; y < h; ++y)
		for (unsigned x = 0; x < w; ++x) {
			prev.plane[1].set(y, x, (x * 17 + y * 5 + 10) & 255);
			cur.plane[1].set(y, x, (x * 17 + y * 5 + 90) & 255);
			next.plane[1].set(y, x, (x * 17 + y * 5 + 170) & 255);
			prev.plane[2].set(y, x, (x * 23 + y * 11 + 200) & 255);
			cur.plane[2].set(y, x, (x * 23 + y * 11 + 40) & 255);
			next.plane[2].set(y, x, (x * 23 + y * 11 + 120) & 255);
		}

	Frame ref = make_frame(w, h, 1);
	reference_temporal(prev, cur, next, ref, 0, 0, 8);
	Frame out = make_frame(w, h, 1);
	TASK_CHECK(pixel_graph_check(prev, cur, next, 0, 0, 8, ref, out, "chroma_only_motion"));

	// Explicit requirement: chroma output is exactly current chroma.
	for (int p = 1; p < 3; ++p)
		for (unsigned y = 0; y < h; ++y)
			for (unsigned x = 0; x < w; ++x)
				TASK_CHECK(out.plane[p].get(y, x) == cur.plane[p].get(y, x));
	for (unsigned y = 0; y < h; ++y)
		for (unsigned x = 0; x < w; ++x)
			TASK_CHECK(out.plane[0].get(y, x) == cur.plane[0].get(y, x));
	return 0;
}

// The luma decision picks d=0 at a target pixel while chroma patterns would
// independently pick a different direction; all planes must reuse the luma d.
int case_pixels_luma_direction_shared_chroma(void)
{
	const unsigned w = 12, h = 10;
	Frame prev = make_frame(w, h, 1);
	Frame cur = make_frame(w, h, 1);
	Frame next = make_frame(w, h, 1);

	// Luma: same ramp as the tie case so (y=3,x=6) chooses d=0 with value 55.
	for (unsigned x = 0; x < w; ++x) {
		cur.plane[0].set(2, x, 10 * static_cast<int>(x));
		cur.plane[0].set(4, x, 110 - 10 * static_cast<int>(x));
	}
	for (unsigned y = 0; y < h; ++y)
		for (unsigned x = 0; x < w; ++x) {
			prev.plane[0].set(y, x, 0);
			next.plane[0].set(y, x, 255);
			if (y != 2 && y != 4)
				cur.plane[0].set(y, x, (x * 5 + y * 13) & 255);
		}
	for (unsigned x = 0; x < w; ++x) {
		cur.plane[0].set(2, x, 10 * static_cast<int>(x));
		cur.plane[0].set(4, x, 110 - 10 * static_cast<int>(x));
	}

	// Chroma U/V rows a=2/b=4 are crafted shifted motifs whose own cost
	// landscapes have a UNIQUE shifted winner (U: d=+1, V: d=-1), neither
	// equal to the luma winner d=0 at the target pixel. A chroma-driven
	// direction would therefore produce a clearly different sample.
	const int u_a[w] = { 10, 20, 30, 40, 50, 200, 60, 70, 80, 90, 100, 110 };
	const int u_b[w] = { 240, 245, 10, 20, 30, 40, 50, 200, 60, 70, 80, 90 };
	const int v_a[w] = { 11, 22, 33, 44, 55, 66, 77, 210, 88, 99, 110, 121 };
	const int v_b[w] = { 33, 44, 55, 66, 77, 210, 88, 99, 110, 121, 230, 240 };
	for (unsigned x = 0; x < w; ++x) {
		cur.plane[1].set(2, x, u_a[x]);
		cur.plane[1].set(4, x, u_b[x]);
		cur.plane[2].set(2, x, v_a[x]);
		cur.plane[2].set(4, x, v_b[x]);
	}
	for (unsigned y = 0; y < h; ++y)
		for (unsigned x = 0; x < w; ++x) {
			prev.plane[1].set(y, x, 128);
			next.plane[1].set(y, x, 128);
			prev.plane[2].set(y, x, 128);
			next.plane[2].set(y, x, 128);
			if (y != 2 && y != 4) {
				cur.plane[1].set(y, x, (x * 9 + y * 4) & 255);
				cur.plane[2].set(y, x, (x * 7 + y * 8) & 255);
			}
		}

	// Confirm the chroma-only preferred direction at the target is not d=0.
	auto chroma_best_d = [&](int p, int y, int x) {
		const int a = 2, b = 4, xi = x;
		int best_cost = std::numeric_limits<int>::max(), best_k = 0;
		for (int k = 0; k < 5; ++k) {
			const int d = REF_D_ORDER[k];
			int cost = 0;
			for (int j = -1; j <= 1; ++j) {
				const int x1 = clamp_col(xi + j - d, w);
				const int x2 = clamp_col(xi + j + d, w);
				cost += abs_i(cur.plane[p].get(a, x1) - cur.plane[p].get(b, x2));
			}
			if (cost < best_cost) { best_cost = cost; best_k = k; }
		}
		return REF_D_ORDER[best_k];
	};
	TASK_CHECK(chroma_best_d(1, 3, 6) == 1);   // U would pick d=+1
	TASK_CHECK(chroma_best_d(2, 3, 6) == -1);  // V would pick d=-1

	Frame ref = make_frame(w, h, 1);
	reference_temporal(prev, cur, next, ref, 0, 0, 8);
	Frame out = make_frame(w, h, 1);
	TASK_CHECK(pixel_graph_check(prev, cur, next, 0, 0, 8, ref, out, "shared_luma_d"));

	// With the luma winner d=0, each chroma target is the direct average of
	// current's (x, a) and (x, b) chroma samples with rounding.
	TASK_CHECK(out.plane[1].get(3, 6) == ((cur.plane[1].get(2, 6) + cur.plane[1].get(4, 6) + 1) >> 1));
	TASK_CHECK(out.plane[2].get(3, 6) == ((cur.plane[2].get(2, 6) + cur.plane[2].get(4, 6) + 1) >> 1));
	TASK_CHECK(out.plane[0].get(3, 6) == 55);
	// And these values are exactly what the chroma-only directions would not
	// produce (U chroma-d=+1 -> 200, V chroma-d=-1 -> 210).
	TASK_CHECK(out.plane[1].get(3, 6) != 200);
	TASK_CHECK(out.plane[2].get(3, 6) != 210);
	return 0;
}

/* -------------------------------------------------------------------------- */
/* pipeline group                                                              */
/* -------------------------------------------------------------------------- */

// Compares the new temporal graph (three interlaced inputs) against the old
// single-source spatial graph fed with the independently built progressive
// reference. Both use identical formats and builder parameters.
template <class S>
bool pipeline_compare_old(const Frame &prev, const Frame &cur, const Frame &next,
                          unsigned field, unsigned threshold, unsigned depth,
                          const Frame &ref_prog,
                          const zimg_image_format &src_fmt,
                          const zimg_image_format &dst_fmt,
                          const zimg_graph_builder_params &par,
                          Frame &new_out, Frame &old_out, const char *tag)
{
	zimg_temporal_graph *tg = build_temporal(src_fmt, dst_fmt, par, field, threshold);
	if (!tg)
		return false;

	size_t ttmp = 0;
	if (zimg_temporal_graph_get_tmp_size(tg, &ttmp) != ZIMG_ERROR_SUCCESS) {
		task_check(0, "temporal tmp size", __FILE__, __LINE__);
		zimg_temporal_graph_free(tg);
		return false;
	}
	void *ttmp_buf = alloc_tmp(ttmp);
	const zimg_error_code_e te = run_full(tg, prev, cur, next, new_out, ttmp_buf);
	std::free(ttmp_buf);
	zimg_temporal_graph_free(tg);
	if (te != ZIMG_ERROR_SUCCESS) {
		char msg[512] = {};
		zimg_get_last_error(msg, sizeof(msg));
		std::fprintf(stderr, "%s: temporal process e=%d: %s\n", tag, static_cast<int>(te), msg);
		task_check(0, "temporal process", __FILE__, __LINE__);
		return false;
	}

	zimg_filter_graph *og = zimg_filter_graph_build(&src_fmt, &dst_fmt, &par);
	if (!og) {
		char msg[512] = {};
		zimg_get_last_error(msg, sizeof(msg));
		std::fprintf(stderr, "%s: old graph build failed: %s\n", tag, msg);
		task_check(0, "old graph build", __FILE__, __LINE__);
		return false;
	}
	size_t otmp = 0;
	if (zimg_filter_graph_get_tmp_size(og, &otmp) != ZIMG_ERROR_SUCCESS) {
		task_check(0, "old tmp size", __FILE__, __LINE__);
		zimg_filter_graph_free(og);
		return false;
	}
	void *otmp_buf = alloc_tmp(otmp);
	const zimg_image_buffer_const in = const_buffer(ref_prog);
	zimg_image_buffer outb = mutable_buffer(old_out);
	const zimg_error_code_e oe = zimg_filter_graph_process(og, &in, &outb, otmp_buf,
	                                                       nullptr, nullptr, nullptr, nullptr);
	std::free(otmp_buf);
	zimg_filter_graph_free(og);
	if (oe != ZIMG_ERROR_SUCCESS) {
		std::fprintf(stderr, "%s: old process e=%d\n", tag, static_cast<int>(oe));
		task_check(0, "old process", __FILE__, __LINE__);
		return false;
	}

	return frames_equal(new_out, old_out, tag);
}

int case_pipeline_444_same_size(void)
{
	const unsigned w = 48, h = 32;
	Frame prev = make_frame(w, h, 1);
	Frame cur = make_frame(w, h, 1);
	Frame next = make_frame(w, h, 1);
	generate_video(prev, cur, next, 8, 11);

	const unsigned field = 0, thr = 10;
	Frame ref = make_frame(w, h, 1);
	reference_temporal(prev, cur, next, ref, field, thr, 8);

	const zimg_image_format src = make_format(w, h, ZIMG_PIXEL_BYTE, 8);
	const zimg_image_format dst = src;
	const zimg_graph_builder_params par = make_params();

	Frame new_out = make_frame(w, h, 1);
	Frame old_out = make_frame(w, h, 1);
	TASK_CHECK(pipeline_compare_old<uint8_t>(prev, cur, next, field, thr, 8, ref,
	                                         src, dst, par, new_out, old_out, "pipe_444_same"));
	return 0;
}

int case_pipeline_scale_420(void)
{
	const unsigned sw = 64, sh = 48;
	const unsigned dw = 32, dh = 24;
	Frame prev = make_frame(sw, sh, 1);
	Frame cur = make_frame(sw, sh, 1);
	Frame next = make_frame(sw, sh, 1);
	generate_video(prev, cur, next, 8, 13);

	const unsigned field = 1, thr = 8;
	Frame ref = make_frame(sw, sh, 1); // progressive 444 reference
	reference_temporal(prev, cur, next, ref, field, thr, 8);

	const zimg_image_format src = make_format(sw, sh, ZIMG_PIXEL_BYTE, 8);
	const zimg_image_format dst = make_format(dw, dh, ZIMG_PIXEL_BYTE, 8, ZIMG_COLOR_YUV, 1, 1);
	const zimg_graph_builder_params par = make_params(ZIMG_RESIZE_BICUBIC, ZIMG_RESIZE_BILINEAR);

	Frame new_out = make_frame(dw, dh, 1, 1, 1);
	Frame old_out = make_frame(dw, dh, 1, 1, 1);
	TASK_CHECK(pipeline_compare_old<uint8_t>(prev, cur, next, field, thr, 8, ref,
	                                         src, dst, par, new_out, old_out, "pipe_420_scale"));
	return 0;
}

int case_pipeline_rgb_output(void)
{
	const unsigned w = 48, h = 32;
	Frame prev = make_frame(w, h, 1);
	Frame cur = make_frame(w, h, 1);
	Frame next = make_frame(w, h, 1);
	generate_video(prev, cur, next, 8, 17);

	const unsigned field = 0, thr = 6;
	Frame ref = make_frame(w, h, 1);
	reference_temporal(prev, cur, next, ref, field, thr, 8);

	const zimg_image_format src = make_format(w, h, ZIMG_PIXEL_BYTE, 8, ZIMG_COLOR_YUV,
	                                           0, 0, ZIMG_RANGE_FULL, ZIMG_MATRIX_ST170_M);
	const zimg_image_format dst = make_format(w, h, ZIMG_PIXEL_BYTE, 8, ZIMG_COLOR_RGB,
	                                           0, 0, ZIMG_RANGE_FULL, ZIMG_MATRIX_RGB);
	const zimg_graph_builder_params par = make_params();

	Frame new_out = make_frame(w, h, 1); // RGB has three full-size planes
	Frame old_out = make_frame(w, h, 1);
	TASK_CHECK(pipeline_compare_old<uint8_t>(prev, cur, next, field, thr, 8, ref,
	                                         src, dst, par, new_out, old_out, "pipe_rgb"));

	// RGB output must contain varied values, not a uniform fill.
	bool varied = false;
	int first = new_out.plane[0].get(0, 0);
	for (unsigned y = 0; y < h && !varied; ++y)
		for (unsigned x = 0; x < w; ++x)
			for (int p = 0; p < 3; ++p)
				if (new_out.plane[p].get(y, x) != first) { varied = true; break; }
	TASK_CHECK(varied);
	return 0;
}

int case_pipeline_word10_to_420_byte(void)
{
	const unsigned sw = 64, sh = 48;
	const unsigned dw = 32, dh = 24;
	Frame prev = make_frame(sw, sh, 2);
	Frame cur = make_frame(sw, sh, 2);
	Frame next = make_frame(sw, sh, 2);
	generate_video(prev, cur, next, 10, 21);

	const unsigned field = 0, thr = 3; // effective 12
	Frame ref = make_frame(sw, sh, 2);
	reference_temporal(prev, cur, next, ref, field, thr, 10);

	const zimg_image_format src = make_format(sw, sh, ZIMG_PIXEL_WORD, 10);
	const zimg_image_format dst = make_format(dw, dh, ZIMG_PIXEL_BYTE, 8, ZIMG_COLOR_YUV, 1, 1);
	const zimg_graph_builder_params par = make_params(ZIMG_RESIZE_BILINEAR, ZIMG_RESIZE_BILINEAR);

	Frame new_out = make_frame(dw, dh, 1, 1, 1);
	Frame old_out = make_frame(dw, dh, 1, 1, 1);
	TASK_CHECK(pipeline_compare_old<uint16_t>(prev, cur, next, field, thr, 10, ref,
	                                         src, dst, par, new_out, old_out, "pipe_10to420"));
	return 0;
}

int case_pipeline_api_validation(void)
{
	const unsigned w = 16, h = 12;
	const zimg_image_format ok_src = make_format(w, h, ZIMG_PIXEL_BYTE, 8);
	const zimg_image_format ok_dst = ok_src;
	const zimg_graph_builder_params par = make_params();

	zimg_temporal_graph *g = nullptr;

	// NULL free is safe.
	zimg_temporal_graph_free(nullptr);

	// Bad field.
	TASK_CHECK(zimg_temporal_graph_build(&ok_src, &ok_dst, &par, 2, 0, &g) == ZIMG_ERROR_ENUM_OUT_OF_RANGE);
	TASK_CHECK(g == nullptr);
	{
		char msg[256] = {};
		zimg_get_last_error(msg, sizeof(msg));
		TASK_CHECK(msg[0] != '\0');
	}

	// Threshold out of range.
	TASK_CHECK(zimg_temporal_graph_build(&ok_src, &ok_dst, &par, 0, 256, &g) == ZIMG_ERROR_ILLEGAL_ARGUMENT);
	TASK_CHECK(g == nullptr);

	// Width too small.
	{
		zimg_image_format f = make_format(3, h, ZIMG_PIXEL_BYTE, 8);
		TASK_CHECK(zimg_temporal_graph_build(&f, &f, &par, 0, 0, &g) != ZIMG_ERROR_SUCCESS);
		TASK_CHECK(g == nullptr);
	}
	// Height too small / odd.
	{
		zimg_image_format f = make_format(w, 2, ZIMG_PIXEL_BYTE, 8);
		TASK_CHECK(zimg_temporal_graph_build(&f, &f, &par, 0, 0, &g) != ZIMG_ERROR_SUCCESS);
		TASK_CHECK(g == nullptr);
		zimg_image_format odd = make_format(w, 11, ZIMG_PIXEL_BYTE, 8);
		TASK_CHECK(zimg_temporal_graph_build(&odd, &odd, &par, 0, 0, &g) != ZIMG_ERROR_SUCCESS);
		TASK_CHECK(g == nullptr);
	}
	// Float pixel type unsupported.
	{
		zimg_image_format f = make_format(w, h, ZIMG_PIXEL_FLOAT, 32);
		TASK_CHECK(zimg_temporal_graph_build(&f, &f, &par, 0, 0, &g) != ZIMG_ERROR_SUCCESS);
		TASK_CHECK(g == nullptr);
	}
	// Non-4:4:4 source.
	{
		zimg_image_format f = make_format(w, h, ZIMG_PIXEL_BYTE, 8, ZIMG_COLOR_YUV, 1, 1);
		TASK_CHECK(zimg_temporal_graph_build(&f, &f, &par, 0, 0, &g) != ZIMG_ERROR_SUCCESS);
		TASK_CHECK(g == nullptr);
	}
	// Alpha unsupported.
	{
		zimg_image_format f = make_format(w, h, ZIMG_PIXEL_BYTE, 8);
		f.alpha = ZIMG_ALPHA_STRAIGHT;
		TASK_CHECK(zimg_temporal_graph_build(&f, &f, &par, 0, 0, &g) != ZIMG_ERROR_SUCCESS);
		TASK_CHECK(g == nullptr);
	}
	// Field parity must be PROGRESSIVE for the complete physical frames.
	{
		zimg_image_format f = make_format(w, h, ZIMG_PIXEL_BYTE, 8);
		f.field_parity = ZIMG_FIELD_TOP;
		TASK_CHECK(zimg_temporal_graph_build(&f, &f, &par, 0, 0, &g) != ZIMG_ERROR_SUCCESS);
		TASK_CHECK(g == nullptr);
	}
	// Word but not 10-bit depth.
	{
		zimg_image_format f = make_format(w, h, ZIMG_PIXEL_WORD, 16);
		TASK_CHECK(zimg_temporal_graph_build(&f, &f, &par, 0, 0, &g) != ZIMG_ERROR_SUCCESS);
		TASK_CHECK(g == nullptr);
	}
	// A valid build works and queries return sensible values.
	TASK_CHECK(zimg_temporal_graph_build(&ok_src, &ok_dst, &par, 1, 5, &g) == ZIMG_ERROR_SUCCESS);
	TASK_CHECK(g != nullptr);
	size_t ts = 0;
	unsigned ib[3] = { 0, 0, 0 }, ob = 0;
	TASK_CHECK(zimg_temporal_graph_get_tmp_size(g, &ts) == ZIMG_ERROR_SUCCESS);
	TASK_CHECK(ts > 0);
	TASK_CHECK(zimg_temporal_graph_get_input_buffering(g, ib) == ZIMG_ERROR_SUCCESS);
	TASK_CHECK(zimg_temporal_graph_get_output_buffering(g, &ob) == ZIMG_ERROR_SUCCESS);
	TASK_CHECK(ib[0] >= 1 && ib[1] >= 1 && ib[2] >= 1 && ob >= 1);
	zimg_temporal_graph_free(g);
	return 0;
}

// Three independent minimal ring sources with real unpack callbacks, plus a
// ring output with a pack callback; the request log is recorded and checked.
int case_pipeline_ring_sources_callbacks(void)
{
	const unsigned w = 48, h = 32;
	Frame frames[3] = { make_frame(w, h, 1), make_frame(w, h, 1), make_frame(w, h, 1) };
	generate_video(frames[0], frames[1], frames[2], 8, 31);

	const unsigned field = 0, thr = 7;
	Frame ref = make_frame(w, h, 1);
	reference_temporal(frames[0], frames[1], frames[2], ref, field, thr, 8);

	const zimg_image_format src = make_format(w, h, ZIMG_PIXEL_BYTE, 8);
	const zimg_image_format dst = src;
	const zimg_graph_builder_params par = make_params(ZIMG_RESIZE_POINT, ZIMG_RESIZE_POINT);
	zimg_temporal_graph *g = build_temporal(src, dst, par, field, thr);
	TASK_CHECK(g != nullptr);

	RingSources rs;
	TASK_CHECK(setup_ring_sources(rs, g, frames));
	std::printf("ring buffering need=%u,%u,%u output_query=", rs.need[0], rs.need[1], rs.need[2]);
	unsigned out_need = 0;
	TASK_CHECK(zimg_temporal_graph_get_output_buffering(g, &out_need) == ZIMG_ERROR_SUCCESS);
	std::printf("%u\n", out_need);
	TASK_CHECK(out_need >= 1 && out_need <= 64);

	// Ring output and pack callback into the final Frame.
	Frame result = make_frame(w, h, 1);
	std::vector<void *> out_mem;
	PackUser pack{};
	pack.dst = &result;
	pack.mask = out_need - 1;
	pack.ring_pitch = result.plane[0].pitch;
	zimg_image_buffer out_buf{};
	out_buf.version = ZIMG_API_VERSION;
	for (int p = 0; p < 3; ++p) {
		void *mem = nullptr;
		const size_t bytes = static_cast<size_t>(result.plane[p].pitch) * out_need + 64;
		TASK_CHECK(posix_memalign(&mem, 64, bytes) == 0);
		out_mem.push_back(mem);
		pack.ring[p] = mem;
		out_buf.plane[p].data = mem;
		out_buf.plane[p].stride = static_cast<ptrdiff_t>(result.plane[p].pitch);
		out_buf.plane[p].mask = pack.mask;
	}

	size_t tmp_size = 0;
	TASK_CHECK(zimg_temporal_graph_get_tmp_size(g, &tmp_size) == ZIMG_ERROR_SUCCESS);
	void *tmp = alloc_tmp(tmp_size);

	const zimg_error_code_e e = zimg_temporal_graph_process(
		g, &rs.buf[0], &rs.buf[1], &rs.buf[2], &out_buf, tmp,
		ring_unpack_callback, &rs.users[0],
		ring_unpack_callback, &rs.users[1],
		ring_unpack_callback, &rs.users[2],
		ring_pack_callback, &pack);
	std::free(tmp);
	zimg_temporal_graph_free(g);
	for (void *p : out_mem) std::free(p);
	TASK_CHECK(e == ZIMG_ERROR_SUCCESS);
	if (e != ZIMG_ERROR_SUCCESS) {
		char msg[512] = {};
		zimg_get_last_error(msg, sizeof(msg));
		std::fprintf(stderr, "ring process failed: %s\n", msg);
		return 1;
	}

	TASK_CHECK(frames_equal(ref, result, "ring_sources"));
	TASK_CHECK(padding_canaries_intact(result));

	// Real unpack requests were recorded for every source and cover all rows.
	for (int f = 0; f < 3; ++f) {
		TASK_CHECK(!rs.log.rows[f].empty());
		TASK_CHECK(rs.users[f].calls > 0);
		std::vector<unsigned> seen(h, 0);
		for (unsigned r : rs.log.rows[f]) {
			TASK_CHECK(r < h);
			if (r < h) ++seen[r];
		}
		for (unsigned y = 0; y < h; ++y)
			TASK_CHECK(seen[y] >= 1);
		for (const auto &sp : rs.log.spans[f]) {
			TASK_CHECK(sp.first < sp.second);
			TASK_CHECK(sp.second <= w);
		}
		// Row requests stream in non-decreasing order within a pass; a drop
		// marks a new tile pass.
		unsigned prev = 0;
		bool have_prev = false;
		for (unsigned r : rs.log.rows[f]) {
			if (have_prev && r >= prev)
				TASK_CHECK(r == prev + 1);
			prev = r;
			have_prev = true;
		}
	}
	return 0;
}

// Forced column tiles: the recorder must observe at least two distinct tile
// regions and the tiled result must still match the reference.
int case_pipeline_column_tiles(void)
{
	const unsigned w = 256, h = 16;
	Frame frames[3] = { make_frame(w, h, 1), make_frame(w, h, 1), make_frame(w, h, 1) };
	generate_video(frames[0], frames[1], frames[2], 8, 41);

	const unsigned field = 0, thr = 4;
	Frame ref = make_frame(w, h, 1);
	reference_temporal(frames[0], frames[1], frames[2], ref, field, thr, 8);

	const zimg_image_format src = make_format(w, h, ZIMG_PIXEL_BYTE, 8);
	const zimg_image_format dst = src;
	const zimg_graph_builder_params par = make_params(ZIMG_RESIZE_POINT, ZIMG_RESIZE_POINT);
	zimg_temporal_graph *g = build_temporal(src, dst, par, field, thr);
	TASK_CHECK(g != nullptr);
	TASK_CHECK(zimg_temporal_graph_set_tile_width(g, 128) == ZIMG_ERROR_SUCCESS);

	RingSources rs;
	TASK_CHECK(setup_ring_sources(rs, g, frames));
	Frame out = make_frame(w, h, 1);
	zimg_image_buffer ob = mutable_buffer(out);

	size_t tmp_size = 0;
	TASK_CHECK(zimg_temporal_graph_get_tmp_size(g, &tmp_size) == ZIMG_ERROR_SUCCESS);
	void *tmp = alloc_tmp(tmp_size);
	const zimg_error_code_e e = zimg_temporal_graph_process(
		g, &rs.buf[0], &rs.buf[1], &rs.buf[2], &ob, tmp,
		ring_unpack_callback, &rs.users[0],
		ring_unpack_callback, &rs.users[1],
		ring_unpack_callback, &rs.users[2],
		nullptr, nullptr);
	std::free(tmp);
	zimg_temporal_graph_free(g);
	TASK_CHECK(e == ZIMG_ERROR_SUCCESS);
	TASK_CHECK(frames_equal(ref, out, "column_tiles"));

	// At least two column regions were requested (tile [0,128) and [128,256),
	// widened by the +/-3 dependency).
	bool saw_left_region = false, saw_right_region = false;
	for (const auto &sp : rs.log.spans[1]) {
		if (sp.first >= 100) saw_right_region = true;
		if (sp.second <= 140) saw_left_region = true;
	}
	TASK_CHECK(saw_left_region);
	TASK_CHECK(saw_right_region);
	std::printf("tile spans current: %zu records, left-region=%d right-region=%d\n",
	            rs.log.spans[1].size(), static_cast<int>(saw_left_region), static_cast<int>(saw_right_region));
	return 0;
}

// Negative strides on all three full-frame sources.
int case_pipeline_negative_stride(void)
{
	const unsigned w = 40, h = 24;
	Frame prev = make_frame(w, h, 1);
	Frame cur = make_frame(w, h, 1);
	Frame next = make_frame(w, h, 1);
	generate_video(prev, cur, next, 8, 53);

	const unsigned field = 1, thr = 5;
	Frame ref = make_frame(w, h, 1);
	reference_temporal(prev, cur, next, ref, field, thr, 8);

	// Build flipped source buffers: logical row y lives at base+(h-1-y)*pitch.
	struct NegSrc {
		std::vector<void *> mem;
		zimg_image_buffer_const buf{};
	};
	NegSrc srcs[3];
	const Frame *frames[3] = { &prev, &cur, &next };
	for (int f = 0; f < 3; ++f) {
		srcs[f].buf.version = ZIMG_API_VERSION;
		for (int p = 0; p < 3; ++p) {
			const Plane &pl = frames[f]->plane[p];
			void *base = nullptr;
			const size_t bytes = static_cast<size_t>(pl.pitch) * h + 64;
			TASK_CHECK(posix_memalign(&base, 64, bytes) == 0);
			srcs[f].mem.push_back(base);
			for (unsigned y = 0; y < h; ++y)
				for (unsigned x = 0; x < pl.w; ++x)
					static_cast<unsigned char *>(base)[static_cast<size_t>(h - 1 - y) * pl.pitch + x * pl.bps]
						= static_cast<unsigned char>(pl.get(y, x));
			srcs[f].buf.plane[p].data = static_cast<unsigned char *>(base) + static_cast<size_t>(h - 1) * pl.pitch;
			srcs[f].buf.plane[p].stride = -static_cast<ptrdiff_t>(pl.pitch);
			srcs[f].buf.plane[p].mask = ZIMG_BUFFER_MAX;
		}
	}

	const zimg_image_format sf = make_format(w, h, ZIMG_PIXEL_BYTE, 8);
	const zimg_image_format df = sf;
	const zimg_graph_builder_params par = make_params(ZIMG_RESIZE_POINT, ZIMG_RESIZE_POINT);
	zimg_temporal_graph *g = build_temporal(sf, df, par, field, thr);
	TASK_CHECK(g != nullptr);
	Frame out = make_frame(w, h, 1);
	zimg_image_buffer ob = mutable_buffer(out);
	size_t ts = 0;
	TASK_CHECK(zimg_temporal_graph_get_tmp_size(g, &ts) == ZIMG_ERROR_SUCCESS);
	void *tmp = alloc_tmp(ts);
	const zimg_error_code_e e = zimg_temporal_graph_process(
		g, &srcs[0].buf, &srcs[1].buf, &srcs[2].buf, &ob, tmp,
		nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr);
	std::free(tmp);
	zimg_temporal_graph_free(g);
	TASK_CHECK(e == ZIMG_ERROR_SUCCESS);
	TASK_CHECK(frames_equal(ref, out, "negative_stride"));
	for (NegSrc &ns : srcs)
		for (void *p : ns.mem) std::free(p);
	return 0;
}

// Callback failure aborts processing with USER_CALLBACK_FAILED; re-calling the
// same graph after clearing the failure succeeds and yields correct pixels.
int case_pipeline_callback_failure_retry(void)
{
	const unsigned w = 32, h = 16;
	Frame frames[3] = { make_frame(w, h, 1), make_frame(w, h, 1), make_frame(w, h, 1) };
	generate_video(frames[0], frames[1], frames[2], 8, 61);
	const unsigned field = 0, thr = 2;
	Frame ref = make_frame(w, h, 1);
	reference_temporal(frames[0], frames[1], frames[2], ref, field, thr, 8);

	const zimg_image_format sf = make_format(w, h, ZIMG_PIXEL_BYTE, 8);
	const zimg_image_format df = sf;
	const zimg_graph_builder_params par = make_params(ZIMG_RESIZE_POINT, ZIMG_RESIZE_POINT);
	zimg_temporal_graph *g = build_temporal(sf, df, par, field, thr);
	TASK_CHECK(g != nullptr);

	RingSources rs;
	TASK_CHECK(setup_ring_sources(rs, g, frames));
	Frame out = make_frame(w, h, 1);
	zimg_image_buffer ob = mutable_buffer(out);
	size_t ts = 0;
	TASK_CHECK(zimg_temporal_graph_get_tmp_size(g, &ts) == ZIMG_ERROR_SUCCESS);

	// First call: the current source callback fails.
	rs.users[1].fail.store(1, std::memory_order_relaxed);
	void *tmp1 = alloc_tmp(ts);
	zimg_error_code_e e = zimg_temporal_graph_process(
		g, &rs.buf[0], &rs.buf[1], &rs.buf[2], &ob, tmp1,
		ring_unpack_callback, &rs.users[0],
		ring_unpack_callback, &rs.users[1],
		ring_unpack_callback, &rs.users[2],
		nullptr, nullptr);
	std::free(tmp1);
	TASK_CHECK(e == ZIMG_ERROR_USER_CALLBACK_FAILED);
	TASK_CHECK(rs.users[1].fail_calls > 0);
	{
		char msg[256] = {};
		zimg_get_last_error(msg, sizeof(msg));
		TASK_CHECK(msg[0] != '\0');
	}

	// Retry with a fresh tmp and the failure cleared. The graph itself keeps
	// no per-frame state.
	rs.users[1].fail.store(0, std::memory_order_relaxed);
	void *tmp2 = alloc_tmp(ts);
	e = zimg_temporal_graph_process(
		g, &rs.buf[0], &rs.buf[1], &rs.buf[2], &ob, tmp2,
		ring_unpack_callback, &rs.users[0],
		ring_unpack_callback, &rs.users[1],
		ring_unpack_callback, &rs.users[2],
		nullptr, nullptr);
	std::free(tmp2);
	TASK_CHECK(e == ZIMG_ERROR_SUCCESS);
	TASK_CHECK(frames_equal(ref, out, "failure_retry"));

	// Pack callback failure is also reported and recoverable.
	PackUser pack{};
	pack.dst = &out;
	pack.mask = 0;
	pack.ring_pitch = out.plane[0].pitch;
	std::vector<void *> pm;
	zimg_image_buffer pb{};
	pb.version = ZIMG_API_VERSION;
	for (int p = 0; p < 3; ++p) {
		void *mem = nullptr;
		TASK_CHECK(posix_memalign(&mem, 64, out.plane[p].pitch * 2 + 64) == 0);
		pm.push_back(mem);
		pack.ring[p] = mem;
		pb.plane[p].data = mem;
		pb.plane[p].stride = static_cast<ptrdiff_t>(out.plane[p].pitch);
		pb.plane[p].mask = 0;
	}
	pack.fail.store(1, std::memory_order_relaxed);
	void *tmp3 = alloc_tmp(ts);
	e = zimg_temporal_graph_process(
		g, &rs.buf[0], &rs.buf[1], &rs.buf[2], &pb, tmp3,
		ring_unpack_callback, &rs.users[0],
		ring_unpack_callback, &rs.users[1],
		ring_unpack_callback, &rs.users[2],
		ring_pack_callback, &pack);
	std::free(tmp3);
	for (void *p : pm) std::free(p);
	TASK_CHECK(e == ZIMG_ERROR_USER_CALLBACK_FAILED);
	TASK_CHECK(pack.fail_calls > 0);

	zimg_temporal_graph_free(g);
	return 0;
}

struct ThreadJob {
	const zimg_temporal_graph *g = nullptr;
	unsigned field = 0, thr = 0, depth = 8;
	unsigned w = 0, h = 0;
	unsigned seed = 0;
	bool ok = false;
	unsigned mismatches = 0;
	bool canary_ok = true;
};

void thread_worker(ThreadJob *job)
{
	Frame prev = make_frame(job->w, job->h, 1);
	Frame cur = make_frame(job->w, job->h, 1);
	Frame next = make_frame(job->w, job->h, 1);
	generate_video(prev, cur, next, job->depth, job->seed);
	Frame ref = make_frame(job->w, job->h, 1);
	reference_temporal(prev, cur, next, ref, job->field, job->thr, job->depth);
	Frame out = make_frame(job->w, job->h, 1);

	size_t ts = 0;
	if (zimg_temporal_graph_get_tmp_size(job->g, &ts) != ZIMG_ERROR_SUCCESS) {
		job->ok = false;
		return;
	}
	void *tmp = alloc_tmp(ts);
	const zimg_error_code_e e = run_full(job->g, prev, cur, next, out, tmp);
	std::free(tmp);
	if (e != ZIMG_ERROR_SUCCESS) {
		char msg[512] = {};
		zimg_get_last_error(msg, sizeof(msg)); // thread-local last error
		std::fprintf(stderr, "thread seed=%u process failed: %s\n", job->seed, msg);
		job->ok = false;
		return;
	}
	char tag[32];
	std::snprintf(tag, sizeof(tag), "thread-seed%u", job->seed);
	job->mismatches = frames_mismatch_count(ref, out, tag);
	job->canary_ok = padding_canaries_intact_quiet(out, tag);
	job->ok = (job->mismatches == 0 && job->canary_ok);
}

int case_pipeline_two_threads(void)
{
	const unsigned w = 96, h = 64;
	const unsigned field = 0, thr = 9; // Must match the shared graph build.
	const zimg_image_format sf = make_format(w, h, ZIMG_PIXEL_BYTE, 8);
	const zimg_image_format df = sf;
	const zimg_graph_builder_params par = make_params(ZIMG_RESIZE_POINT, ZIMG_RESIZE_POINT);
	// One immutable graph shared by both threads; each thread supplies its own
	// frames, output and tmp buffer and uses a different input sequence.
	zimg_temporal_graph *g = build_temporal(sf, df, par, field, thr);
	TASK_CHECK(g != nullptr);

	ThreadJob jobs[2];
	jobs[0] = { g, field, thr, 8, w, h, 101, false, 0, true };
	jobs[1] = { g, field, thr, 8, w, h, 202, false, 0, true };

	std::thread t0(thread_worker, &jobs[0]);
	std::thread t1(thread_worker, &jobs[1]);
	t0.join();
	t1.join();

	std::printf("two-thread job0 seed=101 mismatches=%u canary=%d; job1 seed=202 mismatches=%u canary=%d\n",
	            jobs[0].mismatches, static_cast<int>(jobs[0].canary_ok),
	            jobs[1].mismatches, static_cast<int>(jobs[1].canary_ok));
	TASK_CHECK(jobs[0].ok);
	TASK_CHECK(jobs[1].ok);
	zimg_temporal_graph_free(g);
	return 0;
}

/* -------------------------------------------------------------------------- */
/* buffering group                                                             */
/* -------------------------------------------------------------------------- */

// Time endpoints are the caller's responsibility: at the first/last time point
// the caller points previous or next at current. The library keeps no hidden
// per-process frame state, and two source endpoints may even share storage.
int case_pipeline_endpoint_alias(void)
{
	const unsigned w = 32, h = 16;
	Frame prev = make_frame(w, h, 1);
	Frame cur = make_frame(w, h, 1);
	Frame next = make_frame(w, h, 1);
	generate_video(prev, cur, next, 8, 83);

	const unsigned field = 0, thr = 4;
	const zimg_image_format sf = make_format(w, h, ZIMG_PIXEL_BYTE, 8);
	const zimg_image_format df = sf;
	const zimg_graph_builder_params par = make_params(ZIMG_RESIZE_POINT, ZIMG_RESIZE_POINT);
	zimg_temporal_graph *g = build_temporal(sf, df, par, field, thr);
	TASK_CHECK(g != nullptr);
	size_t ts = 0;
	TASK_CHECK(zimg_temporal_graph_get_tmp_size(g, &ts) == ZIMG_ERROR_SUCCESS);
	void *tmp = alloc_tmp(ts);

	// Alias 1: previous == current (same storage passed for both endpoints).
	{
		Frame ref = make_frame(w, h, 1);
		reference_temporal(cur, cur, next, ref, field, thr, 8);
		Frame out = make_frame(w, h, 1);
		const zimg_image_buffer_const bp[3] = { const_buffer(cur), const_buffer(cur), const_buffer(next) };
		zimg_image_buffer ob = mutable_buffer(out);
		const zimg_error_code_e e = zimg_temporal_graph_process(
			g, &bp[0], &bp[1], &bp[2], &ob, tmp,
			nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr);
		TASK_CHECK(e == ZIMG_ERROR_SUCCESS);
		TASK_CHECK(frames_equal(ref, out, "alias_prev==cur"));
	}

	// Alias 2: next == current.
	{
		Frame ref = make_frame(w, h, 1);
		reference_temporal(prev, cur, cur, ref, field, thr, 8);
		Frame out = make_frame(w, h, 1);
		const zimg_image_buffer_const bp[3] = { const_buffer(prev), const_buffer(cur), const_buffer(cur) };
		zimg_image_buffer ob = mutable_buffer(out);
		const zimg_error_code_e e = zimg_temporal_graph_process(
			g, &bp[0], &bp[1], &bp[2], &ob, tmp,
			nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr);
		TASK_CHECK(e == ZIMG_ERROR_SUCCESS);
		TASK_CHECK(frames_equal(ref, out, "alias_next==cur"));
	}

	std::free(tmp);
	zimg_temporal_graph_free(g);
	return 0;
}

int case_buffering_reported_rows(void)
{
	const unsigned w = 64, h = 48;
	const zimg_image_format src = make_format(w, h, ZIMG_PIXEL_BYTE, 8);
	const zimg_image_format dst420 = make_format(w / 2, h / 2, ZIMG_PIXEL_BYTE, 8, ZIMG_COLOR_YUV, 1, 1);
	const zimg_graph_builder_params par = make_params(ZIMG_RESIZE_BICUBIC, ZIMG_RESIZE_BILINEAR);

	// Identity 444 graph.
	{
		zimg_temporal_graph *g = build_temporal(src, src, par, 0, 8);
		TASK_CHECK(g != nullptr);
		unsigned ib[3] = { 0, 0, 0 }, ob = 0;
		size_t ts = 0;
		TASK_CHECK(zimg_temporal_graph_get_input_buffering(g, ib) == ZIMG_ERROR_SUCCESS);
		TASK_CHECK(zimg_temporal_graph_get_output_buffering(g, &ob) == ZIMG_ERROR_SUCCESS);
		TASK_CHECK(zimg_temporal_graph_get_tmp_size(g, &ts) == ZIMG_ERROR_SUCCESS);
		std::printf("buffering identity444: in=%u,%u,%u out=%u tmp=%zu\n", ib[0], ib[1], ib[2], ob, ts);
		TASK_CHECK(ib[0] == ib[1] && ib[1] == ib[2]);
		TASK_CHECK(ib[0] >= 1 && ib[0] <= 16);
		TASK_CHECK(ob >= 1 && ob <= 16);
		zimg_temporal_graph_free(g);
	}

	// Scaled 420 graph: prev/next only feed the luma decision (symmetric narrow
	// window), while current additionally feeds the three reconstruction nodes
	// and the downstream chroma resize, so its independent ring may be larger.
	{
		zimg_temporal_graph *g = build_temporal(src, dst420, par, 1, 8);
		TASK_CHECK(g != nullptr);
		unsigned ib[3] = { 0, 0, 0 }, ob = 0;
		TASK_CHECK(zimg_temporal_graph_get_input_buffering(g, ib) == ZIMG_ERROR_SUCCESS);
		TASK_CHECK(zimg_temporal_graph_get_output_buffering(g, &ob) == ZIMG_ERROR_SUCCESS);
		std::printf("buffering scale420: in=%u,%u,%u out=%u\n", ib[0], ib[1], ib[2], ob);
		TASK_CHECK(ib[0] >= 1 && ib[0] <= 16);
		TASK_CHECK(ib[2] == ib[0]); // previous and next have symmetric decision deps
		TASK_CHECK(ib[1] >= ib[0] && ib[1] <= 32); // current carries reconstruction+scale
		TASK_CHECK(ob >= 1 && ob <= 32);
		zimg_temporal_graph_free(g);
	}
	return 0;
}

// At fixed width 1920, same-size 444 topology, total tmp and the three source
// retained-row counts must not grow with height (1080 vs 2160).
int case_buffering_height_invariant(void)
{
	const unsigned w = 1920;
	const unsigned heights[2] = { 1080, 2160 };

	size_t tmp_sizes[2] = { 0, 0 };
	unsigned in_rows[2][3] = { { 0, 0, 0 }, { 0, 0, 0 } };
	unsigned out_rows[2] = { 0, 0 };

	const zimg_graph_builder_params par = make_params(ZIMG_RESIZE_BICUBIC, ZIMG_RESIZE_BILINEAR);

	for (unsigned k = 0; k < 2; ++k) {
		const unsigned h = heights[k];
		const zimg_image_format src = make_format(w, h, ZIMG_PIXEL_BYTE, 8);
		zimg_temporal_graph *g = build_temporal(src, src, par, 0, 8);
		TASK_CHECK(g != nullptr);
		TASK_CHECK(zimg_temporal_graph_get_tmp_size(g, &tmp_sizes[k]) == ZIMG_ERROR_SUCCESS);
		TASK_CHECK(zimg_temporal_graph_get_input_buffering(g, in_rows[k]) == ZIMG_ERROR_SUCCESS);
		TASK_CHECK(zimg_temporal_graph_get_output_buffering(g, &out_rows[k]) == ZIMG_ERROR_SUCCESS);
		std::printf("height-invariant H=%u tmp=%zu in=%u,%u,%u out=%u\n",
		            h, tmp_sizes[k], in_rows[k][0], in_rows[k][1], in_rows[k][2], out_rows[k]);
		zimg_temporal_graph_free(g);
	}

	TASK_CHECK(tmp_sizes[0] == tmp_sizes[1]);
	TASK_CHECK(in_rows[0][0] == in_rows[1][0]);
	TASK_CHECK(in_rows[0][1] == in_rows[1][1]);
	TASK_CHECK(in_rows[0][2] == in_rows[1][2]);
	TASK_CHECK(out_rows[0] == out_rows[1]);
	TASK_CHECK(in_rows[0][0] <= 16);
	return 0;
}

// Scaling control: compare the new temporal graph tmp against the old spatial
// graph tmp for the same conversion at two heights. The extra temporal pixel
// workspace must be bounded and height-independent; the old vertical resize
// workspace is accounted in the old graph and is not attributed to temporal.
int case_buffering_scaling_temporal_workspace(void)
{
	const unsigned w = 1920;
	const unsigned src_h[2] = { 1080, 2160 };
	const unsigned dst_h[2] = { 540, 1080 };
	const unsigned dw = 960;

	const zimg_graph_builder_params par = make_params(ZIMG_RESIZE_BICUBIC, ZIMG_RESIZE_BILINEAR);

	size_t new_tmp[2] = { 0, 0 };
	size_t old_tmp[2] = { 0, 0 };
	size_t temporal_overhead[2] = { 0, 0 };
	unsigned scale_in_rows[2][3] = { { 0, 0, 0 }, { 0, 0, 0 } };

	for (unsigned k = 0; k < 2; ++k) {
		const zimg_image_format src = make_format(w, src_h[k], ZIMG_PIXEL_BYTE, 8);
		const zimg_image_format dst = make_format(dw, dst_h[k], ZIMG_PIXEL_BYTE, 8, ZIMG_COLOR_YUV, 1, 1);

		zimg_temporal_graph *tg = build_temporal(src, dst, par, 0, 8);
		TASK_CHECK(tg != nullptr);
		TASK_CHECK(zimg_temporal_graph_get_tmp_size(tg, &new_tmp[k]) == ZIMG_ERROR_SUCCESS);
		TASK_CHECK(zimg_temporal_graph_get_input_buffering(tg, scale_in_rows[k]) == ZIMG_ERROR_SUCCESS);
		zimg_temporal_graph_free(tg);

		zimg_filter_graph *og = zimg_filter_graph_build(&src, &dst, &par);
		TASK_CHECK(og != nullptr);
		TASK_CHECK(zimg_filter_graph_get_tmp_size(og, &old_tmp[k]) == ZIMG_ERROR_SUCCESS);
		zimg_filter_graph_free(og);

		// The new graph carries the same spatial conversion workspace plus the
		// bounded temporal decision/reconstruction rings and metadata.
		TASK_CHECK(new_tmp[k] > old_tmp[k]);
		temporal_overhead[k] = new_tmp[k] - old_tmp[k];
		std::printf("scaling-workspace H=%u new_tmp=%zu old_tmp=%zu temporal_overhead=%zu in=%u,%u,%u\n",
		            src_h[k], new_tmp[k], old_tmp[k], temporal_overhead[k],
		            scale_in_rows[k][0], scale_in_rows[k][1], scale_in_rows[k][2]);
		// Temporal row caches are O(width) with a constant row count: well
		// below 1 MiB at 1920 pixels.
		TASK_CHECK(temporal_overhead[k] < 1024U * 1024U);
	}

	TASK_CHECK(temporal_overhead[0] == temporal_overhead[1]);
	TASK_CHECK(scale_in_rows[0][0] == scale_in_rows[1][0]);
	TASK_CHECK(scale_in_rows[0][1] == scale_in_rows[1][1]);
	TASK_CHECK(scale_in_rows[0][2] == scale_in_rows[1][2]);
	return 0;
}

// After all buffers and tmp are preallocated, interpose operator new and run
// one process call: the processing path must perform no heap allocation.
int case_buffering_no_allocation_during_process(void)
{
	const unsigned w = 32, h = 16;
	Frame prev = make_frame(w, h, 1);
	Frame cur = make_frame(w, h, 1);
	Frame next = make_frame(w, h, 1);
	generate_video(prev, cur, next, 8, 71);
	Frame out = make_frame(w, h, 1);

	const zimg_image_format src = make_format(w, h, ZIMG_PIXEL_BYTE, 8);
	const zimg_image_format dst = src;
	const zimg_graph_builder_params par = make_params(ZIMG_RESIZE_POINT, ZIMG_RESIZE_POINT);
	zimg_temporal_graph *g = build_temporal(src, dst, par, 0, 0);
	TASK_CHECK(g != nullptr);

	size_t ts = 0;
	TASK_CHECK(zimg_temporal_graph_get_tmp_size(g, &ts) == ZIMG_ERROR_SUCCESS);
	void *tmp = alloc_tmp(ts);

	// Warm-up call to settle any one-time lazy initialization.
	TASK_CHECK(run_full(g, prev, cur, next, out, tmp) == ZIMG_ERROR_SUCCESS);

	g_new_calls.store(0, std::memory_order_relaxed);
	g_count_new.store(true, std::memory_order_relaxed);
	const zimg_error_code_e e = run_full(g, prev, cur, next, out, tmp);
	g_count_new.store(false, std::memory_order_relaxed);
	const long allocations = g_new_calls.load(std::memory_order_relaxed);

	std::free(tmp);
	zimg_temporal_graph_free(g);

	TASK_CHECK(e == ZIMG_ERROR_SUCCESS);
	std::printf("allocations during measured process: %ld\n", allocations);
	TASK_CHECK(allocations == 0);
	return 0;
}

} // namespace

/* -------------------------------------------------------------------------- */
/* Case registry                                                               */
/* -------------------------------------------------------------------------- */

const struct task_case task_cases[] = {
	{ "pixels",    "static_weave_byte_even_odd",  case_pixels_static_weave_byte },
	{ "pixels",    "static_weave_word10",         case_pixels_static_weave_word10 },
	{ "pixels",    "generated_motion_byte",       case_pixels_generated_motion_byte },
	{ "pixels",    "generated_motion_word10",     case_pixels_generated_motion_word10 },
	{ "pixels",    "threshold_equality",          case_pixels_threshold_equality },
	{ "pixels",    "direction_tie",               case_pixels_direction_tie },
	{ "pixels",    "boundaries_min_size",         case_pixels_boundaries },
	{ "pixels",    "chroma_only_motion",          case_pixels_chroma_only_motion },
	{ "pixels",    "luma_direction_shared_chroma", case_pixels_luma_direction_shared_chroma },

	{ "pipeline",  "compare_444_same_size_old",  case_pipeline_444_same_size },
	{ "pipeline",  "compare_scale_420",           case_pipeline_scale_420 },
	{ "pipeline",  "compare_rgb_output",          case_pipeline_rgb_output },
	{ "pipeline",  "compare_word10_to_420",       case_pipeline_word10_to_420_byte },
	{ "pipeline",  "api_validation",             case_pipeline_api_validation },
	{ "pipeline",  "ring_sources_callbacks",     case_pipeline_ring_sources_callbacks },
	{ "pipeline",  "column_tiles",                case_pipeline_column_tiles },
	{ "pipeline",  "negative_stride",             case_pipeline_negative_stride },
	{ "pipeline",  "callback_failure_retry",     case_pipeline_callback_failure_retry },
	{ "pipeline",  "two_threads",                 case_pipeline_two_threads },
	{ "pipeline",  "endpoint_alias_time_boundary", case_pipeline_endpoint_alias },

	{ "buffering", "reported_rows",               case_buffering_reported_rows },
	{ "buffering", "height_invariant_1080_2160",   case_buffering_height_invariant },
	{ "buffering", "scaling_temporal_workspace",   case_buffering_scaling_temporal_workspace },
	{ "buffering", "no_allocation_during_process", case_buffering_no_allocation_during_process },
};

const size_t task_case_count = sizeof(task_cases) / sizeof(task_cases[0]);
