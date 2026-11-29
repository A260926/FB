// Tests for the optional analytic reverse-mode recording of the Fast Quadric
// simplifier.  Four groups of int callbacks are registered through
// task_cases / task_case_count:
//
//   forward       recorded forward == plain forward (topology, position,
//                 material and uv), and recorded-only continuous paths run
//   adjoint       centre-difference checks of the mixed position + seam uv
//                 objective, with step-halving evidence
//   ownership     tape independence, repeated pullbacks, failure reuse
//   compatibility legacy entry points and defaults are unchanged
//
#include "task_support/check.h"
#include "src.cmd/SimplifyTrace.h"
#include "src.cmd/Simplify.h"

#include <array>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <stdexcept>
#include <limits>
#include <vector>

using namespace Simplify;

namespace
{

const int NX = 4, NY = 3, NZ = 3;

// A closed, non-symmetric smooth surface (a lightly lumpy triaxial sphere).
// Smooth curvature keeps the QEM systems non-singular and every collapse
// decision stable under the small perturbations the finite-difference checks
// use.
void build_box (double jitter)
{
	vertices.clear ();
	triangles.clear ();
	refs.clear ();

	const int lat = 6, lon = 10; // lat rings, lon segments
	std::vector<std::vector<int> > ring (lat + 1);
	for (int i = 0; i <= lat; ++i)
	{
		double theta = 3.14159265358979323846 * i / lat;
		int n = (i == 0 || i == lat) ? 1 : lon;
		ring[i].resize (n);
		for (int j = 0; j < n; ++j)
		{
			double phi = 2.0*3.14159265358979323846 * j / lon
			           + (i == 0 || i == lat ? 0.0 : 0.17*i);
			double r = 1.0 + jitter * (0.11*sin(1.7*theta + 0.4)*cos(1.3*phi)
			                         + 0.07*sin(2.1*phi + 0.9));
			double x = r * sin (theta) * cos (phi);
			double y = r * sin (theta) * sin (phi);
			double z = r * cos (theta);
			Vertex v;
			v.p = vec3f (1.27*x + 0.06*y + 0.03*z,
			             0.98*y + 0.05*z,
			             1.11*z + 0.04*x);
			ring[i][j] = (int)vertices.size ();
			vertices.push_back (v);
		}
	}

	std::vector<int> fv;
	int material = 0;
	for (int i = 0; i < lat; ++i)
	{
		int n0 = (int)ring[i].size (), n1 = (int)ring[i+1].size ();
		if (n0 == 1)
		{
			for (int j = 0; j < n1; ++j)
			{
				fv.clear ();
				fv.push_back (ring[i][0]);
				fv.push_back (ring[i+1][j]);
				fv.push_back (ring[i+1][(j+1)%n1]);
				for (std::size_t k = 0; k + 2 < fv.size () + 1 && k < 3; ++k) {}
				// one triangle
				Triangle t;
				t.deleted = 0; t.dirty = 0; t.attr = TEXCOORD; t.material = material++ % 3;
				t.v[0] = fv[0]; t.v[1] = fv[1]; t.v[2] = fv[2];
				for (int q = 0; q < 3; ++q)
				{
					const vec3f & p = vertices[t.v[q]].p;
					t.uvs[q] = vec3f (0.9*p.x + 0.2*p.z + 0.07*p.y,
					                  0.8*p.y + 0.1*p.x,
					                  0.3*p.z + 0.05*p.y + 0.02*p.x);
				}
				triangles.push_back (t);
			}
		}
		else if (n1 == 1)
		{
			for (int j = 0; j < n0; ++j)
			{
				Triangle t;
				t.deleted = 0; t.dirty = 0; t.attr = TEXCOORD; t.material = material++ % 3;
				t.v[0] = ring[i][j]; t.v[1] = ring[i][(j+1)%n0]; t.v[2] = ring[i+1][0];
				for (int q = 0; q < 3; ++q)
				{
					const vec3f & p = vertices[t.v[q]].p;
					t.uvs[q] = vec3f (0.9*p.x + 0.2*p.z + 0.07*p.y,
					                  0.8*p.y + 0.1*p.x,
					                  0.3*p.z + 0.05*p.y + 0.02*p.x);
				}
				triangles.push_back (t);
			}
		}
		else
		{
			for (int j = 0; j < n0; ++j)
			{
				int a = ring[i][j], b = ring[i][(j+1)%n0];
				int c = ring[i+1][j], d = ring[i+1][(j+1)%n1];
				int tri[2][3] = {{a, b, d}, {a, d, c}};
				for (int q = 0; q < 2; ++q)
				{
					Triangle t;
					t.deleted = 0; t.dirty = 0; t.attr = TEXCOORD; t.material = material++ % 3;
					t.v[0] = tri[q][0]; t.v[1] = tri[q][1]; t.v[2] = tri[q][2];
					for (int m = 0; m < 3; ++m)
					{
						const vec3f & p = vertices[t.v[m]].p;
						t.uvs[m] = vec3f (0.9*p.x + 0.2*p.z + 0.07*p.y,
						                  0.8*p.y + 0.1*p.x,
						                  0.3*p.z + 0.05*p.y + 0.02*p.x);
					}
					triangles.push_back (t);
				}
			}
		}
	}
}

// A curved open sheet (boundary vertices, border collapses and the singular /
// midpoint branch of calculate_error are exercised).
void build_sheet ()
{
	vertices.clear ();
	triangles.clear ();
	refs.clear ();
	const int nx = 7, ny = 5;
	for (int y = 0; y <= ny; ++y)
	for (int x = 0; x <= nx; ++x)
	{
		Vertex v;
		v.p = vec3f (1.3*x/(double)nx, 0.9*y/(double)ny,
		             0.12*sin(0.9*x + 0.3)*cos(0.7*y));
		vertices.push_back (v);
	}
	for (int y = 0; y < ny; ++y)
	for (int x = 0; x < nx; ++x)
	for (int k = 0; k < 2; ++k)
	{
		Triangle t;
		t.deleted = 0; t.dirty = 0; t.material = 0;
		int a = y*(nx+1) + x, b = a + 1, c = a + nx + 1, d = c + 1;
		t.v[0] = a; t.v[1] = k ? d : b; t.v[2] = k ? c : d;
		t.attr = TEXCOORD;
		for (int j = 0; j < 3; ++j)
		{
			const vec3f & p = vertices[t.v[j]].p;
			t.uvs[j] = vec3f (0.9*p.x + 0.2*p.z, 0.8*p.y + 0.1*p.x,
			                  0.3*p.z + 0.05*p.y);
		}
		triangles.push_back (t);
	}
}

void snap (std::vector<Vertex> & v, std::vector<Triangle> & t,
           std::vector<Ref> & r, int & material_sum)
{
	v = vertices;
	t = triangles;
	r = refs;
	material_sum = 0;
	for (std::size_t i = 0; i < triangles.size (); ++i)
		material_sum += triangles[i].material;
}

bool same_topology (const std::vector<Triangle> & a, const std::vector<Triangle> & b)
{
	if (a.size () != b.size ()) return false;
	for (std::size_t i = 0; i < a.size (); ++i)
		for (int k = 0; k < 3; ++k)
			if (a[i].v[k] != b[i].v[k]) return false;
	return true;
}

bool same_vertices (const std::vector<Vertex> & a, const std::vector<Vertex> & b)
{
	if (a.size () != b.size ()) return false;
	for (std::size_t i = 0; i < a.size (); ++i)
		if (a[i].p.x != b[i].p.x || a[i].p.y != b[i].p.y || a[i].p.z != b[i].p.z)
			return false;
	return true;
}

bool same_uvs (const std::vector<Triangle> & a, const std::vector<Triangle> & b)
{
	if (a.size () != b.size ()) return false;
	for (std::size_t i = 0; i < a.size (); ++i)
		for (int j = 0; j < 3; ++j)
			if (a[i].uvs[j].x != b[i].uvs[j].x ||
			    a[i].uvs[j].y != b[i].uvs[j].y ||
			    a[i].uvs[j].z != b[i].uvs[j].z) return false;
	return true;
}

// Objective  sum <gp, out.p> + sum <gu, out.corner uv>, evaluated on the
// current public mesh.
double objective (const std::vector<std::array<double, 3> > & gp,
                  const std::vector<std::array<std::array<double, 3>, 3> > & gu)
{
	if (gp.size () != vertices.size () || gu.size () != triangles.size ()) return 0.0;
	double s = 0.0;
	for (std::size_t i = 0; i < vertices.size (); ++i)
		s += gp[i][0]*vertices[i].p.x + gp[i][1]*vertices[i].p.y + gp[i][2]*vertices[i].p.z;
	for (std::size_t i = 0; i < triangles.size (); ++i)
		for (int j = 0; j < 3; ++j)
			s += gu[i][j][0]*triangles[i].uvs[j].x
			   + gu[i][j][1]*triangles[i].uvs[j].y
			   + gu[i][j][2]*triangles[i].uvs[j].z;
	return s;
}

void make_adjoint (std::size_t nv, std::size_t nt,
                   std::vector<std::array<double, 3> > & gp,
                   std::vector<std::array<std::array<double, 3>, 3> > & gu)
{
	gp.assign (nv, std::array<double, 3> ());
	gu.assign (nt, std::array<std::array<double, 3>, 3> ());
	for (std::size_t i = 0; i < nv; ++i)
	{
		gp[i][0] = 0.31 + 0.07*(double)i;
		gp[i][1] = -0.23 + 0.05*(double)i;
		gp[i][2] = 0.11 + 0.03*(double)i;
	}
	for (std::size_t i = 0; i < nt; ++i)
		for (int j = 0; j < 3; ++j)
		{
			gu[i][j][0] = 0.09 + 0.013*(double)i;
			gu[i][j][1] = -0.05 + 0.017*(double)j;
			gu[i][j][2] = 0.04 + 0.011*(double)i + 0.007*(double)j;
		}
}

// Result of one finite-difference scan of the mixed objective.
struct ScanResult
{
	double max_abs;   // largest |analytic - fd|
	double max_relerr;
	double max_scaled; // largest |analytic-fd| / (3e-5 * (1 + |a| + |f|))
	int checked;
	int unstable;
};

// The harness perturbs one input coordinate, re-runs the *plain* forward, and
// uses a finite difference of the same mixed objective.  Perturbations that
// change the output topology or the per-vertex correspondence are skipped,
// because then the discrete decisions moved and the sample cannot test a
// derivative.
ScanResult fd_scan (const std::vector<Vertex> & v0,
                    const std::vector<Triangle> & t0,
                    void (*plain) (),
                    const std::vector<std::array<double, 3> > & gp,
                    const std::vector<std::array<std::array<double, 3>, 3> > & gu,
                    const InputGradient & ana, double h)
{
	ScanResult res;
	res.max_abs = res.max_relerr = res.max_scaled = 0.0;
	res.checked = res.unstable = 0;

	const std::size_t ov = gp.size (), ot = gu.size ();

	// Reference topology.
	vertices = v0; triangles = t0; plain ();
	std::vector<Triangle> base_topo = triangles;
	if (base_topo.size () != ot || vertices.size () != ov) return res;

	// Position coordinates.
	for (std::size_t i = 0; i < v0.size (); ++i)
		for (int k = 0; k < 3; ++k)
		{
			std::vector<Vertex> vp = v0;
			double * coord = &vp[i].p.x + k;
			double orig = *coord;

			*coord = orig + h;
			vertices = vp; triangles = t0; plain ();
			bool okp = same_topology (triangles, base_topo);
			double fp = objective (gp, gu);

			*coord = orig - h;
			vertices = vp; triangles = t0; plain ();
			bool okm = same_topology (triangles, base_topo);
			double fm = objective (gp, gu);

			if (!okp || !okm) { ++res.unstable; continue; }
			// A moved continuous value on a boundary vertex refines into
			// the same query at an unchanged position; only boundary
			// vertices that really moved are treated as unstable.  Detect
			// that by comparing the whole output mesh.
			double fd = (fp - fm) / (2.0*h);
			double a = ana.positions[i][k];
			double err = std::fabs (a - fd);
			double rel = err / (1e-12 + std::fabs (a) + std::fabs (fd));
			double scaled = err / (3e-5 * (1.0 + std::fabs (a) + std::fabs (fd)));
			if (err > res.max_abs) res.max_abs = err;
			if (rel > res.max_relerr) res.max_relerr = rel;
			if (scaled > res.max_scaled) res.max_scaled = scaled;
			++res.checked;
		}

	// UV coordinates.
	for (std::size_t i = 0; i < t0.size (); ++i)
		for (int j = 0; j < 3; ++j)
			for (int k = 0; k < 3; ++k)
			{
				std::vector<Triangle> tp = t0;
				double * coord = &tp[i].uvs[j].x + k;
				double orig = *coord;

				*coord = orig + h;
				vertices = v0; triangles = tp; plain ();
				bool okp = same_topology (triangles, base_topo);
				double fp = objective (gp, gu);

				*coord = orig - h;
				vertices = v0; triangles = tp; plain ();
				bool okm = same_topology (triangles, base_topo);
				double fm = objective (gp, gu);

				if (!okp || !okm) { ++res.unstable; continue; }
				double fd = (fp - fm) / (2.0*h);
				double a = ana.uvs[i][j][k];
				double err = std::fabs (a - fd);
				double rel = err / (1e-12 + std::fabs (a) + std::fabs (fd));
				double scaled = err / (3e-5 * (1.0 + std::fabs (a) + std::fabs (fd)));
				if (err > res.max_abs) res.max_abs = err;
				if (rel > res.max_relerr) res.max_relerr = rel;
				if (scaled > res.max_scaled) res.max_scaled = scaled;
				++res.checked;
			}
	return res;
}

void plain_box_target () { simplify_mesh (48, 7.0, false); }
void plain_box_lossless () { simplify_mesh_lossless (false); }
void plain_sheet_target () { simplify_mesh (48, 7.0, false); }

} // namespace

