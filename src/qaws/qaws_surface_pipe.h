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
   N(u), B(u) are a rotation-minimizing (parallel transport) frame along the path curve.
   After creation the frame is the adaptive Bishop field of qaws_sweep_rmf.c at the
   angular tolerance 1e-5: one frame table over the path's own knot spans, each span
   sampled as densely as its turning asks for (qaws_surface_pipe_set_rmf changes the
   tolerance or restores the fixed 256-sample table).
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

/* Rebuild the pipe's adaptive Bishop frame field for a new angular error target
   (radians, 1e-7 .. 1e-3): one frame table over the path's own knot spans, each span
   sampled as densely as its turning asks for, the frame carried along the curve between
   the table's samples, continuous through straight pieces and curvature zeros and the
   same whatever order evaluations arrive in. angular_tolerance 0 releases the field and
   restores the fixed 256-sample table the pipe evaluated from before.
   initial_normal: the section normal at the path's start, projected on the normal plane
   of the start tangent (NULL: the direction the pipe starts from).
   A degenerate (zero-speed) path, an invalid normal, a NaN tolerance or one outside the
   band keeps the mode the surface is in and returns the fitting non-success status.
   Not thread-safe with concurrent evaluation of this surface. */
qaws_status qaws_surface_pipe_set_rmf(
	qaws_surface* surface,
	qaws_vec3 const* initial_normal,
	qaws_scalar angular_tolerance);

#endif /* QAWS_SURFACE_PIPE_H */
