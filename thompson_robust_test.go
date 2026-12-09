package mab

import (
	"math"
	"sync"
	"testing"

	"github.com/stitchfix/mab/numint"
)

// TestThompson_RobustScenarios covers the production incidents that the
// rank-transform quadrature formulation is designed to survive: very large
// posterior counts (narrow spikes), zero-/all-conversion branches with
// Beta(0.5,0.5)-style priors (endpoint singularities), posteriors with very
// different widths mixed together, and ten-arm fields. Reference values are
// high-accuracy independent quadrature estimates; the contract is 2e-3.
func TestThompson_RobustScenarios(t *testing.T) {
	readme := []Dist{Beta(1989, 21290), Beta(40, 474), Beta(64, 730), Beta(71, 818), Beta(52, 659), Beta(59, 718)}

	tests := []struct {
		name     string
		rewards  []Dist
		expected []float64
		tol      float64
	}{
		{
			name:     "readme small traffic preserved",
			rewards:  readme,
			expected: []float64{0.2962608219, 0.1760297118, 0.2033806059, 0.1690300468, 0.0613760318, 0.0939226857},
			tol:      1e-3,
		},
		{
			name: "large counts scaled x100",
			rewards: []Dist{
				Beta(198900, 2129000), Beta(4000, 47400), Beta(6400, 73000),
				Beta(7100, 81800), Beta(5200, 65900), Beta(5900, 71800),
			},
			expected: []float64{1, 0, 0, 0, 0, 0},
			tol:      2e-3,
		},
		{
			name: "ten arms one hundred thousand exposures",
			rewards: []Dist{
				Beta(50000, 50000), Beta(90000, 10000), Beta(10000, 90000), Beta(12345, 87655), Beta(80000, 20000),
				Beta(5000, 95000), Beta(33333, 66667), Beta(70000, 30000), Beta(15000, 85000), Beta(60000, 40000),
			},
			expected: []float64{0, 1, 0, 0, 0, 0, 0, 0, 0, 0},
			tol:      2e-3,
		},
		{
			name: "five arms up to ten million exposures",
			rewards: []Dist{
				Beta(5_000_000, 5_000_000), Beta(9_000_000, 1_000_000), Beta(1_000_000, 9_000_000),
				Beta(1_234_567, 8_765_433), Beta(8_000_000, 2_000_000),
			},
			expected: []float64{0, 1, 0, 0, 0},
			tol:      2e-3,
		},
		{
			name:     "new 0.5/0.5 branch mixed with mature arms",
			rewards:  []Dist{Beta(1989, 21290), Beta(40, 474), Beta(0.5, 0.5), Beta(64, 730)},
			expected: []float64{0.0991286176, 0.0429407083, 0.8070758138, 0.0508548146},
			tol:      2e-3,
		},
		{
			name:     "two uninformative 0.5/0.5 arms",
			rewards:  []Dist{Beta(0.5, 0.5), Beta(0.5, 0.5)},
			expected: []float64{0.5, 0.5},
			tol:      2e-3,
		},
		{
			name:     "all conversion huge branch at endpoint",
			rewards:  []Dist{Beta(10_000_000.5, 0.5), Beta(1989, 21290), Beta(40, 474), Beta(64, 730)},
			expected: []float64{1, 0, 0, 0},
			tol:      2e-3,
		},
		{
			name:     "zero conversion huge branch at endpoint",
			rewards:  []Dist{Beta(0.5, 10_000_000.5), Beta(1989, 21290), Beta(40, 474), Beta(64, 730)},
			expected: []float64{0, 0.5240821455, 0.2169326829, 0.2589851716},
			tol:      2e-3,
		},
		{
			name: "widely different posterior widths",
			rewards: []Dist{
				Beta(10_000_000, 10_000_000), Beta(0.5, 0.5), Beta(2, 2), Beta(100, 100), Beta(1_000_000, 1),
			},
			expected: []float64{0, 0.0005641895, 0, 0, 0.9994358112},
			tol:      2e-3,
		},
		{
			name: "ten arm pathological mix",
			rewards: []Dist{
				Beta(0.5, 0.5), Beta(0.5, 10_000_000.5), Beta(10_000_000.5, 0.5),
				Beta(9_000_000, 1_000_000), Beta(1_000_000, 9_000_000),
				Beta(1234567, 8765433), Beta(5, 5), Beta(100, 100), Beta(40, 474), Beta(64, 730),
			},
			expected: []float64{0.0001145, 0, 0.9998855, 0, 0, 0, 0, 0, 0, 0},
			tol:      2e-3,
		},
		{
			name:     "null arms never selected",
			rewards:  []Dist{Null(), Beta(100, 50), Null(), Beta(30, 100), Beta(5, 5)},
			expected: []float64{0, 0.8485493, 0, 0, 0.1514507},
			tol:      2e-3,
		},
	}

	strat := NewThompson(numint.NewQuadrature())
	for _, tc := range tests {
		t.Run(tc.name, func(t *testing.T) {
			probs, err := strat.ComputeProbs(tc.rewards)
			if err != nil {
				t.Fatalf("ComputeProbs returned error: %v", err)
			}
			if len(probs) != len(tc.expected) {
				t.Fatalf("got %d probs, want %d", len(probs), len(tc.expected))
			}
			sum := 0.0
			for _, p := range probs {
				if math.IsNaN(p) || math.IsInf(p, 0) || p < 0 {
					t.Fatalf("invalid probability %v in %v", p, probs)
				}
				sum += p
			}
			if math.Abs(sum-1) > 1e-3 {
				t.Fatalf("probability sum %.8f outside 1e-3 of 1: %v", sum, probs)
			}
			for i, want := range tc.expected {
				if diff := math.Abs(probs[i] - want); diff > tc.tol {
					t.Errorf("arm %d: prob %.8f differs from reference %.8f by %.2e (tol %.0e); all=%v",
						i, probs[i], want, diff, tc.tol, probs)
				}
			}
		})
	}
}

