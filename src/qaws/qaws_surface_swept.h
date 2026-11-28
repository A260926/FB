#include "qaws_platform.h"   /* (QAWS_SCALAR_IS_FLOAT: the precision this pass declares) */
#if QAWS_SCALAR_IS_FLOAT
#ifndef QAWS_SURFACE_SWEPT_H_F32
#define QAWS_SURFACE_SWEPT_H_F32
#define QAWS_SURFACE_SWEPT_H_BODY
#endif
#else
#ifndef QAWS_SURFACE_SWEPT_H_F64
#define QAWS_SURFACE_SWEPT_H_F64
#define QAWS_SURFACE_SWEPT_H_BODY
#endif
#endif
#ifdef QAWS_SURFACE_SWEPT_H_BODY
#undef QAWS_SURFACE_SWEPT_H_BODY
#define QAWS_SURFACE_SWEPT_H

#include "qaws_surface_types.h"

/* Swept surface: cross-section profile swept along a 3D path curve.
   S(u,v) = path(u) + profile_x(v) * N(u) + profile_y(v) * B(u)
   where N, B are the Frenet normal and binormal of the path.

   u parameter follows the path curve domain.
   v parameter follows the profile curve domain.

   The path must be a 3D curve. The profile must be a 2D curve whose
   x,y coordinates map to the normal and binormal directions of the frame.

   The surface borrows (does not own) the path and profile curves.
   The caller must keep both curves alive for the lifetime of the surface. */

typedef struct qaws_surface_swept_desc
{
	qaws_curve const* path;       /* 3D path curve (borrowed) */
	qaws_curve const* profile;    /* 2D cross-section curve (borrowed) */
	qaws_scalar scale;            /* uniform scale of cross-section (0 = default 1.0) */
} qaws_surface_swept_desc;

qaws_status qaws_surface_create_swept(
	qaws_surface** out_surface,
	qaws_surface_swept_desc const* desc);

/* Hang the cross-section on the adaptive Bishop (rotation-minimizing) frame field of
   qaws_sweep_rmf.c instead of the Frenet frame: one frame table over the path's own knot
   spans, each span sampled as densely as its turning asks for to keep the section's
   angular error within angular_tolerance radians (1e-7 .. 1e-3), the frame carried along
   the curve between the table's samples. The field is continuous through straight pieces
   and curvature zeros, free of the Frenet frame's flips and twist, and the same whatever
   order evaluations arrive in. Calling again with a new tolerance rebuilds the field;
   angular_tolerance 0 releases it and restores the Frenet behavior.
   initial_normal: the section normal at the path's start, projected on the normal plane
   of the start tangent (NULL: a perpendicular chosen from the tangent alone).
   A degenerate (zero-speed) path, an invalid normal, a NaN tolerance or one outside the
   band keeps the mode the surface is in and returns the fitting non-success status.
   Not thread-safe with concurrent evaluation of this surface. */
qaws_status qaws_surface_swept_set_rmf(
	qaws_surface* surface,
	qaws_vec3 const* initial_normal,
	qaws_scalar angular_tolerance);

#endif /* QAWS_SURFACE_SWEPT_H */
