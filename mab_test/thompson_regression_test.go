package mab_test

import (
	"math"
	"sync"
	"testing"

	"github.com/stitchfix/mab"
	"github.com/stitchfix/mab/numint"
)

// countingIntegrator wraps an Integrator and records how many times it is
// invoked. Thompson must route every arm's probability through the integrator
// supplied at construction, which is the service's unified control point for
// counting and timeouts.
type countingIntegrator struct {
	inner mab.Integrator
	mu    sync.Mutex
	calls int
}

func (c *countingIntegrator) Integrate(f func(float64) float64, a, b float64) (float64, error) {
	c.mu.Lock()
	c.calls++
	c.mu.Unlock()
	return c.inner.Integrate(f, a, b)
}

func thompsonReadmeRewards() []mab.Dist {
	return []mab.Dist{
		mab.Beta(1989, 21290),
		mab.Beta(40, 474),
		mab.Beta(64, 730),
		mab.Beta(71, 818),
		mab.Beta(52, 659),
		mab.Beta(59, 718),
	}
}

func probsSum(p []float64) float64 {
	s := 0.0
	for _, v := range p {
		s += v
	}
	return s
}

// TestThompson_LargeCountsStayFinite reproduces the production incident where
// tens-to-millions of exposures made every "probability of being best" collapse
// to zero (and the sampler then failed with "sum(weights) must be positive").
func TestThompson_LargeCountsStayFinite(t *testing.T) {
	tests := []struct {
		name    string
		rewards []mab.Dist
		// best is the index of the arm that is overwhelmingly the favorite.
		best int
	}{
		{
			name: "readme scaled x100 (millions of exposures)",
			rewards: []mab.Dist{
				mab.Beta(198900, 2129000),
				mab.Beta(4000, 47400),
				mab.Beta(6400, 73000),
				mab.Beta(7100, 81800),
				mab.Beta(5200, 65900),
				mab.Beta(5900, 71800),
			},
			best: 0,
		},
		{
			name: "ten arms at one hundred thousand exposures",
			rewards: []mab.Dist{
				mab.Beta(8200.5, 91800.5),
				mab.Beta(7100.5, 92900.5),
				mab.Beta(6400.5, 93600.5),
				mab.Beta(9300.5, 90700.5),
				mab.Beta(5200.5, 94800.5),
				mab.Beta(5900.5, 94100.5),
				mab.Beta(11200.5, 88800.5),
				mab.Beta(4800.5, 95200.5),
				mab.Beta(7700.5, 92300.5),
				mab.Beta(6600.5, 93400.5),
			},
			best: 6,
		},
		{
			name: "single arm at ten million exposures",
			rewards: []mab.Dist{
				mab.Beta(820000, 9180000),
				mab.Beta(815000, 9185000),
				mab.Beta(700000, 9300000),
				mab.Beta(930000, 9070000),
				mab.Beta(520000, 9480000),
				mab.Beta(1120000, 8880000),
				mab.Beta(20000, 980000),
				mab.Beta(59000, 941000),
			},
			best: 5,
		},
	}

	for _, tt := range tests {
		t.Run(tt.name, func(t *testing.T) {
			strat := mab.NewThompson(numint.NewQuadrature())
			probs, err := strat.ComputeProbs(tt.rewards)
			if err != nil {
				t.Fatalf("ComputeProbs returned error: %v", err)
			}
			if len(probs) != len(tt.rewards) {
				t.Fatalf("got %d probs for %d arms", len(probs), len(tt.rewards))
			}
			sum := probsSum(probs)
			if math.Abs(sum-1) > 1e-3 {
				t.Fatalf("probability sum = %.8f, want ~1 (probs=%v)", sum, probs)
			}
			for i, p := range probs {
				if math.IsNaN(p) || p < 0 || p > 1 {
					t.Fatalf("arm %d has invalid probability %v", i, p)
				}
			}
			if probs[tt.best] < 0.999 {
				t.Fatalf("expected dominant arm %d probability >= 0.999, got %v", tt.best, probs)
			}
			// The weights must be usable by the sampler (the original
			// "sum(weights) must be positive" failure).
			sampler := mab.NewSha1Sampler()
			if _, err := sampler.Sample(probs, "regression-unit"); err != nil {
				t.Fatalf("sampler rejected probabilities: %v (probs=%v)", err, probs)
			}
		})
	}
}

