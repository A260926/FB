package ln

import (
	"errors"
	"math"
)

// Trace integrates a stroke along the four-direction field of the surface.
//
// The returned FieldTrace always contains a valid accumulated prefix for
// geometric stops and budget exhaustion; malformed requests return an error
// and an empty result.
func (s *FieldSurface) Trace(start FieldPoint, direction Vector, opts TraceOptions) (FieldTrace, error) {
	var empty FieldTrace
	if start.Face < 0 || start.Face >= len(s.faces) {
		return empty, errors.New("field trace: start face out of range")
	}
	b := start.Bary
	if !fieldFinite(b[0]) || !fieldFinite(b[1]) || !fieldFinite(b[2]) {
		return empty, errors.New("field trace: non-finite barycentric coordinate")
	}
	sum := b[0] + b[1] + b[2]
	if math.Abs(sum-1) > 1e-12 {
		return empty, errors.New("field trace: barycentric coordinates do not sum to one")
	}
	const insideEps = 1e-9
	for k := 0; k < 3; k++ {
		if b[k] < -insideEps {
			return empty, errors.New("field trace: start is outside its face")
		}
	}
	if b[0] < 0 {
		b[0] = 0
	}
	if b[1] < 0 {
		b[1] = 0
	}
	if b[2] < 0 {
		b[2] = 0
	}
	sum = b[0] + b[1] + b[2]
	for k := 0; k < 3; k++ {
		b[k] /= sum
	}
	if !fieldFiniteVector(direction) {
		return empty, errors.New("field trace: non-finite direction")
	}
	if direction.LengthSquared() == 0 {
		return empty, errors.New("field trace: zero direction")
	}
	if !fieldFinite(opts.Length) || opts.Length < 0 {
		return empty, errors.New("field trace: invalid length")
	}
	if !fieldFinite(opts.Tolerance) || opts.Tolerance <= 0 {
		return empty, errors.New("field trace: invalid tolerance")
	}
	if !fieldFinite(opts.MaxStep) || opts.MaxStep <= 0 {
		return empty, errors.New("field trace: invalid max step")
	}
	if !fieldFinite(opts.MinMagnitude) || opts.MinMagnitude <= 0 {
		return empty, errors.New("field trace: invalid min magnitude")
	}
	if opts.MaxSteps <= 0 {
		return empty, errors.New("field trace: invalid max steps")
	}

	face := start.Face
	p0 := s.polyPosition(face, b)
	t := FieldTrace{Path: Path{p0}}

	z := s.zAt(face, b)
	if cmplxAbs(z) <= opts.MinMagnitude {
		t.Stop = FieldStopSingular
		return t, nil
	}
	// The initial branch is chosen in the face frame; an exact tie resolves to
	// the smallest k, which branchClosestWorld already does.
	theta, _, _ := s.branchClosestWorld(face, z, direction)
	if opts.Length == 0 {
		t.Stop = FieldStopComplete
		return t, nil
	}

	stepsLeft := opts.MaxSteps
	elapsed := 0.0
	h := math.Min(opts.MaxStep, opts.Length)
	stop := ""
	for elapsed < opts.Length {
		if stepsLeft <= 0 {
			stop = FieldStopBudget
			break
		}
		h = math.Min(h, math.Min(opts.MaxStep, opts.Length-elapsed))
		if h <= 0 {
			break
		}
		stepsLeft--
		bFull, thFull, errEst, ok := s.tryStep(face, b, theta, h)
		if !ok {
			stop = FieldStopSingular
			break
		}
		if errEst > opts.Tolerance {
			h *= 0.5
			if h < 1e-15 {
				stop = FieldStopSingular
				break
			}
			continue
		}

		z0 := s.zAt(face, b)
		z1 := s.zAt(face, bFull)
		ev := s.detectEventLinear(b, z0, bFull, z1, opts.MinMagnitude)
		var bracketLo, bracketHi float64
		if ev.kind != fieldEventSingular {
			// Endpoints only sample the trial; scan it for a narrow disk. The
			// scan also brackets the first entry so refinement cannot lock onto
			// the far side of the disk.
			lo, hi, _, hasBelow, scanStop := s.scanLowField(face, b, theta, h, opts.MinMagnitude, &stepsLeft)
			if scanStop != "" {
				stop = scanStop
				break
			}
			if hasBelow {
				ev = fieldEvent{kind: fieldEventSingular, t: hi, bracketed: true}
				bracketLo, bracketHi = lo*h, hi*h
			}
		}

		if ev.kind != fieldEventNone {
			bE, thE, sE, realEvent, okE, stopE := s.refineEvent(face, b, theta, h, ev, bracketLo, bracketHi, opts, &stepsLeft)
			if !okE {
				stop = stopE
				break
			}
			if realEvent {
				if ev.kind == fieldEventSingular {
					s.appendSegment(&t, face, b, bE, sE)
					elapsed += sE
					b = bE
					stop = FieldStopSingular
					break
				}
				if ev.vertex {
					bE = fieldProjectVertex(bE)
					s.appendSegment(&t, face, b, bE, sE)
					elapsed += sE
					b = bE
					stop = FieldStopAmbiguous
					break
				}
				bE = fieldProjectEdge(bE, ev.coord)
				sE = s.polyPosition(face, bE).Sub(s.polyPosition(face, b)).Length()
				if sE <= 0 {
					sE = 0
				}
				posE := s.polyPosition(face, bE)
				g, nb, thOut, stopCross, okCross := s.continueAcross(face, bE, ev.coord, thE, posE, opts)
				s.appendSegment(&t, face, b, bE, sE)
				elapsed += sE
				b = bE
				if !okCross {
					stop = stopCross
					break
				}
				face, b, theta = g, nb, thOut
				h = math.Min(opts.MaxStep, opts.Length-elapsed)
				continue
			}
			// The detected event was spurious; accept the step.
		}

		if h < 1e-14 {
			h = 1e-14
		}
		s.appendSegment(&t, face, b, bFull, h)
		elapsed += h
		b = bFull
		theta = thFull
		if errEst > 0 {
			factor := 0.9 * math.Pow(opts.Tolerance/errEst, 0.2)
			if factor > 2 {
				factor = 2
			} else if factor < 0.5 {
				factor = 0.5
			}
			h *= factor
		}
		if h < 1e-14 {
			h = 1e-14
		}
	}
	if stop == "" {
		stop = FieldStopComplete
	}
	t.Stop = stop
	return t, nil
}

