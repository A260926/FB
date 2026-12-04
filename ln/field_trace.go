package ln

import (
	"fmt"
	"math"
)

const twoPi = 2 * math.Pi

type fieldState struct {
	face int
	b    [3]float64
	rho  float64 // unwrapped angle of the selected root
	psi  float64 // unwrapped argument of z at the current point
}

func complexAbs2(z complex128) float64 {
	r, i := real(z), imag(z)
	return r*r + i*i
}

func complexAbs(z complex128) float64 {
	return math.Sqrt(complexAbs2(z))
}

func (st fieldState) withB(b [3]float64) fieldState {
	st.b = b
	return st
}

func (s *FieldSurface) worldState(st fieldState) Vector {
	return s.worldPoint(st.face, st.b)
}

// liftNear returns the representative of the four roots of z^4 nearest ref.
// The roots have angles psi/4 + k*pi/2; selecting the representative within
// pi/4 of ref keeps the branch continuous across an argument crossing, where
// the principal atan2 value jumps by 2*pi. The unwrapped argument psi is
// maintained alongside so that jump is interpreted correctly.
func (s *FieldSurface) liftNear(face int, b [3]float64, ref, psi float64) (float64, float64, bool) {
	z := s.fieldValue(face, b)
	if z == 0 || !finiteFloat(real(z)) || !finiteFloat(imag(z)) {
		return ref, psi, false
	}
	raw := math.Atan2(imag(z), real(z))
	// Nearest representative of raw (plus a multiple of 2*pi) to psi.
	jump := raw - psi
	jump -= twoPi * math.Floor((jump+math.Pi)/twoPi)
	psi += jump
	// Nearest root angle to ref.
	d := psi/4 - ref
	d -= (math.Pi / 2) * math.Floor((d+math.Pi/4)/(math.Pi/2))
	return ref + d, psi, true
}

// derivAt returns d(b1)/ds, d(b2)/ds of the selected branch at st and updates
// st.rho/st.psi to the lifted branch there.
func (s *FieldSurface) derivAt(st *fieldState) (float64, float64, bool) {
	z := s.fieldValue(st.face, st.b)
	if z == 0 || !finiteFloat(real(z)) || !finiteFloat(imag(z)) {
		return 0, 0, false
	}
	rho, psi, ok := s.liftNear(st.face, st.b, st.rho, st.psi)
	if !ok {
		return 0, 0, false
	}
	st.rho = rho
	st.psi = psi
	dir := s.fieldFrameDirection(st.face, rho)
	b1, b2 := s.solveBaryDerivative(st.face, dir)
	if !finiteFloat(b1) || !finiteFloat(b2) {
		return 0, 0, false
	}
	return b1, b2, true
}

func addBary(b [3]float64, db1, db2, h float64) [3]float64 {
	var r [3]float64
	r[1] = b[1] + h*db1
	r[2] = b[2] + h*db2
	r[0] = 1 - r[1] - r[2]
	return r
}

// rkStep performs one classical RK4 step of world arc length h. The second
// return is false when a stage landed on the low-field region; the returned
// state is then the furthest valid partial step, usable for event scanning.
func (s *FieldSurface) rkStep(u fieldState, h float64) (fieldState, bool) {
	u1 := u
	k1a, k1b, ok1 := s.derivAt(&u1)
	if !ok1 {
		return u, false
	}
	m1 := u1.withB(addBary(u.b, k1a, k1b, h/2))
	k2a, k2b, ok2 := s.derivAt(&m1)
	if !ok2 {
		return m1, false
	}
	m2 := u1.withB(addBary(u.b, k2a, k2b, h/2))
	k3a, k3b, ok3 := s.derivAt(&m2)
	if !ok3 {
		return m2, false
	}
	e1 := u1.withB(addBary(u.b, k3a, k3b, h))
	k4a, k4b, ok4 := s.derivAt(&e1)
	if !ok4 {
		return e1, false
	}
	v := u
	v.b = addBary(u.b, (k1a+2*k2a+2*k3a+k4a)/6, (k1b+2*k2b+2*k3b+k4b)/6, h)
	v.rho, v.psi, _ = s.liftNear(v.face, v.b, u1.rho, u1.psi)
	return v, true
}

