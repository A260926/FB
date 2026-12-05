/*
WaveBatch: pausable, node-major wavefront traversal for TinyBVH's float
binary triangle BLAS (tinybvh::BVH).

The batch is driven by explicit Step(budget) calls.  Rays that reach the same
native BVH node are merged into one node task; the node metadata is loaded
once per session and reused by every later Append.  Pause positions are at
the granularity of one node load, one lane/child box test or one
lane/primitive triangle test, so a Step never has to finish a whole leaf.

The kernel walks the original tree and calls the original production triangle
and opacity helpers; it does not build a second BVH and never calls the
complete scalar Intersect/IsOccluded or the fixed bundle entries to fake
stepwise progress.

See task_support/wave_contract.md for the interface contract.
*/

#ifndef TINYBVH_WAVEFRONT_H_
#define TINYBVH_WAVEFRONT_H_

#include "tiny_bvh.h"

#include <cstddef>
#include <cstdint>
#include <vector>

namespace tinybvh {

// Per-ray query kind.
enum class WaveQuery {
	Nearest,	// closest opaque hit; each lane tightens its own distance bound
	Any			// first opaque occlusion; the lane stops after its first hit
};

// Settlement state of one result slot.
enum class WaveState {
	Pending,	// still has work (or the batch has not been stepped yet)
	Miss,		// traversal finished without an opaque hit
	Hit			// Nearest: ray.hit holds the production closest hit;
				// Any: occluded == true and the input ray is preserved unchanged
};

struct WaveResult {
	WaveState state = WaveState::Pending;
	Ray ray;					// full ray copy; for Nearest hits ray.hit is the result
	bool occluded = false;		// meaningful for WaveQuery::Any
};

struct WaveStats {
	uint64_t nodeLoads = 0;		// distinct native nodes loaded from the tree this session
	uint64_t boxTests = 0;		// active lane x child AABB slab tests
	uint64_t triangleTests = 0;	// active lane x original primitive tests
	uint64_t completed = 0;		// settled lanes, cumulative over all Appends
	uint64_t peakTasks = 0;		// max number of non-empty node tasks held in the queue
};

class WaveBatch
{
public:
	// Validates every ray/query up front and only enqueues the root task.
	// Throws std::invalid_argument on mismatched sizes, unknown query enums,
	// non-finite O/D, all-zero D, or non-positive/non-finite hit.t, and on
	// recognizable unsupported layouts (TLAS, custom geometry, AABB BVH).
	WaveBatch( const BVH& bvh, const std::vector<Ray>& rays, const std::vector<WaveQuery>& queries );
	~WaveBatch();

	WaveBatch( const WaveBatch& ) = delete;
	WaveBatch& operator=( const WaveBatch& ) = delete;

	// Validate and register a new wave of rays at the root.  Returns the index
	// of the first new ray in the session-wide result array.  A failed
	// validation changes nothing.  May be called between Steps and after Done.
	size_t Append( const std::vector<Ray>& rays, const std::vector<WaveQuery>& queries );

	// Execute at most budget counted operations (node load / box test /
	// triangle test) and return the exact increment of
	// nodeLoads + boxTests + triangleTests.  budget == 0 is a no-op.
	size_t Step( size_t budget );

	// True once every submitted lane has settled.  An Append after Done makes
	// the batch active again.
	bool Done() const;

	// Results in original submission order; the vector grows with Appends and
	// slot indices are stable session-wide identities.
	const std::vector<WaveResult>& Results() const;

	WaveStats Stats() const;

private:
	struct Impl;
	Impl* m_impl;
};

// ---------------------------------------------------------------------------
// Narrow production bridge.  The existing float bundle entry points in
// tiny_bvh_base.h call through the wave_bridge function pointers below when
// the wavefront module is linked; wavefront.cpp installs these runners via a
// static registrar.  Without wavefront.cpp linked (e.g. the standalone
// baseline build) the pointers stay null and the original scalar loops run.
// ---------------------------------------------------------------------------

namespace wave_bridge {

using BundleNearestFn = int32_t ( * )( const BVH& tree, Ray* rays, uint32_t count,
									   const uint32_t* opmap, uint32_t opmapN );
using BundleOccludedFn = int32_t ( * )( const BVH& tree, const Ray* rays, bool* occluded, uint32_t count,
									   const uint32_t* opmap, uint32_t opmapN );

extern BundleNearestFn bundleNearestFloat;
extern BundleOccludedFn bundleOccludedFloat;

} // namespace wave_bridge

// Wave-backed implementations of the fixed-length bundle dispatch.  These run
// the staged kernel to completion with an unbounded budget and copy the
// results back into the caller's ray/occlusion arrays.
int32_t WaveBundleRunNearest( const BVH& tree, Ray* rays, uint32_t count,
							  const uint32_t* opmapOverride, uint32_t opmapNOverride );
int32_t WaveBundleRunOccluded( const BVH& tree, const Ray* rays, bool* occluded, uint32_t count,
							   const uint32_t* opmapOverride, uint32_t opmapNOverride );

} // namespace tinybvh

#endif // TINYBVH_WAVEFRONT_H_
