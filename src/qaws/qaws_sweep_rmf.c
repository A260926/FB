/*
 * qaws_sweep_rmf.c - the adaptive Bishop (rotation-minimizing) frame field of the swept and pipe surfaces.
 *
 * One table of frames over the path's own knot spans. Every span is carried across by the double-reflection
 * step (core/qaws_frame_core.h; Wang et al. 2008) with 2 n equal steps, n doubling until the transports with
 * n and 2 n steps agree within a share of the angular tolerance: a narrow span that turns hard is sampled
 * densely for itself, a quiet span keeps a handful of samples, and no global refinement is needed. The
 * transport chains through the spans, so the frame is continuous across them, straight pieces and curvature
 * zeros included. A query between samples keeps transporting along the curve from the sample at or below it
 * (never a blend of axes), from a table that does not depend on the queries: the field is one continuous,
 * twist-free frame field, the same in whatever order the queries arrive.
 *
 * The build works in double whatever the scalar; the table is the scalar's.
 */

#include "qaws_sweep_rmf.h"
#include "qaws_eval.h"
#include "internal/qaws_internal_types.h"
#include "internal/qaws_internal_memory.h"
#include "core/qaws_frame_core.h"
#include <math.h>
#include <string.h>

/* the tolerance band the field accepts (radians): the public set functions' 1e-7 .. 1e-3 */
#define RMF_TOL_MIN QAWS_LITERAL(1e-7)
#define RMF_TOL_MAX QAWS_LITERAL(1e-3)

/* the transports with n and 2 n steps must agree within this share of the tolerance before the 2 n one is
   stored (a fourth-order step is then ~15x inside it); a span's steps double at most this many times. The
   agreement is only trusted once the tangent's mean turn over one step is below RMF_TURN_MAX: coarser, the
   transport's error oscillates with how the samples meet the turn and the estimate can lie. The mean, not
   the worst step: a curve whose own evaluation is noisy in a span (a narrow span in float) keeps a jittery
   worst step at any refinement while its mean turn still settles. And every span keeps at least the fixed
   table's density (RMF_FLOOR_INTERVALS over the range, 256 as the pipe's old table): the frame converges
   ahead of the field's own rate, and the floor keeps the derivatives a query's finite differences see as
   good as the table this field replaces */
#define RMF_ACCEPT_SHARE 0.25
#define RMF_MAX_DOUBLINGS 14
#define RMF_TURN_MAX 0.01
#define RMF_FLOOR_INTERVALS 256

typedef struct rmf_span
{
	qaws_scalar t0, t1;         /* the span's parameter interval (the curve's own) */
	unsigned int first;         /* its first sample in the table */
	unsigned int count;         /* its samples, both ends included (>= 2) */
} rmf_span;

struct qaws_sweep_rmf_field
{
	qaws_range range;           /* the path's parameter range */
	unsigned int span_count;
	unsigned int sample_count;
	rmf_span* spans;            /* span_count, into the one block */
	qaws_vec3* points;          /* sample_count: the path's point, unit tangent and */
	qaws_vec3* tangents;        /* transported normal per sample (the binormal is the */
	qaws_vec3* normals;         /* tangent cross the normal, made at query time) */
};

/* the build's frame arithmetic is double whatever the scalar */
typedef struct rmf_d3
{
	double x, y, z;
} rmf_d3;

static rmf_d3 rmf_d3_of(qaws_vec3 a)
{
	rmf_d3 r;
	r.x = (double)a.x; r.y = (double)a.y; r.z = (double)a.z;
	return r;
}

static qaws_vec3 rmf_to_scalar(rmf_d3 a)
{
	qaws_vec3 r;
	r.x = (qaws_scalar)a.x; r.y = (qaws_scalar)a.y; r.z = (qaws_scalar)a.z;
	return r;
}

static double rmf_dot(rmf_d3 a, rmf_d3 b)
{
	return a.x * b.x + a.y * b.y + a.z * b.z;
}