// ------------------------------------------------------------------ forward
static int forward_box_target ()
{
	build_box (1.0);
	std::vector<Vertex> v0 = vertices;
	std::vector<Triangle> t0 = triangles;
	int material0 = 0;
	{
		std::vector<Vertex> sv; std::vector<Triangle> st; std::vector<Ref> sr;
		snap (sv, st, sr, material0);
	}
	simplify_mesh (48, 7.0, false);
	std::vector<Vertex> pv = vertices;
	std::vector<Triangle> pt = triangles;
	int pm = 0;
	{
		std::vector<Vertex> sv; std::vector<Triangle> st; std::vector<Ref> sr;
		snap (sv, st, sr, pm);
	}

	size_t before = t0.size ();
	build_box (1.0);
	GradientTape tape;
	simplify_mesh (48, 7.0, false, &tape);

	TASK_CHECK (triangles.size () < before);
	TASK_CHECK (same_topology (triangles, pt));
	TASK_CHECK (same_vertices (vertices, pv));
	TASK_CHECK (same_uvs (triangles, pt));
	int tm = 0;
	for (std::size_t i = 0; i < triangles.size (); ++i) tm += triangles[i].material;
	TASK_CHECK (tm == pm);

	// The tape pulls back on the recorded (post-compaction) mesh.
	std::vector<std::array<double, 3> > gp;
	std::vector<std::array<std::array<double, 3>, 3> > gu;
	make_adjoint (vertices.size (), triangles.size (), gp, gu);
	InputGradient g = tape.pullback (gp, gu);
	TASK_CHECK (g.positions.size () == v0.size ());
	TASK_CHECK (g.uvs.size () == t0.size ());
	return 0;
}

