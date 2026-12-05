/*
 * qaws_sweep_rmf.c - adaptive Bishop (rotation-minimizing) frame field shared by
 * the swept surface and pipe backends.
 *
 * Construction is per source knot span (curve->span_boundaries: every distinct
 * knot interval of a Bezier / non-uniform B-Spline / positive-weight NURBS).
 * Each span is recursively bisected; an interval is split while the direct
 * double-reflection transport from its left node to its right endpoint differs
 * from the two-half transport through the midpoint by more than the tolerance
 * budget, or while its tangent turn is large. The stored table node always uses
 * the one-step double reflection from its predecessor, so a query between nodes
 * reproduces the construction transport and the field is one continuous,
 * order-independent field. No axis is ever linearly blended.
 *
 * The transport arithmetic runs in double even when the public scalar is float:
 * the f32 pass still evaluates the (float) curve through the precision API and
 * widens its results, and returns float frames at the boundary.
 */

#include "qaws_sweep_rmf.h"
#include "qaws_eval.h"
#include "qaws_inspect.h"
#include "internal/qaws_internal_types.h"
#include "internal/qaws_internal_memory.h"
#include <math.h>
#include <string.h>

/* The discrepancy threshold is the requested angular tolerance times this
   fraction: the direct-vs-refined angle estimates the local one-step error (the
   double reflection is fourth-order in the step); the small fraction reserves
   margin for accumulation along the table. */
#ifndef QAWS_RMF_DISC_FRAC
#define QAWS_RMF_DISC_FRAC 0.001
#endif
/* Safety resolution floor: an interval whose two half-interval tangent turns
   (through the midpoint, so an S-curve with agreeing end tangents is seen)
   exceed this is bisected. Keeps the transport accurate well inside the tightest
   supported target on the compressed-span guides. */
#ifndef QAWS_RMF_TURN_CAP
#define QAWS_RMF_TURN_CAP 0.012
#endif
#ifndef QAWS_RMF_MAX_DEPTH
#define QAWS_RMF_MAX_DEPTH 56
#endif
#ifndef QAWS_RMF_MAX_NODES
#define QAWS_RMF_MAX_NODES 200000u
#endif
/* Parameters closer than this relative distance to a table endpoint answer the
   stored node frame directly (keeps node crossings bit-continuous). */
#define QAWS_RMF_NODE_EPS 1e-13

typedef struct rmf_d3
{
	double x, y, z;
} rmf_d3;

typedef struct rmf_node
{
	double t;
	rmf_d3 p;
	rmf_d3 T;
	rmf_d3 N;
	rmf_d3 B;
} rmf_node;

struct qaws_sweep_rmf_field
{
	qaws_curve const* curve;
	double tolerance;
	double t0;
	double t1;
	unsigned int span_count;
	unsigned int node_count;
	unsigned int node_cap;
	rmf_node* nodes;
};

/* ------------------------------------------------------------------ */
/*  Double vector / transport primitives (mirror core/qaws_frame_core) */
/* ------------------------------------------------------------------ */

static rmf_d3 rmf_from_vec3(qaws_vec3 v)
{
	rmf_d3 r = { (double)v.x, (double)v.y, (double)v.z };
	return r;
}

static qaws_vec3 rmf_to_vec3(rmf_d3 v)
{
	qaws_vec3 r = { (qaws_scalar)v.x, (qaws_scalar)v.y, (qaws_scalar)v.z };
	return r;
}

static double rmf_dot(rmf_d3 a, rmf_d3 b)
{
	return a.x * b.x + a.y * b.y + a.z * b.z;
}

static rmf_d3 rmf_sub(rmf_d3 a, rmf_d3 b)
{
	rmf_d3 r = { a.x - b.x, a.y - b.y, a.z - b.z };
	return r;
}

static rmf_d3 rmf_scale(rmf_d3 a, double s)
{
	rmf_d3 r = { a.x * s, a.y * s, a.z * s };
	return r;
}

static rmf_d3 rmf_cross(rmf_d3 a, rmf_d3 b)
{
	rmf_d3 r;
	r.x = a.y * b.z - a.z * b.y;
	r.y = a.z * b.x - a.x * b.z;
	r.z = a.x * b.y - a.y * b.x;
	return r;
}

static double rmf_len(rmf_d3 a)
{
	return sqrt(rmf_dot(a, a));
}

static rmf_d3 rmf_normalize(rmf_d3 a)
{
	double l = rmf_len(a);
	rmf_d3 r = { a.x / l, a.y / l, a.z / l };
	return r;
}