func fieldProjectEdge(b [3]float64, coord int) [3]float64 {
	out := b
	out[coord] = 0
	if out[0] < 0 {
		out[0] = 0
	}
	if out[1] < 0 {
		out[1] = 0
	}
	if out[2] < 0 {
		out[2] = 0
	}
	s := out[0] + out[1] + out[2]
	if s > 0 {
		for k := 0; k < 3; k++ {
			out[k] /= s
		}
	}
	return out
}

func fieldProjectVertex(b [3]float64) [3]float64 {
	// collapse onto the nearest corner
	best := 0
	for k := 1; k < 3; k++ {
		if b[k] > b[best] {
			best = k
		}
	}
	out := [3]float64{0, 0, 0}
	out[best] = 1
	return out
}

// detectEventLinear locates a boundary or low-field event from the trial
// endpoints and their complex field values alone.
func (s *FieldSurface) detectEventLinear(b0 [3]float64, z0 complex128, b1 [3]float64, z1 complex128, m float64) fieldEvent {
	const tieT = 1e-9
	edgeT := math.Inf(1)
	edgeCoord := -1
	edgeCount := 0
	for k := 0; k < 3; k++ {
		if b1[k] > 0 || b0[k] <= 0 {
			continue
		}
		t := b0[k] / (b0[k] - b1[k])
		if t < 0 {
			t = 0
		}
		if t > 1 {
			t = 1
		}
		if t < edgeT-tieT {
			edgeT = t
			edgeCoord = k
			edgeCount = 1
		} else if math.Abs(t-edgeT) <= tieT {
			edgeCount++
		}
	}
	singT, hasSing, tangent := lowFieldCross(z0, z1, m)
	ev := fieldEvent{kind: fieldEventNone, t: math.Inf(1), coord: -1}
	// Competing events at the same location use singularity › ambiguous ›
	// boundary priority, so a singular at or before the edge wins.
	if hasSing && singT <= edgeT+tieT {
		ev.kind = fieldEventSingular
		ev.t = singT
		ev.tangent = tangent
		return ev
	}
	if edgeCount > 0 {
		ev.kind = fieldEventEdge
		ev.t = edgeT
		ev.coord = edgeCoord
		ev.vertex = edgeCount >= 2
		return ev
	}
	if hasSing {
		ev.kind = fieldEventSingular
		ev.t = singT
		ev.tangent = tangent
	}
	return ev
}

