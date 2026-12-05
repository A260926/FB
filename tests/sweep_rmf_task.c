/*
 * tests/sweep_rmf_task.c - task regression for the adaptive per-span Bishop
 * (rotation-minimizing) frame field in src/qaws/qaws_sweep_rmf.c.
 *
 * Registered with task_support/driver.c through task_cases / task_case_count and
 * TASK_CHECK (task_support/check.h). The four groups required by the task:
 *
 *   span_transport       - direction against an independent per-span dense RMF
 *                          reference (the public qaws_curve_..._frames_3d utility,
 *                          not the new cache), narrow compressed spans, a
 *                          non-unit original parameter domain, inflection
 *                          continuity and mode re-switching;
 *   surface_differentials - position/du/dv/duu/duv/normal all from one field,
 *                          derivatives checked against independent position
 *                          differences (Richardson), knot-crossing continuity;
 *   mode_allocator       - repeated enable/rebuild/disable on one handle,
 *                          identity/borrowed relations unchanged, every cache
 *                          block through the surface creator's allocator and
 *                          balanced on destroy, failed switches keep the mode;
 *   precision_batch      - f64 and f32 symbols via qaws_both.h, scalar/batch
 *                          queries in arbitrary permutation agree.
 *
 * The direction reference is built separately from the new cache; the derivative
 * references are recomputed from surface positions by finite differences.
 */

#include "../task_support/check.h"
#include "qaws_both.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

/* ================================================================== */
/*  Small double vector helpers (the test's own reference arithmetic)  */
/* ================================================================== */

typedef struct t_v3
{
	double x, y, z;
} t_v3;

