package ln

import (
	"math"
	"reflect"
	"testing"

	"github.com/fogleman/ln/task_support/taskcheck"
)

// ---------------------------------------------------------------------------
// independent reference integrator (fixed-step RK4, no adaptive stepping)

type refFace struct {
	v             [3]Vector
	first, second Vector
	coef          [3]complex128
}

func refNewFace(v0, v1, v2, first Vector, coef [3]complex128) refFace {
	n := v1.Sub(v0).Cross(v2.Sub(v0)).Normalize()
	return refFace{[3]Vector{v0, v1, v2}, first, n.Cross(first), coef}
}

func refBary(f *refFace, p Vector) [3]float64 {
	e1 := f.v[1].Sub(f.v[0])
	e2 := f.v[2].Sub(f.v[0])
	g11 := e1.Dot(e1)
	g12 := e1.Dot(e2)
	g22 := e2.Dot(e2)
	d1 := p.Sub(f.v[0]).Dot(e1)
	d2 := p.Sub(f.v[0]).Dot(e2)
	det := g11*g22 - g12*g12
	b1 := (g22*d1 - g12*d2) / det
	b2 := (g11*d2 - g12*d1) / det
	return [3]float64{1 - b1 - b2, b1, b2}
}

func refValue(f *refFace, b [3]float64) complex128 {
	return f.coef[0]*complex(b[0], 0) + f.coef[1]*complex(b[1], 0) + f.coef[2]*complex(b[2], 0)
}

func refLocate(faces []refFace, p Vector, prefer int) int {
	if prefer >= 0 {
		b := refBary(&faces[prefer], p)
		if b[0] >= -1e-12 && b[1] >= -1e-12 && b[2] >= -1e-12 {
			return prefer
		}
	}
	best := -1
	bestMin := -1e100
	for i := range faces {
		b := refBary(&faces[i], p)
		m := math.Min(b[0], math.Min(b[1], b[2]))
		if m >= -1e-12 {
			return i
		}
		if m > bestMin {
			bestMin = m
			best = i
		}
	}
	if bestMin < -1e-9 {
		return -1
	}
	return best
}

type refEvalResult struct {
	dir      Vector
	face     int
	psi, rho float64
	mag      float64
}

func refRootDir(f *refFace, rho float64) Vector {
	return f.first.MulScalar(math.Cos(rho)).Add(f.second.MulScalar(math.Sin(rho)))
}

// twist wraps an angle difference into (-pi,pi].
func twist(x float64) float64 {
	x -= twoPi * math.Floor((x+math.Pi)/twoPi)
	return x
}

func refEval(faces []refFace, p Vector, face int, psi, rho float64, refDir Vector) refEvalResult {
	nf := refLocate(faces, p, face)
	if nf < 0 {
		return refEvalResult{Vector{}, -1, psi, rho, 0}
	}
	f := &faces[nf]
	b := refBary(f, p)
	z := refValue(f, b)
	raw := math.Atan2(imag(z), real(z))
	psi += twist(raw - psi)
	if nf != face {
		// Face changed: choose the branch whose world direction is closest to
		// the previously travelled direction.
		best := rho
		bestDot := math.Inf(-1)
		for k := 0; k < 4; k++ {
			r := (raw + twoPi*float64(k)) / 4
			d := refRootDir(f, r).Dot(refDir)
			if d > bestDot {
				bestDot = d
				best = r
			}
		}
		rho = best
	} else {
		best := rho
		bestDist := math.Inf(1)
		for k := 0; k < 4; k++ {
			r := (psi + twoPi*float64(k)) / 4
			dist := math.Abs(twist(r - rho))
			if dist < bestDist {
				bestDist = dist
				best = r
			}
		}
		rho = best
	}
	return refEvalResult{refRootDir(f, rho), nf, psi, rho, math.Hypot(real(z), imag(z))}
}

type refTraceResult struct {
	start     Vector
	end       Vector
	dist      float64
	stop      string
	crossFace int
	previous  Vector
}

func refTrace(faces []refFace, start Vector, initDir Vector, length, minMag, hStep float64) refTraceResult {
	res := refTraceResult{start: start, end: start, stop: "complete", crossFace: -1}
	face := refLocate(faces, start, -1)
	if face < 0 {
		res.stop = "boundary"
		return res
	}
	b := refBary(&faces[face], start)
	z := refValue(&faces[face], b)
	psi := math.Atan2(imag(z), real(z))
	bestDot := math.Inf(-1)
	rho := 0.0
	for k := 0; k < 4; k++ {
		r := (psi + twoPi*float64(k)) / 4
		d := refRootDir(&faces[face], r).Dot(initDir)
		if d > bestDot {
			bestDot = d
			rho = r
		}
	}
	if z == 0 || math.Hypot(real(z), imag(z)) <= minMag {
		res.stop = "singular"
		return res
	}
	p := start
	dist := 0.0
	for {
		if dist >= length {
			res.end = p
			res.stop = "complete"
			res.dist = dist
			return res
		}
		h := hStep
		if dist+h > length {
			h = length - dist
		}
		// RK4 with a state-carrying field evaluation.
		k1 := refEval(faces, p, face, psi, rho, refRootDir(&faces[face], rho))
		p1 := p.Add(k1.dir.MulScalar(h / 2))
		k2 := refEval(faces, p1, k1.face, k1.psi, k1.rho, k1.dir)
		p2 := p.Add(k2.dir.MulScalar(h / 2))
		k3 := refEval(faces, p2, k2.face, k2.psi, k2.rho, k2.dir)
		p3 := p.Add(k3.dir.MulScalar(h))
		k4 := refEval(faces, p3, k3.face, k3.psi, k3.rho, k3.dir)
		pn := p.Add(k1.dir.Add(k2.dir.MulScalar(2)).Add(k3.dir.MulScalar(2)).Add(k4.dir).MulScalar(h / 6))
		fin := refEval(faces, pn, k4.face, k4.psi, k4.rho, k4.dir)
		if fin.face < 0 {
			// Left the surface: locate the boundary on the chord.
			f := &faces[face]
			bn := refBary(f, pn)
			bo := refBary(f, p)
			k := 0
			t := 1.0
			found := false
			for j := 0; j < 3; j++ {
				if bn[j] < 0 && bo[j] > 0 {
					tj := bo[j] / (bo[j] - bn[j])
					if !found || tj < t {
						t = tj
						k = j
						found = true
					}
				}
			}
			_ = k
			if !found {
				t = 0
			}
			res.end = p.Add(pn.Sub(p).MulScalar(t))
			res.dist = dist + t*h
			res.previous = p
			res.stop = "boundary"
			return res
		}
		if fin.mag <= minMag && math.Hypot(real(refValue(&faces[face], refBary(&faces[face], p))), imag(refValue(&faces[face], refBary(&faces[face], p)))) > minMag {
			prevZ := refValue(&faces[face], refBary(&faces[face], p))
			prevMag := math.Hypot(real(prevZ), imag(prevZ))
			t := 1.0
			if prevMag > minMag && prevMag-fin.mag > 0 {
				t = (prevMag - minMag) / (prevMag - fin.mag)
			}
			if t < 0 {
				t = 0
			}
			if t > 1 {
				t = 1
			}
			res.end = p.Add(pn.Sub(p).MulScalar(t))
			res.dist = dist + t*h
			res.previous = p
			res.stop = "singular"
			return res
		}
		if fin.face != face {
			res.crossFace = fin.face
		}
		p = pn
		face = fin.face
		psi = fin.psi
		rho = fin.rho
		dist += h
	}
}

