/*
** Open-wire (polyline) example for libtess2 -- console only, no window/GUI.
**
** A square panel with a square hole is tessellated together with two open
** wires added via tessAddWire():
**
**   wire A: (-2,5) -> (12,5)
**     starts outside the panel, crosses the left edge, passes straight
**     through the hole, and exits through the right edge.
**   wire B: (8,-2) -> (8,5) -> (2,5)
**     starts outside below the panel, enters through the bottom edge,
**     turns at (8,5) and stops with its endpoint inside the panel.
**
** The wires cross each other at (8,5) and overlap collinearly along y=5
** for 2 <= x <= 8, so the shared part must become a single mesh edge.
** Wire pieces inside the hole or outside the panel are clipped away.
**
** For every output triangle the example prints the wire edge flags
** (tessGetElementEdgeFlags) and the neighbour indices (adjacency), and
** finally the total triangle area.  Everything is run twice: once with
** TESS_CONSTRAINED_DELAUNAY_TRIANGULATION disabled and once enabled, so
** both results can be compared side by side.
**
** Build (from the repository root):
**   cc -std=c99 -O2 -IInclude -o wire_panel Examples/wire_panel.c \
**      Source/tess.c Source/mesh.c Source/geom.c Source/sweep.c \
**      Source/dict.c Source/priorityq.c Source/bucketalloc.c -lm
** Run:
**   ./wire_panel
*/

#include "tesselator.h"

#include <math.h>
#include <stdio.h>

/* Panel outer boundary, 10x10, CCW. */
static const TESSreal panel[][2] = { {0,0}, {10,0}, {10,10}, {0,10} };
/* Hole, 2x2, CW (opposite orientation, so it is a hole under TESS_WINDING_NONZERO). */
static const TESSreal hole[][2] = { {4,4}, {4,6}, {6,6}, {6,4} };
/* Wire A: in from the outside, straight through the hole. */
static const TESSreal wireA[][2] = { {-2,5}, {12,5} };
/* Wire B: in from below, last endpoint stops inside the panel. */
static const TESSreal wireB[][2] = { {8,-2}, {8,5}, {2,5} };

#define PANEL_AREA 96.0          /* 10*10 - 2*2 */
#define KEPT_WIRE_LENGTH 13.0    /* y=5: [0,4]+[6,10], x=8: [0,5] */

static double triArea2(const TESSreal* a, const TESSreal* b, const TESSreal* c)
{
	return (b[0]-a[0])*(c[1]-a[1]) - (c[0]-a[0])*(b[1]-a[1]);
}

static int insideHole(double x, double y)
{
	return x > 4.0 && x < 6.0 && y > 4.0 && y < 6.0;
}

static int insidePanel(double x, double y)
{
	const double eps = 1e-5;
	return x >= -eps && x <= 10.0+eps && y >= -eps && y <= 10.0+eps;
}

