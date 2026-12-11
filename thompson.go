package mab

import (
	"math"
	"sync"
)

func NewThompson(integrator Integrator) *Thompson {
	return &Thompson{
		integrator: integrator,
	}
}

type Thompson struct {
	integrator Integrator
}

// Integrator computes the integral of f over [a, b]. The Thompson strategy routes
// every arm's probability through the integrator supplied at construction, so
// callers can use it as a single control point for counting, timeouts, tracing
// or swapping quadrature implementations.
type Integrator interface {
	Integrate(f func(float64) float64, a, b float64) (float64, error)
}

// quantiler is implemented by distributions that expose an inverse CDF.
// The bundled Beta and Normal distributions do. When available, Thompson uses
// the probability-integral transform described in integrateArm so that the
// integrand handed to the Integrator is a smooth, monotone product of CDFs on
// [0, 1] instead of a sharply localized density on the raw support. This keeps
// quadrature accurate for very large posterior counts and for posteriors with
// boundary singularities (e.g. Beta(0.5, 0.5)).
type quantiler interface {
	Quantile(p float64) float64
}

// zeroIntegrand is shared by Null arms so their integration does not allocate a
// closure. Its integral is exactly zero.
var zeroIntegrand = func(float64) float64 { return 0 }

func (t *Thompson) ComputeProbs(rewards []Dist) ([]float64, error) {
	n := len(rewards)
	if n == 0 {
		return []float64{}, nil
	}

	results := make([]float64, n)
	errs := make([]error, n)

	var wg sync.WaitGroup
	for i := range rewards {
		wg.Add(1)
		go func(arm int) {
			defer wg.Done()
			results[arm], errs[arm] = t.integrateArm(rewards, arm)
		}(i)
	}

	wg.Wait()

	for _, err := range errs {
		if err != nil {
			return nil, err
		}
	}

	normalizeProbabilities(results)
	return results, nil
}

// integrateArm computes P(arm is the best arm) for a single arm. The returned
// value is the integral produced by the configured Integrator; normalization
// across arms happens in ComputeProbs.
func (t *Thompson) integrateArm(rewards []Dist, arm int) (float64, error) {
	dist := rewards[arm]

	// Null is a Point distribution at negative infinity and marks an arm that
	// must never be selected. Its probability is exactly zero; it is still
	// routed through the integrator so callers' counting and timeout hooks see
	// every arm.
	if dist.Mean() == math.Inf(-1) {
		return t.integrator.Integrate(zeroIntegrand, 0, 1)
	}

	// Well-behaved interior posteriors are integrated in the original x
	// coordinate over a window covering essentially all of the arm's own mass.
	// The window keeps the sharply localized large-count density inside a
	// small interval so the quadrature resolves it immediately instead of
	// scanning the whole support.
	if lo, hi, ok := coreWindow(dist); ok {
		return t.integrateRawWindow(rewards, arm, dist, lo, hi)
	}

	// Boundary-singular posteriors (e.g. Beta(0.5, 0.5) or a branch with zero
	// / all conversions under a Jeffreys prior) are conditioned with the
	// probability-integral transform, which removes endpoint singularities and
	// localization entirely.
	if q, ok := dist.(quantiler); ok {
		return t.integrateQuantile(rewards, arm, q)
	}
	return t.integrateRawSupport(rewards, arm)
}

// coreWindow returns a conditioning interval covering the arm's high-probability
// region for the bundled Beta and Normal distributions. The window is clipped
// to the distribution's natural support and is only reported for interior
// parameters whose density has no endpoint singularity.
func coreWindow(dist Dist) (float64, float64, bool) {
	switch d := dist.(type) {
	case BetaDist:
		alpha, beta := d.Alpha, d.Beta.Beta
		// alpha <= 1 or beta <= 1 puts density at (or diverging toward) an
		// endpoint; leave those to the quantile transform.
		if alpha <= 1 || beta <= 1 {
			return 0, 0, false
		}
		mean := alpha / (alpha + beta)
		sd := math.Sqrt(alpha * beta / ((alpha + beta) * (alpha + beta) * (alpha + beta + 1)))
		const k = 10.0
		lo := math.Max(0, mean-k*sd)
		hi := math.Min(1, mean+k*sd)
		if hi-lo <= 1e-12 {
			return 0, 1, false
		}
		return lo, hi, true
	case NormalDist:
		// Preserve the distribution's declared (mean +/- 4 sigma) support,
		// which is the domain the Thompson integration has always used for
		// normals.
		a, b := d.Support()
		return a, b, true
	}
	return 0, 0, false
}

// integrateRawWindow integrates the original Thompson integrand over an
// explicit, well-conditioned interval for the arm's own density.
func (t *Thompson) integrateRawWindow(rewards []Dist, arm int, dist Dist, a, b float64) (float64, error) {
	f := func(x float64) float64 {
		total := dist.Prob(x)
		for j := range rewards {
			if j == arm {
				continue
			}
			total *= rewards[j].CDF(x)
		}
		return total
	}
	return t.integrator.Integrate(f, a, b)
}

// integrateQuantile evaluates the Thompson integral after the change of
// variables u = F_arm(x), for which dx density of arm is absorbed into du:
//
//	P(arm best) = integral_0^1 prod_{j != arm} F_j(Q_arm(u)) du.
//
// The transformed integrand is a product of monotone CDFs in [0, 1], so it is
// well conditioned for quadrature regardless of how narrow the arm's posterior
// is or whether its density diverges at a boundary.
func (t *Thompson) integrateQuantile(rewards []Dist, arm int, q quantiler) (float64, error) {
	n := len(rewards)
	f := func(u float64) float64 {
		x := q.Quantile(u)
		total := 1.0
		for j := 0; j < n; j++ {
			if j == arm {
				continue
			}
			total *= rewards[j].CDF(x)
		}
		return total
	}
	return t.integrator.Integrate(f, 0, 1)
}

// integrateRawSupport is the fallback for Dist implementations that provide
// neither a core window nor a Quantile method. It integrates the original
// formulation over the distribution's declared support.
func (t *Thompson) integrateRawSupport(rewards []Dist, arm int) (float64, error) {
	dist := rewards[arm]
	a, b := dist.Support()
	return t.integrateRawWindow(rewards, arm, dist, a, b)
}

// normalizeProbabilities rescales the independently integrated arm probabilities
// so they sum to exactly one. The exact Thompson probabilities already sum to
// one; this only removes small independent quadrature errors and guarantees the
// sampler receives a valid weight vector.
func normalizeProbabilities(probs []float64) {
	sum := 0.0
	for _, p := range probs {
		sum += p
	}
	if !(sum > 0) || math.IsNaN(sum) || math.IsInf(sum, 1) {
		return
	}
	for i := range probs {
		probs[i] /= sum
	}
}