static rmf_d3 rmf_reflect(rmf_d3 v, rmf_d3 n, double nn)
{
	/* v reflected in the plane through the origin normal to n (nn = n.n > 0) */
	double k = 2.0 * rmf_dot(n, v) / nn;
	rmf_d3 r;
	r.x = v.x - k * n.x;
	r.y = v.y - k * n.y;
	r.z = v.z - k * n.z;
	return r;
}

/* the double-reflection step of core/qaws_frame_core.h in double */
static rmf_d3 rmf_carry(rmf_d3 x0, rmf_d3 t0, rmf_d3 r0, rmf_d3 x1, rmf_d3 t1)
{
	rmf_d3 v1, v2, rl, tl;
	double c1, c2;
	v1.x = x1.x - x0.x;
	v1.y = x1.y - x0.y;
	v1.z = x1.z - x0.z;
	c1 = rmf_dot(v1, v1);
	rl = r0;
	tl = t0;
	if (c1 > 0.0)
	{
		rl = rmf_reflect(r0, v1, c1);
		tl = rmf_reflect(t0, v1, c1);
	}
	v2.x = t1.x - tl.x;
	v2.y = t1.y - tl.y;
	v2.z = t1.z - tl.z;
	c2 = rmf_dot(v2, v2);
	if (c2 > 0.0)
		rl = rmf_reflect(rl, v2, c2);
	return rl;
}

/* the path's point and unit tangent at parameter t; DEGENERATE_CURVE where the speed vanishes */
static qaws_status rmf_eval(qaws_curve const* path, double t, rmf_d3* out_x, rmf_d3* out_t)
{
	qaws_eval_result_3d e;
	qaws_status st;
	double l;
	memset(&e, 0, sizeof e);
	st = qaws_curve_evaluate_3d(&e, path, (qaws_scalar)t, QAWS_EVAL_FLAG_POSITION | QAWS_EVAL_FLAG_D1);
	if (st != QAWS_STATUS_OK)
		return st;
	l = sqrt((double)e.d1.x * e.d1.x + (double)e.d1.y * e.d1.y + (double)e.d1.z * e.d1.z);
	if (!(l > 0.0))
		return QAWS_STATUS_DEGENERATE_CURVE;
	*out_x = rmf_d3_of(e.position);
	out_t->x = (double)e.d1.x / l;
	out_t->y = (double)e.d1.y / l;
	out_t->z = (double)e.d1.z / l;
	return QAWS_STATUS_OK;
}

/* one carry step to the path point at t: (x, tangent, n) in and moved there */
static qaws_status rmf_step(qaws_curve const* path, double t, rmf_d3* x, rmf_d3* tangent, rmf_d3* n)
{
	rmf_d3 xk, tk, r;
	double d, l;
	qaws_status st = rmf_eval(path, t, &xk, &tk);
	if (st != QAWS_STATUS_OK)
		return st;
	r = rmf_carry(*x, *tangent, *n, xk, tk);
	d = rmf_dot(r, tk);
	r.x -= d * tk.x;
	r.y -= d * tk.y;
	r.z -= d * tk.z;
	l = sqrt(rmf_dot(r, r));
	if (!(l > 0.0))
		return QAWS_STATUS_NUMERICAL_FAILURE;
	r.x /= l; r.y /= l; r.z /= l;
	*x = xk;
	*tangent = tk;
	*n = r;
	return QAWS_STATUS_OK;
}

/* the frame (x0, t0, n0) at ta carried across [ta, tb] in steps equal steps; out_n, when given, receives the
   normal at every step (steps + 1 of them, [0] = n0); the end state and, when given, the tangent's total
   turn over the span (radians, the sum of the per-step turns) always */
