// Temporal preview example for the zimg three-input deinterlacing graph.
//
// The example synthesizes three complete interlaced YUV 4:4:4 frames
// (previous, current, next), builds a zimg_temporal_graph for each selected
// field of current (0 = even/top physical rows, 1 = odd/bottom rows), and
// checks the reconstructed progressive picture against an independent integer
// reference. It also runs the top-field reconstruction through a 4:2:0
// conversion and compares it with the ordinary zimg spatial graph fed by the
// reference progressive frame.
//
// Build (as used by task_support/run.sh):
//   c++ -std=c++17 -O1 -pthread -Isrc/zimg/api \
//       doc/example/temporal_preview.cpp .task-build/libzimg.a -o temporal_demo

#include <zimg.h>

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <vector>

namespace {

constexpr unsigned W = 160;
constexpr unsigned H = 96;
constexpr unsigned THRESHOLD = 8;

struct Plane {
	unsigned w, h, pitch;
	std::vector<uint8_t> storage;

	Plane(unsigned w_, unsigned h_) : w(w_), h(h_), pitch((w_ + 63U) & ~63U)
	{
		storage.assign(static_cast<size_t>(pitch) * h + 64, 0xCC);
	}

	int get(unsigned y, unsigned x) const { return storage[static_cast<size_t>(y) * pitch + x]; }
	void set(unsigned y, unsigned x, int v) { storage[static_cast<size_t>(y) * pitch + x] = static_cast<uint8_t>(v); }
	void *data() { return storage.data(); }
	const void *data() const { return storage.data(); }
};

struct Frame {
	Plane y, u, v;
	Frame(unsigned w = W, unsigned h = H) : y(w, h), u(w, h), v(w, h) {}

