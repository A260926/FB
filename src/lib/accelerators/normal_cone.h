//
//  normal_cone.h
//  c-ray
//
//  Conservative per-BVH-node normal cones used for back-face culling.
//
//  A cone is described by an (unnormalized) axis vector and a cosine of its
//  half-angle, measured from the axis.  A cone with `valid == false` is
//  treated as the whole sphere: it can never be used for culling.  Cones are
//  built in mesh local space from the geometric normals of the non-degenerate
//  triangles of a mesh; smooth (interpolated) normals are never consulted.
//
//  The cones live alongside the shared mesh BLAS, while the per-material-set
//  culling summary (which slot is single sided and whether every triangle of a
//  node is currently back-facing) is stored separately so that the geometry
//  tree can keep being shared across instances and material sets.
//

#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <common/vector.h>

struct mesh;
struct bvh;
struct lightRay;

/// A conservative normal cone.  `axis` need not be normalized; `cos_half_angle`
/// is expressed relative to the (normalized) axis direction.
struct normal_cone {
	struct vector axis;
	float cos_half_angle;
	bool valid;
};

/// Builds the conservative normal cones for every node of the given BLAS.
/// The returned array has one entry per BVH node (see bvh_node_count()).
/// Degenerate triangles are ignored while building, but they never disable a
/// cone: a cone only gets disabled when opposite directions, an overly wide
/// cone or numerically uncertain arithmetic make a conservative bound
/// impossible.  Coplanar, same-oriented triangles always produce a valid cone.
struct normal_cone *normal_cone_build(const struct mesh *mesh, const struct bvh *bvh);

/// Frees an array returned by normal_cone_build().
void normal_cone_destroy(struct normal_cone *cones);

/// Binding-dependent culling summary for one mesh BLAS and one material set.
/// The geometry tree is shared; one summary is built per material set.
struct sidedness_summary {
	/// True when every non-degenerate triangle reachable from the BVH node
	/// with the same index uses a single-sided slot.
	bool *node_all_single;
	/// Indexed by material slot: true when that slot is single sided.
	bool *slot_single;
	size_t slot_count;
	size_t node_count;
};

/// True when the given material slot is single sided in this summary.
bool sidedness_summary_slot_single(const struct sidedness_summary *summary, unsigned slot);

/// Recomputes the binding-dependent culling summary of a mesh BLAS.
/// @param mesh         Mesh whose BLAS the cones were built for.
/// @param bvh          The mesh BLAS.
/// @param cones        Geometry cones from normal_cone_build().
/// @param double_sided Per-material-slot sidedness (true == double sided).
/// @param slot_count   Number of entries in double_sided.
/// The returned summary is owned by the caller and must be released with
/// sidedness_summary_destroy().  It is rebuilt, never patched, whenever slot
/// sidedness, the set of slots or a material-set binding changes.
struct sidedness_summary *sidedness_summary_build(
	const struct mesh *mesh,
	const struct bvh *bvh,
	const struct normal_cone *cones,
	const bool *double_sided,
	size_t slot_count);

void sidedness_summary_destroy(struct sidedness_summary *summary);

/// True when every *valid* (non-degenerate) triangle under BVH node `node` is
/// single sided for the currently bound material set, and the node's geometry
/// cone proves the whole subtree is back-facing for the local-space ray.
/// `mirrored` is true when the instance transform has a negative determinant.
/// Mixed or double-sided slots, invalid cones and degenerate triangles force a
/// false result so traversal stays correct.
bool sidedness_summary_reject_node(
	const struct sidedness_summary *summary,
	const struct normal_cone *cones,
	size_t node,
	const struct lightRay *local_ray,
	bool mirrored);
