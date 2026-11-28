/*
 * tests/sweep_rmf_task.c - the adaptive Bishop (rotation-minimizing) frame field of the swept and
 * pipe surfaces (qaws_sweep_rmf.c, qaws_surface_swept_set_rmf, qaws_surface_pipe_set_rmf).
 *
 *   span_transport:       the field is parallel transport, per-span adaptive, continuous through
 *                         narrow spans, inflections and straight pieces, on unit and non-unit domains;
 *                         orientations checked against an independent, densely per-span sampled reference.
 *   surface_differentials: position, du, dv, duu, duv, dvv and the normal come from the one continuous
 *                         field: the derivatives against finite differences of the positions, no jumps
 *                         across the cache's intervals.
 *   mode_allocator:       the cache lives in the surface's allocator across enable / rebuild / disable;
 *                         the surface's identity and its borrowed curves are unchanged; failures keep
 *                         the current mode.
 *   precision_batch:      f32 and f64 both meet the tolerance; batch and scalar queries in any order
 *                         agree.
 */

#include "qaws_both.h"
#include "task_support/check.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

#define REF_STEPS 512u          /* the reference's dense samples per knot span */
#define F64_SLACK 2e-8          /* the numerical slack the f64 orientation target allows */
#define F32_SLACK 2e-5          /* and the f32 one */

/* ------------------------------------------------------------------ */
/*  small vector helpers (double)                                      */
/* ------------------------------------------------------------------ */

static double t3_dot(qaws_vec3 a, qaws_vec3 b)
{
	return (double)a.x * b.x + (double)a.y * b.y + (double)a.z * b.z;
}

static double t3_len(qaws_vec3 a)
{
	return sqrt(t3_dot(a, a));
}

/* the angle between two (near-unit) vectors, robust for small angles */
static double t3_angle(qaws_vec3 a, qaws_vec3 b)
{
	double cx = (double)a.y * b.z - (double)a.z * b.y;
	double cy = (double)a.z * b.x - (double)a.x * b.z;
	double cz = (double)a.x * b.y - (double)a.y * b.x;
	return atan2(sqrt(cx * cx + cy * cy + cz * cz), t3_dot(a, b));
}

/* ------------------------------------------------------------------ */
/*  the paths                                                          */
/* ------------------------------------------------------------------ */

/* the production case: a space turn pressed into knot spans 1e-5 wide at t = 1/2 */
static qaws_vec3 const NARROW_CP[9] = {
	{ -2, 0, 0 }, { -1, 0, 0 }, { -0.3f, 0.2f, 0.1f }, { 0, 1, 0 }, { 1, 1, 1 },
	{ 1, -1, 1 }, { 0, -1, 0 }, { 0.3f, -0.2f, -0.1f }, { 2, 0, 0 }
};
static qaws_f64 const NARROW_KNOTS[13] = { 0, 0, 0, 0, 0.49998, 0.49999, 0.5, 0.50001, 0.50002, 1, 1, 1, 1 };
static qaws_f64 const NARROW_BOUNDS[7] = { 0, 0.49998, 0.49999, 0.5, 0.50001, 0.50002, 1 };

static qaws_curve* make_narrow_f64(void)
{
	qaws_bspline_desc d;
	qaws_curve* c = NULL;
	memset(&d, 0, sizeof d);
	d.dimension = QAWS_DIMENSION_3D;
	d.degree = 3;
	d.control_points = NARROW_CP;
	d.control_point_count = 9;
	d.knots = NARROW_KNOTS;
	d.knot_count = 13;
	qaws_curve_create_bspline(&c, &d);
	return c;
}

static qaws_curve_f32* make_narrow_f32(void)
{
	qaws_vec3_f32 cp[9];
	qaws_f32 k[13];
	qaws_bspline_desc_f32 d;
	qaws_curve_f32* c = NULL;
	unsigned int i;
	for (i = 0; i < 9; i++)
	{
		cp[i].x = (qaws_f32)NARROW_CP[i].x;
		cp[i].y = (qaws_f32)NARROW_CP[i].y;
		cp[i].z = (qaws_f32)NARROW_CP[i].z;
	}
	for (i = 0; i < 13; i++)
		k[i] = (qaws_f32)NARROW_KNOTS[i];
	memset(&d, 0, sizeof d);
	d.dimension = QAWS_DIMENSION_3D;
	d.degree = 3;
	d.control_points = cp;
	d.control_point_count = 9;
	d.knots = k;
	d.knot_count = 13;
	qaws_curve_create_bspline_f32(&c, &d);
	return c;
}

/* an S: a planar cubic with two curvature zeros (the Frenet frame flips there) */
static qaws_curve* make_scurve_f64(void)
{
	qaws_vec3 cp[4] = { { 0, -0.125f, 0 }, { 1.0f / 3, 0.125f, 0 }, { 2.0f / 3, -0.125f, 0 }, { 1, 0.125f, 0 } };
	qaws_bezier_desc d;
	qaws_curve* c = NULL;
	memset(&d, 0, sizeof d);
	d.dimension = QAWS_DIMENSION_3D;
	d.degree = 3;
	d.control_points = cp;
	d.control_point_count = 4;
	qaws_curve_create_bezier(&c, &d);
	return c;
}

/* a straight segment (the Frenet frame is undefined along it) */
static qaws_curve* make_line_f64(void)
{
	qaws_vec3 cp[2] = { { 0, 0, 0 }, { 1, 2, 3 } };
	qaws_bezier_desc d;
	qaws_curve* c = NULL;
	memset(&d, 0, sizeof d);
	d.dimension = QAWS_DIMENSION_3D;
	d.degree = 1;
	d.control_points = cp;
	d.control_point_count = 2;
	qaws_curve_create_bezier(&c, &d);
	return c;
}

/* the narrow shape as a positive-weight NURBS on the non-unit domain [0, 100] */
static qaws_curve* make_narrow_nurbs_f64(void)
{
	qaws_vec3 cp[9];
	qaws_f64 k[13];
	qaws_f64 w[9] = { 1, 1.2, 0.8, 1, 1.5, 1, 0.8, 1.2, 1 };
	qaws_nurbs_desc d;
	qaws_curve* c = NULL;
	unsigned int i;
	for (i = 0; i < 9; i++)
		cp[i] = NARROW_CP[i];
	for (i = 0; i < 13; i++)
		k[i] = NARROW_KNOTS[i] * 100;
	memset(&d, 0, sizeof d);
	d.dimension = QAWS_DIMENSION_3D;
	d.degree = 3;
	d.control_points = cp;
	d.control_point_count = 9;
	d.knots = k;
	d.knot_count = 13;
	d.weights = w;
	d.weight_count = 9;
	qaws_curve_create_nurbs(&c, &d);
	return c;
}

/* a twisted B-spline (the derivative checks' path; range [0, 6], not unit) */
static qaws_curve* make_twisted_f64(void)
{
	qaws_vec3 p[9];
	qaws_bspline_desc d;
	qaws_curve* c = NULL;
	unsigned int i;
	for (i = 0; i < 9; i++)
	{
		double a = 0.8 * i;
		p[i].x = (qaws_f64)(2 * cos(a) + 0.3 * sin(2.1 * a));
		p[i].y = (qaws_f64)(2 * sin(a));
		p[i].z = (qaws_f64)(0.6 * i + 0.4 * cos(1.7 * a));
	}
	memset(&d, 0, sizeof d);
	d.dimension = QAWS_DIMENSION_3D;
	d.degree = 3;
	d.control_points = p;
	d.control_point_count = 9;
	qaws_curve_create_bspline(&c, &d);
	return c;
}

