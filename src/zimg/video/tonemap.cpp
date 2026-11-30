#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <memory>
#include <stdexcept>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include "api/zimg_video.hpp"
#include "common/align.h"
#include "common/alloc.h"
#include "common/cpuinfo.h"
#include "common/except.h"
#include "common/pixel.h"
#include "common/zassert.h"
#include "depth/depth.h"
#include "graph/filter_base.h"
#include "graph/filtergraph.h"
#include "graph/graphbuilder.h"
#include "graphengine/filter.h"
#include "graphengine/graph.h"
#include "graphengine/types.h"

namespace zimg_video {

namespace {

using zimg::CPUClass;
using zimg::PixelType;
using zimg::colorspace::ColorPrimaries;
using zimg::colorspace::MatrixCoefficients;
using zimg::colorspace::TransferCharacteristics;
using zimg::graph::GraphBuilder;

// Rec.709 luma coefficients, used to interpret the BT.709 linear working
// space as relative luminance.
constexpr double LUMA_COEFF[3] = { 0.2126, 0.7152, 0.0722 };

constexpr double EXPOSURE_MIN = 0.25;
constexpr double EXPOSURE_MAX = 4.0;
constexpr double EXPOSURE_KEY = 0.18;
constexpr double EXPOSURE_EPSILON = 1e-6;
constexpr double EXPOSURE_TIME_CONSTANT = 0.5;
constexpr double EXPOSURE_SCENE_GAP = 1.0;

bool is_yuv_2020_pq_420(const zimg_image_format &fmt)
{
	return fmt.pixel_type == ZIMG_PIXEL_WORD &&
	       fmt.color_family == ZIMG_COLOR_YUV &&
	       fmt.subsample_w == 1 && fmt.subsample_h == 1 &&
	       fmt.depth == 10 &&
	       fmt.pixel_range == ZIMG_RANGE_LIMITED &&
	       fmt.matrix_coefficients == ZIMG_MATRIX_BT2020_NCL &&
	       fmt.transfer_characteristics == ZIMG_TRANSFER_ST2084 &&
	       fmt.color_primaries == ZIMG_PRIMARIES_BT2020;
}

bool is_rgb_2020_pq_float(const zimg_image_format &fmt)
{
	return fmt.pixel_type == ZIMG_PIXEL_FLOAT &&
	       fmt.color_family == ZIMG_COLOR_RGB &&
	       fmt.subsample_w == 0 && fmt.subsample_h == 0 &&
	       fmt.matrix_coefficients == ZIMG_MATRIX_RGB &&
	       fmt.transfer_characteristics == ZIMG_TRANSFER_ST2084 &&
	       fmt.color_primaries == ZIMG_PRIMARIES_BT2020;
}

bool is_rgb_709_linear_float(const zimg_image_format &fmt)
{
	return fmt.pixel_type == ZIMG_PIXEL_FLOAT &&
	       fmt.color_family == ZIMG_COLOR_RGB &&
	       fmt.subsample_w == 0 && fmt.subsample_h == 0 &&
	       fmt.matrix_coefficients == ZIMG_MATRIX_RGB &&
	       fmt.transfer_characteristics == ZIMG_TRANSFER_LINEAR &&
	       fmt.color_primaries == ZIMG_PRIMARIES_BT709;
}

bool is_yuv_709_420(const zimg_image_format &fmt)
{
	return fmt.pixel_type == ZIMG_PIXEL_WORD &&
	       fmt.color_family == ZIMG_COLOR_YUV &&
	       fmt.subsample_w == 1 && fmt.subsample_h == 1 &&
	       fmt.depth == 10 &&
	       fmt.pixel_range == ZIMG_RANGE_LIMITED &&
	       fmt.matrix_coefficients == ZIMG_MATRIX_BT709 &&
	       fmt.transfer_characteristics == ZIMG_TRANSFER_BT709 &&
	       fmt.color_primaries == ZIMG_PRIMARIES_BT709;
}

MatrixCoefficients translate_matrix(zimg_matrix_coefficients_e matrix)
{
	switch (matrix) {
	case ZIMG_MATRIX_RGB:         return MatrixCoefficients::RGB;
	case ZIMG_MATRIX_BT709:       return MatrixCoefficients::REC_709;
	case ZIMG_MATRIX_BT2020_NCL:  return MatrixCoefficients::REC_2020_NCL;
	case ZIMG_MATRIX_UNSPECIFIED: return MatrixCoefficients::UNSPECIFIED;
	default:                      throw std::invalid_argument{ "unsupported matrix coefficients" };
	}
}

TransferCharacteristics translate_transfer(zimg_transfer_characteristics_e transfer)
{
	switch (transfer) {
	case ZIMG_TRANSFER_ST2084:      return TransferCharacteristics::ST_2084;
	case ZIMG_TRANSFER_LINEAR:      return TransferCharacteristics::LINEAR;
	case ZIMG_TRANSFER_BT709:       return TransferCharacteristics::REC_709;
	case ZIMG_TRANSFER_UNSPECIFIED: return TransferCharacteristics::UNSPECIFIED;
	default:                        throw std::invalid_argument{ "unsupported transfer characteristics" };
	}
}

ColorPrimaries translate_primaries(zimg_color_primaries_e primaries)
{
	switch (primaries) {
	case ZIMG_PRIMARIES_BT709:       return ColorPrimaries::REC_709;
	case ZIMG_PRIMARIES_BT2020:      return ColorPrimaries::REC_2020;
	case ZIMG_PRIMARIES_UNSPECIFIED: return ColorPrimaries::UNSPECIFIED;
	default:                         throw std::invalid_argument{ "unsupported color primaries" };
	}
}

GraphBuilder::ColorFamily translate_color_family(zimg_color_family_e family)
{
	switch (family) {
	case ZIMG_COLOR_YUV:  return GraphBuilder::ColorFamily::YUV;
	case ZIMG_COLOR_RGB:  return GraphBuilder::ColorFamily::RGB;
	case ZIMG_COLOR_GREY: return GraphBuilder::ColorFamily::GREY;
	default:              throw std::invalid_argument{ "unsupported color family" };
	}
}

std::pair<GraphBuilder::ChromaLocationW, GraphBuilder::ChromaLocationH> translate_chroma_location(zimg_chroma_location_e location)
{
	switch (location) {
	case ZIMG_CHROMA_LEFT:        return{ GraphBuilder::ChromaLocationW::LEFT, GraphBuilder::ChromaLocationH::CENTER };
	case ZIMG_CHROMA_CENTER:      return{ GraphBuilder::ChromaLocationW::CENTER, GraphBuilder::ChromaLocationH::CENTER };
	case ZIMG_CHROMA_TOP_LEFT:    return{ GraphBuilder::ChromaLocationW::LEFT, GraphBuilder::ChromaLocationH::TOP };
	case ZIMG_CHROMA_TOP:         return{ GraphBuilder::ChromaLocationW::CENTER, GraphBuilder::ChromaLocationH::TOP };
	case ZIMG_CHROMA_BOTTOM_LEFT: return{ GraphBuilder::ChromaLocationW::LEFT, GraphBuilder::ChromaLocationH::BOTTOM };
	case ZIMG_CHROMA_BOTTOM:      return{ GraphBuilder::ChromaLocationW::CENTER, GraphBuilder::ChromaLocationH::BOTTOM };
	default:                      throw std::invalid_argument{ "unsupported chroma location" };
	}
}

PixelType translate_pixel_type(zimg_pixel_type_e type)
{
	switch (type) {
	case ZIMG_PIXEL_BYTE:  return PixelType::BYTE;
	case ZIMG_PIXEL_WORD:  return PixelType::WORD;
	case ZIMG_PIXEL_HALF:  return PixelType::HALF;
	case ZIMG_PIXEL_FLOAT: return PixelType::FLOAT;
	default:               throw std::invalid_argument{ "unsupported pixel type" };
	}
}

GraphBuilder::state make_state(const zimg_image_format &fmt)
{
	GraphBuilder::state state{};

	state.width = fmt.width;
	state.height = fmt.height;
	state.type = translate_pixel_type(fmt.pixel_type);
	state.subsample_w = fmt.subsample_w;
	state.subsample_h = fmt.subsample_h;
	state.color = translate_color_family(fmt.color_family);
	state.colorspace.matrix = translate_matrix(fmt.matrix_coefficients);
	state.colorspace.transfer = translate_transfer(fmt.transfer_characteristics);
	state.colorspace.primaries = translate_primaries(fmt.color_primaries);
	state.depth = fmt.depth ? fmt.depth : zimg::pixel_depth(state.type);
	state.fullrange = fmt.pixel_type == ZIMG_PIXEL_FLOAT || fmt.pixel_type == ZIMG_PIXEL_HALF
		? true : fmt.pixel_range == ZIMG_RANGE_FULL;
	state.parity = GraphBuilder::FieldParity::PROGRESSIVE;
	std::tie(state.chroma_location_w, state.chroma_location_h) = translate_chroma_location(fmt.chroma_location);
	state.active_left = 0.0;
	state.active_top = 0.0;
	state.active_width = fmt.width;
	state.active_height = fmt.height;
	state.alpha = GraphBuilder::AlphaType::NONE;

	return state;
}

GraphBuilder::state make_linear_rgb_state(unsigned width, unsigned height, ColorPrimaries primaries)
{
	GraphBuilder::state state{};

	state.width = width;
	state.height = height;
	state.type = PixelType::FLOAT;
	state.subsample_w = 0;
	state.subsample_h = 0;
	state.color = GraphBuilder::ColorFamily::RGB;
	state.colorspace.matrix = MatrixCoefficients::RGB;
	state.colorspace.transfer = TransferCharacteristics::LINEAR;
	state.colorspace.primaries = primaries;
	state.depth = zimg::pixel_depth(PixelType::FLOAT);
	state.fullrange = true;
	state.parity = GraphBuilder::FieldParity::PROGRESSIVE;
	state.chroma_location_w = GraphBuilder::ChromaLocationW::LEFT;
	state.chroma_location_h = GraphBuilder::ChromaLocationH::CENTER;
	state.active_left = 0.0;
	state.active_top = 0.0;
	state.active_width = width;
	state.active_height = height;
	state.alpha = GraphBuilder::AlphaType::NONE;

	return state;
}

GraphBuilder::params make_params(double peak_luminance)
{
	GraphBuilder::params params{};

	params.peak_luminance = peak_luminance;
	params.approximate_gamma = false;
	params.scene_referred = false;
	params.chromatic_adaptation = false;
	params.dither_type = zimg::depth::DitherType::NONE;
	params.cpu = CPUClass::NONE;

	return params;
}

void validate_formats(const zimg_image_format &src, const zimg_image_format &dst)
{
	bool src_ok = is_yuv_2020_pq_420(src) || is_rgb_2020_pq_float(src);
	bool dst_ok = is_rgb_709_linear_float(dst) || is_yuv_709_420(dst);

	if (!src_ok)
		throw std::invalid_argument{ "unsupported source image format" };
	if (!dst_ok)
		throw std::invalid_argument{ "unsupported destination image format" };
	if (!src.width || !src.height)
		throw std::invalid_argument{ "image dimensions must be non-zero" };
	if (src.width != dst.width || src.height != dst.height)
		throw std::invalid_argument{ "source and destination dimensions must match" };
	if (src.alpha != ZIMG_ALPHA_NONE || dst.alpha != ZIMG_ALPHA_NONE)
		throw std::invalid_argument{ "alpha channel is not supported" };
	if (src.width > zimg::pixel_max_width(PixelType::FLOAT))
		throw std::invalid_argument{ "image width exceeds implementation limit" };
}

unsigned plane_count(const zimg_image_format &fmt)
{
	return fmt.color_family == ZIMG_COLOR_GREY ? 1 : 3;
}

unsigned plane_width(const zimg_image_format &fmt, unsigned p)
{
	return p ? fmt.width >> fmt.subsample_w : fmt.width;
}

unsigned plane_height(const zimg_image_format &fmt, unsigned p)
{
	return p ? fmt.height >> fmt.subsample_h : fmt.height;
}

/**
 * Luminance statistics gathered over the pixels of one frame.
 */
struct AnalysisAccumulator {
	double sum_log;
	std::uint64_t count;

