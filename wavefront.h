// wavefront.h: pausable, node-major batch traversal for float binary BLAS.
//
// WaveBatch walks a batch of primary / shadow queries through one native
// binary triangle BVH. All active lanes that sit on the same native node are
// served by one task, so the node's metadata is read at most once per session.
// A task can be paused at any counted operation (node load, box test, triangle
// test), including half-way through a leaf, and resumed later without
// restarting the rays.
//
// Supported input: the object-split result of BVH::Build / BuildQuick for the
// 32-bit float layout (LAYOUT_BVH), including indexed geometry and Slice
// strides. Spatial splits (BuildHQ), TLAS input, custom geometry, wide
// layouts, double precision and GPU layouts are rejected by the constructor.
// An unbuilt, empty BVH is accepted.
//
// See README.md ("Pausable wavefront batches") for the meaning of WaveStats.

#ifndef TINYBVH_WAVEFRONT_H_
#define TINYBVH_WAVEFRONT_H_

// Every translation unit that force-includes this header (the build wrapper
// does so for all target objects) compiles the float bundle entry points with
// the wave kernel dispatch. This affects only the 32-bit float binary layout;
// TLAS bundles, the native wide kernels and single-ray entry points keep their
// own paths.
#ifndef TINYBVH_WAVEFRONT_BUNDLES
#define TINYBVH_WAVEFRONT_BUNDLES 1
#endif
#ifndef ENABLE_WAVEFRONT_BUNDLES_FLOAT
#define ENABLE_WAVEFRONT_BUNDLES_FLOAT 1
#endif

#include "tiny_bvh.h"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

namespace tinybvh
{

// A ray is either a closest-hit query or an any-hit (shadow) query.
enum class WaveQuery { Nearest, Any };

// Pending until the lane is fully resolved; then Miss or Hit.
enum class WaveState { Pending, Miss, Hit };

struct WaveResult
{
	WaveState state;
	Ray ray;					// full input ray; exact production hit when state == Hit and query == Nearest
	bool occluded;				// true only for an Any query that found an opaque hit
};

struct WaveStats
{
	uint64_t nodeLoads;			// distinct native nodes whose metadata was read from the tree
	uint64_t boxTests;			// lane x child box tests
	uint64_t triangleTests;		// lane x original-primitive triangle tests
	uint64_t completed;			// lanes that reached a final state
	uint64_t peakTasks;			// max simultaneously queued non-empty node tasks
};

class WaveBatch
{
public:	// Validates and copies the rays and query types, then registers the root
	// task. No node is loaded and no traversal operation is performed here.
	// Throws std::invalid_argument for malformed rays, unknown query values,
	// or a recognizable unsupported BVH layout.
	WaveBatch( const BVH& bvh, const std::vector<Ray>& rays, const std::vector<WaveQuery>& queries );
	~WaveBatch();

	// Appends a new batch of rays at the current session position. Runs the
	// same full validation; on failure nothing changes. Returns the index of
	// the first appended ray in the session-wide result list. An empty append
	// returns the current length and changes nothing. New rays enter Pending;
	// they may be appended between Steps and after Done().
	size_t Append( const std::vector<Ray>& rays, const std::vector<WaveQuery>& queries );

	// Executes at most 'budget' counted operations (node loads + box tests +
	// triangle tests), returning their sum. budget == 0 changes nothing.
	size_t Step( size_t budget );

	// True when every appended lane has reached Miss or Hit.
	bool Done() const;

	const std::vector<WaveResult>& Results() const;
	WaveStats Stats() const;

	// Internal representation is free; copying and moving are not required.
	WaveBatch( const WaveBatch& ) = delete;
	WaveBatch& operator=( const WaveBatch& ) = delete;

private:
	struct Impl;
	std::unique_ptr<Impl> impl;
};

// Production helper: traces TINYBVH_BUNDLE_RAYS rays of a binary float BLAS
// through one WaveBatch and returns its counted work. Used by the legacy
// bundle entry points; defined in wavefront.cpp.
int32_t tinybvh_wave_bundle( const BVHBase* base, Ray* rays, bool* occluded );

} // namespace tinybvh

#endif // TINYBVH_WAVEFRONT_H_
