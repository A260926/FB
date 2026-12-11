// Package numint provides rules and methods for one-dimensional numerical quadrature
package numint

import (
	"fmt"
	"math"
)

const (
	defaultMaxIter      = 12
	defaultRelTol       = 1e-5
	defaultAbsTol       = 1e-5
	defaultDegree       = 8
	defaultSubIntervals = 2
	// initialPanels is the fixed uniform grid the adaptive refinement starts
	// from. Starting with several panels keeps narrow features from hiding in
	// the unsampled edge sliver of a single coarse panel (which can make the
	// coarse-to-fine error indicator agree while both estimates are biased).
	initialPanels = 4
)

var defaultRule = GaussLegendre(defaultDegree)
var defaultSubdivider = EquallySpaced(defaultSubIntervals)
var defaultTolerance = tolerance{defaultRelTol, defaultAbsTol}

// NewQuadrature returns a pointer to new Quadrature with any Option arguments applied.
// For example:
//
//	q := NewQuadrature()
//
// Returns a Quadrature with all default settings.
// The default settings can be overridden with Option functions:
//
//	q := NewQuadrature(WithRule(GaussLegendre(4), WithMaxIter(10), WithRelTol(0.01))
func NewQuadrature(opts ...Option) *Quadrature {
	quad := Quadrature{
		rule:       defaultRule,
		subDivider: defaultSubdivider,
		maxIter:    defaultMaxIter,
		tol:        defaultTolerance,
	}
	for _, opt := range opts {
		opt(&quad)
	}
	return &quad
}

// Rule is an interface that provides Weights and sampling Points to be used during numerical quadrature.
type Rule interface {
	Weights(a float64, b float64) []float64
	Points(a float64, b float64) []float64
}

// SubDivider determines how to sub-divide intervals for each iteration of numerical quadrature.
// It takes a slice of intervals and returns the a flat slice containing all the sub-divided intervals.
// For example, using the EquallySpaced subdivider to divide the intervals [0, 1], [1, 2] into two equally-spaced intervals each:
//
//	sub := EquallySpaced(2)
//	result := sub.SubDivide([]Interval{{0, 1}, {1, 2}})
//
// Results in the sub-intervals:
//
//	[]Interval{{0, 0.5}, {0.5, 1}, {1, 1.5}, {1.5, 2}}
type SubDivider interface {
	SubDivide([]Interval) []Interval
}

type integrand func(float64) float64

// Interval represents a finite interval between A and B, where B > A.
type Interval struct {
	A float64
	B float64
}

// Quadrature contains the rule, subdivider, tolerance, and max iterations for numerical quadrature.
// These fields can all be specified using NewQuadrature with the corresponding option functions.
type Quadrature struct {
	rule       Rule
	tol        tolerance
	subDivider SubDivider
	maxIter    int
}

// Integrate computes an estimate of the integral of f from a to b.
// It uses adaptive composite quadrature: each interval is estimated with the
// configured Rule and compared against a subdivision produced by the
// SubDivider. Intervals whose estimate changes by more than the tolerance
// budget are refined recursively, so resolution is spent only where the
// integrand needs it.
// If absolute tolerance is set using WithAbsTol, only absolute tolerance is checked.
// If relative tolerance is set using WithRelTol, only relative tolerance is checked.
// If both absolute and relative tolerances are set using WithAbsAndRelTol, the
// effective target is the tighter of the two for the scale of the result.
// If the refinement depth threshold (WithMaxIter) is reached without meeting the
// tolerance, Integrate returns the best final result and an error.
func (q Quadrature) Integrate(f func(float64) float64, a float64, b float64) (float64, error) {
	if a == b {
		return 0, nil
	}
	if !q.canConverge() {
		return math.NaN(), fmt.Errorf("integral cannot converge. check tolerance")
	}

	root, err := q.estimate(f, Interval{A: a, B: b})
	if err != nil {
		return math.NaN(), err
	}

	target := q.toleranceFor(root)

	// Seed the adaptive refinement with a uniform grid of initialPanels so the
	// first estimate already resolves structure at a moderate scale.
	panelWidth := (b - a) / float64(initialPanels)
	result := 0.0
	unresolved := false
	for k := 0; k < initialPanels; k++ {
		lo := a + panelWidth*float64(k)
		hi := lo + panelWidth
		if k == initialPanels-1 {
			hi = b // absorb any floating-point drift at the right endpoint
		}
		qPanel, err := q.estimate(f, Interval{A: lo, B: hi})
		if err != nil {
			return math.NaN(), err
		}
		value, bad := q.adapt(f, lo, hi, qPanel, 0, target)
		result += value
		unresolved = unresolved || bad
	}
	if unresolved {
		return result, fmt.Errorf("failed to converge")
	}
	return result, nil
}