	AnalysisAccumulator() : sum_log{}, count{} {}

	void reset()
	{
		sum_log = 0.0;
		count = 0;
	}

	void add(double y) noexcept
	{
		y = y > 0.0 && std::isfinite(y) ? y : EXPOSURE_EPSILON;
		sum_log += std::log(std::max(y, EXPOSURE_EPSILON));
		++count;
	}

	double exposure() const noexcept
	{
		if (!count)
			return 1.0;

		double mean_log = sum_log / static_cast<double>(count);
		double geometric = std::exp(mean_log);
		if (!std::isfinite(geometric) || !(geometric > 0.0))
			geometric = EXPOSURE_KEY;

		double target = EXPOSURE_KEY / geometric;
		if (!(target > 0.0))
			target = EXPOSURE_MAX;

		return std::min(std::max(target, EXPOSURE_MIN), EXPOSURE_MAX);
	}
};


/**
 * Analysis over three linear RGB planes.
 *
 * The filter accumulates luminance statistics and writes a single dummy
 * output plane of zeros, which serves as the sink of the analysis graph.
 *
 * The filter is not marked stateful. The graph evaluates every row exactly
 * once per frame, and marking it stateful would prevent the graph from
 * starting at a nonzero row during tile processing. Each tile still covers a
 * disjoint span of columns, so every pixel is accumulated once.
 */
class AnalysisFilter final : public zimg::graph::PointFilter {
	AnalysisAccumulator *m_accum;
public:
	AnalysisFilter(unsigned width, unsigned height, AnalysisAccumulator *accum) :
		zimg::graph::PointFilter(width, height, PixelType::FLOAT),
		m_accum{ accum }
	{
		m_desc.num_deps = 3;
		m_desc.num_planes = 1;
		m_desc.alignment_mask = 0;
		m_desc.flags.stateful = 0;
	}