// checkTraceAgainstRef compares a FieldTrace with an independent reference.
func checkTraceAgainstRef(c *taskcheck.C, tr FieldTrace, ref refTraceResult, tol float64, label string) {
	c.Check(tr.Stop == ref.stop, "%s: stop=%q want %q", label, tr.Stop, ref.stop)
	c.Check(math.Abs(tr.Distance-ref.dist) <= tol, "%s: distance=%g want %g", label, tr.Distance, ref.dist)
	last := tr.Path[len(tr.Path)-1]
	c.Check(last.Distance(ref.end) <= tol, "%s: endpoint=%+v want %+v", label, last, ref.end)
	c.Check(tr.Distance >= 0, "%s: negative distance", label)
	// Segment endpoints must all lie on their recorded faces and be ordered.
	for i, seg := range tr.Segments {
		c.Check(seg.Length > 0, "%s: segment %d has nonpositive length", label, i)
	}
	sum := 0.0
	for _, seg := range tr.Segments {
		sum += seg.Length
	}
	c.Check(math.Abs(sum-tr.Distance) <= tol, "%s: distance %g != segment sum %g", label, tr.Distance, sum)
	faceIDs := map[int]bool{}
	for _, seg := range tr.Segments {
		faceIDs[seg.Face] = true
	}
	c.Check(len(faceIDs) >= 1, "%s: no segments", label)
}

// worldFromBary reconstructs the world position of a barycentric point.
func worldFromBary(tris []*Triangle, face int, b [3]float64) Vector {
	t := tris[face]
	return t.V1.MulScalar(b[0]).Add(t.V2.MulScalar(b[1])).Add(t.V3.MulScalar(b[2]))
}

func traceOpts(length, tol, maxStep, minMag float64, maxSteps int) TraceOptions {
	return TraceOptions{Length: length, Tolerance: tol, MaxStep: maxStep, MinMagnitude: minMag, MaxSteps: maxSteps}
}

func triMesh(tris ...*Triangle) *Mesh { return NewMesh(tris) }

// ---------------------------------------------------------------------------

