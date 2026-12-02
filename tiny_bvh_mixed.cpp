/*
Mixed-precision instance chains for TinyBVH - implementation.

The top-level tree is a native double-precision BVH_Double built over the
world-space AABBs of the instances. Each instance references an existing
float BVH directly; no nodes or vertices are duplicated into a double
representation. Rays stay in world space in double precision; per instance
the ray is mapped into the BLAS' local space with the double inverse of the
instance transform, and the original float node bounds / triangle vertices
are promoted value-by-value to double for the traversal tests.

This file is a production translation unit: it never defines
TINYBVH_IMPLEMENTATION. The implementation of TinyBVH itself (and the
explicit template instantiations of BVH_Double) comes from library.cpp.
*/

#include "tiny_bvh_mixed.h"
#include <cmath>
#include <cstdint>
#include <vector>

namespace tinybvh {

namespace {

// Promote one float coordinate at a time; no float-to-double matrix or mesh copy.
inline bvhdbl3 Promote( const bvhvec3& v ) { return bvhdbl3( (double)v.x, (double)v.y, (double)v.z ); }
inline bvhdbl3 Promote( const bvhvec4& v ) { return bvhdbl3( (double)v.x, (double)v.y, (double)v.z ); }

// Inverse of a finite invertible affine 4x4 matrix (MESA / StackOverflow method).
// The task guarantees an invertible affine transform; a degenerate matrix is
// left as identity but can never be produced by the accepted inputs.
inline void InvertAffine( const bvhdblmat4& T, bvhdblmat4& out )
{
	const double* t = T.cell;
	double* i = out.cell;
	i[0] = t[5] * t[10] * t[15] - t[5] * t[11] * t[14] - t[9] * t[6] * t[15] + t[9] * t[7] * t[14] + t[13] * t[6] * t[11] - t[13] * t[7] * t[10];
	i[1] = -t[1] * t[10] * t[15] + t[1] * t[11] * t[14] + t[9] * t[2] * t[15] - t[9] * t[3] * t[14] - t[13] * t[2] * t[11] + t[13] * t[3] * t[10];
	i[2] = t[1] * t[6] * t[15] - t[1] * t[7] * t[14] - t[5] * t[2] * t[15] + t[5] * t[3] * t[14] + t[13] * t[2] * t[7] - t[13] * t[3] * t[6];
	i[3] = -t[1] * t[6] * t[11] + t[1] * t[7] * t[10] + t[5] * t[2] * t[11] - t[5] * t[3] * t[10] - t[9] * t[2] * t[7] + t[9] * t[3] * t[6];
	i[4] = -t[4] * t[10] * t[15] + t[4] * t[11] * t[14] + t[8] * t[6] * t[15] - t[8] * t[7] * t[14] - t[12] * t[6] * t[11] + t[12] * t[7] * t[10];
	i[5] = t[0] * t[10] * t[15] - t[0] * t[11] * t[14] - t[8] * t[2] * t[15] + t[8] * t[3] * t[14] + t[12] * t[2] * t[11] - t[12] * t[3] * t[10];
	i[6] = -t[0] * t[6] * t[15] + t[0] * t[7] * t[14] + t[4] * t[2] * t[15] - t[4] * t[3] * t[14] - t[12] * t[2] * t[7] + t[12] * t[3] * t[6];
	i[7] = t[0] * t[6] * t[11] - t[0] * t[7] * t[10] - t[4] * t[2] * t[11] + t[4] * t[3] * t[10] + t[8] * t[2] * t[7] - t[8] * t[3] * t[6];
	i[8] = t[4] * t[9] * t[15] - t[4] * t[11] * t[13] - t[8] * t[5] * t[15] + t[8] * t[7] * t[13] + t[12] * t[5] * t[11] - t[12] * t[7] * t[9];
	i[9] = -t[0] * t[9] * t[15] + t[0] * t[11] * t[13] + t[8] * t[1] * t[15] - t[8] * t[3] * t[13] - t[12] * t[1] * t[11] + t[12] * t[3] * t[9];
	i[10] = t[0] * t[5] * t[15] - t[0] * t[7] * t[13] - t[4] * t[1] * t[15] + t[4] * t[3] * t[13] + t[12] * t[1] * t[7] - t[12] * t[3] * t[5];
	i[11] = -t[0] * t[5] * t[11] + t[0] * t[7] * t[9] + t[4] * t[1] * t[11] - t[4] * t[3] * t[9] - t[8] * t[1] * t[7] + t[8] * t[3] * t[5];
	i[12] = -t[4] * t[9] * t[14] + t[4] * t[10] * t[13] + t[8] * t[5] * t[14] - t[8] * t[6] * t[13] - t[12] * t[5] * t[10] + t[12] * t[6] * t[9];
	i[13] = t[0] * t[9] * t[14] - t[0] * t[10] * t[13] - t[8] * t[1] * t[14] + t[8] * t[2] * t[13] + t[12] * t[1] * t[10] - t[12] * t[2] * t[9];
	i[14] = -t[0] * t[5] * t[14] + t[0] * t[6] * t[13] + t[4] * t[1] * t[14] - t[4] * t[2] * t[13] - t[12] * t[1] * t[6] + t[12] * t[2] * t[5];
	i[15] = t[0] * t[5] * t[10] - t[0] * t[6] * t[9] - t[4] * t[1] * t[10] + t[4] * t[2] * t[9] + t[8] * t[1] * t[6] - t[8] * t[2] * t[5];
	const double det = t[0] * i[0] + t[1] * i[4] + t[2] * i[8] + t[3] * i[12];
	if (det == 0) { out = bvhdblmat4(); return; }
	const double invDet = 1.0 / det;
	for (int32_t k = 0; k < 16; k++) i[k] *= invDet;
}

// Double-precision ray/AABB slab test. Bounds and ray state are double; float
// node bounds are promoted before the call. Returns the entry distance (>= 0),
// or BVH_DBL_FAR for a miss. 'limit' is the current closest hit distance.
inline double SlabT( const bvhdbl3& mn, const bvhdbl3& mx, const bvhdbl3& O, const bvhdbl3& rD, double limit )
{
	const double tx1 = ( mn.x - O.x ) * rD.x, tx2 = ( mx.x - O.x ) * rD.x;
	const double ty1 = ( mn.y - O.y ) * rD.y, ty2 = ( mx.y - O.y ) * rD.y;
	const double tz1 = ( mn.z - O.z ) * rD.z, tz2 = ( mx.z - O.z ) * rD.z;
	double tmin = tinybvh_min( tx1, tx2 ), tmax = tinybvh_max( tx1, tx2 );
	tmin = tinybvh_max( tmin, tinybvh_min( ty1, ty2 ) );
	tmax = tinybvh_min( tmax, tinybvh_max( ty1, ty2 ) );
	tmin = tinybvh_max( tmin, tinybvh_min( tz1, tz2 ) );
	tmax = tinybvh_min( tmax, tinybvh_max( tz1, tz2 ) );
	if (!( tmax >= tmin && tmin < limit && tmax >= 0 )) return BVH_DBL_FAR;
	return tmin < 0 ? 0.0 : tmin;
}

// Double-precision, two-sided Möller-Trumbore triangle test. Vertices are the
// original float values promoted one coordinate at a time. The direction is
// not required to be normalized, and t is in the caller's parameterization.
inline bool TriangleHit( const bvhvec4& a, const bvhvec4& b, const bvhvec4& c, const bvhdbl3& O,
	const bvhdbl3& D, double tmax, double& tHit, double& uHit, double& vHit )
{
	const bvhdbl3 v0 = Promote( a ), v1 = Promote( b ), v2 = Promote( c );
	const bvhdbl3 e1 = v1 - v0, e2 = v2 - v0;
	const bvhdbl3 h = tinybvh_cross( D, e2 );
	const double det = tinybvh_dot( e1, h );
	if (det == 0) return false; // parallel to the triangle plane
	const double f = 1.0 / det;
	const bvhdbl3 s = O - v0;
	const double u = f * tinybvh_dot( s, h );
	if (!( u >= 0 )) return false;
	const bvhdbl3 q = tinybvh_cross( s, e1 );
	const double v = f * tinybvh_dot( D, q );
	if (!( v >= 0 && u + v <= 1 )) return false;
	const double t = f * tinybvh_dot( e2, q );
	if (!( t >= 0 && t < tmax )) return false;
	tHit = t, uHit = u, vHit = v;
	return true;
}

// Fetch the three vertex indices of a BLAS primitive; supports plain and
// indexed geometry, with the vertex slice's stride handled by operator[].
inline void PrimVerts( const BVH* blas, uint32_t prim, uint32_t& i0, uint32_t& i1, uint32_t& i2 )
{
	if (blas->vertIdx)
	{
		const uint32_t v = prim * 3;
		i0 = blas->vertIdx[v], i1 = blas->vertIdx[v + 1], i2 = blas->vertIdx[v + 2];
	}
	else i0 = prim * 3, i1 = i0 + 1, i2 = i0 + 2;
}

// Traverse one float binary BLAS with a double local ray, updating the world
// ray's hit record on a closer hit. 'instIdx' is recorded with the hit so the
// caller sees the input instance index, not the BLAS' local primitive id.
double IntersectBLAS( const BVH* blas, const bvhdblmat4& invTransform, uint64_t instIdx, RayEx& ray )
{
	double cost = 0;
	const bvhdbl3 O = tinybvh_transform_point( ray.O, invTransform );
	const bvhdbl3 D = tinybvh_transform_vector( ray.D, invTransform );
	const bvhdbl3 rD = tinybvh_rcp( D );
	const BVH::BVHNode* nodes = blas->bvhNode;
	const uint32_t* primIdx = blas->primIdx;
	const bvhvec4slice& verts = blas->verts;
	uint64_t stack[TINYBVH_STACK_SIZE];
	uint32_t stackPtr = 0;
	uint64_t nodeIdx = 0;
	while (1)
	{
		cost += blas->c_trav;
		const BVH::BVHNode& node = nodes[nodeIdx];
		if (node.isLeaf())
		{
			for (uint64_t i = 0; i < node.triCount; i++, cost += blas->c_int)
			{
				const uint32_t prim = primIdx[node.leftFirst + i];
				uint32_t i0, i1, i2;
				PrimVerts( blas, prim, i0, i1, i2 );
				double t, u, v;
				if (TriangleHit( verts[i0], verts[i1], verts[i2], O, D, ray.hit.t, t, u, v ))
				{
					ray.hit.t = t, ray.hit.u = u, ray.hit.v = v;
					ray.hit.prim = prim, ray.hit.inst = instIdx;
				}
			}
			if (stackPtr == 0) break; else nodeIdx = stack[--stackPtr];
			continue;
		}
		const BVH::BVHNode* child1 = nodes + node.leftFirst;
		const BVH::BVHNode* child2 = child1 + 1;
		double dist1 = SlabT( Promote( child1->aabbMin ), Promote( child1->aabbMax ), O, rD, ray.hit.t );
		double dist2 = SlabT( Promote( child2->aabbMin ), Promote( child2->aabbMax ), O, rD, ray.hit.t );
		if (dist1 > dist2) tinybvh_swap( dist1, dist2 ), tinybvh_swap( child1, child2 );
		if (dist1 == BVH_DBL_FAR)
		{
			if (stackPtr == 0) break; else nodeIdx = stack[--stackPtr];
			continue;
		}
		nodeIdx = (uint64_t)( child1 - nodes );
		if (dist2 != BVH_DBL_FAR) stack[stackPtr++] = (uint64_t)( child2 - nodes );
	}
	return cost;
}

// Occlusion variant: no mutable ray, early-out on the first triangle hit in
// [0, ray.hit.t). Assumes the instance mask has already been tested.
bool OccludedBLAS( const BVH* blas, const bvhdblmat4& invTransform, const RayEx& ray )
{
	const bvhdbl3 O = tinybvh_transform_point( ray.O, invTransform );
	const bvhdbl3 D = tinybvh_transform_vector( ray.D, invTransform );
	const bvhdbl3 rD = tinybvh_rcp( D );
	const BVH::BVHNode* nodes = blas->bvhNode;
	const uint32_t* primIdx = blas->primIdx;
	const bvhvec4slice& verts = blas->verts;
	uint64_t stack[TINYBVH_STACK_SIZE];
	uint32_t stackPtr = 0;
	uint64_t nodeIdx = 0;
	while (1)
	{
		const BVH::BVHNode& node = nodes[nodeIdx];
		if (node.isLeaf())
		{
			for (uint64_t i = 0; i < node.triCount; i++)
			{
				const uint32_t prim = primIdx[node.leftFirst + i];
				uint32_t i0, i1, i2;
				PrimVerts( blas, prim, i0, i1, i2 );
				double t, u, v;
				if (TriangleHit( verts[i0], verts[i1], verts[i2], O, D, ray.hit.t, t, u, v )) return true;
			}
			if (stackPtr == 0) return false; else nodeIdx = stack[--stackPtr];
			continue;
		}
		const BVH::BVHNode* child1 = nodes + node.leftFirst;
		const BVH::BVHNode* child2 = child1 + 1;
		double dist1 = SlabT( Promote( child1->aabbMin ), Promote( child1->aabbMax ), O, rD, ray.hit.t );
		double dist2 = SlabT( Promote( child2->aabbMin ), Promote( child2->aabbMax ), O, rD, ray.hit.t );
		if (dist1 > dist2) tinybvh_swap( dist1, dist2 ), tinybvh_swap( child1, child2 );
		if (dist1 == BVH_DBL_FAR)
		{
			if (stackPtr == 0) return false; else nodeIdx = stack[--stackPtr];
			continue;
		}
		nodeIdx = (uint64_t)( child1 - nodes );
		if (dist2 != BVH_DBL_FAR) stack[stackPtr++] = (uint64_t)( child2 - nodes );
	}
}

} // anonymous namespace

void MixedBVH::RefreshInstanceBounds()
{
	inverseTransforms.resize( instanceCount );
	worldMin.resize( instanceCount );
	worldMax.resize( instanceCount );
	for (uint32_t i = 0; i < instanceCount; i++)
	{
		const MixedInstance& inst = instanceList[i];
		InvertAffine( inst.transform, inverseTransforms[i] );
		// World-space bounds from the BLAS root bounds, with float corners promoted
		// to double before the affine transform. Mirroring and shear are handled by
		// taking the min/max over all eight transformed corners.
		const bvhdbl3 bmin = Promote( inst.blas->aabbMin ), bmax = Promote( inst.blas->aabbMax );
		bvhdbl3 mn( BVH_DBL_FAR ), mx( -BVH_DBL_FAR );
		for (int32_t j = 0; j < 8; j++)
		{
			const bvhdbl3 p( j & 1 ? bmax.x : bmin.x, j & 2 ? bmax.y : bmin.y, j & 4 ? bmax.z : bmin.z );
			const bvhdbl3 t = tinybvh_transform_point( p, inst.transform );
			mn = tinybvh_min( mn, t ), mx = tinybvh_max( mx, t );
		}
		worldMin[i] = mn, worldMax[i] = mx;
	}
}

void MixedBVH::Build( const MixedInstance* instances, uint32_t count )
{
	BVH_FATAL_ERROR_IF( instances == nullptr, "MixedBVH::Build( .. ), instance array is null." );
	BVH_FATAL_ERROR_IF( count == 0, "MixedBVH::Build( .. ), instanceCount == 0." );
	for (uint32_t i = 0; i < count; i++)
	{
		const BVH* blas = instances[i].blas;
		BVH_FATAL_ERROR_IF( blas == nullptr, "MixedBVH::Build( .. ), instance has no BLAS." );
		BVH_FATAL_ERROR_IF( blas->layout != LAYOUT_BVH || blas->bvhNode == 0 || blas->triCount == 0 || blas->isTLAS(),
			"MixedBVH::Build( .. ), the BLAS must be a non-empty plain binary triangle BVH." );
	}
	instanceList = instances, instanceCount = count; // borrowed until the next Build or destruction
	RefreshInstanceBounds();
	std::vector<bvhdbl3> boxes( (size_t)count * 2 );
	for (uint32_t i = 0; i < count; i++) boxes[i * 2] = worldMin[i], boxes[i * 2 + 1] = worldMax[i];
	// Native double top-level tree over world-space instance AABBs; the instance
	// array is referenced, not copied, and stays alive as required by the API.
	topLevel.BuildAABB( boxes.data(), (uint64_t)count );
}

void MixedBVH::Refit()
{
	BVH_FATAL_ERROR_IF( instanceList == nullptr || instanceCount == 0, "MixedBVH::Refit( .. ), build the scene first." );
	BVH_FATAL_ERROR_IF( topLevel.bvhNode == 0, "MixedBVH::Refit( .. ), top-level tree is missing." );
	RefreshInstanceBounds();
	// Bounds-only post-order pass over the reachable nodes. Node links, leaf
	// ranges and the prim/instance arrangement are never touched, so nothing is
	// rebuilt; the explicit stack does not rely on the node order.
	BVH_Double::BVHNode* nodes = topLevel.bvhNode;
	const uint64_t* primIdx = topLevel.primIdx;
	struct Visit { uint64_t node; bool expanded; };
	std::vector<Visit> visit;
	visit.push_back( { 0, false } );
	while (!visit.empty())
	{
		const Visit v = visit.back();
		visit.pop_back();
		BVH_Double::BVHNode& node = nodes[v.node];
		if (node.isLeaf())
		{
			bvhdbl3 mn( BVH_DBL_FAR ), mx( -BVH_DBL_FAR );
			for (uint64_t j = 0; j < node.triCount; j++)
			{
				const uint64_t instIdx = primIdx[node.leftFirst + j];
				mn = tinybvh_min( mn, worldMin[instIdx] ), mx = tinybvh_max( mx, worldMax[instIdx] );
			}
			node.aabbMin = mn, node.aabbMax = mx;
		}
		else if (!v.expanded)
		{
			visit.push_back( { v.node, true } );	// compute this node's bounds after the children
			visit.push_back( { node.leftFirst, false } );
			visit.push_back( { node.leftFirst + 1, false } );
		}
		else
		{
			const BVH_Double::BVHNode& l = nodes[node.leftFirst];
			const BVH_Double::BVHNode& r = nodes[node.leftFirst + 1];
			node.aabbMin = tinybvh_min( l.aabbMin, r.aabbMin ), node.aabbMax = tinybvh_max( l.aabbMax, r.aabbMax );
		}
	}
	topLevel.aabbMin = nodes[0].aabbMin, topLevel.aabbMax = nodes[0].aabbMax;
}

int32_t MixedBVH::Intersect( RayEx& ray ) const
{
	BVH_FATAL_ERROR_IF( topLevel.bvhNode == 0, "MixedBVH::Intersect( .. ), scene has not been built." );
	double cost = 0;
	const BVH_Double::BVHNode* nodes = topLevel.bvhNode;
	const uint64_t* primIdx = topLevel.primIdx;
	uint64_t stack[TINYBVH_STACK_SIZE];
	uint32_t stackPtr = 0;
	uint64_t nodeIdx = 0;
	while (1)
	{
		cost += topLevel.c_trav;
		const BVH_Double::BVHNode& node = nodes[nodeIdx];
		if (node.isLeaf())
		{
			for (uint64_t i = 0; i < node.triCount; i++)
			{
				const uint64_t instIdx = primIdx[node.leftFirst + i];
				const MixedInstance& inst = instanceList[instIdx];
				// A rejected instance must not occlude or shadow a farther accepted
				// one: masks are tested per instance and traversal simply continues.
				if (!( inst.mask & ray.mask )) continue;
				cost += IntersectBLAS( inst.blas, inverseTransforms[instIdx], instIdx, ray );
			}
			if (stackPtr == 0) break; else nodeIdx = stack[--stackPtr];
			continue;
		}
		const BVH_Double::BVHNode* child1 = nodes + node.leftFirst;
		const BVH_Double::BVHNode* child2 = child1 + 1;
		double dist1 = SlabT( child1->aabbMin, child1->aabbMax, ray.O, ray.rD, ray.hit.t );
		double dist2 = SlabT( child2->aabbMin, child2->aabbMax, ray.O, ray.rD, ray.hit.t );
		if (dist1 > dist2) tinybvh_swap( dist1, dist2 ), tinybvh_swap( child1, child2 );
		if (dist1 == BVH_DBL_FAR)
		{
			if (stackPtr == 0) break; else nodeIdx = stack[--stackPtr];
			continue;
		}
		nodeIdx = (uint64_t)( child1 - nodes );
		if (dist2 != BVH_DBL_FAR) stack[stackPtr++] = (uint64_t)( child2 - nodes );
	}
	return (int32_t)cost;
}

bool MixedBVH::IsOccluded( const RayEx& ray ) const
{
	BVH_FATAL_ERROR_IF( topLevel.bvhNode == 0, "MixedBVH::IsOccluded( .. ), scene has not been built." );
	const BVH_Double::BVHNode* nodes = topLevel.bvhNode;
	const uint64_t* primIdx = topLevel.primIdx;
	uint64_t stack[TINYBVH_STACK_SIZE];
	uint32_t stackPtr = 0;
	uint64_t nodeIdx = 0;
	while (1)
	{
		const BVH_Double::BVHNode& node = nodes[nodeIdx];
		if (node.isLeaf())
		{
			for (uint64_t i = 0; i < node.triCount; i++)
			{
				const uint64_t instIdx = primIdx[node.leftFirst + i];
				const MixedInstance& inst = instanceList[instIdx];
				if (!( inst.mask & ray.mask )) continue;
				if (OccludedBLAS( inst.blas, inverseTransforms[instIdx], ray )) return true;
			}
			if (stackPtr == 0) return false; else nodeIdx = stack[--stackPtr];
			continue;
		}
		const BVH_Double::BVHNode* child1 = nodes + node.leftFirst;
		const BVH_Double::BVHNode* child2 = child1 + 1;
		double dist1 = SlabT( child1->aabbMin, child1->aabbMax, ray.O, ray.rD, ray.hit.t );
		double dist2 = SlabT( child2->aabbMin, child2->aabbMax, ray.O, ray.rD, ray.hit.t );
		if (dist1 > dist2) tinybvh_swap( dist1, dist2 ), tinybvh_swap( child1, child2 );
		if (dist1 == BVH_DBL_FAR)
		{
			if (stackPtr == 0) return false; else nodeIdx = stack[--stackPtr];
			continue;
		}
		nodeIdx = (uint64_t)( child1 - nodes );
		if (dist2 != BVH_DBL_FAR) stack[stackPtr++] = (uint64_t)( child2 - nodes );
	}
}

} // namespace tinybvh