/* zero speed at t = 0 (P0 == P1): the field cannot be built */
static qaws_curve* make_cusp_f64(void)
{
	qaws_vec3 cp[4] = { { 0, 0, 0 }, { 0, 0, 0 }, { 1, 1, 0 }, { 2, 0, 0 } };
	qaws_bezier_desc d;
	qaws_curve* c = NULL;
	memset(&d, 0, sizeof d);
	d.dimension = QAWS_DIMENSION_3D;
	d.degree = 3;
	d.control_points = cp;
	d.control_point_count = 4;
	qaws_curve_create_bezier(&c, &d);
	return c;
}

/* the cross-section profiles: a line off the normal axis, and test 152's closed-ish B-spline */
static qaws_curve* make_profile_line(void)
{
	qaws_vec2 p[2] = { { 1, 0 }, { 1, 0.25f } };
	qaws_bezier_desc d;
	qaws_curve* c = NULL;
	memset(&d, 0, sizeof d);
	d.dimension = QAWS_DIMENSION_2D;
	d.degree = 1;
	d.control_points = p;
	d.control_point_count = 2;
	qaws_curve_create_bezier(&c, &d);
	return c;
}

static qaws_curve* make_profile_bspline(void)
{
	qaws_vec2 pp[5] = { { 0.4f, 0 }, { 0.4f, 0.4f }, { -0.4f, 0.4f }, { -0.4f, -0.4f }, { 0.3f, -0.3f } };
	qaws_bspline_desc d;
	qaws_curve* c = NULL;
	memset(&d, 0, sizeof d);
	d.dimension = QAWS_DIMENSION_2D;
	d.degree = 3;
	d.control_points = pp;
	d.control_point_count = 5;
	qaws_curve_create_bspline(&c, &d);
	return c;
}

/* ------------------------------------------------------------------ */
/*  the independent reference: dense per-span parallel transport with  */
/*  the library's public rotation-minimizing frames (never the cache)  */
/* ------------------------------------------------------------------ */

#define DEFINE_REF_NORMAL(PREC, SCALAR) \
static qaws_vec3_##PREC ref_normal_##PREC( \
	qaws_curve_##PREC const* curve, SCALAR const* bounds, unsigned int nspans, \
	qaws_vec3_##PREC const* n0, SCALAR t) \
{ \
	unsigned int n = 1, i, j, last = nspans - 1; \
	SCALAR* ts = (SCALAR*)malloc((nspans * REF_STEPS + 1) * sizeof *ts); \
	SCALAR* frames = (SCALAR*)malloc((nspans * REF_STEPS + 1) * 9 * sizeof *frames); \
	qaws_vec3_##PREC out; \
	out.x = 0; out.y = 0; out.z = 0; \
	if (!ts || !frames) { free(ts); free(frames); return out; } \
	if (t < bounds[0]) t = bounds[0]; \
	if (t > bounds[nspans]) t = bounds[nspans]; \
	for (i = 0; i < nspans; i++) \
		if (t <= bounds[i + 1] || i == nspans - 1) { last = i; break; } \
	ts[0] = bounds[0]; \
	for (i = 0; i <= last; i++) \
	{ \
		SCALAR end = i == last ? t : bounds[i + 1]; \
		for (j = 1; j <= REF_STEPS; j++) \
			ts[n++] = bounds[i] + (end - bounds[i]) * (SCALAR)j / (SCALAR)REF_STEPS; \
	} \
	qaws_curve_compute_rotation_minimizing_frames_3d_##PREC(frames, curve, ts, n0, n); \
	out.x = frames[9 * (n - 1) + 3]; \
	out.y = frames[9 * (n - 1) + 4]; \
	out.z = frames[9 * (n - 1) + 5]; \
	free(ts); \
	free(frames); \
	return out; \
}

DEFINE_REF_NORMAL(f64, qaws_f64)
DEFINE_REF_NORMAL(f32, qaws_f32)

/* the starting direction the field picks when no initial normal is given (the pipe's own) */
#define DEFINE_DEFAULT_INITIAL(PREC, SCALAR) \
static qaws_vec3_##PREC default_initial_##PREC(qaws_curve_##PREC const* curve) \
{ \
	qaws_range_##PREC r = qaws_curve_get_parameter_range_##PREC(curve); \
	qaws_eval_result_3d_##PREC e; \
	qaws_vec3_##PREC T, up, B, N; \
	double l; \
	memset(&e, 0, sizeof e); \
	qaws_curve_evaluate_3d_##PREC(&e, curve, r.min_value, QAWS_EVAL_FLAG_D1); \
	l = sqrt((double)e.d1.x * e.d1.x + (double)e.d1.y * e.d1.y + (double)e.d1.z * e.d1.z); \
	T.x = (SCALAR)(e.d1.x / l); T.y = (SCALAR)(e.d1.y / l); T.z = (SCALAR)(e.d1.z / l); \
	if (fabs((double)T.x) < 0.9) { up.x = 1; up.y = 0; up.z = 0; } \
	else { up.x = 0; up.y = 1; up.z = 0; } \
	B.x = T.y * up.z - T.z * up.y; B.y = T.z * up.x - T.x * up.z; B.z = T.x * up.y - T.y * up.x; \
	l = sqrt((double)B.x * B.x + (double)B.y * B.y + (double)B.z * B.z); \
	B.x = (SCALAR)(B.x / l); B.y = (SCALAR)(B.y / l); B.z = (SCALAR)(B.z / l); \
	N.x = B.y * T.z - B.z * T.y; N.y = B.z * T.x - B.x * T.z; N.z = B.x * T.y - B.y * T.x; \
	l = sqrt((double)N.x * N.x + (double)N.y * N.y + (double)N.z * N.z); \
	N.x = (SCALAR)(N.x / l); N.y = (SCALAR)(N.y / l); N.z = (SCALAR)(N.z / l); \
	return N; \
}

DEFINE_DEFAULT_INITIAL(f64, qaws_f64)
DEFINE_DEFAULT_INITIAL(f32, qaws_f32)

/* the surface's cross-section normal at (u, 0): (S(u,0) - C(t)) normalized */
#define DEFINE_SECTION_NORMAL(PREC, SCALAR) \
static qaws_vec3_##PREC section_normal_##PREC(qaws_surface_##PREC const* s, qaws_curve_##PREC const* path, SCALAR u) \
{ \
	qaws_surface_eval_result_##PREC r; \
	qaws_eval_result_3d_##PREC c; \
	qaws_range_##PREC pr = qaws_curve_get_parameter_range_##PREC(path); \
	qaws_vec3_##PREC n; \
	double l; \
	memset(&r, 0, sizeof r); \
	memset(&c, 0, sizeof c); \
	qaws_surface_evaluate_##PREC(&r, s, u, 0, QAWS_SURFACE_EVAL_POSITION); \
	qaws_curve_evaluate_3d_##PREC(&c, path, pr.min_value + u * (pr.max_value - pr.min_value), QAWS_EVAL_FLAG_POSITION); \
	n.x = r.position.x - c.position.x; \
	n.y = r.position.y - c.position.y; \
	n.z = r.position.z - c.position.z; \
	l = sqrt((double)n.x * n.x + (double)n.y * n.y + (double)n.z * n.z); \
	n.x = (SCALAR)(n.x / l); n.y = (SCALAR)(n.y / l); n.z = (SCALAR)(n.z / l); \
	return n; \
}

DEFINE_SECTION_NORMAL(f64, qaws_f64)
DEFINE_SECTION_NORMAL(f32, qaws_f32)

static qaws_vec3 t3_to_vec3(qaws_vec3_f32 a)
{
	qaws_vec3 r;
	r.x = (qaws_f64)a.x;
	r.y = (qaws_f64)a.y;
	r.z = (qaws_f64)a.z;
	return r;
}