static t_v3 t_v3sub(t_v3 a, t_v3 b) { return (t_v3){ a.x - b.x, a.y - b.y, a.z - b.z }; }
static t_v3 t_v3add(t_v3 a, t_v3 b) { return (t_v3){ a.x + b.x, a.y + b.y, a.z + b.z }; }
static t_v3 t_v3scale(t_v3 a, double s) { return (t_v3){ a.x * s, a.y * s, a.z * s }; }
static double t_v3dot(t_v3 a, t_v3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
static double t_v3len(t_v3 a) { return sqrt(t_v3dot(a, a)); }
static t_v3 t_v3norm(t_v3 a)
{
	double l = t_v3len(a);
	return l > 0.0 ? t_v3scale(a, 1.0 / l) : a;
}

/* Chord angle between directions: 2*asin(|a-b|/2) after normalization, which
   stays well conditioned for the ~1e-8 rad numerical floor (unlike acos(dot)). */
static double t_chord_angle(qaws_vec3 a, qaws_vec3 b)
{
	t_v3 va = t_v3norm((t_v3){ (double)a.x, (double)a.y, (double)a.z });
	t_v3 vb = t_v3norm((t_v3){ (double)b.x, (double)b.y, (double)b.z });
	double ch = t_v3len(t_v3sub(va, vb)) / 2.0;
	if (ch > 1.0) ch = 1.0;
	return 2.0 * asin(ch);
}

/* Chord angle between f32 directions (widened to double for the metric). */
static double t_chord_angle_f32(qaws_f32 ax, qaws_f32 ay, qaws_f32 az,
	qaws_f32 bx, qaws_f32 by, qaws_f32 bz)
{
	t_v3 va = t_v3norm((t_v3){ (double)ax, (double)ay, (double)az });
	t_v3 vb = t_v3norm((t_v3){ (double)bx, (double)by, (double)bz });
	double ch = t_v3len(t_v3sub(va, vb)) / 2.0;
	if (ch > 1.0) ch = 1.0;
	return 2.0 * asin(ch);
}

static double t_vec_rel1(qaws_vec3 got, qaws_vec3 ref)
{
	double d = fabs((double)got.x - (double)ref.x) + fabs((double)got.y - (double)ref.y)
		+ fabs((double)got.z - (double)ref.z);
	double m = fabs((double)ref.x) + fabs((double)ref.y) + fabs((double)ref.z) + 1.0;
	return d / m;
}

static double t_vec_max_abs(qaws_vec3 a, qaws_vec3 b)
{
	double d = 0.0;
	d = fmax(d, fabs((double)a.x - (double)b.x));
	d = fmax(d, fabs((double)a.y - (double)b.y));
	d = fmax(d, fabs((double)a.z - (double)b.z));
	return d;
}

/* ================================================================== */
/*  Curve / surface construction (f64, the test TU's unsuffixed names) */
/* ================================================================== */

/* The task's compressed-turn guide: 9 control points, degree 3, a knot cluster
   around the middle with four 1e-5-wide spans carrying a large spatial turn.
   dom scales the original parameter domain (1.0 -> [0,1], 10.0 -> [0,10]). */
static qaws_curve* t_make_narrow(double dom)
{
	qaws_vec3 cp[9] = {
		{ -2.0, 0.0, 0.0 }, { -1.0, 0.0, 0.0 }, { -0.3, 0.2, 0.1 },
		{ 0.0, 1.0, 0.0 }, { 1.0, 1.0, 1.0 }, { 1.0, -1.0, 1.0 },
		{ 0.0, -1.0, 0.0 }, { 0.3, -0.2, -0.1 }, { 2.0, 0.0, 0.0 }
	};
	double kv[13] = { 0, 0, 0, 0, 0.49998, 0.49999, 0.5, 0.50001, 0.50002, 1, 1, 1, 1 };
	qaws_scalar k[13];
	qaws_bspline_desc bd;
	unsigned int i;
	for (i = 0; i < 13; i++) k[i] = (qaws_scalar)(kv[i] * dom);
	memset(&bd, 0, sizeof(bd));
	bd.dimension = QAWS_DIMENSION_3D;
	bd.degree = 3;
	bd.control_points = cp;
	bd.control_point_count = 9;
	bd.knots = k;
	bd.knot_count = 13;
	{
		qaws_curve* c = NULL;
		if (qaws_curve_create_bspline(&c, &bd) != QAWS_STATUS_OK) return NULL;
		return c;
	}
}

/* the S-shaped cubic Bezier with a curvature zero crossing near u = 0.5 (the
   baseline's Frenet jump guide) */
static qaws_curve* t_make_inflect(void)
{
	qaws_vec3 c[4] = {
		{ 0.0, -0.125, 0.0 }, { 1.0 / 3.0, 0.125, 0.0 },
		{ 2.0 / 3.0, -0.125, 0.0 }, { 1.0, 0.125, 0.0 }
	};
	qaws_bezier_desc d = { QAWS_DIMENSION_3D, 3, c, 4 };
	qaws_curve* p = NULL;
	if (qaws_curve_create_bezier(&p, &d) != QAWS_STATUS_OK) return NULL;
	return p;
}

/* a smooth twisted 3D B-spline (test 152's twisted path), uniform knots */
static qaws_curve* t_make_twisted(void)
{
	qaws_vec3 p[9];
	qaws_bspline_desc d;
	unsigned int i;
	for (i = 0; i < 9; i++)
	{
		double a = 0.8 * (double)i;
		p[i].x = (qaws_scalar)(2.0 * cos(a) + 0.3 * sin(2.1 * a));
		p[i].y = (qaws_scalar)(2.0 * sin(a));
		p[i].z = (qaws_scalar)(0.6 * (double)i + 0.4 * cos(1.7 * a));
	}
	memset(&d, 0, sizeof(d));
	d.dimension = QAWS_DIMENSION_3D;
	d.degree = 3;
	d.control_points = p;
	d.control_point_count = 9;
	qaws_curve* c = NULL;
	if (qaws_curve_create_bspline(&c, &d) != QAWS_STATUS_OK) return NULL;
	return c;
}

/* the baseline's line profile: at v = 0 its point is exactly (1, 0), so the
   swept offset at v = 0 is the frame normal scaled by desc.scale */
static qaws_curve* t_make_line_profile(void)
{
	qaws_vec2 p[2] = { { 1.0, 0.0 }, { 1.0, 0.25 } };
	qaws_bezier_desc d = { QAWS_DIMENSION_2D, 1, p, 2 };
	qaws_curve* c = NULL;
	if (qaws_curve_create_bezier(&c, &d) != QAWS_STATUS_OK) return NULL;
	return c;
}

/* a nontrivial 2D cubic B-spline profile for derivative checks */
static qaws_curve* t_make_blob_profile(void)
{
	qaws_vec2 pp[5] = {
		{ 0.4, 0.0 }, { 0.4, 0.4 }, { -0.4, 0.4 }, { -0.4, -0.4 }, { 0.3, -0.3 }
	};
	qaws_bspline_desc pd;
	qaws_curve* c = NULL;
	memset(&pd, 0, sizeof(pd));
	pd.dimension = QAWS_DIMENSION_2D;
	pd.degree = 3;
	pd.control_points = pp;
	pd.control_point_count = 5;
	if (qaws_curve_create_bspline(&c, &pd) != QAWS_STATUS_OK) return NULL;
	return c;
}

/* positive-weight NURBS version of the narrow guide */
static qaws_curve* t_make_nurbs(double dom)
{
	qaws_vec3 cp[9] = {
		{ -2.0, 0.0, 0.0 }, { -1.0, 0.0, 0.0 }, { -0.3, 0.2, 0.1 },
		{ 0.0, 1.0, 0.0 }, { 1.0, 1.0, 1.0 }, { 1.0, -1.0, 1.0 },
		{ 0.0, -1.0, 0.0 }, { 0.3, -0.2, -0.1 }, { 2.0, 0.0, 0.0 }
	};
	double kv[13] = { 0, 0, 0, 0, 0.49998, 0.49999, 0.5, 0.50001, 0.50002, 1, 1, 1, 1 };
	qaws_scalar k[13];
	qaws_scalar w[9] = { 1.0, 1.0, 1.0, 1.0, 1.2, 0.8, 1.0, 1.0, 1.0 };
	qaws_nurbs_desc nd;
	unsigned int i;
	for (i = 0; i < 13; i++) k[i] = (qaws_scalar)(kv[i] * dom);
	memset(&nd, 0, sizeof(nd));
	nd.dimension = QAWS_DIMENSION_3D;
	nd.degree = 3;
	nd.control_points = cp;
	nd.control_point_count = 9;
	nd.knots = k;
	nd.knot_count = 13;
	nd.weights = w;
	nd.weight_count = 9;
	{
		qaws_curve* c = NULL;
		if (qaws_curve_create_nurbs(&c, &nd) != QAWS_STATUS_OK) return NULL;
		return c;
	}
}

/* known span boundaries of the narrow guides (the distinct knot intervals) */
static const double* t_narrow_bounds(double dom, double* storage)
{
	static const double base[7] = { 0.0, 0.49998, 0.49999, 0.5, 0.50001, 0.50002, 1.0 };
	unsigned int i;
	for (i = 0; i < 7; i++) storage[i] = base[i] * dom;
	return storage;
}

/* ================================================================== */
/*  Independent dense per-span RMF reference (public utility)         */
/* ================================================================== */

typedef struct t_refgrid
{
	unsigned int n;
	double lo, hi;
	qaws_scalar* t;     /* n parameters */
	qaws_scalar* fr;    /* n*9: T, N, B rows from the public RMF utility */
} t_refgrid;

static int t_ref_build(qaws_curve* c, const double* b, unsigned int nb, unsigned int per_span,
	qaws_vec3 init, t_refgrid* g)
{
	unsigned int n = (nb - 1) * per_span + 1;
	unsigned int idx = 1;
	unsigned int s, j;
	memset(g, 0, sizeof(*g));
	g->n = n;
	g->lo = b[0];
	g->hi = b[nb - 1];
	g->t = (qaws_scalar*)malloc((size_t)n * sizeof(qaws_scalar));
	g->fr = (qaws_scalar*)malloc((size_t)n * 9 * sizeof(qaws_scalar));
	if (!g->t || !g->fr) return 1;
	g->t[0] = (qaws_scalar)b[0];
	for (s = 0; s + 1 < nb; s++)
		for (j = 1; j <= per_span; j++)
			g->t[idx++] = (qaws_scalar)(b[s] + (b[s + 1] - b[s]) * (double)j / (double)per_span);
	if (qaws_curve_compute_rotation_minimizing_frames_3d(g->fr, c, g->t, &init, n) != QAWS_STATUS_OK)
		return 2;
	return 0;
}

static void t_ref_free(t_refgrid* g)
{
	free(g->t);
	free(g->fr);
	memset(g, 0, sizeof(*g));
}

/* u in the surface's normalized [0,1] domain for ref parameter i */
static qaws_scalar t_ref_u(t_refgrid const* g, unsigned int i)
{
	return (qaws_scalar)(((double)g->t[i] - g->lo) / (g->hi - g->lo));
}

/* chord angle between a surface section offset S(u, v0) - C(t_i) and the
   reference normal N_i; the section at v0 = 0 of a circular pipe (rx = 1) or
   of the line profile (point (1,0), scale 1) is exactly the frame normal */
static double t_section_vs_ref(qaws_surface* s, qaws_curve* c, t_refgrid const* g, unsigned int i,
	qaws_scalar v0)
{
	qaws_surface_eval_result sr;
	qaws_eval_result_3d cr;
	qaws_vec3 off, nr;
	double t = (double)g->t[i];
	memset(&sr, 0, sizeof(sr));
	memset(&cr, 0, sizeof(cr));
	if (qaws_surface_evaluate(&sr, s, t_ref_u(g, i), v0, QAWS_SURFACE_EVAL_POSITION) != QAWS_STATUS_OK)
		return 1e9;
	if (qaws_curve_evaluate_3d(&cr, c, (qaws_scalar)t, QAWS_EVAL_FLAG_POSITION) != QAWS_STATUS_OK)
		return 1e9;
	off.x = sr.position.x - cr.position.x;
	off.y = sr.position.y - cr.position.y;
	off.z = sr.position.z - cr.position.z;
	nr.x = g->fr[9 * i + 3];
	nr.y = g->fr[9 * i + 4];
	nr.z = g->fr[9 * i + 5];
	return t_chord_angle(off, nr);
}

static double t_ref_max_error(qaws_surface* s, qaws_curve* c, t_refgrid const* g, qaws_scalar v0,
	unsigned int* where)
{
	double w = 0.0;
	unsigned int i;
	if (where) *where = 0;
	for (i = 0; i < g->n; i++)
	{
		double e = t_section_vs_ref(s, c, g, i, v0);
		if (e > w) { w = e; if (where) *where = i; }
	}
	return w;
}

/* the pipe's own start normal from S(0,0) - C(t0) (the baseline's approach) */
static qaws_vec3 t_pipe_start_normal(qaws_surface* pipe, qaws_curve* path, double t0)
{
	qaws_surface_eval_result sr;
	qaws_eval_result_3d cr;
	qaws_vec3 off;
	double l;
	memset(&sr, 0, sizeof(sr));
	memset(&cr, 0, sizeof(cr));
	qaws_surface_evaluate(&sr, pipe, 0.0, 0.0, QAWS_SURFACE_EVAL_POSITION);
	qaws_curve_evaluate_3d(&cr, path, (qaws_scalar)t0, QAWS_EVAL_FLAG_POSITION);
	off.x = sr.position.x - cr.position.x;
	off.y = sr.position.y - cr.position.y;
	off.z = sr.position.z - cr.position.z;
	l = sqrt((double)off.x * off.x + (double)off.y * off.y + (double)off.z * off.z);
	off.x = (qaws_scalar)((double)off.x / l);
	off.y = (qaws_scalar)((double)off.y / l);
	off.z = (qaws_scalar)((double)off.z / l);
	return off;
}

static qaws_vec3 t_tilted_normal(void)
{
	double n[3] = { 0.3, 0.4, 0.8660254037844386 };
	double l = sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
	qaws_vec3 r = { (qaws_scalar)(n[0] / l), (qaws_scalar)(n[1] / l), (qaws_scalar)(n[2] / l) };
	return r;
}

/* The transported frame normal at (u, v = 0) of a radius-1 circular pipe is the
   surface position minus the path position, normalized. */
static qaws_vec3 t_frame_normal_at(qaws_surface* pipe, qaws_curve* path, double u)
{
	qaws_surface_eval_result sr;
	qaws_eval_result_3d cr;
	qaws_vec3 off;
	double l;
	memset(&sr, 0, sizeof(sr));
	memset(&cr, 0, sizeof(cr));
	qaws_surface_evaluate(&sr, pipe, (qaws_scalar)u, 0.0, QAWS_SURFACE_EVAL_POSITION);
	qaws_curve_evaluate_3d(&cr, path, (qaws_scalar)u, QAWS_EVAL_FLAG_POSITION);
	off.x = sr.position.x - cr.position.x;
	off.y = sr.position.y - cr.position.y;
	off.z = sr.position.z - cr.position.z;
	l = sqrt((double)off.x * off.x + (double)off.y * off.y + (double)off.z * off.z);
	off.x = (qaws_scalar)((double)off.x / l);
	off.y = (qaws_scalar)((double)off.y / l);
	off.z = (qaws_scalar)((double)off.z / l);
	return off;
}

/* ================================================================== */
/*  Group 1: span_transport                                            */
/* ================================================================== */

/* Chained scenario: narrow compressed spans on the unit domain (the production
   pipe default at 1e-5, reference started from the pipe's own start direction
   exactly like task_support/baseline.c), then the same guide on a non-unit
   [0,10] parameter domain with an explicit tight RMF target. */
static int case_chain_narrow_domains(void)
{
	double b1[7], b10[7];
	qaws_curve *n1 = t_make_narrow(1.0), *n10 = t_make_narrow(10.0);
	qaws_surface *pipe1 = NULL, *pipe10 = NULL;
	qaws_surface_pipe_desc pd;
	t_refgrid ref1, ref10;
	qaws_vec3 n0, tilt;
	double e1, e10;
	unsigned int where;
	char msg[256];

	TASK_CHECK(n1 && n10);
	t_narrow_bounds(1.0, b1);
	t_narrow_bounds(10.0, b10);

	/* unit domain: the pipe is created with the adaptive 1e-5 default */
	memset(&pd, 0, sizeof(pd));
	pd.path = n1;
	pd.radius_x = 1.0;
	pd.radius_y = 0.6;
	TASK_CHECK(qaws_surface_create_pipe(&pipe1, &pd) == QAWS_STATUS_OK);
	n0 = t_pipe_start_normal(pipe1, n1, b1[0]);
	TASK_CHECK(t_ref_build(n1, b1, 7, 4096, n0, &ref1) == 0);
	e1 = t_ref_max_error(pipe1, n1, &ref1, 0.0, &where);
	snprintf(msg, sizeof msg, "narrow unit-domain default pipe: max chord direction error %.3e at ref %u", e1, where);
	printf("  span_transport %s\n", msg);
	TASK_CHECK(e1 < 2e-8);
	/* the fixed 256-table production path measured 8.85e-2 on this guide */
	TASK_CHECK(e1 < 1e-6);
	t_ref_free(&ref1);
	qaws_surface_destroy(pipe1);

	/* non-unit original parameter domain: chain scale must stay correct and the
	   direction must be the same geometry transport */
	memset(&pd, 0, sizeof(pd));
	pd.path = n10;
	pd.radius_x = 1.0;
	pd.radius_y = 1.0;
	TASK_CHECK(qaws_surface_create_pipe(&pipe10, &pd) == QAWS_STATUS_OK);
	tilt = t_tilted_normal();
	TASK_CHECK(qaws_surface_pipe_set_rmf(pipe10, &tilt, (qaws_scalar)1e-7) == QAWS_STATUS_OK);
	TASK_CHECK(t_ref_build(n10, b10, 7, 4096, tilt, &ref10) == 0);
	e10 = t_ref_max_error(pipe10, n10, &ref10, 0.0, &where);
	snprintf(msg, sizeof msg, "narrow [0,10] domain tight RMF: max chord direction error %.3e at ref %u", e10, where);
	printf("  span_transport %s\n", msg);
	TASK_CHECK(e10 < 2e-8);
	t_ref_free(&ref10);
	qaws_surface_destroy(pipe10);
	qaws_curve_destroy(n1);
	qaws_curve_destroy(n10);
	return 0;
}

/* Inflection guide: the unchanged Frenet swept jumps at the curvature zero;
   enabling the RMF field removes the jump and matches the dense reference;
   switching the field off restores Frenet and switching on restores continuity. */
static int case_inflection_switch(void)
{
	qaws_curve* path = t_make_inflect();
	qaws_curve* prof = t_make_line_profile();
	qaws_surface* sw = NULL;
	qaws_surface_swept_desc sd;
	t_refgrid ref;
	qaws_vec3 tilt;
	qaws_surface_eval_result a, b, r;
	double jump_frenet, jump_rmf, e;
	unsigned int where;
	char msg[256];

	TASK_CHECK(path && prof);
	memset(&sd, 0, sizeof(sd));
	sd.path = path;
	sd.profile = prof;
	sd.scale = 1.0;
	TASK_CHECK(qaws_surface_create_swept(&sw, &sd) == QAWS_STATUS_OK);

	/* the original Frenet behavior is untouched for a non-RMF swept */
	memset(&a, 0, sizeof(a)); memset(&b, 0, sizeof(b));
	TASK_CHECK(qaws_surface_evaluate(&a, sw, (qaws_scalar)(0.5 - 1e-6), 0.2, QAWS_SURFACE_EVAL_POSITION) == QAWS_STATUS_OK);
	TASK_CHECK(qaws_surface_evaluate(&b, sw, (qaws_scalar)(0.5 + 1e-6), 0.2, QAWS_SURFACE_EVAL_POSITION) == QAWS_STATUS_OK);
	jump_frenet = t_v3len(t_v3sub((t_v3){ a.position.x, a.position.y, a.position.z },
		(t_v3){ b.position.x, b.position.y, b.position.z }));
	snprintf(msg, sizeof msg, "Frenet swept inflection position jump %.6f (baseline observed 2.0025)", jump_frenet);
	printf("  span_transport %s\n", msg);
	TASK_CHECK(jump_frenet > 1.9);

	/* enable the adaptive field with a tilted start normal */
	tilt = t_tilted_normal();
	TASK_CHECK(qaws_surface_swept_set_rmf(sw, &tilt, (qaws_scalar)1e-7) == QAWS_STATUS_OK);
	TASK_CHECK(t_ref_build(path, (const double[]){ 0.0, 1.0 }, 2, 4096, tilt, &ref) == 0);
	e = t_ref_max_error(sw, path, &ref, 0.0, &where);
	snprintf(msg, sizeof msg, "RMF swept on inflection: max chord direction error %.3e at ref %u", e, where);
	printf("  span_transport %s\n", msg);
	TASK_CHECK(e < 2e-8);

	memset(&a, 0, sizeof(a)); memset(&b, 0, sizeof(b));
	TASK_CHECK(qaws_surface_evaluate(&a, sw, (qaws_scalar)(0.5 - 1e-7), 0.2, QAWS_SURFACE_EVAL_POSITION) == QAWS_STATUS_OK);
	TASK_CHECK(qaws_surface_evaluate(&b, sw, (qaws_scalar)(0.5 + 1e-7), 0.2, QAWS_SURFACE_EVAL_POSITION) == QAWS_STATUS_OK);
	jump_rmf = t_v3len(t_v3sub((t_v3){ a.position.x, a.position.y, a.position.z },
		(t_v3){ b.position.x, b.position.y, b.position.z }));
	snprintf(msg, sizeof msg, "RMF swept inflection vicinity jump %.3e", jump_rmf);
	printf("  span_transport %s\n", msg);
	TASK_CHECK(jump_rmf < 1e-3);

	/* rebuild at another precision, then disable: the Frenet jump must return */
	TASK_CHECK(qaws_surface_swept_set_rmf(sw, &tilt, (qaws_scalar)1e-5) == QAWS_STATUS_OK);
	TASK_CHECK(qaws_surface_swept_set_rmf(sw, NULL, (qaws_scalar)0.0) == QAWS_STATUS_OK);
	memset(&a, 0, sizeof(a)); memset(&b, 0, sizeof(b));
	TASK_CHECK(qaws_surface_evaluate(&a, sw, (qaws_scalar)(0.5 - 1e-6), 0.2, QAWS_SURFACE_EVAL_POSITION) == QAWS_STATUS_OK);
	TASK_CHECK(qaws_surface_evaluate(&b, sw, (qaws_scalar)(0.5 + 1e-6), 0.2, QAWS_SURFACE_EVAL_POSITION) == QAWS_STATUS_OK);
	jump_frenet = t_v3len(t_v3sub((t_v3){ a.position.x, a.position.y, a.position.z },
		(t_v3){ b.position.x, b.position.y, b.position.z }));
	TASK_CHECK(jump_frenet > 1.9);

	/* re-enable: continuity is back */
	TASK_CHECK(qaws_surface_swept_set_rmf(sw, &tilt, (qaws_scalar)1e-7) == QAWS_STATUS_OK);
	memset(&r, 0, sizeof(r));
	TASK_CHECK(qaws_surface_evaluate(&r, sw, 0.5, 0.3, QAWS_SURFACE_EVAL_POSITION | QAWS_SURFACE_EVAL_NORMAL) == QAWS_STATUS_OK);
	{
		double nl = sqrt((double)r.normal.x * r.normal.x + (double)r.normal.y * r.normal.y + (double)r.normal.z * r.normal.z);
		TASK_CHECK(fabs(nl - 1.0) < 1e-12);
	}

	t_ref_free(&ref);
	qaws_surface_destroy(sw);
	qaws_curve_destroy(prof);
	qaws_curve_destroy(path);
	return 0;
}

/* Bezier, non-uniform B-Spline and positive-weight NURBS all build the field */
static int case_supported_families(void)
{
	qaws_curve *bez, *bspl, *nurbs, *line;
	qaws_curve* prof = t_make_line_profile();
	qaws_surface *s1 = NULL, *s2 = NULL, *s3 = NULL, *sl = NULL;
	qaws_surface_swept_desc sd;
	t_refgrid rg;
	qaws_vec3 tilt = t_tilted_normal();
	double b1[7];
	double e;

	/* a generic 3D cubic Bezier with a spatial turn */
	{
		qaws_vec3 cp[4] = { { 0, 0, 0 }, { 1, 2, 0.5 }, { 3, -1, 2 }, { 4, 1, 1 } };
		qaws_bezier_desc d = { QAWS_DIMENSION_3D, 3, cp, 4 };
		TASK_CHECK(qaws_curve_create_bezier(&bez, &d) == QAWS_STATUS_OK);
	}
	bspl = t_make_narrow(1.0);
	nurbs = t_make_nurbs(1.0);
	{
		qaws_vec3 lp[2] = { { 0, 0, 0 }, { 1, 2, 3 } };
		qaws_bezier_desc d = { QAWS_DIMENSION_3D, 1, lp, 2 };
		TASK_CHECK(qaws_curve_create_bezier(&line, &d) == QAWS_STATUS_OK);
	}
	TASK_CHECK(bez && bspl && nurbs && line && prof);
	t_narrow_bounds(1.0, b1);

	memset(&sd, 0, sizeof(sd));
	sd.profile = prof;
	sd.scale = 1.0;

	sd.path = bez;
	TASK_CHECK(qaws_surface_create_swept(&s1, &sd) == QAWS_STATUS_OK);
	TASK_CHECK(qaws_surface_swept_set_rmf(s1, &tilt, (qaws_scalar)1e-6) == QAWS_STATUS_OK);
	TASK_CHECK(t_ref_build(bez, (const double[]){ 0, 1 }, 2, 2048, tilt, &rg) == 0);
	e = t_ref_max_error(s1, bez, &rg, 0.0, NULL);
	printf("  span_transport cubic Bezier RMF max chord err %.3e\n", e);
	TASK_CHECK(e < 2e-8);
	t_ref_free(&rg);
	qaws_surface_destroy(s1);

	sd.path = bspl;
	TASK_CHECK(qaws_surface_create_swept(&s2, &sd) == QAWS_STATUS_OK);
	TASK_CHECK(qaws_surface_swept_set_rmf(s2, &tilt, (qaws_scalar)1e-6) == QAWS_STATUS_OK);
	TASK_CHECK(t_ref_build(bspl, b1, 7, 2048, tilt, &rg) == 0);
	e = t_ref_max_error(s2, bspl, &rg, 0.0, NULL);
	printf("  span_transport non-uniform B-Spline RMF max chord err %.3e\n", e);
	TASK_CHECK(e < 2e-8);
	t_ref_free(&rg);
	qaws_surface_destroy(s2);

	sd.path = nurbs;
	TASK_CHECK(qaws_surface_create_swept(&s3, &sd) == QAWS_STATUS_OK);
	TASK_CHECK(qaws_surface_swept_set_rmf(s3, &tilt, (qaws_scalar)1e-6) == QAWS_STATUS_OK);
	TASK_CHECK(t_ref_build(nurbs, b1, 7, 2048, tilt, &rg) == 0);
	e = t_ref_max_error(s3, nurbs, &rg, 0.0, NULL);
	printf("  span_transport positive-weight NURBS RMF max chord err %.3e\n", e);
	TASK_CHECK(e < 2e-8);
	t_ref_free(&rg);
	qaws_surface_destroy(s3);

	/* straight guide: NULL start normal (tangent-only choice) keeps one frame */
	memset(&sd, 0, sizeof(sd));
	sd.path = line;
	sd.profile = prof;
	sd.scale = 1.0;
	TASK_CHECK(qaws_surface_create_swept(&sl, &sd) == QAWS_STATUS_OK);
	TASK_CHECK(qaws_surface_swept_set_rmf(sl, NULL, (qaws_scalar)1e-6) == QAWS_STATUS_OK);
	TASK_CHECK(t_ref_build(line, (const double[]){ 0, 1 }, 2, 256, (qaws_vec3){ 0, 0, 0 }, &rg) == 0);
	/* the reference with a zero init falls back to its own tangent choice, which
	   matches the field's NULL fallback; compare only orthonormality/constancy */
	{
		unsigned int i;
		double worst = 0.0;
		qaws_surface_eval_result r;
		for (i = 0; i <= 64; i++)
		{
			double u = (double)i / 64.0;
			memset(&r, 0, sizeof(r));
			TASK_CHECK(qaws_surface_evaluate(&r, sl, (qaws_scalar)u, 0.0,
				QAWS_SURFACE_EVAL_POSITION | QAWS_SURFACE_EVAL_DU | QAWS_SURFACE_EVAL_DV | QAWS_SURFACE_EVAL_NORMAL) == QAWS_STATUS_OK);
			{
				double nl = sqrt((double)r.normal.x * r.normal.x + (double)r.normal.y * r.normal.y + (double)r.normal.z * r.normal.z);
				double tu = (double)r.normal.x * r.du.x + (double)r.normal.y * r.du.y + (double)r.normal.z * r.du.z;
				worst = fmax(worst, fabs(nl - 1.0));
				worst = fmax(worst, fabs(tu) / (1.0 + sqrt((double)r.du.x * r.du.x + (double)r.du.y * r.du.y + (double)r.du.z * r.du.z)));
			}
		}
		printf("  span_transport straight guide frame orthonormal worst %.3e\n", worst);
		TASK_CHECK(worst < 1e-10);
	}
	t_ref_free(&rg);
	qaws_surface_destroy(sl);
	qaws_curve_destroy(prof);
	qaws_curve_destroy(bez);
	qaws_curve_destroy(bspl);
	qaws_curve_destroy(nurbs);
	qaws_curve_destroy(line);
	return 0;
}

/* ================================================================== */
/*  Group 2: surface_differentials                                     */
/* ================================================================== */

static qaws_vec3 t_pos_at(qaws_surface* s, double u, double v)
{
	qaws_surface_eval_result r;
	memset(&r, 0, sizeof(r));
	qaws_surface_evaluate(&r, s, (qaws_scalar)u, (qaws_scalar)v, QAWS_SURFACE_EVAL_POSITION);
	return r.position;
}

static qaws_vec3 t_dv_at(qaws_surface* s, double u, double v)
{
	qaws_surface_eval_result r;
	memset(&r, 0, sizeof(r));
	qaws_surface_evaluate(&r, s, (qaws_scalar)u, (qaws_scalar)v, QAWS_SURFACE_EVAL_DV);
	return r.dv;
}

/* Richardson-extrapolated first derivative of position w.r.t. u */
static qaws_vec3 t_rich_du(qaws_surface* s, double u, double v, double h)
{
	qaws_vec3 ap = t_pos_at(s, u + h, v), am = t_pos_at(s, u - h, v);
	qaws_vec3 a2 = t_pos_at(s, u + h / 2, v), b2 = t_pos_at(s, u - h / 2, v);
	t_v3 d_half = t_v3scale(t_v3sub((t_v3){ a2.x, a2.y, a2.z }, (t_v3){ b2.x, b2.y, b2.z }), 1.0 / h);
	t_v3 d_full = t_v3scale(t_v3sub((t_v3){ ap.x, ap.y, ap.z }, (t_v3){ am.x, am.y, am.z }), 1.0 / (2.0 * h));
	t_v3 r = t_v3scale(t_v3sub(t_v3scale(d_half, 4.0), d_full), 1.0 / 3.0);
	return (qaws_vec3){ (qaws_scalar)r.x, (qaws_scalar)r.y, (qaws_scalar)r.z };
}

static qaws_vec3 t_rich_dv(qaws_surface* s, double u, double v, double h)
{
	qaws_vec3 ap = t_pos_at(s, u, v + h), am = t_pos_at(s, u, v - h);
	qaws_vec3 a2 = t_pos_at(s, u, v + h / 2), b2 = t_pos_at(s, u, v - h / 2);
	t_v3 d_half = t_v3scale(t_v3sub((t_v3){ a2.x, a2.y, a2.z }, (t_v3){ b2.x, b2.y, b2.z }), 1.0 / h);
	t_v3 d_full = t_v3scale(t_v3sub((t_v3){ ap.x, ap.y, ap.z }, (t_v3){ am.x, am.y, am.z }), 1.0 / (2.0 * h));
	t_v3 r = t_v3scale(t_v3sub(t_v3scale(d_half, 4.0), d_full), 1.0 / 3.0);
	return (qaws_vec3){ (qaws_scalar)r.x, (qaws_scalar)r.y, (qaws_scalar)r.z };
}

/* Richardson second derivative of position w.r.t. u */
static qaws_vec3 t_rich_duu(qaws_surface* s, double u, double v, double h)
{
	qaws_vec3 ap = t_pos_at(s, u + h, v), am = t_pos_at(s, u - h, v), pc = t_pos_at(s, u, v);
	qaws_vec3 a2 = t_pos_at(s, u + h / 2, v), b2 = t_pos_at(s, u - h / 2, v);
	t_v3 m[3];
	int k;
	for (k = 0; k < 3; k++)
	{
		double pa = k == 0 ? ap.x : k == 1 ? ap.y : ap.z;
		double pb = k == 0 ? am.x : k == 1 ? am.y : am.z;
		double pcc = k == 0 ? pc.x : k == 1 ? pc.y : pc.z;
		double pa2 = k == 0 ? a2.x : k == 1 ? a2.y : a2.z;
		double pb2 = k == 0 ? b2.x : k == 1 ? b2.y : b2.z;
		double fine = (pa2 - 2.0 * pcc + pb2) / (h * h / 4.0);
		double coarse = (pa - 2.0 * pcc + pb) / (h * h);
		double mval = (4.0 * fine - coarse) / 3.0;
		if (k == 0) m[0] = (t_v3){ mval, 0, 0 };
		if (k == 1) m[1] = (t_v3){ 0, mval, 0 };
		if (k == 2) m[2] = (t_v3){ 0, 0, mval };
	}
	return (qaws_vec3){ (qaws_scalar)(m[0].x + m[1].x + m[2].x),
		(qaws_scalar)(m[0].y + m[1].y + m[2].y),
		(qaws_scalar)(m[0].z + m[1].z + m[2].z) };
}

/* mixed derivative d2S/du/dv from Richardson differences of dv w.r.t. u */
static qaws_vec3 t_rich_duv(qaws_surface* s, double u, double v, double h)
{
	qaws_vec3 ap = t_dv_at(s, u + h, v), am = t_dv_at(s, u - h, v);
	qaws_vec3 a2 = t_dv_at(s, u + h / 2, v), b2 = t_dv_at(s, u - h / 2, v);
	t_v3 d_half = t_v3scale(t_v3sub((t_v3){ a2.x, a2.y, a2.z }, (t_v3){ b2.x, b2.y, b2.z }), 1.0 / h);
	t_v3 d_full = t_v3scale(t_v3sub((t_v3){ ap.x, ap.y, ap.z }, (t_v3){ am.x, am.y, am.z }), 1.0 / (2.0 * h));
	t_v3 r = t_v3scale(t_v3sub(t_v3scale(d_half, 4.0), d_full), 1.0 / 3.0);
	return (qaws_vec3){ (qaws_scalar)r.x, (qaws_scalar)r.y, (qaws_scalar)r.z };
}

/* Grid comparison of every analytic differential against independent position
   differences; returns 0 when all evaluations ran (assertions inside use
   TASK_CHECK and return 1 on failure). */
static int t_diff_grid(qaws_surface* s, const char* tag, double* e_du, double* e_dv, double* e_duv, double* e_duu)
{
	/* mid-span grid (the twisted uniform spline has normalized knots at k/6;
	   points here sit at quarter/mid positions well away from every knot, so
	   the Richardson differences see the smooth span interior; knot crossings
	   are checked separately with tiny symmetric steps) */
	static const double us[] = { 0.125, 0.2917, 0.4583, 0.5417, 0.7083, 0.875 };
	static const double vs[] = { 0.15, 0.4, 0.65, 0.85 };
	double h = 1e-3;
	unsigned int iu, iv;
	*e_du = *e_dv = *e_duv = *e_duu = 0.0;
	for (iu = 0; iu < sizeof(us) / sizeof(us[0]); iu++)
		for (iv = 0; iv < sizeof(vs) / sizeof(vs[0]); iv++)
		{
			double u = us[iu], v = vs[iv];
			qaws_surface_eval_result r;
			qaws_vec3 du_r, dv_r, duv_r, duu_r;
			memset(&r, 0, sizeof(r));
			if (qaws_surface_evaluate(&r, s, (qaws_scalar)u, (qaws_scalar)v,
				QAWS_SURFACE_EVAL_POSITION | QAWS_SURFACE_EVAL_DU | QAWS_SURFACE_EVAL_DV
				| QAWS_SURFACE_EVAL_DUU | QAWS_SURFACE_EVAL_DUV | QAWS_SURFACE_EVAL_NORMAL) != QAWS_STATUS_OK)
			{
				TASK_CHECK(0);
			}
			du_r = t_rich_du(s, u, v, h);
			dv_r = t_rich_dv(s, u, v, h);
			duv_r = t_rich_duv(s, u, v, h);
			duu_r = t_rich_duu(s, u, v, h);
			*e_du = fmax(*e_du, t_vec_rel1(r.du, du_r));
			*e_dv = fmax(*e_dv, t_vec_rel1(r.dv, dv_r));
			*e_duv = fmax(*e_duv, t_vec_rel1(r.duv, duv_r));
			*e_duu = fmax(*e_duu, t_vec_rel1(r.duu, duu_r));
			/* the normal is the final cross product of the same du/dv */
			{
				double nl = sqrt((double)r.normal.x * r.normal.x + (double)r.normal.y * r.normal.y + (double)r.normal.z * r.normal.z);
				double tu = fabs((double)r.normal.x * r.du.x + (double)r.normal.y * r.du.y + (double)r.normal.z * r.du.z);
				double tv = fabs((double)r.normal.x * r.dv.x + (double)r.normal.y * r.dv.y + (double)r.normal.z * r.dv.z);
				double du_l = sqrt((double)r.du.x * r.du.x + (double)r.du.y * r.du.y + (double)r.du.z * r.du.z);
				double dv_l = sqrt((double)r.dv.x * r.dv.x + (double)r.dv.y * r.dv.y + (double)r.dv.z * r.dv.z);
				TASK_CHECK(fabs(nl - 1.0) < 1e-10);
				TASK_CHECK(tu <= 1e-9 * (du_l + 1.0));
				TASK_CHECK(tv <= 1e-9 * (dv_l + 1.0));
			}
		}
	printf("  surface_differentials %s: rel err du=%.2e dv=%.2e duv=%.2e duu=%.2e\n", tag, *e_du, *e_dv, *e_duv, *e_duu);
	return 0;
}

static int case_swept_differentials(void)
{
	qaws_curve* path = t_make_twisted();
	qaws_curve* prof = t_make_blob_profile();
	qaws_surface* sw = NULL;
	qaws_surface_swept_desc sd;
	qaws_vec3 tilt = t_tilted_normal();
	double e_du, e_dv, e_duv, e_duu;
	TASK_CHECK(path && prof);
	memset(&sd, 0, sizeof(sd));
	sd.path = path;
	sd.profile = prof;
	sd.scale = 1.0;
	TASK_CHECK(qaws_surface_create_swept(&sw, &sd) == QAWS_STATUS_OK);
	TASK_CHECK(qaws_surface_swept_set_rmf(sw, &tilt, (qaws_scalar)1e-6) == QAWS_STATUS_OK);
	TASK_CHECK(t_diff_grid(sw, "RMF swept (twisted path, B-spline profile)", &e_du, &e_dv, &e_duv, &e_duu) == 0);
	TASK_CHECK(e_du < 1e-6);
	TASK_CHECK(e_dv < 1e-9);
	TASK_CHECK(e_duv < 1e-6);
	TASK_CHECK(e_duu < 1e-2);
	qaws_surface_destroy(sw);
	qaws_curve_destroy(prof);
	qaws_curve_destroy(path);
	return 0;
}

static int case_pipe_differentials_continuity(void)
{
	qaws_curve* path = t_make_twisted();
	qaws_surface* pipe = NULL;
	qaws_surface_pipe_desc pd;
	qaws_vec3 tilt = t_tilted_normal();
	double e_du, e_dv, e_duv, e_duu;
	TASK_CHECK(path);
	memset(&pd, 0, sizeof(pd));
	pd.path = path;
	pd.radius_x = 0.35;
	pd.radius_y = 0.5;
	TASK_CHECK(qaws_surface_create_pipe(&pipe, &pd) == QAWS_STATUS_OK);
	TASK_CHECK(qaws_surface_pipe_set_rmf(pipe, &tilt, (qaws_scalar)1e-6) == QAWS_STATUS_OK);
	TASK_CHECK(t_diff_grid(pipe, "RMF elliptical pipe (twisted path)", &e_du, &e_dv, &e_duv, &e_duu) == 0);
	TASK_CHECK(e_du < 1e-6);
	TASK_CHECK(e_dv < 1e-9);
	TASK_CHECK(e_duv < 1e-6);
	TASK_CHECK(e_duu < 1e-2);

	/* derivative continuity across the uniform knot boundaries of this smooth
	   guide (normalized knots at k/6): tiny symmetric steps must not reveal a
	   cache interval jump (thresholds only reject an O(1) discontinuity) */
	{
		static const double ku[7] = { 0.0, 1.0 / 6.0, 2.0 / 6.0, 3.0 / 6.0, 4.0 / 6.0, 5.0 / 6.0, 1.0 };
		unsigned int k;
		double worst_du_jump = 0.0, worst_n_jump = 0.0;
		for (k = 1; k < 6; k++)
		{
			double u = ku[k], h = 1e-7;
			qaws_surface_eval_result rm, rp;
			memset(&rm, 0, sizeof(rm)); memset(&rp, 0, sizeof(rp));
			TASK_CHECK(qaws_surface_evaluate(&rm, pipe, (qaws_scalar)(u - h), 0.3,
				QAWS_SURFACE_EVAL_DU | QAWS_SURFACE_EVAL_NORMAL) == QAWS_STATUS_OK);
			TASK_CHECK(qaws_surface_evaluate(&rp, pipe, (qaws_scalar)(u + h), 0.3,
				QAWS_SURFACE_EVAL_DU | QAWS_SURFACE_EVAL_NORMAL) == QAWS_STATUS_OK);
			worst_du_jump = fmax(worst_du_jump,
				t_vec_max_abs(rm.du, rp.du) / (1.0 + sqrt((double)rm.du.x * rm.du.x + (double)rm.du.y * rm.du.y + (double)rm.du.z * rm.du.z)));
			worst_n_jump = fmax(worst_n_jump, t_vec_max_abs(rm.normal, rp.normal));
		}
		printf("  surface_differentials smooth knot crossings: worst relative du diff %.3e, surface-normal diff %.3e\n",
			worst_du_jump, worst_n_jump);
		TASK_CHECK(worst_du_jump < 1e-3);
		TASK_CHECK(worst_n_jump < 1e-3);
	}
	qaws_surface_destroy(pipe);
	qaws_curve_destroy(path);

	/* The compressed cluster knots rotate the frame very fast (the whole turn is
	   packed into 4e-5 of parameter), so a fixed tiny step legitimately moves
	   the direction. The cache-continuity requirement is that crossing a span
	   boundary never produces a flip/jump: compare the transported frame normal
	   (v = 0 section offset) on both sides of every cluster boundary with a step
	   scaled to the local span width and reject only an O(pi) discontinuity. */
	{
		qaws_curve* narrow = t_make_narrow(1.0);
		qaws_surface* np = NULL;
		qaws_surface_pipe_desc npd;
		double b[7];
		unsigned int k;
		double worst_frame_angle = 0.0;
		TASK_CHECK(narrow);
		memset(&npd, 0, sizeof(npd));
		npd.path = narrow;
		npd.radius_x = 1.0;
		npd.radius_y = 0.6;
		TASK_CHECK(qaws_surface_create_pipe(&np, &npd) == QAWS_STATUS_OK);
		TASK_CHECK(qaws_surface_pipe_set_rmf(np, &tilt, (qaws_scalar)1e-7) == QAWS_STATUS_OK);
		t_narrow_bounds(1.0, b);
		for (k = 1; k < 6; k++)
		{
			double local = b[k + 1] - b[k - 1];
			double eps = fmin(1e-8, local * 1e-3);
			qaws_vec3 fm = t_frame_normal_at(np, narrow, b[k] - eps);
			qaws_vec3 fp = t_frame_normal_at(np, narrow, b[k] + eps);
			double ang = t_chord_angle(fm, fp);
			worst_frame_angle = fmax(worst_frame_angle, ang);
		}
		printf("  surface_differentials narrow cluster crossings: worst frame angle across boundary step %.3e rad\n",
			worst_frame_angle);
		TASK_CHECK(worst_frame_angle < 0.5);
		qaws_surface_destroy(np);
		qaws_curve_destroy(narrow);
	}
	return 0;
}

/* ================================================================== */
/*  Group 3: mode_allocator                                            */
/* ================================================================== */

typedef struct t_acct
{
	unsigned long alloc_calls;
	unsigned long free_calls;
	long live;
} t_acct;

static void* t_alloc_sized(size_t size, size_t alignment, void* user_data)
{
	t_acct* a = (t_acct*)user_data;
	void* p = malloc(size);
	(void)alignment;
	if (p) { a->alloc_calls++; a->live++; }
	return p;
}

static void t_dealloc_sized(void* ptr, size_t size, size_t alignment, void* user_data)
{
	t_acct* a = (t_acct*)user_data;
	(void)size; (void)alignment;
	if (ptr) { free(ptr); a->free_calls++; a->live--; }
}

static void t_acct_allocator(qaws_allocator* al, t_acct* ac)
{
	memset(al, 0, sizeof(*al));
	al->alloc = qaws_allocator_extended;   /* extended-descriptor marker */
	al->alloc_sized = t_alloc_sized;
	al->dealloc_sized = t_dealloc_sized;
	al->user_data = ac;
}

static int t_result_same(qaws_surface_eval_result const* a, qaws_surface_eval_result const* b, double* maxdiff)
{
	double md = 0.0;
	md = fmax(md, t_vec_max_abs(a->position, b->position));
	md = fmax(md, t_vec_max_abs(a->du, b->du));
	md = fmax(md, t_vec_max_abs(a->dv, b->dv));
	md = fmax(md, t_vec_max_abs(a->duu, b->duu));
	md = fmax(md, t_vec_max_abs(a->duv, b->duv));
	md = fmax(md, t_vec_max_abs(a->dvv, b->dvv));
	md = fmax(md, t_vec_max_abs(a->normal, b->normal));
	if (a->valid_flags != b->valid_flags) return 0;
	if (maxdiff) *maxdiff = md;
	return md == 0.0;
}

static int case_swept_allocator_switching(void)
{
	qaws_curve* path = t_make_twisted();
	qaws_curve* prof = t_make_blob_profile();
	qaws_allocator al;
	t_acct ac;
	qaws_surface* sw = NULL;
	qaws_surface_swept_desc sd;
	qaws_vec3 tilt = t_tilted_normal();
	qaws_vec3 t0;
	qaws_eval_result_3d ce;
	qaws_surface_eval_result f0, keep, now;
	double md;
	int cycle;
	TASK_CHECK(path && prof);
	memset(&ac, 0, sizeof(ac));
	t_acct_allocator(&al, &ac);

	memset(&sd, 0, sizeof(sd));
	sd.path = path;
	sd.profile = prof;
	sd.scale = 1.0;
	TASK_CHECK(qaws_surface_create_swept_ex(&sw, &sd, &al) == QAWS_STATUS_OK);
	TASK_CHECK(ac.alloc_calls > 0);

	/* original Frenet behavior snapshot */
	memset(&f0, 0, sizeof(f0));
	TASK_CHECK(qaws_surface_evaluate(&f0, sw, 0.37, 0.55,
		QAWS_SURFACE_EVAL_POSITION | QAWS_SURFACE_EVAL_DU | QAWS_SURFACE_EVAL_DV | QAWS_SURFACE_EVAL_NORMAL) == QAWS_STATUS_OK);

	/* enable + rebuild */
	TASK_CHECK(qaws_surface_swept_set_rmf(sw, &tilt, (qaws_scalar)1e-4) == QAWS_STATUS_OK);
	TASK_CHECK(qaws_surface_swept_set_rmf(sw, &tilt, (qaws_scalar)1e-6) == QAWS_STATUS_OK);
	memset(&keep, 0, sizeof(keep));
	TASK_CHECK(qaws_surface_evaluate(&keep, sw, 0.37, 0.55,
		QAWS_SURFACE_EVAL_POSITION | QAWS_SURFACE_EVAL_DU | QAWS_SURFACE_EVAL_DV | QAWS_SURFACE_EVAL_NORMAL) == QAWS_STATUS_OK);

	/* invalid switches must fail and keep the active 1e-6 field */
	memset(&ce, 0, sizeof(ce));
	TASK_CHECK(qaws_curve_evaluate_3d(&ce, path, 0.0, QAWS_EVAL_FLAG_D1) == QAWS_STATUS_OK);
	t0 = ce.d1;
	{
		qaws_scalar nanv = (qaws_scalar)(0.0 / 0.0);
		qaws_vec3 zero = { 0, 0, 0 };
		qaws_vec3 nanN = { (qaws_scalar)(0.0 / 0.0), 1.0, 0.0 };
		TASK_CHECK(qaws_surface_swept_set_rmf(sw, &tilt, nanv) != QAWS_STATUS_OK);
		TASK_CHECK(qaws_surface_swept_set_rmf(sw, &tilt, (qaws_scalar)1e-2) != QAWS_STATUS_OK);
		TASK_CHECK(qaws_surface_swept_set_rmf(sw, &tilt, (qaws_scalar)1e-8) != QAWS_STATUS_OK);
		TASK_CHECK(qaws_surface_swept_set_rmf(sw, &tilt, (qaws_scalar)-1.0) != QAWS_STATUS_OK);
		TASK_CHECK(qaws_surface_swept_set_rmf(sw, &zero, (qaws_scalar)1e-6) != QAWS_STATUS_OK);
		TASK_CHECK(qaws_surface_swept_set_rmf(sw, &t0, (qaws_scalar)1e-6) != QAWS_STATUS_OK);
		TASK_CHECK(qaws_surface_swept_set_rmf(sw, &nanN, (qaws_scalar)1e-6) != QAWS_STATUS_OK);
	}
	memset(&now, 0, sizeof(now));
	TASK_CHECK(qaws_surface_evaluate(&now, sw, 0.37, 0.55,
		QAWS_SURFACE_EVAL_POSITION | QAWS_SURFACE_EVAL_DU | QAWS_SURFACE_EVAL_DV | QAWS_SURFACE_EVAL_NORMAL) == QAWS_STATUS_OK);
	TASK_CHECK(t_result_same(&keep, &now, &md));
	printf("  mode_allocator swept: failed switches kept the active field (max diff %.1e); alloc calls %lu\n", md, ac.alloc_calls);

	/* repeated enable / rebuild / disable cycles on the SAME handle */
	for (cycle = 0; cycle < 5; cycle++)
	{
		TASK_CHECK(qaws_surface_swept_set_rmf(sw, &tilt, (qaws_scalar)(cycle % 2 ? 1e-5 : 1e-7)) == QAWS_STATUS_OK);
		TASK_CHECK(qaws_surface_swept_set_rmf(sw, &tilt, (qaws_scalar)1e-6) == QAWS_STATUS_OK);
		TASK_CHECK(qaws_surface_swept_set_rmf(sw, NULL, (qaws_scalar)0.0) == QAWS_STATUS_OK);
	}
	/* after disable the original Frenet result is restored bit-for-bit */
	memset(&now, 0, sizeof(now));
	TASK_CHECK(qaws_surface_evaluate(&now, sw, 0.37, 0.55,
		QAWS_SURFACE_EVAL_POSITION | QAWS_SURFACE_EVAL_DU | QAWS_SURFACE_EVAL_DV | QAWS_SURFACE_EVAL_NORMAL) == QAWS_STATUS_OK);
	TASK_CHECK(t_result_same(&f0, &now, &md));
	printf("  mode_allocator swept: disable restored the original Frenet result (max diff %.1e)\n", md);

	/* re-enable once more, then destroy through the surface (allocator ownership) */
	TASK_CHECK(qaws_surface_swept_set_rmf(sw, &tilt, (qaws_scalar)1e-6) == QAWS_STATUS_OK);
	qaws_surface_destroy(sw);
	sw = NULL;
	TASK_CHECK(ac.live == 0);
	TASK_CHECK(ac.alloc_calls == ac.free_calls);
	TASK_CHECK(ac.alloc_calls > 0);
	printf("  mode_allocator swept: allocator blocks balanced after destroy (alloc=%lu free=%lu live=%ld)\n",
		ac.alloc_calls, ac.free_calls, ac.live);

	/* borrowed curves are still ours to destroy after the surface is gone */
	qaws_curve_destroy(prof);
	qaws_curve_destroy(path);

	/* zero-speed guide: the RMF build is refused with DEGENERATE_CURVE and the
	   handle keeps its available mode (a failed build never swaps the field) */
	{
		qaws_vec3 zcp[4] = { { 1.0, 2.0, 3.0 }, { 1.0, 2.0, 3.0 }, { 1.0, 2.0, 3.0 }, { 1.0, 2.0, 3.0 } };
		qaws_vec2 zpp[2] = { { 1.0, 0.0 }, { 1.0, 0.25 } };
		qaws_bezier_desc zd = { QAWS_DIMENSION_3D, 3, zcp, 4 };
		qaws_bezier_desc zpd = { QAWS_DIMENSION_2D, 1, zpp, 2 };
		qaws_curve* zc = NULL;
		qaws_curve* zp = NULL;
		qaws_surface* zs = NULL;
		qaws_surface_swept_desc zsd;
		qaws_vec3 zn = t_tilted_normal();
		TASK_CHECK(qaws_curve_create_bezier(&zc, &zd) == QAWS_STATUS_OK);
		TASK_CHECK(qaws_curve_create_bezier(&zp, &zpd) == QAWS_STATUS_OK);
		memset(&zsd, 0, sizeof(zsd));
		zsd.path = zc;
		zsd.profile = zp;
		TASK_CHECK(qaws_surface_create_swept(&zs, &zsd) == QAWS_STATUS_OK);
		TASK_CHECK(qaws_surface_swept_set_rmf(zs, &zn, (qaws_scalar)1e-6) == QAWS_STATUS_DEGENERATE_CURVE);
		TASK_CHECK(qaws_surface_swept_set_rmf(zs, NULL, (qaws_scalar)0.0) == QAWS_STATUS_OK);
		qaws_surface_destroy(zs);
		qaws_curve_destroy(zp);
		qaws_curve_destroy(zc);
		printf("  mode_allocator swept: zero-speed path refused with DEGENERATE_CURVE, mode retained\n");
	}
	return 0;
}

static int case_pipe_allocator_switching(void)
{
	qaws_curve* narrow = t_make_narrow(1.0);
	qaws_allocator al;
	t_acct ac;
	qaws_surface* pipe = NULL;
	qaws_surface_pipe_desc pd;
	qaws_vec3 tilt = t_tilted_normal();
	qaws_surface_eval_result r;
	unsigned long alloc_at_create;
	TASK_CHECK(narrow);
	memset(&ac, 0, sizeof(ac));
	t_acct_allocator(&al, &ac);

	memset(&pd, 0, sizeof(pd));
	pd.path = narrow;
	pd.radius_x = 1.0;
	pd.radius_y = 0.6;
	TASK_CHECK(qaws_surface_create_pipe_ex(&pipe, &pd, &al) == QAWS_STATUS_OK);
	alloc_at_create = ac.alloc_calls;
	TASK_CHECK(alloc_at_create > 0);   /* the default 1e-5 RMF cache came from the allocator */

	/* rebuild with an explicit normal, then with NULL (pipe's original start) */
	TASK_CHECK(qaws_surface_pipe_set_rmf(pipe, &tilt, (qaws_scalar)1e-7) == QAWS_STATUS_OK);
	memset(&r, 0, sizeof(r));
	TASK_CHECK(qaws_surface_evaluate(&r, pipe, 0.49999, 0.25, QAWS_SURFACE_EVAL_POSITION | QAWS_SURFACE_EVAL_NORMAL) == QAWS_STATUS_OK);
	TASK_CHECK(qaws_surface_pipe_set_rmf(pipe, NULL, (qaws_scalar)1e-5) == QAWS_STATUS_OK);
	memset(&r, 0, sizeof(r));
	TASK_CHECK(qaws_surface_evaluate(&r, pipe, 0.50001, 0.75, QAWS_SURFACE_EVAL_POSITION | QAWS_SURFACE_EVAL_NORMAL) == QAWS_STATUS_OK);

	/* invalid precision keeps the current adaptive field */
	TASK_CHECK(qaws_surface_pipe_set_rmf(pipe, &tilt, (qaws_scalar)5e-3) != QAWS_STATUS_OK);
	TASK_CHECK(qaws_surface_pipe_set_rmf(pipe, &tilt, (qaws_scalar)1e-9) != QAWS_STATUS_OK);
	memset(&r, 0, sizeof(r));
	TASK_CHECK(qaws_surface_evaluate(&r, pipe, 0.5, 0.5, QAWS_SURFACE_EVAL_POSITION) == QAWS_STATUS_OK);

	/* tol = 0 restores the original fixed-table mode, which still evaluates */
	TASK_CHECK(qaws_surface_pipe_set_rmf(pipe, &tilt, (qaws_scalar)0.0) == QAWS_STATUS_OK);
	memset(&r, 0, sizeof(r));
	TASK_CHECK(qaws_surface_evaluate(&r, pipe, 0.3, 0.2, QAWS_SURFACE_EVAL_POSITION | QAWS_SURFACE_EVAL_DU | QAWS_SURFACE_EVAL_DV) == QAWS_STATUS_OK);
	{
		double dl = sqrt((double)r.dv.x * r.dv.x + (double)r.dv.y * r.dv.y + (double)r.dv.z * r.dv.z);
		TASK_CHECK(dl > 0.1);
	}
	/* and switching back to the adaptive field works */
	TASK_CHECK(qaws_surface_pipe_set_rmf(pipe, &tilt, (qaws_scalar)1e-6) == QAWS_STATUS_OK);

	qaws_surface_destroy(pipe);
	pipe = NULL;
	TASK_CHECK(ac.live == 0);
	TASK_CHECK(ac.alloc_calls == ac.free_calls);
	printf("  mode_allocator pipe: allocator blocks balanced after destroy (alloc=%lu free=%lu live=%ld, at create=%lu)\n",
		ac.alloc_calls, ac.free_calls, ac.live, alloc_at_create);
	qaws_curve_destroy(narrow);
	return 0;
}

/* ================================================================== */
/*  Group 4: precision_batch                                           */
/* ================================================================== */

/* f64: scalar queries and a batch in arbitrary permutation give identical
   results, including around the compressed knot cluster */
static int case_f64_scalar_batch_order(void)
{
	qaws_curve* narrow = t_make_narrow(1.0);
	qaws_surface* pipe = NULL;
	qaws_surface_pipe_desc pd;
	qaws_vec3 tilt = t_tilted_normal();
	enum { NP = 48 };
	double pu[NP], pv[NP];
	qaws_surface_eval_result natural[NP], permuted[NP], reversed[NP];
	unsigned int perm[NP];
	unsigned int i, k;
	unsigned int seed = 12345u;
	double md = 0.0;

	TASK_CHECK(narrow);
	memset(&pd, 0, sizeof(pd));
	pd.path = narrow;
	pd.radius_x = 1.0;
	pd.radius_y = 0.6;
	TASK_CHECK(qaws_surface_create_pipe(&pipe, &pd) == QAWS_STATUS_OK);
	TASK_CHECK(qaws_surface_pipe_set_rmf(pipe, &tilt, (qaws_scalar)1e-7) == QAWS_STATUS_OK);

	for (i = 0; i < NP; i++)
	{
		/* deterministic mix: cluster knot coordinates plus a golden grid */
		static const double special[] = { 0.0, 0.49998, 0.49999, 0.5, 0.50001, 0.50002, 1.0 };
		if (i < 7) pu[i] = special[i];
		else pu[i] = fmod((double)i * 0.61803398875 + 0.03, 1.0);
		pv[i] = fmod((double)i * 0.37123 + 0.11, 1.0);
		perm[i] = i;
		memset(&natural[i], 0, sizeof(natural[i]));
		TASK_CHECK(qaws_surface_evaluate(&natural[i], pipe, (qaws_scalar)pu[i], (qaws_scalar)pv[i],
			QAWS_SURFACE_EVAL_POSITION | QAWS_SURFACE_EVAL_DU | QAWS_SURFACE_EVAL_DV | QAWS_SURFACE_EVAL_DUU
			| QAWS_SURFACE_EVAL_DUV | QAWS_SURFACE_EVAL_DVV | QAWS_SURFACE_EVAL_NORMAL) == QAWS_STATUS_OK);
	}
	/* fixed LCG shuffle */
	for (i = NP - 1; i > 0; i--)
	{
		seed = seed * 1103515245u + 12345u;
		k = (seed >> 16) % (i + 1);
		{ unsigned int tmp = perm[i]; perm[i] = perm[k]; perm[k] = tmp; }
	}
	for (k = 0; k < NP; k++)
	{
		i = perm[k];
		memset(&permuted[k], 0, sizeof(permuted[k]));
		TASK_CHECK(qaws_surface_evaluate(&permuted[k], pipe, (qaws_scalar)pu[i], (qaws_scalar)pv[i],
			QAWS_SURFACE_EVAL_POSITION | QAWS_SURFACE_EVAL_DU | QAWS_SURFACE_EVAL_DV | QAWS_SURFACE_EVAL_DUU
			| QAWS_SURFACE_EVAL_DUV | QAWS_SURFACE_EVAL_DVV | QAWS_SURFACE_EVAL_NORMAL) == QAWS_STATUS_OK);
		TASK_CHECK(t_result_same(&natural[i], &permuted[k], &md));
	}
	for (k = 0; k < NP; k++)
	{
		i = NP - 1 - k;
		memset(&reversed[k], 0, sizeof(reversed[k]));
		TASK_CHECK(qaws_surface_evaluate(&reversed[k], pipe, (qaws_scalar)pu[i], (qaws_scalar)pv[i],
			QAWS_SURFACE_EVAL_POSITION | QAWS_SURFACE_EVAL_DU | QAWS_SURFACE_EVAL_DV | QAWS_SURFACE_EVAL_DUU
			| QAWS_SURFACE_EVAL_DUV | QAWS_SURFACE_EVAL_DVV | QAWS_SURFACE_EVAL_NORMAL) == QAWS_STATUS_OK);
		TASK_CHECK(t_result_same(&natural[i], &reversed[k], &md));
	}
	printf("  precision_batch f64: %u scalar points agree with shuffled and reversed batches (max diff %.1e)\n", NP, md);

	/* tight direction target once more through the same f64 handle */
	{
		double b[7];
		t_refgrid ref;
		double e;
		t_narrow_bounds(1.0, b);
		TASK_CHECK(t_ref_build(narrow, b, 7, 4096, tilt, &ref) == 0);
		e = t_ref_max_error(pipe, narrow, &ref, 0.0, NULL);
		printf("  precision_batch f64 tight RMF direction error %.3e\n", e);
		TASK_CHECK(e < 2e-8);
		t_ref_free(&ref);
	}
	qaws_surface_destroy(pipe);
	qaws_curve_destroy(narrow);
	return 0;
}

/* f32 symbols via qaws_both.h: the same guide in single precision meets the
   2e-5 numerical allowance and batch order is irrelevant */
static int case_f32_precision_batch(void)
{
	qaws_f32 cp[27] = {
		-2.0f, 0.0f, 0.0f, -1.0f, 0.0f, 0.0f, -0.3f, 0.2f, 0.1f,
		0.0f, 1.0f, 0.0f, 1.0f, 1.0f, 1.0f, 1.0f, -1.0f, 1.0f,
		0.0f, -1.0f, 0.0f, 0.3f, -0.2f, -0.1f, 2.0f, 0.0f, 0.0f
	};
	qaws_f32 k[13] = { 0, 0, 0, 0, 0.49998f, 0.49999f, 0.5f, 0.50001f, 0.50002f, 1, 1, 1, 1 };
	qaws_vec3_f32 cpv[9];
	qaws_bspline_desc_f32 bd;
	qaws_curve_f32* c32 = NULL;
	qaws_surface_pipe_desc_f32 pd;
	qaws_surface_f32* p32 = NULL;
	qaws_vec3_f32 init32 = { 0.3f, 0.4f, 0.8660254f };
	qaws_f32 ts[(6) * 1024 + 1];
	qaws_f32 fr[(unsigned)((6 * 1024 + 1) * 9)];
	unsigned int nref = 6 * 1024 + 1;
	unsigned int i;
	double worst = 0.0;
	enum { NP = 24 };
	double pu[NP], pv[NP];
	qaws_surface_eval_result_f32 ra[NP], rb[NP];
	unsigned int perm[NP], kk, seed = 777;
	double batch_md = 0.0;

	for (i = 0; i < 9; i++) { cpv[i].x = cp[3 * i]; cpv[i].y = cp[3 * i + 1]; cpv[i].z = cp[3 * i + 2]; }
	memset(&bd, 0, sizeof(bd));
	bd.dimension = QAWS_DIMENSION_3D;
	bd.degree = 3;
	bd.control_points = cpv;
	bd.control_point_count = 9;
	bd.knots = k;
	bd.knot_count = 13;
	TASK_CHECK(qaws_curve_create_bspline_f32(&c32, &bd) == QAWS_STATUS_OK);

	memset(&pd, 0, sizeof(pd));
	pd.path = c32;
	pd.radius_x = 1.0f;
	pd.radius_y = 0.6f;
	TASK_CHECK(qaws_surface_create_pipe_f32(&p32, &pd) == QAWS_STATUS_OK);
	TASK_CHECK(qaws_surface_pipe_set_rmf_f32(p32, &init32, 1e-6f) == QAWS_STATUS_OK);

	/* independent f32 dense per-span reference */
	ts[0] = 0.0f;
	{
		unsigned int idx = 1, s, j;
		double base[7] = { 0, 0.49998, 0.49999, 0.5, 0.50001, 0.50002, 1 };
		for (s = 0; s < 6; s++)
			for (j = 1; j <= 1024; j++)
				ts[idx++] = (qaws_f32)(base[s] + (base[s + 1] - base[s]) * (double)j / 1024.0);
	}
	TASK_CHECK(qaws_curve_compute_rotation_minimizing_frames_3d_f32(fr, c32, ts, &init32, nref) == QAWS_STATUS_OK);
	for (i = 0; i < nref; i++)
	{
		qaws_surface_eval_result_f32 sr;
		qaws_eval_result_3d_f32 cr;
		qaws_vec3_f32 off;
		qaws_vec3 nr;
		double e;
		memset(&sr, 0, sizeof(sr)); memset(&cr, 0, sizeof(cr));
		TASK_CHECK(qaws_surface_evaluate_f32(&sr, p32, ts[i], 0.0f, QAWS_SURFACE_EVAL_POSITION) == QAWS_STATUS_OK);
		TASK_CHECK(qaws_curve_evaluate_3d_f32(&cr, c32, ts[i], QAWS_EVAL_FLAG_POSITION) == QAWS_STATUS_OK);
		off.x = sr.position.x - cr.position.x;
		off.y = sr.position.y - cr.position.y;
		off.z = sr.position.z - cr.position.z;
		nr.x = fr[9 * i + 3]; nr.y = fr[9 * i + 4]; nr.z = fr[9 * i + 5];
		e = t_chord_angle_f32(off.x, off.y, off.z, nr.x, nr.y, nr.z);
		worst = fmax(worst, e);
	}
	printf("  precision_batch f32 tight RMF direction max chord error %.3e (allow 2e-5)\n", worst);
	TASK_CHECK(worst < 2e-5);

	/* f32 batch order consistency */
	for (i = 0; i < NP; i++)
	{
		pu[i] = fmod((double)i * 0.61803398875 + 0.05, 1.0);
		pv[i] = fmod((double)i * 0.41421356 + 0.2, 1.0);
		perm[i] = i;
		memset(&ra[i], 0, sizeof(ra[i]));
		TASK_CHECK(qaws_surface_evaluate_f32(&ra[i], p32, (qaws_f32)pu[i], (qaws_f32)pv[i],
			QAWS_SURFACE_EVAL_POSITION | QAWS_SURFACE_EVAL_DU | QAWS_SURFACE_EVAL_DV | QAWS_SURFACE_EVAL_NORMAL) == QAWS_STATUS_OK);
	}
	for (i = NP - 1; i > 0; i--)
	{
		seed = seed * 1103515245u + 12345u;
		kk = (seed >> 16) % (i + 1);
		{ unsigned int tmp = perm[i]; perm[i] = perm[kk]; perm[kk] = tmp; }
	}
	for (kk = 0; kk < NP; kk++)
	{
		i = perm[kk];
		memset(&rb[kk], 0, sizeof(rb[kk]));
		TASK_CHECK(qaws_surface_evaluate_f32(&rb[kk], p32, (qaws_f32)pu[i], (qaws_f32)pv[i],
			QAWS_SURFACE_EVAL_POSITION | QAWS_SURFACE_EVAL_DU | QAWS_SURFACE_EVAL_DV | QAWS_SURFACE_EVAL_NORMAL) == QAWS_STATUS_OK);
		batch_md = fmax(batch_md, (double)fabsf(rb[kk].position.x - ra[i].position.x));
		batch_md = fmax(batch_md, (double)fabsf(rb[kk].normal.x - ra[i].normal.x));
	}
	printf("  precision_batch f32: %u points shuffled-batch max component diff %.3e\n", NP, batch_md);
	TASK_CHECK(batch_md < 1e-6);

	qaws_surface_destroy_f32(p32);
	qaws_curve_destroy_f32(c32);
	return 0;
}

/* ================================================================== */
/*  Case registration for task_support/driver.c                       */
/* ================================================================== */

const struct task_case task_cases[] = {
	{ "span_transport", "chain_narrow_unit_and_domain", case_chain_narrow_domains },
	{ "span_transport", "inflection_continuity_and_reswitch", case_inflection_switch },
	{ "span_transport", "supported_bezier_bspline_nurbs", case_supported_families },
	{ "surface_differentials", "rmf_swept_differentials", case_swept_differentials },
	{ "surface_differentials", "rmf_pipe_differentials_continuity", case_pipe_differentials_continuity },
	{ "mode_allocator", "swept_enable_rebuild_disable_allocator", case_swept_allocator_switching },
	{ "mode_allocator", "pipe_default_cache_and_switching_allocator", case_pipe_allocator_switching },
	{ "precision_batch", "f64_scalar_batch_any_order", case_f64_scalar_batch_order },
	{ "precision_batch", "f32_symbols_and_batch", case_f32_precision_batch },
};

const size_t task_case_count = sizeof(task_cases) / sizeof(task_cases[0]);