// toleranceFor converts the configured (absolute, relative) tolerance pair into
// a single absolute error budget for an integral of the given scale.
func (q Quadrature) toleranceFor(scale float64) float64 {
	target := q.tol.absolute
	if q.tol.relative < math.Inf(1) {
		relativeBudget := q.tol.relative * math.Max(1, math.Abs(scale))
		if relativeBudget < target {
			target = relativeBudget
		}
	}
	if !(target > 0) || math.IsNaN(target) {
		target = 1e-12
	}
	return target
}

// adapt integrates [lo, hi], where qEst is the Rule estimate already computed
// for the whole interval. It subdivides the interval, estimates the children,
// and refines panels whose coarse-to-fine change exceeds the shared tolerance
// budget. Resolution is therefore spent only where the integrand varies. The
// returned bool reports whether the refinement depth cap was reached while the
// tolerance was still unmet on some panel.
func (q Quadrature) adapt(f integrand, lo, hi, qEst float64, depth int, tol float64) (float64, bool) {
	// Fast path for the built-in equally-spaced two-way split, which is the
	// default and the hottest path: no interval slices are allocated.
	if e, ok := q.subDivider.(equallySpaced); ok && e.nSubIntervals == 2 {
		mid := (lo + hi) / 2
		qLeft, errL := q.estimate(f, Interval{A: lo, B: mid})
		qRight, errR := q.estimate(f, Interval{A: mid, B: hi})
		if errL != nil || errR != nil {
			return math.NaN(), true
		}
		fine := qLeft + qRight
		if math.Abs(qEst-fine) <= tol {
			return fine, false
		}
		if depth >= q.maxIter {
			return fine, true
		}
		left, badL := q.adapt(f, lo, mid, qLeft, depth+1, tol)
		right, badR := q.adapt(f, mid, hi, qRight, depth+1, tol)
		return left + right, badL || badR
	}

	// Generic path for custom SubDivider implementations.
	subs := q.subDivider.SubDivide([]Interval{{A: lo, B: hi}})
	if len(subs) == 0 {
		return qEst, false
	}
	childEstimates := make([]float64, len(subs))
	fine := 0.0
	for i, sub := range subs {
		qChild, err := q.estimate(f, sub)
		if err != nil {
			return math.NaN(), true
		}
		childEstimates[i] = qChild
		fine += qChild
	}
	if math.Abs(qEst-fine) <= tol {
		return fine, false
	}
	if depth >= q.maxIter {
		return fine, true
	}

	var total float64
	unresolved := false
	for i, sub := range subs {
		value, bad := q.adapt(f, sub.A, sub.B, childEstimates[i], depth+1, tol)
		total += value
		unresolved = unresolved || bad
	}
	return total, unresolved
}

// estimate applies the configured Rule to a single interval. The built-in
// Gauss-Legendre rule is evaluated directly so its node and weight slices do
// not have to be allocated on every panel.
func (q Quadrature) estimate(f integrand, interval Interval) (float64, error) {
	if g, ok := q.rule.(*GaussLegendreRule); ok && len(g.abscissae) > 0 {
		return g.evaluate(f, interval.A, interval.B), nil
	}
	return q.singleEstimate(f, interval)
}

func (q Quadrature) canConverge() bool {
	return q.tol.absolute > 0 && q.tol.relative > 0
}

func (q Quadrature) singleEstimate(f integrand, interval Interval) (float64, error) {

	x := q.rule.Points(interval.A, interval.B)
	w := q.rule.Weights(interval.A, interval.B)

	if len(x) != len(w) {
		return math.NaN(), fmt.Errorf("points and weights must be same length")
	}

	if len(x) == 0 {
		return math.NaN(), fmt.Errorf("points must not be empty")
	}

	sum := 0.0
	for i := range x {
		sum += w[i] * f(x[i])
	}

	return sum, nil
}

type tolerance struct {
	relative float64
	absolute float64
}