/* the u samples: a general sweep plus the interiors of the narrow spans */
static qaws_f64 const US[] = {
	0.02, 0.1, 0.25, 0.4, 0.499, 0.4999, 0.499985, 0.499995,
	0.500005, 0.500015, 0.5001, 0.501, 0.55, 0.7, 0.9, 1.0
};
#define NUS (sizeof(US) / sizeof(US[0]))

/* ------------------------------------------------------------------ */
/*  span_transport                                                     */
/* ------------------------------------------------------------------ */

/* the narrow-span pipe: the adaptive field tracks the reference at every tolerance, the fixed table
   (tolerance 0) jumps the turn */
static int case_narrow_span_pipe(void)
{
	qaws_curve* path = make_narrow_f64();
	qaws_surface* pipe = NULL;
	qaws_surface_pipe_desc pd;
	qaws_vec3 n0;
	double err, tols[3] = { 1e-3, 1e-5, 1e-7 };
	unsigned int i;
	int ti;
	TASK_CHECK(path != NULL);
	n0 = default_initial_f64(path);
	memset(&pd, 0, sizeof pd);
	pd.path = path;
	pd.radius_x = 1;
	pd.radius_y = 1;
	TASK_CHECK(qaws_surface_create_pipe(&pipe, &pd) == QAWS_STATUS_OK);

	/* the default (1e-5) adaptive field */
	err = 0;
	for (i = 0; i < NUS; i++)
	{
		qaws_vec3 ns = section_normal_f64(pipe, path, (qaws_f64)US[i]);
		qaws_vec3 nr = ref_normal_f64(path, NARROW_BOUNDS, 6, &n0, (qaws_f64)US[i]);
		double a = t3_angle(ns, nr);
		if (a > err) err = a;
	}
	TASK_CHECK(err <= 1e-5 + F64_SLACK);

	/* rebuilding at each tolerance drops the error to the target */
	for (ti = 0; ti < 3; ti++)
	{
		TASK_CHECK(qaws_surface_pipe_set_rmf(pipe, NULL, (qaws_f64)tols[ti]) == QAWS_STATUS_OK);
		err = 0;
		for (i = 0; i < NUS; i++)
		{
			qaws_vec3 ns = section_normal_f64(pipe, path, (qaws_f64)US[i]);
			qaws_vec3 nr = ref_normal_f64(path, NARROW_BOUNDS, 6, &n0, (qaws_f64)US[i]);
			double a = t3_angle(ns, nr);
			if (a > err) err = a;
		}
		TASK_CHECK(err <= tols[ti] + F64_SLACK);
	}

	/* tolerance 0: the fixed 256-sample table is back, and with it the defect the field fixed */
	TASK_CHECK(qaws_surface_pipe_set_rmf(pipe, NULL, 0) == QAWS_STATUS_OK);
	{
		qaws_vec3 ns = section_normal_f64(pipe, path, 1);
		qaws_vec3 nr = ref_normal_f64(path, NARROW_BOUNDS, 6, &n0, 1);
		TASK_CHECK(t3_angle(ns, nr) > 1e-2);
	}

	/* and re-enabling rebuilds the field */
	TASK_CHECK(qaws_surface_pipe_set_rmf(pipe, NULL, 1e-5) == QAWS_STATUS_OK);
	err = 0;
	for (i = 0; i < NUS; i++)
	{
		qaws_vec3 ns = section_normal_f64(pipe, path, (qaws_f64)US[i]);
		qaws_vec3 nr = ref_normal_f64(path, NARROW_BOUNDS, 6, &n0, (qaws_f64)US[i]);
		double a = t3_angle(ns, nr);
		if (a > err) err = a;
	}
	TASK_CHECK(err <= 1e-5 + F64_SLACK);

	qaws_surface_destroy(pipe);
	qaws_curve_destroy(path);
	return 0;
}

/* inflections and straight pieces: the field is continuous where the Frenet frame flips, and constant
   along a straight line; an explicit initial normal is projected on the start tangent's normal plane */
static int case_inflection_and_straight(void)
{
	static qaws_f64 const one_span[2] = { 0, 1 };
	qaws_curve* scurve = make_scurve_f64();
	qaws_curve* line = make_line_f64();
	qaws_curve* prof = make_profile_line();
	qaws_surface* sweep = NULL;
	qaws_surface_swept_desc sd;
	qaws_vec3 n0, init;
	qaws_surface_eval_result ra, rb;
	double jump, err;
	unsigned int i;
	TASK_CHECK(scurve != NULL && line != NULL && prof != NULL);
	memset(&sd, 0, sizeof sd);
	sd.path = scurve;
	sd.profile = prof;
	TASK_CHECK(qaws_surface_create_swept(&sweep, &sd) == QAWS_STATUS_OK);

	/* the Frenet frame flips at the inflection: a jump of ~2 in the section */
	memset(&ra, 0, sizeof ra);
	memset(&rb, 0, sizeof rb);
	TASK_CHECK(qaws_surface_evaluate(&ra, sweep, 0.5 - 1e-6, 0.2, QAWS_SURFACE_EVAL_POSITION) == QAWS_STATUS_OK);
	TASK_CHECK(qaws_surface_evaluate(&rb, sweep, 0.5 + 1e-6, 0.2, QAWS_SURFACE_EVAL_POSITION) == QAWS_STATUS_OK);
	{
		qaws_vec3 d;
		d.x = ra.position.x - rb.position.x;
		d.y = ra.position.y - rb.position.y;
		d.z = ra.position.z - rb.position.z;
		jump = t3_len(d);
	}
	TASK_CHECK(jump > 1.9);

	/* an explicit initial normal, not perpendicular to the start tangent: projected on the normal plane */
	init.x = 0.3f; init.y = 0.5f; init.z = 0.8f;
	TASK_CHECK(qaws_surface_swept_set_rmf(sweep, &init, 1e-6) == QAWS_STATUS_OK);
	memset(&ra, 0, sizeof ra);
	memset(&rb, 0, sizeof rb);
	TASK_CHECK(qaws_surface_evaluate(&ra, sweep, 0.5 - 1e-6, 0.2, QAWS_SURFACE_EVAL_POSITION) == QAWS_STATUS_OK);
	TASK_CHECK(qaws_surface_evaluate(&rb, sweep, 0.5 + 1e-6, 0.2, QAWS_SURFACE_EVAL_POSITION) == QAWS_STATUS_OK);
	{
		qaws_vec3 d;
		d.x = ra.position.x - rb.position.x;
		d.y = ra.position.y - rb.position.y;
		d.z = ra.position.z - rb.position.z;
		jump = t3_len(d);
	}
	TASK_CHECK(jump <= 1e-4);

	/* the field tracks the reference (started from the same projected normal) through the inflections */
	err = 0;
	for (i = 0; i < NUS; i++)
	{
		qaws_vec3 ns = section_normal_f64(sweep, scurve, (qaws_f64)US[i]);
		qaws_vec3 nr = ref_normal_f64(scurve, one_span, 1, &init, (qaws_f64)US[i]);
		double a = t3_angle(ns, nr);
		if (a > err) err = a;
	}
	TASK_CHECK(err <= 1e-6 + F64_SLACK);
	qaws_surface_destroy(sweep);

	/* a straight line: one frame all along, matching the reference */
	sd.path = line;
	TASK_CHECK(qaws_surface_create_swept(&sweep, &sd) == QAWS_STATUS_OK);
	n0 = default_initial_f64(line);
	TASK_CHECK(qaws_surface_swept_set_rmf(sweep, NULL, 1e-6) == QAWS_STATUS_OK);
	{
		qaws_vec3 na = section_normal_f64(sweep, line, 0.1f);
		qaws_vec3 nb = section_normal_f64(sweep, line, 0.9f);
		TASK_CHECK(t3_angle(na, nb) <= F64_SLACK);
	}
	err = 0;
	for (i = 0; i < NUS; i++)
	{
		qaws_vec3 ns = section_normal_f64(sweep, line, (qaws_f64)US[i]);
		qaws_vec3 nr = ref_normal_f64(line, one_span, 1, &n0, (qaws_f64)US[i]);
		double a = t3_angle(ns, nr);
		if (a > err) err = a;
	}
	TASK_CHECK(err <= 1e-6 + F64_SLACK);
	qaws_surface_destroy(sweep);

	qaws_curve_destroy(prof);
	qaws_curve_destroy(line);
	qaws_curve_destroy(scurve);
	return 0;
}