/* r projected onto the plane perpendicular to t and normalized */
static rmf_d3 rmf_perpendicular(rmf_d3 r, rmf_d3 t)
{
	double d = rmf_dot(r, t);
	rmf_d3 p = rmf_sub(r, rmf_scale(t, d));
	double l = rmf_len(p);
	rmf_d3 n = { p.x / l, p.y / l, p.z / l };
	return n;
}

static int rmf_finite3(rmf_d3 v)
{
	return isfinite(v.x) && isfinite(v.y) && isfinite(v.z);
}

static rmf_d3 rmf_reflect(rmf_d3 v, rmf_d3 n)
{
	double nn = rmf_dot(n, n);
	double k = 2.0 * rmf_dot(n, v) / nn;
	return rmf_sub(v, rmf_scale(n, k));
}

/* One Wang et al. double-reflection step from frame (x0, t0, r0) to (x1, t1). */
static rmf_d3 rmf_double_reflection(rmf_d3 x0, rmf_d3 t0, rmf_d3 r0, rmf_d3 x1, rmf_d3 t1)
{
	rmf_d3 v1 = rmf_sub(x1, x0);
	double c1 = rmf_dot(v1, v1);
	rmf_d3 rl = r0;
	rmf_d3 tl = t0;
	if (c1 > 0.0)
	{
		rl = rmf_reflect(r0, v1);
		tl = rmf_reflect(t0, v1);
	}
	rmf_d3 v2 = rmf_sub(t1, tl);
	double c2 = rmf_dot(v2, v2);
	if (c2 > 0.0)
		rl = rmf_reflect(rl, v2);
	return rl;
}

/* Angle between two unit-ish directions, stable for small angles. */
static double rmf_angle(rmf_d3 a, rmf_d3 b)
{
	double la = rmf_len(a), lb = rmf_len(b);
	double c = rmf_dot(a, b) / (la * lb);
	if (c > 1.0) c = 1.0;
	if (c < -1.0) c = -1.0;
	return acos(c);
}

static double rmf_max(double a, double b)
{
	return a > b ? a : b;
}

/* ------------------------------------------------------------------ */
/*  Curve evaluation in the engine's double arithmetic                 */
/* ------------------------------------------------------------------ */

static qaws_status rmf_eval(qaws_curve const* curve, double t, int need_d2,
	rmf_d3* out_p, rmf_d3* out_d1, rmf_d3* out_d2)
{
	qaws_eval_result_3d e;
	unsigned int flags = QAWS_EVAL_FLAG_POSITION | QAWS_EVAL_FLAG_D1;
	qaws_status st;
	memset(&e, 0, sizeof(e));
	if (need_d2)
		flags |= QAWS_EVAL_FLAG_D2;
	st = qaws_curve_evaluate_3d(&e, curve, (qaws_scalar)t, flags);
	if (st != QAWS_STATUS_OK)
		return st;
	if (out_p) *out_p = rmf_from_vec3(e.position);
	if (out_d1) *out_d1 = rmf_from_vec3(e.d1);
	if (out_d2) *out_d2 = rmf_from_vec3(e.d2);
	return QAWS_STATUS_OK;
}

/* Unit tangent and speed from a D1 evaluation; rejects zero/non-finite speed. */
static qaws_status rmf_tangent(rmf_d3 d1, rmf_d3* out_T, double* out_speed)
{
	double sp = rmf_len(d1);
	if (!isfinite(sp) || !(sp > 0.0))
		return QAWS_STATUS_DEGENERATE_CURVE;
	*out_T = rmf_scale(d1, 1.0 / sp);
	if (out_speed) *out_speed = sp;
	return QAWS_STATUS_OK;
}

/* ------------------------------------------------------------------ */
/*  Adaptive table construction                                        */
/* ------------------------------------------------------------------ */

static qaws_status rmf_push_node(qaws_sweep_rmf_field* f, rmf_node node)
{
	if (f->node_count >= f->node_cap)
	{
		unsigned int new_cap = f->node_cap ? f->node_cap * 2u : 64u;
		rmf_node* grown;
		if (new_cap < f->node_cap || new_cap > QAWS_RMF_MAX_NODES * 2u)
			return QAWS_STATUS_ALLOCATION_FAILURE;
		grown = (rmf_node*)qaws_internal_realloc(f->nodes, (size_t)new_cap * sizeof(rmf_node));
		if (!grown)
			return QAWS_STATUS_ALLOCATION_FAILURE;
		f->nodes = grown;
		f->node_cap = new_cap;
	}
	f->nodes[f->node_count++] = node;
	return QAWS_STATUS_OK;
}

