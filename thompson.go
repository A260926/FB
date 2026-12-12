package mab

import (
	"math"
)

// NewThompson returns a new Thompson strategy that uses integrator to compute
// the arm-selection probabilities.
func NewThompson(integrator Integrator) *Thompson {
	return &Thompson{
		integrator: integrator,
	}
}

// Thompson computes arm-selection probabilities using the exact integral
//
//	P(arm i) = ∫ pdf_i(x) ∏_{j≠i} CDF_j(x) dx
//
// and the Integrator supplied to NewThompson. Distributions returned by
// Null() receive zero probability and are ignored when computing the
// probabilities of the remaining arms.
type Thompson struct {
	integrator Integrator
}

// Integrator computes the definite integral of f over [a, b].
type Integrator interface {
	Integrate(f func(float64) float64, a, b float64) (float64, error)
}

// ComputeProbs computes the probability that each arm is the optimal choice.
func (t *Thompson) ComputeProbs(rewards []Dist) ([]float64, error) {
	if len(rewards) == 0 {
		return []float64{}, nil
	}

	probs := make([]float64, len(rewards))

	active := make([]int, 0, len(rewards))
	for i := range rewards {
		if !isNull(rewards[i]) {
			active = append(active, i)
		}
	}
	switch len(active) {
	case 0:
		return probs, nil
	case 1:
		probs[active[0]] = 1
		return probs, nil
	}

	arms := make([]armInfo, len(active))
	for k, i := range active {
		arms[k].init(rewards[i])
	}

	for k, i := range active {
		p, err := t.integrateArm(arms, k)
		if err != nil {
			return nil, err
		}
		probs[i] = p
	}

	// The per-arm integrals already sum to one up to quadrature error; no
	// renormalization is applied so results for non-Beta arms match the direct
	// integrals exactly.
	return probs, nil
}

// isNull reports whether d is the Null() point distribution, i.e. a point mass
// at negative infinity.
func isNull(d Dist) bool {
	p, ok := d.(PointDist)
	return ok && math.IsInf(p.Mu, -1)
}

// uRange is a closed interval in logit space.
type uRange struct{ lo, hi float64 }

// armInfo caches the per-arm data needed by the integrands.
type armInfo struct {
	dist   Dist
	isBeta bool
	alpha  float64
	beta   float64
	mean   float64
}

func (a *armInfo) init(d Dist) {
	a.dist = d
	if b, ok := d.(BetaDist); ok {
		a.isBeta = true
		a.alpha = b.Alpha
		a.beta = b.Beta.Beta
	}
	a.mean = d.Mean()
}

func (a *armInfo) cdf(x float64) float64 {
	if a.isBeta {
		return betaCDF(a.alpha, a.beta, x)
	}
	return a.dist.CDF(x)
}

// integrateArm computes the selection probability of the k-th active arm.
//
// The integral is taken over the real line in the logit coordinate
// u = logit(x), where dx = x(1-x) du, so that
//
//	P_i = ∫ pdf_i(x) x(1-x) ∏_{j≠i} CDF_j(x) du.
//
// Logit space keeps the peak of every posterior inside its own integration
// interval regardless of how narrow or how far from 0.5 it is, and the
// transformed density has bounded width, so the same quadrature rule works
// for both narrow and wide posteriors.
func (t *Thompson) integrateArm(arms []armInfo, self int) (float64, error) {
	arm := &arms[self]
	if arm.isBeta {
		return t.integrateBeta(arms, self)
	}
	return t.integrateArbitrary(arms, self)
}