/* the narrow shape as a positive-weight NURBS on [0, 100]: the field and the chain scale hold on a
   non-unit parameter domain */
static int case_nonunit_domain_nurbs(void)
{
	static qaws_f64 const NURBS_BOUNDS[7] = { 0, 49.998, 49.999, 50, 50.001, 50.002, 100 };
	qaws_curve* path = make_narrow_nurbs_f64();
	qaws_surface* pipe = NULL;
	qaws_surface_pipe_desc pd;
	qaws_vec3 n0;
	double err;
	unsigned int i;
	TASK_CHECK(path != NULL);
	n0 = default_initial_f64(path);
	memset(&pd, 0, sizeof pd);
	pd.path = path;
	pd.radius_x = 1;
	pd.radius_y = 1;
	TASK_CHECK(qaws_surface_create_pipe(&pipe, &pd) == QAWS_STATUS_OK);
	err = 0;
	for (i = 0; i < NUS; i++)
	{
		qaws_vec3 ns = section_normal_f64(pipe, path, (qaws_f64)US[i]);
		qaws_vec3 nr = ref_normal_f64(path, NURBS_BOUNDS, 6, &n0, (qaws_f64)(US[i] * 100));
		double a = t3_angle(ns, nr);
		if (a > err) err = a;
	}
	TASK_CHECK(err <= 1e-5 + F64_SLACK);

	/* the position itself: S(u,0) = C(t) + N_ref, the chain scale preserved */
	err = 0;
	for (i = 0; i < NUS; i++)
	{
		qaws_f64 t = US[i] * 100;
		qaws_vec3 nr = ref_normal_f64(path, NURBS_BOUNDS, 6, &n0, t);
		qaws_surface_eval_result r;
		qaws_eval_result_3d c;
		qaws_vec3 d;
		memset(&r, 0, sizeof r);
		memset(&c, 0, sizeof c);
		TASK_CHECK(qaws_surface_evaluate(&r, pipe, (qaws_f64)US[i], 0, QAWS_SURFACE_EVAL_POSITION) == QAWS_STATUS_OK);
		TASK_CHECK(qaws_curve_evaluate_3d(&c, path, t, QAWS_EVAL_FLAG_POSITION) == QAWS_STATUS_OK);
		d.x = r.position.x - (c.position.x + nr.x);
		d.y = r.position.y - (c.position.y + nr.y);
		d.z = r.position.z - (c.position.z + nr.z);
		if (t3_len(d) > err) err = t3_len(d);
	}
	TASK_CHECK(err <= 1e-5 + F64_SLACK);

	qaws_surface_destroy(pipe);
	qaws_curve_destroy(path);
	return 0;
}

/* ------------------------------------------------------------------ */
/*  surface_differentials                                              */
/* ------------------------------------------------------------------ */

static qaws_vec3 diff_pos(qaws_surface const* s, double u, double v)
{
	qaws_surface_eval_result r;
	memset(&r, 0, sizeof r);
	qaws_surface_evaluate(&r, s, (qaws_f64)u, (qaws_f64)v, QAWS_SURFACE_EVAL_POSITION);
	return r.position;
}

/* the largest differences of du, duv, duu from Richardson-extrapolated differences of the positions
   (dv for duv) over a grid of (u, v), relative to 1 + |value| */
static int diff_check(qaws_surface const* s, double* e_du, double* e_duv, double* e_duu)
{
	unsigned int i, j;
	*e_du = *e_duv = *e_duu = 0;
	for (i = 0; i < 12; i++)
		for (j = 0; j < 7; j++)
		{
			double u = (i + 0.5) / 12, v = 0.141 * j + 0.03, h = 1e-3, q[3], m[3];
			qaws_surface_eval_result r;
			qaws_vec3 a, b, c, dd, a2, b2, va, vb, va2, vb2;
			unsigned int k;
			memset(&r, 0, sizeof r);
			TASK_CHECK(qaws_surface_evaluate(&r, s, (qaws_f64)u, (qaws_f64)v,
				QAWS_SURFACE_EVAL_POSITION | QAWS_SURFACE_EVAL_DU | QAWS_SURFACE_EVAL_DUU
				| QAWS_SURFACE_EVAL_DUV | QAWS_SURFACE_EVAL_DV) == QAWS_STATUS_OK);
			a = diff_pos(s, u + h, v); b = diff_pos(s, u - h, v);
			a2 = diff_pos(s, u + h / 2, v); b2 = diff_pos(s, u - h / 2, v);
			c = r.position;
			q[0] = (4 * (a2.x - b2.x) / h - (a.x - b.x) / (2 * h)) / 3;
			q[1] = (4 * (a2.y - b2.y) / h - (a.y - b.y) / (2 * h)) / 3;
			q[2] = (4 * (a2.z - b2.z) / h - (a.z - b.z) / (2 * h)) / 3;
			{
				double d = (fabs(r.du.x - q[0]) + fabs(r.du.y - q[1]) + fabs(r.du.z - q[2]))
					/ (1 + fabs(q[0]) + fabs(q[1]) + fabs(q[2]));
				if (d > *e_du) *e_du = d;
			}
			for (k = 0; k < 3; k++)
			{
				double pa = k == 0 ? a.x : k == 1 ? a.y : a.z, pb = k == 0 ? b.x : k == 1 ? b.y : b.z, pc = k == 0 ? c.x : k == 1 ? c.y : c.z;
				double pa2 = k == 0 ? a2.x : k == 1 ? a2.y : a2.z, pb2 = k == 0 ? b2.x : k == 1 ? b2.y : b2.z;
				m[k] = (4 * (pa2 - 2 * pc + pb2) / (h * h / 4) - (pa - 2 * pc + pb) / (h * h)) / 3;
			}
			{
				double d = (fabs(r.duu.x - m[0]) + fabs(r.duu.y - m[1]) + fabs(r.duu.z - m[2]))
					/ (1 + fabs(m[0]) + fabs(m[1]) + fabs(m[2]));
				if (d > *e_duu) *e_duu = d;
			}
			{
				qaws_surface_eval_result r2;
				memset(&r2, 0, sizeof r2);
				qaws_surface_evaluate(&r2, s, (qaws_f64)(u + h), (qaws_f64)v, QAWS_SURFACE_EVAL_DV); va = r2.dv;
				memset(&r2, 0, sizeof r2);
				qaws_surface_evaluate(&r2, s, (qaws_f64)(u - h), (qaws_f64)v, QAWS_SURFACE_EVAL_DV); vb = r2.dv;
				memset(&r2, 0, sizeof r2);
				qaws_surface_evaluate(&r2, s, (qaws_f64)(u + h / 2), (qaws_f64)v, QAWS_SURFACE_EVAL_DV); va2 = r2.dv;
				memset(&r2, 0, sizeof r2);
				qaws_surface_evaluate(&r2, s, (qaws_f64)(u - h / 2), (qaws_f64)v, QAWS_SURFACE_EVAL_DV); vb2 = r2.dv;
			}
			dd.x = (qaws_f64)((4 * (va2.x - vb2.x) / h - (va.x - vb.x) / (2 * h)) / 3);
			dd.y = (qaws_f64)((4 * (va2.y - vb2.y) / h - (va.y - vb.y) / (2 * h)) / 3);
			dd.z = (qaws_f64)((4 * (va2.z - vb2.z) / h - (va.z - vb.z) / (2 * h)) / 3);
			{
				double d = (fabs(r.duv.x - dd.x) + fabs(r.duv.y - dd.y) + fabs(r.duv.z - dd.z))
					/ (1 + fabs(dd.x) + fabs(dd.y) + fabs(dd.z));
				if (d > *e_duv) *e_duv = d;
			}
		}
	return 0;
}

