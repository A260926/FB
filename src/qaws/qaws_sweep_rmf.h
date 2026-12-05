#include "qaws_platform.h"   /* (QAWS_SCALAR_IS_FLOAT: the precision this pass declares) */
#if QAWS_SCALAR_IS_FLOAT
#ifndef QAWS_SWEEP_RMF_H_F32
#define QAWS_SWEEP_RMF_H_F32
#define QAWS_SWEEP_RMF_H_BODY
#endif
#else
#ifndef QAWS_SWEEP_RMF_H_F64
#define QAWS_SWEEP_RMF_H_F64
#define QAWS_SWEEP_RMF_H_BODY
#endif
#endif
#ifdef QAWS_SWEEP_RMF_H_BODY
#undef QAWS_SWEEP_RMF_H_BODY
#define QAWS_SWEEP_RMF_H

#include "qaws_types.h"
#include "qaws_status.h"
#include "qaws_allocator.h"

/*
 * Shared adaptive Bishop (rotation-minimizing / parallel-transport) frame field
 * for swept surfaces and pipes. Both surface backends (qaws_surface_swept.c and
 * qaws_surface_pipe.c) build and query the same capability from here; the field
 * is a per-source-knot-span adaptive table of transported frames, so a narrow
 * span with a compressed spatial turn is refined on its own instead of forcing
 * a global fixed sample count.
 *
 * The table nodes are connected by the double-reflection transport
 * (core/qaws_frame_core.h), never by linearly blending the axes. A query at an
 * arbitrary curve parameter transports from the bracketing table node along the
 * live curve, so queries are pure functions of the immutable field: their order
 * cannot change the returned orientation and scalar and batch queries agree.
 *
 * All geometry inside the builder is carried in double; the public frame is
 * returned in the calling precision's qaws_scalar.
 */

/* Supported angular-error target range (radians). */
#define QAWS_SWEEP_RMF_TOL_MIN QAWS_LITERAL(1e-7)
#define QAWS_SWEEP_RMF_TOL_MAX QAWS_LITERAL(1e-3)
/* Pipe creation uses this adaptive precision when no explicit tolerance is given. */
#define QAWS_SWEEP_RMF_PIPE_DEFAULT_TOL QAWS_LITERAL(1e-5)

typedef struct qaws_sweep_rmf_field qaws_sweep_rmf_field;

/* One continuous frame at a curve parameter t (the curve's native parameter).
   Every vector is in the same field query: position and the raw parameter
   derivative C'(t), the unit tangent T, the transported normal N and
   B = T x N, and the rotation-minimizing rates w.r.t. t
   dN/dt = -(dT/dt . N) T, dB/dt = -(dT/dt . B) T with
   dT/dt = (C'' - (C'' . T) T) / |C'|. */
typedef struct qaws_sweep_rmf_frame
{
	qaws_vec3 position;         /* C(t) */
	qaws_vec3 path_derivative;  /* C'(t), w.r.t. the native curve parameter */
	qaws_vec3 tangent;         /* unit C'(t) */
	qaws_vec3 normal;           /* parallel-transported normal */
	qaws_vec3 binormal;         /* T x N */
	qaws_vec3 dn_dt;            /* dN/dt */
	qaws_vec3 db_dt;            /* dB/dt */
} qaws_sweep_rmf_frame;

/* Build the adaptive field over every actual knot span of curve.
   initial_normal is projected onto the normal plane of the start tangent;
   NULL selects a perpendicular direction chosen from the start tangent alone
   (the pipe backend passes its legacy start direction explicitly).
   angular_tolerance must be finite and within [QAWS_SWEEP_RMF_TOL_MIN,
   QAWS_SWEEP_RMF_TOL_MAX]. On failure *out_field is left NULL and no field is
   allocated; a caller swapping the field into a surface therefore keeps the
   previously available mode. The field's table and nodes are allocated through
   allocator (NULL = the process allocator) and must be released with
   qaws_sweep_rmf_field_destroy using the same allocator the surface owns. */
qaws_status qaws_sweep_rmf_field_create(
	qaws_sweep_rmf_field** out_field,
	qaws_curve const* curve,
	qaws_vec3 const* initial_normal,
	qaws_scalar angular_tolerance,
	qaws_allocator const* allocator);

/* Release the field and its table (NULL-safe). */
void qaws_sweep_rmf_field_destroy(
	qaws_sweep_rmf_field* field,
	qaws_allocator const* allocator);

/* Query the continuous field at t (clamped to the curve range). All frame
   outputs are written to out; returns QAWS_STATUS_DEGENERATE_CURVE where the
   curve has zero speed at the query. */
qaws_status qaws_sweep_rmf_field_query(
	qaws_sweep_rmf_frame* out,
	qaws_sweep_rmf_field const* field,
	qaws_scalar t);

/* Number of adaptive table nodes (diagnostics / regression checks). */
unsigned int qaws_sweep_rmf_field_node_count(
	qaws_sweep_rmf_field const* field);

#endif /* QAWS_SWEEP_RMF_H */