typedef struct rmf_build_ctx
{
	qaws_sweep_rmf_field* field;
	double disc_delta;
	unsigned int splits;
} rmf_build_ctx;

/* Build the transport over [l, r] starting from the stored frame Nl at l.
   On acceptance the node at r (direct one-step reflection) is appended; on
   split the midpoint chain is built first, then [m, r] from the stored mid node. */
static qaws_status rmf_interval(rmf_build_ctx* ctx, double l, double r, rmf_d3 Nl, unsigned int depth)
{
	qaws_sweep_rmf_field* f = ctx->field;
	rmf_d3 pl, d1l, Tl, pr, d1r, Tr, pm, d1m, Tm;
	double sp;
	double m = 0.5 * (l + r);
	qaws_status st;

	st = rmf_eval(f->curve, l, 0, &pl, &d1l, NULL);
	if (st != QAWS_STATUS_OK) return st;
	st = rmf_tangent(d1l, &Tl, &sp);
	if (st != QAWS_STATUS_OK) return st;

	st = rmf_eval(f->curve, r, 0, &pr, &d1r, NULL);
	if (st != QAWS_STATUS_OK) return st;
	st = rmf_tangent(d1r, &Tr, &sp);
	if (st != QAWS_STATUS_OK) return st;

	st = rmf_eval(f->curve, m, 0, &pm, &d1m, NULL);
	if (st != QAWS_STATUS_OK) return st;
	st = rmf_tangent(d1m, &Tm, &sp);
	if (st != QAWS_STATUS_OK) return st;

	/* direct one-step transport l -> r (the frame a query in this cell uses) */
	rmf_d3 Nd = rmf_perpendicular(rmf_double_reflection(pl, Tl, Nl, pr, Tr), Tr);
	/* refined transport l -> m -> r: the discrepancy estimates the direct step's
	   truncation (the double reflection is fourth-order in the step) */
	rmf_d3 Nm = rmf_perpendicular(rmf_double_reflection(pl, Tl, Nl, pm, Tm), Tm);
	rmf_d3 Nf = rmf_perpendicular(rmf_double_reflection(pm, Tm, Nm, pr, Tr), Tr);
	double discrepancy = rmf_angle(Nd, Nf);
	/* the endpoint tangent turn can hide an interior turn (an S-curve whose end
	   tangents agree): use the two half-interval turns through the midpoint */
	double turn_mid = rmf_max(rmf_angle(Tl, Tm), rmf_angle(Tm, Tr));

	int split = discrepancy > ctx->disc_delta || turn_mid > QAWS_RMF_TURN_CAP;
	if (split && depth < QAWS_RMF_MAX_DEPTH && f->node_count < QAWS_RMF_MAX_NODES && r > l)
	{
		rmf_d3 NmStored;
		++ctx->splits;
		st = rmf_interval(ctx, l, m, Nl, depth + 1);
		if (st != QAWS_STATUS_OK) return st;
		if (f->node_count == 0) return QAWS_STATUS_INTERNAL_ERROR;
		/* the last appended node is the midpoint m with its stored frame */
		NmStored = f->nodes[f->node_count - 1].N;
		return rmf_interval(ctx, m, r, NmStored, depth + 1);
	}

	if (f->node_count >= QAWS_RMF_MAX_NODES)
		return QAWS_STATUS_NUMERICAL_FAILURE;
	{
		rmf_node node;
		node.t = r;
		node.p = pr;
		node.T = Tr;
		node.N = Nd;
		node.B = rmf_normalize(rmf_cross(Tr, Nd));
		return rmf_push_node(f, node);
	}
}

/* Resolve the actual knot-span boundaries: the curve record already holds the
   distinct intervals of every spline family (one [0,1] span for Bezier). */
static qaws_status rmf_span_bounds(qaws_curve const* curve, double* out_bounds, unsigned int* out_count)
{
	qaws_range range = qaws_curve_get_parameter_range(curve);
	if (curve->span_boundaries && curve->span_count > 0)
	{
		unsigned int n = curve->span_count;
		unsigned int i;
		if (n > 100000u) return QAWS_STATUS_INVALID_ARGUMENT;
		for (i = 0; i <= n; i++)
			out_bounds[i] = (double)curve->span_boundaries[i];
		for (i = 1; i <= n; i++)
		{
			if (!(out_bounds[i] >= out_bounds[i - 1]))
				return QAWS_STATUS_INVALID_KNOT_VECTOR;
		}
		*out_count = n + 1;
		return QAWS_STATUS_OK;
	}
	out_bounds[0] = (double)range.min_value;
	out_bounds[1] = (double)range.max_value;
	if (!(out_bounds[1] > out_bounds[0]))
		return QAWS_STATUS_INVALID_PARAMETER_RANGE;
	*out_count = 2;
	return QAWS_STATUS_OK;
}