/* no jump across the cache's intervals: position and du at u -/+ eps over a dense scan */
static int diff_continuity(qaws_surface const* s, double* pos_jump, double* du_jump)
{
	unsigned int i;
	*pos_jump = *du_jump = 0;
	for (i = 1; i < 2000; i++)
	{
		double u = i / 2000.0;
		qaws_surface_eval_result ra, rb;
		qaws_vec3 d;
		double dp, dd;
		memset(&ra, 0, sizeof ra);
		memset(&rb, 0, sizeof rb);
		TASK_CHECK(qaws_surface_evaluate(&ra, s, (qaws_f64)(u - 1e-9), 0.3, QAWS_SURFACE_EVAL_POSITION | QAWS_SURFACE_EVAL_DU) == QAWS_STATUS_OK);
		TASK_CHECK(qaws_surface_evaluate(&rb, s, (qaws_f64)(u + 1e-9), 0.3, QAWS_SURFACE_EVAL_POSITION | QAWS_SURFACE_EVAL_DU) == QAWS_STATUS_OK);
		d.x = ra.position.x - rb.position.x; d.y = ra.position.y - rb.position.y; d.z = ra.position.z - rb.position.z;
		dp = t3_len(d);
		d.x = ra.du.x - rb.du.x; d.y = ra.du.y - rb.du.y; d.z = ra.du.z - rb.du.z;
		dd = t3_len(d);
		if (dp > *pos_jump) *pos_jump = dp;
		if (dd > *du_jump) *du_jump = dd;
	}
	return 0;
}

/* the normal is the normalized du x dv of the same field */
static int diff_normal(qaws_surface const* s, double u, double v, double* unit_err, double* dot_du, double* dot_dv)
{
	qaws_surface_eval_result r;
	memset(&r, 0, sizeof r);
	TASK_CHECK(qaws_surface_evaluate(&r, s, (qaws_f64)u, (qaws_f64)v, QAWS_SURFACE_EVAL_NORMAL | QAWS_SURFACE_EVAL_DU | QAWS_SURFACE_EVAL_DV) == QAWS_STATUS_OK);
	*unit_err = fabs(t3_len(r.normal) - 1);
	*dot_du = fabs(t3_dot(r.normal, r.du));
	*dot_dv = fabs(t3_dot(r.normal, r.dv));
	return 0;
}

static int case_swept_rmf_derivatives(void)
{
	qaws_curve* path = make_twisted_f64();
	qaws_curve* prof = make_profile_bspline();
	qaws_surface* s = NULL;
	qaws_surface_swept_desc sd;
	double e_du, e_duv, e_duu, pos_jump, du_jump, un, ddu, ddv;
	TASK_CHECK(path != NULL && prof != NULL);
	memset(&sd, 0, sizeof sd);
	sd.path = path;
	sd.profile = prof;
	TASK_CHECK(qaws_surface_create_swept(&s, &sd) == QAWS_STATUS_OK);
	TASK_CHECK(qaws_surface_swept_set_rmf(s, NULL, 1e-7) == QAWS_STATUS_OK);
	TASK_CHECK(diff_check(s, &e_du, &e_duv, &e_duu) == 0);
	TASK_CHECK(e_du <= 1e-8);
	TASK_CHECK(e_duv <= 1e-7);
	TASK_CHECK(e_duu <= 1e-5);
	TASK_CHECK(diff_continuity(s, &pos_jump, &du_jump) == 0);
	TASK_CHECK(pos_jump <= 1e-7);
	TASK_CHECK(du_jump <= 1e-5);
	TASK_CHECK(diff_normal(s, 0.41, 0.77, &un, &ddu, &ddv) == 0);
	TASK_CHECK(un <= 1e-12);
	TASK_CHECK(ddu <= 1e-9);
	TASK_CHECK(ddv <= 1e-9);
	qaws_surface_destroy(s);
	qaws_curve_destroy(prof);
	qaws_curve_destroy(path);
	return 0;
}

static int case_pipe_rmf_derivatives(void)
{
	qaws_curve* path = make_twisted_f64();
	qaws_surface* s = NULL;
	qaws_surface_pipe_desc pd;
	double e_du, e_duv, e_duu, pos_jump, du_jump, un, ddu, ddv, radius;
	unsigned int i;
	TASK_CHECK(path != NULL);
	memset(&pd, 0, sizeof pd);
	pd.path = path;
	pd.radius_x = 0.35;
	TASK_CHECK(qaws_surface_create_pipe(&s, &pd) == QAWS_STATUS_OK);
	TASK_CHECK(qaws_surface_pipe_set_rmf(s, NULL, 1e-7) == QAWS_STATUS_OK);
	TASK_CHECK(diff_check(s, &e_du, &e_duv, &e_duu) == 0);
	TASK_CHECK(e_du <= 1e-8);
	TASK_CHECK(e_duv <= 1e-7);
	TASK_CHECK(e_duu <= 1e-5);
	TASK_CHECK(diff_continuity(s, &pos_jump, &du_jump) == 0);
	TASK_CHECK(pos_jump <= 1e-7);
	TASK_CHECK(du_jump <= 1e-5);
	TASK_CHECK(diff_normal(s, 0.41, 0.77, &un, &ddu, &ddv) == 0);
	TASK_CHECK(un <= 1e-12);
	TASK_CHECK(ddu <= 1e-9);
	TASK_CHECK(ddv <= 1e-9);
	/* the cross-section sits at the radius: an orthonormal frame perpendicular to the tangent */
	radius = 0;
	for (i = 0; i < 200; i++)
	{
		double u = (i + 0.5) / 200, v = 0.37 * i - floor(0.37 * i);
		qaws_surface_eval_result r;
		qaws_eval_result_3d c;
		qaws_range pr = qaws_curve_get_parameter_range(path);
		qaws_vec3 d;
		double rad;
		memset(&r, 0, sizeof r);
		memset(&c, 0, sizeof c);
		TASK_CHECK(qaws_surface_evaluate(&r, s, (qaws_f64)u, (qaws_f64)v, QAWS_SURFACE_EVAL_POSITION) == QAWS_STATUS_OK);
		TASK_CHECK(qaws_curve_evaluate_3d(&c, path, pr.min_value + (qaws_f64)u * (pr.max_value - pr.min_value), QAWS_EVAL_FLAG_POSITION) == QAWS_STATUS_OK);
		d.x = r.position.x - c.position.x;
		d.y = r.position.y - c.position.y;
		d.z = r.position.z - c.position.z;
		rad = fabs(t3_len(d) - 0.35);
		if (rad > radius) radius = rad;
	}
	TASK_CHECK(radius <= 1e-12);
	qaws_surface_destroy(s);
	qaws_curve_destroy(path);
	return 0;
}

