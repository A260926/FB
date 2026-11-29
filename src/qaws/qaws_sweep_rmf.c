/*
 * Adaptive rotation-minimizing (Bishop) frame field for the swept and pipe
 * surfaces (internal/qaws_sweep_rmf.h).
 *
 * The old pipe table put a fixed number of samples over the whole parameter
 * domain, so a narrow knot span could be crossed in a single step and its
 * turn lost. Here every source knot span is refined on its own: the span is
 * walked by double reflection (core/qaws_frame_core.h), the walk is doubled
 * until its end frame agrees within the angular target, and spans share
 * their boundary node, so the transport continues across the whole curve.
 * The stored field is a pure function of the path and the target: queries
 * only read it, never append to it, so their order cannot change a frame.
 */

#include "internal/qaws_sweep_rmf.h"
#include "qaws_eval.h"
#include "internal/qaws_internal_types.h"
#include "internal/qaws_internal_curve.h"
#include "core/qaws_frame_core.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

#define RMF_FIRST_SEGMENTS 4u
#define RMF_MAX_SEGMENTS 8192u
#define RMF_MAX_NODES 16777216u
#define RMF_TURN_PROBE 64u

static int rmf_finite(qaws_scalar x)
{
	return isfinite((double)x);
}

static int rmf_finite_v3(qaws_vec3 v)
{
	return rmf_finite(v.x) && rmf_finite(v.y) && rmf_finite(v.z);
}

static qaws_scalar rmf_len(qaws_vec3 v)
{
	return QAWS_SQRT(qaws_frame_dot(v, v));
}

static int rmf_unit(qaws_vec3* v)
{
	qaws_scalar l = rmf_len(*v);
	if (!(l > QAWS_ZERO))
		return 0;
	v->x /= l; v->y /= l; v->z /= l;
	return 1;
}

/* r made unit and perpendicular to the unit t; 0 when it has no component
 * across t */
static int rmf_perpendicular(qaws_vec3* r, qaws_vec3 t)
{
	qaws_scalar d = qaws_frame_dot(*r, t);
	qaws_scalar l0 = rmf_len(*r);
	r->x -= d * t.x;
	r->y -= d * t.y;
	r->z -= d * t.z;
	return rmf_len(*r) > QAWS_LITERAL(1.0e-9) * l0 && rmf_unit(r);
}

/* the perpendicular chosen from the tangent alone when none is given: the
 * pipe passes its table's first normal explicitly to keep its original
 * start, so this is only the swept surface's and generic fallback; it uses
 * the least-aligned axis, the same rule as
 * qaws_curve_compute_rotation_minimizing_frames_3d */
static qaws_vec3 rmf_fallback_normal(qaws_vec3 t)
{
	qaws_scalar ax = QAWS_FABS(t.x), ay = QAWS_FABS(t.y), az = QAWS_FABS(t.z);
	qaws_vec3 r;
	r.x = ax <= ay && ax <= az ? QAWS_ONE : QAWS_ZERO;
	r.y = r.x == QAWS_ZERO && ay <= az ? QAWS_ONE : QAWS_ZERO;
	r.z = r.x == QAWS_ZERO && r.y == QAWS_ZERO ? QAWS_ONE : QAWS_ZERO;
	rmf_perpendicular(&r, t);
	return r;
}

static qaws_vec3 rmf_cross(qaws_vec3 a, qaws_vec3 b)
{
	qaws_vec3 r;
	r.x = a.y * b.z - a.z * b.y;
	r.y = a.z * b.x - a.x * b.z;
	r.z = a.x * b.y - a.y * b.x;
	return r;
}

/* the angle between two unit vectors, from their chord (stable near 0) */
static qaws_scalar rmf_angle(qaws_vec3 a, qaws_vec3 b)
{
	double dx = (double)a.x - b.x, dy = (double)a.y - b.y, dz = (double)a.z - b.z;
	double ch = sqrt(dx * dx + dy * dy + dz * dz) / 2.0;
	if (ch > 1.0) ch = 1.0;
	return (qaws_scalar)(2.0 * asin(ch));
}