// propose performs two half steps and one full RK4 step, returning the
// half-step endpoint and its world-space difference from the full step as an
// error estimate. failed reports that a stage reached the low-field region;
// the returned partial state and its valid fraction of h are then used only
// for event location, never committed as a step of length h.
func (s *FieldSurface) propose(u fieldState, h float64) (v fieldState, err, valid float64, failed bool) {
	half1, ok1 := s.rkStep(u, h/2)
	half2, ok2 := s.rkStep(half1, h/2)
	full, okF := s.rkStep(u, h)
	if !ok1 || !ok2 || !okF {
		bv, frac := half2, 1.0
		switch {
		case !ok1:
			bv, frac = u, 0
		case !ok2:
			bv, frac = half1, 0.5
		}
		return bv, 0, frac, true
	}
	err = s.worldState(half2).Distance(s.worldState(full))
	if !finiteFloat(err) {
		err = math.Inf(1)
	}
	return half2, err, 1.0, false
}

// firstSingularChord returns the first t in (0,1] with |z|<=minimum along the
// affine barycentric chord u->v. The path curvature between u and v is
// bounded by the error tolerance, so the located point is accurate in world
// space even though the test itself is evaluated on the chord.
func (s *FieldSurface) firstSingularChord(u, v fieldState, minimum float64) (float64, bool) {
	if u.face != v.face {
		return 0, false
	}
	zu := s.fieldValue(u.face, u.b)
	zv := s.fieldValue(v.face, v.b)
	dz := zv - zu
	A := complexAbs2(dz)
	if A == 0 {
		return 0, false
	}
	B := 2 * (real(zu)*real(dz) + imag(zu)*imag(dz))
	C := complexAbs2(zu) - minimum*minimum
	disc := B*B - 4*A*C
	scale := B*B + 4*A*math.Abs(C) + 1e-300
	if disc < 0 {
		if disc <= -1e-12*scale {
			return 0, false
		}
		t := -B / (2 * A)
		if t > 0 && t <= 1 {
			return t, true
		}
		return 0, false
	}
	sq := math.Sqrt(disc)
	t1 := (-B - sq) / (2 * A)
	if t1 > 0 && t1 <= 1 {
		return t1, true
	}
	t2 := (-B + sq) / (2 * A)
	if t2 > 0 && t2 <= 1 {
		return t2, true
	}
	return 0, false
}

func lerpBary(a, b [3]float64, t float64) [3]float64 {
	var r [3]float64
	for k := 0; k < 3; k++ {
		r[k] = a[k] + t*(b[k]-a[k])
	}
	return r
}

type edgeEvent struct {
	found     bool
	t         float64
	edge      int
	ambiguous bool
	boundary  bool
}

// firstEdgeChord locates the first crossing of a triangle edge along the
// affine barycentric chord u->v. Edge k is opposite corner k.
func (s *FieldSurface) firstEdgeChord(u, v fieldState) edgeEvent {
	const edgeEps = 1e-11
	const cornerEps = 1e-8
	const tieEps = 1e-9
	if u.face != v.face {
		return edgeEvent{}
	}
	face := &s.faces[u.face]
	var result edgeEvent
	for k := 0; k < 3; k++ {
		bu := u.b[k]
		bv := v.b[k]
		if math.Abs(bu) <= edgeEps {
			if bv < -edgeEps {
				// The branch points out of the face through the edge it just
				// crossed: no valid interior continuation.
				return edgeEvent{found: true, t: 0, edge: k, ambiguous: true}
			}
			continue
		}
		if bu <= 0 || bv >= 0 {
			continue
		}
		t := bu / (bu - bv)
		if t < 0 || t > 1 {
			continue
		}
		bc := lerpBary(u.b, v.b, t)
		badCorner := false
		for j := 0; j < 3; j++ {
			if j != k && math.Abs(bc[j]) <= cornerEps {
				badCorner = true
			}
		}
		if !result.found || t < result.t-tieEps {
			result = edgeEvent{found: true, t: t, edge: k, ambiguous: badCorner,
				boundary: face.neighbor[k] < 0}
		} else if math.Abs(t-result.t) <= tieEps {
			result.ambiguous = true
		}
	}
	return result
}