/* ------------------------------------------------------------------ */
/*  mode_allocator                                                     */
/* ------------------------------------------------------------------ */

typedef struct alloc_count
{
	long live;
} alloc_count;

static void* count_alloc(unsigned long size, void* user_data)
{
	alloc_count* c = (alloc_count*)user_data;
	c->live++;
	return malloc(size);
}

static void count_dealloc(void* ptr, void* user_data)
{
	alloc_count* c = (alloc_count*)user_data;
	if (ptr)
		c->live--;
	free(ptr);
}

/* the cache is allocated from and released to the surface's own allocator, across enable, rebuild and
   disable, for both backends */
static int case_allocator_lifecycle(void)
{
	qaws_curve* path = make_twisted_f64();
	qaws_curve* prof = make_profile_line();
	alloc_count ctx;
	qaws_allocator al;
	qaws_surface* s = NULL;
	qaws_surface_swept_desc sd;
	qaws_surface_pipe_desc pd;
	int k;
	TASK_CHECK(path != NULL && prof != NULL);
	memset(&al, 0, sizeof al);
	al.alloc = count_alloc;
	al.dealloc = count_dealloc;
	al.user_data = &ctx;

	/* swept: 2 blocks (surface, impl); +1 for the field while it is enabled */
	memset(&sd, 0, sizeof sd);
	sd.path = path;
	sd.profile = prof;
	ctx.live = 0;
	TASK_CHECK(qaws_surface_create_swept_ex(&s, &sd, &al) == QAWS_STATUS_OK);
	TASK_CHECK(ctx.live == 2);
	for (k = 0; k < 3; k++)
	{
		TASK_CHECK(qaws_surface_swept_set_rmf(s, NULL, 1e-5) == QAWS_STATUS_OK);
		TASK_CHECK(ctx.live == 3);
		TASK_CHECK(qaws_surface_swept_set_rmf(s, NULL, 1e-6) == QAWS_STATUS_OK);
		TASK_CHECK(ctx.live == 3);
		TASK_CHECK(qaws_surface_swept_set_rmf(s, NULL, 0) == QAWS_STATUS_OK);
		TASK_CHECK(ctx.live == 2);
	}
	qaws_surface_destroy(s);
	TASK_CHECK(ctx.live == 0);

	/* pipe: the field is the default, so 3 blocks from creation; tolerance 0 drops to 2 */
	memset(&pd, 0, sizeof pd);
	pd.path = path;
	pd.radius_x = 0.35f;
	ctx.live = 0;
	TASK_CHECK(qaws_surface_create_pipe_ex(&s, &pd, &al) == QAWS_STATUS_OK);
	TASK_CHECK(ctx.live == 3);
	for (k = 0; k < 3; k++)
	{
		TASK_CHECK(qaws_surface_pipe_set_rmf(s, NULL, 0) == QAWS_STATUS_OK);
		TASK_CHECK(ctx.live == 2);
		TASK_CHECK(qaws_surface_pipe_set_rmf(s, NULL, 1e-4) == QAWS_STATUS_OK);
		TASK_CHECK(ctx.live == 3);
	}
	qaws_surface_destroy(s);
	TASK_CHECK(ctx.live == 0);

	qaws_curve_destroy(prof);
	qaws_curve_destroy(path);
	return 0;
}

/* the surface's identity and its borrowed curves survive enable / rebuild / disable; failures keep the
   current mode; a zero-speed path refuses and keeps it */
static int case_mode_switching_identity(void)
{
	static qaws_f64 const EVAL_US[5] = { 0.13, 0.37, 0.5, 0.71, 0.99 };
	qaws_curve* path = make_scurve_f64();
	qaws_curve* prof = make_profile_line();
	qaws_curve* cusp = make_cusp_f64();
	qaws_surface* s = NULL;
	qaws_surface* p = NULL;
	qaws_surface_swept_desc sd;
	qaws_surface_pipe_desc pd;
	qaws_surface_eval_result before[5], after[5];
	qaws_vec3 bad_n, nan_n, par_n, good_n;
	unsigned int i, j;
	TASK_CHECK(path != NULL && prof != NULL && cusp != NULL);
	memset(&sd, 0, sizeof sd);
	sd.path = path;
	sd.profile = prof;
	TASK_CHECK(qaws_surface_create_swept(&s, &sd) == QAWS_STATUS_OK);

	/* the Frenet-mode results, before any RMF */
	for (i = 0; i < 5; i++)
	{
		memset(&before[i], 0, sizeof before[i]);
		TASK_CHECK(qaws_surface_evaluate(&before[i], s, EVAL_US[i], 0.31,
			QAWS_SURFACE_EVAL_POSITION | QAWS_SURFACE_EVAL_DU | QAWS_SURFACE_EVAL_DV | QAWS_SURFACE_EVAL_NORMAL) == QAWS_STATUS_OK);
	}

	/* enable, rebuild, disable: the pointer never moves, and the Frenet behavior returns exactly */
	TASK_CHECK(qaws_surface_swept_set_rmf(s, NULL, 1e-5) == QAWS_STATUS_OK);
	TASK_CHECK(qaws_surface_swept_set_rmf(s, NULL, 1e-6) == QAWS_STATUS_OK);
	TASK_CHECK(qaws_surface_swept_set_rmf(s, NULL, 0) == QAWS_STATUS_OK);
	for (i = 0; i < 5; i++)
	{
		memset(&after[i], 0, sizeof after[i]);
		TASK_CHECK(qaws_surface_evaluate(&after[i], s, EVAL_US[i], 0.31,
			QAWS_SURFACE_EVAL_POSITION | QAWS_SURFACE_EVAL_DU | QAWS_SURFACE_EVAL_DV | QAWS_SURFACE_EVAL_NORMAL) == QAWS_STATUS_OK);
	}
	for (i = 0; i < 5; i++)
	{
		TASK_CHECK(before[i].position.x == after[i].position.x && before[i].position.y == after[i].position.y
			&& before[i].position.z == after[i].position.z);
		TASK_CHECK(before[i].du.x == after[i].du.x && before[i].du.y == after[i].du.y && before[i].du.z == after[i].du.z);
		TASK_CHECK(before[i].dv.x == after[i].dv.x && before[i].dv.y == after[i].dv.y && before[i].dv.z == after[i].dv.z);
		TASK_CHECK(before[i].normal.x == after[i].normal.x && before[i].normal.y == after[i].normal.y
			&& before[i].normal.z == after[i].normal.z);
	}

	/* failures keep the current (RMF) mode and its results */
	TASK_CHECK(qaws_surface_swept_set_rmf(s, NULL, 1e-5) == QAWS_STATUS_OK);
	for (i = 0; i < 5; i++)
	{
		memset(&before[i], 0, sizeof before[i]);
		TASK_CHECK(qaws_surface_evaluate(&before[i], s, EVAL_US[i], 0.31, QAWS_SURFACE_EVAL_POSITION) == QAWS_STATUS_OK);
	}
	bad_n.x = 0; bad_n.y = 0; bad_n.z = 0;                       /* zero */
	nan_n.x = (qaws_f64)NAN; nan_n.y = 0; nan_n.z = 0;          /* NaN */
	par_n.x = 1; par_n.y = 0; par_n.z = 0;                      /* along the start tangent */
	good_n.x = 0.3f; good_n.y = 0.5f; good_n.z = 0.8f;
	{
		qaws_eval_result_3d e;
		qaws_range pr = qaws_curve_get_parameter_range(path);
		double l;
		memset(&e, 0, sizeof e);
		TASK_CHECK(qaws_curve_evaluate_3d(&e, path, pr.min_value, QAWS_EVAL_FLAG_D1) == QAWS_STATUS_OK);
		l = t3_len(e.d1);
		par_n.x = e.d1.x / l; par_n.y = e.d1.y / l; par_n.z = e.d1.z / l;
	}
	TASK_CHECK(qaws_surface_swept_set_rmf(s, NULL, (qaws_f64)NAN) != QAWS_STATUS_OK);
	TASK_CHECK(qaws_surface_swept_set_rmf(s, NULL, -1e-5) != QAWS_STATUS_OK);
	TASK_CHECK(qaws_surface_swept_set_rmf(s, NULL, 1e-8) != QAWS_STATUS_OK);
	TASK_CHECK(qaws_surface_swept_set_rmf(s, NULL, 1e-2) != QAWS_STATUS_OK);
	TASK_CHECK(qaws_surface_swept_set_rmf(s, &bad_n, 1e-5) != QAWS_STATUS_OK);
	TASK_CHECK(qaws_surface_swept_set_rmf(s, &nan_n, 1e-5) != QAWS_STATUS_OK);
	TASK_CHECK(qaws_surface_swept_set_rmf(s, &par_n, 1e-5) != QAWS_STATUS_OK);
	for (i = 0; i < 5; i++)
	{
		memset(&after[i], 0, sizeof after[i]);
		TASK_CHECK(qaws_surface_evaluate(&after[i], s, EVAL_US[i], 0.31, QAWS_SURFACE_EVAL_POSITION) == QAWS_STATUS_OK);
	}
	for (i = 0; i < 5; i++)
		TASK_CHECK(before[i].position.x == after[i].position.x && before[i].position.y == after[i].position.y
			&& before[i].position.z == after[i].position.z);

	/* a usable normal (its projection on the start tangent's normal plane) is accepted */
	TASK_CHECK(qaws_surface_swept_set_rmf(s, &good_n, 1e-5) == QAWS_STATUS_OK);
	TASK_CHECK(qaws_surface_swept_set_rmf(s, NULL, 0) == QAWS_STATUS_OK);

	/* a zero-speed path: the pipe falls back to the table at creation, refuses the field, keeps working */
	memset(&pd, 0, sizeof pd);
	pd.path = cusp;
	pd.radius_x = 0.2f;
	TASK_CHECK(qaws_surface_create_pipe(&p, &pd) == QAWS_STATUS_OK);
	TASK_CHECK(qaws_surface_pipe_set_rmf(p, NULL, 1e-5) == QAWS_STATUS_DEGENERATE_CURVE);
	{
		qaws_surface_eval_result r;
		memset(&r, 0, sizeof r);
		TASK_CHECK(qaws_surface_evaluate(&r, p, 0.4, 0.6, QAWS_SURFACE_EVAL_POSITION) == QAWS_STATUS_OK);
	}
	TASK_CHECK(qaws_surface_pipe_set_rmf(p, NULL, 0) == QAWS_STATUS_OK);
	qaws_surface_destroy(p);

	/* the swept refuses the field on the same path, and stays usable */
	{
		qaws_curve* prof2 = make_profile_line();
		qaws_surface* s2 = NULL;
		TASK_CHECK(prof2 != NULL);
		sd.profile = prof2;
		sd.path = cusp;
		TASK_CHECK(qaws_surface_create_swept(&s2, &sd) == QAWS_STATUS_OK);
		TASK_CHECK(qaws_surface_swept_set_rmf(s2, NULL, 1e-5) == QAWS_STATUS_DEGENERATE_CURVE);
		TASK_CHECK(qaws_surface_swept_set_rmf(s2, NULL, 0) == QAWS_STATUS_OK);
		qaws_surface_destroy(s2);
		qaws_curve_destroy(prof2);
	}

	qaws_surface_destroy(s);
	qaws_curve_destroy(cusp);
	qaws_curve_destroy(prof);
	qaws_curve_destroy(path);
	return 0;
}