// TestThompson_BoundaryPriors covers the new-branch accidents: Jeffreys
// 0.5/0.5 priors, branches with zero conversions and branches that convert on
// every exposure. These used to make the integration return "failed to
// converge" or collapse to zero.
func TestThompson_BoundaryPriors(t *testing.T) {
	t.Run("Jeffreys prior fresh arm", func(t *testing.T) {
		rewards := append(thompsonReadmeRewards(), mab.Beta(0.5, 0.5))
		probs, err := mab.NewThompson(numint.NewQuadrature()).ComputeProbs(rewards)
		if err != nil {
			t.Fatalf("ComputeProbs returned error: %v", err)
		}
		if math.Abs(probsSum(probs)-1) > 1e-3 {
			t.Fatalf("sum = %v, probs=%v", probsSum(probs), probs)
		}
		// The uninformative Beta(0.5, 0.5) arm is centered at 0.5 while the
		// mature arms sit near 0.07-0.085, so it wins with probability ~0.805.
		if got, want := probs[6], 0.8049; math.Abs(got-want) > 2e-3 {
			t.Fatalf("fresh Beta(0.5,0.5) prob = %.6f, want ~%.4f (all=%v)", got, want, probs)
		}
	})

	t.Run("zero conversions new arm", func(t *testing.T) {
		rewards := append(thompsonReadmeRewards(), mab.Beta(0.5, 50000.5))
		probs, err := mab.NewThompson(numint.NewQuadrature()).ComputeProbs(rewards)
		if err != nil {
			t.Fatalf("ComputeProbs returned error: %v", err)
		}
		if math.Abs(probsSum(probs)-1) > 1e-3 {
			t.Fatalf("sum = %v", probsSum(probs))
		}
		if probs[6] > 1e-3 {
			t.Fatalf("zero-conversion arm should have ~0 probability, got %v", probs[6])
		}
	})

	t.Run("all conversions new arm", func(t *testing.T) {
		rewards := append(thompsonReadmeRewards(), mab.Beta(50000.5, 0.5))
		probs, err := mab.NewThompson(numint.NewQuadrature()).ComputeProbs(rewards)
		if err != nil {
			t.Fatalf("ComputeProbs returned error: %v", err)
		}
		if math.Abs(probsSum(probs)-1) > 1e-3 {
			t.Fatalf("sum = %v", probsSum(probs))
		}
		if probs[6] < 0.999 {
			t.Fatalf("all-conversion arm should win with probability ~1, got %v", probs[6])
		}
	})
}

// TestThompson_IntegratorControlPoint verifies that every arm's probability is
// computed through the caller-supplied integrator exactly once, and that a
// wrapper around the default quadrature returns the same probabilities.
func TestThompson_IntegratorControlPoint(t *testing.T) {
	rewards := thompsonReadmeRewards()
	wrap := &countingIntegrator{inner: numint.NewQuadrature()}
	probs, err := mab.NewThompson(wrap).ComputeProbs(rewards)
	if err != nil {
		t.Fatalf("ComputeProbs returned error: %v", err)
	}
	wrap.mu.Lock()
	calls := wrap.calls
	wrap.mu.Unlock()
	if calls != len(rewards) {
		t.Fatalf("integrator calls = %d, want %d", calls, len(rewards))
	}
	direct, err := mab.NewThompson(numint.NewQuadrature()).ComputeProbs(rewards)
	if err != nil {
		t.Fatalf("direct ComputeProbs returned error: %v", err)
	}
	for i := range probs {
		if math.Abs(probs[i]-direct[i]) > 1e-12 {
			t.Fatalf("wrapped and direct results differ at arm %d: %v vs %v", i, probs[i], direct[i])
		}
	}
}

// TestThompson_AllocationBudget pins the per-decision heap allocation budget
// from the performance requirement (the old implementation allocated ~15k
// times for the six-arm README experiment).
func TestThompson_AllocationBudget(t *testing.T) {
	rewards := thompsonReadmeRewards()
	strat := mab.NewThompson(numint.NewQuadrature())
	allocs := testing.AllocsPerRun(20, func() {
		if _, err := strat.ComputeProbs(rewards); err != nil {
			t.Fatal(err)
		}
	})
	if allocs >= 200 {
		t.Fatalf("avg allocations per decision = %.1f, want < 200", allocs)
	}
}