static qaws_status rmf_transport(
	qaws_curve const* path,
	double ta, double tb,
	unsigned int steps,
	rmf_d3 x0, rmf_d3 t0, rmf_d3 n0,
	rmf_d3* out_n,
	rmf_d3* end_x, rmf_d3* end_t, rmf_d3* end_n,
	double* out_turn)
{
	rmf_d3 x = x0, t = t0, n = n0;
	unsigned int k;
	double turn = 0.0;
	if (out_n)
		out_n[0] = n0;
	for (k = 1; k <= steps; k++)
	{
		double tk = ta + (tb - ta) * (double)k / (double)steps;
		qaws_status st = rmf_step(path, tk, &x, &t, &n);
		if (st != QAWS_STATUS_OK)
			return st;
		if (out_turn)
		{
			rmf_d3 c;
			double s, d, a;
			c.x = t0.y * t.z - t0.z * t.y;
			c.y = t0.z * t.x - t0.x * t.z;
			c.z = t0.x * t.y - t0.y * t.x;
			s = sqrt(rmf_dot(c, c));
			d = rmf_dot(t0, t);
			a = atan2(s, d);
			turn += a;
		}
		t0 = t;
		if (out_n)
			out_n[k] = n;
	}
	*end_x = x;
	*end_t = t;
	*end_n = n;
	if (out_turn)
		*out_turn = turn;
	return QAWS_STATUS_OK;
}

/* the starting normal: initial_normal projected on the start tangent's normal plane (invalid when it has no
   usable projection); NULL picks a perpendicular from the tangent alone, the direction
   qaws_surface_create_pipe starts from */
static qaws_status rmf_initial_normal(rmf_d3* out_n, rmf_d3 t, qaws_vec3 const* initial_normal)
{
	rmf_d3 r;
	double d, l, l0;
	if (!initial_normal)
	{
		rmf_d3 up, b;
		if (fabs(t.x) < 0.9)
		{
			up.x = 1.0; up.y = 0.0; up.z = 0.0;
		}
		else
		{
			up.x = 0.0; up.y = 1.0; up.z = 0.0;
		}
		b.x = t.y * up.z - t.z * up.y;
		b.y = t.z * up.x - t.x * up.z;
		b.z = t.x * up.y - t.y * up.x;
		l = sqrt(rmf_dot(b, b));
		b.x /= l; b.y /= l; b.z /= l;
		r.x = b.y * t.z - b.z * t.y;
		r.y = b.z * t.x - b.x * t.z;
		r.z = b.x * t.y - b.y * t.x;
		l = sqrt(rmf_dot(r, r));
		out_n->x = r.x / l; out_n->y = r.y / l; out_n->z = r.z / l;
		return QAWS_STATUS_OK;
	}
	r = rmf_d3_of(*initial_normal);
	if (!isfinite(r.x) || !isfinite(r.y) || !isfinite(r.z))
		return QAWS_STATUS_INVALID_ARGUMENT;
	l0 = sqrt(rmf_dot(r, r));
	if (!(l0 > 0.0))
		return QAWS_STATUS_INVALID_ARGUMENT;
	d = rmf_dot(r, t);
	r.x -= d * t.x;
	r.y -= d * t.y;
	r.z -= d * t.z;
	l = sqrt(rmf_dot(r, r));
	if (!(l > 1e-9 * l0))
		return QAWS_STATUS_INVALID_ARGUMENT;
	out_n->x = r.x / l; out_n->y = r.y / l; out_n->z = r.z / l;
	return QAWS_STATUS_OK;
}