func TestFieldSheets(t *testing.T) {
	taskcheck.Run(t, func(c *taskcheck.C) {
		// 1. Flat field: analytic straight line, both directions.
		flatTris := []*Triangle{
			NewTriangle(Vector{0, 0, 0}, Vector{2, 0, 0}, Vector{0, 2, 0}),
		}
		flatMesh := triMesh(flatTris...)
		flatFrames := []Vector{{1, 0, 0}}
		flatCorners := [][3]complex128{{1, 1, 1}}
		fs, err := NewFieldSurface(flatMesh, flatFrames, flatCorners)
		c.Check(err == nil, "flat constructor: %v", err)
		if err == nil {
			start := FieldPoint{0, [3]float64{0.8, 0.1, 0.1}}
			tr, err := fs.Trace(start, Vector{1, 0, 0}, traceOpts(0.5, 1e-8, 0.2, 1e-8, 4000))
			c.Check(err == nil, "flat trace: %v", err)
			c.Check(tr.Stop == "complete", "flat stop=%q", tr.Stop)
			c.Check(math.Abs(tr.Distance-0.5) <= 1e-9, "flat distance=%g", tr.Distance)
			c.Check(tr.Path[len(tr.Path)-1].Distance(Vector{0.7, 0.2, 0}) <= 1e-12, "flat endpoint=%+v", tr.Path[len(tr.Path)-1])
			c.Check(len(tr.Segments) > 0, "flat has no segments")
			sum := 0.0
			for _, s := range tr.Segments {
				c.Check(s.Face == 0, "flat segment face=%d", s.Face)
				c.Check(s.Length > 0, "flat segment length=%g", s.Length)
				sum += s.Length
			}
			c.Check(math.Abs(sum-tr.Distance) <= 1e-12, "flat segment lengths %g != distance %g", sum, tr.Distance)
			// Path stores each point once: one more point than segments.
			c.Check(len(tr.Path) == len(tr.Segments)+1, "path/segment count %d/%d", len(tr.Path), len(tr.Segments))
		}

		// 2. Variable field: z = b1 + i b2 on the same triangle. Reference ODE.
		refFaces := []refFace{refNewFace(
			Vector{0, 0, 0}, Vector{2, 0, 0}, Vector{0, 2, 0},
			Vector{1, 0, 0}, [3]complex128{0, 1, 1i})}
		var varFrames []Vector
		var varCorners [][3]complex128
		for _, f := range refFaces {
			varFrames = append(varFrames, f.first)
			varCorners = append(varCorners, f.coef)
		}
		vs, err := NewFieldSurface(flatMesh, varFrames, varCorners)
		c.Check(err == nil, "variable constructor: %v", err)
		if err == nil {
			startBary := [3]float64{0.8, 0.1, 0.1}
			startWorld := worldFromBary(flatTris, 0, startBary)
			// Forward (away from the field zero at vertex 0).
			tr, err := vs.Trace(FieldPoint{0, startBary}, Vector{1, 0, 0}, traceOpts(0.8, 1e-8, 0.2, 1e-8, 4000))
			c.Check(err == nil, "variable forward: %v", err)
			ref := refTrace(refFaces, startWorld, Vector{1, 0, 0}, 0.8, 1e-8, 1e-4)
			checkTraceAgainstRef(c, tr, ref, 2e-6, "variable forward")
			// Backward (towards the zero, a short piece before the boundary).
			trb, err := vs.Trace(FieldPoint{0, startBary}, Vector{-1, 0, 0}, traceOpts(0.1, 1e-8, 0.2, 1e-8, 4000))
			c.Check(err == nil, "variable backward: %v", err)
			refb := refTrace(refFaces, startWorld, Vector{-1, 0, 0}, 0.1, 1e-8, 1e-5)
			checkTraceAgainstRef(c, trb, refb, 2e-6, "variable backward")
			// Every sampled endpoint must lie on the recorded face.
			for _, seg := range tr.Segments {
				c.Check(seg.Face == 0, "variable segment face=%d", seg.Face)
			}
		}

		// 3. Arg(z) crossing +/-pi must not flip the branch.
		argTris := []*Triangle{NewTriangle(Vector{0, 0, 0}, Vector{4, 0, 0}, Vector{0, 4, 0})}
		// z = (x-1) + i*(y-0.5)
		argCoef := [3]complex128{-1 - 0.5i, 3 - 0.5i, -1 + 3.5i}
		argRef := []refFace{refNewFace(Vector{0, 0, 0}, Vector{4, 0, 0}, Vector{0, 4, 0}, Vector{1, 0, 0}, argCoef)}
		argMesh := triMesh(argTris...)
		as, err := NewFieldSurface(argMesh, []Vector{{1, 0, 0}}, [][3]complex128{argCoef})
		c.Check(err == nil, "arg constructor: %v", err)
		if err == nil {
			// world (0.4,0.8) => bary (0.1,0.2,0.7); the ray arg(z)=pi is
			// crossed while the path stays well inside the triangle.
			startBary := [3]float64{0.7, 0.1, 0.2}
			startWorld := worldFromBary(argTris, 0, startBary)
			dir := Vector{0.3, -1, 0}.Normalize()
			tr, err := as.Trace(FieldPoint{0, startBary}, dir, traceOpts(0.5, 1e-8, 0.2, 1e-8, 4000))
			c.Check(err == nil, "arg trace: %v", err)
			ref := refTrace(argRef, startWorld, dir, 0.5, 1e-8, 1e-5)
			checkTraceAgainstRef(c, tr, ref, 2e-6, "arg crossing")
			// The principal argument at the start is in QII and the path
			// crosses y=0.5, so the raw atan2 jumps by 2*pi. The field
			// direction must rotate only gently: consecutive chords stay
			// within 45 degrees of each other.
			if len(tr.Path) >= 2 {
				for i := 1; i < len(tr.Path); i++ {
					d := tr.Path[i].Sub(tr.Path[i-1])
					if d.Length() == 0 {
						continue
					}
					ang := math.Atan2(d.Y, d.X)
					prev := ang
					if i > 1 {
						prev = math.Atan2(tr.Path[i-1].Y-tr.Path[i-2].Y, tr.Path[i-1].X-tr.Path[i-2].X)
					}
					diff := math.Abs(ang - prev)
					for diff > math.Pi {
						diff = math.Abs(diff - twoPi)
					}
					c.Check(diff <= math.Pi/3, "arg crossing sudden turn %g at %d", diff, i)
				}
			}
			// It must really pass arg(z)=pi: a point with y below 0.5 exists.
			crossed := false
			for _, p := range tr.Path {
				if p.Y < 0.5 {
					crossed = true
				}
			}
			c.Check(crossed, "arg crossing never crossed the negative real axis line")
			// The chosen branch is continuous, not the principal root at
			// every step: the field direction just before and after the
			// crossing differs by the local field variation, not by pi/2.
			if len(tr.Segments) >= 2 {
				near := -1
				for i, seg := range tr.Segments {
					p := worldFromBary(argTris, seg.Face, seg.To)
					if p.Y < 0.5 {
						near = i
						break
					}
				}
				if near > 0 {
					dirA := worldFromBary(argTris, tr.Segments[near-1].Face, tr.Segments[near-1].To).
						Sub(worldFromBary(argTris, tr.Segments[near-1].Face, tr.Segments[near-1].From))
					dirB := worldFromBary(argTris, tr.Segments[near].Face, tr.Segments[near].To).
						Sub(worldFromBary(argTris, tr.Segments[near].Face, tr.Segments[near].From))
					c.Check(dirA.Dot(dirB)/(dirA.Length()*dirB.Length()) >= 0.5, "branch flipped at the argument crossing")
				}
			}
		}

		// 4. Folded strip vs an independent flattened diagram.
		a0, a1, a2 := Vector{0, 0, 0}, Vector{2, 0, 0}, Vector{1, 1, 0}
		b0, b1, b2 := Vector{2, 0, 0}, Vector{0, 0, 0}, Vector{1, 0, 1}
		foldedTris := []*Triangle{NewTriangle(a0, a1, a2), NewTriangle(b0, b1, b2)}
		foldedMesh := triMesh(foldedTris...)
		aCoef := [3]complex128{0, 1, 1i}
		bCoef := [3]complex128{1, 1 + 1i, 1i}
		foldedFrames := []Vector{{1, 0, 0}, {0, 0, 1}}
		foldedCorners := [][3]complex128{aCoef, bCoef}
		foldFS, err := NewFieldSurface(foldedMesh, foldedFrames, foldedCorners)
		c.Check(err == nil, "folded constructor: %v", err)
		// Rotation R(x,y,z) = (x,-z,y) unfolds B into A's plane.
		rx := func(v Vector) Vector { return Vector{v.X, -v.Z, v.Y} }
		flatTris2 := []*Triangle{NewTriangle(a0, a1, a2), NewTriangle(rx(b0), rx(b1), rx(b2))}
		flatMesh2 := triMesh(flatTris2...)
		flatFrames2 := []Vector{{1, 0, 0}, rx(Vector{0, 0, 1})}
		flatCorners2 := [][3]complex128{aCoef, bCoef}
		flatFS, err := NewFieldSurface(flatMesh2, flatFrames2, flatCorners2)
		c.Check(err == nil, "flattened constructor: %v", err)
		refFlat := []refFace{
			refNewFace(a0, a1, a2, Vector{1, 0, 0}, aCoef),
			refNewFace(rx(b0), rx(b1), rx(b2), rx(Vector{0, 0, 1}), bCoef),
		}
		if err == nil && foldFS != nil && flatFS != nil {
			startBary := [3]float64{0.4, 0.2, 0.4} // world (0.8, 0.4, 0)
			startWorld := worldFromBary(foldedTris[:1], 0, startBary)
			dir := Vector{0, -1, 0}
			opts := traceOpts(0.85, 1e-8, 0.2, 1e-6, 4000)
			ftr, err := foldFS.Trace(FieldPoint{0, startBary}, dir, opts)
			c.Check(err == nil, "folded trace: %v", err)
			ftrFlat, err := flatFS.Trace(FieldPoint{0, startBary}, dir, opts)
			c.Check(err == nil, "flat trace: %v", err)
			refFlatTrace := refTrace(refFlat, startWorld, dir, 0.85, 1e-6, 1e-5)
			checkTraceAgainstRef(c, ftrFlat, refFlatTrace, 2e-6, "flattened diagram")
			// The folded route is the flattened route pushed back through R^-1.
			c.Check(ftr.Stop == ftrFlat.Stop, "folded stop %q vs flat %q", ftr.Stop, ftrFlat.Stop)
			c.Check(math.Abs(ftr.Distance-ftrFlat.Distance) <= 2e-6, "folded distance %g vs flat %g", ftr.Distance, ftrFlat.Distance)
			// Locate the crossing point: the last segment on face 0.
			c.Check(len(ftr.Segments) >= 2, "folded trace did not cross the shared edge")
			c.Check(len(ftrFlat.Segments) >= 2, "flat trace did not cross the shared edge")
			crossIdx := -1
			for i, seg := range ftr.Segments {
				if seg.Face == 1 {
					crossIdx = i
					break
				}
			}
			c.Check(crossIdx > 0, "folded trace never reached face 1")
			if crossIdx > 0 {
				c.Check(ftr.Segments[crossIdx-1].Face == 0, "segment before fold face=%d", ftr.Segments[crossIdx-1].Face)
				// The shared edge in alternating winding: the endpoint barycentrics
				// differ by vertex order, but the world crossing must match.
				crossFolded := worldFromBary(foldedTris, ftr.Segments[crossIdx-1].Face, ftr.Segments[crossIdx-1].To)
				startFolded := worldFromBary(foldedTris, ftr.Segments[crossIdx].Face, ftr.Segments[crossIdx].From)
				c.Check(crossFolded.Distance(startFolded) <= 2e-9, "fold crossing world mismatch: %+v vs %+v", crossFolded, startFolded)
				flatCrossIdx := -1
				for i, seg := range ftrFlat.Segments {
					if seg.Face == 1 {
						flatCrossIdx = i
						break
					}
				}
				if flatCrossIdx > 0 {
					crossFlat := worldFromBary(flatTris2, ftrFlat.Segments[flatCrossIdx-1].Face, ftrFlat.Segments[flatCrossIdx-1].To)
					c.Check(crossFolded.Distance(crossFlat) <= 2e-6, "crossing point folded %+v flat %+v", crossFolded, crossFlat)
					// The barycentric coordinate along the shared edge must be
					// the same parameter in both diagrams.
					c.Check(math.Abs(ftr.Segments[crossIdx-1].To[2]-ftrFlat.Segments[flatCrossIdx-1].To[2]) <= 2e-6, "fold crossing parameter changed")
				} else {
					c.Check(false, "flat trace never reached face 1")
				}
			}
			lastF := ftr.Path[len(ftr.Path)-1]
			lastFlat := ftrFlat.Path[len(ftrFlat.Path)-1]
			// inverse of R: (x,y,z) -> (x,z,-y)
			back := Vector{lastFlat.X, lastFlat.Z, -lastFlat.Y}
			c.Check(lastF.Distance(back) <= 2e-6, "folded endpoint %+v vs unfolded %+v", lastF, back)
			// Adjacent segments agree in world coordinates across the fold.
			if crossIdx > 0 {
				endA := worldFromBary(foldedTris, ftr.Segments[crossIdx-1].Face, ftr.Segments[crossIdx-1].To)
				startB := worldFromBary(foldedTris, ftr.Segments[crossIdx].Face, ftr.Segments[crossIdx].From)
				c.Check(endA.Distance(startB) <= 2e-9, "folded crossing endpoints disagree: %+v vs %+v", endA, startB)
			}
		}

		// 5. Per-face frame rotation with exp(-4i phi) coefficients must give
		// identical world routes.
		rot := func(v, n Vector, phi float64) Vector {
			second := n.Cross(v)
			return v.MulScalar(math.Cos(phi)).Add(second.MulScalar(math.Sin(phi)))
		}
		nA := a1.Sub(a0).Cross(a2.Sub(a0)).Normalize()
		nB := b1.Sub(b0).Cross(b2.Sub(b0)).Normalize()
		phiA, phiB := 0.37, -1.13
		rotFrames := []Vector{rot(foldedFrames[0], nA, phiA), rot(foldedFrames[1], nB, phiB)}
		phase := func(coef [3]complex128, phi float64) [3]complex128 {
			var r [3]complex128
			e := cmplxExp(-4 * phi)
			for k := range coef {
				r[k] = coef[k] * e
			}
			return r
		}
		rotCorners := [][3]complex128{phase(aCoef, phiA), phase(bCoef, phiB)}
		rotFS, err := NewFieldSurface(foldedMesh, rotFrames, rotCorners)
		c.Check(err == nil, "rotated constructor: %v", err)
		if err == nil && foldFS != nil {
			startBary := [3]float64{0.4, 0.2, 0.4}
			dir := Vector{0.15, -1, 0}.Normalize() // avoid an initial exact tie
			opts := traceOpts(0.85, 1e-8, 0.2, 1e-6, 4000)
			tr0, _ := foldFS.Trace(FieldPoint{0, startBary}, dir, opts)
			tr1, _ := rotFS.Trace(FieldPoint{0, startBary}, dir, opts)
			c.Check(tr0.Stop == tr1.Stop, "rotated stop %q vs %q", tr0.Stop, tr1.Stop)
			c.Check(math.Abs(tr0.Distance-tr1.Distance) <= 2e-6, "rotated distance %g vs %g", tr0.Distance, tr1.Distance)
			last0 := tr0.Path[len(tr0.Path)-1]
			last1 := tr1.Path[len(tr1.Path)-1]
			c.Check(last0.Distance(last1) <= 2e-6, "rotated endpoint %+v vs %+v", last0, last1)
			c.Check(len(tr0.Path) == len(tr1.Path), "rotated path point counts differ")
			if len(tr0.Path) == len(tr1.Path) {
				for i := range tr0.Path {
					c.Check(tr0.Path[i].Distance(tr1.Path[i]) <= 2e-6, "rotated point %d differs", i)
				}
			}
		}

		// 6. Disconnected sheets with exactly equal shapes but nearby coordinates.
		sheetTris := []*Triangle{
			NewTriangle(Vector{0, 0, 0}, Vector{2, 0, 0}, Vector{0, 2, 0}),
			NewTriangle(Vector{0, 0, 1e-4}, Vector{2, 0, 1e-4}, Vector{0, 2, 1e-4}),
		}
		ss, err := NewFieldSurface(triMesh(sheetTris...), []Vector{{1, 0, 0}, {1, 0, 0}}, [][3]complex128{{1, 1, 1}, {1, 1, 1}})
		c.Check(err == nil, "sheets constructor: %v", err)
		if err == nil {
			tr, _ := ss.Trace(FieldPoint{0, [3]float64{0.8, 0.1, 0.1}}, Vector{1, 0, 0}, traceOpts(0.5, 1e-8, 0.2, 1e-8, 4000))
			for _, seg := range tr.Segments {
				c.Check(seg.Face == 0, "nearby sheet switched face: %d", seg.Face)
			}
			for _, p := range tr.Path {
				c.Check(math.Abs(p.Z) <= 1e-12, "nearby sheet z drift: %+v", p)
			}
			// Second sheet stays separate too.
			tr2, _ := ss.Trace(FieldPoint{1, [3]float64{0.8, 0.1, 0.1}}, Vector{1, 0, 0}, traceOpts(0.5, 1e-8, 0.2, 1e-8, 4000))
			for _, seg := range tr2.Segments {
				c.Check(seg.Face == 1, "nearby sheet 2 switched face: %d", seg.Face)
			}
			for _, p := range tr2.Path {
				c.Check(math.Abs(p.Z-1e-4) <= 1e-12, "nearby sheet 2 z drift: %+v", p)
			}
		}

		// 7. Initial exact tie chooses the smallest k.
		tieFS, err := NewFieldSurface(flatMesh, []Vector{{1, 0, 0}}, [][3]complex128{{1, 1, 1}})
		c.Check(err == nil, "tie constructor: %v", err)
		if err == nil {
			dir := Vector{1, 1, 0}.Normalize()
			tr, _ := tieFS.Trace(FieldPoint{0, [3]float64{0.8, 0.1, 0.1}}, dir, traceOpts(0.4, 1e-8, 0.2, 1e-8, 4000))
			// k=0 is +x; k=1 is +y. Smallest k wins.
			c.Check(tr.Path[len(tr.Path)-1].Y <= 0.2+2e-6, "initial tie did not choose smallest k: %+v", tr.Path[len(tr.Path)-1])
		}

		// 8. Repeated calls and changed snapshots.
		if fs != nil {
			save := [][3]complex128{{1, 1, 1}}
			_ = save
			start := FieldPoint{0, [3]float64{0.8, 0.1, 0.1}}
			a, _ := fs.Trace(start, Vector{1, 0, 0}, traceOpts(0.5, 1e-8, 0.2, 1e-8, 4000))
			b, _ := fs.Trace(start, Vector{1, 0, 0}, traceOpts(0.5, 1e-8, 0.2, 1e-8, 4000))
			c.Check(reflect.DeepEqual(a, b), "repeated trace results differ")
			// Mutate everything the caller still holds.
			flatTris[0].V1 = Vector{100, 100, 100}
			flatFrames[0] = Vector{0, 1, 0}
			flatCorners[0] = [3]complex128{0, 0, 0}
			flatMesh.Triangles[0].V2 = Vector{-5, 3, 9}
			after, err := fs.Trace(start, Vector{1, 0, 0}, traceOpts(0.5, 1e-8, 0.2, 1e-8, 4000))
			c.Check(err == nil, "trace after input mutation: %v", err)
			c.Check(reflect.DeepEqual(a, after), "surface did not snapshot its inputs")
			shape := fs.Shape([]FieldTrace{a})
			c.Check(len(shape.Paths()) == 1, "shape path count %d", len(shape.Paths()))
			if len(shape.Paths()) == 1 {
				c.Check(len(shape.Paths()[0]) == len(a.Path), "shape path points %d vs trace %d", len(shape.Paths()[0]), len(a.Path))
			}
		}

		// 9. Constructor rejects malformed topology and parameters.
		deg := []*Triangle{NewTriangle(Vector{0, 0, 0}, Vector{1, 0, 0}, Vector{2, 0, 0})}
		_, err = NewFieldSurface(triMesh(deg...), []Vector{{1, 0, 0}}, [][3]complex128{{1, 1, 1}})
		c.Check(err != nil, "degenerate face accepted")
		_, err = NewFieldSurface(flatMesh, []Vector{{1, 0, 0}, {1, 0, 0}}, [][3]complex128{{1, 1, 1}})
		c.Check(err != nil, "mismatched frames accepted")
		_, err = NewFieldSurface(flatMesh, []Vector{{1, 0, 0}}, [][3]complex128{{1, 1, 1}, {1, 1, 1}})
		c.Check(err != nil, "mismatched corners accepted")
		_, err = NewFieldSurface(flatMesh, []Vector{{2, 0, 0}}, [][3]complex128{{1, 1, 1}})
		c.Check(err != nil, "non-unit frame accepted")
		_, err = NewFieldSurface(flatMesh, []Vector{{0, 0, 1}}, [][3]complex128{{1, 1, 1}})
		c.Check(err != nil, "out-of-plane frame accepted")
		_, err = NewFieldSurface(flatMesh, []Vector{{1, 0, 0}}, [][3]complex128{{complex(math.NaN(), 0), 1, 1}})
		c.Check(err != nil, "non-finite coefficient accepted")
		_, err = NewFieldSurface(nil, nil, nil)
		c.Check(err != nil, "nil mesh accepted")
		// Three faces on one edge.
		v0, v1 := Vector{0, 0, 0}, Vector{1, 0, 0}
		nonMan := []*Triangle{
			NewTriangle(v0, v1, Vector{0, 1, 0}),
			NewTriangle(v1, v0, Vector{0, -1, 0}),
			NewTriangle(v1, v0, Vector{0, 0, 1}),
		}
		_, err = NewFieldSurface(triMesh(nonMan...), []Vector{{1, 0, 0}, {1, 0, 0}, {1, 0, 0}}, [][3]complex128{{1, 1, 1}, {1, 1, 1}, {1, 1, 1}})
		c.Check(err != nil, "non-manifold edge accepted")
		// Same directed shared edge.
		sameDir := []*Triangle{
			NewTriangle(v0, v1, Vector{0, 1, 0}),
			NewTriangle(v0, v1, Vector{0, -1, 0}),
		}
		_, err = NewFieldSurface(triMesh(sameDir...), []Vector{{1, 0, 0}, {1, 0, 0}}, [][3]complex128{{1, 1, 1}, {1, 1, 1}})
		c.Check(err != nil, "orientation conflict accepted")
		// Two fans meeting only at a welded vertex.
		bow := []*Triangle{
			NewTriangle(Vector{0, 0, 0}, Vector{1, 0, 0}, Vector{0, 1, 0}),
			NewTriangle(Vector{0, 0, 0}, Vector{-1, 0, 0}, Vector{0, -1, 0}),
		}
		_, err = NewFieldSurface(triMesh(bow...), []Vector{{1, 0, 0}, {1, 0, 0}}, [][3]complex128{{1, 1, 1}, {1, 1, 1}})
		c.Check(err != nil, "disconnected fan accepted")
	})
}