/* the total turn of the unit tangent over [t0, t1], accumulated from a short
 * probe chain: only its scale is used, to size the span's walk */
static qaws_scalar rmf_span_turn(qaws_curve const* path, qaws_scalar t0, qaws_scalar t1)
{
	qaws_vec3 prev = { 0, 0, 0 };
	qaws_scalar total = QAWS_ZERO;
	unsigned int j;
	for (j = 0; j <= RMF_TURN_PROBE; j++)
	{
		qaws_eval_result_3d e;
		qaws_vec3 cur;
		memset(&e, 0, sizeof e);
		qaws_curve_evaluate_3d(&e, path, t0 + (t1 - t0) * (qaws_scalar)j / (qaws_scalar)RMF_TURN_PROBE,
			QAWS_EVAL_FLAG_D1);
		cur = e.d1;
		if (!rmf_unit(&cur))
			continue;
		if (j > 0)
		{
			qaws_scalar d = qaws_frame_dot(prev, cur);
			if (d > QAWS_ONE) d = QAWS_ONE;
			if (d < -QAWS_ONE) d = -QAWS_ONE;
			total += QAWS_SQRT(QAWS_LITERAL(2.0) * (QAWS_ONE - d));   /* chord angle, stable at small turns */
		}
		prev = cur;
	}
	return total;
}

/* the segment count a span needs for the double reflection's per-step
 * O(dtheta^4) truncation to stay within work_target: n steps each turning
 * theta/n give a span error of order theta^4 / n^3, so
 * n = (theta^4 / work_target)^(1/3), with a safety factor */
static unsigned int rmf_segments_for_turn(qaws_scalar turn, qaws_scalar work_target)
{
	double n;
	unsigned int count;
	if (!(turn > QAWS_ZERO))
		return 1u;
	n = pow((double)turn, 4.0 / 3.0) / pow((double)work_target, 1.0 / 3.0);
	count = (unsigned int)(ceil(n) * 2.0);     /* safety factor against the probe's turn estimate */
	if (count < 1u) count = 1u;
	if (count > RMF_MAX_SEGMENTS) count = RMF_MAX_SEGMENTS;
	return count;
}

static qaws_status rmf_append(qaws_sweep_rmf_field* field, qaws_sweep_rmf_node const* node)
{
	qaws_sweep_rmf_node* grown;
	unsigned int cap;
	if (field->count == RMF_MAX_NODES)
		return QAWS_STATUS_ALLOCATION_FAILURE;
	if (field->count == field->capacity)
	{
		cap = field->capacity ? field->capacity * 2u : 64u;
		if (cap > RMF_MAX_NODES) cap = RMF_MAX_NODES;
		grown = (qaws_sweep_rmf_node*)qaws_internal_realloc(field->nodes,
			(size_t)cap * sizeof *grown);
		if (!grown)
			return QAWS_STATUS_ALLOCATION_FAILURE;
		field->nodes = grown;
		field->capacity = cap;
	}
	field->nodes[field->count++] = *node;
	return QAWS_STATUS_OK;
}

/* one double-reflection walk of segment_count steps over [t0, t1], starting
 * from the frame at the field's last node; the end frame is reported */