qaws_status qaws_sweep_rmf_field_create(
	qaws_sweep_rmf_field** out_field,
	qaws_curve const* curve,
	qaws_vec3 const* initial_normal,
	qaws_scalar angular_tolerance,
	qaws_allocator const* allocator)
{
	qaws_sweep_rmf_field* f;
	rmf_node first;
	rmf_d3 p0, d10, T0, N0;
	double sp0;
	double tol = (double)angular_tolerance;
	unsigned int span_points;
	double* bounds;
	rmf_build_ctx ctx;
	unsigned int s;
	qaws_status st;

	if (!out_field || !curve)
		return QAWS_STATUS_INVALID_ARGUMENT;
	*out_field = NULL;
	if (curve->dimension != QAWS_DIMENSION_3D)
		return QAWS_STATUS_INVALID_DIMENSION;
	if (!isfinite(tol) || tol < (double)QAWS_SWEEP_RMF_TOL_MIN || tol > (double)QAWS_SWEEP_RMF_TOL_MAX)
		return QAWS_STATUS_OUT_OF_RANGE;

	/* a conservative upper bound on the boundary list for the supported
	   families; the curve record's own count is the authority */
	span_points = curve->span_count + 1u;
	if (span_points < 2u) span_points = 2u;
	bounds = (double*)qaws_internal_alloc((size_t)span_points * sizeof(double), allocator);
	if (!bounds) return QAWS_STATUS_ALLOCATION_FAILURE;
	st = rmf_span_bounds(curve, bounds, &span_points);
	if (st != QAWS_STATUS_OK)
	{
		qaws_internal_dealloc(bounds, allocator);
		return st;
	}

	f = (qaws_sweep_rmf_field*)qaws_internal_alloc(sizeof(*f), allocator);
	if (!f)
	{
		qaws_internal_dealloc(bounds, allocator);
		return QAWS_STATUS_ALLOCATION_FAILURE;
	}
	memset(f, 0, sizeof(*f));
	f->curve = curve;
	f->tolerance = tol;
	f->t0 = bounds[0];
	f->t1 = bounds[span_points - 1];
	f->span_count = span_points - 1;

	f->node_cap = 64;
	f->nodes = (rmf_node*)qaws_internal_alloc((size_t)f->node_cap * sizeof(rmf_node), allocator);
	if (!f->nodes)
	{
		qaws_internal_dealloc(f, allocator);
		qaws_internal_dealloc(bounds, allocator);
		return QAWS_STATUS_ALLOCATION_FAILURE;
	}

	/* start frame: evaluate the start tangent and project the requested normal */
	st = rmf_eval(curve, f->t0, 0, &p0, &d10, NULL);
	if (st != QAWS_STATUS_OK) goto fail;
	st = rmf_tangent(d10, &T0, &sp0);
	if (st != QAWS_STATUS_OK) goto fail;
	if (initial_normal)
	{
		rmf_d3 r = rmf_from_vec3(*initial_normal);
		double rl;
		if (!rmf_finite3(r))
		{
			st = QAWS_STATUS_INVALID_ARGUMENT;
			goto fail;
		}
		rl = rmf_len(r);
		if (!(rl > 0.0))
		{
			st = QAWS_STATUS_INVALID_ARGUMENT;
			goto fail;
		}
		{
			rmf_d3 proj = rmf_sub(r, rmf_scale(T0, rmf_dot(r, T0)));
			double pl = rmf_len(proj);
			if (!(pl > 1e-9 * rl))
			{
				/* the normal is zero or parallel to the start tangent */
				st = QAWS_STATUS_INVALID_ARGUMENT;
				goto fail;
			}
			N0 = rmf_scale(proj, 1.0 / pl);
		}
	}
	else
	{
		double ax = fabs(T0.x), ay = fabs(T0.y), az = fabs(T0.z);
		rmf_d3 axis = (ax <= ay && ax <= az) ? (rmf_d3){ 1.0, 0.0, 0.0 }
			: (ay <= az) ? (rmf_d3){ 0.0, 1.0, 0.0 }
			: (rmf_d3){ 0.0, 0.0, 1.0 };
		N0 = rmf_perpendicular(axis, T0);
	}

	first.t = f->t0;
	first.p = p0;
	first.T = T0;
	first.N = N0;
	first.B = rmf_normalize(rmf_cross(T0, N0));
	st = rmf_push_node(f, first);
	if (st != QAWS_STATUS_OK) goto fail;

	ctx.field = f;
	ctx.disc_delta = tol * QAWS_RMF_DISC_FRAC;
	ctx.splits = 0;

	/* every actual knot span participates, in order, carrying the end frame of
	   the previous span across the shared boundary */
	for (s = 0; s + 1 < span_points; s++)
	{
		rmf_d3 left_N = f->nodes[f->node_count - 1].N;
		st = rmf_interval(&ctx, bounds[s], bounds[s + 1], left_N, 0);
		if (st != QAWS_STATUS_OK) goto fail;
	}

	qaws_internal_dealloc(bounds, allocator);
	*out_field = f;
	return QAWS_STATUS_OK;

fail:
	qaws_internal_dealloc(f->nodes, allocator);
	qaws_internal_dealloc(f, allocator);
	qaws_internal_dealloc(bounds, allocator);
	*out_field = NULL;
	return st;
}