// refineEdge bisects on the actual RK4 partial steps from u to locate the
// crossing of edge k with high accuracy. It returns the endpoint state and
// the arc length from u.
func (s *FieldSurface) refineEdge(u, v fieldState, h float64, k int, hint float64) (fieldState, float64) {
	const iterations = 60
	// If the curved path does not reach this edge at the end of the step, use
	// the affine chord estimate instead.
	eh, okh := s.rkStep(u, h)
	if okh && eh.b[k] < 0 {
		lo, hi := 0.0, h
		for i := 0; i < iterations; i++ {
			mid := (lo + hi) / 2
			st, ok := s.rkStep(u, mid)
			if !ok {
				lo = mid
				continue
			}
			if st.b[k] < 0 {
				hi = mid
			} else {
				lo = mid
			}
		}
		st, _ := s.rkStep(u, hi)
		st.b = clampBary(st.b)
		rho, psi, _ := s.liftNear(st.face, st.b, u.rho, u.psi)
		st.rho, st.psi = rho, psi
		return st, hi
	}
	st := u.withB(clampBary(lerpBary(u.b, v.b, hint)))
	rho, psi, _ := s.liftNear(st.face, st.b, u.rho, u.psi)
	st.rho, st.psi = rho, psi
	return st, hint * h
}

// clampBary snaps tiny negative barycentric coordinates at an edge crossing
// to zero and restores the sum to one.
func clampBary(b [3]float64) [3]float64 {
	const eps = 1e-9
	for k := 0; k < 3; k++ {
		if b[k] < 0 && b[k] > -eps {
			b[k] = 0
		}
	}
	s := b[0] + b[1] + b[2]
	if s != 0 && math.Abs(s-1) <= eps {
		b[0] /= s
		b[1] /= s
		b[2] /= s
	}
	return b
}

// refineSingular bisects on the actual RK4 partial steps to locate the first
// point where |z|<=minimum, using a coarse scan to pick the bracket.
func (s *FieldSurface) refineSingular(u fieldState, h float64, minimum, hint float64) (fieldState, float64) {
	const scan = 16
	prevS := 0.0
	// |z| at the start is above the threshold by construction.
	lo, hi := 0.0, -1.0
	for j := 1; j <= scan; j++ {
		sj := h * float64(j) / scan
		st, ok := s.rkStep(u, sj)
		if !ok {
			lo, hi = prevS, sj
			break
		}
		z := s.fieldValue(st.face, st.b)
		if complexAbs(z) <= minimum {
			lo, hi = prevS, sj
			break
		}
		prevS = sj
	}
	if hi < 0 {
		// The curved path stays healthy at the sampled points; the event is
		// either tangential or the scan missed a very narrow disk. The chord
		// test has already shown a crossing, so evaluate at the chord hint.
		arc := hint * h
		st, ok := s.rkStep(u, arc)
		if !ok {
			// Bisect down to the largest healthy partial step.
			lo, hiStep := 0.0, arc
			for i := 0; i < 60; i++ {
				mid := (lo + hiStep) / 2
				if _, ok := s.rkStep(u, mid); ok {
					lo = mid
				} else {
					hiStep = mid
				}
			}
			st, _ = s.rkStep(u, lo)
			arc = lo
		}
		rho, psi, _ := s.liftNear(st.face, st.b, u.rho, u.psi)
		st.rho, st.psi = rho, psi
		return st, arc
	}
	for i := 0; i < 60; i++ {
		mid := (lo + hi) / 2
		st, ok := s.rkStep(u, mid)
		if !ok {
			hi = mid
			continue
		}
		z := s.fieldValue(st.face, st.b)
		if complexAbs(z) <= minimum {
			hi = mid
		} else {
			lo = mid
		}
	}
	st, _ := s.rkStep(u, hi)
	rho, psi, _ := s.liftNear(st.face, st.b, u.rho, u.psi)
	st.rho, st.psi = rho, psi
	return st, hi
}

// neighborBary maps a crossing on shared edge k of face f into the
// barycentric coordinates of the neighboring face.
func (s *FieldSurface) neighborBary(f, k int, b [3]float64) (int, int, [3]float64) {
	face := &s.faces[f]
	g := face.neighbor[k]
	if g < 0 {
		return -1, -1, b
	}
	e := face.neighborEdge[k]
	idA := face.vert[(k+1)%3]
	idB := face.vert[(k+2)%3]
	t := b[(k+2)%3]
	if t < 0 {
		t = 0
	}
	if t > 1 {
		t = 1
	}
	var nb [3]float64
	ga := s.faces[g].vert[(e+1)%3]
	gb := s.faces[g].vert[(e+2)%3]
	if ga == idA && gb == idB {
		nb[(e+1)%3] = 1 - t
		nb[(e+2)%3] = t
	} else if ga == idB && gb == idA {
		nb[(e+1)%3] = t
		nb[(e+2)%3] = 1 - t
	} else {
		nb[(e+1)%3] = 1 - t
		nb[(e+2)%3] = t
	}
	return g, e, nb
}