static qaws_status rmf_walk(qaws_sweep_rmf_field const* field, qaws_scalar t0, qaws_scalar t1,
	unsigned int segment_count, qaws_sweep_rmf_node* out_end)
{
	qaws_sweep_rmf_node prev = field->nodes[field->count - 1];
	unsigned int j;
	for (j = 1; j <= segment_count; j++)
	{
		qaws_eval_result_3d e;
		qaws_sweep_rmf_node cur;
		qaws_vec3 r;
		qaws_scalar dt = (t1 - t0) * (qaws_scalar)j / (qaws_scalar)segment_count;
		qaws_status st = qaws_curve_evaluate_3d(&e, field->path, t0 + dt,
			QAWS_EVAL_FLAG_POSITION | QAWS_EVAL_FLAG_D1);
		if (st != QAWS_STATUS_OK)
			return st;
		cur.t = t0 + dt;
		cur.P = e.position;
		cur.T = e.d1;
		if (!rmf_unit(&cur.T))
			return QAWS_STATUS_DEGENERATE_CURVE;
		r = qaws_double_reflection(prev.P, prev.T, prev.N, cur.P, cur.T);
		if (!rmf_perpendicular(&r, cur.T))
			return QAWS_STATUS_NUMERICAL_FAILURE;
		cur.N = r;
		cur.B = rmf_cross(cur.T, cur.N);
		prev = cur;
	}
	*out_end = prev;
	return QAWS_STATUS_OK;
}

/* the accepted walk, materialized into the field (the first node is the
 * shared span boundary already stored) */
static qaws_status rmf_store_walk(qaws_sweep_rmf_field* field, qaws_scalar t0, qaws_scalar t1,
	unsigned int segment_count)
{
	qaws_sweep_rmf_node prev = field->nodes[field->count - 1];
	unsigned int j;
	for (j = 1; j <= segment_count; j++)
	{
		qaws_eval_result_3d e;
		qaws_sweep_rmf_node cur;
		qaws_vec3 r;
		qaws_scalar dt = (t1 - t0) * (qaws_scalar)j / (qaws_scalar)segment_count;
		qaws_status st = qaws_curve_evaluate_3d(&e, field->path, t0 + dt,
			QAWS_EVAL_FLAG_POSITION | QAWS_EVAL_FLAG_D1);
		if (st != QAWS_STATUS_OK)
			return st;
		cur.t = t0 + dt;
		cur.P = e.position;
		cur.T = e.d1;
		if (!rmf_unit(&cur.T))
			return QAWS_STATUS_DEGENERATE_CURVE;
		r = qaws_double_reflection(prev.P, prev.T, prev.N, cur.P, cur.T);
		if (!rmf_perpendicular(&r, cur.T))
			return QAWS_STATUS_NUMERICAL_FAILURE;
		cur.N = r;
		cur.B = rmf_cross(cur.T, cur.N);
		st = rmf_append(field, &cur);
		if (st != QAWS_STATUS_OK)
			return st;
		prev = cur;
	}
	return QAWS_STATUS_OK;
}