void qaws_sweep_rmf_field_destroy(qaws_sweep_rmf_field* field, qaws_allocator const* allocator)
{
	if (!field) return;
	qaws_internal_dealloc(field->nodes, allocator);
	qaws_internal_dealloc(field, allocator);
}

unsigned int qaws_sweep_rmf_field_node_count(qaws_sweep_rmf_field const* field)
{
	return field ? field->node_count : 0u;
}

/* ------------------------------------------------------------------ */
/*  Query                                                              */
/* ------------------------------------------------------------------ */

qaws_status qaws_sweep_rmf_field_query(
	qaws_sweep_rmf_frame* out,
	qaws_sweep_rmf_field const* field,
	qaws_scalar t_in)
{
	double t;
	unsigned int lo, hi;
	rmf_node const* k;
	rmf_d3 p, d1, d2, T, N, B, dTdt, dn, db;
	double sp;
	qaws_status st;

	if (!out || !field)
		return QAWS_STATUS_INVALID_ARGUMENT;
	t = (double)t_in;
	if (!isfinite(t))
		return QAWS_STATUS_INVALID_ARGUMENT;
	if (t < field->t0) t = field->t0;
	if (t > field->t1) t = field->t1;

	/* bracket the table cell (nodes are strictly increasing in t) */
	lo = 0;
	hi = field->node_count - 1;
	while (hi - lo > 1)
	{
		unsigned int mid = (lo + hi) / 2u;
		if (field->nodes[mid].t <= t) lo = mid;
		else hi = mid;
	}
	k = &field->nodes[lo];

	st = rmf_eval(field->curve, t, 1, &p, &d1, &d2);
	if (st != QAWS_STATUS_OK) return st;
	st = rmf_tangent(d1, &T, &sp);
	if (st != QAWS_STATUS_OK) return st;

	if (t <= k->t + QAWS_RMF_NODE_EPS * (1.0 + fabs(k->t)))
	{
		N = k->N;
	}
	else if (lo + 1 < field->node_count && t >= field->nodes[lo + 1].t - QAWS_RMF_NODE_EPS * (1.0 + fabs(field->nodes[lo + 1].t)))
	{
		N = field->nodes[lo + 1].N;
	}
	else
	{
		N = rmf_perpendicular(rmf_double_reflection(k->p, k->T, k->N, p, T), T);
		if (!rmf_finite3(N))
			return QAWS_STATUS_NUMERICAL_FAILURE;
	}
	/* rebuild the orthonormal frame with the transported normal */
	B = rmf_normalize(rmf_cross(T, N));
	N = rmf_normalize(rmf_cross(B, T));

	/* RMF rates w.r.t. the native curve parameter: dN/dt = -(dT/dt . N) T */
	{
		rmf_d3 d2_perp = rmf_sub(d2, rmf_scale(T, rmf_dot(d2, T)));
		dTdt = rmf_scale(d2_perp, 1.0 / sp);
		dn = rmf_scale(T, -rmf_dot(dTdt, N));
		db = rmf_scale(T, -rmf_dot(dTdt, B));
	}

	out->position = rmf_to_vec3(p);
	out->path_derivative = rmf_to_vec3(d1);
	out->tangent = rmf_to_vec3(T);
	out->normal = rmf_to_vec3(N);
	out->binormal = rmf_to_vec3(B);
	out->dn_dt = rmf_to_vec3(dn);
	out->db_dt = rmf_to_vec3(db);
	return QAWS_STATUS_OK;
}