	void process(const graphengine::BufferDescriptor in[3], const graphengine::BufferDescriptor out[1],
	             unsigned i, unsigned left, unsigned right, void *, void *) const noexcept override
	{
		const float *r = in[0].get_line<float>(i);
		const float *g = in[1].get_line<float>(i);
		const float *b = in[2].get_line<float>(i);
		float *dst = out[0].get_line<float>(i);

		for (unsigned x = left; x < right; ++x) {
			double y = LUMA_COEFF[0] * r[x] + LUMA_COEFF[1] * g[x] + LUMA_COEFF[2] * b[x];
			m_accum->add(y);
			dst[x] = 0.0f;
		}
	}
};


/**
 * Tone mapping of three linear RGB planes.
 */
class MapFilter final : public zimg::graph::PointFilter {
	double m_exposure;
public:
	MapFilter(unsigned width, unsigned height) :
		zimg::graph::PointFilter(width, height, PixelType::FLOAT),
		m_exposure{ 1.0 }
	{
		m_desc.num_deps = 3;
		m_desc.num_planes = 3;
		m_desc.alignment_mask = 0;
		m_desc.flags.stateful = 0;
	}

	void set_exposure(double exposure) noexcept { m_exposure = exposure; }

	void process(const graphengine::BufferDescriptor in[3], const graphengine::BufferDescriptor out[3],
	             unsigned i, unsigned left, unsigned right, void *, void *) const noexcept override
	{
		const float *r = in[0].get_line<float>(i);
		const float *g = in[1].get_line<float>(i);
		const float *b = in[2].get_line<float>(i);

		float *dr = out[0].get_line<float>(i);
		float *dg = out[1].get_line<float>(i);
		float *db = out[2].get_line<float>(i);

		const double e = m_exposure;

		for (unsigned x = left; x < right; ++x) {
			double rv = r[x];
			double gv = g[x];
			double bv = b[x];

			double y = LUMA_COEFF[0] * rv + LUMA_COEFF[1] * gv + LUMA_COEFF[2] * bv;

			// Map luminance to the neutral axis while compressing chroma
			// towards it. This preserves hue for in-gamut colors and maps
			// out-of-gamut highlights to the neutral axis instead of clipping
			// per channel.
			if (!(y > 0.0)) {
				dr[x] = 0.0f;
				dg[x] = 0.0f;
				db[x] = 0.0f;
				continue;
			}

			double e_y = e * y;
			double denom = 1.0 + e_y;
			double t = e_y / denom;

			double cr = e * rv / denom;
			double cg = e * gv / denom;
			double cb = e * bv / denom;

			double d0 = cr - t;
			double d1 = cg - t;
			double d2 = cb - t;

			double s = 1.0;
			if (d0 > 0.0) s = std::min(s, (1.0 - t) / d0);
			else if (d0 < 0.0) s = std::min(s, t / -d0);
			if (d1 > 0.0) s = std::min(s, (1.0 - t) / d1);
			else if (d1 < 0.0) s = std::min(s, t / -d1);
			if (d2 > 0.0) s = std::min(s, (1.0 - t) / d2);
			else if (d2 < 0.0) s = std::min(s, t / -d2);

			if (!(s >= 0.0))
				s = 0.0;

			dr[x] = static_cast<float>(t + s * d0);
			dg[x] = static_cast<float>(t + s * d1);
			db[x] = static_cast<float>(t + s * d2);
		}
	}
};


std::array<graphengine::BufferDescriptor, 4> import_buffer(const zimg_image_buffer_const &buf)
{
	std::array<graphengine::BufferDescriptor, 4> ret{};

	for (unsigned p = 0; p < 4; ++p)
		ret[p] = { const_cast<void *>(buf.plane[p].data), buf.plane[p].stride, buf.plane[p].mask };

	return ret;
}

std::array<graphengine::BufferDescriptor, 4> import_buffer(const zimg_image_buffer &buf)
{
	std::array<graphengine::BufferDescriptor, 4> ret{};

	for (unsigned p = 0; p < 4; ++p)
		ret[p] = { buf.plane[p].data, buf.plane[p].stride, buf.plane[p].mask };

	return ret;
}

struct AlignedFree {
	void operator()(void *ptr) const noexcept { zimg_x_aligned_free(ptr); }
};

graphengine::node_dep_desc resolve_mapping(const graphengine::SubGraph::Mapping *mappings, unsigned num, graphengine::node_id internal_id)
{
	for (unsigned i = 0; i < num; ++i) {
		if (mappings[i].internal_id == internal_id)
			return mappings[i].external_dep;
	}
	throw std::runtime_error{ "invalid subgraph endpoint" };
}

} // namespace


struct Tonemap::impl {
	zimg_image_format src_format;
	zimg_image_format dst_format;

