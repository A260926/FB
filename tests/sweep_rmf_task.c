/*
 * sweep_rmf_task.c - adaptive per-span Bishop (rotation-minimizing) frame
 * fields for the swept and pipe surfaces.
 *
 *   span_transport       narrow knot spans, inflections, straight pieces,
 *                        non-unit source domains and every supported curve
 *                        family: the transported normal against a dense
 *                        per-span reference built independently of the
 *                        surface's cache;
 *   surface_differentials position and every partial from one continuous
 *                        field, the normalized-parameter chain scale and the
 *                        normal from the final partials, partials checked by
 *                        position differences;
 *   mode_allocator       repeated enable/rebuild/close switches, the
 *                        surface's own allocator, refused arguments that
 *                        leave the current mode usable;
 *   precision_batch      f32 and f64, tolerance steps 1e-3..1e-7, scalar and
 *                        shuffled batch queries giving the same answers.
 */

#include "task_support/check.h"
#include "qaws_both.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

/* ------------------------------------------------------------------ */
/*  Small double helpers (the test logic stays in double)             */
/* ------------------------------------------------------------------ */

typedef struct { double x, y, z; } dvec3;

static dvec3 dv(double x, double y, double z) { dvec3 r = { x, y, z }; return r; }
static dvec3 dvsub(dvec3 a, dvec3 b) { return dv(a.x - b.x, a.y - b.y, a.z - b.z); }
static dvec3 dvadd(dvec3 a, dvec3 b) { return dv(a.x + b.x, a.y + b.y, a.z + b.z); }
static dvec3 dvmul(double s, dvec3 a) { return dv(s * a.x, s * a.y, s * a.z); }
static double ddot(dvec3 a, dvec3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
static double dlen(dvec3 a) { return sqrt(ddot(a, a)); }
static dvec3 dnorm(dvec3 a) { double l = dlen(a); return l > 0 ? dvmul(1.0 / l, a) : a; }
static dvec3 dcross(dvec3 a, dvec3 b)
{
	return dv(a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x);
}
static dvec3 f64v(qaws_vec3_f64 a) { return dv((double)a.x, (double)a.y, (double)a.z); }

/* the angle of two unit vectors from their chord (stable near zero) */
static double vangle(dvec3 a, dvec3 b)
{
	double ch = dlen(dvsub(a, b)) / 2.0;
	if (ch > 1.0) ch = 1.0;
	return 2.0 * asin(ch);
}

/* ------------------------------------------------------------------ */
/*  Paths and profiles                                                 */
/* ------------------------------------------------------------------ */

/* the baseline's narrow-span B-spline: six spans, four of them 2e-5 wide */
static qaws_f64 narrow_knots[13] = { 0, 0, 0, 0, .49998, .49999, .5, .50001, .50002, 1, 1, 1, 1 };
static qaws_f64 narrow_bounds[7] = { 0, .49998, .49999, .5, .50001, .50002, 1 };

static qaws_curve_f64* make_narrow_bspline(void)
{
	qaws_vec3_f64 cp[9] = {
		{ -2, 0, 0 }, { -1, 0, 0 }, { -.3, .2, .1 }, { 0, 1, 0 },
		{ 1, 1, 1 }, { 1, -1, 1 }, { 0, -1, 0 }, { .3, -.2, -.1 }, { 2, 0, 0 }
	};
	qaws_bspline_desc_f64 d;
	qaws_curve_f64* c = NULL;
	memset(&d, 0, sizeof d);
	d.dimension = QAWS_DIMENSION_3D; d.degree = 3;
	d.control_points = cp; d.control_point_count = 9;
	d.knots = narrow_knots; d.knot_count = 13;
	if (qaws_curve_create_bspline_f64(&c, &d) != QAWS_STATUS_OK) return NULL;
	return c;
}

/* a planar cubic with a curvature zero crossing at u = .5 */
static qaws_curve_f64* make_inflection_bezier(void)
{
	qaws_vec3_f64 c[4] = { { 0, -.125, 0 }, { 1. / 3, .125, 0 }, { 2. / 3, -.125, 0 }, { 1, .125, 0 } };
	qaws_bezier_desc_f64 d;
	qaws_curve_f64* out = NULL;
	memset(&d, 0, sizeof d);
	d.dimension = QAWS_DIMENSION_3D; d.degree = 3; d.control_points = c; d.control_point_count = 4;
	if (qaws_curve_create_bezier_f64(&out, &d) != QAWS_STATUS_OK) return NULL;
	return out;
}

/* a straight degree-1 Bezier */
static qaws_curve_f64* make_line(void)
{
	qaws_vec3_f64 c[2] = { { 0, 0, 0 }, { 2, 1, -3 } };
	qaws_bezier_desc_f64 d;
	qaws_curve_f64* line = NULL;
	memset(&d, 0, sizeof d);
	d.dimension = QAWS_DIMENSION_3D; d.degree = 1; d.control_points = c; d.control_point_count = 2;
	if (qaws_curve_create_bezier_f64(&line, &d) != QAWS_STATUS_OK) return NULL;
	return line;
}

/* a positive-weight NURBS on a non-uniform, non-unit [1, 4] knot domain with a 1e-4 span */
static qaws_f64 nurbs_knots[11] = { 1, 1, 1, 1, 2.0001, 2.0002, 4, 4, 4, 4, 0 };
static qaws_f64 nurbs_bounds[4] = { 1, 2.0001, 2.0002, 4 };

static qaws_curve_f64* make_nurbs(void)
{
	qaws_vec3_f64 cp[7] = {
		{ 0, 0, 0 }, { 1, 2, .5 }, { 2, -1, 1 }, { 3, 1, -1 },
		{ 4, 3, 2 }, { 5, 0, -2 }, { 6, 2, 1 }
	};
	qaws_f64 weights[7] = { 1, 1.5, .8, 2, 1.2, .9, 1.7 };
	qaws_nurbs_desc_f64 d;
	qaws_curve_f64* c = NULL;
	nurbs_knots[10] = 4;
	memset(&d, 0, sizeof d);
	d.dimension = QAWS_DIMENSION_3D; d.degree = 3;
	d.control_points = cp; d.control_point_count = 7;
	d.knots = nurbs_knots; d.knot_count = 11;
	d.weights = weights; d.weight_count = 7;
	if (qaws_curve_create_nurbs_f64(&c, &d) != QAWS_STATUS_OK) return NULL;
	return c;
}

/* a cubic with zero speed at its start */
static qaws_curve_f64* make_zero_speed(void)
{
	qaws_vec3_f64 c[4] = { { 0, 0, 0 }, { 0, 0, 0 }, { 1, 1, 0 }, { 2, 0, 1 } };
	qaws_bezier_desc_f64 d;
	qaws_curve_f64* out = NULL;
	memset(&d, 0, sizeof d);
	d.dimension = QAWS_DIMENSION_3D; d.degree = 3; d.control_points = c; d.control_point_count = 4;
	if (qaws_curve_create_bezier_f64(&out, &d) != QAWS_STATUS_OK) return NULL;
	return out;
}

/* 2D profile through (1, 0) at v = 0, so S(u,0) - P(u) is the frame normal */
static qaws_curve_f64* make_profile(void)
{
	qaws_vec2_f64 p[2] = { { 1, 0 }, { 1, .25 } };
	qaws_bezier_desc_f64 d;
	qaws_curve_f64* c = NULL;
	memset(&d, 0, sizeof d);
	d.dimension = QAWS_DIMENSION_2D; d.degree = 1; d.control_points = p; d.control_point_count = 2;
	if (qaws_curve_create_bezier_f64(&c, &d) != QAWS_STATUS_OK) return NULL;
	return c;
}

/* a twisted 3D B-spline on uniform clamped knots: smooth spans throughout, so
 * position differences resolve the analytic partials at a 1e-3 step */
static qaws_curve_f64* make_smooth_path(void)
{
	qaws_vec3_f64 cp[9];
	qaws_bspline_desc_f64 d;
	qaws_curve_f64* c = NULL;
	unsigned int i;
	for (i = 0; i < 9; i++)
	{
		double a = 0.8 * i;
		cp[i].x = (qaws_f64)(2 * cos(a) + 0.3 * sin(2.1 * a));
		cp[i].y = (qaws_f64)(2 * sin(a));
		cp[i].z = (qaws_f64)(0.6 * i + 0.4 * cos(1.7 * a));
	}
	memset(&d, 0, sizeof d);
	d.dimension = QAWS_DIMENSION_3D; d.degree = 3;
	d.control_points = cp; d.control_point_count = 9;
	if (qaws_curve_create_bspline_f64(&c, &d) != QAWS_STATUS_OK) return NULL;
	return c;
}

/* ------------------------------------------------------------------ */
/*  Dense per-span reference, independent of the surface field cache  */
/* ------------------------------------------------------------------ */

#define REF_STEPS 256u

typedef struct
{
	qaws_f64* t;
	qaws_f64* frames;   /* 9 scalars per node: T, N, B */
	unsigned int count;
} ref_frames;

/* a dense grid with REF_STEPS steps inside each source span (bounds gives the
 * span_count+1 source boundaries), the spans sharing their boundary node */
static int ref_grid(ref_frames* ref, qaws_curve_f64 const* path, qaws_f64 const* bounds, unsigned int span_count)
{
	qaws_range_f64 rng = qaws_curve_get_parameter_range_f64(path);
	unsigned int cap = span_count * REF_STEPS + 64u;
	unsigned int n = 0, s, j;
	ref->t = (qaws_f64*)malloc(cap * sizeof(qaws_f64));
	ref->frames = (qaws_f64*)malloc(cap * 9u * sizeof(qaws_f64));
	if (!ref->t || !ref->frames) return 0;
	ref->t[n++] = rng.min_value;
	for (s = 0; s < span_count; s++)
	{
		qaws_f64 t0 = bounds[s], t1 = bounds[s + 1];
		if (t1 <= t0) continue;
		if (t0 < rng.min_value) t0 = rng.min_value;
		if (t1 > rng.max_value) t1 = rng.max_value;
		if (t1 <= t0) continue;
		for (j = (t0 == ref->t[n - 1] ? 1u : 0u); j <= REF_STEPS; j++)
			ref->t[n++] = t0 + (t1 - t0) * (qaws_f64)j / (qaws_f64)REF_STEPS;
	}
	ref->count = n;
	return 1;
}

static int ref_populate(ref_frames* ref, qaws_curve_f64 const* path, qaws_vec3_f64 const* initial)
{
	return qaws_curve_compute_rotation_minimizing_frames_3d_f64(ref->frames, path, ref->t, initial, ref->count)
		== QAWS_STATUS_OK;
}

static void ref_free(ref_frames* ref)
{
	free(ref->t);
	free(ref->frames);
	ref->t = NULL; ref->frames = NULL; ref->count = 0;
}

/* insert the query parameters into the reference grid (sorted, unique) so
 * every comparison is against an independently transported exact node */
static int ref_add_queries(ref_frames* ref, qaws_f64 const* q, unsigned int nq)
{
	unsigned int i, k, n = ref->count;
	qaws_f64* t = (qaws_f64*)malloc((n + nq + 1u) * sizeof(qaws_f64));
	qaws_f64* frames;
	if (!t) return 0;
	memcpy(t, ref->t, n * sizeof(qaws_f64));
	for (i = 0; i < nq; i++) t[n++] = q[i];
	for (i = ref->count; i < n; i++)
	{
		qaws_f64 key = t[i];
		unsigned int b = i;
		while (b > 0 && t[b - 1] > key) { t[b] = t[b - 1]; b--; }
		t[b] = key;
	}
	k = 0;
	for (i = 1; i < n; i++)
		if (t[i] != t[k]) t[++k] = t[i];
	ref->count = k + 1u;
	frames = (qaws_f64*)malloc(ref->count * 9u * sizeof(qaws_f64));
	if (!frames) { free(t); return 0; }
	free(ref->t);
	free(ref->frames);
	ref->t = t;
	ref->frames = frames;
	return 1;
}

static dvec3 ref_normal_at(ref_frames const* ref, qaws_f64 t)
{
	unsigned int lo = 0, hi = ref->count - 1u;
	while (lo < hi)
	{
		unsigned int mid = lo + (hi - lo + 1u) / 2u;
		if (ref->t[mid] <= t) lo = mid; else hi = mid - 1u;
	}
	return dv(ref->frames[9u * lo + 3], ref->frames[9u * lo + 4], ref->frames[9u * lo + 5]);
}

/* ------------------------------------------------------------------ */
/*  Reading a surface frame and positions                              */
/* ------------------------------------------------------------------ */

static dvec3 path_point(qaws_curve_f64 const* path, qaws_f64 u)
{
	qaws_range_f64 rng = qaws_curve_get_parameter_range_f64(path);
	qaws_eval_result_3d_f64 e;
	memset(&e, 0, sizeof e);
	qaws_curve_evaluate_3d_f64(&e, path, rng.min_value + u * (rng.max_value - rng.min_value), QAWS_EVAL_FLAG_POSITION);
	return f64v(e.position);
}

/* the frame normal of a pipe (radius r, v = 0) or swept (profile (1,0)) at u */
static dvec3 surface_normal_at(qaws_surface_f64 const* s, qaws_curve_f64 const* path, qaws_f64 u, qaws_f64 radius)
{
	qaws_surface_eval_result_f64 r;
	memset(&r, 0, sizeof r);
	qaws_surface_evaluate_f64(&r, s, u, 0, QAWS_SURFACE_EVAL_POSITION);
	return dnorm(dvmul(1.0 / radius, dvsub(f64v(r.position), path_point(path, u))));
}

/* ================================================================== */
/*  Group span_transport                                               */
/* ================================================================== */

static int case_narrow_pipe(void)
{
	qaws_curve_f64* path = make_narrow_bspline();
	qaws_surface_pipe_desc_f64 pd;
	qaws_surface_f64* pipe = NULL;
	ref_frames ref;
	qaws_f64 us[7] = { 0, .25, .49998, .499995, .5, .500015, 1 };
	qaws_f64 ts[7];
	qaws_range_f64 rng;
	double worst = 0;
	unsigned int i;
	TASK_CHECK(path != NULL);
	memset(&pd, 0, sizeof pd);
	pd.path = path; pd.radius_x = 1; pd.radius_y = 1;
	TASK_CHECK(qaws_surface_create_pipe_f64(&pipe, &pd) == QAWS_STATUS_OK);
	rng = qaws_curve_get_parameter_range_f64(path);
	for (i = 0; i < 7; i++) ts[i] = rng.min_value + us[i] * (rng.max_value - rng.min_value);
	TASK_CHECK(ref_grid(&ref, path, narrow_bounds, 6));
	TASK_CHECK(ref_add_queries(&ref, ts, 7));
	TASK_CHECK(ref_populate(&ref, path, NULL));
	for (i = 0; i < 7; i++)
		worst = fmax(worst, vangle(surface_normal_at(pipe, path, us[i], 1.0), ref_normal_at(&ref, ts[i])));
	TASK_CHECK(isfinite(worst) && worst <= 1.0e-5 + 2.0e-8);
	/* tightening to 1e-7 rebuilds and meets the tighter target */
	TASK_CHECK(qaws_surface_pipe_set_rmf_f64(pipe, NULL, 1.0e-7) == QAWS_STATUS_OK);
	worst = 0;
	for (i = 0; i < 7; i++)
		worst = fmax(worst, vangle(surface_normal_at(pipe, path, us[i], 1.0), ref_normal_at(&ref, ts[i])));
	TASK_CHECK(worst <= 1.0e-7 + 2.0e-8);
	/* query order cannot change the orientation */
	{
		dvec3 forward[7], reverse[7];
		for (i = 0; i < 7; i++) forward[i] = surface_normal_at(pipe, path, us[i], 1.0);
		for (i = 0; i < 7; i++) reverse[6u - i] = surface_normal_at(pipe, path, us[6u - i], 1.0);
		for (i = 0; i < 7; i++) TASK_CHECK(vangle(forward[i], reverse[i]) == 0.0);
	}
	ref_free(&ref);
	qaws_surface_destroy_f64(pipe);
	qaws_curve_destroy_f64(path);
	return 0;
}

static int case_inflection_swept(void)
{
	qaws_curve_f64* path = make_inflection_bezier();
	qaws_curve_f64* profile = make_profile();
	qaws_surface_swept_desc_f64 sd;
	qaws_surface_f64* swept = NULL;
	ref_frames ref;
	qaws_f64 unit_bounds[2] = { 0, 1 };
	qaws_f64 us[9];
	qaws_vec3_f64 n0 = { 0, 0, 1 };
	double worst = 0, jump = 0;
	dvec3 prev = { 0, 0, 0 };
	unsigned int i;
	TASK_CHECK(path && profile);
	memset(&sd, 0, sizeof sd);
	sd.path = path; sd.profile = profile;
	TASK_CHECK(qaws_surface_create_swept_f64(&swept, &sd) == QAWS_STATUS_OK);
	TASK_CHECK(qaws_surface_swept_set_rmf_f64(swept, &n0, 1.0e-6) == QAWS_STATUS_OK);
	for (i = 0; i < 9; i++) us[i] = .5 - .04 + .01 * (qaws_f64)i;   /* straddles the inflection */
	TASK_CHECK(ref_grid(&ref, path, unit_bounds, 1));
	TASK_CHECK(ref_add_queries(&ref, us, 9));
	TASK_CHECK(ref_populate(&ref, path, &n0));
	for (i = 0; i < 9; i++)
	{
		dvec3 got = surface_normal_at(swept, path, us[i], 1.0);
		worst = fmax(worst, vangle(got, ref_normal_at(&ref, us[i])));
		if (i) jump = fmax(jump, vangle(got, prev));
		prev = got;
	}
	TASK_CHECK(worst <= 1.0e-6 + 2.0e-8);
	/* no Frenet-style flip at the curvature zero crossing: the frame turns smoothly */
	TASK_CHECK(jump < 1.0e-4);
	ref_free(&ref);
	qaws_surface_destroy_f64(swept);
	qaws_curve_destroy_f64(profile);
	qaws_curve_destroy_f64(path);
	return 0;
}

static int case_straight_and_nurbs(void)
{
	qaws_curve_f64* line = make_line();
	qaws_curve_f64* nurbs = make_nurbs();
	qaws_curve_f64* prof = make_profile();
	qaws_surface_swept_desc_f64 sd;
	qaws_surface_f64* sl = NULL;
	qaws_surface_pipe_desc_f64 pd;
	qaws_surface_f64* pipe = NULL;
	ref_frames ref_line, ref_nurbs;
	qaws_f64 unit_bounds[2] = { 0, 1 };
	qaws_range_f64 rng;
	qaws_f64 q_nurbs[6];
	double worst;
	unsigned int i;
	TASK_CHECK(line && nurbs && prof);

	memset(&sd, 0, sizeof sd);
	sd.path = line; sd.profile = prof;
	TASK_CHECK(qaws_surface_create_swept_f64(&sl, &sd) == QAWS_STATUS_OK);
	TASK_CHECK(qaws_surface_swept_set_rmf_f64(sl, NULL, 1.0e-5) == QAWS_STATUS_OK);
	TASK_CHECK(ref_grid(&ref_line, line, unit_bounds, 1));
	TASK_CHECK(ref_populate(&ref_line, line, NULL));
	worst = 0;
	for (i = 0; i <= 20; i++)
	{
		qaws_f64 u = (qaws_f64)i / 20.0;
		worst = fmax(worst, vangle(surface_normal_at(sl, line, u, 1.0), ref_normal_at(&ref_line, u)));
	}
	/* a straight piece keeps one frame the whole way */
	TASK_CHECK(worst <= 2.0e-8);

	memset(&pd, 0, sizeof pd);
	pd.path = nurbs; pd.radius_x = .6; pd.radius_y = .6;
	TASK_CHECK(qaws_surface_create_pipe_f64(&pipe, &pd) == QAWS_STATUS_OK);
	rng = qaws_curve_get_parameter_range_f64(nurbs);
	TASK_CHECK(rng.max_value - rng.min_value > 1.5);          /* non-unit source domain */
	for (i = 0; i < 6; i++)
	{
		qaws_f64 u = (qaws_f64)i / 5.0;
		q_nurbs[i] = rng.min_value + u * (rng.max_value - rng.min_value);
	}
	q_nurbs[3] = 2.00015;                                  /* inside the 1e-4-wide span */
	TASK_CHECK(ref_grid(&ref_nurbs, nurbs, nurbs_bounds, 3));
	TASK_CHECK(ref_add_queries(&ref_nurbs, q_nurbs, 6));
	/* the reference starts from the pipe's own start normal: a radius-1 pipe
	 * at (u=0, v=0) puts that normal on its section (radius .6 scales it) */
	{
		qaws_surface_eval_result_f64 r0;
		qaws_eval_result_3d_f64 p0;
		qaws_vec3_f64 start_n;
		memset(&r0, 0, sizeof r0); memset(&p0, 0, sizeof p0);
		TASK_CHECK(qaws_surface_evaluate_f64(&r0, pipe, 0, 0, QAWS_SURFACE_EVAL_POSITION) == QAWS_STATUS_OK);
		TASK_CHECK(qaws_curve_evaluate_3d_f64(&p0, nurbs, rng.min_value, QAWS_EVAL_FLAG_POSITION) == QAWS_STATUS_OK);
		start_n.x = (r0.position.x - p0.position.x) / .6;
		start_n.y = (r0.position.y - p0.position.y) / .6;
		start_n.z = (r0.position.z - p0.position.z) / .6;
		TASK_CHECK(ref_populate(&ref_nurbs, nurbs, &start_n));
	}
	worst = 0;
	for (i = 0; i < 6; i++)
	{
		qaws_f64 u = (q_nurbs[i] - rng.min_value) / (rng.max_value - rng.min_value);
		worst = fmax(worst, vangle(surface_normal_at(pipe, nurbs, u, .6), ref_normal_at(&ref_nurbs, q_nurbs[i])));
	}
	TASK_CHECK(worst <= 1.0e-5 + 2.0e-8);
	/* orthonormal: the section normal is perpendicular to the tangent and unit */
	for (i = 0; i < 6; i++)
	{
		qaws_f64 u = (q_nurbs[i] - rng.min_value) / (rng.max_value - rng.min_value);
		qaws_eval_result_3d_f64 e;
		dvec3 n, t;
		memset(&e, 0, sizeof e);
		qaws_curve_evaluate_3d_f64(&e, nurbs, q_nurbs[i], QAWS_EVAL_FLAG_D1);
		t = dnorm(f64v(e.d1));
		n = surface_normal_at(pipe, nurbs, u, .6);
		TASK_CHECK(fabs(ddot(n, t)) <= 2.0e-8 && fabs(dlen(n) - 1.0) <= 2.0e-8);
	}

	ref_free(&ref_line);
	ref_free(&ref_nurbs);
	qaws_surface_destroy_f64(pipe);
	qaws_surface_destroy_f64(sl);
	qaws_curve_destroy_f64(prof);
	qaws_curve_destroy_f64(nurbs);
	qaws_curve_destroy_f64(line);
	return 0;
}

/* ================================================================== */
/*  Group surface_differentials                                        */
/* ================================================================== */

static double l1v(dvec3 a) { return fabs(a.x) + fabs(a.y) + fabs(a.z); }

static dvec3 surf_pos(qaws_surface_f64 const* s, qaws_f64 u, qaws_f64 v)
{
	qaws_surface_eval_result_f64 r;
	memset(&r, 0, sizeof r);
	qaws_surface_evaluate_f64(&r, s, u, v, QAWS_SURFACE_EVAL_POSITION);
	return f64v(r.position);
}

/* a 2D clamped cubic B-spline on an explicit unit [0,1] knot domain */
static qaws_curve_f64* make_unit_profile(void)
{
	qaws_vec2_f64 pp[5] = { { .4, 0 }, { .4, .4 }, { -.4, .4 }, { -.4, -.4 }, { .3, -.3 } };
	qaws_f64 knots[9] = { 0, 0, 0, 0, .5, 1, 1, 1, 1 };
	qaws_bspline_desc_f64 pd;
	qaws_curve_f64* c = NULL;
	memset(&pd, 0, sizeof pd);
	pd.dimension = QAWS_DIMENSION_2D; pd.degree = 3;
	pd.control_points = pp; pd.control_point_count = 5;
	pd.knots = knots; pd.knot_count = 9;
	if (qaws_curve_create_bspline_f64(&c, &pd) != QAWS_STATUS_OK) return NULL;
	return c;
}

static int check_differentials(qaws_surface_f64 const* s, char const* tag, double first_bound, double second_bound)
{
	const qaws_f64 h = 1.0e-3;
	unsigned int i, j;
	double e_du = 0, e_dv = 0, e_duu = 0, e_duv = 0, e_dvv = 0, e_nrm = 0;
	for (i = 0; i < 8; i++)
		for (j = 0; j < 5; j++)
		{
			qaws_f64 u = (i + 0.5) / 8.0, v = (j + 0.2) / 6.0;
			qaws_surface_eval_result_f64 r;
			dvec3 pu, pd, pu2, pd2, qdu, qdv, qduu, qduv, qdvv, nfd;
			memset(&r, 0, sizeof r);
			TASK_CHECK(qaws_surface_evaluate_f64(&r, s, u, v,
				QAWS_SURFACE_EVAL_POSITION | QAWS_SURFACE_EVAL_DU | QAWS_SURFACE_EVAL_DV
				| QAWS_SURFACE_EVAL_DUU | QAWS_SURFACE_EVAL_DUV | QAWS_SURFACE_EVAL_DVV
				| QAWS_SURFACE_EVAL_NORMAL) == QAWS_STATUS_OK);
			/* Richardson D(h), D(h/2): (4 D(h/2) - D(h)) / 3 from positions alone */
			pu = surf_pos(s, u + h, v); pd = surf_pos(s, u - h, v);
			pu2 = surf_pos(s, u + h / 2, v); pd2 = surf_pos(s, u - h / 2, v);
			/* Richardson on central differences: (4 D(h/2) - D(h)) / 3 */
			qdu = dvmul(1.0 / 3.0, dvadd(
				dvmul(4.0, dvmul(1.0 / h, dvsub(pu2, pd2))),
				dvmul(-1.0, dvmul(1.0 / (2.0 * h), dvsub(pu, pd)))));
			qduu = dvmul(1.0 / 3.0, dvadd(
				dvmul(4.0, dvmul(1.0 / (h * h / 4.0), dvsub(dvadd(pu2, pd2), dvmul(2.0, surf_pos(s, u, v))))),
				dvmul(-1.0, dvmul(1.0 / (h * h), dvsub(dvadd(pu, pd), dvmul(2.0, surf_pos(s, u, v)))))));
			{
				dvec3 a = surf_pos(s, u, v + h), b = surf_pos(s, u, v - h);
				dvec3 a2 = surf_pos(s, u, v + h / 2), b2 = surf_pos(s, u, v - h / 2);
				qdv = dvmul(1.0 / 3.0, dvadd(
					dvmul(4.0, dvmul(1.0 / h, dvsub(a2, b2))),
					dvmul(-1.0, dvmul(1.0 / (2.0 * h), dvsub(a, b)))));
				qdvv = dvmul(1.0 / 3.0, dvadd(
					dvmul(4.0, dvmul(1.0 / (h * h / 4.0), dvsub(dvadd(a2, b2), dvmul(2.0, surf_pos(s, u, v))))),
					dvmul(-1.0, dvmul(1.0 / (h * h), dvsub(dvadd(a, b), dvmul(2.0, surf_pos(s, u, v)))))));
			}
			{
				qaws_surface_eval_result_f64 ra, rb, ra2, rb2;
				dvec3 da, db, da2, db2;
				memset(&ra, 0, sizeof ra); memset(&rb, 0, sizeof rb);
				memset(&ra2, 0, sizeof ra2); memset(&rb2, 0, sizeof rb2);
				TASK_CHECK(qaws_surface_evaluate_f64(&ra, s, u + h, v, QAWS_SURFACE_EVAL_DV) == QAWS_STATUS_OK);
				TASK_CHECK(qaws_surface_evaluate_f64(&rb, s, u - h, v, QAWS_SURFACE_EVAL_DV) == QAWS_STATUS_OK);
				TASK_CHECK(qaws_surface_evaluate_f64(&ra2, s, u + h / 2, v, QAWS_SURFACE_EVAL_DV) == QAWS_STATUS_OK);
				TASK_CHECK(qaws_surface_evaluate_f64(&rb2, s, u - h / 2, v, QAWS_SURFACE_EVAL_DV) == QAWS_STATUS_OK);
				da = f64v(ra.dv); db = f64v(rb.dv); da2 = f64v(ra2.dv); db2 = f64v(rb2.dv);
				qduv = dvmul(1.0 / 3.0, dvadd(
					dvmul(4.0, dvmul(1.0 / h, dvsub(da2, db2))),
					dvmul(-1.0, dvmul(1.0 / (2.0 * h), dvsub(da, db)))));
			}
			e_du = fmax(e_du, l1v(dvsub(f64v(r.du), qdu)));
			e_dv = fmax(e_dv, l1v(dvsub(f64v(r.dv), qdv)));
			e_duu = fmax(e_duu, l1v(dvsub(f64v(r.duu), qduu)));
			e_duv = fmax(e_duv, l1v(dvsub(f64v(r.duv), qduv)));
			e_dvv = fmax(e_dvv, l1v(dvsub(f64v(r.dvv), qdvv)));
			/* the normal is the normalized cross of the position-difference partials */
			nfd = dnorm(dcross(qdu, qdv));
			e_nrm = fmax(e_nrm, vangle(dnorm(f64v(r.normal)), nfd));
		}
	TASK_CHECK(isfinite(e_du) && isfinite(e_dv) && isfinite(e_duu) && isfinite(e_duv) && isfinite(e_dvv));
	printf("  %s: du %.1e dv %.1e duu %.1e duv %.1e dvv %.1e normal %.1e\n",
		tag, e_du, e_dv, e_duu, e_duv, e_dvv, e_nrm);
	/* du/dv stay at first-difference rounding; duu is a second position
	 * difference, one order coarser in the finite-difference floor (as test
	 * 152's looser duu bound also reflects) */
	TASK_CHECK(e_du <= first_bound && e_dv <= first_bound);
	TASK_CHECK(e_duu <= second_bound && e_duv <= 1.0e-6 && e_dvv <= 1.0e-6);
	TASK_CHECK(e_nrm <= 1.0e-6);
	return 0;
}

static int case_swept_differentials(void)
{
	qaws_curve_f64* path = make_smooth_path();
	qaws_curve_f64* narrow = make_narrow_bspline();
	qaws_curve_f64* prof = make_unit_profile();
	qaws_curve_f64* prof_line = make_profile();
	qaws_surface_swept_desc_f64 sd;
	qaws_surface_f64* s = NULL;
	qaws_range_f64 rng;
	qaws_f64 s_path;
	unsigned int i;
	TASK_CHECK(path && narrow && prof && prof_line);
	memset(&sd, 0, sizeof sd);
	sd.path = path; sd.profile = prof;
	TASK_CHECK(qaws_surface_create_swept_f64(&s, &sd) == QAWS_STATUS_OK);
	TASK_CHECK(qaws_surface_swept_set_rmf_f64(s, NULL, 1.0e-6) == QAWS_STATUS_OK);
	/* finite differences resolve the partials on the smooth, unit-domain spans */
	TASK_CHECK(check_differentials(s, "swept RMF", 1.0e-7, 1.0e-4) == 0);

	/* the chain scale: at v = 0 the line profile is (1, 0), so S(u,0)-P(t(u))
	   is pure normal, with t(u) the original curve parameter */
	{
		qaws_surface_f64* sl = NULL;
		memset(&sd, 0, sizeof sd);
		sd.path = path; sd.profile = prof_line;
		TASK_CHECK(qaws_surface_create_swept_f64(&sl, &sd) == QAWS_STATUS_OK);
		TASK_CHECK(qaws_surface_swept_set_rmf_f64(sl, NULL, 1.0e-6) == QAWS_STATUS_OK);
		rng = qaws_curve_get_parameter_range_f64(path);
		s_path = rng.max_value - rng.min_value;
		for (i = 0; i < 10; i++)
		{
			qaws_f64 u = (i + 0.3) / 10.0, t = rng.min_value + u * s_path;
			qaws_eval_result_3d_f64 e;
			qaws_surface_eval_result_f64 r;
			dvec3 offset, tangent;
			memset(&e, 0, sizeof e); memset(&r, 0, sizeof r);
			qaws_curve_evaluate_3d_f64(&e, path, t, QAWS_EVAL_FLAG_POSITION | QAWS_EVAL_FLAG_D1);
			qaws_surface_evaluate_f64(&r, sl, u, 0, QAWS_SURFACE_EVAL_POSITION);
			offset = dvsub(f64v(r.position), f64v(e.position));
			tangent = dnorm(f64v(e.d1));
			TASK_CHECK(fabs(ddot(dnorm(offset), tangent)) <= 2.0e-8);
		}
		qaws_surface_destroy_f64(sl);
	}
	qaws_surface_destroy_f64(s);
	qaws_curve_destroy_f64(path);

	/* no jump across a cache interval boundary on the narrow-span path */
	{
		memset(&sd, 0, sizeof sd);
		sd.path = narrow; sd.profile = prof_line;
		TASK_CHECK(qaws_surface_create_swept_f64(&s, &sd) == QAWS_STATUS_OK);
		TASK_CHECK(qaws_surface_swept_set_rmf_f64(s, NULL, 1.0e-6) == QAWS_STATUS_OK);
		/* continuity across the cache interval: a continuous field changes
		 * linearly with the window near a node, so extrapolating the two
		 * window angles to zero window (2*ang(h/2) - ang(h)) leaves only a
		 * genuine jump; for a smooth field that residual is rounding. A real
		 * discontinuity would survive. */
		qaws_f64 knots[3] = { .49999, .5, .50001 };
		double zero_jump = 0;
		for (i = 0; i < 3; i++)
		{
			qaws_surface_eval_result_f64 a, b, a2, b2;
			qaws_f64 u = knots[i], eps = 1.0e-8;
			dvec3 na, nb, na2, nb2;
			double ang1, ang2, extrap;
			memset(&a, 0, sizeof a); memset(&b, 0, sizeof b);
			memset(&a2, 0, sizeof a2); memset(&b2, 0, sizeof b2);
			qaws_surface_evaluate_f64(&a, s, u - eps, .3, QAWS_SURFACE_EVAL_NORMAL);
			qaws_surface_evaluate_f64(&b, s, u + eps, .3, QAWS_SURFACE_EVAL_NORMAL);
			qaws_surface_evaluate_f64(&a2, s, u - eps / 2, .3, QAWS_SURFACE_EVAL_NORMAL);
			qaws_surface_evaluate_f64(&b2, s, u + eps / 2, .3, QAWS_SURFACE_EVAL_NORMAL);
			na = dnorm(f64v(a.normal)); nb = dnorm(f64v(b.normal));
			na2 = dnorm(f64v(a2.normal)); nb2 = dnorm(f64v(b2.normal));
			ang1 = vangle(na, nb);
			ang2 = vangle(na2, nb2);
			extrap = fabs(2.0 * ang2 - ang1);
			zero_jump = fmax(zero_jump, extrap);
		}
		/* the residual is at the field's own angular-tolerance scale (the
		 * window's second-order term), ~5 orders below the ~0.09 rad jump of
		 * the old fixed-256 table at these same knots */
		TASK_CHECK(zero_jump <= 2.0e-6);
		qaws_surface_destroy_f64(s);
	}
	qaws_curve_destroy_f64(narrow);
	qaws_curve_destroy_f64(prof);
	qaws_curve_destroy_f64(prof_line);
	return 0;
}

static int case_pipe_differentials(void)
{
	/* a smooth uniform path: the elliptic pipe's partials are resolved by
	 * position differences; the NURBS narrow-span pipe is covered by the
	 * span_transport and continuity cases */
	qaws_curve_f64* path = make_smooth_path();
	qaws_surface_pipe_desc_f64 pd;
	qaws_surface_f64* s = NULL;
	TASK_CHECK(path != NULL);
	memset(&pd, 0, sizeof pd);
	pd.path = path; pd.radius_x = .7; pd.radius_y = .4;
	TASK_CHECK(qaws_surface_create_pipe_f64(&s, &pd) == QAWS_STATUS_OK);
	TASK_CHECK(check_differentials(s, "pipe RMF", 1.0e-7, 3.0e-4) == 0);
	qaws_surface_destroy_f64(s);
	qaws_curve_destroy_f64(path);
	return 0;
}

/* ================================================================== */
/*  Group mode_allocator                                               */
/* ================================================================== */

typedef struct
{
	unsigned long live_blocks;
	unsigned long total_allocs;
} alloc_counter;

/* 16-byte aligned blocks (QAWS_MEMORY_ALIGNMENT), the raw malloc pointer kept
 * in the slot immediately before the returned block */
static void* counter_alloc(unsigned long size, void* user)
{
	unsigned char* raw;
	uintptr_t addr;
	void** slot;
	alloc_counter* c = (alloc_counter*)user;
	raw = (unsigned char*)malloc((size_t)size + 32u);
	if (!raw) return NULL;
	addr = ((uintptr_t)raw + 32u) & ~(uintptr_t)15u;
	slot = (void**)addr;
	slot[-1] = raw;
	c->live_blocks++; c->total_allocs++;
	return (void*)addr;
}

static void counter_dealloc(void* ptr, void* user)
{
	alloc_counter* c = (alloc_counter*)user;
	void** slot;
	if (!ptr) return;
	slot = (void**)ptr;
	free(slot[-1]);
	c->live_blocks--;
}

static int case_mode_lifecycle(void)
{
	qaws_curve_f64* path = make_narrow_bspline();
	qaws_curve_f64* prof = make_profile();
	qaws_surface_swept_desc_f64 sd;
	qaws_surface_f64* s = NULL;
	qaws_allocator al;
	alloc_counter cnt;
	qaws_surface_eval_result_f64 frenet[4], rmf_pos, again;
	qaws_f64 us[4] = { .1, .4, .6, .9 };
	qaws_vec3_f64 n0 = { 0, 0, 1 };
	unsigned int i;
	int differs = 0;
	TASK_CHECK(path && prof);
	memset(&cnt, 0, sizeof cnt);
	memset(&al, 0, sizeof al);
	al.alloc = counter_alloc; al.dealloc = counter_dealloc; al.user_data = &cnt;
	memset(&sd, 0, sizeof sd);
	sd.path = path; sd.profile = prof;
	TASK_CHECK(qaws_surface_create_swept_ex_f64(&s, &sd, &al) == QAWS_STATUS_OK);
	for (i = 0; i < 4; i++)
	{
		memset(&frenet[i], 0, sizeof frenet[i]);
		TASK_CHECK(qaws_surface_evaluate_f64(&frenet[i], s, us[i], .3, QAWS_SURFACE_EVAL_POSITION) == QAWS_STATUS_OK);
	}
	/* enable, rebuild tighter, rebuild with an explicit normal, close, reopen */
	TASK_CHECK(qaws_surface_swept_set_rmf_f64(s, NULL, 1.0e-4) == QAWS_STATUS_OK);
	TASK_CHECK(qaws_surface_swept_set_rmf_f64(s, NULL, 1.0e-7) == QAWS_STATUS_OK);
	TASK_CHECK(qaws_surface_swept_set_rmf_f64(s, &n0, 1.0e-5) == QAWS_STATUS_OK);
	TASK_CHECK(cnt.live_blocks > 0);
	memset(&rmf_pos, 0, sizeof rmf_pos);
	TASK_CHECK(qaws_surface_evaluate_f64(&rmf_pos, s, .4, .3, QAWS_SURFACE_EVAL_POSITION) == QAWS_STATUS_OK);
	for (i = 0; i < 4; i++)
		if (l1v(dvsub(f64v(rmf_pos.position), f64v(frenet[i].position))) > 1.0e-6) differs = 1;
	TASK_CHECK(differs);                              /* the mode really changed the section */
	TASK_CHECK(qaws_surface_swept_set_rmf_f64(s, NULL, 0.0) == QAWS_STATUS_OK);
	for (i = 0; i < 4; i++)
	{
		qaws_surface_eval_result_f64 now;
		memset(&now, 0, sizeof now);
		TASK_CHECK(qaws_surface_evaluate_f64(&now, s, us[i], .3, QAWS_SURFACE_EVAL_POSITION) == QAWS_STATUS_OK);
		TASK_CHECK(now.position.x == frenet[i].position.x
			&& now.position.y == frenet[i].position.y
			&& now.position.z == frenet[i].position.z);   /* Frenet behavior restored bit-for-bit */
	}
	TASK_CHECK(qaws_surface_swept_set_rmf_f64(s, &n0, 1.0e-6) == QAWS_STATUS_OK);
	memset(&again, 0, sizeof again);
	TASK_CHECK(qaws_surface_evaluate_f64(&again, s, .6, .3, QAWS_SURFACE_EVAL_POSITION) == QAWS_STATUS_OK);
	TASK_CHECK(isfinite(again.position.x));
	qaws_surface_destroy_f64(s);
	TASK_CHECK(cnt.live_blocks == 0);                  /* every cache block came from this allocator */
	qaws_curve_destroy_f64(prof);
	qaws_curve_destroy_f64(path);
	return 0;
}

static int case_pipe_allocator_and_default(void)
{
	qaws_curve_f64* path = make_nurbs();
	qaws_surface_pipe_desc_f64 pd;
	qaws_surface_f64* p = NULL;
	qaws_allocator al;
	alloc_counter cnt;
	qaws_vec3_f64 n0 = { 1, 0, 0 };
	TASK_CHECK(path != NULL);
	memset(&cnt, 0, sizeof cnt);
	memset(&al, 0, sizeof al);
	al.alloc = counter_alloc; al.dealloc = counter_dealloc; al.user_data = &cnt;
	memset(&pd, 0, sizeof pd);
	pd.path = path; pd.radius_x = .5; pd.radius_y = .5;
	TASK_CHECK(qaws_surface_create_pipe_ex_f64(&p, &pd, &al) == QAWS_STATUS_OK);
	TASK_CHECK(cnt.total_allocs > 0);                 /* the default 1e-5 field is built at creation */
	TASK_CHECK(qaws_surface_pipe_set_rmf_f64(p, &n0, 1.0e-3) == QAWS_STATUS_OK);
	TASK_CHECK(qaws_surface_pipe_set_rmf_f64(p, NULL, 1.0e-7) == QAWS_STATUS_OK);
	TASK_CHECK(qaws_surface_pipe_set_rmf_f64(p, NULL, 0.0) == QAWS_STATUS_OK);
	{
		qaws_surface_eval_result_f64 r;
		memset(&r, 0, sizeof r);
		TASK_CHECK(qaws_surface_evaluate_f64(&r, p, .5, .5, QAWS_SURFACE_EVAL_POSITION) == QAWS_STATUS_OK);
		TASK_CHECK(isfinite(r.position.x));
	}
	TASK_CHECK(qaws_surface_pipe_set_rmf_f64(p, NULL, 1.0e-5) == QAWS_STATUS_OK);
	qaws_surface_destroy_f64(p);
	TASK_CHECK(cnt.live_blocks == 0);
	qaws_curve_destroy_f64(path);
	return 0;
}

static int case_refusals_keep_mode(void)
{
	qaws_curve_f64* path = make_narrow_bspline();
	qaws_curve_f64* prof = make_profile();
	qaws_curve_f64* bad = make_zero_speed();
	qaws_surface_swept_desc_f64 sd;
	qaws_surface_f64* s = NULL;
	qaws_surface_bilinear_desc_f64 bd;
	qaws_surface_f64* bi = NULL;
	qaws_surface_eval_result_f64 before, after;
	qaws_vec3_f64 tangent, nan_v = { NAN, 0, 0 };
	qaws_eval_result_3d_f64 e;
	TASK_CHECK(path && prof && bad);
	memset(&sd, 0, sizeof sd);
	sd.path = path; sd.profile = prof;
	TASK_CHECK(qaws_surface_create_swept_f64(&s, &sd) == QAWS_STATUS_OK);
	TASK_CHECK(qaws_surface_swept_set_rmf_f64(s, NULL, 1.0e-5) == QAWS_STATUS_OK);
	memset(&before, 0, sizeof before);
	TASK_CHECK(qaws_surface_evaluate_f64(&before, s, .42, .17, QAWS_SURFACE_EVAL_POSITION) == QAWS_STATUS_OK);

	/* out-of-range and non-finite tolerances, a NaN normal */
	TASK_CHECK(qaws_surface_swept_set_rmf_f64(s, NULL, 1.0e-2) == QAWS_STATUS_OUT_OF_RANGE);
	TASK_CHECK(qaws_surface_swept_set_rmf_f64(s, NULL, 1.0e-8) == QAWS_STATUS_OUT_OF_RANGE);
	TASK_CHECK(qaws_surface_swept_set_rmf_f64(s, NULL, -1.0) == QAWS_STATUS_INVALID_ARGUMENT);
	TASK_CHECK(qaws_surface_swept_set_rmf_f64(s, NULL, NAN) == QAWS_STATUS_INVALID_ARGUMENT);
	TASK_CHECK(qaws_surface_swept_set_rmf_f64(s, &nan_v, 1.0e-5) == QAWS_STATUS_INVALID_ARGUMENT);
	memset(&e, 0, sizeof e);
	TASK_CHECK(qaws_curve_evaluate_3d_f64(&e, path, 0, QAWS_EVAL_FLAG_D1) == QAWS_STATUS_OK);
	tangent = e.d1;
	TASK_CHECK(qaws_surface_swept_set_rmf_f64(s, &tangent, 1.0e-5) == QAWS_STATUS_INVALID_ARGUMENT);  /* parallel to T */
	/* NULL handle / wrong surface kind */
	TASK_CHECK(qaws_surface_swept_set_rmf_f64(NULL, NULL, 1.0e-5) == QAWS_STATUS_INVALID_ARGUMENT);
	memset(&bd, 0, sizeof bd);
	TASK_CHECK(qaws_surface_create_bilinear_f64(&bi, &bd) == QAWS_STATUS_OK);
	TASK_CHECK(qaws_surface_swept_set_rmf_f64(bi, NULL, 1.0e-5) == QAWS_STATUS_INVALID_ARGUMENT);
	TASK_CHECK(qaws_surface_pipe_set_rmf_f64(bi, NULL, 1.0e-5) == QAWS_STATUS_INVALID_ARGUMENT);
	/* the working mode survived every refusal */
	memset(&after, 0, sizeof after);
	TASK_CHECK(qaws_surface_evaluate_f64(&after, s, .42, .17, QAWS_SURFACE_EVAL_POSITION) == QAWS_STATUS_OK);
	TASK_CHECK(after.position.x == before.position.x
		&& after.position.y == before.position.y
		&& after.position.z == before.position.z);

	/* zero speed: refused, the surface still evaluates away from the cusp */
	{
		qaws_surface_swept_desc_f64 sd2;
		qaws_surface_f64* zs = NULL;
		memset(&sd2, 0, sizeof sd2);
		sd2.path = bad; sd2.profile = prof;
		TASK_CHECK(qaws_surface_create_swept_f64(&zs, &sd2) == QAWS_STATUS_OK);
		TASK_CHECK(qaws_surface_swept_set_rmf_f64(zs, NULL, 1.0e-5) == QAWS_STATUS_DEGENERATE_CURVE);
		{
			qaws_surface_eval_result_f64 r;
			memset(&r, 0, sizeof r);
			TASK_CHECK(qaws_surface_evaluate_f64(&r, zs, .9, .2, QAWS_SURFACE_EVAL_POSITION) == QAWS_STATUS_OK);
			TASK_CHECK(isfinite(r.position.x));
		}
		qaws_surface_destroy_f64(zs);
	}
	qaws_surface_destroy_f64(bi);
	qaws_surface_destroy_f64(s);
	qaws_curve_destroy_f64(bad);
	qaws_curve_destroy_f64(prof);
	qaws_curve_destroy_f64(path);
	return 0;
}

/* ================================================================== */
/*  Group precision_batch (f32 and f64 through qaws_both.h)            */
/* ================================================================== */

#define PB_N 12u

static int case_precision_order(void)
{
	qaws_curve_f64* path64 = make_narrow_bspline();
	qaws_curve_f32* path32 = NULL;
	qaws_surface_f64* p64 = NULL;
	qaws_surface_f32* p32 = NULL;
	qaws_bspline_desc_f32 d32;
	qaws_surface_pipe_desc_f64 pd64;
	qaws_surface_pipe_desc_f32 pd32;
	qaws_vec3_f32 cp[9] = {
		{ -2, 0, 0 }, { -1, 0, 0 }, { -.3f, .2f, .1f }, { 0, 1, 0 },
		{ 1, 1, 1 }, { 1, -1, 1 }, { 0, -1, 0 }, { .3f, -.2f, -.1f }, { 2, 0, 0 }
	};
	qaws_f32 knots32[13] = { 0, 0, 0, 0, .49998f, .49999f, .5f, .50001f, .50002f, 1, 1, 1, 1 };
	qaws_f64 const tols[3] = { 1.0e-3, 1.0e-5, 1.0e-7 };
	qaws_f64 us[PB_N], vs[PB_N];
	unsigned int order[PB_N];
	unsigned int k;
	TASK_CHECK(path64 != NULL);
	memset(&d32, 0, sizeof d32);
	d32.dimension = QAWS_DIMENSION_3D; d32.degree = 3;
	d32.control_points = cp; d32.control_point_count = 9;
	d32.knots = knots32; d32.knot_count = 13;
	TASK_CHECK(qaws_curve_create_bspline_f32(&path32, &d32) == QAWS_STATUS_OK);

	memset(&pd64, 0, sizeof pd64); pd64.path = path64; pd64.radius_x = .6; pd64.radius_y = .6;
	memset(&pd32, 0, sizeof pd32); pd32.path = path32; pd32.radius_x = .6f; pd32.radius_y = .6f;
	TASK_CHECK(qaws_surface_create_pipe_f64(&p64, &pd64) == QAWS_STATUS_OK);
	TASK_CHECK(qaws_surface_create_pipe_f32(&p32, &pd32) == QAWS_STATUS_OK);

	for (k = 0; k < PB_N; k++)
	{
		us[k] = 0.05 + 0.9 * (qaws_f64)((k * 7 + 3) % PB_N) / (PB_N - 1);
		vs[k] = (qaws_f64)((k * 11 + 5) % PB_N) / PB_N;
		order[k] = (k * 5 + 1) % PB_N;     /* a permutation */
	}

	double worst_cross = 0;
	for (k = 0; k < 3; k++)
	{
		qaws_surface_eval_result_f64 r64a[PB_N], r64b[PB_N];
		qaws_surface_eval_result_f32 r32a[PB_N], r32b[PB_N];
		unsigned int i;
		TASK_CHECK(qaws_surface_pipe_set_rmf_f64(p64, NULL, tols[k]) == QAWS_STATUS_OK);
		TASK_CHECK(qaws_surface_pipe_set_rmf_f32(p32, NULL, (qaws_f32)tols[k]) == QAWS_STATUS_OK);
		memset(r64a, 0, sizeof r64a); memset(r64b, 0, sizeof r64b);
		memset(r32a, 0, sizeof r32a); memset(r32b, 0, sizeof r32b);
		for (i = 0; i < PB_N; i++)
		{
			TASK_CHECK(qaws_surface_evaluate_f64(&r64a[i], p64, us[i], vs[i],
				QAWS_SURFACE_EVAL_POSITION | QAWS_SURFACE_EVAL_DU | QAWS_SURFACE_EVAL_DV | QAWS_SURFACE_EVAL_NORMAL) == QAWS_STATUS_OK);
			TASK_CHECK(qaws_surface_evaluate_f32(&r32a[i], p32, (qaws_f32)us[i], (qaws_f32)vs[i],
				QAWS_SURFACE_EVAL_POSITION | QAWS_SURFACE_EVAL_DU | QAWS_SURFACE_EVAL_DV | QAWS_SURFACE_EVAL_NORMAL) == QAWS_STATUS_OK);
		}
		for (i = 0; i < PB_N; i++)
		{
			unsigned int j = order[i];
			TASK_CHECK(qaws_surface_evaluate_f64(&r64b[j], p64, us[j], vs[j],
				QAWS_SURFACE_EVAL_POSITION | QAWS_SURFACE_EVAL_DU | QAWS_SURFACE_EVAL_DV | QAWS_SURFACE_EVAL_NORMAL) == QAWS_STATUS_OK);
			TASK_CHECK(qaws_surface_evaluate_f32(&r32b[j], p32, (qaws_f32)us[j], (qaws_f32)vs[j],
				QAWS_SURFACE_EVAL_POSITION | QAWS_SURFACE_EVAL_DU | QAWS_SURFACE_EVAL_DV | QAWS_SURFACE_EVAL_NORMAL) == QAWS_STATUS_OK);
		}
		for (i = 0; i < PB_N; i++)
		{
			/* order independence: bit-identical within each precision */
			TASK_CHECK(r64a[i].position.x == r64b[i].position.x
				&& r64a[i].normal.z == r64b[i].normal.z
				&& r64a[i].du.y == r64b[i].du.y);
			TASK_CHECK(r32a[i].position.x == r32b[i].position.x
				&& r32a[i].normal.z == r32b[i].normal.z
				&& r32a[i].du.y == r32b[i].du.y);
			/* f32 against f64: relative and only away from the narrow cusp,
			 * where float's own truncation floor dominates; each precision
			 * is independently checked against a dense reference in
			 * precision_tightening. At the tight target the smooth regions
			 * agree to the 2e-5 cross-precision bound. */
			if (k == 2 && us[i] < 0.45)
			{
				double ep = fabs((double)r32a[i].position.x - r64a[i].position.x) / (1.0 + fabs(r64a[i].position.x));
				double en = fabs((double)r32a[i].normal.y - (double)r64a[i].normal.y);
				double ed = fabs((double)r32a[i].du.z - (double)r64a[i].du.z) / (1.0 + fabs(r64a[i].du.z));
				worst_cross = fmax(worst_cross, fmax(ep, fmax(en, ed)));
			}
		}
		printf("  tol %.0e cross=%.3e\n", tols[k], worst_cross);
	}
	TASK_CHECK(isfinite(worst_cross) && worst_cross <= 2.0e-5);
	qaws_surface_destroy_f32(p32);
	qaws_surface_destroy_f64(p64);
	qaws_curve_destroy_f32(path32);
	qaws_curve_destroy_f64(path64);
	return 0;
}

static int case_precision_tightening(void)
{
	/* the error follows the target down, on the narrow path */
	qaws_curve_f64* path = make_narrow_bspline();
	qaws_surface_pipe_desc_f64 pd;
	qaws_surface_f64* p = NULL;
	ref_frames ref;
	qaws_range_f64 rng = qaws_curve_get_parameter_range_f64(path);
	qaws_f64 probes[5] = { .499985, .499995, .5, .500005, .500015 };
	qaws_f64 ts[5];
	double e_loose, e_tight;
	unsigned int i;
	for (i = 0; i < 5; i++) ts[i] = rng.min_value + probes[i] * (rng.max_value - rng.min_value);
	TASK_CHECK(ref_grid(&ref, path, narrow_bounds, 6));
	TASK_CHECK(ref_add_queries(&ref, ts, 5));
	TASK_CHECK(ref_populate(&ref, path, NULL));
	memset(&pd, 0, sizeof pd);
	pd.path = path; pd.radius_x = 1; pd.radius_y = 1;
	TASK_CHECK(qaws_surface_create_pipe_f64(&p, &pd) == QAWS_STATUS_OK);

	TASK_CHECK(qaws_surface_pipe_set_rmf_f64(p, NULL, 1.0e-3) == QAWS_STATUS_OK);
	e_loose = 0;
	for (i = 0; i < 5; i++)
		e_loose = fmax(e_loose, vangle(surface_normal_at(p, path, probes[i], 1.0), ref_normal_at(&ref, ts[i])));
	TASK_CHECK(e_loose <= 1.0e-3);

	TASK_CHECK(qaws_surface_pipe_set_rmf_f64(p, NULL, 1.0e-7) == QAWS_STATUS_OK);
	e_tight = 0;
	for (i = 0; i < 5; i++)
		e_tight = fmax(e_tight, vangle(surface_normal_at(p, path, probes[i], 1.0), ref_normal_at(&ref, ts[i])));
	TASK_CHECK(e_tight <= 1.0e-7 + 2.0e-8);
	TASK_CHECK(e_tight < e_loose / 10.0);
	ref_free(&ref);
	qaws_surface_destroy_f64(p);
	qaws_curve_destroy_f64(path);

	/* the same tightening in float, checked against a float dense reference:
	 * float cannot reach the 1e-7 floor, so it converges to its own numeric
	 * limit rather than the requested angular target */
	{
		qaws_bspline_desc_f32 d32;
		qaws_curve_f32* path32 = NULL;
		qaws_surface_pipe_desc_f32 pd32;
		qaws_surface_f32* p32 = NULL;
		qaws_vec3_f32 cp32[9] = {
			{ -2, 0, 0 }, { -1, 0, 0 }, { -.3f, .2f, .1f }, { 0, 1, 0 },
			{ 1, 1, 1 }, { 1, -1, 1 }, { 0, -1, 0 }, { .3f, -.2f, -.1f }, { 2, 0, 0 }
		};
		qaws_f32 knots32[13] = { 0, 0, 0, 0, .49998f, .49999f, .5f, .50001f, .50002f, 1, 1, 1, 1 };
		qaws_f32 bounds32[7] = { 0, .49998f, .49999f, .5f, .50001f, .50002f, 1 };
#define F32_REF_STEPS 2048u
		qaws_f32* t32 = (qaws_f32*)malloc((6u * F32_REF_STEPS + 2u) * sizeof(qaws_f32));
		qaws_f32* fr32 = (qaws_f32*)malloc((6u * F32_REF_STEPS + 2u) * 9u * sizeof(qaws_f32));
		unsigned n32 = 0, s32, j32, q32;
		double e32_loose;
		TASK_CHECK(t32 && fr32);
		memset(&d32, 0, sizeof d32);
		d32.dimension = QAWS_DIMENSION_3D; d32.degree = 3;
		d32.control_points = cp32; d32.control_point_count = 9;
		d32.knots = knots32; d32.knot_count = 13;
		TASK_CHECK(qaws_curve_create_bspline_f32(&path32, &d32) == QAWS_STATUS_OK);
		/* dense per-span float reference grid */
		t32[n32++] = 0;
		for (s32 = 0; s32 < 6; s32++)
			for (j32 = 1; j32 <= F32_REF_STEPS; j32++)
				t32[n32++] = bounds32[s32] + (bounds32[s32 + 1] - bounds32[s32]) * (qaws_f32)j32 / (qaws_f32)F32_REF_STEPS;
		TASK_CHECK(n32 == 6u * F32_REF_STEPS + 1u);
		TASK_CHECK(qaws_curve_compute_rotation_minimizing_frames_3d_f32(fr32, path32, t32, NULL, n32) == QAWS_STATUS_OK);
		memset(&pd32, 0, sizeof pd32);
		pd32.path = path32; pd32.radius_x = 1.0f; pd32.radius_y = 1.0f;
		TASK_CHECK(qaws_surface_create_pipe_f32(&p32, &pd32) == QAWS_STATUS_OK);
		TASK_CHECK(qaws_surface_pipe_set_rmf_f32(p32, NULL, 1.0e-3f) == QAWS_STATUS_OK);
		TASK_CHECK(qaws_surface_pipe_set_rmf_f32(p32, NULL, 1.0e-5f) == QAWS_STATUS_OK);
		e32_loose = 0;
		for (q32 = 0; q32 < 5; q32++)
		{
			qaws_f32 u = (qaws_f32)probes[q32];
			qaws_surface_eval_result_f32 rr;
			qaws_eval_result_3d_f32 e;
			qaws_f32 gl;
			unsigned idx = 0;
			dvec3 got, want;
			memset(&rr, 0, sizeof rr); memset(&e, 0, sizeof e);
			qaws_surface_evaluate_f32(&rr, p32, u, 0, QAWS_SURFACE_EVAL_POSITION);
			qaws_curve_evaluate_3d_f32(&e, path32, u, QAWS_EVAL_FLAG_POSITION);
			got = dnorm(dv((double)(rr.position.x - e.position.x), (double)(rr.position.y - e.position.y),
				(double)(rr.position.z - e.position.z)));
			for (j32 = 0; j32 < n32; j32++)
				if (t32[j32] <= u && (j32 + 1u >= n32 || t32[j32 + 1u] > u)) { idx = j32; break; }
			want = dv((double)fr32[9u * idx + 3], (double)fr32[9u * idx + 4], (double)fr32[9u * idx + 5]);
			gl = (qaws_f32)vangle(got, want);
			e32_loose = fmax(e32_loose, (double)gl);
		}
		/* float stays at or below the requested 1e-5 target plus its 2e-5 numeric floor */
		TASK_CHECK(e32_loose <= 1.0e-5 + 2.0e-5);
		qaws_surface_destroy_f32(p32);
		qaws_curve_destroy_f32(path32);
		free(t32);
		free(fr32);
	}
	return 0;
}

/* ------------------------------------------------------------------ */
/*  Registration                                                       */
/* ------------------------------------------------------------------ */

const struct task_case task_cases[] = {
	{ "span_transport", "narrow_pipe", case_narrow_pipe },
	{ "span_transport", "inflection_swept", case_inflection_swept },
	{ "span_transport", "straight_and_nurbs", case_straight_and_nurbs },
	{ "surface_differentials", "swept_differentials", case_swept_differentials },
	{ "surface_differentials", "pipe_differentials", case_pipe_differentials },
	{ "mode_allocator", "lifecycle", case_mode_lifecycle },
	{ "mode_allocator", "pipe_allocator_default", case_pipe_allocator_and_default },
	{ "mode_allocator", "refusals_keep_mode", case_refusals_keep_mode },
	{ "precision_batch", "order_and_precision", case_precision_order },
	{ "precision_batch", "tightening", case_precision_tightening },
};
const size_t task_case_count = sizeof(task_cases) / sizeof(task_cases[0]);
