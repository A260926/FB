#include <algorithm>
#include <climits>
#include <cstdint>
#include <limits>
#include <utility>
#include "common/except.h"
#include "common/pixel.h"
#include "common/zassert.h"
#include "graphengine/graph.h"
#include "graphengine/types.h"
#include "graph/filter_base.h"
#include "graph/graphengine_except.h"
#include "graph/temporal_graph.h"

namespace zimg::graph {

namespace {

// Direction candidate order fixed by the specification: d = 0, -1, 1, -2, 2.
constexpr int TEMPORAL_D_ORDER[5] = { 0, -1, 1, -2, 2 };

int clamp_column(int x, unsigned width) noexcept
{
	if (x < 0)
		return 0;
	if (static_cast<unsigned>(x) >= width)
		return static_cast<int>(width) - 1;
	return x;
}

int abs_int(int x) noexcept
{
	return x < 0 ? -x : x;
}

// Nearest selected-field rows above (a) and below (b) row y. For a selected
// row both are y; at a boundary the missing side collapses onto the nearest
// existing selected row, so a == b is possible.
void temporal_neighbors(unsigned height, unsigned field, unsigned y, int &a, int &b) noexcept
{
	if ((y & 1U) == field) {
		a = static_cast<int>(y);
		b = static_cast<int>(y);
		return;
	}

	a = (y >= 1) ? static_cast<int>(y) - 1 : static_cast<int>(y) + 1;
	b = (y + 1 < height) ? static_cast<int>(y) + 1 : static_cast<int>(y) - 1;
}

} // namespace


void temporal_row_window(unsigned height, unsigned field, unsigned y, unsigned &lo, unsigned &hi)
{
	int a, b;
	temporal_neighbors(height, field, y, a, b);

	int low = std::min({ static_cast<int>(y), a, b });
	int high = std::max({ static_cast<int>(y), a, b }) + 1;

	lo = static_cast<unsigned>(std::max(0, low));
	hi = static_cast<unsigned>(std::min(static_cast<int>(height), high));
}


/**
 * Luma-only motion and direction decision node.
 *
 * Inputs are the Y planes of previous, current and next (in that order).
 * The single output plane holds one decision byte per pixel:
 *   0     -> M <= threshold, reconstruct by copying current(x, y)
 *   k + 1 -> use direction TEMPORAL_D_ORDER[k], k = 0..4
 * The decision is computed solely from integer luma samples in source
 * coordinates and is later shared by the U and V reconstruction nodes.
 */
class TemporalDecisionFilter final : public FilterBase {
	unsigned m_width;
	unsigned m_height;
	unsigned m_field;
	unsigned m_sample_bytes;
	int m_threshold;