// transportDirection unfolds face f onto face g about their shared edge.
func (s *FieldSurface) transportDirection(f, g int, edgeA, edgeB Vector, d Vector) Vector {
	e := edgeB.Sub(edgeA)
	if e.Length() == 0 {
		return d
	}
	e = e.Normalize()
	qF := s.faces[f].normal.Cross(e)
	qG := s.faces[g].normal.Cross(e)
	return e.MulScalar(d.Dot(e)).Add(qG.MulScalar(d.Dot(qF)))
}

// branchAt picks the field branch of face f at position b whose world direction
// is closest to the given direction. Tied branches make the result ambiguous.
func (s *FieldSurface) branchAt(face int, b [3]float64, direction Vector) (float64, bool) {
	z := s.fieldValue(face, b)
	if z == 0 {
		return 0, false
	}
	base := math.Atan2(imag(z), real(z))
	bestScore := math.Inf(-1)
	second := math.Inf(-1)
	var bestRho float64
	for k := 0; k < 4; k++ {
		rho := (base + twoPi*float64(k)) / 4
		score := s.fieldFrameDirection(face, rho).Dot(direction)
		if score > bestScore {
			second = bestScore
			bestScore = score
			bestRho = rho
		} else if score > second {
			second = score
		}
	}
	if second > math.Inf(-1) && bestScore-second <= 1e-9 {
		return bestRho, false
	}
	return bestRho, true
}

func validTraceOptions(opts TraceOptions) bool {
	return finiteFloat(opts.Length) && opts.Length >= 0 &&
		finiteFloat(opts.Tolerance) && opts.Tolerance > 0 &&
		finiteFloat(opts.MaxStep) && opts.MaxStep > 0 &&
		finiteFloat(opts.MinMagnitude) && opts.MinMagnitude > 0 &&
		opts.MaxSteps > 0
}

func validBary(b [3]float64) bool {
	sum := b[0] + b[1] + b[2]
	if math.Abs(sum-1) > 1e-12 {
		return false
	}
	for k := 0; k < 3; k++ {
		if b[k] <= 0 || !finiteFloat(b[k]) {
			return false
		}
	}
	return true
}

