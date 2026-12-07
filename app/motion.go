package app

import (
	"math"
	"sort"
	"strconv"
)

// ---------------------------------------------------------------------------
// Polynomials in the normalized parameter u in [0,1]. Coefficients are stored
// low degree first (c[i] is the coefficient of u^i).
// ---------------------------------------------------------------------------

// polyEval evaluates c(x) with Horner's rule.
func polyEval(c []float64, x float64) float64 {
	y := 0.0
	for i := len(c) - 1; i >= 0; i-- {
		y = y*x + c[i]
	}
	return y
}

func polyDeriv(c []float64) []float64 {
	if len(c) <= 1 {
		return []float64{0}
	}
	d := make([]float64, len(c)-1)
	for i := 1; i < len(c); i++ {
		d[i-1] = float64(i) * c[i]
	}
	return d
}

func polyMul(a, b []float64) []float64 {
	if len(a) == 0 || len(b) == 0 {
		return []float64{0}
	}
	out := make([]float64, len(a)+len(b)-1)
	for i, ai := range a {
		if ai == 0 {
			continue
		}
		for j, bj := range b {
			if bj != 0 {
				out[i+j] += ai * bj
			}
		}
	}
	return out
}

func polyAdd(a, b []float64) []float64 {
	n := len(a)
	if len(b) > n {
		n = len(b)
	}
	out := make([]float64, n)
	for i := range a {
		out[i] += a[i]
	}
	for i := range b {
		out[i] += b[i]
	}
	return out
}

func polySub(a, b []float64) []float64 {
	n := len(a)
	if len(b) > n {
		n = len(b)
	}
	out := make([]float64, n)
	for i := range a {
		out[i] += a[i]
	}
	for i := range b {
		out[i] -= b[i]
	}
	return out
}

func polyScale(k float64, c []float64) []float64 {
	out := make([]float64, len(c))
	for i, v := range c {
		out[i] = k * v
	}
	return out
}

func polyConst(v float64) []float64 { return []float64{v} }

func polyMaxAbs(c []float64) float64 {
	m := 0.0
	for _, v := range c {
		if a := math.Abs(v); a > m {
			m = a
		}
	}
	return m
}

// polyAbsNorm is sum |c_i|, a scale bound for |P(u)| on u in [0,1].
func polyAbsNorm(c []float64) float64 {
	s := 0.0
	for _, v := range c {
		s += math.Abs(v)
	}
	return s
}

// polyTrim removes numerically-zero leading coefficients using a RELATIVE
// tolerance against the coefficient scale, so large coefficients of short
// segments are never cut by an absolute epsilon.
func polyTrim(c []float64) []float64 {
	if len(c) == 0 {
		return []float64{0}
	}
	scale := polyMaxAbs(c)
	if scale == 0 {
		return []float64{0}
	}
	eps := 1e-13 * scale
	n := len(c)
	for n > 1 && math.Abs(c[n-1]) <= eps {
		n--
	}
	out := make([]float64, n)
	copy(out, c[:n])
	return out
}

// polyEvalBound bounds |P(x)| by sum |c_i| |x|^i.
func polyEvalBound(c []float64, x float64) float64 {
	s := 0.0
	xp := 1.0
	for _, v := range c {
		s += math.Abs(v) * xp
		xp *= math.Abs(x)
	}
	return s
}

// ---------------------------------------------------------------------------
// All-real-root isolation on [lo, hi].
//
// The recursion uses Rolle's theorem: roots of P' partition the interval into
// pieces on which P is monotone. Roots of P at partition points are multiple
// (even-multiplicity) roots and are caught as near-zero values at critical
// points; sign-changing roots inside monotone pieces are polished by bisection.
// This is algebraic isolation (derivative recursion), never a display grid.
// ---------------------------------------------------------------------------

const (
	rootZeroRelTol = 1e-11 // relative to the Horner evaluation bound
	rootDedupeU    = 1e-11
	rootBisectIter = 80
)