// scanLowField walks a trial and reports whether any sample entered the low
// field disk, returning the earliest sample fraction that did.
func (s *FieldSurface) scanLowField(face int, b [3]float64, theta, h, minMag float64, stepsLeft *int) (loFrac, hiFrac float64, min float64, hasBelow bool, stop string) {
	steps := 24
	prevFrac := 0.0
	min = math.Inf(1)
	for i := 1; i <= steps; i++ {
		if *stepsLeft <= 0 {
			return 0, 0, 0, false, FieldStopBudget
		}
		*stepsLeft--
		frac := float64(i) / float64(steps)
		bT, _, ok := s.stateAt(face, b, theta, h*frac)
		if !ok {
			bT = b
		}
		mv := cmplxAbs(s.zAt(face, bT))
		if mv < min {
			min = mv
		}
		if !hasBelow && mv <= minMag {
			loFrac, hiFrac = prevFrac, frac
			hasBelow = true
		}
		prevFrac = frac
	}
	return loFrac, hiFrac, min, hasBelow, ""
}

// fieldMinSegment drops sub-nanometre numerical stubs so that crossing points
// are not duplicated in Path by round-off.
const fieldMinSegment = 1e-12

func (s *FieldSurface) appendSegment(t *FieldTrace, face int, from, to [3]float64, length float64) {
	if length <= fieldMinSegment {
		return
	}
	t.Segments = append(t.Segments, FieldSegment{Face: face, From: from, To: to, Length: length})
	t.Path = append(t.Path, s.polyPosition(face, to))
	t.Distance += length
}

const (
	fieldEventNone = iota
	fieldEventSingular
	fieldEventEdge
)

type fieldEvent struct {
	kind      int
	t         float64
	coord     int
	vertex    bool
	tangent   bool
	bracketed bool
}

// lowFieldCross returns the first parameter t in [0,1] at which the complex
// magnitude hits m, plus a flag for a tangential (grazing) touch.
func lowFieldCross(z0, z1 complex128, m float64) (float64, bool, bool) {
	dx := real(z1) - real(z0)
	dy := imag(z1) - imag(z0)
	a := dx*dx + dy*dy
	if a == 0 {
		return 0, false, false
	}
	c := real(z0)*real(z0) + imag(z0)*imag(z0) - m*m
	if c <= 0 {
		return 0, true, false
	}
	// f(t) = a t^2 + b t + c is the squared distance to the complex origin
	// along the trial; evaluate it directly at its minimum to avoid the
	// cancellation in b*b-4*a*c near a crossing.
	b := 2 * (real(z0)*dx + imag(z0)*dy)
	tmin := -b / (2 * a)
	if tmin < 0 {
		tmin = 0
	} else if tmin > 1 {
		tmin = 1
	}
	zc := z0 + complex(dx*tmin, dy*tmin)
	gmin := real(zc)*real(zc) + imag(zc)*imag(zc)
	fmin := gmin - m*m
	if fmin > 1e-12*m*m+1e-30 {
		return 0, false, false
	}
	w := math.Sqrt(-fmin / a)
	tEnter := tmin - w
	tExit := tmin + w
	tangent := tExit-tEnter <= 1e-6*(1+math.Abs(tmin))
	if tangent && (tmin < 0 || tmin > 1) {
		return 0, false, false
	}
	if tEnter < 0 {
		tEnter = 0
	}
	if tEnter > 1 {
		return 0, false, false
	}
	return tEnter, true, tangent
}

// stateAt integrates from the start of the current face segment by world
// length dist.
func (s *FieldSurface) stateAt(face int, b [3]float64, theta, dist float64) (bOut [3]float64, thetaOut float64, ok bool) {
	bOut, thetaOut, _, ok = s.tryStep(face, b, theta, dist)
	return
}