// Trace integrates a stroke from start along the selected branch of the
// four-direction field.
func (s *FieldSurface) Trace(start FieldPoint, direction Vector, opts TraceOptions) (FieldTrace, error) {
	var empty FieldTrace
	if !validTraceOptions(opts) {
		return empty, fmt.Errorf("field trace: invalid options")
	}
	if start.Face < 0 || start.Face >= len(s.faces) {
		return empty, fmt.Errorf("field trace: face %d out of range", start.Face)
	}
	if !finiteVector(direction) {
		return empty, fmt.Errorf("field trace: non-finite direction")
	}
	if !validBary(start.Bary) {
		return empty, fmt.Errorf("field trace: start is not strictly inside a face")
	}
	face := &s.faces[start.Face]
	proj := direction.Sub(face.normal.MulScalar(direction.Dot(face.normal)))
	if proj.Length() == 0 || !finiteVector(proj) {
		return empty, fmt.Errorf("field trace: direction has no in-plane component")
	}

	z0 := s.fieldValue(start.Face, start.Bary)
	if z0 == 0 || complexAbs2(z0) <= opts.MinMagnitude*opts.MinMagnitude {
		wp := s.worldPoint(start.Face, start.Bary)
		return FieldTrace{Path: Path{wp}, Stop: "singular"}, nil
	}

	// Initial branch: closest to the projected world direction; exact ties
	// choose the smallest k in [0,3], so only a strictly larger projection
	// replaces the incumbent.
	psi0 := math.Atan2(imag(z0), real(z0))
	bestDot := math.Inf(-1)
	var bestRho float64
	for k := 0; k < 4; k++ {
		r := (psi0 + twoPi*float64(k)) / 4
		d := s.fieldFrameDirection(start.Face, r).Dot(proj)
		if d > bestDot+1e-12 {
			bestDot = d
			bestRho = r
		}
	}
	u := fieldState{face: start.Face, b: start.Bary}
	u.rho, u.psi, _ = s.liftNear(start.Face, start.Bary, bestRho, psi0)

	result := FieldTrace{Path: Path{s.worldPoint(start.Face, start.Bary)}, Stop: "complete"}
	if opts.Length == 0 {
		return result, nil
	}

	distance := 0.0
	trials := 0
	h := opts.MaxStep
	diag := s.box.Size().Length()
	if diag == 0 {
		diag = 1
	}
	minH := 1e-13 * math.Max(1, diag)

	// commitAtEvent appends the accepted prefix ending at an event. The event
	// point ends this segment and starts the next one, but is stored once in
	// Path; adjacent segments retain their own face identities.
	commitAtEvent := func(from, to fieldState, length float64) {
		if length <= 0 {
			return
		}
		result.Segments = append(result.Segments, FieldSegment{
			Face:   from.face,
			From:   from.b,
			To:     to.b,
			Length: length,
		})
		result.Path = append(result.Path, s.worldPoint(to.face, to.b))
		result.Distance += length
		distance += length
	}

	for {
		remaining := opts.Length - distance
		if remaining <= 0 {
			result.Stop = "complete"
			return result, nil
		}
		if trials >= opts.MaxSteps {
			result.Stop = "budget"
			return result, nil
		}
		trials++

		step := h
		if step > remaining {
			step = remaining
		}
		if step > opts.MaxStep {
			step = opts.MaxStep
		}
		if step < minH {
			result.Stop = "budget"
			return result, nil
		}

		v, err, valid, failed := s.propose(u, step)
		trial := step
		if failed {
			// Only part of the proposed step was integrated; events lie
			// within that valid fraction.
			trial = step * valid
		}
		if !failed && err > opts.Tolerance {
			factor := 0.5 * math.Sqrt(math.Sqrt(opts.Tolerance/err))
			if factor > 0.7 {
				factor = 0.7
			}
			if factor < 0.05 {
				factor = 0.05
			}
			h = step * factor
			continue
		}

		// Locate the first crossing inside the trial before committing it.
		singT, singFound := s.firstSingularChord(u, v, opts.MinMagnitude)
		edge := s.firstEdgeChord(u, v)
		if failed && edge.found && edge.t == 0 && edge.ambiguous {
			// The selected branch points straight out of the face it just
			// entered; no valid interior continuation.
			result.Stop = "ambiguous"
			return result, nil
		}
		if failed && !edge.found && !singFound {
			// Curved-path stage failure without a detectable event: retry
			// with a smaller step.
			h = step * 0.5
			continue
		}
		// Competing events use singularity > ambiguous > boundary priority.
		singular := singFound && (!edge.found || singT <= edge.t+1e-9)

		if !singular && !edge.found {
			commitAtEvent(u, v, trial)
			u = v
			if failed {
				h = step
			} else if err < 1e-6*opts.Tolerance {
				h = step * 3
			} else if err < 0.5*opts.Tolerance {
				h = step * 2
			} else {
				h = step * 1.5
			}
			if h > opts.MaxStep {
				h = opts.MaxStep
			}
			continue
		}

		if singular {
			eventState, length := s.refineSingular(u, trial, opts.MinMagnitude, singT)
			commitAtEvent(u, eventState, length)
			result.Stop = "singular"
			return result, nil
		}

		// Edge crossing.
		if edge.t == 0 {
			// Cannot advance (branch points out through the entry edge).
			result.Stop = "ambiguous"
			return result, nil
		}
		eventState, length := s.refineEdge(u, v, trial, edge.edge, edge.t)
		if edge.ambiguous || edge.boundary {
			commitAtEvent(u, eventState, length)
			if edge.ambiguous {
				result.Stop = "ambiguous"
			} else {
				result.Stop = "boundary"
			}
			return result, nil
		}

		commitAtEvent(u, eventState, length)
		g, _, nb := s.neighborBary(eventState.face, edge.edge, eventState.b)
		zg := s.fieldValue(g, nb)
		if zg == 0 || complexAbs2(zg) <= opts.MinMagnitude*opts.MinMagnitude {
			// The crossing lands in the next face's low-field region.
			result.Stop = "singular"
			return result, nil
		}
		f := eventState.face
		k := edge.edge
		aID := s.faces[f].vert[(k+1)%3]
		bID := s.faces[f].vert[(k+2)%3]
		dirIn := s.fieldFrameDirection(f, eventState.rho)
		trans := s.transportDirection(f, g, s.verts[aID], s.verts[bID], dirIn)
		rhoG, unique := s.branchAt(g, nb, trans)
		if !unique {
			result.Stop = "ambiguous"
			return result, nil
		}
		// Re-seed the argument tracking in the neighbor's own gauge.
		psiG := math.Atan2(imag(zg), real(zg))
		rhoG, psiG, _ = s.liftNear(g, nb, rhoG, psiG)
		u = fieldState{face: g, b: nb, rho: rhoG, psi: psiG}
	}
}
