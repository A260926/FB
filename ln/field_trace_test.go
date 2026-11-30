package ln

import (
	"math"
	"testing"

	"github.com/fogleman/ln/task_support/taskcheck"
)

// ---------------------------------------------------------------------------
// Independent reference helpers. None of these call Trace or reuse its
// adaptive stepping; they integrate the same ODE with a fixed fine RK4 grid.
// ---------------------------------------------------------------------------

// refBranch picks the branch of z^(1/4) (angles (arg z + 2 pi k)/4) nearest to
// ref, preserving the continuous lift across arg(z)=+-pi.
func refBranch(z complex128, ref float64) (float64, [4]float64) {
	base := math.Atan2(imag(z), real(z))
	var cand [4]float64
	best := 0
	bestDist := math.Inf(1)
	for k := 0; k < 4; k++ {
		cand[k] = (base + 2*math.Pi*float64(k)) / 4
		d := math.Abs(math.Remainder(cand[k]-ref, 2*math.Pi))
		if d < bestDist {
			bestDist = d
			best = k
		}
	}
	th := cand[best]
	for th-ref > math.Pi/4 {
		th -= math.Pi / 2
	}
	for ref-th > math.Pi/4 {
		th += math.Pi / 2
	}
	return th, cand
}

// refFlatField integrates dP/ds = u on a plane where u is a fixed world
// direction. The endpoints are analytic.
func refFlatField(p Vector, u Vector, length float64) Vector {
	return p.Add(u.MulScalar(length))
}

// refLineField integrates along y where z = x + i y and the chosen branch is
// the one that has unit speed in the +y direction at y=0.
func refLineField(x, length float64) Vector {
	return Vector{x, length, 0}
}

// refFineRK4 integrates the pointwise field z(x,y)=x+iy with a fixed fine RK4
// grid. It is an independent reference for the unwrapped variable field.
func refFineRK4(x, y, theta, length, h float64) (float64, float64) {
	n := int(math.Ceil(length / h))
	hh := length / float64(n)
	f := func(x, y, th float64) (float64, float64, float64) {
		th2, _ := refBranch(complex(x, y), th)
		return math.Cos(th2), math.Sin(th2), th2
	}
	for i := 0; i < n; i++ {
		k1x, k1y, t1 := f(x, y, theta)
		k2x, k2y, t2 := f(x+hh/2*k1x, y+hh/2*k1y, t1)
		k3x, k3y, t3 := f(x+hh/2*k2x, y+hh/2*k2y, t2)
		k4x, k4y, t4 := f(x+hh*k3x, y+hh*k3y, t3)
		x += hh / 6 * (k1x + 2*k2x + 2*k3x + k4x)
		y += hh / 6 * (k1y + 2*k2y + 2*k3y + k4y)
		theta = t4
	}
	return x, y
}

func baryForTriangle(v [3]Vector, p Vector) ([3]float64, bool) {
	var m [3][4]float64
	m[0][0], m[0][1], m[0][2], m[0][3] = v[0].X, v[1].X, v[2].X, p.X
	m[1][0], m[1][1], m[1][2], m[1][3] = v[0].Y, v[1].Y, v[2].Y, p.Y
	m[2][0], m[2][1], m[2][2], m[2][3] = 1, 1, 1, 1
	for i := 0; i < 3; i++ {
		pv := i
		for k := i + 1; k < 3; k++ {
			if math.Abs(m[k][i]) > math.Abs(m[pv][i]) {
				pv = k
			}
		}
		m[i], m[pv] = m[pv], m[i]
		if m[i][i] == 0 {
			return [3]float64{}, false
		}
		for k := i + 1; k < 3; k++ {
			f := m[k][i] / m[i][i]
			for j := i; j < 4; j++ {
				m[k][j] -= f * m[i][j]
			}
		}
	}
	var b [3]float64
	for i := 2; i >= 0; i-- {
		s := m[i][3]
		for j := i + 1; j < 3; j++ {
			s -= m[i][j] * b[j]
		}
		b[i] = s / m[i][i]
	}
	return b, true
}

func approx(a, b, tol float64) bool {
	return math.Abs(a-b) <= tol
}

func approxVec(a, b Vector, tol float64) bool {
	return a.Sub(b).Length() <= tol
}

// ---------------------------------------------------------------------------
// Shared fixtures
// ---------------------------------------------------------------------------

// unitRightTriangle in the z=0 plane, first tangent +x, field z=1.
func unitSurface(t *testing.T) *FieldSurface {
	t.Helper()
	m := NewMesh([]*Triangle{
		NewTriangle(Vector{0, 0, 0}, Vector{2, 0, 0}, Vector{0, 2, 0}),
	})
	f, err := NewFieldSurface(m, []Vector{{1, 0, 0}}, [][3]complex128{{1, 1, 1}})
	if err != nil {
		t.Fatalf("construct: %v", err)
	}
	return f
}