// integrateBeta integrates a Beta arm in logit space. The interval produced by
// integrandDomain contains the arm's peak. It is split at the integrand's own
// peak and at the mode and moments of every other arm, so that each piece is
// monotone and resolved on its own scale. That matters when posteriors of very
// different widths are mixed: a single composite rule cannot resolve a narrow
// competitor's transition while also covering a wide arm's tail. Each piece is
// integrated with the caller-supplied integrator, and the pieces are summed.
// The split also keeps every sub-integral well-scaled for the integrator's
// relative convergence test, avoiding spurious "failed to converge" errors on
// negligible tail contributions.
func (t *Thompson) integrateBeta(arms []armInfo, self int) (float64, error) {
	lo, hi := integrandDomain(arms, self)
	if hi <= lo {
		return 0, nil
	}
	integrand := t.betaIntegrand(arms, self)

	// When the other posteriors have comparable widths, a single composite
	// rule resolves the whole integrand and one integrator call is enough.
	// Only when widths differ greatly does a single rule struggle to resolve
	// a narrow competitor's transition and a wide arm's tail at once; in that
	// case the interval is split at each competitor's mode and moments.
	if !widthsDiffer(arms, self) {
		return t.integrator.Integrate(integrand, lo, hi)
	}

	breaks := []float64{lo, hi}
	add := func(u float64) {
		if math.IsNaN(u) || math.IsInf(u, 0) {
			return
		}
		if u > lo && u < hi {
			breaks = append(breaks, u)
		}
	}
	// Split at the integrand's own peak so each piece is monotone.
	add(integrandPeak(arms, self))
	for j := range arms {
		if j == self {
			continue
		}
		center, sigma := armLocation(&arms[j])
		add(logit(clampUnit(center)))
		for _, z := range []float64{-6, -3, 3, 6} {
			add(logit(clampUnit(center + z*sigma)))
		}
	}
	sortFloats(breaks)

	total := 0.0
	for k := 0; k+1 < len(breaks); k++ {
		a, b := breaks[k], breaks[k+1]
		if b <= a {
			continue
		}
		p, err := t.integrator.Integrate(integrand, a, b)
		if err != nil {
			if p == 0 || math.Abs(p) <= 1e-14*math.Abs(total) {
				continue
			}
			return 0, err
		}
		total += p
	}
	return total, nil
}

// widthsDiffer reports whether the self arm's posterior width differs from any
// other active arm by more than an order of magnitude.
func widthsDiffer(arms []armInfo, self int) bool {
	selfSigma := armSigma(&arms[self])
	for j := range arms {
		if j == self {
			continue
		}
		other := armSigma(&arms[j])
		if other <= 0 || selfSigma <= 0 {
			continue
		}
		ratio := other / selfSigma
		if ratio > 10 || ratio < 0.1 {
			return true
		}
	}
	return false
}

// armSigma returns the standard deviation of the arm's distribution.
func armSigma(a *armInfo) float64 {
	_, sigma := armLocation(a)
	return sigma
}

// armLocation returns the center and standard deviation of the arm's
// distribution in x space. For Beta arms the center is the mode; for other
// distributions it is the mean.
func armLocation(a *armInfo) (center, sigma float64) {
	if a.isBeta {
		_, s, _, _ := betaMoments(a.alpha, a.beta)
		return betaMode(a.alpha, a.beta), s
	}
	lo, hi := a.dist.Support()
	return a.dist.Mean(), (hi - lo) / 8
}

// clampUnit keeps x strictly inside (0, 1).
func clampUnit(x float64) float64 {
	const eps = 1e-300
	if x <= 0 {
		return eps
	}
	if x >= 1 {
		return 1 - math.Nextafter(1, 0)
	}
	return x
}

// sortFloats sorts a small slice of float64 in ascending order.
func sortFloats(v []float64) {
	for i := 1; i < len(v); i++ {
		for j := i; j > 0 && v[j] < v[j-1]; j-- {
			v[j], v[j-1] = v[j-1], v[j]
		}
	}
}

// betaMode returns the mode of Beta(a, b).
func betaMode(a, b float64) float64 {
	switch {
	case a > 1 && b > 1:
		return (a - 1) / (a + b - 2)
	case a <= 1 && b > 1:
		return 0
	case a > 1 && b <= 1:
		return 1
	default:
		return 0.5
	}
}