	unsigned num_src_planes;

	std::unique_ptr<zimg::graph::FilterGraph> analyze_graph;
	std::unique_ptr<zimg::graph::FilterGraph> map_graph;

	// The conversion subgraphs are inserted into both graphs; the owning
	// pointers keep the underlying filters alive for the graph lifetime.
	std::unique_ptr<zimg::graph::SubGraph> input_sub;
	std::unique_ptr<zimg::graph::SubGraph> output_sub;

	std::unique_ptr<void, AlignedFree> analyze_tmp;
	size_t analyze_tmp_size;

	std::unique_ptr<void, AlignedFree> map_tmp;
	size_t map_tmp_size;

	std::unique_ptr<void, AlignedFree> analyze_sink_mem;
	size_t analyze_sink_stride;
	unsigned analyze_sink_mask;

	AnalysisAccumulator accum;
	MapFilter *map_filter;

	unsigned in_buffering;
	unsigned out_buffering;
	size_t scratch_size;

	bool has_history;
	double last_pts;
	double last_exposure;

	impl(const zimg_image_format &src, const zimg_image_format &dst, double target_peak_nits) :
		src_format{ src },
		dst_format{ dst },
		num_src_planes{},
		map_filter{},
		in_buffering{},
		out_buffering{},
		scratch_size{},
		has_history{},
		last_pts{},
		last_exposure{ 1.0 }
	{
		validate_formats(src, dst);
		if (!std::isfinite(target_peak_nits) || !(target_peak_nits > 0.0))
			throw std::invalid_argument{ "target peak luminance must be positive and finite" };

		num_src_planes = plane_count(src);

		GraphBuilder::state src_state = make_state(src);
		GraphBuilder::state dst_state = make_state(dst);
		GraphBuilder::state linear_state = make_linear_rgb_state(src.width, src.height, ColorPrimaries::REC_709);

		GraphBuilder::params params = make_params(target_peak_nits);

		// The input conversion subgraph is a reusable sequence of filters and
		// may be inserted into more than one graph.
		try {
			GraphBuilder input_builder;
			input_builder.set_source(src_state).connect(linear_state, &params);
			input_sub = input_builder.build_subgraph();
		} catch (const std::exception &e) {
			throw std::invalid_argument{ std::string{ "cannot build tone mapping input graph: " } + e.what() };
		}

		auto analysis_holder = std::make_unique<AnalysisFilter>(src.width, src.height, &accum);

		auto map_holder = std::make_unique<MapFilter>(src.width, src.height);
		map_filter = map_holder.get();

		try {
			GraphBuilder output_builder;
			output_builder.set_source(linear_state).connect(dst_state, &params);
			output_sub = output_builder.build_subgraph();
		} catch (const std::exception &e) {
			throw std::invalid_argument{ std::string{ "cannot build tone mapping output graph: " } + e.what() };
		}

		build_analysis_graph(std::move(analysis_holder));
		build_map_graph(src_state, std::move(map_holder));
	}