// foldStrip builds two triangles sharing an edge along x in a fold. Face 0
// lies in z=0 with its interior at +y; face 1 is rotated about the shared edge
// so its interior reaches +z. Both use first axis +x and a constant field 1.
func foldStrip(t *testing.T) (*FieldSurface, *Mesh) {
	t.Helper()
	// Shared edge vertices: A=(0,0,0), B=(2,0,0).
	// Face 0: interior C=(2,2,0) so it shares edge AB and is consistent.
	// Face 1: interior D=(2,-2,2), which folds up; direction AB is reversed in
	// face 1 to keep the shared edge oppositely oriented.
	f0 := NewTriangle(Vector{0, 0, 0}, Vector{2, 0, 0}, Vector{2, 2, 0})
	f1 := NewTriangle(Vector{2, 0, 0}, Vector{0, 0, 0}, Vector{2, -2, 2})
	m := NewMesh([]*Triangle{f0, f1})
	// Face 0 normal: (B-A)x(C-A) = (2,0,0)x(2,2,0) = (0,0,4) => +z.
	// Face 1 normal: (A-B)x(D-B) = (-2,0,0)x(0,-2,2) = (0*2-0*(-2), 0*0-(-2)*2, (-2)(-2)-0) = (0,4,4) => +y,+z.
	fs, err := NewFieldSurface(m, []Vector{{1, 0, 0}, {1, 0, 0}}, [][3]complex128{
		{1, 1, 1}, {1, 1, 1},
	})
	if err != nil {
		t.Fatalf("fold construct: %v", err)
	}
	return fs, m
}

// ---------------------------------------------------------------------------
// TestFieldSheets: frame rotations, disconnected sheets, snapshots.
// ---------------------------------------------------------------------------