qaws_status qaws_sweep_rmf_build(
	qaws_sweep_rmf_field** out_field,
	qaws_curve const* path,
	qaws_range path_range,
	qaws_vec3 const* initial_normal,
	qaws_scalar angular_tolerance,
	qaws_allocator const* allocator)
{
	qaws_sweep_rmf_field* field;
	qaws_sweep_rmf_node first;
	qaws_eval_result_3d e;
	qaws_status st;
	unsigned int span;

	if (!out_field || !path)
		return QAWS_STATUS_INVALID_ARGUMENT;
	if (path->dimension != QAWS_DIMENSION_3D)
		return QAWS_STATUS_INVALID_DIMENSION;
	if (!rmf_finite(angular_tolerance) || angular_tolerance < QAWS_ZERO)
		return QAWS_STATUS_INVALID_ARGUMENT;
	if (angular_tolerance > QAWS_ZERO
		&& (angular_tolerance < QAWS_SWEEP_RMF_TOLERANCE_MIN || angular_tolerance > QAWS_SWEEP_RMF_TOLERANCE_MAX))
		return QAWS_STATUS_OUT_OF_RANGE;
	if (initial_normal && !rmf_finite_v3(*initial_normal))
		return QAWS_STATUS_INVALID_ARGUMENT;
	if (!(path_range.max_value > path_range.min_value))
		return QAWS_STATUS_INVALID_PARAMETER_RANGE;

	field = (qaws_sweep_rmf_field*)qaws_internal_alloc(sizeof *field, allocator);
	if (!field)
		return QAWS_STATUS_ALLOCATION_FAILURE;
	field->path = path;
	field->path_range = path_range;
	field->angular_tolerance = angular_tolerance;
	field->nodes = NULL;
	field->count = 0;
	field->capacity = 0;

	memset(&e, 0, sizeof e);
	st = qaws_curve_evaluate_3d(&e, path, path_range.min_value, QAWS_EVAL_FLAG_POSITION | QAWS_EVAL_FLAG_D1);
	if (st != QAWS_STATUS_OK)
	{
		qaws_internal_dealloc(field, allocator);
		return st;
	}
	first.t = path_range.min_value;
	first.P = e.position;
	first.T = e.d1;
	if (!rmf_unit(&first.T))
	{
		qaws_internal_dealloc(field, allocator);
		return QAWS_STATUS_DEGENERATE_CURVE;
	}
	if (initial_normal)
	{
		first.N = *initial_normal;
		if (!rmf_perpendicular(&first.N, first.T))
		{
			qaws_internal_dealloc(field, allocator);
			return QAWS_STATUS_INVALID_ARGUMENT;
		}
	}
	else
	{
		first.N = rmf_fallback_normal(first.T);
	}
	first.B = rmf_cross(first.T, first.N);
	st = rmf_append(field, &first);
	if (st != QAWS_STATUS_OK)
	{
		qaws_sweep_rmf_release(field, allocator);
		return st;
	}

	for (span = 0; span < path->span_count; span++)
	{
		/* every source knot span inside the used domain participates; the
		 * spans partition it, so the last stored node is the start of work */
		qaws_scalar t0 = path->span_boundaries[span];
		qaws_scalar t1 = path->span_boundaries[span + 1];
		qaws_scalar reached = field->nodes[field->count - 1].t;
		/* the construction works a quarter of the requested target: the
		 * stored table's error and each query's bracket error then stay
		 * inside the angular target the caller asked for */
		qaws_scalar work_target = angular_tolerance * QAWS_LITERAL(0.25);
		qaws_scalar turn;
		unsigned int segments;
		qaws_sweep_rmf_node coarse, fine;
		if (t1 <= t0)
			continue;                       /* empty knot interval: no span */
		if (t0 < path_range.min_value) t0 = path_range.min_value;
		if (t1 > path_range.max_value) t1 = path_range.max_value;
		if (t0 < reached) t0 = reached;
		if (!(t1 > t0))
			continue;

		/* size the walk from the span's own tangent turn, so a narrow,
		 * strongly turning span gets the steps it needs and a long straight
		 * one is not over-sampled; never a fixed density over the domain */
		turn = rmf_span_turn(path, t0, t1);
		segments = rmf_segments_for_turn(turn, work_target);
		if (segments < RMF_FIRST_SEGMENTS) segments = RMF_FIRST_SEGMENTS;

		/* backstop: double the walk while its end frame still moves by more
		 * than the work target (the turn estimate can under-read a cusp) */
		for (;;)
		{
			qaws_scalar angle;
			st = rmf_walk(field, t0, t1, segments, &coarse);
			if (st != QAWS_STATUS_OK)
			{
				qaws_sweep_rmf_release(field, allocator);
				return st;
			}
			st = rmf_walk(field, t0, t1, segments * 2u, &fine);
			if (st != QAWS_STATUS_OK)
			{
				qaws_sweep_rmf_release(field, allocator);
				return st;
			}
			angle = rmf_angle(coarse.N, fine.N);
			if (angle <= work_target || segments >= RMF_MAX_SEGMENTS)
				break;
			segments *= 2u;
			if (segments > RMF_MAX_SEGMENTS) segments = RMF_MAX_SEGMENTS;
		}
		st = rmf_store_walk(field, t0, t1, segments * 2u);
		if (st != QAWS_STATUS_OK)
		{
			qaws_sweep_rmf_release(field, allocator);
			return st;
		}
	}

	*out_field = field;
	return QAWS_STATUS_OK;
}

