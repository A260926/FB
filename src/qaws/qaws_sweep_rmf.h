#ifndef QAWS_SWEEP_RMF_H
#define QAWS_SWEEP_RMF_H

#include "qaws_status.h"
#include "qaws_types.h"
#include "qaws_allocator.h"

/*
 * The adaptive Bishop (rotation-minimizing, parallel-transport) frame field
 * shared by the swept and pipe surfaces (qaws_sweep_rmf.c): one table of
 * frames over the path's own knot spans, each span sampled as densely as its
 * turning asks for, the frame carried from sample to sample by the
 * double-reflection step (core/qaws_frame_core.h; Wang et al. 2008). Between
 * samples a query keeps transporting along the curve from the sample at or
 * below it, so the field is one continuous, twist-free frame field wherever
 * the path's speed does not vanish (straight pieces and inflections
 * included), independent of the order queries arrive in.
 *
 * The field borrows nothing: it can be queried after the build returns, from
 * any thread, while no rebuild happens.
 */

typedef struct qaws_sweep_rmf_field qaws_sweep_rmf_field;

/* Build the field over the path's spans for the angular error target
   angular_tolerance (radians, 1e-7 .. 1e-3). initial_normal is the section
   normal at the path's start, projected on the normal plane of the start
   tangent (NULL, or one whose projection vanishes is NOT: an invalid normal
   is QAWS_STATUS_INVALID_ARGUMENT; NULL picks a perpendicular from the start
   tangent alone, the direction qaws_surface_create_pipe starts from). A path
   whose speed vanishes anywhere is QAWS_STATUS_DEGENERATE_CURVE. The cache
   comes from allocator (NULL: the current one); release it with
   qaws_sweep_rmf_destroy and the same allocator. */
qaws_status qaws_sweep_rmf_build(
	qaws_sweep_rmf_field** out_field,
	qaws_curve const* path,
	qaws_vec3 const* initial_normal,
	qaws_scalar angular_tolerance,
	qaws_allocator const* allocator);

void qaws_sweep_rmf_destroy(
	qaws_sweep_rmf_field* field,
	qaws_allocator const* allocator);

/* The field's frame at normalized u in [0,1] over the path's range (clamped
   outside): the table sample at or below u, carried to (position, tangent)
   by one double-reflection step. position and tangent are the caller's
   evaluation of the path at u; the tangent need not be unit but must not
   vanish. out_binormal is the tangent cross the normal. */
void qaws_sweep_rmf_frame(
	qaws_vec3* out_normal,
	qaws_vec3* out_binormal,
	qaws_sweep_rmf_field const* field,
	qaws_scalar u,
	qaws_vec3 position,
	qaws_vec3 tangent);

#endif /* QAWS_SWEEP_RMF_H */