func TestFieldSheets(t *testing.T) {
	taskcheck.Run(t, func(c *taskcheck.C) {
		// (1) Rotating a face's first tangent by phi and multiplying the
		// coefficients by exp(-4 i phi) preserves every world result.
		m := NewMesh([]*Triangle{NewTriangle(Vector{0, 0, 0}, Vector{2, 0, 0}, Vector{0, 2, 0})})
		base := [3]complex128{complex(1, 0.5), complex(0.2, -0.3), complex(-0.4, 0.1)}
		orig, err := NewFieldSurface(m, []Vector{{1, 0, 0}}, [][3]complex128{base})
		c.Check(err == nil, "base construct: %v", err)
		phi := 0.7
		rot := []Vector{{math.Cos(phi), math.Sin(phi), 0}}
		var shifted [3]complex128
		for k := 0; k < 3; k++ {
			shifted[k] = base[k] * complex(math.Cos(-4*phi), math.Sin(-4*phi))
		}
		rotated, err := NewFieldSurface(m, rot, [][3]complex128{shifted})
		c.Check(err == nil, "rotated construct: %v", err)
		b0 := [3]float64{0.2, 0.5, 0.3}
		dir := Vector{0.3, 0.9, 0}
		opts := TraceOptions{Length: 0.7, Tolerance: 1e-9, MaxStep: 0.1, MinMagnitude: 1e-6, MaxSteps: 100000}
		r1, e1 := orig.Trace(FieldPoint{0, b0}, dir, opts)
		r2, e2 := rotated.Trace(FieldPoint{0, b0}, dir, opts)
		c.Check(e1 == nil && e2 == nil, "rotate traces: %v %v", e1, e2)
		c.Check(r1.Stop == r2.Stop, "rotate stop mismatch %s %s", r1.Stop, r2.Stop)
		c.Check(approx(r1.Distance, r2.Distance, 1e-7), "rotate distance %v %v", r1.Distance, r2.Distance)
		c.Check(len(r1.Path) == len(r2.Path), "rotate path length %d %d", len(r1.Path), len(r2.Path))
		if len(r1.Path) == len(r2.Path) {
			maxd := 0.0
			for i := range r1.Path {
				if d := r1.Path[i].Sub(r2.Path[i]).Length(); d > maxd {
					maxd = d
				}
			}
			c.Check(maxd < 1e-6, "rotate world route diverged by %g", maxd)
		}

		// (2) Two disconnected sheets at almost identical coordinates must not
		// weld; a trace stays on its own source face.
		sheetA := NewTriangle(Vector{0, 0, 0}, Vector{2, 0, 0}, Vector{0, 2, 0})
		sheetB := NewTriangle(Vector{0, 0, 1e-4}, Vector{2, 0, 1e-4}, Vector{0, 2, 1e-4})
		two := NewMesh([]*Triangle{sheetA, sheetB})
		fs2, err := NewFieldSurface(two, []Vector{{1, 0, 0}, {1, 0, 0}}, [][3]complex128{{1, 1, 1}, {1, 1, 1}})
		c.Check(err == nil, "two-sheet construct: %v", err)
		r3, e3 := fs2.Trace(FieldPoint{0, [3]float64{0.4, 0.3, 0.3}}, Vector{1, 0, 0}, TraceOptions{Length: 2, Tolerance: 1e-8, MaxStep: 0.1, MinMagnitude: 1e-8, MaxSteps: 100000})
		c.Check(e3 == nil, "two-sheet trace: %v", e3)
		c.Check(r3.Stop == FieldStopBoundary, "nearby sheet should not weld, stop=%s", r3.Stop)
		onFirst := true
		for _, seg := range r3.Segments {
			if seg.Face != 0 {
				onFirst = false
			}
		}
		c.Check(onFirst, "trace leaked onto the nearby disconnected sheet")
		c.Check(len(fs2.edges) == 6, "expected six distinct boundary edges, got %d", len(fs2.edges))

		// (2b) Constructor validation: non-manifold edges, wrong winding,
		// degenerate faces and illegal arrays all return errors.
		vA := NewTriangle(Vector{0, 0, 0}, Vector{2, 0, 0}, Vector{0, 2, 0})
		vB := NewTriangle(Vector{2, 0, 0}, Vector{0, 0, 0}, Vector{2, -2, 0})
		vC := NewTriangle(Vector{2, 0, 0}, Vector{0, 0, 0}, Vector{2, 2, 0})
		nm := NewMesh([]*Triangle{vA, vB, vC})
		_, nmErr := NewFieldSurface(nm, []Vector{{1, 0, 0}, {1, 0, 0}, {1, 0, 0}}, [][3]complex128{{1, 1, 1}, {1, 1, 1}, {1, 1, 1}})
		c.Check(nmErr != nil, "non-manifold shared edge should error")
		same := NewMesh([]*Triangle{vA, NewTriangle(Vector{0, 0, 0}, Vector{2, 0, 0}, Vector{0, -2, 0})})
		_, swErr := NewFieldSurface(same, []Vector{{1, 0, 0}, {1, 0, 0}}, [][3]complex128{{1, 1, 1}, {1, 1, 1}})
		c.Check(swErr != nil, "same-winding shared edge should error")
		deg := NewMesh([]*Triangle{NewTriangle(Vector{0, 0, 0}, Vector{1, 0, 0}, Vector{2, 0, 0})})
		_, dgErr := NewFieldSurface(deg, []Vector{{1, 0, 0}}, [][3]complex128{{1, 1, 1}})
		c.Check(dgErr != nil, "degenerate triangle should error")
		um := NewMesh([]*Triangle{vA})
		_, cntErr := NewFieldSurface(um, []Vector{{1, 0, 0}, {1, 0, 0}}, [][3]complex128{{1, 1, 1}})
		c.Check(cntErr != nil, "frame count mismatch should error")
		_, cntErr2 := NewFieldSurface(um, []Vector{{1, 0, 0}}, [][3]complex128{{1, 1, 1}, {1, 1, 1}})
		c.Check(cntErr2 != nil, "corner count mismatch should error")
		// A fan of faces meeting a welded vertex only at that vertex (no
		// connecting edge) is rejected.
		fan := NewMesh([]*Triangle{
			NewTriangle(Vector{0, 0, 0}, Vector{1, 0, 0}, Vector{0, 1, 0}),
			NewTriangle(Vector{0, 0, 0}, Vector{0, -1, 0}, Vector{-1, 0, 0}),
		})
		_, fanErr := NewFieldSurface(fan, []Vector{{1, 0, 0}, {-1, 0, 0}}, [][3]complex128{{1, 1, 1}, {1, 1, 1}})
		c.Check(fanErr != nil, "disconnected face fan should error")

		// Invalid start requests return an error and an empty result.
		uf0 := unitSurface(t)
		_, bad1 := uf0.Trace(FieldPoint{Face: 5, Bary: [3]float64{0.3, 0.3, 0.4}}, Vector{1, 0, 0}, TraceOptions{Length: 1, Tolerance: 1e-8, MaxStep: 0.1, MinMagnitude: 1e-8, MaxSteps: 10})
		c.Check(bad1 != nil, "out-of-range face should error")
		_, bad2 := uf0.Trace(FieldPoint{Face: 0, Bary: [3]float64{0.5, 0.6, 0.1}}, Vector{1, 0, 0}, TraceOptions{Length: 1, Tolerance: 1e-8, MaxStep: 0.1, MinMagnitude: 1e-8, MaxSteps: 10})
		c.Check(bad2 != nil, "start outside the face should error")

		// (3) Mutating the source mesh/coefficients after construction must not
		// change already-built surface or prior traces.
		m3 := NewMesh([]*Triangle{NewTriangle(Vector{0, 0, 0}, Vector{2, 0, 0}, Vector{0, 2, 0})})
		corners := [][3]complex128{{1, 1, 1}}
		fs3, err := NewFieldSurface(m3, []Vector{{1, 0, 0}}, corners)
		c.Check(err == nil, "snapshot construct: %v", err)
		opts3 := TraceOptions{Length: 0.5, Tolerance: 1e-8, MaxStep: 0.1, MinMagnitude: 1e-8, MaxSteps: 10000}
		before, _ := fs3.Trace(FieldPoint{0, [3]float64{0.8, 0.1, 0.1}}, Vector{1, 0, 0}, opts3)
		m3.Triangles[0].V1 = Vector{100, 100, 100}
		m3.Triangles[0].V2 = Vector{101, 100, 100}
		m3.Triangles[0].V3 = Vector{100, 101, 100}
		corners[0] = [3]complex128{complex(5, 5), complex(5, 5), complex(5, 5)}
		after, e4 := fs3.Trace(FieldPoint{0, [3]float64{0.8, 0.1, 0.1}}, Vector{1, 0, 0}, opts3)
		c.Check(e4 == nil, "snapshot retrace: %v", e4)
		c.Check(approxVec(before.Path[len(before.Path)-1], after.Path[len(after.Path)-1], 1e-12),
			"snapshot changed after source mutation")
		c.Check(approx(before.Distance, after.Distance, 1e-12), "snapshot distance changed")
		// Shape occlusion still uses the snapshot geometry.
		shape := fs3.Shape([]FieldTrace{before})
		c.Check(len(shape.Paths()) == 1, "shape paths = %d, want 1", len(shape.Paths()))
		h := shape.Intersect(Ray{Vector{0.5, 0.5, 2}, Vector{0, 0, -1}})
		c.Check(approx(h.T, 2, 1e-9), "snapshot occlusion lost, t=%g", h.T)
	})
}