// integrandDomain returns the logit-space interval over which the integrand of
// the self arm is numerically non-negligible: from its peak out to the points
// where it has fallen logitTrim nats. It exploits log-concavity of the whole
// integrand, whose peak combines the arm's own density and the step-like CDFs
// of the other arms.
func integrandDomain(arms []armInfo, self int) (float64, float64) {
	peak := integrandPeak(arms, self)
	peakLog := logIntegrand(arms, self, peak)
	scale := domainScale(arms, self)
	lo := findLogIntegrandBound(arms, self, peak, peakLog, scale, -1)
	hi := findLogIntegrandBound(arms, self, peak, peakLog, scale, +1)
	return lo, hi
}

// logIntegrand returns log of the logit-space integrand for the self arm.
func logIntegrand(arms []armInfo, self int, u float64) float64 {
	if u <= logitMin || u >= logitMax {
		return math.Inf(-1)
	}
	x := logistic(u)
	lx, l1x := logLogistic(u)
	a := arms[self].alpha
	b := arms[self].beta
	logDensity := a*lx + b*l1x - betaLogNorm(a, b)
	for j := range arms {
		if j == self {
			continue
		}
		c := arms[j].cdf(x)
		if c <= 0 {
			// Underflowed CDF. Treat as a very small but finite factor so the
			// peak search and trimming remain well-defined.
			logDensity += -700
			continue
		}
		logDensity += math.Log(c)
	}
	return logDensity
}

// integrandPeak finds the location of the integrand's maximum by golden-section
// search. Log-concavity guarantees a unique maximum.
func integrandPeak(arms []armInfo, self int) float64 {
	// Seed the search around the arm's own mode, in logit space. The bracket
	// is the arm's own 8-sigma logit range while the integrand is log-concave
	// (which it always is here), so the peak is guaranteed to be inside.
	inner := integrandDomainEstimate(arms, self)
	const phi = 1.6180339887498948482
	for i := 0; i < 120; i++ {
		m1 := inner.hi - (inner.hi-inner.lo)/phi
		m2 := inner.lo + (inner.hi-inner.lo)/phi
		f1 := logIntegrand(arms, self, m1)
		f2 := logIntegrand(arms, self, m2)
		if f1 < f2 {
			inner.lo = m1
		} else {
			inner.hi = m2
		}
	}
	return (inner.lo + inner.hi) / 2
}

// integrandDomainEstimate returns a logit-space interval around the arm's own
// mode that contains the bulk of its density. The full integrand is
// log-concave and never larger than this density (every CDF factor is at most
// one), so its peak lies inside this interval.
func integrandDomainEstimate(arms []armInfo, self int) uRange {
	a := arms[self].alpha
	b := arms[self].beta
	mode := betaMode(a, b)
	if mode <= 0 {
		mode = 1e-12
	}
	if mode >= 1 {
		mode = 1 - 1e-12
	}
	center := logit(mode)
	// Start from a guaranteed-wide bracket around the mode, then narrow towards
	// the moment-based range. Heavy-tailed Beta densities (small shape
	// parameters) can have their mode far in the tail, so the moment range
	// alone is not a reliable starting point for the peak search.
	lo, hi := center-40, center+40
	_, sigma, _, _ := betaMoments(a, b)
	mu := a / (a + b)
	for _, z := range []float64{-8, 8} {
		v := mu + z*sigma
		if v <= 0 {
			v = 1e-12
		}
		if v >= 1 {
			v = 1 - 1e-12
		}
		u := logit(v)
		if u < lo {
			lo = u
		}
		if u > hi {
			hi = u
		}
	}
	if lo > center {
		lo = center
	}
	if hi < center {
		hi = center
	}
	return uRange{lo: lo, hi: hi}
}

// domainScale returns an initial step size for the outward walk from the peak.
func domainScale(arms []armInfo, self int) float64 {
	_, sigma, _, _ := betaMoments(arms[self].alpha, arms[self].beta)
	// sigma is in x space; convert roughly to logit-space step size.
	mu := arms[self].mean
	if mu <= 0 || mu >= 1 {
		return 1
	}
	step := sigma / (mu * (1 - mu))
	if step < 1e-6 {
		step = 1e-6
	}
	return step
}