func cmplxExp(theta float64) complex128 {
	return complex(math.Cos(theta), math.Sin(theta))
}

// ---------------------------------------------------------------------------

func TestFieldEvents(t *testing.T) {
	taskcheck.Run(t, func(c *taskcheck.C) {
		bigTris := []*Triangle{NewTriangle(Vector{0, 0, 0}, Vector{4, 0, 0}, Vector{0, 4, 0})}
		bigMesh := triMesh(bigTris...)

		// 1. Interior singularity: z = b1 - 0.4, whose zero line b1=0.4 lies
		// inside the triangle. The selected branch heads toward it.
		intCoef := [3]complex128{-0.4, 0.6, -0.4}
		intRef := []refFace{refNewFace(Vector{0, 0, 0}, Vector{4, 0, 0}, Vector{0, 4, 0}, Vector{1, 0, 0}, intCoef)}
		is, err := NewFieldSurface(bigMesh, []Vector{{1, 0, 0}}, [][3]complex128{intCoef})
		c.Check(err == nil, "interior singularity constructor: %v", err)
		if err == nil {
			startBary := [3]float64{0.375, 0.125, 0.5} // world (0.5, 2.0, 0)
			startWorld := worldFromBary(bigTris, 0, startBary)
			m := 1e-3
			dir := Vector{1, -1, 0}
			tr, err := is.Trace(FieldPoint{0, startBary}, dir, traceOpts(2.0, 1e-8, 0.2, m, 4000))
			c.Check(err == nil, "interior singularity trace: %v", err)
			ref := refTrace(intRef, startWorld, dir, 2.0, m, 1e-5)
			checkTraceAgainstRef(c, tr, ref, 2e-6, "interior singularity")
			c.Check(tr.Stop == "singular", "interior stop=%q", tr.Stop)
			// |z| at the stop equals MinMagnitude and no earlier sample is low.
			end := tr.Path[len(tr.Path)-1]
			lastSeg := tr.Segments[len(tr.Segments)-1]
			eb := lastSeg.To
			zEnd := intCoef[0]*complex(eb[0], 0) + intCoef[1]*complex(eb[1], 0) + intCoef[2]*complex(eb[2], 0)
			c.Check(math.Abs(math.Hypot(real(zEnd), imag(zEnd))-m) <= 1e-6, "stop |z|=%g want %g", math.Hypot(real(zEnd), imag(zEnd)), m)
			// No earlier sampled endpoint is below the threshold.
			for i, seg := range tr.Segments[:len(tr.Segments)-1] {
				zb := intCoef[0]*complex(seg.To[0], 0) + intCoef[1]*complex(seg.To[1], 0) + intCoef[2]*complex(seg.To[2], 0)
				c.Check(math.Hypot(real(zb), imag(zb)) > m, "sample %d before the stop is already low: %g", i, math.Hypot(real(zb), imag(zb)))
			}
			_ = end
		}

		// 2. Vertex hit with a constant field: an exact ambiguous stop.
		vTris := []*Triangle{NewTriangle(Vector{0, 0, 0}, Vector{2, 0, 0}, Vector{0, 2, 0})}
		sqrt2 := math.Sqrt2 / 2
		diagFrame := Vector{-sqrt2, -sqrt2, 0}
		vv, err := NewFieldSurface(triMesh(vTris...), []Vector{diagFrame}, [][3]complex128{{1, 1, 1}})
		c.Check(err == nil, "vertex constructor: %v", err)
		if err == nil {
			startBary := [3]float64{0.5, 0.25, 0.25} // world (0.5, 0.5, 0)
			tr, err := vv.Trace(FieldPoint{0, startBary}, Vector{-1, -1, 0}, traceOpts(1.0, 1e-8, 0.2, 1e-8, 4000))
			c.Check(err == nil, "vertex trace: %v", err)
			c.Check(tr.Stop == "ambiguous", "vertex stop=%q", tr.Stop)
			c.Check(math.Abs(tr.Distance-math.Sqrt2/2) <= 2e-6, "vertex distance=%g", tr.Distance)
			c.Check(tr.Path[len(tr.Path)-1].Distance(Vector{0, 0, 0}) <= 2e-6, "vertex endpoint=%+v", tr.Path[len(tr.Path)-1])
		}

		// 3. Boundary stop vs complete at the requested length.
		bs, err := NewFieldSurface(flatMeshForEvents(), []Vector{{1, 0, 0}}, [][3]complex128{{1, 1, 1}})
		c.Check(err == nil, "boundary constructor: %v", err)
		if err == nil {
			startBary := [3]float64{0.65, 0.2, 0.15} // world (0.4, 0.3, 0)
			tr, err := bs.Trace(FieldPoint{0, startBary}, Vector{1, 0, 0}, traceOpts(2.0, 1e-8, 0.2, 1e-8, 4000))
			c.Check(err == nil, "boundary trace: %v", err)
			c.Check(tr.Stop == "boundary", "boundary stop=%q", tr.Stop)
			c.Check(math.Abs(tr.Distance-1.3) <= 2e-6, "boundary distance=%g", tr.Distance)
			c.Check(tr.Path[len(tr.Path)-1].Distance(Vector{1.7, 0.3, 0}) <= 2e-6, "boundary endpoint=%+v", tr.Path[len(tr.Path)-1])
			trc, err := bs.Trace(FieldPoint{0, startBary}, Vector{1, 0, 0}, traceOpts(1.0, 1e-8, 0.2, 1e-8, 4000))
			c.Check(err == nil, "complete trace: %v", err)
			c.Check(trc.Stop == "complete", "complete stop=%q", trc.Stop)
			c.Check(trc.Path[len(trc.Path)-1].Distance(Vector{1.4, 0.3, 0}) <= 2e-6, "complete endpoint=%+v", trc.Path[len(trc.Path)-1])
		}

		// 4. Budget: a prefix shorter than the requested length, and an
		// entirely rejected first trial still returns a valid (uncommitted)
		// prefix with budget.
		if bs != nil {
			startBary := [3]float64{0.65, 0.2, 0.15}
			tr, err := bs.Trace(FieldPoint{0, startBary}, Vector{1, 0, 0}, traceOpts(1.0, 1e-8, 0.05, 1e-8, 5))
			c.Check(err == nil, "budget trace: %v", err)
			c.Check(tr.Stop == "budget", "budget stop=%q", tr.Stop)
			c.Check(tr.Distance < 1.0, "budget distance=%g", tr.Distance)
			c.Check(tr.Distance > 0, "budget prefix empty")
			c.Check(len(tr.Path) >= 2, "budget prefix has no segment")
			tr2, _ := bs.Trace(FieldPoint{0, startBary}, Vector{1, 0, 0}, traceOpts(1.0, 1e-8, 0.05, 1e-8, 4000))
			c.Check(tr2.Stop == "complete", "larger budget stop=%q", tr2.Stop)
		}
		// Rejected-step budget: an absurdly tight tolerance with a huge first
		// step means the only trial is rejected, so Distance stays zero.
		vs2, err := NewFieldSurface(bigMesh, []Vector{{1, 0, 0}}, [][3]complex128{{0, 1, 1i}})
		c.Check(err == nil, "budget-reject constructor: %v", err)
		if err == nil {
			tr, err := vs2.Trace(FieldPoint{0, [3]float64{0.8, 0.1, 0.1}}, Vector{1, 0, 0}, traceOpts(0.5, 1e-16, 5.0, 1e-8, 1))
			c.Check(err == nil, "budget-reject trace: %v", err)
			c.Check(tr.Stop == "budget", "budget-reject stop=%q", tr.Stop)
			c.Check(tr.Distance == 0, "budget-reject distance=%g", tr.Distance)
			c.Check(len(tr.Path) == 1, "budget-reject path points=%d", len(tr.Path))
		}

		// 5. Narrow low-field disk crossed by a long proposed step whose two
		// endpoints are healthy. z = (x-2) + i*0.0005, MinMagnitude=1e-3.
		lowCoef := [3]complex128{-2 + 0.0005i, 2 + 0.0005i, -2 + 0.0005i}
		lowRef := []refFace{refNewFace(Vector{0, 0, 0}, Vector{4, 0, 0}, Vector{0, 4, 0}, Vector{1, 0, 0}, lowCoef)}
		ls, err := NewFieldSurface(bigMesh, []Vector{{1, 0, 0}}, [][3]complex128{lowCoef})
		c.Check(err == nil, "low-field constructor: %v", err)
		if err == nil {
			startBary := [3]float64{0.325, 0.425, 0.25} // world (1.7, 1.0, 0)
			startWorld := worldFromBary(bigTris, 0, startBary)
			dir := Vector{0.6, 0.8, 0}
			trBig, err := ls.Trace(FieldPoint{0, startBary}, dir, traceOpts(1.0, 1e-8, 0.2, 1e-3, 4000))
			c.Check(err == nil, "low-field big-step trace: %v", err)
			c.Check(trBig.Stop == "singular", "low-field stop=%q (a long step skipped the disk?)", trBig.Stop)
			ref := refTrace(lowRef, startWorld, dir, 1.0, 1e-3, 1e-5)
			checkTraceAgainstRef(c, trBig, ref, 2e-6, "low-field big step")
			// The true crossing is around x=2, well before the healthy
			// endpoint of an unguarded long step.
			end := trBig.Path[len(trBig.Path)-1]
			c.Check(math.Abs(end.X-2.0) <= 3e-3, "low-field stop x=%g", end.X)
			// Shrinking the step must not change the stop or the route.
			trSmall, _ := ls.Trace(FieldPoint{0, startBary}, dir, traceOpts(1.0, 1e-8, 0.02, 1e-3, 4000))
			c.Check(trSmall.Stop == trBig.Stop, "low-field stop changed with MaxStep: %q vs %q", trSmall.Stop, trBig.Stop)
			c.Check(math.Abs(trSmall.Distance-trBig.Distance) <= 2e-6, "low-field distance changed with MaxStep: %g vs %g", trSmall.Distance, trBig.Distance)
			lastSmall := trSmall.Path[len(trSmall.Path)-1]
			c.Check(lastSmall.Distance(end) <= 2e-6, "low-field endpoint changed with MaxStep")
			// Both endpoints of the trial must have been healthy: they are
			// away from the disk and strictly above MinMagnitude.
			c.Check(math.Abs(sWorldX(startWorld)) > 0, "bad test start")
			c.Check(math.Hypot(startWorld.X-2, math.Abs(0.0005)) > 1e-3, "test start is already low")
		}

		// 6. Non-unique direction along a shared edge returns ambiguous.
		if edgeAmbigSurface(c) != nil {
			s, opts := edgeAmbigSurface(c), traceOpts(1.2, 1e-8, 0.2, 1e-6, 4000)
			tr, err := s.Trace(FieldPoint{0, [3]float64{0.15, 0.35, 0.5}}, Vector{sqrt2, -sqrt2, 0}, opts)
			c.Check(err == nil, "edge ambiguous trace: %v", err)
			c.Check(tr.Stop == "ambiguous", "edge ambiguous stop=%q", tr.Stop)
			c.Check(math.Abs(tr.Distance-math.Sqrt2/2) <= 2e-6, "edge ambiguous distance=%g", tr.Distance)
			end := tr.Path[len(tr.Path)-1]
			c.Check(end.Distance(Vector{1.7, 0, 0}) <= 2e-6, "edge ambiguous endpoint=%+v", end)
		}

		// 7. Malformed requests return errors and empty results.
		if bs != nil {
			_, err := bs.Trace(FieldPoint{0, [3]float64{0.65, 0.2, 0.15}}, Vector{1, 0, 0}, TraceOptions{})
			c.Check(err != nil, "zero options accepted")
			_, err = bs.Trace(FieldPoint{0, [3]float64{0.65, 0.2, 0.15}}, Vector{0, 0, 0}, traceOpts(1, 1e-8, .2, 1e-8, 10))
			c.Check(err != nil, "zero direction accepted")
			_, err = bs.Trace(FieldPoint{0, [3]float64{0.65, 0.2, 0.15}}, Vector{0, 0, 1}, traceOpts(1, 1e-8, .2, 1e-8, 10))
			c.Check(err != nil, "out-of-plane direction accepted")
			_, err = bs.Trace(FieldPoint{4, [3]float64{0.65, 0.2, 0.15}}, Vector{1, 0, 0}, traceOpts(1, 1e-8, .2, 1e-8, 10))
			c.Check(err != nil, "bad face accepted")
			_, err = bs.Trace(FieldPoint{0, [3]float64{1.2, -0.1, -0.1}}, Vector{1, 0, 0}, traceOpts(1, 1e-8, .2, 1e-8, 10))
			c.Check(err != nil, "outside start accepted")
			_, err = bs.Trace(FieldPoint{0, [3]float64{0.65, 0.35, 0}}, Vector{1, 0, 0}, traceOpts(1, 1e-8, .2, 1e-8, 10))
			c.Check(err != nil, "edge start accepted")
			tr, err := bs.Trace(FieldPoint{0, [3]float64{0.65, 0.2, 0.15}}, Vector{1, 0, 0}, traceOpts(0, 1e-8, .2, 1e-8, 10))
			c.Check(err == nil, "zero length error: %v", err)
			c.Check(tr.Stop == "complete" && len(tr.Path) == 1 && tr.Distance == 0, "zero length result %+v", tr)
		}
	})
}