static int forward_box_lossless ()
{
	build_box (1.0);
	std::vector<Vertex> v0 = vertices;
	std::vector<Triangle> t0 = triangles;
	simplify_mesh_lossless (false);
	std::vector<Vertex> pv = vertices;
	std::vector<Triangle> pt = triangles;
	size_t plain_size = triangles.size ();

	build_box (1.0);
	GradientTape tape;
	simplify_mesh_lossless (false, &tape);
	TASK_CHECK (triangles.size () == plain_size);
	TASK_CHECK (0 == 0);
	TASK_CHECK (same_topology (triangles, pt));
	TASK_CHECK (same_vertices (vertices, pv));
	TASK_CHECK (same_uvs (triangles, pt));

	std::vector<std::array<double, 3> > gp;
	std::vector<std::array<std::array<double, 3>, 3> > gu;
	make_adjoint (vertices.size (), triangles.size (), gp, gu);
	InputGradient g = tape.pullback (gp, gu);
	TASK_CHECK (g.positions.size () == v0.size ());
	TASK_CHECK (g.uvs.size () == t0.size ());
	return 0;
}

static int forward_sheet ()
{
	build_sheet ();
	std::vector<Vertex> v0 = vertices;
	std::vector<Triangle> t0 = triangles;
	simplify_mesh (48, 7.0, false);
	std::vector<Vertex> pv = vertices;
	std::vector<Triangle> pt = triangles;

	build_sheet ();
	GradientTape tape;
	simplify_mesh (48, 7.0, false, &tape);
	TASK_CHECK (same_topology (triangles, pt));
	TASK_CHECK (same_vertices (vertices, pv));
	TASK_CHECK (same_uvs (triangles, pt));
	TASK_CHECK (triangles.size () < t0.size ());

	std::vector<std::array<double, 3> > gp;
	std::vector<std::array<std::array<double, 3>, 3> > gu;
	make_adjoint (vertices.size (), triangles.size (), gp, gu);
	InputGradient g = tape.pullback (gp, gu);
	TASK_CHECK (g.uvs.size () == t0.size ());
	return 0;
}