qaws_status qaws_sweep_rmf_build(
	qaws_sweep_rmf_field** out_field,
	qaws_curve const* path,
	qaws_vec3 const* initial_normal,
	qaws_scalar angular_tolerance,
	qaws_allocator const* allocator)
{
	qaws_sweep_rmf_field* field = NULL;
	qaws_range range;
	rmf_d3 x, t, n, xc, tc, nc, ex, et, en;
	unsigned int* steps = NULL;
	unsigned int span_count, s, total, at;
	double tol, accept;
	qaws_status st = QAWS_STATUS_OK;
	size_t spans_bytes, samples_bytes, block_bytes;

	if (!out_field || !path)
		return QAWS_STATUS_INVALID_ARGUMENT;
	*out_field = NULL;
	if (path->dimension != QAWS_DIMENSION_3D)
		return QAWS_STATUS_INVALID_DIMENSION;
	if (!(angular_tolerance > QAWS_ZERO))
		return QAWS_STATUS_INVALID_ARGUMENT;
	if (angular_tolerance < RMF_TOL_MIN || angular_tolerance > RMF_TOL_MAX)
		return QAWS_STATUS_OUT_OF_RANGE;
	span_count = path->span_count;
	if (span_count < 1 || !path->span_boundaries)
		return QAWS_STATUS_INVALID_ARGUMENT;
	range = path->parameter_range;
	tol = (double)angular_tolerance;
	accept = tol * RMF_ACCEPT_SHARE;

	/* the initial frame at the range's start */
	st = rmf_eval(path, (double)range.min_value, &x, &t);
	if (st != QAWS_STATUS_OK)
		return st;
	st = rmf_initial_normal(&n, t, initial_normal);
	if (st != QAWS_STATUS_OK)
		return st;

	steps = (unsigned int*)qaws_internal_scratch_malloc(qaws_internal_mul2(sizeof(unsigned int), (size_t)span_count));
	if (!steps)
		return QAWS_STATUS_ALLOCATION_FAILURE;

	/* pass 1: the fine step count of every span, the frame chained through them */
	{
		double range_len = (double)range.max_value - (double)range.min_value;
		total = 0;
		xc = x; tc = t; nc = n;
		for (s = 0; s < span_count; s++)
		{
			double ta = (double)path->span_boundaries[s];
			double tb = (double)path->span_boundaries[s + 1];
			unsigned int steps_n, doublings = 0, floor_n;
			/* the fixed table's density as this span's floor (its share of RMF_FLOOR_INTERVALS) */
			{
				double share = range_len > 0.0 ? RMF_FLOOR_INTERVALS * (tb - ta) / range_len : 1.0;
				floor_n = share > 1.0 ? (unsigned int)(share + 0.5) : 1;
			}
			steps_n = floor_n > 1 ? (floor_n + 1) / 2 : 1;
			for (;;)
		{
			rmf_d3* buf_c;
			rmf_d3* buf_f;
			double err = 0.0, turn = 0.0;
			unsigned int k;
			buf_c = (rmf_d3*)qaws_internal_scratch_malloc(qaws_internal_mul2(sizeof(rmf_d3), (size_t)steps_n + 1));
			if (!buf_c)
			{
				st = QAWS_STATUS_ALLOCATION_FAILURE;
				break;
			}
			st = rmf_transport(path, ta, tb, steps_n, xc, tc, nc, buf_c, &ex, &et, &en, NULL);
			if (st == QAWS_STATUS_OK)
			{
				buf_f = (rmf_d3*)qaws_internal_scratch_malloc(qaws_internal_mul2(sizeof(rmf_d3), (size_t)2 * steps_n + 1));
				if (!buf_f)
					st = QAWS_STATUS_ALLOCATION_FAILURE;
				else
				{
					st = rmf_transport(path, ta, tb, 2 * steps_n, xc, tc, nc, buf_f, &ex, &et, &en, &turn);
					if (st == QAWS_STATUS_OK)
					{
						for (k = 0; k <= steps_n; k++)
						{
							rmf_d3 d;
							double chord;
							d.x = buf_c[k].x - buf_f[2 * k].x;
							d.y = buf_c[k].y - buf_f[2 * k].y;
							d.z = buf_c[k].z - buf_f[2 * k].z;
							chord = sqrt(rmf_dot(d, d));
							if (chord > err)
								err = chord;
						}
					}
					qaws_internal_free(buf_f);
				}
			}
			qaws_internal_free(buf_c);
			if (st != QAWS_STATUS_OK)
				break;
			if (turn / (double)(2 * steps_n) <= RMF_TURN_MAX && err <= accept)
			{
				steps[s] = 2 * steps_n;
				break;
			}
			if (doublings >= RMF_MAX_DOUBLINGS)
			{
				st = QAWS_STATUS_NUMERICAL_FAILURE;
				break;
			}
			doublings++;
			steps_n *= 2;
		}
		if (st != QAWS_STATUS_OK)
			goto done;
		if (total > (unsigned int)(~(unsigned int)0) - (steps[s] + 1))
		{
			st = QAWS_STATUS_NUMERICAL_FAILURE;
			goto done;
		}
		total += steps[s] + 1;
		xc = ex; tc = et; nc = en;
	}
	}

	/* the one block: the struct, the spans, then the three sample arrays */
	spans_bytes = qaws_internal_mul2(sizeof(rmf_span), (size_t)span_count);
	samples_bytes = qaws_internal_mul2(sizeof(qaws_vec3), (size_t)3 * total);
	block_bytes = qaws_internal_add2(sizeof(qaws_sweep_rmf_field), spans_bytes);
	block_bytes = qaws_internal_add2(block_bytes, samples_bytes);
	field = (qaws_sweep_rmf_field*)qaws_internal_alloc(block_bytes, allocator);
	if (!field)
	{
		st = QAWS_STATUS_ALLOCATION_FAILURE;
		goto done;
	}
	field->range = range;
	field->span_count = span_count;
	field->sample_count = total;
	field->spans = (rmf_span*)((unsigned char*)field + sizeof(qaws_sweep_rmf_field));
	field->points = (qaws_vec3*)((unsigned char*)field + sizeof(qaws_sweep_rmf_field) + spans_bytes);
	field->tangents = field->points + total;
	field->normals = field->tangents + total;

	/* pass 2: the transports again, stored (deterministic: pass 1's fine frames) */
	at = 0;
	xc = x; tc = t; nc = n;
	for (s = 0; s < span_count && at < total; s++)
	{
		double ta = (double)path->span_boundaries[s];
		double tb = (double)path->span_boundaries[s + 1];
		unsigned int fine = steps[s], k;
		field->spans[s].t0 = path->span_boundaries[s];
		field->spans[s].t1 = path->span_boundaries[s + 1];
		field->spans[s].first = at;
		field->spans[s].count = fine + 1;
		field->points[at] = rmf_to_scalar(xc);
		field->tangents[at] = rmf_to_scalar(tc);
		field->normals[at] = rmf_to_scalar(nc);
		at++;
		for (k = 1; k <= fine; k++)
		{
			double tk = ta + (tb - ta) * (double)k / (double)fine;
			st = rmf_step(path, tk, &xc, &tc, &nc);
			if (st != QAWS_STATUS_OK)
				goto done;
			field->points[at] = rmf_to_scalar(xc);
			field->tangents[at] = rmf_to_scalar(tc);
			field->normals[at] = rmf_to_scalar(nc);
			at++;
		}
	}
	if (at != total)
		st = QAWS_STATUS_INTERNAL_ERROR;

done:
	qaws_internal_free(steps);
	if (st != QAWS_STATUS_OK)
	{
		if (field)
			qaws_internal_dealloc(field, allocator);
		return st;
	}
	*out_field = field;
	return QAWS_STATUS_OK;
}

