package numint

import (
	"math"
	"testing"
)

// TestFastPathEquivalence checks that the allocation-free code path used by
// Integrate returns exactly the same result as the general path for every
// Gauss-Legendre degree and equally-spaced subdivider that it supports.
func TestFastPathEquivalence(t *testing.T) {
	funcs := []func(float64) float64{
		func(x float64) float64 { return x },
		func(x float64) float64 { return x * x },
		func(x float64) float64 { return math.Exp(-x * x) },
		func(x float64) float64 { return math.Sin(3 * x) },
		func(x float64) float64 { return 1 / (1 + x*x) },
		math.Cos,
	}
	intervals := [][2]float64{{0, 1}, {-1, 1}, {0, 10}, {2, 3}, {-5, 5}}
	for _, degree := range []int{1, 2, 3, 4, 6, 8, 12} {
		for _, sub := range []int{1, 2, 3} {
			q := NewQuadrature(WithRule(GaussLegendre(degree)), WithSubDivider(EquallySpaced(sub)))
			fp, ok := q.fastPathFor()
			if !ok {
				t.Fatalf("degree %d sub %d: expected a fast path", degree, sub)
			}
			for _, f := range funcs {
				for _, iv := range intervals {
					got, err := q.integrateFast(f, iv[0], iv[1], fp)
					want, wantErr := q.iterativeComposite(f, Interval{iv[0], iv[1]})
					if (err == nil) != (wantErr == nil) {
						t.Fatalf("degree %d sub %d: error mismatch: %v vs %v", degree, sub, err, wantErr)
					}
					if err != nil && err.Error() != wantErr.Error() {
						t.Fatalf("degree %d sub %d: error text %q vs %q", degree, sub, err, wantErr)
					}
					if math.Abs(got-want) > 1e-12*(1+math.Abs(want)) {
						t.Errorf("degree %d sub %d interval %v: got %g, want %g", degree, sub, iv, got, want)
					}
				}
			}
		}
	}
}