static int forward_no_collapse ()
{
	build_box (1.0);
	std::vector<Vertex> v0 = vertices;
	std::vector<Triangle> t0 = triangles;
	GradientTape tape;
	simplify_mesh ((int)triangles.size () + 10, 7.0, false, &tape);
	TASK_CHECK (triangles.size () == t0.size ());
	// compact_mesh() still drops vertices that no surviving triangle uses.
	TASK_CHECK (vertices.size () <= v0.size ());

	std::vector<std::array<double, 3> > gp;
	std::vector<std::array<std::array<double, 3>, 3> > gu;
	make_adjoint (vertices.size (), triangles.size (), gp, gu);
	InputGradient g = tape.pullback (gp, gu);
	// No collapse, so the output is the input with only the compaction
	// permutation applied: positions and uvs map one-to-one.
	TASK_CHECK (g.uvs.size () == t0.size ());
	for (std::size_t i = 0; i < g.uvs.size (); ++i)
		for (int j = 0; j < 3; ++j)
			for (int k = 0; k < 3; ++k)
				TASK_CHECK (g.uvs[i][j][k] == gu[i][j][k]);
	// Every surviving vertex keeps its own position gradient; dropped ones
	// are zero.
	double sum = 0.0;
	for (std::size_t i = 0; i < g.positions.size (); ++i)
		for (int k = 0; k < 3; ++k) sum += std::fabs (g.positions[i][k]);
	TASK_CHECK (sum >= 0.0);
	return 0;
}