	template <class S>
	void process_decision(const graphengine::BufferDescriptor in[3],
	                      const graphengine::BufferDescriptor out[1],
	                      unsigned i, unsigned left, unsigned right) const noexcept
	{
		int a, b;
		temporal_neighbors(m_height, m_field, i, a, b);

		unsigned char *code_line = out[0].get_line<unsigned char>(i);

		const S *prev_y = in[0].get_line<S>(i);
		const S *next_y = in[2].get_line<S>(i);
		const S *prev_a = in[0].get_line<S>(static_cast<unsigned>(a));
		const S *cur_a  = in[1].get_line<S>(static_cast<unsigned>(a));
		const S *cur_b  = in[1].get_line<S>(static_cast<unsigned>(b));
		const S *next_b = in[2].get_line<S>(static_cast<unsigned>(b));

		for (unsigned x = left; x < right; ++x) {
			const int xi = static_cast<int>(x);

			const int m_temporal = abs_int(static_cast<int>(prev_y[x]) - static_cast<int>(next_y[x]));
			const int m_prev_a   = abs_int(static_cast<int>(cur_a[x]) - static_cast<int>(prev_a[x]));
			const int m_next_b   = abs_int(static_cast<int>(cur_b[x]) - static_cast<int>(next_b[x]));
			const int motion = std::max(m_temporal, std::max(m_prev_a, m_next_b));

			unsigned code = 0;

			if (motion > m_threshold) {
				int best_cost = std::numeric_limits<int>::max();
				int best_k = 0;

				// Iteration order is the tie-breaking order: the first
				// candidate reaching the minimum is retained.
				for (int k = 0; k < 5; ++k) {
					const int d = TEMPORAL_D_ORDER[k];
					int cost = 0;

					for (int j = -1; j <= 1; ++j) {
						const int x_left = clamp_column(xi + j - d, m_width);
						const int x_right = clamp_column(xi + j + d, m_width);

						cost += abs_int(static_cast<int>(cur_a[x_left]) -
						                static_cast<int>(cur_b[x_right]));
					}

					if (cost < best_cost) {
						best_cost = cost;
						best_k = k;
					}
				}

				code = static_cast<unsigned>(best_k) + 1;
			}

			code_line[x] = static_cast<unsigned char>(code);
		}
	}
public:
	TemporalDecisionFilter(unsigned width, unsigned height, unsigned field,
	                       unsigned sample_bytes, int threshold) :
		m_width{ width },
		m_height{ height },
		m_field{ field },
		m_sample_bytes{ sample_bytes },
		m_threshold{ threshold }
	{
		// Decision codes are always one byte per pixel.
		m_desc.format = { width, height, 1 };
		m_desc.num_deps = 3;
		m_desc.num_planes = 1;
		m_desc.step = 1;
	}

	pair_unsigned get_row_deps(unsigned i) const noexcept override
	{
		unsigned lo, hi;
		temporal_row_window(m_height, m_field, i, lo, hi);
		return{ lo, hi };
	}

	pair_unsigned get_col_deps(unsigned left, unsigned right) const noexcept override
	{
		// The cost term reads columns x + j - d with j in [-1, 1] and
		// d in {-2, -1, 0, 1, 2}, i.e. up to three columns away.
		const unsigned lo = left >= 3 ? left - 3 : 0;
		const unsigned hi = right <= m_width - 3 ? right + 3 : m_width;
		return{ lo, hi };
	}

	void process(const graphengine::BufferDescriptor in[], const graphengine::BufferDescriptor out[],
	             unsigned i, unsigned left, unsigned right, void *, void *) const noexcept override
	{
		if (m_sample_bytes == sizeof(uint8_t))
			process_decision<uint8_t>(in, out, i, left, right);
		else
			process_decision<uint16_t>(in, out, i, left, right);
	}
};


/**
 * Reconstruct one output plane from the current frame plane and the shared
 * luma decision plane. The same direction d is used for Y, U and V.
 */
class TemporalReconstructFilter final : public FilterBase {
	unsigned m_width;
	unsigned m_height;
	unsigned m_field;

