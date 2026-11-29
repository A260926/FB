#ifndef QAWS_INTERNAL_SWEEP_RMF_H
#define QAWS_INTERNAL_SWEEP_RMF_H

/*
 * Adaptive rotation-minimizing (Bishop) frame field shared by the swept and
 * pipe surfaces. The field is built per source knot span: every span gets its
 * own dense segment, the samples continue from span to span by double
 * reflection (core/qaws_frame_core.h), and each segment is refined until its
 * end frame agrees with a denser chain within the angular target. No fixed
 * table over the whole parameter domain is used, so a narrow span cannot be
 * skipped.
 */

#include "../qaws_platform.h"
#include "../qaws_types.h"
#include "../qaws_status.h"

typedef struct qaws_sweep_rmf_node
{
	qaws_scalar t;     /* original curve parameter */
	qaws_vec3 P;       /* point on the path */
	qaws_vec3 T;       /* unit tangent */
	qaws_vec3 N;       /* transported normal, unit and perpendicular to T */
	qaws_vec3 B;       /* T x N */
} qaws_sweep_rmf_node;

typedef struct qaws_sweep_rmf_field
{
	qaws_curve const* path;
	qaws_range path_range;          /* the path's original parameter interval */
	qaws_scalar angular_tolerance;  /* radians, the construction target */
	qaws_sweep_rmf_node* nodes;     /* strictly increasing t, span boundaries shared */
	unsigned int count;
	unsigned int capacity;
} qaws_sweep_rmf_field;

/* the supported angular_tolerance interval (radians) and the pipe's default */
#define QAWS_SWEEP_RMF_TOLERANCE_MIN QAWS_LITERAL(1.0e-7)
#define QAWS_SWEEP_RMF_TOLERANCE_MAX QAWS_LITERAL(1.0e-3)
#define QAWS_SWEEP_RMF_DEFAULT_TOLERANCE QAWS_LITERAL(1.0e-5)

/* Build a field over path's path_range. initial_normal is projected onto the
 * normal plane of the start tangent; NULL chooses a perpendicular from the
 * tangent alone. A non-finite tolerance, one outside [1e-7, 1e-3], a normal
 * parallel to the tangent, a zero speed, or an allocation failure is a
 * non-OK status and *out_field is left untouched. Every block comes from
 * allocator (NULL: the current allocator). */
qaws_status qaws_sweep_rmf_build(
	qaws_sweep_rmf_field** out_field,
	qaws_curve const* path,
	qaws_range path_range,
	qaws_vec3 const* initial_normal,
	qaws_scalar angular_tolerance,
	qaws_allocator const* allocator);

void qaws_sweep_rmf_release(
	qaws_sweep_rmf_field* field,
	qaws_allocator const* allocator);

/* The frame at normalized u in [0, 1] (t = path_range.min + u * span). The
 * path jet is in the original curve parameter; the frame is the one double
 * reflection from the table node at or below u, so the result is a pure
 * function of (field, u): the query order cannot change it. */
void qaws_sweep_rmf_frame(
	qaws_sweep_rmf_field const* field,
	qaws_scalar u,
	qaws_eval_result_3d* out_path,
	qaws_vec3* out_tangent,
	qaws_vec3* out_normal,
	qaws_vec3* out_binormal);

#endif /* QAWS_INTERNAL_SWEEP_RMF_H */
