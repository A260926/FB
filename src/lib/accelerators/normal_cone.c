//
//  normal_cone.c
//  c-ray
//
//  See normal_cone.h for the rationale and the conservativity rules.
//

#include "../../includes.h"
#include "normal_cone.h"
#include "bvh.h"

#include <common/vector.h>
#include <datatypes/mesh.h>
#include <datatypes/poly.h>
#include <datatypes/lightray.h>

#include <math.h>
#include <float.h>
#include <stdlib.h>

// Extra angular slack (radians) added to every cone so that ordinary floating
// point rounding can never turn a genuinely contained normal into one that
// appears outside the cone.
#define CONE_ANGLE_EPS 1e-4f
// Cones wider than this half-angle are disabled outright: they would cull
// almost nothing and their arithmetic gets unstable near the equator.
#define CONE_MAX_ANGLE  (PI / 2.0f - 0.02f)
// A triangle whose sine of the angle between its edges is below this is
// considered degenerate and ignored while building the cones.
#define DEGEN_SINE_EPS  1e-7f

static struct vector triangle_geometric_normal(const struct mesh *mesh, const struct poly *p, bool *degenerate) {
	const struct vector p0 = mesh->vbuf.vertices[p->vertexIndex[0]];
	const struct vector p1 = mesh->vbuf.vertices[p->vertexIndex[1]];
	const struct vector p2 = mesh->vbuf.vertices[p->vertexIndex[2]];
	const struct vector e1 = vec_sub(p1, p0);
	const struct vector e2 = vec_sub(p2, p0);
	struct vector n = vec_cross(e1, e2);
	const float n_len2 = vec_dot(n, n);
	const float scale = vec_dot(e1, e1) * vec_dot(e2, e2);
	*degenerate = !(scale > 0.0f) || n_len2 <= (DEGEN_SINE_EPS * DEGEN_SINE_EPS) * scale;
	if (*degenerate) return vec_zero();
	return vec_scale(n, 1.0f / sqrtf(n_len2));
}

static struct normal_cone cone_disabled(void) {
	return (struct normal_cone){ .axis = vec_zero(), .cos_half_angle = -1.0f, .valid = false };
}

static struct normal_cone cone_from_normal(struct vector n) {
	return (struct normal_cone){
		.axis = n,
		.cos_half_angle = cosf(CONE_ANGLE_EPS),
		.valid = true
	};
}

// Merges two cones.  The result is conservative: every direction contained by
// either input is contained by the output, or the output is disabled.
static struct normal_cone cone_merge(struct normal_cone a, struct normal_cone b) {
	if (!a.valid) return a;
	if (!b.valid) return b;

	const float dot = vec_dot(a.axis, b.axis);
	const float clamped = fmaxf(-1.0f, fminf(1.0f, dot));
	const float angle_between = acosf(clamped);
	const float theta_a = acosf(fmaxf(-1.0f, fminf(1.0f, a.cos_half_angle)));
	const float theta_b = acosf(fmaxf(-1.0f, fminf(1.0f, b.cos_half_angle)));

	// One cone already encloses the other.
	if (theta_a + angle_between <= theta_b + CONE_ANGLE_EPS) return b;
	if (theta_b + angle_between <= theta_a + CONE_ANGLE_EPS) return a;

	// Opposite or near-opposite directions cannot share a useful cone without
	// covering (nearly) the whole sphere, so disable rather than risk culling a
	// triangle that is actually front facing.
	if (dot < 0.0f) return cone_disabled();

	const float theta = 0.5f * (theta_a + theta_b + angle_between) + CONE_ANGLE_EPS;
	if (!(theta < CONE_MAX_ANGLE)) return cone_disabled();

	// Rotate axis A towards axis B by (theta - theta_a).
	const float rotation = theta - theta_a;
	const float sin_ab = sqrtf(fmaxf(0.0f, 1.0f - clamped * clamped));
	struct vector perpendicular = vec_sub(b.axis, vec_scale(a.axis, clamped));
	if (vec_dot(perpendicular, perpendicular) <= FLT_EPSILON) {
		// Axes coincide; the enclosing angle is simply the larger half-angle.
		return (struct normal_cone){ .axis = a.axis, .cos_half_angle = cosf(theta), .valid = true };
	}
	perpendicular = vec_scale(perpendicular, 1.0f / sin_ab);
	struct vector axis = vec_add(
		vec_scale(a.axis, cosf(rotation)),
		vec_scale(perpendicular, sinf(rotation)));
	const float axis_len = sqrtf(vec_dot(axis, axis));
	if (!(axis_len > FLT_EPSILON)) return cone_disabled();
	axis = vec_scale(axis, 1.0f / axis_len);
	return (struct normal_cone){ .axis = axis, .cos_half_angle = cosf(theta), .valid = true };
}

struct normal_cone *normal_cone_build(const struct mesh *mesh, const struct bvh *bvh) {
	if (!mesh || !bvh) return NULL;
	const size_t node_count = bvh_node_count(bvh);
	if (!node_count) return NULL;
	struct normal_cone *cones = calloc(node_count, sizeof(*cones));
	if (!cones) return NULL;
	// Whether the subtree contains at least one non-degenerate face.  A node
	// without any valid face is the identity element of cone merging: it must
	// not disable its parent, since it can never produce a hit anyway.
	bool *has_face = calloc(node_count, sizeof(bool));
	if (!has_face) {
		free(cones);
		return NULL;
	}
	for (size_t i = 0; i < node_count; ++i) cones[i] = cone_disabled();

