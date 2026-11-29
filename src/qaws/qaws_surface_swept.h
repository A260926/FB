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

/* Replace the Frenet frame of an existing swept surface with an adaptive
   rotation-minimizing (Bishop) frame field built per source knot span, or
   release it.

   angular_tolerance is the construction target in radians: a positive value
   in [1e-7, 1e-3] (re)builds the field so a stored frame is within that
   angular error of a per-span dense reference, however narrow a knot span
   is; zero releases the field and restores the Frenet behavior.
   initial_normal is projected onto the normal plane of the path's start
   tangent (NULL: a perpendicular chosen from the tangent alone); a normal
   parallel to the tangent, a non-finite value or an out-of-range tolerance
   is refused and the surface keeps its current mode. The surface identity
   and the borrowed path/profile are unchanged; the field's blocks come from
   the surface's own allocator. */
qaws_status qaws_surface_swept_set_rmf(
	qaws_surface* surface,
	qaws_vec3 const* initial_normal,
	qaws_scalar angular_tolerance);

#endif /* QAWS_SURFACE_SWEPT_H */