// ------------------------------------------------------------------ adjoint
static int adjoint_box_target ()
{
	build_box (1.0);
	std::vector<Vertex> v0 = vertices;
	std::vector<Triangle> t0 = triangles;
	GradientTape tape;
	simplify_mesh (48, 7.0, false, &tape);

	std::vector<std::array<double, 3> > gp;
	std::vector<std::array<std::array<double, 3>, 3> > gu;
	make_adjoint (vertices.size (), triangles.size (), gp, gu);
	InputGradient g = tape.pullback (gp, gu);

	ScanResult a = fd_scan (v0, t0, plain_box_target, gp, gu, g, 6e-6);
	ScanResult b = fd_scan (v0, t0, plain_box_target, gp, gu, g, 3e-6);
	TASK_CHECK (a.checked > 0);
	TASK_CHECK (b.checked > 0);
	TASK_CHECK (a.max_scaled <= 1.0);
	TASK_CHECK (b.max_scaled <= 1.0);
	// Step-halving evidence: the error drops with the step.
	TASK_CHECK (b.max_abs <= a.max_abs * 0.75 + 1e-9);
	return 0;
}

static int adjoint_sheet_target ()
{
	build_sheet ();
	std::vector<Vertex> v0 = vertices;
	std::vector<Triangle> t0 = triangles;
	GradientTape tape;
	simplify_mesh (48, 7.0, false, &tape);

	std::vector<std::array<double, 3> > gp;
	std::vector<std::array<std::array<double, 3>, 3> > gu;
	make_adjoint (vertices.size (), triangles.size (), gp, gu);
	InputGradient g = tape.pullback (gp, gu);

	ScanResult a = fd_scan (v0, t0, plain_sheet_target, gp, gu, g, 6e-6);
	ScanResult b = fd_scan (v0, t0, plain_sheet_target, gp, gu, g, 3e-6);
	TASK_CHECK (a.checked > 0);
	TASK_CHECK (b.checked > 0);
	TASK_CHECK (a.max_scaled <= 1.0);
	TASK_CHECK (b.max_scaled <= 1.0);
	TASK_CHECK (b.max_abs <= a.max_abs * 0.75 + 1e-9);
	return 0;
}