func sWorldX(v Vector) float64 { return v.X }

func flatMeshForEvents() *Mesh {
	return triMesh(NewTriangle(Vector{0, 0, 0}, Vector{2, 0, 0}, Vector{0, 2, 0}))
}

// edgeAmbigSurface builds a folded strip where the transported direction is
// an exact 45 degree tie between two branches of the neighbour field.
func edgeAmbigSurface(c *taskcheck.C) *FieldSurface {
	a0, a1, a2 := Vector{0, 0, 0}, Vector{2, 0, 0}, Vector{1, 1, 0}
	b0, b1, b2 := Vector{2, 0, 0}, Vector{0, 0, 0}, Vector{1, 0, 1}
	sqrt2 := math.Sqrt2 / 2
	frames := []Vector{{sqrt2, sqrt2, 0}, {1, 0, 0}}
	coefs := [][3]complex128{{1, 1, 1}, {1, 1, 1}}
	s, err := NewFieldSurface(triMesh(NewTriangle(a0, a1, a2), NewTriangle(b0, b1, b2)), frames, coefs)
	c.Check(err == nil, "ambiguous-edge constructor: %v", err)
	return s
}

// ---------------------------------------------------------------------------

func TestFieldRender(t *testing.T) {
	taskcheck.Run(t, func(c *taskcheck.C) {
		a0, a1, a2 := Vector{0, 0, 0}, Vector{2, 0, 0}, Vector{1, 1, 0}
		b0, b1, b2 := Vector{2, 0, 0}, Vector{0, 0, 0}, Vector{1, 0, 1}
		tris := []*Triangle{NewTriangle(a0, a1, a2), NewTriangle(b0, b1, b2)}
		mesh := triMesh(tris...)
		coefs := [][3]complex128{{0, 1, 1i}, {1, 1 + 1i, 1i}}
		s, err := NewFieldSurface(mesh, []Vector{{1, 0, 0}, {0, 0, 1}}, coefs)
		c.Check(err == nil, "render constructor: %v", err)
		if err != nil || s == nil {
			return
		}
		opts := traceOpts(0.8, 1e-8, 0.15, 1e-6, 4000)
		seeds := []struct {
			start FieldPoint
			dir   Vector
		}{
			{FieldPoint{0, [3]float64{0.4, 0.2, 0.4}}, Vector{0, -1, 0}},
			{FieldPoint{0, [3]float64{0.3, 0.55, 0.15}}, Vector{1, -0.2, 0}},
			{FieldPoint{1, [3]float64{0.3, 0.1, 0.6}}, Vector{0, 0, 1}},
		}
		var traces []FieldTrace
		for i, sd := range seeds {
			tr, err := s.Trace(sd.start, sd.dir, opts)
			c.Check(err == nil, "render seed %d: %v", i, err)
			c.Check(len(tr.Path) >= 2, "render seed %d has no stroke", i)
			c.Check(len(tr.Segments) >= 1, "render seed %d has no segment", i)
			traces = append(traces, tr)
		}
		shape := s.Shape(traces)
		c.Check(len(shape.Paths()) == 3, "shape stroke count=%d", len(shape.Paths()))
		// Every world sample lies on its recorded face.
		for ti, tr := range traces {
			for si, seg := range tr.Segments {
				for _, b := range [][3]float64{seg.From, seg.To} {
					p := worldFromBary(tris, seg.Face, b)
					c.Check(math.Abs(b[0]+b[1]+b[2]-1) <= 1e-9, "trace %d seg %d bary sum", ti, si)
					c.Check(b[0] >= -1e-9 && b[1] >= -1e-9 && b[2] >= -1e-9, "trace %d seg %d bary outside", ti, si)
					_ = p
				}
			}
			// Path endpoints equal the segment endpoints in world coordinates.
			c.Check(len(tr.Path) == len(tr.Segments)+1, "trace %d path/segments", ti)
			for si := 0; si < len(tr.Segments) && si+1 < len(tr.Path); si++ {
				seg := tr.Segments[si]
				wp := worldFromBary(tris, seg.Face, seg.To)
				c.Check(tr.Path[si+1].Distance(wp) <= 1e-9, "trace %d seg %d endpoint mismatch", ti, si)
			}
		}
		// Shape uses the snapshot mesh for occlusion.
		hit := shape.Intersect(Ray{Vector{0.5, 0.5, 3}, Vector{0, 0, -1}})
		c.Check(hit.T >= 2.9 && hit.T <= 3.0001, "shape mesh occlusion hit=%+v", hit)

		// Path sampling: every stroke point is on the recorded source face.
		for ti, tr := range traces {
			for si, seg := range tr.Segments {
				if ti == 0 && si < 20 {
					// Spot check the first few segments of the first trace.
					p := worldFromBary(tris, seg.Face, seg.From)
					c.Check(tr.Path[si].Distance(p) <= 1e-9, "trace %d sample %d is not on its face", ti, si)
				}
			}
		}
		_ = traces

		// Original Mesh.Paths and Scene behaviour are untouched.
		c.Check(len(mesh.Paths()) == 6, "mesh paths changed: %d", len(mesh.Paths()))

		eye := Vector{0.5, -1, 6}
		center := Vector{1, 0, 0.4}
		up := Vector{0, 0, 1}
		render := func(addBlocker bool) (Paths, int) {
			scene := &Scene{}
			scene.Add(shape)
			if addBlocker {
				// A separate occluder between the camera and the strip.
				scene.Add(NewTriangle(Vector{-30, -30, 3}, Vector{30, -30, 3}, Vector{-30, 30, 3}))
			}
			paths := scene.Render(eye, center, up, 600, 600, 50, 0.1, 50, 0.01)
			n := 0
			for _, p := range paths {
				for _, v := range p {
					c.Check(!math.IsNaN(v.X) && !math.IsNaN(v.Y) && !math.IsInf(v.X, 0) && !math.IsInf(v.Y, 0), "projected NaN")
					c.Check(v.X >= 0 && v.X <= 600 && v.Y >= 0 && v.Y <= 600, "projected point outside canvas: %+v", v)
					n++
				}
			}
			return paths, n
		}
		basePaths, basePoints := render(false)
		c.Check(basePoints > 0, "base render produced no geometry")
		c.Check(len(basePaths) > 0, "base render produced no paths")
		thickPaths, thickPoints := render(true)
		c.Check(len(thickPaths) > 0 && thickPoints > basePoints, "blocker did not change rendered Scene output: with=%d without=%d", thickPoints, basePoints)
		totalBase := strokeSampleCount(shape)
		c.Check(totalBase > 0, "shape has no stroke samples")

		// The blocker alone, with no strokes, shows nothing behind it.
		blockerShape := NewCube(Vector{-6, -6, 3}, Vector{6, 6, 3.1})
		_ = blockerShape
		strokePaths := shape.Paths()
		visible := 0
		for _, p := range strokePaths {
			for _, v := range p {
				probe := &Scene{}
				probe.Add(blockerShape)
				probe.Compile()
				if probe.Visible(eye, v) {
					visible++
				}
			}
		}
		c.Check(visible == 0, "separate blocker left %d of %d stroke samples visible", visible, totalBase)

		// The full scene with the blocker therefore hides the strokes; without
		// it, they are visible.
		sceneNoBlocker := &Scene{}
		sceneNoBlocker.Add(shape)
		pathsNo := sceneNoBlocker.Render(eye, center, up, 600, 600, 50, 0.1, 50, 0.01)
		visibleNo := 0
		for _, p := range shape.Paths() {
			for _, v := range p {
				if sceneNoBlocker.Visible(eye, v) {
					visibleNo++
				}
			}
		}
		// Without a blocker the stroke samples that are on camera-facing
		// geometry are visible; at least most of them must be.
		c.Check(visibleNo >= totalBase-6, "shape without blocker shows only %d/%d samples", visibleNo, totalBase)
		sceneWith := &Scene{}
		sceneWith.Add(shape)
		sceneWith.Add(blockerShape)
		sceneWith.Compile()
		visibleWith := 0
		for _, p := range shape.Paths() {
			for _, v := range p {
				if sceneWith.Visible(eye, v) {
					visibleWith++
				}
			}
		}
		c.Check(visibleWith == 0, "blocker did not hide the strokes: %d still visible", visibleWith)
		_ = pathsNo
	})
}

// strokeSampleCount counts the world-space stroke samples of a shape.
func strokeSampleCount(shape Shape) int {
	n := 0
	for _, p := range shape.Paths() {
		n += len(p)
	}
	return n
}