void qaws_sweep_rmf_release(qaws_sweep_rmf_field* field, qaws_allocator const* allocator)
{
	if (!field)
		return;
	qaws_internal_dealloc(field->nodes, allocator);
	qaws_internal_dealloc(field, allocator);
}

/* a mini-walk of sub_steps double reflections from the stored node over
 * [node.t, t]: the table anchors the exact start frame, so each query's
 * error is local to its bracket and never accumulates across the curve */
static qaws_sweep_rmf_node rmf_subwalk(qaws_sweep_rmf_field const* field, qaws_sweep_rmf_node const* node,
	qaws_scalar t, unsigned int sub_steps)
{
	qaws_sweep_rmf_node prev = *node;
	unsigned int j;
	for (j = 1; j <= sub_steps; j++)
	{
		qaws_eval_result_3d e;
		qaws_sweep_rmf_node cur;
		qaws_vec3 r;
		qaws_scalar tj = node->t + (t - node->t) * (qaws_scalar)j / (qaws_scalar)sub_steps;
		memset(&e, 0, sizeof e);
		qaws_curve_evaluate_3d(&e, field->path, tj, QAWS_EVAL_FLAG_POSITION | QAWS_EVAL_FLAG_D1);
		cur.t = tj;
		cur.P = e.position;
		cur.T = e.d1;
		if (!rmf_unit(&cur.T))
		{
			cur.T = prev.T;
		}
		r = qaws_double_reflection(prev.P, prev.T, prev.N, cur.P, cur.T);
		rmf_perpendicular(&r, cur.T);
		cur.N = r;
		cur.B = rmf_cross(cur.T, cur.N);
		prev = cur;
	}
	return prev;
}

void qaws_sweep_rmf_frame(
	qaws_sweep_rmf_field const* field,
	qaws_scalar u,
	qaws_eval_result_3d* out_path,
	qaws_vec3* out_tangent,
	qaws_vec3* out_normal,
	qaws_vec3* out_binormal)
{
	qaws_scalar span = field->path_range.max_value - field->path_range.min_value;
	qaws_scalar t = field->path_range.min_value + u * span;
	unsigned int lo = 0, hi = field->count - 1, i, sub = 1;
	qaws_sweep_rmf_node const* node;
	qaws_sweep_rmf_node a, b;

	while (lo < hi)
	{
		unsigned int mid = lo + (hi - lo + 1u) / 2u;
		if (field->nodes[mid].t <= t) lo = mid;
		else hi = mid - 1u;
	}
	i = lo;
	node = &field->nodes[i];

	memset(out_path, 0, sizeof *out_path);
	qaws_curve_evaluate_3d(out_path, field->path, t,
		QAWS_EVAL_FLAG_POSITION | QAWS_EVAL_FLAG_D1 | QAWS_EVAL_FLAG_D2);
	*out_tangent = out_path->d1;
	if (!rmf_unit(out_tangent))
		*out_tangent = node->T;

	if (i + 1u >= field->count || t <= node->t)
	{
		/* a stored node (also the domain start): the frame meets the table */
		*out_normal = node->N;
		*out_binormal = node->B;
		return;
	}

	/* refine the bracket walk itself until doubling the substeps stops
	 * changing the end frame by more than the target (or the rounding floor
	 * is reached): no fixed global density, and a pure function of (field, u) */
	a = rmf_subwalk(field, node, t, 1);
	for (;;)
	{
		qaws_scalar angle;
		b = rmf_subwalk(field, node, t, sub * 2u);
		angle = rmf_angle(a.N, b.N);
		if (angle <= field->angular_tolerance * QAWS_LITERAL(0.25) || sub >= 4096u)
			break;
		a = b;
		sub *= 2u;
	}
	{
		qaws_vec3 r = qaws_double_reflection(b.P, b.T, b.N, out_path->position, *out_tangent);
		rmf_perpendicular(&r, *out_tangent);
		*out_normal = r;
		*out_binormal = rmf_cross(*out_tangent, r);
	}
}