// AllRoots returns every distinct real root of p in [lo, hi], sorted
// ascending. Sign-changing roots are polished by bisection to float
// precision; multiple (even-multiplicity) roots sit on derivative-partition
// points and are already at a recursively isolated location.
func AllRoots(p []float64, lo, hi float64) []float64 {
	c := polyTrim(p)
	if polyMaxAbs(c) == 0 {
		return nil
	}
	raw := isolateRoots(c, lo, hi)
	sort.Float64s(raw)
	out := raw[:0]
	for _, r := range raw {
		if !finite(r) || r < lo-1e-12 || r > hi+1e-12 {
			continue
		}
		r = math.Max(lo, math.Min(hi, r))
		if len(out) == 0 || math.Abs(r-out[len(out)-1]) > rootDedupeU {
			out = append(out, r)
		}
	}
	return out
}

func isolateRoots(c []float64, lo, hi float64) []float64 {
	c = polyTrim(c)
	deg := len(c) - 1
	if deg <= 0 {
		return nil
	}
	if deg == 1 {
		r := -c[0] / c[1]
		if r >= lo-1e-12 && r <= hi+1e-12 {
			return []float64{math.Max(lo, math.Min(hi, r))}
		}
		return nil
	}
	dc := polyDeriv(c)
	crits := AllRoots(dc, lo, hi)
	bounds := make([]float64, 0, len(crits)+2)
	bounds = append(bounds, lo)
	bounds = append(bounds, crits...)
	bounds = append(bounds, hi)
	// Deduplicate partition bounds in a fresh slice (do not alias bounds).
	bs := make([]float64, 0, len(bounds))
	for _, b := range bounds {
		if len(bs) == 0 || math.Abs(b-bs[len(bs)-1]) > 1e-13 {
			bs = append(bs, b)
		}
	}

	var roots []float64
	// Multiple / tangent roots and boundary roots sit exactly on partition
	// points where P evaluates to zero (within scale-aware rounding).
	for _, b := range bs {
		if isNearZero(c, b) {
			roots = append(roots, b)
		}
	}
	// Sign-changing roots inside each monotone piece. A piece touching a
	// near-zero bound has its root at that bound and must not be bisected
	// (float noise around an even root otherwise fabricates extra roots).
	for i := 0; i+1 < len(bs); i++ {
		l, r := bs[i], bs[i+1]
		if r-l < 1e-15 {
			continue
		}
		if isNearZero(c, l) || isNearZero(c, r) {
			continue
		}
		pl, pr := polyEval(c, l), polyEval(c, r)
		if (pl < 0) != (pr < 0) {
			roots = append(roots, bisectRoot(c, l, r))
		}
	}
	return roots
}

func isNearZero(c []float64, x float64) bool {
	v := polyEval(c, x)
	bound := polyEvalBound(c, x)
	if bound <= 0 {
		return v == 0
	}
	return math.Abs(v) <= rootZeroRelTol*bound
}

func bisectRoot(c []float64, lo, hi float64) float64 {
	fl := polyEval(c, lo)
	for it := 0; it < rootBisectIter; it++ {
		mid := (lo + hi) / 2
		if mid == lo || mid == hi {
			return mid
		}
		fm := polyEval(c, mid)
		if fm == 0 {
			return mid
		}
		if (fl < 0) != (fm < 0) {
			hi = mid
		} else {
			lo = mid
			fl = fm
		}
	}
	return (lo + hi) / 2
}

// ---------------------------------------------------------------------------
// Quintic Hermite segments.
//
// S(u) is the lift as a function of the NORMALIZED u=(theta-theta0)/h.
// Endpoint value conditions are s; first-derivative conditions enter as
// h*s'(theta) and second-derivative conditions as h^2*s''(theta), so the
// real angular derivatives are S_u/h and S_uu/h^2 after rebuild.
// ---------------------------------------------------------------------------