/* ------------------------------------------------------------------ */
/*  precision_batch                                                    */
/* ------------------------------------------------------------------ */

/* both precisions meet the tolerance on the narrow-span pipe, against each precision's own
   independently sampled reference */
static int case_precision_f32_f64(void)
{
	static qaws_f32 const NARROW_BOUNDS_F32[7] = { 0, 0.49998f, 0.49999f, 0.5f, 0.50001f, 0.50002f, 1 };
	double tols[3] = { 1e-3, 1e-5, 1e-7 };
	unsigned int i;
	int ti;
	double err;

	/* f64 */
	{
		qaws_curve* path = make_narrow_f64();
		qaws_surface* pipe = NULL;
		qaws_surface_pipe_desc pd;
		qaws_vec3 n0;
		TASK_CHECK(path != NULL);
		n0 = default_initial_f64(path);
		memset(&pd, 0, sizeof pd);
		pd.path = path;
		pd.radius_x = 1;
		pd.radius_y = 1;
		TASK_CHECK(qaws_surface_create_pipe(&pipe, &pd) == QAWS_STATUS_OK);
		for (ti = 0; ti < 3; ti++)
		{
			TASK_CHECK(qaws_surface_pipe_set_rmf(pipe, NULL, (qaws_f64)tols[ti]) == QAWS_STATUS_OK);
			err = 0;
			for (i = 0; i < NUS; i++)
			{
				qaws_vec3 ns = section_normal_f64(pipe, path, (qaws_f64)US[i]);
				qaws_vec3 nr = ref_normal_f64(path, NARROW_BOUNDS, 6, &n0, (qaws_f64)US[i]);
				double a = t3_angle(ns, nr);
				if (a > err) err = a;
			}
			TASK_CHECK(err <= tols[ti] + F64_SLACK);
		}
		qaws_surface_destroy(pipe);
		qaws_curve_destroy(path);
	}

	/* f32 */
	{
		qaws_curve_f32* path = make_narrow_f32();
		qaws_surface_f32* pipe = NULL;
		qaws_surface_pipe_desc_f32 pd;
		qaws_vec3_f32 n0;
		TASK_CHECK(path != NULL);
		n0 = default_initial_f32(path);
		memset(&pd, 0, sizeof pd);
		pd.path = path;
		pd.radius_x = 1;
		pd.radius_y = 1;
		TASK_CHECK(qaws_surface_create_pipe_f32(&pipe, &pd) == QAWS_STATUS_OK);
		for (ti = 0; ti < 3; ti++)
		{
			TASK_CHECK(qaws_surface_pipe_set_rmf_f32(pipe, NULL, (qaws_f32)tols[ti]) == QAWS_STATUS_OK);
			err = 0;
			for (i = 0; i < NUS; i++)
			{
				qaws_vec3 ns = t3_to_vec3(section_normal_f32(pipe, path, (qaws_f32)US[i]));
				qaws_vec3 nr = t3_to_vec3(ref_normal_f32(path, NARROW_BOUNDS_F32, 6, &n0, (qaws_f32)US[i]));
				double a = t3_angle(ns, nr);
				if (a > err) err = a;
			}
			TASK_CHECK(err <= tols[ti] + F32_SLACK);
		}
		qaws_surface_destroy_f32(pipe);
		qaws_curve_destroy_f32(path);
	}
	return 0;
}