	void build_analysis_graph(std::unique_ptr<AnalysisFilter> filter)
	{
		using graphengine::node_dep_desc;
		using graphengine::SubGraph;

		std::unique_ptr<graphengine::Graph> raw = std::make_unique<graphengine::GraphImpl>();

		std::array<graphengine::PlaneDescriptor, 4> src_desc{};
		for (unsigned p = 0; p < num_src_planes; ++p)
			src_desc[p] = { plane_width(src_format, p), plane_height(src_format, p), zimg::pixel_size(translate_pixel_type(src_format.pixel_type)) };

		graphengine::node_id source_id = raw->add_source(num_src_planes, src_desc.data());

		int in_src[4];
		int in_sink[4];
		auto in_counts = input_sub->get_endpoint_ids(in_src, in_sink);

		SubGraph::Mapping sources[4];
		for (unsigned i = 0; i < in_counts.first; ++i)
			sources[i] = { in_src[i], { source_id, i } };

		SubGraph::Mapping sinks[4];
		input_sub->get_subgraph()->connect(raw.get(), in_counts.first, sources, sinks);

		if (in_counts.second != 3)
			throw std::invalid_argument{ "unexpected linear conversion plane count" };

		node_dep_desc deps[3];
		for (unsigned i = 0; i < 3; ++i)
			deps[i] = resolve_mapping(sinks, in_counts.second, in_sink[i]);

		graphengine::node_id analysis_id = raw->add_transform(filter.get(), deps);
		graphengine::node_dep_desc sink_dep{ analysis_id, 0 };
		graphengine::node_id sink_id = raw->add_sink(1, &sink_dep);

		auto instance = std::make_shared<std::unique_ptr<AnalysisFilter>>(std::move(filter));
		analyze_graph = std::make_unique<zimg::graph::FilterGraph>(std::move(raw), std::move(instance), source_id, sink_id);

		analyze_tmp_size = analyze_graph->get_tmp_size();
		if (!analyze_tmp_size)
			analyze_tmp_size = zimg::ALIGNMENT;
		analyze_tmp.reset(zimg_x_aligned_malloc(analyze_tmp_size, zimg::ALIGNMENT));
		if (!analyze_tmp)
			throw std::bad_alloc{};

		in_buffering = analyze_graph->get_input_buffering();

		// Preallocate the destination plane used by the analysis sink so that
		// process() does not allocate memory.
		unsigned sink_buffering = analyze_graph->get_output_buffering();
		unsigned sink_lines = sink_buffering >= src_format.height ? src_format.height : std::max(sink_buffering, 1U);
		analyze_sink_stride = zimg::ceil_n(static_cast<size_t>(src_format.width) * sizeof(float), static_cast<size_t>(zimg::ALIGNMENT));
		analyze_sink_mask = sink_buffering >= src_format.height ? ZIMG_BUFFER_MAX : sink_buffering - 1;

		analyze_sink_mem.reset(zimg_x_aligned_malloc(analyze_sink_stride * sink_lines, zimg::ALIGNMENT));
		if (!analyze_sink_mem)
			throw std::bad_alloc{};
	}