// refineEvent locates an event inside the current face segment.
func (s *FieldSurface) refineEvent(face int, b [3]float64, theta, h float64, ev fieldEvent, bracketLo, bracketHi float64, opts TraceOptions, stepsLeft *int) (bE [3]float64, thE float64, sE float64, realEvent, ok bool, stop string) {
	m := opts.MinMagnitude
	sGuess := ev.t * h
	if sGuess <= 0 {
		sGuess = h
	}
	if sGuess > h {
		sGuess = h
	}
	switch ev.kind {
	case fieldEventEdge:
		sCur := sGuess
		bE, thE = b, theta
		for iter := 0; iter < 40; iter++ {
			if *stepsLeft <= 0 {
				return bE, thE, sCur, false, false, FieldStopBudget
			}
			*stepsLeft--
			bT, thT, okT := s.stateAt(face, b, theta, sCur)
			if !okT {
				return bE, thE, sCur, false, false, FieldStopSingular
			}
			bE, thE = bT, thT
			resid := bT[ev.coord]
			if math.Abs(resid) <= 1e-14 {
				return bE, thE, sCur, true, true, ""
			}
			db, _, _, _, okRhs := s.rhs(face, bT, thT)
			if okRhs && db[ev.coord] != 0 {
				ns := sCur - resid/db[ev.coord]
				if fieldFinite(ns) && ns > 0 && ns <= h {
					if math.Abs(ns-sCur) <= 1e-15*math.Max(1, sCur) {
						return bE, thE, ns, true, true, ""
					}
					sCur = ns
					continue
				}
			}
			sCur *= 0.5
			if sCur <= 1e-15 {
				return bE, thE, sCur, true, true, ""
			}
		}
		return bE, thE, sCur, true, true, ""

	case fieldEventSingular:
		if ev.tangent {
			return s.refineTangency(face, b, theta, h, opts, stepsLeft)
		}
		if ev.bracketed {
			return s.refineBracketedSingular(face, b, theta, bracketLo, bracketHi, m, stepsLeft)
		}
		sCur := sGuess
		bE, thE = b, theta
		for iter := 0; iter < 40; iter++ {
			if *stepsLeft <= 0 {
				return bE, thE, sCur, false, false, FieldStopBudget
			}
			*stepsLeft--
			bT, thT, okT := s.stateAt(face, b, theta, sCur)
			if !okT {
				return bE, thE, sCur, false, false, FieldStopSingular
			}
			bE, thE = bT, thT
			z := s.zAt(face, bT)
			az := cmplxAbs(z)
			if az == 0 {
				return bE, thE, sCur, true, true, ""
			}
			resid := az - m
			if math.Abs(resid) <= 1e-13*math.Max(az, m) {
				return bE, thE, sCur, true, true, ""
			}
			db, _, _, _, okRhs := s.rhs(face, bT, thT)
			if okRhs {
				c := &s.faces[face].coeff
				dzds := c[0]*complex(db[0], 0) + c[1]*complex(db[1], 0) + c[2]*complex(db[2], 0)
				deriv := (real(z)*real(dzds) + imag(z)*imag(dzds)) / az
				if deriv != 0 && fieldFinite(deriv) {
					ns := sCur - resid/deriv
					if fieldFinite(ns) && ns > 0 && ns <= h {
						if math.Abs(ns-sCur) <= 1e-15*math.Max(1, sCur) {
							return bE, thE, ns, true, true, ""
						}
						sCur = ns
						continue
					}
				}
			}
			sCur *= 0.5
			if sCur <= 1e-15 {
				return bE, thE, sCur, true, true, ""
			}
		}
		return bE, thE, sCur, true, true, ""
	}
	return b, theta, 0, false, true, ""
}