static int runCase(int useDelaunay)
{
	TESStesselator* tess = tessNewTess(NULL);
	const TESSreal normal[3] = {0,0,1};
	const TESSreal* verts;
	const TESSindex* elems;
	const TESSindex* vidx;
	const unsigned char* flags;
	int ntris, nverts, i, j, j2;
	int errors = 0;
	int wireSides = 0;
	double area = 0.0, wireLen = 0.0;

	tessSetOption(tess, TESS_CONSTRAINED_DELAUNAY_TRIANGULATION, useDelaunay);
	tessAddContour(tess, 2, panel, sizeof(panel[0]), 4);
	tessAddContour(tess, 2, hole, sizeof(hole[0]), 4);
	tessAddWire(tess, 2, wireA, sizeof(wireA[0]), 2);
	tessAddWire(tess, 2, wireB, sizeof(wireB[0]), 3);

	if (!tessTesselate(tess, TESS_WINDING_NONZERO, TESS_CONNECTED_POLYGONS, 3, 2, normal)) {
		printf("delaunay=%d: tessellation FAILED (status=%d)\n", useDelaunay, (int)tessGetStatus(tess));
		tessDeleteTess(tess);
		return 1;
	}

	ntris = tessGetElementCount(tess);
	nverts = tessGetVertexCount(tess);
	verts = tessGetVertices(tess);
	vidx = tessGetVertexIndices(tess);
	elems = tessGetElements(tess);
	flags = tessGetElementEdgeFlags(tess);

	printf("=== delaunay=%d: %d triangles, %d vertices ===\n", useDelaunay, ntris, nverts);
	if (!flags) {
		printf("  ERROR: tessGetElementEdgeFlags returned NULL\n");
		errors++;
	}

	for (i = 0; i < ntris; i++) {
		const TESSindex* v = &elems[i*6];
		const TESSindex* n = &elems[i*6+3];
		const unsigned char* w = flags ? &flags[i*3] : NULL;
		double a2;
		printf("  tri %2d: v=(%2d,%2d,%2d) n=(%2d,%2d,%2d) wire=(%d,%d,%d)  #",
			i, v[0], v[1], v[2], n[0], n[1], n[2],
			w ? w[0] : -1, w ? w[1] : -1, w ? w[2] : -1);
		for (j = 0; j < 3; j++)
			printf(" (%g,%g)", verts[v[j]*2], verts[v[j]*2+1]);
		printf("\n");

		a2 = triArea2(&verts[v[0]*2], &verts[v[1]*2], &verts[v[2]*2]);
		if (a2 <= 1e-12) {
			printf("    ERROR: degenerate triangle (area2=%g)\n", a2);
			errors++;
		}
		area += a2 * 0.5;

		for (j = 0; j < 3; j++) {
			const TESSreal* p0 = &verts[v[j]*2];
			const TESSreal* p1 = &verts[v[(j+1)%3]*2];
			double mx = 0.5*(p0[0]+p1[0]), my = 0.5*(p0[1]+p1[1]);
			if (!w || !w[j])
				continue;
			wireSides++;
			wireLen += 0.5 * hypot(p1[0]-p0[0], p1[1]-p0[1]);
			/* A kept wire edge is interior: both sides must stay connected. */
			if (n[j] == TESS_UNDEF) {
				printf("    ERROR: wire edge %d of tri %d has no neighbour\n", j, i);
				errors++;
			}
			/* Clipping: no wire piece may sit in the hole or outside the panel. */
			if (insideHole(mx, my) || !insidePanel(mx, my)) {
				printf("    ERROR: wire edge midpoint (%g,%g) not clipped\n", mx, my);
				errors++;
			}
		}
	}

	/* Adjacency symmetry: neighbour relation and wire flag must agree on
	** both sides of every shared edge. */
	for (i = 0; i < ntris; i++) {
		const TESSindex* v = &elems[i*6];
		const TESSindex* n = &elems[i*6+3];
		for (j = 0; j < 3; j++) {
			TESSindex k = n[j];
			const TESSindex* vk;
			const TESSindex* nk;
			int found = 0;
			if (k == TESS_UNDEF)
				continue;
			if (k < 0 || k >= ntris) {
				printf("    ERROR: tri %d edge %d neighbour %d out of range\n", i, j, k);
				errors++;
				continue;
			}
			vk = &elems[k*6];
			nk = &elems[k*6+3];
			for (j2 = 0; j2 < 3; j2++) {
				if (vk[j2] == v[(j+1)%3] && vk[(j2+1)%3] == v[j]) {
					found = 1;
					if (nk[j2] != i) {
						printf("    ERROR: adjacency mismatch tri %d <-> tri %d\n", i, k);
						errors++;
					}
					if (flags && flags[k*3+j2] != flags[i*3+j]) {
						printf("    ERROR: wire flag mismatch tri %d <-> tri %d\n", i, k);
						errors++;
					}
				}
			}
			if (!found) {
				printf("    ERROR: tri %d edge %d not found in neighbour %d\n", i, j, k);
				errors++;
			}
		}
	}

	printf("  total area      = %.4f (expected %.4f)\n", area, PANEL_AREA);
	printf("  wire edges      = %d (shared by %d triangle sides)\n", wireSides/2, wireSides);
	printf("  kept wire length= %.4f (expected %.4f)\n", wireLen, KEPT_WIRE_LENGTH);
	if (fabs(area - PANEL_AREA) > 1e-4) {
		printf("  ERROR: area mismatch\n");
		errors++;
	}
	if (fabs(wireLen - KEPT_WIRE_LENGTH) > 1e-4) {
		printf("  ERROR: kept wire length mismatch\n");
		errors++;
	}
	(void)vidx;
	printf("  %s\n", errors ? "FAILED" : "OK");
	tessDeleteTess(tess);
	return errors;
}

int main(void)
{
	int err0 = runCase(0);
	int err1 = runCase(1);
	printf("=== summary: delaunay=off %s, delaunay=on %s ===\n",
		err0 ? "FAILED" : "OK", err1 ? "FAILED" : "OK");
	return (err0 || err1) ? 1 : 0;
}