// Quintic Hermite basis coefficients (low degree first) for the six
// endpoint conditions (s0, s0', s0”, s1, s1', s1”) expressed in u.
var hermiteBasis = [6][6]float64{
	{1, 0, 0, -10, 15, -6},       // H00: value at u=0
	{0, 1, 0, -6, 8, -3},         // H01: first derivative at u=0
	{0, 0, 0.5, -1.5, 1.5, -0.5}, // H02: second derivative at u=0
	{0, 0, 0, 10, -15, 6},        // H10: value at u=1  (= 10u^3-15u^4+6u^5)
	{0, 0, 0, -4, 7, -3},         // H11: first derivative at u=1
	{0, 0, 0, 0.5, -1, 0.5},      // H12: second derivative at u=1
}

// Segment is one adjacent-knot interval with its rebuilt polynomial.
type Segment struct {
	ID     string // id of the START knot (segmentId convention)
	Index  int
	Theta0 float64
	Theta1 float64
	H      float64

	S   []float64 // lift S(u), degree <=5
	Su  []float64 // dS/du
	Suu []float64 // d2S/du2
	Y   []float64 // y(u) = y0 + S(u)

	// Hpoly is h^2 * H(theta) where H = -s'' y - (e-s')s' (pressure-angle
	// stationary numerator); multiplication by h^2 preserves roots.
	Hpoly []float64
	// Gpoly is h^5 * G(theta) where G = 2B'D-3BD' (curvature stationary);
	// multiplication by h^5 preserves roots.
	Gpoly []float64

	hRefH float64 // reference scale for scale-aware flat detection of Hpoly
	hRefG float64 // reference scale for scale-aware flat detection of Gpoly
}

// Model is a validated project with all segments rebuilt.
type Model struct {
	Project  Project
	Y0       float64
	Segments []*Segment
}

// BuildModel validates p and reconstructs every segment polynomial from the
// knot conditions. It also locates internal negative lift using ALL roots of
// s' inside each interval (plus endpoints), rejecting drafts that are only
// non-negative at the nodes.
func BuildModel(p Project) (*Model, *FieldError) {
	if ferr := Validate(&p); ferr != nil {
		return nil, ferr
	}
	R := p.BaseRadius + p.RollerRadius
	y0 := math.Sqrt(R*R - p.Offset*p.Offset)
	m := &Model{Project: p, Y0: y0}
	n := len(p.Knots)
	for i := 0; i+1 < n; i++ {
		k0, k1 := p.Knots[i], p.Knots[i+1]
		h := k1.Theta - k0.Theta
		seg := &Segment{ID: k0.ID, Index: i, Theta0: k0.Theta, Theta1: k1.Theta, H: h}

		var c [6]float64
		addBasis := func(b [6]float64, k float64) {
			for j := 0; j < 6; j++ {
				c[j] += k * b[j]
			}
		}
		addBasis(hermiteBasis[0], k0.Lift)
		addBasis(hermiteBasis[3], k1.Lift)
		addBasis(hermiteBasis[1], h*k0.D1)
		addBasis(hermiteBasis[4], h*k1.D1)
		addBasis(hermiteBasis[2], h*h*k0.D2)
		addBasis(hermiteBasis[5], h*h*k1.D2)
		seg.S = polyTrim(c[:])
		seg.Su = polyTrim(polyDeriv(seg.S))
		seg.Suu = polyTrim(polyDeriv(seg.Su))
		seg.Y = polyAdd(seg.S, polyConst(y0))

		// Internal lift feasibility: extrema of s occur at roots of s'
		// (== roots of Su) or at the segment endpoints.
		critU := AllRoots(seg.Su, 0, 1)
		checkU := append([]float64{0, 1}, critU...)
		minS := math.Inf(1)
		minU := 0.0
		for _, u := range checkU {
			s := polyEval(seg.S, u)
			if s < minS {
				minS = s
				minU = u
			}
		}
		if minS < -negLiftTol {
			theta := k0.Theta + h*minU
			return nil, &FieldError{
				Code:      "motion.negative_lift",
				Message:   "段 " + seg.ID + " 内部出现负升程 (theta=" + formatAngle(theta) + ", lift=" + formatFloat(minS) + ")；结点非负不能保证段内可行",
				Path:      "knots",
				SegmentID: seg.ID,
				Theta:     theta,
				Value:     minS,
			}
		}

		buildStationarityPolys(seg, p.Offset, h)
		m.Segments = append(m.Segments, seg)
	}
	return m, nil
}