	void build_map_graph(const GraphBuilder::state &src_state, std::unique_ptr<MapFilter> filter)
	{
		using graphengine::node_dep_desc;
		using graphengine::SubGraph;

		std::unique_ptr<graphengine::Graph> raw = std::make_unique<graphengine::GraphImpl>();

		std::array<graphengine::PlaneDescriptor, 4> src_desc{};
		for (unsigned p = 0; p < num_src_planes; ++p)
			src_desc[p] = { plane_width(src_format, p), plane_height(src_format, p), zimg::pixel_size(src_state.type) };

		graphengine::node_id source_id = raw->add_source(num_src_planes, src_desc.data());

		int in_src[4];
		int in_sink[4];
		auto in_counts = input_sub->get_endpoint_ids(in_src, in_sink);

		SubGraph::Mapping in_sources[4];
		for (unsigned i = 0; i < in_counts.first; ++i)
			in_sources[i] = { in_src[i], { source_id, i } };

		SubGraph::Mapping in_sinks[4];
		input_sub->get_subgraph()->connect(raw.get(), in_counts.first, in_sources, in_sinks);

		if (in_counts.second != 3)
			throw std::invalid_argument{ "unexpected linear conversion plane count" };

		node_dep_desc map_deps[3];
		for (unsigned i = 0; i < 3; ++i)
			map_deps[i] = resolve_mapping(in_sinks, in_counts.second, in_sink[i]);

		graphengine::node_id map_id = raw->add_transform(filter.get(), map_deps);

		int out_src[4];
		int out_sink[4];
		auto out_counts = output_sub->get_endpoint_ids(out_src, out_sink);

		if (out_counts.first != 3)
			throw std::invalid_argument{ "unexpected output conversion plane count" };

		SubGraph::Mapping out_sources[4];
		for (unsigned i = 0; i < out_counts.first; ++i)
			out_sources[i] = { out_src[i], { map_id, i } };

		SubGraph::Mapping out_sinks[4];
		output_sub->get_subgraph()->connect(raw.get(), out_counts.first, out_sources, out_sinks);

		std::vector<node_dep_desc> sink_deps(out_counts.second);
		for (unsigned i = 0; i < out_counts.second; ++i)
			sink_deps[i] = resolve_mapping(out_sinks, out_counts.second, out_sink[i]);

		graphengine::node_id sink_id = raw->add_sink(out_counts.second, sink_deps.data());

		auto instance = std::make_shared<std::unique_ptr<MapFilter>>(std::move(filter));
		map_filter = instance->get();
		map_graph = std::make_unique<zimg::graph::FilterGraph>(std::move(raw), std::move(instance), source_id, sink_id);

		map_tmp_size = map_graph->get_tmp_size();
		if (!map_tmp_size)
			map_tmp_size = zimg::ALIGNMENT;
		map_tmp.reset(zimg_x_aligned_malloc(map_tmp_size, zimg::ALIGNMENT));
		if (!map_tmp)
			throw std::bad_alloc{};

		out_buffering = map_graph->get_output_buffering();
		in_buffering = std::max(in_buffering, map_graph->get_input_buffering());

		size_t sink_bytes = analyze_sink_stride * (analyze_sink_mask == ZIMG_BUFFER_MAX ? src_format.height : analyze_sink_mask + 1);
		scratch_size = analyze_tmp_size + map_tmp_size + sink_bytes;
	}

