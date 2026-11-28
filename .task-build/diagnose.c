/* diagnose the 1.4e-7 floor: reference self-consistency and per-u errors */
#include "qaws.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <math.h>

static double vdot(qaws_vec3 a, qaws_vec3 b) { return (double)a.x * b.x + (double)a.y * b.y + (double)a.z * b.z; }
static double vang(qaws_vec3 a, qaws_vec3 b)
{
	double cx = (double)a.y * b.z - (double)a.z * b.y, cy = (double)a.z * b.x - (double)a.x * b.z, cz = (double)a.x * b.y - (double)a.y * b.x;
	return atan2(sqrt(cx * cx + cy * cy + cz * cz), vdot(a, b));
}

static qaws_curve* narrow_path(void)
{
	qaws_vec3 cp[9] = { {-2,0,0},{-1,0,0},{-.3f,.2f,.1f},{0,1,0},{1,1,1},{1,-1,1},{0,-1,0},{.3f,-.2f,-.1f},{2,0,0} };
	qaws_scalar k[13] = { 0,0,0,0,.49998f,.49999f,.5f,.50001f,.50002f,1,1,1,1 };
	qaws_bspline_desc d;
	qaws_curve* c = NULL;
	memset(&d, 0, sizeof d);
	d.dimension = QAWS_DIMENSION_3D; d.degree = 3; d.control_points = cp; d.control_point_count = 9;
	d.knots = k; d.knot_count = 13;
	qaws_curve_create_bspline(&c, &d);
	return c;
}

static qaws_vec3 default_initial(qaws_curve* curve)
{
	qaws_range r = qaws_curve_get_parameter_range(curve);
	qaws_eval_result_3d e;
	qaws_vec3 T, up, B, N;
	double l;
	qaws_curve_evaluate_3d(&e, curve, r.min_value, QAWS_EVAL_FLAG_D1);
	l = sqrt(vdot(e.d1, e.d1));
	T.x = (qaws_scalar)(e.d1.x / l); T.y = (qaws_scalar)(e.d1.y / l); T.z = (qaws_scalar)(e.d1.z / l);
	if (fabs((double)T.x) < 0.9) { up.x = 1; up.y = 0; up.z = 0; }
	else { up.x = 0; up.y = 1; up.z = 0; }
	B.x = T.y * up.z - T.z * up.y; B.y = T.z * up.x - T.x * up.z; B.z = T.x * up.y - T.y * up.x;
	l = sqrt(vdot(B, B));
	B.x = (qaws_scalar)(B.x / l); B.y = (qaws_scalar)(B.y / l); B.z = (qaws_scalar)(B.z / l);
	N.x = B.y * T.z - B.z * T.y; N.y = B.z * T.x - B.x * T.z; N.z = B.x * T.y - B.y * T.x;
	l = sqrt(vdot(N, N));
	N.x = (qaws_scalar)(N.x / l); N.y = (qaws_scalar)(N.y / l); N.z = (qaws_scalar)(N.z / l);
	return N;
}

static qaws_vec3 ref_normal_steps(qaws_curve* curve, const qaws_scalar* bounds, unsigned int nspans, qaws_vec3 const* n0, qaws_scalar t, unsigned int steps)
{
	unsigned int n = 1, i, j, last = nspans - 1;
	qaws_scalar* ts = malloc((nspans * steps + 1) * sizeof *ts);
	qaws_scalar* frames = malloc((nspans * steps + 1) * 9 * sizeof *frames);
	qaws_vec3 out;
	for (i = 0; i < nspans; i++) if (t <= bounds[i + 1] || i == nspans - 1) { last = i; break; }
	ts[0] = bounds[0];
	for (i = 0; i <= last; i++)
	{
		qaws_scalar end = i == last ? t : bounds[i + 1];
		for (j = 1; j <= steps; j++)
			ts[n++] = bounds[i] + (end - bounds[i]) * (qaws_scalar)j / (qaws_scalar)steps;
	}
	qaws_curve_compute_rotation_minimizing_frames_3d(frames, curve, ts, n0, n);
	out.x = frames[9 * (n - 1) + 3]; out.y = frames[9 * (n - 1) + 4]; out.z = frames[9 * (n - 1) + 5];
	free(ts); free(frames);
	return out;
}

static qaws_vec3 section_normal(qaws_surface* s, qaws_curve* path, qaws_scalar u)
{
	qaws_surface_eval_result r;
	qaws_eval_result_3d c;
	qaws_range pr = qaws_curve_get_parameter_range(path);
	qaws_vec3 n;
	double l;
	qaws_surface_evaluate(&r, s, u, 0, QAWS_SURFACE_EVAL_POSITION);
	qaws_curve_evaluate_3d(&c, path, pr.min_value + u * (pr.max_value - pr.min_value), QAWS_EVAL_FLAG_POSITION);
	n.x = r.position.x - c.position.x; n.y = r.position.y - c.position.y; n.z = r.position.z - c.position.z;
	l = sqrt(vdot(n, n));
	n.x = (qaws_scalar)(n.x / l); n.y = (qaws_scalar)(n.y / l); n.z = (qaws_scalar)(n.z / l);
	return n;
}

int main(void)
{
	static const qaws_scalar bounds[7] = { 0, .49998f, .49999f, .5f, .50001f, .50002f, 1 };
	static const double us[] = { 0.02, 0.1, 0.25, 0.4, 0.499, 0.4999, 0.499985, 0.499995, 0.500005, 0.500015, 0.5001, 0.501, 0.55, 0.7, 0.9, 1.0 };
	qaws_curve* path = narrow_path();
	qaws_vec3 n0 = default_initial(path);
	qaws_surface* pipe = NULL;
	qaws_surface_pipe_desc pd;
	unsigned int i;
	memset(&pd, 0, sizeof pd);
	pd.path = path; pd.radius_x = 1; pd.radius_y = 1;
	qaws_surface_create_pipe(&pipe, &pd);

	/* reference self-consistency: 512 vs 4096 steps per span */
	{
		double err = 0;
		for (i = 0; i < sizeof(us) / sizeof(us[0]); i++)
		{
			qaws_vec3 a = ref_normal_steps(path, bounds, 6, &n0, (qaws_scalar)us[i], 512);
			qaws_vec3 b = ref_normal_steps(path, bounds, 6, &n0, (qaws_scalar)us[i], 4096);
			double d = vang(a, b);
			if (d > err) err = d;
		}
		printf("reference 512 vs 4096: %.3g\n", err);
	}
	qaws_surface_pipe_set_rmf(pipe, NULL, 1e-7);
	for (i = 0; i < sizeof(us) / sizeof(us[0]); i++)
	{
		qaws_vec3 ns = section_normal(pipe, path, (qaws_scalar)us[i]);
		qaws_vec3 nr = ref_normal_steps(path, bounds, 6, &n0, (qaws_scalar)us[i], 4096);
		printf("  u=%.6f angle=%.3g\n", us[i], vang(ns, nr));
	}
	qaws_surface_destroy(pipe);
	qaws_curve_destroy(path);
	return 0;
}