// buildStationarityPolys constructs the scaled H and G polynomials in u using
// TRUE theta derivatives (s' = Su/h, s” = Suu/h^2); the h powers are scaled
// out by nonzero constants so the root sets are identical.
func buildStationarityPolys(seg *Segment, e, h float64) {
	Y, Su, Suu := seg.Y, seg.Su, seg.Suu
	he := h * e
	suMinusHe := polySub(Su, polyConst(he)) // S_u - h e
	heMinusSu := polySub(polyConst(he), Su) // h e - S_u
	h2 := h * h

	// Htilde = -S_uu*Y - (h e - S_u)*S_u.
	hTerm1 := polyMul(Suu, Y)
	hTerm2 := polyMul(heMinusSu, Su)
	Ht := polyScale(-1, polyAdd(hTerm1, hTerm2))
	seg.Hpoly = polyTrim(Ht)
	seg.hRefH = polyAbsNorm(Suu)*polyAbsNorm(Y) +
		(math.Abs(he)+polyAbsNorm(Su))*polyAbsNorm(Su)

	// Dtilde = h^2 Y^2 + (S_u - h e)^2  (= h^2 |C'|^2).
	Y2 := polyMul(Y, Y)
	d1 := polyScale(h2, Y2)
	d2 := polyMul(suMinusHe, suMinusHe)
	D := polyAdd(d1, d2)

	// Btilde = Y S_uu - h^2 Y^2 - (S_u - h e)(2 S_u - h e).
	twoSuMinusHe := polySub(polyScale(2, Su), polyConst(he))
	B := polySub(polyAdd(polyMul(Y, Suu), polyScale(-h2, Y2)),
		polyMul(suMinusHe, twoSuMinusHe))

	Dp := polyDeriv(D)
	Bp := polyDeriv(B)
	Gt := polySub(polyScale(2, polyMul(Bp, D)), polyScale(3, polyMul(B, Dp)))
	seg.Gpoly = polyTrim(Gt)
	seg.hRefG = polyAbsNorm(B) + polyAbsNorm(D) // scale of B, D themselves
}

// HFlat reports whether the pressure-angle stationarity equation is
// identically zero on this segment (alpha constant).
func (seg *Segment) HFlat() bool {
	return equationFlat(seg.Hpoly, seg.hRefH)
}

// GFlat reports whether the curvature stationarity equation is identically
// zero on this segment (kappa constant).
func (seg *Segment) GFlat() bool {
	return equationFlat(seg.Gpoly, seg.hRefG)
}

func equationFlat(p []float64, ref float64) bool {
	mx := polyMaxAbs(p)
	if mx == 0 {
		return true
	}
	return mx <= 1e-10*math.Max(1, ref)
}

// SegmentAt implements the boundary rule: a knot angle belongs to the later
// segment; 2*pi belongs to the last segment.
func (m *Model) SegmentAt(theta float64) *Segment {
	ks := m.Project.Knots
	i := 0
	for i < len(ks)-2 && theta >= ks[i+1].Theta {
		i++
	}
	return m.Segments[i]
}

// UAt maps theta to normalized u inside seg, clamped to [0,1].
func (seg *Segment) UAt(theta float64) float64 {
	u := (theta - seg.Theta0) / seg.H
	if u < 0 {
		return 0
	}
	if u > 1 {
		return 1
	}
	return u
}

func formatFloat(v float64) string {
	return strconv.FormatFloat(v, 'g', 10, 64)
}

func formatAngle(v float64) string {
	return strconv.FormatFloat(v, 'g', 10, 64)
}
