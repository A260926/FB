#pragma once

#ifndef ZIMG_GRAPH_TEMPORAL_GRAPH_H_
#define ZIMG_GRAPH_TEMPORAL_GRAPH_H_

#include <array>
#include <cstddef>
#include <memory>
#include <vector>
#include "graphengine/graph.h"
#include "graphengine/types.h"
#include "graph/filtergraph.h"
#include "graph/graphbuilder.h"

// Opaque C handle base, mirroring zimg_filter_graph. The full definition is
// provided here so the C API layer can delete and downcast the handle.
struct zimg_temporal_graph {
	virtual inline ~zimg_temporal_graph() = 0;
};

zimg_temporal_graph::~zimg_temporal_graph() = default;


namespace zimg::graph {

/**
 * Three-input temporal deinterlacing graph.
 *
 * The graph contains three external 4:4:4 source nodes (previous, current,
 * next), one luma motion/direction decision node, one reconstruction node per
 * plane, and the ordinary zimg conversion subgraph connected after the
 * reconstructed planes. All per-frame state lives in the caller-provided
 * graphengine temporary buffer, so one immutable instance can be used
 * concurrently with distinct temporary buffers.
 */
class TemporalGraph : public zimg_temporal_graph {
public:
	typedef int (*callback_type)(void *user, unsigned i, unsigned left, unsigned right);

	/**
	 * Assemble the complete graph.
	 *
	 * @param src canonical state of the three interlaced 4:4:4 source frames
	 * @param dst canonical desired output state
	 * @param params conversion parameters, may be NULL for GraphBuilder defaults
	 * @param field selected field of current: 0 even rows, 1 odd rows
	 * @param threshold effective integer motion threshold
	 * @return new graph handle
	 */
	static std::unique_ptr<TemporalGraph> create(const GraphBuilder::state &src,
	                                             const GraphBuilder::state &dst,
	                                             const GraphBuilder::params *params,
	                                             unsigned field,
	                                             int threshold);

	~TemporalGraph() override;

	size_t get_tmp_size() const;

	/** Number of retained rows reported for source @p source (0..2). */
	unsigned get_input_buffering(unsigned source) const;

	unsigned get_output_buffering() const;

	void set_tile_width(unsigned tile_width);

	void process(const std::array<graphengine::BufferDescriptor, 4> &previous,
	             const std::array<graphengine::BufferDescriptor, 4> &current,
	             const std::array<graphengine::BufferDescriptor, 4> &next,
	             const std::array<graphengine::BufferDescriptor, 4> &dst,
	             void *tmp,
	             callback_type unpack[3], void *unpack_user[3],
	             callback_type pack_cb, void *pack_user) const;

private:
	TemporalGraph(std::unique_ptr<graphengine::Graph> graph,
	              std::unique_ptr<SubGraph> conversion,
	              std::vector<std::unique_ptr<graphengine::Filter>> filters,
	              graphengine::node_id source_ids[3],
	              graphengine::node_id sink_id,
	              unsigned source_masks[3],
	              unsigned sink_mask);

	std::unique_ptr<graphengine::Graph> m_graph;
	std::unique_ptr<SubGraph> m_conversion;
	std::vector<std::unique_ptr<graphengine::Filter>> m_filters;
	graphengine::node_id m_source_ids[3];
	graphengine::node_id m_sink_id;
	unsigned m_source_masks[3];
	unsigned m_sink_mask;
};

/**
 * Compute the nearest selected-field rows a and b for output row @p y.
 *
 * Selected rows satisfy (row & 1) == field. For a complement row the adjacent
 * row of the selected parity is used; at an image boundary the missing side
 * collapses onto the nearest existing selected row, so a and b may be equal.
 *
 * The returned [lo, hi) half-open range covers every row read while producing
 * row y, including the temporal rows at y itself.
 */
void temporal_row_window(unsigned height, unsigned field, unsigned y, unsigned &lo, unsigned &hi);

} // namespace zimg::graph

#endif // ZIMG_GRAPH_TEMPORAL_GRAPH_H_