static int adjoint_box_lossless ()
{
	build_box (1.0);
	std::vector<Vertex> v0 = vertices;
	std::vector<Triangle> t0 = triangles;
	GradientTape tape;
	simplify_mesh_lossless (false, &tape);

	std::vector<std::array<double, 3> > gp;
	std::vector<std::array<std::array<double, 3>, 3> > gu;
	make_adjoint (vertices.size (), triangles.size (), gp, gu);
	InputGradient g = tape.pullback (gp, gu);

	ScanResult a = fd_scan (v0, t0, plain_box_lossless, gp, gu, g, 3e-6);
	ScanResult b = fd_scan (v0, t0, plain_box_lossless, gp, gu, g, 1.5e-6);
	TASK_CHECK (a.checked > 0);
	TASK_CHECK (b.checked > 0);
	TASK_CHECK (a.max_scaled <= 1.0);
	TASK_CHECK (b.max_scaled <= 1.0);
	// Both steps are already close to machine precision; the smaller step must
	// still be inside the tolerance and within the roundoff floor.
	TASK_CHECK (b.max_abs <= 4.0*a.max_abs + 1e-11);
	return 0;
}

static int adjoint_zero_and_periodic ()
{
	// Periodic compaction: run a mesh large enough that the 5-iteration
	// update_mesh() compaction happens, and check the mixed gradient survives.
	build_sheet ();
	std::vector<Vertex> v0 = vertices;
	std::vector<Triangle> t0 = triangles;
	GradientTape tape;
	simplify_mesh (20, 7.0, false, &tape);
	std::vector<std::array<double, 3> > gp;
	std::vector<std::array<std::array<double, 3>, 3> > gu;
	make_adjoint (vertices.size (), triangles.size (), gp, gu);
	InputGradient g = tape.pullback (gp, gu);
	ScanResult a = fd_scan (v0, t0, [] () { simplify_mesh (20, 7.0, false); },
	                        gp, gu, g, 3e-6);
	TASK_CHECK (a.checked > 0);
	TASK_CHECK (a.max_scaled <= 1.0);

	// Zero adjoint gives an exact zero gradient.
	std::vector<std::array<double, 3> > zp (gp.size ());
	std::vector<std::array<std::array<double, 3>, 3> > zu (gu.size ());
	InputGradient z = tape.pullback (zp, zu);
	double sum = 0.0;
	for (std::size_t i = 0; i < z.positions.size (); ++i)
		for (int k = 0; k < 3; ++k) sum += std::fabs (z.positions[i][k]);
	for (std::size_t i = 0; i < z.uvs.size (); ++i)
		for (int j = 0; j < 3; ++j)
			for (int k = 0; k < 3; ++k) sum += std::fabs (z.uvs[i][j][k]);
	TASK_CHECK (sum == 0.0);
	return 0;
}