// TestThompson_RobustAllocations keeps the per-decision heap allocation budget
// far below the 200-allocation target that the redesigned integration meets.
func TestThompson_RobustAllocations(t *testing.T) {
	cases := map[string][]Dist{
		"readme6": {Beta(1989, 21290), Beta(40, 474), Beta(64, 730), Beta(71, 818), Beta(52, 659), Beta(59, 718)},
		"ten_big": {
			Beta(50000, 50000), Beta(90000, 10000), Beta(10000, 90000), Beta(12345, 87655), Beta(80000, 20000),
			Beta(5000, 95000), Beta(33333, 66667), Beta(70000, 30000), Beta(15000, 85000), Beta(60000, 40000),
		},
		"mega10": {
			Beta(0.5, 0.5), Beta(0.5, 10_000_000.5), Beta(10_000_000.5, 0.5),
			Beta(9_000_000, 1_000_000), Beta(1_000_000, 9_000_000),
			Beta(1234567, 8765433), Beta(5, 5), Beta(100, 100), Beta(40, 474), Beta(64, 730),
		},
	}
	for name, rewards := range cases {
		t.Run(name, func(t *testing.T) {
			strat := NewThompson(numint.NewQuadrature())
			allocs := testing.AllocsPerRun(25, func() {
				_, _ = strat.ComputeProbs(rewards)
			})
			if allocs > 200 {
				t.Fatalf("%s: %.0f allocations per decision exceeds 200", name, allocs)
			}
			t.Logf("%s: %.0f allocs/decision", name, allocs)
		})
	}
}

// mutexCountingIntegrator is the kind of governance wrapper the service uses:
// it counts Integrate calls and delegates to the controlled integrator.
type mutexCountingIntegrator struct {
	mu    sync.Mutex
	calls int
	inner Integrator
}

func (c *mutexCountingIntegrator) Integrate(f func(float64) float64, a, b float64) (float64, error) {
	c.mu.Lock()
	c.calls++
	c.mu.Unlock()
	return c.inner.Integrate(f, a, b)
}

func (c *mutexCountingIntegrator) CallCount() int {
	c.mu.Lock()
	defer c.mu.Unlock()
	return c.calls
}

// TestThompson_IntegratorControlPoint verifies every arm's probability is
// computed through the caller-supplied integrator (one call per arm) and that
// wrapping the standard integrator does not change the results.
func TestThompson_IntegratorControlPoint(t *testing.T) {
	rewards := []Dist{
		Beta(1989, 21290), Beta(40, 474), Beta(0.5, 0.5), Beta(64, 730), Null(),
	}

	direct, err := NewThompson(numint.NewQuadrature()).ComputeProbs(rewards)
	if err != nil {
		t.Fatal(err)
	}

	ci := &mutexCountingIntegrator{inner: numint.NewQuadrature()}
	wrapped, err := NewThompson(ci).ComputeProbs(rewards)
	if err != nil {
		t.Fatal(err)
	}
	if got := ci.CallCount(); got != len(rewards) {
		t.Fatalf("integrator called %d times, want %d (one per arm)", got, len(rewards))
	}
	for i := range direct {
		if math.Abs(direct[i]-wrapped[i]) > 1e-12 {
			t.Fatalf("wrapped integrator changed probability for arm %d: direct=%v wrapped=%v", i, direct, wrapped)
		}
	}
}
