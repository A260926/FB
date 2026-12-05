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

/* Switch an existing swept surface to the adaptive Bishop (rotation-minimizing,
   parallel-transport) frame field built per source knot span by the shared
   qaws_sweep_rmf module; the position, derivatives and normal then all come
   from that one continuous field (no Frenet inflection jump, no twist about the
   tangent). initial_normal is projected onto the normal plane of the path start
   tangent; NULL selects a perpendicular direction from the tangent alone.
   angular_tolerance is the angular error target in radians, supported in
   [1e-7, 1e-3] (NaN, out-of-range and non-finite values are refused).
   Passing angular_tolerance == 0 releases the RMF field and restores the
   original per-query Frenet behavior. A failed enable or rebuild (bad normal,
   zero-speed path, allocation failure, ...) returns a non-success status and
   leaves the surface's current mode and field available. The field cache is
   allocated and freed through the allocator the surface was created with. */
qaws_status qaws_surface_swept_set_rmf(
	qaws_surface* surface,
	qaws_vec3 const* initial_normal,
	qaws_scalar angular_tolerance);

#endif /* QAWS_SURFACE_SWEPT_H */