void qaws_sweep_rmf_destroy(
	qaws_sweep_rmf_field* field,
	qaws_allocator const* allocator)
{
	if (field)
		qaws_internal_dealloc(field, allocator);
}

/* the double-reflection step of core/qaws_frame_core.h with each reflection guarded: a reflection normal
   that is only rounding of the vectors it joins (a query landing within rounding of a table sample) has no
   meaningful direction, and reflecting in it would scatter the frame by O(1); the transport over such a
   step is nil and the step is skipped */
static qaws_vec3 rmf_carry_guarded(qaws_vec3 x0, qaws_vec3 t0, qaws_vec3 r0, qaws_vec3 x1, qaws_vec3 t1)
{
	qaws_vec3 v1, v2, rl, tl;
	qaws_scalar c1, c2, m;
	v1.x = x1.x - x0.x;
	v1.y = x1.y - x0.y;
	v1.z = x1.z - x0.z;
	c1 = qaws_frame_dot(v1, v1);
	rl = r0;
	tl = t0;
	m = QAWS_EPSILON * QAWS_EPSILON * (qaws_frame_dot(x0, x0) + qaws_frame_dot(x1, x1));
	if (c1 > m)
	{
		rl = qaws_frame_reflect(r0, v1, c1);
		tl = qaws_frame_reflect(t0, v1, c1);
	}
	v2.x = t1.x - tl.x;
	v2.y = t1.y - tl.y;
	v2.z = t1.z - tl.z;
	c2 = qaws_frame_dot(v2, v2);
	m = QAWS_EPSILON * QAWS_EPSILON * (qaws_frame_dot(tl, tl) + qaws_frame_dot(t1, t1));
	if (c2 > m)
		rl = qaws_frame_reflect(rl, v2, c2);
	return rl;
}