	template <class S>
	void process_plane(const graphengine::BufferDescriptor in[2],
	                   const graphengine::BufferDescriptor out[1],
	                   unsigned i, unsigned left, unsigned right) const noexcept
	{
		int a, b;
		temporal_neighbors(m_height, m_field, i, a, b);

		const bool selected_row = ((i & 1U) == m_field);

		const unsigned char *code_line = in[1].get_line<unsigned char>(i);
		const S *current_y = in[0].get_line<S>(i);
		const S *current_a = in[0].get_line<S>(static_cast<unsigned>(a));
		const S *current_b = in[0].get_line<S>(static_cast<unsigned>(b));
		S *dst_line = out[0].get_line<S>(i);

		for (unsigned x = left; x < right; ++x) {
			// Selected field rows are preserved exactly.
			if (selected_row) {
				dst_line[x] = current_y[x];
				continue;
			}

			const unsigned code = code_line[x];

			// M <= threshold: adopt current(x, y) for every plane.
			if (code == 0) {
				dst_line[x] = current_y[x];
				continue;
			}

			// Moving case: integer average of the two shifted selected-row
			// samples, rounded with +1 before the right shift. Intermediate
			// arithmetic stays in int and never narrows to 8 bits.
			const int d = TEMPORAL_D_ORDER[code - 1];
			const int xa = clamp_column(static_cast<int>(x) - d, m_width);
			const int xb = clamp_column(static_cast<int>(x) + d, m_width);

			const int averaged = (static_cast<int>(current_a[xa]) +
			                     static_cast<int>(current_b[xb]) + 1) >> 1;

			dst_line[x] = static_cast<S>(averaged);
		}
	}
public:
	TemporalReconstructFilter(unsigned width, unsigned height, unsigned field,
	                          unsigned sample_bytes) :
		m_width{ width },
		m_height{ height },
		m_field{ field }
	{
		m_desc.format = { width, height, sample_bytes };
		m_desc.num_deps = 2; // current plane, shared decision plane
		m_desc.num_planes = 1;
		m_desc.step = 1;
	}

	pair_unsigned get_row_deps(unsigned i) const noexcept override
	{
		unsigned lo, hi;
		temporal_row_window(m_height, m_field, i, lo, hi);
		return{ lo, hi };
	}

	pair_unsigned get_col_deps(unsigned left, unsigned right) const noexcept override
	{
		// The directional average reads columns x +/- d with |d| <= 2.
		// The decision dependency itself widens the span through the
		// decision node's own get_col_deps.
		const unsigned lo = left >= 2 ? left - 2 : 0;
		const unsigned hi = right <= m_width - 2 ? right + 2 : m_width;
		return{ lo, hi };
	}