	Plane &plane(unsigned p) { return p == 0 ? y : (p == 1 ? u : v); }
	const Plane &plane(unsigned p) const { return p == 0 ? y : (p == 1 ? u : v); }
};

void *aligned_tmp(size_t n)
{
	void *p = nullptr;
	if (posix_memalign(&p, 64, n ? n : 64) != 0)
		std::abort();
	return p;
}

int clamp_x(int x) { return x < 0 ? 0 : (x >= static_cast<int>(W) ? static_cast<int>(W) - 1 : x); }
int abs_i(int x) { return x < 0 ? -x : x; }

// Independent implementation of the fixed deterministic reconstruction rule.
void reconstruct_reference(const Frame &prev, const Frame &cur, const Frame &next, Frame &out, unsigned field)
{
	static const int d_order[5] = { 0, -1, 1, -2, 2 };

	for (unsigned y = 0; y < H; ++y) {
		int a, b;
		if ((y & 1U) == field) {
			a = b = static_cast<int>(y);
		} else {
			a = (y >= 1) ? static_cast<int>(y) - 1 : static_cast<int>(y) + 1;
			b = (y + 1 < H) ? static_cast<int>(y) + 1 : static_cast<int>(y) - 1;
		}
		const bool selected = ((y & 1U) == field);

		for (unsigned x = 0; x < W; ++x) {
			const int xi = static_cast<int>(x);
			const int m = std::max({
				abs_i(prev.y.get(y, x) - next.y.get(y, x)),
				abs_i(cur.y.get(a, x) - prev.y.get(a, x)),
				abs_i(cur.y.get(b, x) - next.y.get(b, x))
			});

			unsigned code = 0;
			int d = 0;
			if (m > THRESHOLD) {
				int best_cost = std::numeric_limits<int>::max();
				int best_k = 0;
				for (int k = 0; k < 5; ++k) {
					const int cand = d_order[k];
					int cost = 0;
					for (int j = -1; j <= 1; ++j) {
						const int xl = clamp_x(xi + j - cand);
						const int xr = clamp_x(xi + j + cand);
						cost += abs_i(cur.y.get(a, xl) - cur.y.get(b, xr));
					}
					if (cost < best_cost) {
						best_cost = cost;
						best_k = k;
					}
				}
				code = static_cast<unsigned>(best_k) + 1;
				d = d_order[best_k];
			}

			for (unsigned p = 0; p < 3; ++p) {
				const Plane &cp = cur.plane(p);
				Plane &op = out.plane(p);
				if (selected || code == 0) {
					op.set(y, x, cp.get(y, x));
				} else {
					const int xa = clamp_x(xi - d);
					const int xb = clamp_x(xi + d);
					op.set(y, x, (cp.get(a, xa) + cp.get(b, xb) + 1) >> 1);
				}
			}
		}
	}
}

// Synthesize three non-flat interlaced 4:4:4 frames with a moving diagonal
// stripe and independent chroma gradients.
void generate_frames(Frame &prev, Frame &cur, Frame &next)
{
	for (unsigned y = 0; y < H; ++y) {
		for (unsigned x = 0; x < W; ++x) {
			const int stripe_p = (static_cast<int>(x) + 2 * static_cast<int>(y) + 13) % 11;
			const int stripe_c = (static_cast<int>(x) + 2 * static_cast<int>(y) + 47) % 11;
			const int stripe_n = (static_cast<int>(x) + 2 * static_cast<int>(y) + 81) % 11;

			prev.y.set(y, x, std::min(255, 40 + (stripe_p < 3 ? 170 : 0) + static_cast<int>(x) * 2 + static_cast<int>(y) * 3));
			cur.y.set(y, x, std::min(255, 40 + (stripe_c < 3 ? 170 : 0) + static_cast<int>(x) * 2 + static_cast<int>(y) * 3 + 12));
			next.y.set(y, x, std::min(255, 40 + (stripe_n < 3 ? 170 : 0) + static_cast<int>(x) * 2 + static_cast<int>(y) * 3 + 24));

			prev.u.set(y, x, (120 + static_cast<int>(x) * 3 - static_cast<int>(y) * 2 + 5) & 255);
			cur.u.set(y, x, (120 + static_cast<int>(x) * 3 - static_cast<int>(y) * 2 + 25) & 255);
			next.u.set(y, x, (120 + static_cast<int>(x) * 3 - static_cast<int>(y) * 2 + 45) & 255);

			prev.v.set(y, x, (200 - static_cast<int>(x) * 2 + static_cast<int>(y) * 4 + 9) & 255);
			cur.v.set(y, x, (200 - static_cast<int>(x) * 2 + static_cast<int>(y) * 4 + 31) & 255);
			next.v.set(y, x, (200 - static_cast<int>(x) * 2 + static_cast<int>(y) * 4 + 53) & 255);
		}
	}
}

zimg_image_format yuv444_format()
{
	zimg_image_format f;
	zimg_image_format_default(&f, ZIMG_API_VERSION);
	f.width = W;
	f.height = H;
	f.pixel_type = ZIMG_PIXEL_BYTE;
	f.depth = 8;
	f.color_family = ZIMG_COLOR_YUV;
	f.pixel_range = ZIMG_RANGE_FULL;
	f.field_parity = ZIMG_FIELD_PROGRESSIVE;
	f.chroma_location = ZIMG_CHROMA_CENTER;
	return f;
}

zimg_graph_builder_params demo_params()
{
	zimg_graph_builder_params p;
	zimg_graph_builder_params_default(&p, ZIMG_API_VERSION);
	p.cpu_type = ZIMG_CPU_NONE;
	p.dither_type = ZIMG_DITHER_NONE;
	p.resample_filter = ZIMG_RESIZE_BILINEAR;
	p.resample_filter_uv = ZIMG_RESIZE_BILINEAR;
	return p;
}

zimg_image_buffer_const as_const_buffer(const Frame &f)
{
	zimg_image_buffer_const b{};
	b.version = ZIMG_API_VERSION;
	for (unsigned p = 0; p < 3; ++p) {
		b.plane[p].data = f.plane(p).data();
		b.plane[p].stride = static_cast<ptrdiff_t>(f.plane(p).pitch);
		b.plane[p].mask = ZIMG_BUFFER_MAX;
	}
	return b;
}

zimg_image_buffer as_buffer(Frame &f)
{
	zimg_image_buffer b{};
	b.version = ZIMG_API_VERSION;
	for (unsigned p = 0; p < 3; ++p) {
		b.plane[p].data = f.plane(p).data();
		b.plane[p].stride = static_cast<ptrdiff_t>(f.plane(p).pitch);
		b.plane[p].mask = ZIMG_BUFFER_MAX;
	}
	return b;
}

bool compare_frames(const Frame &a, const Frame &b, const char *label)
{
	unsigned mismatches = 0;
	for (unsigned p = 0; p < 3; ++p) {
		for (unsigned y = 0; y < H; ++y) {
			for (unsigned x = 0; x < W; ++x) {
				if (a.plane(p).get(y, x) != b.plane(p).get(y, x)) {
					if (mismatches < 8)
						std::fprintf(stderr, "%s mismatch p=%u x=%u y=%u got=%d exp=%d\n",
						             label, p, x, y, a.plane(p).get(y, x), b.plane(p).get(y, x));
					++mismatches;
				}
			}
		}
	}
	if (mismatches)
		std::fprintf(stderr, "%s: %u mismatching samples\n", label, mismatches);
	return mismatches == 0;
}

bool run_field_preview(unsigned field, const Frame &prev, const Frame &cur, const Frame &next,
                       const zimg_graph_builder_params &par)
{
	const zimg_image_format src = yuv444_format();
	const zimg_image_format dst = src; // same-size progressive YUV444 preview

	zimg_temporal_graph *graph = nullptr;
	zimg_error_code_e e = zimg_temporal_graph_build(&src, &dst, &par, field, THRESHOLD, &graph);
	if (e != ZIMG_ERROR_SUCCESS || !graph) {
		char msg[512] = {};
		zimg_get_last_error(msg, sizeof(msg));
		std::fprintf(stderr, "temporal build field=%u failed: %d %s\n", field, static_cast<int>(e), msg);
		return false;
	}

	size_t tmp_size = 0;
	zimg_temporal_graph_get_tmp_size(graph, &tmp_size);
	void *tmp = aligned_tmp(tmp_size);

	Frame output;
	const zimg_image_buffer_const in[3] = { as_const_buffer(prev), as_const_buffer(cur), as_const_buffer(next) };
	zimg_image_buffer out = as_buffer(output);

	e = zimg_temporal_graph_process(graph, &in[0], &in[1], &in[2], &out, tmp,
	                                nullptr, nullptr, nullptr, nullptr,
	                                nullptr, nullptr, nullptr, nullptr);
	std::free(tmp);
	zimg_temporal_graph_free(graph);
	if (e != ZIMG_ERROR_SUCCESS) {
		char msg[512] = {};
		zimg_get_last_error(msg, sizeof(msg));
		std::fprintf(stderr, "temporal process field=%u failed: %d %s\n", field, static_cast<int>(e), msg);
		return false;
	}

	Frame reference;
	reconstruct_reference(prev, cur, next, reference, field);

	// Every valid pixel must match the independent integer reference.
	const bool ok = compare_frames(output, reference, field == 0 ? "top" : "bottom");
	std::printf("temporal preview field=%s: %s (tmp=%zu)\n",
	            field == 0 ? "top/even" : "bottom/odd", ok ? "PASS" : "FAIL", tmp_size);
	return ok;
}

bool run_yuv420_preview(const Frame &prev, const Frame &cur, const Frame &next,
                         const Frame &top_reference, const zimg_graph_builder_params &par)
{
	const unsigned dw = W / 2, dh = H / 2;

	zimg_image_format src = yuv444_format();
	zimg_image_format dst;
	zimg_image_format_default(&dst, ZIMG_API_VERSION);
	dst.version = ZIMG_API_VERSION;
	dst.width = dw;
	dst.height = dh;
	dst.pixel_type = ZIMG_PIXEL_BYTE;
	dst.depth = 8;
	dst.color_family = ZIMG_COLOR_YUV;
	dst.subsample_w = 1;
	dst.subsample_h = 1;
	dst.pixel_range = ZIMG_RANGE_FULL;
	dst.field_parity = ZIMG_FIELD_PROGRESSIVE;
	dst.chroma_location = ZIMG_CHROMA_CENTER;

	// New temporal graph: three interlaced 444 frames -> reconstructed top
	// field -> scaled/converted 420.
	zimg_temporal_graph *tg = nullptr;
	zimg_error_code_e e = zimg_temporal_graph_build(&src, &dst, &par, 0, THRESHOLD, &tg);
	if (e != ZIMG_ERROR_SUCCESS || !tg) {
		char msg[512] = {};
		zimg_get_last_error(msg, sizeof(msg));
		std::fprintf(stderr, "yuv420 temporal build failed: %d %s\n", static_cast<int>(e), msg);
		return false;
	}
	size_t ttmp = 0;
	zimg_temporal_graph_get_tmp_size(tg, &ttmp);
	void *ttmp_buf = aligned_tmp(ttmp);

	Frame temporal420(dw, dh); // Y is dw x dh? No: 420 luma is full dst size.
	// Frame constructor gives all planes W x H; build a proper 420 output.
	Frame out420;
	out420.y = Plane(dw, dh);
	out420.u = Plane(dw / 2, dh / 2);
	out420.v = Plane(dw / 2, dh / 2);

	const zimg_image_buffer_const in[3] = { as_const_buffer(prev), as_const_buffer(cur), as_const_buffer(next) };
	zimg_image_buffer outb{};
	outb.version = ZIMG_API_VERSION;
	for (unsigned p = 0; p < 3; ++p) {
		const Plane &pl = p == 0 ? out420.y : (p == 1 ? out420.u : out420.v);
		outb.plane[p].data = const_cast<void *>(pl.data());
		outb.plane[p].stride = static_cast<ptrdiff_t>(pl.pitch);
		outb.plane[p].mask = ZIMG_BUFFER_MAX;
	}

	e = zimg_temporal_graph_process(tg, &in[0], &in[1], &in[2], &outb, ttmp_buf,
	                                nullptr, nullptr, nullptr, nullptr,
	                                nullptr, nullptr, nullptr, nullptr);
	std::free(ttmp_buf);
	zimg_temporal_graph_free(tg);
	if (e != ZIMG_ERROR_SUCCESS) {
		char msg[512] = {};
		zimg_get_last_error(msg, sizeof(msg));
		std::fprintf(stderr, "yuv420 temporal process failed: %d %s\n", static_cast<int>(e), msg);
		return false;
	}

	// Reference path: the independently reconstructed progressive 444 frame
	// through the ordinary spatial zimg graph to the same 420 format.
	zimg_filter_graph *og = zimg_filter_graph_build(&src, &dst, &par);
	if (!og) {
		char msg[512] = {};
		zimg_get_last_error(msg, sizeof(msg));
		std::fprintf(stderr, "yuv420 old graph build failed: %s\n", msg);
		return false;
	}
	size_t otmp = 0;
	zimg_filter_graph_get_tmp_size(og, &otmp);
	void *otmp_buf = aligned_tmp(otmp);

	Frame ref420;
	ref420.y = Plane(dw, dh);
	ref420.u = Plane(dw / 2, dh / 2);
	ref420.v = Plane(dw / 2, dh / 2);
	zimg_image_buffer out_ref{};
	out_ref.version = ZIMG_API_VERSION;
	for (unsigned p = 0; p < 3; ++p) {
		const Plane &pl = p == 0 ? ref420.y : (p == 1 ? ref420.u : ref420.v);
		out_ref.plane[p].data = const_cast<void *>(pl.data());
		out_ref.plane[p].stride = static_cast<ptrdiff_t>(pl.pitch);
		out_ref.plane[p].mask = ZIMG_BUFFER_MAX;
	}
	const zimg_image_buffer_const ref_in = as_const_buffer(top_reference);
	e = zimg_filter_graph_process(og, &ref_in, &out_ref, otmp_buf, nullptr, nullptr, nullptr, nullptr);
	std::free(otmp_buf);
	zimg_filter_graph_free(og);
	if (e != ZIMG_ERROR_SUCCESS) {
		std::fprintf(stderr, "yuv420 reference process failed: %d\n", static_cast<int>(e));
		return false;
	}

	unsigned mismatches = 0;
	for (unsigned p = 0; p < 3; ++p) {
		const Plane &a = p == 0 ? out420.y : (p == 1 ? out420.u : out420.v);
		const Plane &b = p == 0 ? ref420.y : (p == 1 ? ref420.u : ref420.v);
		for (unsigned y = 0; y < a.h; ++y)
			for (unsigned x = 0; x < a.w; ++x)
				if (a.get(y, x) != b.get(y, x))
					++mismatches;
	}
	const bool ok = mismatches == 0;
	std::printf("temporal yuv420 output %ux%u vs old spatial graph: %s (mismatches=%u)\n",
	            dw, dh, ok ? "PASS" : "FAIL", mismatches);
	return ok;
}

} // namespace

int main()
{
	Frame prev, cur, next;
	generate_frames(prev, cur, next);
	std::printf("generated interlaced yuv444 frames: %ux%u x3 (8-bit, full range)\n", W, H);

	const zimg_graph_builder_params par = demo_params();

	const bool top_ok = run_field_preview(0, prev, cur, next, par);
	const bool bottom_ok = run_field_preview(1, prev, cur, next, par);

	Frame top_reference;
	reconstruct_reference(prev, cur, next, top_reference, 0);
	const bool yuv420_ok = run_yuv420_preview(prev, cur, next, top_reference, par);

	if (!top_ok || !bottom_ok || !yuv420_ok) {
		std::fprintf(stderr, "TEMPORAL_DEMO FAILED top=%d bottom=%d yuv420=%d\n",
		             static_cast<int>(top_ok), static_cast<int>(bottom_ok), static_cast<int>(yuv420_ok));
		return 1;
	}

	std::printf("TEMPORAL_DEMO top=PASS bottom=PASS yuv420=PASS\n");
	return 0;
}