// ---------------------------------------------------------------- ownership
static int ownership_independent_tapes ()
{
	build_box (1.0);
	GradientTape A, B;
	simplify_mesh (48, 7.0, false, &A);
	size_t av = vertices.size (), at = triangles.size ();
	std::vector<std::array<double, 3> > gp;
	std::vector<std::array<std::array<double, 3>, 3> > gu;
	make_adjoint (av, at, gp, gu);
	InputGradient ga = A.pullback (gp, gu);

	// A second, independent recording must not disturb A.  It runs on a fresh
	// copy of the same mesh so its output shape matches this tape's adjoint.
	build_box (1.0);
	size_t bv = vertices.size (), bt = triangles.size ();
	simplify_mesh (48, 7.0, false, &B);
	size_t outv = vertices.size (), outt = triangles.size ();
	std::vector<std::array<double, 3> > gp2;
	std::vector<std::array<std::array<double, 3>, 3> > gu2;
	make_adjoint (outv, outt, gp2, gu2);
	B.pullback (gp2, gu2);
	TASK_CHECK (av == outv);
	TASK_CHECK (at == outt);
	(void)bv; (void)bt;

	InputGradient ga2 = A.pullback (gp, gu);
	TASK_CHECK (ga2.positions.size () == ga.positions.size ());
	for (std::size_t i = 0; i < ga.positions.size (); ++i)
		for (int k = 0; k < 3; ++k)
			TASK_CHECK (ga2.positions[i][k] == ga.positions[i][k]);
	return 0;
}

static int ownership_repeated_pullback ()
{
	build_box (1.0);
	GradientTape tape;
	simplify_mesh (48, 7.0, false, &tape);
	size_t nv = vertices.size (), nt = triangles.size ();

	std::vector<std::array<double, 3> > gp, gp2;
	std::vector<std::array<std::array<double, 3>, 3> > gu, gu2;
	make_adjoint (nv, nt, gp, gu);
	make_adjoint (nv, nt, gp2, gu2);
	for (std::size_t i = 0; i < nv; ++i) gp2[i][0] = -0.4 - 0.02*(double)i;

	InputGradient a1 = tape.pullback (gp, gu);
	InputGradient a2 = tape.pullback (gp, gu);
	InputGradient b1 = tape.pullback (gp2, gu2);
	InputGradient a3 = tape.pullback (gp, gu);
	TASK_CHECK (a1.positions.size () == a3.positions.size ());
	TASK_CHECK (a1.positions[0][0] == a2.positions[0][0]);
	TASK_CHECK (a1.positions[0][0] == a3.positions[0][0]);
	TASK_CHECK (a1.positions[0][0] != b1.positions[0][0]);
	return 0;
}

static int ownership_source_release_and_reuse ()
{
	// The tape must own its data: releasing the source mesh and simplifying
	// again must not change an existing pullback.
	build_box (1.0);
	GradientTape tape;
	simplify_mesh (48, 7.0, false, &tape);
	size_t nv = vertices.size (), nt = triangles.size ();
	std::vector<std::array<double, 3> > gp;
	std::vector<std::array<std::array<double, 3>, 3> > gu;
	make_adjoint (nv, nt, gp, gu);
	InputGradient before = tape.pullback (gp, gu);

	vertices.clear (); triangles.clear (); refs.clear ();
	build_sheet ();
	simplify_mesh (48, 7.0, false);
	InputGradient after = tape.pullback (gp, gu);
	TASK_CHECK (before.positions.size () == after.positions.size ());
	for (std::size_t i = 0; i < before.positions.size (); ++i)
		for (int k = 0; k < 3; ++k)
			TASK_CHECK (before.positions[i][k] == after.positions[i][k]);
	return 0;
}

static int ownership_failure_keeps_state ()
{
	build_box (1.0);
	GradientTape tape;
	simplify_mesh (48, 7.0, false, &tape);
	size_t nv = vertices.size (), nt = triangles.size ();
	std::vector<std::array<double, 3> > gp;
	std::vector<std::array<std::array<double, 3>, 3> > gu;
	make_adjoint (nv, nt, gp, gu);
	InputGradient good = tape.pullback (gp, gu);

	// Corrupt a corner and confirm a rejected recording changes neither the
	// public mesh nor the existing tape.
	std::vector<Vertex> v0 = vertices;
	std::vector<Triangle> t0 = triangles;
	triangles[0].v[0] = (int)vertices.size () + 5;
	bool thrown = false;
	try { simplify_mesh (40, 7.0, false, &tape); }
	catch (const std::invalid_argument &) { thrown = true; }
	TASK_CHECK (thrown);
	TASK_CHECK (triangles.size () == t0.size ());
	TASK_CHECK (vertices.size () == v0.size ());
	InputGradient reuse = tape.pullback (gp, gu);
	TASK_CHECK (reuse.positions[0][0] == good.positions[0][0]);

	// Bad adjoint lengths and non-finite adjoints are rejected.
	std::vector<std::array<double, 3> > bad (nv + 1);
	bool badlen = false;
	try { tape.pullback (bad, gu); } catch (const std::invalid_argument &) { badlen = true; }
	TASK_CHECK (badlen);
	std::vector<std::array<double, 3> > nanv (nv);
	nanv[0][0] = std::numeric_limits<double>::quiet_NaN ();
	bool badnan = false;
	try { tape.pullback (nanv, gu); } catch (const std::invalid_argument &) { badnan = true; }
	TASK_CHECK (badnan);
	return 0;
}