	void run(const zimg::graph::FilterGraph &graph, void *tmp,
	         const std::array<graphengine::BufferDescriptor, 4> &src, const std::array<graphengine::BufferDescriptor, 4> &dst,
	         zimg_filter_graph_callback unpack_cb, void *unpack_user,
	         zimg_filter_graph_callback pack_cb, void *pack_user)
	{
		try {
			graph.process(src, dst, tmp, unpack_cb, unpack_user, pack_cb, pack_user);
		} catch (const zimg::error::UserCallbackFailed &) {
			throw std::runtime_error{ "user callback failed" };
		} catch (const zimg::error::OutOfMemory &) {
			throw std::runtime_error{ "out of memory during tone mapping" };
		} catch (const zimg::error::Exception &e) {
			throw std::runtime_error{ e.what() };
		}
	}

	double select_exposure(double pts, bool scene_cut) const
	{
		double target = accum.exposure();

		if (!has_history)
			return target;
		if (scene_cut || pts - last_pts > EXPOSURE_SCENE_GAP)
			return target;

		double dt = pts - last_pts;
		double weight = 1.0 - std::exp(-dt / EXPOSURE_TIME_CONSTANT);
		double log_prev = std::log(last_exposure);
		double log_target = std::log(target);
		return std::exp((1.0 - weight) * log_prev + weight * log_target);
	}