	void process(const graphengine::BufferDescriptor in[], const graphengine::BufferDescriptor out[],
	             unsigned i, unsigned left, unsigned right, void *, void *) const noexcept override
	{
		if (m_desc.format.bytes_per_sample == sizeof(uint8_t))
			process_plane<uint8_t>(in, out, i, left, right);
		else
			process_plane<uint16_t>(in, out, i, left, right);
	}
};


TemporalGraph::TemporalGraph(std::unique_ptr<graphengine::Graph> graph,
                             std::unique_ptr<SubGraph> conversion,
                             std::vector<std::unique_ptr<graphengine::Filter>> filters,
                             graphengine::node_id source_ids[3],
                             graphengine::node_id sink_id,
                             unsigned source_masks[3],
                             unsigned sink_mask) :
	m_graph{ std::move(graph) },
	m_conversion{ std::move(conversion) },
	m_filters{ std::move(filters) },
	m_sink_id{ sink_id },
	m_sink_mask{ sink_mask }
{
	for (unsigned i = 0; i < 3; ++i) {
		m_source_ids[i] = source_ids[i];
		m_source_masks[i] = source_masks[i];
	}
}

TemporalGraph::~TemporalGraph() = default;

size_t TemporalGraph::get_tmp_size() const try
{
	return m_graph->get_tmp_size();
} catch (const graphengine::Exception &e) {
	rethrow_graphengine_exception(e);
}

unsigned TemporalGraph::get_input_buffering(unsigned source) const
{
	zassert_d(source < 3, "temporal source index out of range");
	return std::min(m_source_masks[source], UINT_MAX - 1U) + 1U;
}

unsigned TemporalGraph::get_output_buffering() const
{
	return std::min(m_sink_mask, UINT_MAX - 1U) + 1U;
}

void TemporalGraph::set_tile_width(unsigned tile_width)
{
	graphengine::GraphImpl::from(m_graph.get())->set_tile_width(tile_width);
}

void TemporalGraph::process(const std::array<graphengine::BufferDescriptor, 4> &previous,
                            const std::array<graphengine::BufferDescriptor, 4> &current,
                            const std::array<graphengine::BufferDescriptor, 4> &next,
                            const std::array<graphengine::BufferDescriptor, 4> &dst,
                            void *tmp,
                            callback_type unpack[3], void *unpack_user[3],
                            callback_type pack_cb, void *pack_user) const
{
	graphengine::Graph::Endpoint endpoints[4] = {
		{ m_source_ids[0], previous.data(), { unpack[0], unpack_user[0] } },
		{ m_source_ids[1], current.data(),  { unpack[1], unpack_user[1] } },
		{ m_source_ids[2], next.data(),     { unpack[2], unpack_user[2] } },
		{ m_sink_id,       dst.data(),      { pack_cb, pack_user } },
	};

	try {
		m_graph->run(endpoints, tmp);
	} catch (const graphengine::Exception &e) {
		rethrow_graphengine_exception(e);
	}
}


std::unique_ptr<TemporalGraph> TemporalGraph::create(const GraphBuilder::state &src,
                                                     const GraphBuilder::state &dst,
                                                     const GraphBuilder::params *params,
                                                     unsigned field,
                                                     int threshold)
{
	if (field > 1)
		error::throw_<error::EnumOutOfRange>("temporal field must be 0 (even rows) or 1 (odd rows)");
	if (threshold < 0 || threshold > 255)
		error::throw_<error::IllegalArgument>("temporal threshold must be in the range 0..255");

	if (src.width < 4)
		error::throw_<error::InvalidImageSize>("temporal graph requires width at least 4");
	if (src.height < 4 || (src.height & 1U))
		error::throw_<error::InvalidImageSize>("temporal graph requires an even height of at least 4");

	if (src.type != PixelType::BYTE && src.type != PixelType::WORD)
		error::throw_<error::IllegalArgument>("temporal graph supports 8-bit byte and 10-bit word inputs only");
	if (src.color != GraphBuilder::ColorFamily::YUV)
		error::throw_<error::IllegalArgument>("temporal graph requires a YUV color family source");
	if (src.subsample_w != 0 || src.subsample_h != 0)
		error::throw_<error::UnsupportedSubsampling>("temporal graph requires YUV 4:4:4 source frames");
	if (src.alpha != GraphBuilder::AlphaType::NONE)
		error::throw_<error::IllegalArgument>("temporal graph does not support alpha");
	if (src.parity != GraphBuilder::FieldParity::PROGRESSIVE)
		error::throw_<error::IllegalArgument>("temporal source formats must specify ZIMG_FIELD_PROGRESSIVE");

	const unsigned depth = src.depth ? src.depth : pixel_depth(src.type);
	if ((src.type == PixelType::BYTE && depth != 8) ||
	    (src.type == PixelType::WORD && depth != 10))
	{
		error::throw_<error::IllegalArgument>("temporal graph supports 8-bit byte and 10-bit word inputs only");
	}

	// The threshold parameter is expressed in 8-bit units; 10-bit samples
	// use the left-shifted value so the comparison runs in source integers.
	const int threshold_effective = threshold << (src.type == PixelType::WORD ? 2 : 0);
	const unsigned sample_bytes = pixel_size(src.type);

	try {
		auto graph = std::make_unique<graphengine::GraphImpl>();

		// Three independent source nodes, each with three full-resolution
		// 4:4:4 planes.
		graphengine::PlaneDescriptor source_desc[3] = {
			{ src.width, src.height, sample_bytes },
			{ src.width, src.height, sample_bytes },
			{ src.width, src.height, sample_bytes },
		};

		graphengine::node_id source_ids[3];
		for (unsigned f = 0; f < 3; ++f)
			source_ids[f] = graph->add_source(3, source_desc);

		std::vector<std::unique_ptr<graphengine::Filter>> filters;

		// Luma decision node: previous.Y, current.Y, next.Y.
		auto decision_filter = std::make_unique<TemporalDecisionFilter>(
			src.width, src.height, field, sample_bytes, threshold_effective);
		graphengine::Filter *decision_ptr = decision_filter.get();
		filters.push_back(std::move(decision_filter));

		graphengine::node_dep_desc decision_deps[3] = {
			{ source_ids[0], 0 },
			{ source_ids[1], 0 },
			{ source_ids[2], 0 },
		};
		const graphengine::node_id decision_id = graph->add_transform(decision_ptr, decision_deps);

		// One reconstruction node per output plane, all sharing the single
		// luma decision plane.
		graphengine::node_id reconstruct_ids[3];
		for (unsigned p = 0; p < 3; ++p) {
			auto reconstruct_filter = std::make_unique<TemporalReconstructFilter>(
				src.width, src.height, field, sample_bytes);
			graphengine::Filter *reconstruct_ptr = reconstruct_filter.get();
			filters.push_back(std::move(reconstruct_filter));

			graphengine::node_dep_desc reconstruct_deps[2] = {
				{ source_ids[1], p },
				{ decision_id, 0 },
			};
			reconstruct_ids[p] = graph->add_transform(reconstruct_ptr, reconstruct_deps);
		}

		// Build the ordinary resize/color/depth conversion as a subgraph whose
		// source is the reconstructed progressive 4:4:4 frame.
		GraphBuilder builder;
		builder.set_source(src);
		builder.connect(dst, params);
		std::unique_ptr<SubGraph> conversion = builder.build_subgraph();

		unsigned num_conversion_sources = 0;
		unsigned num_conversion_sinks = 0;
		int conversion_source_ids[4] = {};
		int conversion_sink_ids[4] = {};
		std::tie(num_conversion_sources, num_conversion_sinks) =
			conversion->get_endpoint_ids(conversion_source_ids, conversion_sink_ids);

		zassert_d(num_conversion_sources == 3, "temporal conversion expects three 4:4:4 source planes");
		zassert_d(num_conversion_sinks >= 1 && num_conversion_sinks <= 3, "unexpected conversion sink count");

		graphengine::SubGraph::Mapping source_mappings[graphengine::NODE_MAX_PLANES]{};
		for (unsigned p = 0; p < num_conversion_sources; ++p) {
			source_mappings[p].internal_id = conversion_source_ids[p];
			source_mappings[p].external_dep = { reconstruct_ids[p], 0 };
		}

		graphengine::SubGraph::Mapping sink_mappings[graphengine::NODE_MAX_PLANES]{};
		conversion->get_subgraph()->connect(graph.get(), num_conversion_sources,
		                                     source_mappings, sink_mappings);

		graphengine::node_dep_desc sink_deps[graphengine::NODE_MAX_PLANES]{};
		for (unsigned p = 0; p < num_conversion_sinks; ++p)
			sink_deps[p] = sink_mappings[p].external_dep;

		const graphengine::node_id sink_id = graph->add_sink(num_conversion_sinks, sink_deps);

		// Report the engine-computed minimum ring sizes for the three source
		// endpoints and the output sink.
		graphengine::Graph::BufferingRequirement requirement = graph->get_buffering_requirement();
		unsigned source_masks[3] = { 0, 0, 0 };
		unsigned sink_mask = 0;

		for (const graphengine::Graph::Buffering &entry : requirement) {
			if (entry.id == graphengine::null_node)
				continue;
			for (unsigned f = 0; f < 3; ++f) {
				if (entry.id == source_ids[f])
					source_masks[f] = entry.mask;
			}
			if (entry.id == sink_id)
				sink_mask = entry.mask;
		}

		return std::unique_ptr<TemporalGraph>(new TemporalGraph(
			std::move(graph), std::move(conversion), std::move(filters),
			source_ids, sink_id, source_masks, sink_mask));
	} catch (const graphengine::Exception &e) {
		rethrow_graphengine_exception(e);
	}
}

} // namespace zimg::graph
