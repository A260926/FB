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

// Integrator is the single numerical-integration control point used by Thompson.
// Every arm's win probability is computed by calling Integrate exactly once;
// call counting, timeouts and other governance should be implemented by wrapping
// the integrator passed to NewThompson.
type Integrator interface {
	Integrate(f func(float64) float64, a, b float64) (float64, error)
}

// quantiler is implemented by distributions that expose an inverse CDF.
// The built-in Beta and Normal distributions do; third-party Dist implementations
// may opt in by providing the same method.
type quantiler interface {
	Quantile(p float64) float64
}

// ComputeProbs returns the probability that each arm is the best arm under the
// Thompson model. For arm i the exact quantity is
//
//	P_i = integral p_i(x) * prod_{j != i} CDF_j(x) dx
//
// computed through the configured Integrator.
//
// For distributions with an inverse CDF the integration is performed in the
// rank coordinate u = CDF_i(x), i.e. x = Quantile_i(u). The arm's own density
// cancels under the change of variables (p_i(x) dx = du), so the integrand that
// reaches the integrator is the bounded, smooth product of the other arms' CDFs
// evaluated along arm i's quantiles. This stays well conditioned for very large
// posterior counts (narrow spikes), for Beta posteriors with shape parameters
// below one (endpoint singularities) and for posteriors with very different
// widths. Distributions without a Quantile fall back to the original product
// integrand over their declared Support.
//
// The returned probabilities are normalized to sum to one.
func (t *Thompson) ComputeProbs(rewards []Dist) ([]float64, error) {
	if len(rewards) == 0 {
		return []float64{}, nil
	}

	results := make([]float64, len(rewards))
	errs := make([]error, len(rewards))

	var wg sync.WaitGroup
	for i := range rewards {
		wg.Add(1)
		go func(i int) {
			defer wg.Done()
			results[i], errs[i] = t.integrateArm(rewards, i)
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

func (t *Thompson) integrateArm(rewards []Dist, arm int) (float64, error) {
	if q, ok := rewards[arm].(quantiler); ok {
		return t.integrator.Integrate(cosineRankWinIntegrand(rewards, arm, q), 0, 1)
	}

	dist := rewards[arm]
	a, b := dist.Support()
	return t.integrator.Integrate(productWinIntegrand(rewards, arm, dist), a, b)
}

// rankWinIntegrand builds g_i(u) = prod_{j != i} CDF_j(Q_i(u)), the integrand
// after the u = F_i(x) change of variables.
func rankWinIntegrand(rewards []Dist, arm int, q quantiler) func(float64) float64 {
	return func(u float64) float64 {
		x := q.Quantile(u)
		if math.IsNaN(x) {
			return 0
		}

		total := 1.0
		for j := range rewards {
			if j == arm {
				continue
			}
			total *= safeCDF(rewards[j], x)
			if total == 0 {
				return 0
			}
		}
		return total
	}
}

// cosineRankWinIntegrand applies the endpoint-clustering coordinate map
//
//	u(t) = (1 - cos(pi t)) / 2,  t in [0, 1]
//
// to the rank integrand. Uniform quadrature nodes in t are mapped closer to
// u=0 and u=1 (the endpoints where strongly separated posteriors make the
// CDF product transition into a narrow layer), so a modest fixed-order rule
// resolves extreme posteriors without deep uniform refinement. The Jacobian
// u'(t) = (pi/2) sin(pi t) is included, so the integral is unchanged.
func cosineRankWinIntegrand(rewards []Dist, arm int, q quantiler) func(float64) float64 {
	inner := rankWinIntegrand(rewards, arm, q)
	const pi = math.Pi
	return func(t float64) float64 {
		if t <= 0 || t >= 1 {
			return 0
		}
		u := 0.5 * (1 - math.Cos(pi*t))
		jacobian := 0.5 * pi * math.Sin(pi*t)
		return inner(u) * jacobian
	}
}

// productWinIntegrand is the original formulation: the arm's PDF times the
// other arms' CDFs, integrated over the distribution's support. It is used for
// Dist implementations that do not provide an inverse CDF (including Point
// and Null, whose zero-width support makes the integrator return zero).
func productWinIntegrand(rewards []Dist, arm int, dist Dist) func(float64) float64 {
	return func(x float64) float64 {
		total := dist.Prob(x)
		for j := range rewards {
			if j == arm {
				continue
			}
			total *= rewards[j].CDF(x)
		}
		return total
	}
}

// safeCDF returns a CDF value clamped to [0, 1] with NaN treated as zero so a
// misbehaving distribution cannot poison the quadrature sum.
func safeCDF(d Dist, x float64) float64 {
	c := d.CDF(x)
	switch {
	case math.IsNaN(c):
		return 0
	case c <= 0:
		return 0
	case c >= 1:
		return 1
	default:
		return c
	}
}

// normalizeProbabilities scales the raw integrals so the returned vector sums
// to one. The exact win probabilities already partition the real line; the
// normalization only removes small quadrature drift and guarantees the sampler
// receives a positive total whenever at least one arm can be selected. When
// every integral is non-positive (for example an all-Null experiment) the
// slice is left as zeros, preserving the contract that never-selectable arms
// get probability zero.
func normalizeProbabilities(probs []float64) {
	sum := 0.0
	for _, p := range probs {
		sum += p
	}
	if !(sum > 0) || math.IsInf(sum, 0) {
		for i := range probs {
			probs[i] = 0
		}
		return
	}
	inv := 1 / sum
	for i := range probs {
		probs[i] *= inv
	}
}
