#include "qaws_platform.h"   /* (QAWS_SCALAR_IS_FLOAT: the precision this pass declares) */
#if QAWS_SCALAR_IS_FLOAT
#ifndef QAWS_SURFACE_PIPE_H_F32
#define QAWS_SURFACE_PIPE_H_F32
#define QAWS_SURFACE_PIPE_H_BODY
#endif
#else
#ifndef QAWS_SURFACE_PIPE_H_F64
#define QAWS_SURFACE_PIPE_H_F64
#define QAWS_SURFACE_PIPE_H_BODY
#endif
#endif
#ifdef QAWS_SURFACE_PIPE_H_BODY
#undef QAWS_SURFACE_PIPE_H_BODY
#define QAWS_SURFACE_PIPE_H

#include "qaws_surface_types.h"
#include "qaws_curve.h"

/* Pipe surface: sweeps a circular or elliptical cross-section along a 3D path curve.
   S(u,v) = path(u) + radius_x * cos(2*pi*v) * N(u) + radius_y * sin(2*pi*v) * B(u)

   u parameterizes along the path [0,1], v parameterizes around the cross-section [0,1].
   N(u), B(u) are a rotation-minimizing (parallel transport) frame along the path curve, by double reflection.
   For circular pipe, set radius_x = radius_y. */

typedef struct qaws_surface_pipe_desc
{
	qaws_curve const* path;        /* 3D path curve (borrowed) */
	qaws_scalar radius_x;          /* cross-section radius in normal direction */
	qaws_scalar radius_y;          /* cross-section radius in binormal direction (0 = same as radius_x) */
} qaws_surface_pipe_desc;

qaws_status qaws_surface_create_pipe(
	qaws_surface** out_surface,
	qaws_surface_pipe_desc const* desc);

/* Replace the adaptive rotation-minimizing (Bishop) frame field of an
   existing pipe, or release it. A pipe is created with an adaptive field at
   the 1e-5 angular target, started from the pipe's original start direction.

   angular_tolerance is the construction target in radians: a positive value
   in [1e-7, 1e-3] (re)builds the field per source knot span so a stored
   frame is within that angular error of a per-span dense reference, however
   narrow a knot span is; zero releases the field and restores the pipe's
   original fixed-table frame behavior. initial_normal is projected onto the
   normal plane of the path's start tangent (NULL: the pipe's original start
   direction); a normal parallel to the tangent, a non-finite value or an
   out-of-range tolerance is refused and the pipe keeps its current mode.
   The surface identity and the borrowed path are unchanged; the field's
   blocks come from the surface's own allocator. */
qaws_status qaws_surface_pipe_set_rmf(
	qaws_surface* surface,
	qaws_vec3 const* initial_normal,
	qaws_scalar angular_tolerance);

#endif /* QAWS_SURFACE_PIPE_H */
