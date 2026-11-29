// Example: analytic reverse-mode gradient of a simplified mesh.
//
// Builds a small closed, textured mesh, simplifies it while recording, and
// pulls a mixed position / uv cotangent back to the input vertices and
// triangle corners.  Writes trace.txt with three lines:
//
//   faces N              number of output triangles
//   position_gradient P  norm of the position gradient
//   uv_gradient U        norm of the uv gradient
//
// Usage: trace <output-directory>
//
#include "src.cmd/SimplifyTrace.h"
#include "src.cmd/Simplify.h"

#include <array>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

using namespace Simplify;

namespace
{
	void build_mesh ()
	{
		vertices.clear ();
		triangles.clear ();
		refs.clear ();

		const int lat = 6, lon = 10;
		std::vector<std::vector<int> > ring (lat + 1);
		for (int i = 0; i <= lat; ++i)
		{
			double theta = 3.14159265358979323846 * i / lat;
			int n = (i == 0 || i == lat) ? 1 : lon;
			ring[i].resize (n);
			for (int j = 0; j < n; ++j)
			{
				double phi = 2.0*3.14159265358979323846 * j / lon;
				double r = 1.0 + 0.12*sin (1.7*theta + 0.4)*cos (1.3*phi);
				Vertex v;
				v.p = vec3f (1.27*r*sin(theta)*cos(phi) + 0.05*sin (2.0*phi),
				             0.98*r*sin(theta)*sin(phi),
				             1.11*r*cos(theta) + 0.04*cos (1.5*theta));
				ring[i][j] = (int)vertices.size ();
				vertices.push_back (v);
			}
		}

		int material = 0;
		for (int i = 0; i < lat; ++i)
		{
			int n0 = (int)ring[i].size (), n1 = (int)ring[i+1].size ();
			std::vector<std::array<int, 3> > tris;
			if (n0 == 1)
				for (int j = 0; j < n1; ++j)
				{
					std::array<int, 3> t = {{ ring[i][0], ring[i+1][j], ring[i+1][(j+1)%n1] }};
					tris.push_back (t);
				}
			else if (n1 == 1)
				for (int j = 0; j < n0; ++j)
				{
					std::array<int, 3> t = {{ ring[i][j], ring[i][(j+1)%n0], ring[i+1][0] }};
					tris.push_back (t);
				}
			else
				for (int j = 0; j < n0; ++j)
				{
					int a = ring[i][j], b = ring[i][(j+1)%n0];
					int c = ring[i+1][j], d = ring[i+1][(j+1)%n1];
					std::array<int, 3> t0 = {{ a, b, d }};
					std::array<int, 3> t1 = {{ a, d, c }};
					tris.push_back (t0);
					tris.push_back (t1);
				}
			for (std::size_t k = 0; k < tris.size (); ++k)
			{
				Triangle t;
				t.deleted = 0; t.dirty = 0; t.attr = TEXCOORD;
				t.material = material++ % 3;
				t.v[0] = tris[k][0]; t.v[1] = tris[k][1]; t.v[2] = tris[k][2];
				for (int m = 0; m < 3; ++m)
				{
					const vec3f & p = vertices[t.v[m]].p;
					t.uvs[m] = vec3f (0.85*p.x + 0.2*p.z,
					                  0.8*p.y + 0.1*p.x,
					                  0.3*p.z + 0.05*p.y);
				}
				triangles.push_back (t);
			}
		}
	}

	double norm3 (double x, double y, double z)
	{
		return std::sqrt (x*x + y*y + z*z);
	}
}

int main (int argc, char ** argv)
{
	if (argc < 2)
	{
		std::printf ("usage: %s <output-directory>\n", argv[0]);
		return 1;
	}
	std::string dir = argv[1];

	build_mesh ();
	const std::size_t input_triangles = triangles.size ();

	GradientTape tape;
	int target = (int)(input_triangles * 0.6);
	simplify_mesh (target, 7.0, false, &tape);

	// A mixed objective: weight positions and per-corner uvs by smooth,
	// non-trivial cotangents (all three uv components participate).
	std::vector<std::array<double, 3> > gp (vertices.size ());
	std::vector<std::array<std::array<double, 3>, 3> > gu (triangles.size ());
	for (std::size_t i = 0; i < gp.size (); ++i)
	{
		gp[i][0] = std::sin (0.7*(double)i + 0.1);
		gp[i][1] = std::cos (0.5*(double)i + 0.4);
		gp[i][2] = 0.3*std::sin (0.31*(double)i);
	}
	for (std::size_t i = 0; i < gu.size (); ++i)
		for (int j = 0; j < 3; ++j)
		{
			gu[i][j][0] = 0.11 + 0.03*std::cos (0.2*(double)i + (double)j);
			gu[i][j][1] = -0.07 + 0.02*std::sin (0.15*(double)i);
			gu[i][j][2] = 0.05 + 0.01*(double)j;
		}

	InputGradient g = tape.pullback (gp, gu);

	double pnorm = 0.0, unorm = 0.0;
	for (std::size_t i = 0; i < g.positions.size (); ++i)
		pnorm += g.positions[i][0]*g.positions[i][0]
		       + g.positions[i][1]*g.positions[i][1]
		       + g.positions[i][2]*g.positions[i][2];
	for (std::size_t i = 0; i < g.uvs.size (); ++i)
		for (int j = 0; j < 3; ++j)
			unorm += g.uvs[i][j][0]*g.uvs[i][j][0]
			       + g.uvs[i][j][1]*g.uvs[i][j][1]
			       + g.uvs[i][j][2]*g.uvs[i][j][2];
	pnorm = std::sqrt (pnorm);
	unorm = std::sqrt (unorm);

	std::string path = dir + "/trace.txt";
	FILE * f = std::fopen (path.c_str (), "w");
	if (!f)
	{
		std::printf ("cannot write %s\n", path.c_str ());
		return 1;
	}
	std::fprintf (f, "faces %zu\n", triangles.size ());
	std::fprintf (f, "position_gradient %.17g\n", pnorm);
	std::fprintf (f, "uv_gradient %.17g\n", unorm);
	std::fclose (f);

	std::printf ("faces %zu, position gradient %g, uv gradient %g\n",
	             triangles.size (), pnorm, unorm);
	std::printf ("wrote %s\n", path.c_str ());
	return 0;
}