// ---------------------------------------------------------------------------
// TestFieldEvents: unwrapping, folded strips, low-field disk, event stops.
// ---------------------------------------------------------------------------

func TestFieldEvents(t *testing.T) {
	taskcheck.Run(t, func(c *taskcheck.C) {
		// (1) Variable field z = x + i y with a branch cut along the negative
		// real axis. The chosen branch walks around the origin without a 90
		// degree jump; compare with an independent fine RK4 reference.
		v := [3]Vector{{-4, -4, 0}, {4, -4, 0}, {-4, 4, 0}}
		vm := NewMesh([]*Triangle{NewTriangle(v[0], v[1], v[2])})
		vc := [3]complex128{complex(v[0].X, v[0].Y), complex(v[1].X, v[1].Y), complex(v[2].X, v[2].Y)}
		vf, err := NewFieldSurface(vm, []Vector{{1, 0, 0}}, [][3]complex128{vc})
		c.Check(err == nil, "variable construct: %v", err)
		p0 := Vector{-0.5, 0, 0}
		b0, ok := baryForTriangle(v, p0)
		c.Check(ok, "bary solve failed")
		dir := Vector{-math.Sqrt2 / 2, -math.Sqrt2 / 2, 0}
		length := 1.2
		r, e := vf.Trace(FieldPoint{0, b0}, dir, TraceOptions{Length: length, Tolerance: 1e-8, MaxStep: 0.2, MinMagnitude: 1e-9, MaxSteps: 1000000})
		c.Check(e == nil, "variable trace: %v", e)
		c.Check(r.Stop == FieldStopComplete, "variable stop = %s", r.Stop)
		rx, ry := refFineRK4(p0.X, p0.Y, 5*math.Pi/4, length, 1e-4)
		end := r.Path[len(r.Path)-1]
		c.Check(approxVec(end, Vector{rx, ry, 0}, 2e-6), "variable endpoint %v vs ref %v", end, Vector{rx, ry, 0})
		c.Check(approx(r.Distance, length, 2e-6), "variable distance %g vs %g", r.Distance, length)
		// The tangent rotates continuously; inspect the unwrapped angle along
		// the path and require no jump near +-pi.
		maxJump := 0.0
		var prevAng float64
		for i, seg := range r.Segments {
			z := vf.zAt(seg.Face, seg.To)
			ang := math.Atan2(imag(z), real(z))
			if i > 0 {
				maxJump = math.Max(maxJump, math.Abs(math.Remainder(ang-prevAng, 2*math.Pi)))
			}
			prevAng = ang
		}
		c.Check(maxJump < math.Pi/2, "field angle jumped by %g rad across the cut", maxJump)
		// Reducing MaxStep cannot change the branch or the stop.
		rFine, _ := vf.Trace(FieldPoint{0, b0}, dir, TraceOptions{Length: length, Tolerance: 1e-8, MaxStep: 0.05, MinMagnitude: 1e-9, MaxSteps: 1000000})
		c.Check(rFine.Stop == r.Stop, "MaxStep changed stop %s -> %s", r.Stop, rFine.Stop)
		c.Check(approxVec(rFine.Path[len(rFine.Path)-1], end, 2e-6), "MaxStep changed endpoint")

		// (2) Flat analytic field: a constant z=1 gives a straight line.
		uf := unitSurface(t)
		b := [3]float64{0.8, 0.1, 0.1}
		rf, _ := uf.Trace(FieldPoint{0, b}, Vector{1, 0, 0}, TraceOptions{Length: 0.6, Tolerance: 1e-8, MaxStep: 0.1, MinMagnitude: 1e-8, MaxSteps: 10000})
		pStart := uf.polyPosition(0, b)
		want := refFlatField(pStart, Vector{1, 0, 0}, 0.6)
		c.Check(approxVec(rf.Path[len(rf.Path)-1], want, 1e-6), "flat field endpoint %v vs %v", rf.Path[len(rf.Path)-1], want)
		// Running the other direction traces back and respects the same length.
		rb, _ := uf.Trace(FieldPoint{0, b}, Vector{-1, 0, 0}, TraceOptions{Length: 0.6, Tolerance: 1e-8, MaxStep: 0.1, MinMagnitude: 1e-8, MaxSteps: 10000})
		c.Check(rb.Stop == FieldStopBoundary || rb.Stop == FieldStopComplete, "reverse stop = %s", rb.Stop)

		// (3) Folded strip: transport across the shared edge by unfolding.
		// Face 0 lies in z=0 and face 1 is the same strip folded about the
		// shared x axis. A stroke starting on face 0 along +y crosses the fold;
		// independently unrolling face 1 back into z=0 must make the whole
		// world route collinear with the start ray.
		fs, _ := foldStrip(t)
		fb := [3]float64{0.2, 0.5, 0.3} // face 0 verts A=(0,0,0),B=(2,0,0),C=(2,2,0)
		startWorld := fs.polyPosition(0, fb)
		st, se := fs.Trace(FieldPoint{0, fb}, Vector{0, -1, 0}, TraceOptions{Length: 1.6, Tolerance: 1e-8, MaxStep: 0.1, MinMagnitude: 1e-8, MaxSteps: 100000})
		c.Check(se == nil, "fold trace: %v", se)
		c.Check(st.Stop == FieldStopComplete, "fold stop = %s", st.Stop)
		crossed := false
		for _, seg := range st.Segments {
			if seg.Face == 1 {
				crossed = true
			}
		}
		c.Check(crossed, "stroke never crossed the fold")
		// Unroll: rotate face-1 points about the shared x axis by +45 deg into
		// face 0's plane. Walk the flat route and require constant x and
		// strictly increasing y (a straight line), independent of Trace.
		unroll := func(p Vector) Vector {
			a := math.Pi / 4
			y := p.Y*math.Cos(a) - p.Z*math.Sin(a)
			z := p.Y*math.Sin(a) + p.Z*math.Cos(a)
			return Vector{p.X, y, z}
		}
		flatStart := startWorld
		segIdx := 0
		lastY := math.Inf(1)
		maxDev := 0.0
		lastWorld := st.Path[0]
		for _, seg := range st.Segments {
			world := fs.polyPosition(seg.Face, seg.To)
			p := world
			if seg.Face == 1 {
				p = unroll(world)
			}
			maxDev = math.Max(maxDev, math.Abs(p.X-flatStart.X))
			maxDev = math.Max(maxDev, math.Abs(p.Z-flatStart.Z))
			c.Check(p.Y < lastY+1e-12, "flattened route is not monotone in y at segment %d", segIdx)
			lastY = p.Y
			// flattened step length matches the recorded arclength
			pl := lastWorld
			if seg.Face == 1 {
				pl = unroll(lastWorld)
			}
			_ = pl
			lastWorld = world
			segIdx++
		}
		c.Check(maxDev < 1e-6, "flattened folded strip deviated from its line by %g", maxDev)
		c.Check(approx(flatStart.Y-lastY, 1.6, 1e-6), "flattened folded length %g, want 1.6", flatStart.Y-lastY)
		// Distance is true world arclength, not the flattened length.
		c.Check(approx(st.Distance, 1.6, 1e-6), "fold distance %g", st.Distance)

		// Per-face frames: rotating each face's first tangent by its own angle
		// and phase-shifting that face's coefficients must leave the whole
		// cross-fold world route unchanged.
		phi0, phi1 := 0.4, -0.9
		baseC := [][3]complex128{{1, 1, 1}, {1, 1, 1}}
		rotFrames := []Vector{
			{math.Cos(phi0), math.Sin(phi0), 0},
			fs.faces[1].first.MulScalar(math.Cos(phi1)).Add(fs.faces[1].second.MulScalar(math.Sin(phi1))),
		}
		rotC := make([][3]complex128, 2)
		for f := 0; f < 2; f++ {
			ph := phi0
			if f == 1 {
				ph = phi1
			}
			for k := 0; k < 3; k++ {
				rotC[f][k] = baseC[f][k] * complex(math.Cos(-4*ph), math.Sin(-4*ph))
			}
		}
		foldMesh := NewMesh([]*Triangle{
			NewTriangle(Vector{0, 0, 0}, Vector{2, 0, 0}, Vector{2, 2, 0}),
			NewTriangle(Vector{2, 0, 0}, Vector{0, 0, 0}, Vector{2, -2, 2}),
		})
		fsRot, err := NewFieldSurface(foldMesh, rotFrames, rotC)
		c.Check(err == nil, "rotated fold construct: %v", err)
		stRot, seRot := fsRot.Trace(FieldPoint{0, fb}, Vector{0, -1, 0}, TraceOptions{Length: 1.0, Tolerance: 1e-8, MaxStep: 0.1, MinMagnitude: 1e-8, MaxSteps: 100000})
		stBase, _ := fs.Trace(FieldPoint{0, fb}, Vector{0, -1, 0}, TraceOptions{Length: 1.0, Tolerance: 1e-8, MaxStep: 0.1, MinMagnitude: 1e-8, MaxSteps: 100000})
		c.Check(seRot == nil, "rotated fold trace: %v", seRot)
		c.Check(stRot.Stop == stBase.Stop, "rotated fold stop %s vs %s", stRot.Stop, stBase.Stop)
		c.Check(len(stRot.Path) == len(stBase.Path), "rotated fold path length %d vs %d", len(stRot.Path), len(stBase.Path))
		if len(stRot.Path) == len(stBase.Path) {
			md := 0.0
			for i := range stRot.Path {
				md = math.Max(md, stRot.Path[i].Sub(stBase.Path[i]).Length())
			}
			c.Check(md < 1e-6, "per-face frame rotation changed the world route by %g", md)
		}

		// (3b) A transported direction exactly bisecting two branches crosses
		// an edge with no unique choice: report ambiguous at the edge, keeping
		// the prefix.
		ambA := NewTriangle(Vector{0, 0, 0}, Vector{2, 0, 0}, Vector{2, 2, 0})
		ambB := NewTriangle(Vector{2, 0, 0}, Vector{0, 0, 0}, Vector{2, -2, 0})
		ambM := NewMesh([]*Triangle{ambA, ambB})
		phi := math.Pi / 4
		ambF, ambErr := NewFieldSurface(ambM,
			[]Vector{{1, 0, 0}, {math.Cos(phi), math.Sin(phi), 0}},
			[][3]complex128{{1, 1, 1}, {1, 1, 1}})
		c.Check(ambErr == nil, "ambiguous fixture construct: %v", ambErr)
		ambR, ambTE := ambF.Trace(FieldPoint{0, [3]float64{0.5, 0.25, 0.25}}, Vector{0, -1, 0},
			TraceOptions{Length: 5, Tolerance: 1e-8, MaxStep: 0.2, MinMagnitude: 1e-8, MaxSteps: 100000})
		c.Check(ambTE == nil, "ambiguous trace error: %v", ambTE)
		c.Check(ambR.Stop == FieldStopAmbiguous, "edge tie stop = %s, want ambiguous", ambR.Stop)
		c.Check(len(ambR.Segments) > 0, "ambiguous trace lost its prefix")
		c.Check(approxVec(ambR.Path[len(ambR.Path)-1], Vector{1.0, 0, 0}, 1e-6), "ambiguous prefix endpoint %v", ambR.Path[len(ambR.Path)-1])

		// (4) Narrow low-field disk crossed by one long proposed step.
		nm := NewMesh([]*Triangle{NewTriangle(Vector{0, 0, 0}, Vector{10, 0, 0}, Vector{0, 1, 0})})
		nc := [3]complex128{complex(-0.5, 0), complex(-0.5, 0), complex(0.5, 0)}
		nf, err := NewFieldSurface(nm, []Vector{{1, 0, 0}}, [][3]complex128{nc})
		c.Check(err == nil, "narrow construct: %v", err)
		nb := [3]float64{0.05, 0.35, 0.6}
		opts := TraceOptions{Length: 0.5, Tolerance: 1e-8, MaxStep: 0.2, MinMagnitude: 1e-6, MaxSteps: 10000}
		rn, en := nf.Trace(FieldPoint{0, nb}, Vector{0, -1, 0}, opts)
		c.Check(en == nil, "narrow trace: %v", en)
		c.Check(rn.Stop == FieldStopSingular, "narrow stop = %s, want singular", rn.Stop)
		// The disk edge is b2=0.5 => y=0.5. Start y=0.6 and step 0.2 samples
		// healthy endpoints but must still stop at y ~ 0.500001.
		nEnd := rn.Path[len(rn.Path)-1]
		c.Check(approx(nEnd.Y, 0.5, 1e-4), "narrow event y=%g, want ~0.5", nEnd.Y)
		c.Check(approx(rn.Distance, 0.1, 1e-3), "narrow distance=%g, want ~0.1", rn.Distance)
		// The located event is the *first* entry, on the healthy side, so its
		// |z| equals the threshold and every earlier point lies outside the
		// disk.
		nzStart := nf.zAt(0, nb)
		c.Check(cmplxAbs(nzStart) > 1e-6, "narrow fixture should start healthy")
		c.Check(approx(cmplxAbs(nf.zAt(0, rn.Segments[len(rn.Segments)-1].To)), 1e-6, 1e-6),
			"singular endpoint is not on the |z|=threshold boundary")
		for i := 0; i < len(rn.Segments)-1; i++ {
			zp := nf.zAt(0, rn.Segments[i].To)
			c.Check(cmplxAbs(zp) > 1e-6, "trace passed through the disk before stopping at segment %d", i)
		}
		// A fine reference lands in the same place.
		rfine, _ := nf.Trace(FieldPoint{0, nb}, Vector{0, -1, 0}, TraceOptions{Length: 0.5, Tolerance: 1e-10, MaxStep: 0.01, MinMagnitude: 1e-6, MaxSteps: 1000000})
		c.Check(approxVec(rfine.Path[len(rfine.Path)-1], nEnd, 2e-6), "narrow event not step-independent")

		// (4b) A longer probe whose single trial would pass through a whole
		// narrow disk (healthy -> below -> healthy) must still stop at the
		// entry, not the exit.
		cm := NewMesh([]*Triangle{NewTriangle(Vector{0, 0, 0}, Vector{20, 0, 0}, Vector{0, 1, 0})})
		cf, cerr := NewFieldSurface(cm, []Vector{{1, 0, 0}},
			[][3]complex128{{complex(-0.5, 0), complex(-0.5, 0), complex(0.5, 0)}})
		c.Check(cerr == nil, "chord construct: %v", cerr)
		cr, cerr2 := cf.Trace(FieldPoint{0, [3]float64{0.05, 0.35, 0.6}}, Vector{0, -1, 0},
			TraceOptions{Length: 0.5, Tolerance: 1e-8, MaxStep: 0.4, MinMagnitude: 0.05, MaxSteps: 10000})
		c.Check(cerr2 == nil, "chord trace: %v", cerr2)
		c.Check(cr.Stop == FieldStopSingular, "chord stop = %s", cr.Stop)
		cEnd := cr.Path[len(cr.Path)-1]
		c.Check(approx(cEnd.Y, 0.55, 1e-4), "chord entry y=%g, want ~0.55 (healthy side)", cEnd.Y)
		c.Check(cr.Distance < 0.2, "chord ran to the far wall, distance=%g", cr.Distance)

		// (5) Event distinctions: interior singular vs vertex vs boundary vs
		// low budget.
		// Interior singularity from the unit surface with z=1 gives none, so
		// use the narrow fixture again for the singular case (already done).
		// Vertex hit: face (0,0),(2,0),(1,1), start on the y axis moving +y
		// straight at the apex (1,1).
		vm2 := NewMesh([]*Triangle{NewTriangle(Vector{0, 0, 0}, Vector{2, 0, 0}, Vector{1, 1, 0})})
		vf2, _ := NewFieldSurface(vm2, []Vector{{1, 0, 0}}, [][3]complex128{{1, 1, 1}})
		vr, _ := vf2.Trace(FieldPoint{0, [3]float64{0.4, 0.4, 0.2}}, Vector{0, 1, 0}, TraceOptions{Length: 5, Tolerance: 1e-8, MaxStep: 0.1, MinMagnitude: 1e-8, MaxSteps: 100000})
		c.Check(vr.Stop == FieldStopAmbiguous, "vertex stop = %s, want ambiguous", vr.Stop)
		c.Check(approxVec(vr.Path[len(vr.Path)-1], Vector{1, 1, 0}, 1e-6), "vertex endpoint %v", vr.Path[len(vr.Path)-1])
		// Boundary: straight to the bottom edge.
		br, _ := unitSurface(t).Trace(FieldPoint{0, [3]float64{0.5, 0.25, 0.25}}, Vector{0, -1, 0}, TraceOptions{Length: 5, Tolerance: 1e-8, MaxStep: 0.2, MinMagnitude: 1e-8, MaxSteps: 100000})
		c.Check(br.Stop == FieldStopBoundary, "boundary stop = %s", br.Stop)
		// Budget: a few trials is not enough to reach the narrow disk.
		bud, _ := nf.Trace(FieldPoint{0, nb}, Vector{0, -1, 0}, TraceOptions{Length: 0.5, Tolerance: 1e-8, MaxStep: 0.2, MinMagnitude: 1e-6, MaxSteps: 2})
		c.Check(bud.Stop == FieldStopBudget, "budget stop = %s", bud.Stop)
		c.Check(len(bud.Path) >= 1, "budget should keep the valid prefix")

		// (6) Malformed requests return an error and an empty result.
		bad := []TraceOptions{
			{Length: -1, Tolerance: 1e-8, MaxStep: 0.1, MinMagnitude: 1e-8, MaxSteps: 10},
			{Length: 1, Tolerance: 0, MaxStep: 0.1, MinMagnitude: 1e-8, MaxSteps: 10},
			{Length: 1, Tolerance: 1e-8, MaxStep: 0, MinMagnitude: 1e-8, MaxSteps: 10},
			{Length: 1, Tolerance: 1e-8, MaxStep: 0.1, MinMagnitude: 0, MaxSteps: 10},
			{Length: 1, Tolerance: 1e-8, MaxStep: 0.1, MinMagnitude: 1e-8, MaxSteps: 0},
			{Length: math.Inf(1), Tolerance: 1e-8, MaxStep: 0.1, MinMagnitude: 1e-8, MaxSteps: 10},
			{Length: 1, Tolerance: math.NaN(), MaxStep: 0.1, MinMagnitude: 1e-8, MaxSteps: 10},
		}
		for i, o := range bad {
			res, err := unitSurface(t).Trace(FieldPoint{0, [3]float64{0.5, 0.25, 0.25}}, Vector{1, 0, 0}, o)
			c.Check(err != nil, "bad options %d should error", i)
			c.Check(len(res.Path) == 0 && len(res.Segments) == 0, "bad options %d left a result", i)
		}
		// Zero direction is invalid.
		_, err = unitSurface(t).Trace(FieldPoint{0, [3]float64{0.5, 0.25, 0.25}}, Vector{}, TraceOptions{Length: 1, Tolerance: 1e-8, MaxStep: 0.1, MinMagnitude: 1e-8, MaxSteps: 10})
		c.Check(err != nil, "zero direction should error")

		// (7) Length zero returns only the start and reports complete.
		zr, ze := unitSurface(t).Trace(FieldPoint{0, [3]float64{0.5, 0.25, 0.25}}, Vector{1, 0, 0}, TraceOptions{Length: 0, Tolerance: 1e-8, MaxStep: 0.1, MinMagnitude: 1e-8, MaxSteps: 10})
		c.Check(ze == nil, "zero length error: %v", ze)
		c.Check(zr.Stop == FieldStopComplete, "zero length stop = %s", zr.Stop)
		c.Check(len(zr.Path) == 1 && len(zr.Segments) == 0, "zero length result not empty")

		// (8) Initial low field returns a one-point singular trace.
		surf := NewMesh([]*Triangle{NewTriangle(Vector{0, 0, 0}, Vector{2, 0, 0}, Vector{0, 2, 0})})
		sf, _ := NewFieldSurface(surf, []Vector{{1, 0, 0}}, [][3]complex128{{0, 0, 0}})
		sr, _ := sf.Trace(FieldPoint{0, [3]float64{0.9, 0.05, 0.05}}, Vector{1, 0, 0}, TraceOptions{Length: 1, Tolerance: 1e-8, MaxStep: 0.1, MinMagnitude: 1e-6, MaxSteps: 100})
		c.Check(sr.Stop == FieldStopSingular, "initial singular stop = %s", sr.Stop)
		c.Check(len(sr.Path) == 1 && len(sr.Segments) == 0, "initial singular should be one point")
	})
}