/* batch and scalar queries in any order agree, bitwise */
static int case_batch_permutation(void)
{
	enum { NQ = 97 };
	qaws_f64 us[NQ], vs[NQ];
	qaws_surface_eval_result one[NQ], batched[NQ];
	unsigned int i, state;
	qaws_curve* path = make_twisted_f64();
	qaws_curve* prof = make_profile_bspline();
	qaws_surface* pipe = NULL;
	qaws_surface* sweep = NULL;
	qaws_surface_pipe_desc pd;
	qaws_surface_swept_desc sd;
	unsigned int flags = QAWS_SURFACE_EVAL_POSITION | QAWS_SURFACE_EVAL_DU | QAWS_SURFACE_EVAL_DV | QAWS_SURFACE_EVAL_NORMAL;
	TASK_CHECK(path != NULL && prof != NULL);
	memset(&pd, 0, sizeof pd);
	pd.path = path;
	pd.radius_x = 0.35f;
	TASK_CHECK(qaws_surface_create_pipe(&pipe, &pd) == QAWS_STATUS_OK);
	memset(&sd, 0, sizeof sd);
	sd.path = path;
	sd.profile = prof;
	TASK_CHECK(qaws_surface_create_swept(&sweep, &sd) == QAWS_STATUS_OK);
	TASK_CHECK(qaws_surface_swept_set_rmf(sweep, NULL, 1e-6) == QAWS_STATUS_OK);

	/* a pseudo-random scatter of (u, v) */
	state = 12345;
	for (i = 0; i < NQ; i++)
	{
		state = state * 1664525u + 1013904223u;
		us[i] = (qaws_f64)((state >> 8) & 0xFFFF) / 65535.0;
		state = state * 1664525u + 1013904223u;
		vs[i] = (qaws_f64)((state >> 8) & 0xFFFF) / 65535.0;
	}

	/* pipe, f64: scalar in order, batch, scalar shuffled */
	TASK_CHECK(qaws_surface_evaluate_batch(batched, pipe, us, vs, NQ, flags) == QAWS_STATUS_OK);
	for (i = 0; i < NQ; i++)
	{
		memset(&one[i], 0, sizeof one[i]);
		TASK_CHECK(qaws_surface_evaluate(&one[i], pipe, us[i], vs[i], flags) == QAWS_STATUS_OK);
	}
	for (i = 0; i < NQ; i++)
	{
		TASK_CHECK(one[i].position.x == batched[i].position.x && one[i].position.y == batched[i].position.y
			&& one[i].position.z == batched[i].position.z);
		TASK_CHECK(one[i].du.x == batched[i].du.x && one[i].du.y == batched[i].du.y && one[i].du.z == batched[i].du.z);
		TASK_CHECK(one[i].normal.x == batched[i].normal.x && one[i].normal.y == batched[i].normal.y
			&& one[i].normal.z == batched[i].normal.z);
	}
	state = 999;
	for (i = 0; i < NQ; i++)
	{
		unsigned int j;
		qaws_surface_eval_result r;
		state = state * 1664525u + 1013904223u;
		j = (state >> 8) % NQ;
		memset(&r, 0, sizeof r);
		TASK_CHECK(qaws_surface_evaluate(&r, pipe, us[j], vs[j], flags) == QAWS_STATUS_OK);
		TASK_CHECK(r.position.x == batched[j].position.x && r.position.y == batched[j].position.y
			&& r.position.z == batched[j].position.z);
		TASK_CHECK(r.du.x == batched[j].du.x && r.du.y == batched[j].du.y && r.du.z == batched[j].du.z);
	}

	/* swept with the field on: batch agrees with scalar too */
	TASK_CHECK(qaws_surface_evaluate_batch(batched, sweep, us, vs, NQ, flags) == QAWS_STATUS_OK);
	for (i = 0; i < NQ; i++)
	{
		memset(&one[i], 0, sizeof one[i]);
		TASK_CHECK(qaws_surface_evaluate(&one[i], sweep, us[i], vs[i], flags) == QAWS_STATUS_OK);
	}
	for (i = 0; i < NQ; i++)
	{
		TASK_CHECK(one[i].position.x == batched[i].position.x && one[i].position.y == batched[i].position.y
			&& one[i].position.z == batched[i].position.z);
		TASK_CHECK(one[i].du.x == batched[i].du.x && one[i].du.y == batched[i].du.y && one[i].du.z == batched[i].du.z);
	}

	/* pipe, f32: batch agrees with scalar */
	{
		qaws_curve_f32* path32 = NULL;
		qaws_surface_f32* pipe32 = NULL;
		qaws_bspline_desc_f32 d32;
		qaws_surface_pipe_desc_f32 pd32;
		qaws_vec3_f32 p[9];
		qaws_f32 us32[NQ], vs32[NQ];
		qaws_surface_eval_result_f32 one32[NQ], batched32[NQ];
		for (i = 0; i < 9; i++)
		{
			double a = 0.8 * i;
			p[i].x = (qaws_f32)(2 * cos(a) + 0.3 * sin(2.1 * a));
			p[i].y = (qaws_f32)(2 * sin(a));
			p[i].z = (qaws_f32)(0.6 * i + 0.4 * cos(1.7 * a));
		}
		memset(&d32, 0, sizeof d32);
		d32.dimension = QAWS_DIMENSION_3D;
		d32.degree = 3;
		d32.control_points = p;
		d32.control_point_count = 9;
		TASK_CHECK(qaws_curve_create_bspline_f32(&path32, &d32) == QAWS_STATUS_OK);
		memset(&pd32, 0, sizeof pd32);
		pd32.path = path32;
		pd32.radius_x = 0.35f;
		TASK_CHECK(qaws_surface_create_pipe_f32(&pipe32, &pd32) == QAWS_STATUS_OK);
		for (i = 0; i < NQ; i++)
		{
			us32[i] = (qaws_f32)us[i];
			vs32[i] = (qaws_f32)vs[i];
		}
		TASK_CHECK(qaws_surface_evaluate_batch_f32(batched32, pipe32, us32, vs32, NQ, flags) == QAWS_STATUS_OK);
		for (i = 0; i < NQ; i++)
		{
			memset(&one32[i], 0, sizeof one32[i]);
			TASK_CHECK(qaws_surface_evaluate_f32(&one32[i], pipe32, us32[i], vs32[i], flags) == QAWS_STATUS_OK);
		}
		for (i = 0; i < NQ; i++)
		{
			TASK_CHECK(one32[i].position.x == batched32[i].position.x && one32[i].position.y == batched32[i].position.y
				&& one32[i].position.z == batched32[i].position.z);
			TASK_CHECK(one32[i].du.x == batched32[i].du.x && one32[i].du.y == batched32[i].du.y
				&& one32[i].du.z == batched32[i].du.z);
		}
		qaws_surface_destroy_f32(pipe32);
		qaws_curve_destroy_f32(path32);
	}

	qaws_surface_destroy(sweep);
	qaws_surface_destroy(pipe);
	qaws_curve_destroy(prof);
	qaws_curve_destroy(path);
	return 0;
}

/* ------------------------------------------------------------------ */
/*  registration                                                       */
/* ------------------------------------------------------------------ */

const struct task_case task_cases[] = {
	{ "span_transport", "narrow_span_pipe", case_narrow_span_pipe },
	{ "span_transport", "inflection_and_straight", case_inflection_and_straight },
	{ "span_transport", "nonunit_domain_nurbs", case_nonunit_domain_nurbs },
	{ "surface_differentials", "swept_rmf_derivatives", case_swept_rmf_derivatives },
	{ "surface_differentials", "pipe_rmf_derivatives", case_pipe_rmf_derivatives },
	{ "mode_allocator", "allocator_lifecycle", case_allocator_lifecycle },
	{ "mode_allocator", "mode_switching_identity", case_mode_switching_identity },
	{ "precision_batch", "precision_f32_f64", case_precision_f32_f64 },
	{ "precision_batch", "batch_permutation", case_batch_permutation }
};

const size_t task_case_count = sizeof(task_cases) / sizeof(task_cases[0]);