// findLogIntegrandBound walks from peak in direction dir until the log
// integrand drops more than logitTrim below peakLog, then bisects back to the
// crossing.
func findLogIntegrandBound(arms []armInfo, self int, peak, peakLog, step, dir float64) float64 {
	good := peak
	for i := 0; i < 300; i++ {
		next := good + dir*step
		if next < logitMin {
			next = logitMin
		}
		if next > logitMax {
			next = logitMax
		}
		if next == good {
			return good
		}
		if logIntegrand(arms, self, next) < peakLog-logitTrim {
			bad := next
			g := good
			for j := 0; j < 80; j++ {
				mid := (g + bad) / 2
				if mid == g || mid == bad {
					break
				}
				if logIntegrand(arms, self, mid) >= peakLog-logitTrim {
					g = mid
				} else {
					bad = mid
				}
			}
			return g
		}
		good = next
		step *= 1.5
	}
	return good
}

// logitTrim is how far below the transformed density's peak the integration
// interval is cut off, measured in nats. The integrand is bounded by the
// transformed density, so this bounds the omitted mass by e^-logitTrim.
const logitTrim = 36.0

// logitMin/logitMax clamp the logit coordinate so that x stays representable.
const (
	logitMin = -745.0
	logitMax = 36.7
)

// logLogistic returns log(x) and log(1-x) for x = logistic(u).
func logLogistic(u float64) (float64, float64) {
	if u >= 0 {
		e := math.Exp(-u)
		return -math.Log1p(e), -u - math.Log1p(e)
	}
	e := math.Exp(u)
	return u - math.Log1p(e), -math.Log1p(e)
}

func logit(x float64) float64 {
	return math.Log(x) - math.Log1p(-x)
}

func logistic(u float64) float64 {
	if u >= 0 {
		return 1 / (1 + math.Exp(-u))
	}
	e := math.Exp(u)
	return e / (1 + e)
}

// betaIntegrand returns the logit-space integrand for the self arm:
// pdf_i(x) x(1-x) ∏_{j≠i} CDF_j(x).
func (t *Thompson) betaIntegrand(arms []armInfo, self int) func(float64) float64 {
	a := arms[self].alpha
	b := arms[self].beta
	logNorm := betaLogNorm(a, b)
	others := make([]*armInfo, 0, len(arms)-1)
	for j := range arms {
		if j != self {
			others = append(others, &arms[j])
		}
	}
	return func(u float64) float64 {
		x := logistic(u)
		// pdf(x) * x(1-x) in log space: (a-1)ln x + (b-1)ln(1-x) - lnB + ln x + ln(1-x)
		var lx, l1x float64
		if u >= 0 {
			e := math.Exp(-u)
			l1x = -u - math.Log1p(e)
			lx = -math.Log1p(e)
		} else {
			e := math.Exp(u)
			lx = u - math.Log1p(e)
			l1x = -math.Log1p(e)
		}
		logDensity := a*lx + b*l1x - logNorm
		total := math.Exp(logDensity)
		for _, o := range others {
			c := o.cdf(x)
			if c <= 0 {
				return 0
			}
			total *= c
			if total == 0 {
				return 0
			}
		}
		return total
	}
}

// integrateArbitrary handles distributions other than Beta, for which the
// Thompson integrand is evaluated in x-space over the arm's Support, exactly
// as before. Normal posteriors have finite support, and the support already
// bounds where their density is non-zero, so this path preserves the existing
// results.
func (t *Thompson) integrateArbitrary(arms []armInfo, self int) (float64, error) {
	a, b := arms[self].dist.Support()
	if a == b {
		return 0, nil
	}
	e := &otherIntegrand{arms: arms, self: self}
	return t.integrator.Integrate(e.eval, a, b)
}

// otherIntegrand is the Thompson integrand for arbitrary distributions:
// pdf_i(x) ∏_{j≠i} CDF_j(x), integrated over the arm's support.
type otherIntegrand struct {
	arms []armInfo
	self int
}

func (e *otherIntegrand) eval(x float64) float64 {
	total := e.arms[e.self].dist.Prob(x)
	if total == 0 {
		return 0
	}
	for j := range e.arms {
		if j == e.self {
			continue
		}
		c := e.arms[j].cdf(x)
		if c <= 0 {
			return 0
		}
		total *= c
	}
	return total
}