	void process(const zimg_image_buffer_const &src, const zimg_image_buffer &dst, double pts_seconds, bool scene_cut,
	             zimg_filter_graph_callback unpack_cb, void *unpack_user,
	             zimg_filter_graph_callback pack_cb, void *pack_user)
	{
		if (!std::isfinite(pts_seconds) || pts_seconds < 0.0)
			throw std::invalid_argument{ "timestamp must be finite and non-negative" };
		if (has_history && pts_seconds < last_pts)
			throw std::invalid_argument{ "timestamp must not decrease" };

		bool duplicate = has_history && pts_seconds == last_pts;
		double exposure;

		auto src_desc = import_buffer(src);
		auto dst_desc = import_buffer(dst);

		if (duplicate) {
			// Re-running the same frame reuses the exposure in effect without
			// advancing the history.
			exposure = last_exposure;
		} else {
			accum.reset();
			run(*analyze_graph, analyze_tmp.get(), src_desc, analyze_sink_desc(), unpack_cb, unpack_user, nullptr, nullptr);
			exposure = select_exposure(pts_seconds, scene_cut);
		}

		map_filter->set_exposure(exposure);
		run(*map_graph, map_tmp.get(), src_desc, dst_desc, unpack_cb, unpack_user, pack_cb, pack_user);

		if (!duplicate) {
			has_history = true;
			last_pts = pts_seconds;
			last_exposure = exposure;
		}
	}

	std::array<graphengine::BufferDescriptor, 4> analyze_sink_desc() const
	{
		std::array<graphengine::BufferDescriptor, 4> ret{};

		ret[0] = { analyze_sink_mem.get(), static_cast<ptrdiff_t>(analyze_sink_stride), analyze_sink_mask };
		return ret;
	}
};


Tonemap::Tonemap(const zimg_image_format &src, const zimg_image_format &dst, double target_peak_nits)
{
	m_impl = std::make_unique<impl>(src, dst, target_peak_nits);
}

Tonemap::~Tonemap() = default;

void Tonemap::process(const zimg_image_buffer_const &src, const zimg_image_buffer &dst, double pts_seconds, bool scene_cut,
                      callback_type unpack_cb, void *unpack_user,
                      callback_type pack_cb, void *pack_user)
{
	m_impl->process(src, dst, pts_seconds, scene_cut, unpack_cb, unpack_user, pack_cb, pack_user);
}

unsigned Tonemap::input_buffering() const
{
	return m_impl->in_buffering;
}

unsigned Tonemap::output_buffering() const
{
	return m_impl->out_buffering;
}

size_t Tonemap::scratch_bytes() const
{
	return m_impl->scratch_size;
}

void Tonemap::reset()
{
	m_impl->has_history = false;
	m_impl->last_pts = 0.0;
	m_impl->last_exposure = 1.0;
	m_impl->accum.reset();
}

} // namespace zimg_video
