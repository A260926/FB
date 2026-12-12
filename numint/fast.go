package numint

import "math"

// errCannotConverge is returned when the configured tolerances make convergence
// impossible.
type stringError string

func (e stringError) Error() string { return string(e) }

var (
	errCannotConverge   = stringError("integral cannot converge. check tolerance")
	errFailedToConverge = stringError("failed to converge")
)

// fastPath holds the settings needed to evaluate the default quadrature
// configuration (a Gauss-Legendre rule with an equally-spaced subdivider)
// without allocating intermediate point/weight/interval slices.
type fastPath struct {
	abscissae    []float64
	weightCoeffs []float64
	mult         int
	maxIter      int
	relTol       float64
	absTol       float64
}

// fastPathFor reports whether q can use the allocation-free code path and, if
// so, returns its configuration. The returned slices are owned by the Rule and
// are only read.
func (q Quadrature) fastPathFor() (fastPath, bool) {
	gl, ok := q.rule.(*GaussLegendreRule)
	if !ok || gl == nil || len(gl.abscissae) == 0 || len(gl.abscissae) != len(gl.weightCoeffs) {
		return fastPath{}, false
	}
	es, ok := q.subDivider.(equallySpaced)
	if !ok || es.nSubIntervals < 1 {
		return fastPath{}, false
	}
	return fastPath{
		abscissae:    gl.abscissae,
		weightCoeffs: gl.weightCoeffs,
		mult:         es.nSubIntervals,
		maxIter:      q.maxIter,
		relTol:       q.tol.relative,
		absTol:       q.tol.absolute,
	}, true
}

// integrateFast reproduces iterativeComposite for a Gauss-Legendre rule with
// an equally-spaced subdivider, without allocating.
func (q Quadrature) integrateFast(f integrand, a, b float64, fp fastPath) (float64, error) {
	if a == b {
		return 0, nil
	}
	if !q.canConverge() {
		return math.NaN(), errCannotConverge
	}
	result := compositeFast(f, 1, a, b, fp)
	for i := 0; i < fp.maxIter; i++ {
		nSub := 1
		for j := 0; j <= i; j++ {
			nSub *= fp.mult
		}
		prev := result
		result = compositeFast(f, nSub, a, b, fp)
		if converged(result, prev, fp.relTol, fp.absTol) {
			return result, nil
		}
	}
	return result, errFailedToConverge
}

// converged mirrors Quadrature.hasConverged exactly, including its use of
// relDiff's shrinking-denominator semantics. Keeping the same predicate
// ensures the allocation-free path returns the same result as the general
// path for every configuration.
func converged(result, prev, relTol, absTol float64) bool {
	return relDiff(prev, result) <= relTol && absDiff(prev, result) <= absTol
}

func compositeFast(f integrand, nSub int, a, b float64, fp fastPath) float64 {
	width := (b - a) / float64(nSub)
	total := 0.0
	for k := 0; k < nSub; k++ {
		lo := a + float64(k)*width
		hi := lo + width
		half := (hi - lo) / 2
		mid := (hi + lo) / 2
		sum := 0.0
		for i := range fp.abscissae {
			sum += fp.weightCoeffs[i] * half * f(fp.abscissae[i]*half+mid)
		}
		total += sum
	}
	return total
}