void qaws_sweep_rmf_frame(
	qaws_vec3* out_normal,
	qaws_vec3* out_binormal,
	qaws_sweep_rmf_field const* field,
	qaws_scalar u,
	qaws_vec3 position,
	qaws_vec3 tangent)
{
	qaws_scalar t, f, len;
	rmf_span const* span;
	qaws_vec3 r, tu;
	unsigned int lo, hi, k, i;

	if (!field || !out_normal || !out_binormal)
		return;
	t = field->range.min_value + qaws_clamp(u, QAWS_ZERO, QAWS_ONE)
		* (field->range.max_value - field->range.min_value);

	/* the span holding t (the last span for t at the range's end) */
	lo = 0;
	hi = field->span_count - 1;
	while (lo < hi)
	{
		unsigned int mid = (lo + hi + 1) / 2;
		if (field->spans[mid].t0 <= t)
			lo = mid;
		else
			hi = mid - 1;
	}
	span = &field->spans[lo];

	/* the sample at or below t within the span */
	f = (t - span->t0) / (span->t1 - span->t0) * (qaws_scalar)(span->count - 1);
	k = f <= QAWS_ZERO ? 0 : (unsigned int)f;
	if (k > span->count - 1)
		k = span->count - 1;
	i = span->first + k;

	/* carried from the sample to the query's own point and tangent: the field between the table's samples */
	len = QAWS_SQRT(tangent.x * tangent.x + tangent.y * tangent.y + tangent.z * tangent.z);
	if (len > QAWS_LITERAL(1e-15))
	{
		tu.x = tangent.x / len; tu.y = tangent.y / len; tu.z = tangent.z / len;
	}
	else
		tu = field->tangents[i];
	r = rmf_carry_guarded(field->points[i], field->tangents[i], field->normals[i], position, tu);
	{
		qaws_scalar d = r.x * tu.x + r.y * tu.y + r.z * tu.z;
		r.x -= d * tu.x;
		r.y -= d * tu.y;
		r.z -= d * tu.z;
		len = QAWS_SQRT(r.x * r.x + r.y * r.y + r.z * r.z);
		if (len > QAWS_LITERAL(1e-15))
		{
			r.x /= len; r.y /= len; r.z /= len;
		}
		else
			r = field->normals[i];
	}
	out_normal->x = r.x; out_normal->y = r.y; out_normal->z = r.z;
	out_binormal->x = tu.y * r.z - tu.z * r.y;
	out_binormal->y = tu.z * r.x - tu.x * r.z;
	out_binormal->z = tu.x * r.y - tu.y * r.x;
}