	// Children are always allocated after their parent, so a reverse walk
	// visits every child before the node that owns it.
	for (size_t node = node_count; node-- > 0;) {
		size_t first = 0, count = 0;
		bvh_node_get_indices(bvh, node, &first, &count);
		if (count > 0) {
			// Leaf: merge the cones of the individual geometric normals.
			struct normal_cone merged = cone_disabled();
			bool have = false;
			for (size_t i = 0; i < count; ++i) {
				const size_t poly_index = bvh_prim_index(bvh, first + i);
				bool degenerate = false;
				const struct vector n = triangle_geometric_normal(mesh, &mesh->polygons[poly_index], &degenerate);
				if (degenerate) continue;
				if (!have) {
					merged = cone_from_normal(n);
					have = true;
				} else {
					merged = cone_merge(merged, cone_from_normal(n));
				}
			}
			cones[node] = merged; // Stays disabled if the leaf had no valid face.
			has_face[node] = have;
		} else {
			// Inner node: combine the two child cones, ignoring empty subtrees.
			const size_t left = bvh_node_child(bvh, node, 0);
			const size_t right = bvh_node_child(bvh, node, 1);
			if (has_face[left] && has_face[right])
				cones[node] = cone_merge(cones[left], cones[right]);
			else if (has_face[left])
				cones[node] = cones[left];
			else if (has_face[right])
				cones[node] = cones[right];
			has_face[node] = has_face[left] || has_face[right];
		}
	}
	free(has_face);
	return cones;
}

void normal_cone_destroy(struct normal_cone *cones) {
	free(cones);
}

bool sidedness_summary_slot_single(const struct sidedness_summary *summary, unsigned slot) {
	return summary && slot < summary->slot_count && summary->slot_single[slot];
}

bool sidedness_summary_reject_node(
	const struct sidedness_summary *summary,
	const struct normal_cone *cones,
	size_t node,
	const struct lightRay *local_ray,
	bool mirrored)
{
	if (!summary || !cones || !local_ray) return false;
	if (node >= summary->node_count) return false;
	if (!summary->node_all_single[node]) return false;
	const struct normal_cone cone = cones[node];
	if (!cone.valid) return false;

	const float dir_len2 = vec_dot(local_ray->direction, local_ray->direction);
	if (!(dir_len2 > FLT_EPSILON)) return false;
	struct vector dir = vec_scale(local_ray->direction, 1.0f / sqrtf(dir_len2));
	const struct vector axis = mirrored ? vec_negate(cone.axis) : cone.axis;

	const float along = vec_dot(axis, dir);
	const float perp_len = sqrtf(fmaxf(0.0f, 1.0f - along * along));
	const float theta = acosf(fmaxf(-1.0f, fminf(1.0f, cone.cos_half_angle)));
	// Minimum of dot(n, dir) over all unit normals n inside the cone.  The
	// stored cone was deliberately widened at construction time, so this bound
	// already contains the floating-point slack and never under-reports the
	// angular spread of the real geometric normals.
	const float min_dot = cosf(theta) * along - sinf(theta) * perp_len;
	// A front-facing hit requires dot(n, dir) < 0.  When even the smallest
	// possible dot product is non-negative the whole subtree is back facing.
	return min_dot >= 0.0f;
}

static bool slot_is_single(const struct sidedness_summary *summary, unsigned slot) {
	return sidedness_summary_slot_single(summary, slot);
}

struct sidedness_summary *sidedness_summary_build(
	const struct mesh *mesh,
	const struct bvh *bvh,
	const struct normal_cone *cones,
	const bool *double_sided,
	size_t slot_count)
{
	if (!mesh || !bvh || !cones) return NULL;
	const size_t node_count = bvh_node_count(bvh);
	if (!node_count) return NULL;

	struct sidedness_summary *summary = calloc(1, sizeof(*summary));
	if (!summary) return NULL;
	summary->slot_count = slot_count;
	summary->node_count = node_count;
	summary->slot_single = calloc(slot_count ? slot_count : 1, sizeof(bool));
	summary->node_all_single = calloc(node_count, sizeof(bool));
	if (!summary->slot_single || !summary->node_all_single) {
		sidedness_summary_destroy(summary);
		return NULL;
	}
	for (size_t i = 0; i < slot_count; ++i)
		summary->slot_single[i] = !double_sided[i];

	for (size_t node = node_count; node-- > 0;) {
		size_t first = 0, count = 0;
		bvh_node_get_indices(bvh, node, &first, &count);
		if (count > 0) {
			bool all_single = true;
			for (size_t i = 0; i < count; ++i) {
				const size_t poly_index = bvh_prim_index(bvh, first + i);
				const struct poly *p = &mesh->polygons[poly_index];
				// Degenerate faces can never produce a hit, so they do not
				// veto a node rejection.  Every *valid* face must be single
				// sided for the currently bound set.
				bool degenerate = false;
				struct vector unused = triangle_geometric_normal(mesh, p, &degenerate);
				(void)unused;
				if (degenerate) continue;
				if (!slot_is_single(summary, p->materialIndex)) {
					all_single = false;
					break;
				}
			}
			summary->node_all_single[node] = all_single;
		} else {
			const size_t left = bvh_node_child(bvh, node, 0);
			const size_t right = bvh_node_child(bvh, node, 1);
			summary->node_all_single[node] =
				summary->node_all_single[left] && summary->node_all_single[right];
		}
	}
	return summary;
}

void sidedness_summary_destroy(struct sidedness_summary *summary) {
	if (!summary) return;
	free(summary->node_all_single);
	free(summary->slot_single);
	free(summary);
}