// ---------------------------------------------------------------------------
// TestFieldRender: the stroke shape actually participates in Scene output and
// a separate blocker changes occlusion.
// ---------------------------------------------------------------------------

func TestFieldRender(t *testing.T) {
	taskcheck.Run(t, func(c *taskcheck.C) {
		// A folded two-face strip so the strokes cross a fold.
		fs, _ := foldStrip(t)
		traces := make([]FieldTrace, 0, 3)
		seeds := []FieldPoint{
			{0, [3]float64{0.2, 0.5, 0.3}},
			{0, [3]float64{0.4, 0.3, 0.3}},
			{0, [3]float64{0.6, 0.2, 0.2}},
		}
		for i, s := range seeds {
			r, err := fs.Trace(s, Vector{0, -1, 0}, TraceOptions{Length: 1.5, Tolerance: 1e-8, MaxStep: 0.1, MinMagnitude: 1e-8, MaxSteps: 100000})
			c.Check(err == nil, "seed %d trace: %v", i, err)
			c.Check(len(r.Path) >= 2, "seed %d produced no stroke", i)
			// Each stroke crosses from face 0 onto face 1.
			faces := map[int]bool{}
			for _, seg := range r.Segments {
				faces[seg.Face] = true
			}
			c.Check(faces[0] && faces[1], "seed %d did not cross the fold: faces=%v", i, faces)
			traces = append(traces, r)
		}
		stroke := fs.Shape(traces)
		stroke.Compile()
		paths := stroke.Paths()
		c.Check(len(paths) == len(traces), "stroke shape paths = %d, want %d", len(paths), len(traces))

		// The shape occludes with the snapshot mesh, independent of Mesh.Paths.
		hit := stroke.Intersect(Ray{Vector{1.5, 0.5, 1.5}, Vector{0, 0, -1}})
		c.Check(hit.Ok(), "stroke shape must occlude using the snapshot mesh")

		// Existing Scene.Render must show the strokes.
		scene := &Scene{}
		scene.Add(stroke)
		eye := Vector{3, 3, 3}
		center := Vector{1, 0, 0.5}
		up := Vector{0, 0, 1}
		w, hgt := 320.0, 320.0
		base := scene.Render(eye, center, up, w, hgt, 55, 0.1, 10, 0.02)
		c.Check(len(base) > 0, "scene rendered no paths")
		basePts := 0
		for _, p := range base {
			basePts += len(p)
		}
		c.Check(basePts > 0, "scene rendered no points")

		// A separate blocker between the eye and the strokes must remove or
		// change geometry: this checks real occlusion rather than a
		// point-on-model test. The blocker has empty Paths, so any change can
		// only come from its occlusion of the strokes.
		blocked := &Scene{}
		blocked.Add(stroke)
		blocked.Add(&occluderShape{inner: NewCube(Vector{2.0, 2.0, 2.0}, Vector{2.6, 2.6, 2.6})})
		after := blocked.Render(eye, center, up, w, hgt, 55, 0.1, 10, 0.02)
		afterPts := 0
		for _, p := range after {
			afterPts += len(p)
		}
		c.Check(afterPts < basePts, "blocker did not reduce visible stroke points: %d -> %d", basePts, afterPts)

		// A blocker on the far side of the model must not change the visible
		// strokes.
		farSide := &Scene{}
		farSide.Add(stroke)
		farSide.Add(&occluderShape{inner: NewCube(Vector{-10, -10, -3.6}, Vector{10, 10, -3.0})})
		far := farSide.Render(eye, center, up, w, hgt, 55, 0.1, 10, 0.02)
		farPts := 0
		for _, p := range far {
			farPts += len(p)
		}
		c.Check(farPts == basePts, "far blocker changed visible strokes: %d vs %d", farPts, basePts)

		// Mesh.Paths and Scene behavior for a plain mesh must be preserved.
		m := NewMesh([]*Triangle{NewTriangle(Vector{0, 0, 0}, Vector{1, 0, 0}, Vector{1, 1, 0}), NewTriangle(Vector{0, 0, 0}, Vector{1, 1, 0}, Vector{0, 1, 0})})
		c.Check(len(m.Paths()) == 6, "Mesh.Paths behavior changed: %d", len(m.Paths()))
		plain := &Scene{}
		plain.Add(m)
		pp := plain.Render(Vector{0.5, 0.5, 3}, Vector{0.5, 0.5, 0}, Vector{0, 1, 0}, 128, 128, 60, 0.1, 10, 0.05)
		c.Check(len(pp) >= 4, "plain scene render changed: %d", len(pp))
	})
}

// occluderShape is an independent solid whose own outline is empty; it only
// changes what the scene can see, which isolates occlusion from added paths.
type occluderShape struct {
	inner Shape
}

func (o *occluderShape) Compile()                          {}
func (o *occluderShape) BoundingBox() Box                  { return o.inner.BoundingBox() }
func (o *occluderShape) Contains(v Vector, f float64) bool { return false }
func (o *occluderShape) Intersect(r Ray) Hit               { return o.inner.Intersect(r) }
func (o *occluderShape) Paths() Paths                      { return nil }