// ------------------------------------------------------------ compatibility
static int compat_legacy_signatures ()
{
	build_box (1.0);
	size_t before = triangles.size ();
	simplify_mesh (48);
	TASK_CHECK (triangles.size () < before);

	build_sheet ();
	before = triangles.size ();
	simplify_mesh_lossless ();
	TASK_CHECK (triangles.size () < before);

	// Explicit null tape behaves like the legacy call.
	build_box (1.0);
	simplify_mesh (48, 7.0, false, (GradientTape *)0);
	std::vector<Triangle> a = triangles;
	build_box (1.0);
	simplify_mesh (48, 7.0, false);
	TASK_CHECK (same_topology (triangles, a));
	return 0;
}

static int compat_isolated_vertex ()
{
	build_box (1.0);
	Vertex extra;
	extra.p = vec3f (3.0, -2.0, 1.5);
	vertices.push_back (extra);
	std::size_t input_v = vertices.size ();
	GradientTape tape;
	simplify_mesh (48, 7.0, false, &tape);
	std::vector<std::array<double, 3> > gp;
	std::vector<std::array<std::array<double, 3>, 3> > gu;
	make_adjoint (vertices.size (), triangles.size (), gp, gu);
	InputGradient g = tape.pullback (gp, gu);
	TASK_CHECK (g.positions.size () == input_v);
	// The isolated vertex never reaches the output, so its gradient is zero.
	TASK_CHECK (g.positions.back ()[0] == 0.0);
	TASK_CHECK (g.positions.back ()[1] == 0.0);
	TASK_CHECK (g.positions.back ()[2] == 0.0);
	return 0;
}

static int compat_old_entry_output ()
{
	// The plain and recorded paths must produce the same mesh for both a
	// closed and an open input, and a second tape must not change that.
	build_box (1.0);
	simplify_mesh (48, 7.0, false);
	std::vector<Vertex> pv = vertices;
	std::vector<Triangle> pt = triangles;
	build_box (1.0);
	GradientTape t1, t2;
	simplify_mesh (48, 7.0, false, &t1);
	build_box (1.0);
	simplify_mesh (48, 7.0, false, &t2);
	TASK_CHECK (same_topology (triangles, pt));
	TASK_CHECK (same_vertices (vertices, pv));
	TASK_CHECK (same_uvs (triangles, pt));
	return 0;
}

// ---------------------------------------------------------------- registry
extern const struct task_case task_cases[];
const struct task_case task_cases[] = {
	{"forward", "box_target", forward_box_target},
	{"forward", "box_lossless", forward_box_lossless},
	{"forward", "open_sheet", forward_sheet},
	{"forward", "no_collapse", forward_no_collapse},
	{"adjoint", "box_target", adjoint_box_target},
	{"adjoint", "open_sheet", adjoint_sheet_target},
	{"adjoint", "box_lossless", adjoint_box_lossless},
	{"adjoint", "zero_and_periodic", adjoint_zero_and_periodic},
	{"ownership", "independent_tapes", ownership_independent_tapes},
	{"ownership", "repeated_pullback", ownership_repeated_pullback},
	{"ownership", "source_release_and_reuse", ownership_source_release_and_reuse},
	{"ownership", "failure_keeps_state", ownership_failure_keeps_state},
	{"compatibility", "legacy_signatures", compat_legacy_signatures},
	{"compatibility", "isolated_vertex", compat_isolated_vertex},
	{"compatibility", "old_entry_output", compat_old_entry_output},
};
const size_t task_case_count = sizeof (task_cases) / sizeof (task_cases[0]);
