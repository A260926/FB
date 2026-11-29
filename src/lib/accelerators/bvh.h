//
//  bvh.h
//  c-ray
//
//  Created by Arsène Pérard-Gayot on 07/06/2020.
//  Copyright © 2020-2025 Arsène Pérard-Gayot (@madmann91), Valtteri Koskivuori. All rights reserved.
//

#pragma once

#include <renderer/samplers/sampler.h>
#include <renderer/instance.h>
#include "normal_cone.h"

#include <stdbool.h>
#include <stddef.h>

struct lightRay;
struct hitRecord;
struct mesh;
struct poly;
struct boundingBox;

struct bvh;

/// Counters for a single top-level BVH traversal.
struct bvh_query_stats {
	size_t node_tests;      // TLAS and BLAS node AABB tests actually performed
	size_t triangle_tests;  // Triangle intersection tests actually performed
	size_t cone_rejects;    // BLAS subtrees skipped entirely by normal cones
};

/// Per-query context carried through a mesh BLAS traversal.  A NULL summary
/// disables both per-triangle side tests and cone culling (legacy behavior).
struct blas_query {
	const struct mesh *mesh;
	const struct sidedness_summary *summary;
	const struct normal_cone *cones;
	bool mirrored;
	struct bvh_query_stats *stats;
};

/// Returns the bounding box of the root of the given BVH
struct boundingBox get_root_bbox(const struct bvh *bvh);

/// Returns the transformed bounding box of the BVH, using a better approximation than transforming
/// the root bounding box.
struct boundingBox get_transformed_root_bbox(const struct bvh *bvh, const struct matrix4x4 *);

/// Builds a BVH for a given mesh
/// @param mesh Mesh containing polygons to process
/// @param count Amount of polygons given
struct bvh *build_mesh_bvh(const struct mesh *mesh);

/// Builds a top-level BVH for a given set of instances
/// @param instances Instances to build a top-level BVH for
/// @param instanceCount Amount of instances
struct bvh *build_top_level_bvh(const struct instance *instances);

/// Intersect a ray with a scene top-level BVH
bool traverse_top_level_bvh(
	const struct instance *instances,
	const struct bvh *bvh,
	const struct lightRay *ray,
	struct hitRecord *isect,
	sampler *sampler);

/// Same traversal as traverse_top_level_bvh(), sharing the production code
/// path, additionally recording what the traversal actually inspected.
/// When `stats` is non-NULL it is zeroed before the query.
bool traverse_top_level_bvh_stats(
	const struct instance *instances,
	const struct bvh *bvh,
	const struct lightRay *ray,
	struct hitRecord *isect,
	sampler *sampler,
	struct bvh_query_stats *stats);

bool traverse_bottom_level_bvh(
	const struct mesh *mesh,
	const struct lightRay *ray,
	struct hitRecord *isect,
	sampler *sampler);

/// Binding-aware mesh BLAS traversal used by mesh instances.  The query
/// object carries the material-set summary, the geometry cones, the instance
/// mirroring flag and the shared statistics counters.
bool traverse_bottom_level_bvh_query(
	const struct mesh *mesh,
	const struct lightRay *ray,
	struct hitRecord *isect,
	struct blas_query *query);

/// Number of nodes stored in the BVH (used by the normal cone code).
size_t bvh_node_count(const struct bvh *bvh);

/// Writes the first child/primitive index and the primitive count of a node.
/// A count of zero means the node is inner and first_child_or_prim is the
/// index of its first (left) child.
void bvh_node_get_indices(const struct bvh *bvh, size_t node, size_t *first, size_t *count);

/// Returns the index of child `which` (0 == left, 1 == right) of an inner node.
size_t bvh_node_child(const struct bvh *bvh, size_t node, unsigned which);

/// Maps a BVH slot index to the actual mesh polygon / instance index.
size_t bvh_prim_index(const struct bvh *bvh, size_t slot);

/// Frees the memory allocated by the given BVH
void destroy_bvh(struct bvh *);
