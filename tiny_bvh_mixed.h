/*
Mixed-precision instance chains for TinyBVH.

A MixedBVH is a double-precision top-level tree over instances whose transforms
and world-space bounds are double, while each instance references an existing
float BVH (the BLAS) directly. No geometry or node data is duplicated: the
BLAS keeps its original float vertices and nodes, and the top-level tree is a
native BVH_Double. Rays are traced in world space using double arithmetic;
inside an instance the ray is transformed with the double inverse of the
instance transform, and the original float BLAS nodes/triangles are read and
promoted value-by-value to double for the traversal tests.

Usage order:

    tinybvh::BVH blas;
    blas.Build( localVertices, triangleCount );

    tinybvh::MixedInstance instances[2];
    instances[0].blas = &blas;
    instances[0].transform = translation;       // local -> world, affine
    instances[1].blas = &blas;                  // a BLAS can be shared
    instances[1].transform = otherTransform;
    instances[1].mask = 0x0002;                 // 16-bit mask, default 0xffff

    tinybvh::MixedBVH scene;
    scene.Build( instances, 2 );                // instances are borrowed from here on
    tinybvh::RayEx ray( worldOrigin, worldDirection, maxDistance, mask );
    scene.Intersect( ray );                     // ray.hit.t/u/v/prim/inst

    // Animation: modify transforms, masks, and/or refit the source BLASes, then
    scene.Refit();                              // bounds only; topology is kept

The MixedInstance array is referenced, not copied. Keep it and the referenced
BLASes alive until the next Build or until the MixedBVH is destroyed.
*/

#ifndef TINY_BVH_MIXED_H_
#define TINY_BVH_MIXED_H_

#include "tiny_bvh.h"
#include <vector>

namespace tinybvh {

// One link of a mixed-precision instance chain.
struct MixedInstance
{
	const BVH* blas = nullptr;		// borrowed; must be a plain binary triangle BVH
	bvhdblmat4 transform;			// local -> world affine transform
	uint16_t mask = RAY_MASK_INTERSECT_ALL;	// 16-bit ray mask, default: intersect all
};

// A double-precision top-level BVH over mixed-precision instances.
class MixedBVH
{
public:
	MixedBVH() = default;
	MixedBVH( const MixedBVH& ) = delete;
	MixedBVH& operator = ( const MixedBVH& ) = delete;
	// Build the top-level tree over 'instances' (borrowed, must be non-empty).
	// Replaces any previous instance list and top-level tree.
	void Build( const MixedInstance* instances, uint32_t instanceCount );
	// Refresh world-space instance bounds and the bounds of the existing
	// top-level nodes. Topology, leaf ranges and instance ordering are kept.
	void Refit();
	// Nearest hit. Returns the actual traversal cost (c_trav / c_int accounting).
	int32_t Intersect( RayEx& ray ) const;
	// Any hit within the ray's current [0, hit.t) window. Does not modify the ray.
	bool IsOccluded( const RayEx& ray ) const;
	// Read-only access to the native double top-level tree (for diagnostics).
	const BVH_Double& TopLevel() const { return topLevel; }
	uint32_t InstanceCount() const { return instanceCount; }

private:
	// Recompute the cached inverse transforms and world-space instance bounds.
	void RefreshInstanceBounds();
	BVH_Double topLevel;					// native double BVH over world-space AABBs
	const MixedInstance* instanceList = nullptr;	// borrowed instance array
	uint32_t instanceCount = 0;
	std::vector<bvhdblmat4> inverseTransforms;	// cached world -> local transforms
	std::vector<bvhdbl3> worldMin, worldMax;	// cached world-space instance bounds
};

} // namespace tinybvh

#endif // TINY_BVH_MIXED_H_