// refineBracketedSingular locates the entry into the low disk between a
// healthy length lo and a below-threshold length hi by bisecting |z|-m. This
// cannot lock onto the far wall of a narrow disk.
func (s *FieldSurface) refineBracketedSingular(face int, b [3]float64, theta, lo, hi, m float64, stepsLeft *int) (bE [3]float64, thE float64, sE float64, realEvent, ok bool, stop string) {
	bLo, thLo, okLo := s.stateAt(face, b, theta, lo)
	if !okLo {
		return b, theta, 0, false, false, FieldStopSingular
	}
	if lo > hi {
		lo, hi = hi, lo
	}
	fLo := cmplxAbs(s.zAt(face, bLo)) - m
	if fLo <= 0 {
		return bLo, thLo, lo, true, true, ""
	}
	bE, thE, sE = bLo, thLo, lo
	for iter := 0; iter < 80; iter++ {
		if *stepsLeft <= 0 {
			return bE, thE, sE, false, false, FieldStopBudget
		}
		*stepsLeft--
		mid := 0.5 * (lo + hi)
		bM, thM, okM := s.stateAt(face, b, theta, mid)
		if !okM {
			return bE, thE, sE, false, false, FieldStopSingular
		}
		fMid := cmplxAbs(s.zAt(face, bM)) - m
		if math.Abs(fMid) <= 1e-14*math.Max(m, 1) || hi-lo <= 1e-14*math.Max(1, hi) {
			return bM, thM, mid, true, true, ""
		}
		if fMid > 0 {
			lo, bE, thE, sE = mid, bM, thM, mid
		} else {
			hi = mid
		}
	}
	return bE, thE, sE, true, true, ""
}

// refinedTangency locates the stationary point of |z| along the segment. If
// the minimum stays above the threshold the linear prediction was spurious.
func (s *FieldSurface) refineTangency(face int, b [3]float64, theta, h float64, opts TraceOptions, stepsLeft *int) (bE [3]float64, thE float64, sE float64, realEvent, ok bool, stop string) {
	m := opts.MinMagnitude
	// golden-section search on [0,h] for the minimum of |z|
	lo, hi := 0.0, h
	golden := (math.Sqrt(5) - 1) / 2
	x1 := hi - golden*(hi-lo)
	x2 := lo + golden*(hi-lo)
	f1, b1s, t1s, ok1 := s.tangencyValue(face, b, theta, x1, stepsLeft)
	f2, b2s, t2s, ok2 := s.tangencyValue(face, b, theta, x2, stepsLeft)
	if !ok1 || !ok2 {
		return b, theta, 0, true, false, FieldStopBudget
	}
	bestS, bestB, bestTh, bestF := x1, b1s, t1s, f1
	if f2 < bestF {
		bestS, bestB, bestTh, bestF = x2, b2s, t2s, f2
	}
	for iter := 0; iter < 60 && hi-lo > 1e-14*math.Max(1, h); iter++ {
		if *stepsLeft <= 0 {
			return bestB, bestTh, bestS, true, false, FieldStopBudget
		}
		if f1 < f2 {
			hi, x2, f2, b2s, t2s = x2, x1, f1, b1s, t1s
			x1 = hi - golden*(hi-lo)
			f1, b1s, t1s, ok1 = s.tangencyValue(face, b, theta, x1, stepsLeft)
			if !ok1 {
				return bestB, bestTh, bestS, true, false, FieldStopBudget
			}
			if f1 < bestF {
				bestS, bestB, bestTh, bestF = x1, b1s, t1s, f1
			}
		} else {
			lo, x1, f1, b1s, t1s = x1, x2, f2, b2s, t2s
			x2 = lo + golden*(hi-lo)
			f2, b2s, t2s, ok2 = s.tangencyValue(face, b, theta, x2, stepsLeft)
			if !ok2 {
				return bestB, bestTh, bestS, true, false, FieldStopBudget
			}
			if f2 < bestF {
				bestS, bestB, bestTh, bestF = x2, b2s, t2s, f2
			}
		}
	}
	if bestF > m*(1+1e-9)+1e-12 {
		return b, theta, 0, false, true, ""
	}
	return bestB, bestTh, bestS, true, true, ""
}

func (s *FieldSurface) tangencyValue(face int, b [3]float64, theta, sv float64, stepsLeft *int) (float64, [3]float64, float64, bool) {
	if *stepsLeft <= 0 {
		return 0, b, theta, false
	}
	*stepsLeft--
	bT, thT, ok := s.stateAt(face, b, theta, sv)
	if !ok {
		return 0, b, theta, false
	}
	return cmplxAbs(s.zAt(face, bT)), bT, thT, true
}
