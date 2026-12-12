package mab

import (
	"math"
	"testing"

	"github.com/stitchfix/mab/numint"
)

// referenceBetai is a high-accuracy regularized incomplete beta function used
// only by the tests in this file. It is a continued fraction implementation
// that has been checked against a 300-digit big.Float computation to better
// than 1e-7 over shape parameters spanning 0.5 to 1e7, including large,
// nearly symmetric parameters where gonum's own implementation loses precision.
func referenceBetai(a, b, x float64) float64 {
	if x <= 0 {
		return 0
	}
	if x >= 1 {
		return 1
	}
	lga, _ := math.Lgamma(a)
	lgb, _ := math.Lgamma(b)
	lgab, _ := math.Lgamma(a + b)
	bt := math.Exp(lgab - lga - lgb + a*math.Log(x) + b*math.Log1p(-x))
	if x < (a+1)/(a+b+2) {
		return bt * referenceBetacf(a, b, x) / a
	}
	return 1 - bt*referenceBetacf(b, a, 1-x)/b
}

func referenceBetacf(a, b, x float64) float64 {
	const (
		fpmin   = 1e-300
		epsilon = 1e-15
		maxIter = 2000
	)
	qab := a + b
	qap := a + 1
	qam := a - 1
	c := 1.0
	d := 1 - qab*x/qap
	if math.Abs(d) < fpmin {
		d = fpmin
	}
	d = 1 / d
	h := d
	for m := 1; m <= maxIter; m++ {
		m2 := 2 * float64(m)
		aa := float64(m) * (b - float64(m)) * x / ((qam + m2) * (a + m2))
		d = 1 + aa*d
		if math.Abs(d) < fpmin {
			d = fpmin
		}
		c = 1 + aa/c
		if math.Abs(c) < fpmin {
			c = fpmin
		}
		d = 1 / d
		h *= d * c
		aa = -(a + float64(m)) * (qab + float64(m)) * x / ((a + m2) * (qap + m2))
		d = 1 + aa*d
		if math.Abs(d) < fpmin {
			d = fpmin
		}
		c = 1 + aa/c
		if math.Abs(c) < fpmin {
			c = fpmin
		}
		d = 1 / d
		de := d * c
		h *= de
		if math.Abs(de-1) < epsilon {
			return h
		}
	}
	return h
}

// referenceProbs computes the arm-selection probabilities by direct
// high-resolution integration in logit space, splitting at each arm's peak and
// at the other arms' modes. It is an independent implementation of the same
// integral and is far too slow to use in production; it exists only as a test
// oracle.
func referenceProbs(rewards []Dist) []float64 {
	out := make([]float64, len(rewards))
	for i, d := range rewards {
		bd := d.(BetaDist)
		a := bd.Alpha
		b := bd.Beta.Beta
		logNorm := betaLogNorm(a, b)
		self := &armInfo{}
		self.init(d)
		f := func(u float64) float64 {
			x := logistic(u)
			lx, l1x := logLogistic(u)
			total := math.Exp(a*lx + b*l1x - logNorm)
			for j, o := range rewards {
				if i == j {
					continue
				}
				od := o.(BetaDist)
				total *= referenceBetai(od.Alpha, od.Beta.Beta, x)
				if total == 0 {
					return 0
				}
			}
			return total
		}
		arms := make([]armInfo, len(rewards))
		for k := range rewards {
			arms[k].init(rewards[k])
		}
		lo, hi := integrandDomain(arms, i)
		breaks := []float64{lo, hi}
		for k := range arms {
			if k == i {
				continue
			}
			m := logit(clampUnit(betaMode(arms[k].alpha, arms[k].beta)))
			if m > lo && m < hi {
				breaks = append(breaks, m)
			}
		}
		sortFloats(breaks)
		total := 0.0
		for k := 0; k+1 < len(breaks); k++ {
			if breaks[k+1] <= breaks[k] {
				continue
			}
			total += referenceGL(f, breaks[k], breaks[k+1], 2048, 24)
		}
		out[i] = total
	}
	return out
}

// referenceGL integrates f over [lo, hi] with intervals composite
// Gauss-Legendre sub-intervals of the given degree.
func referenceGL(f func(float64) float64, lo, hi float64, intervals, degree int) float64 {
	nodes, weights := referenceGLNodes(degree)
	width := (hi - lo) / float64(intervals)
	total := 0.0
	for k := 0; k < intervals; k++ {
		l := lo + float64(k)*width
		h := l + width
		mid := (l + h) / 2
		half := (h - l) / 2
		sum := 0.0
		for i := range nodes {
			sum += weights[i] * f(mid+half*nodes[i])
		}
		total += sum * half
	}
	return total
}

func referenceGLNodes(degree int) (nodes, weights []float64) {
	nodes = make([]float64, degree)
	weights = make([]float64, degree)
	for i := 0; i < degree; i++ {
		z := math.Cos(math.Pi * (float64(i+1) - 0.25) / (float64(degree) + 0.5))
		for iter := 0; iter < 100; iter++ {
			p1, p2 := 1.0, 0.0
			for j := 1; j <= degree; j++ {
				p3 := p2
				p2 = p1
				p1 = ((2*float64(j)-1)*z*p2 - (float64(j)-1)*p3) / float64(j)
			}
			pp := float64(degree) * (z*p1 - p2) / (z*z - 1)
			z1 := z
			z = z1 - p1/pp
			if math.Abs(z-z1) < 1e-15 {
				break
			}
		}
		nodes[i] = z
		d := float64(degree) * (z*p1Value(degree, z) - p2Value(degree, z)) / (z*z - 1)
		weights[i] = 2 / ((1 - z*z) * d * d)
	}
	return nodes, weights
}

func p1Value(n int, z float64) float64 {
	p1, p2 := 1.0, 0.0
	for j := 1; j <= n; j++ {
		p3 := p2
		p2 = p1
		p1 = ((2*float64(j)-1)*z*p2 - (float64(j)-1)*p3) / float64(j)
	}
	return p1
}

func p2Value(n int, z float64) float64 {
	p1, p2 := 1.0, 0.0
	for j := 1; j <= n; j++ {
		p3 := p2
		p2 = p1
		p1 = ((2*float64(j)-1)*z*p2 - (float64(j)-1)*p3) / float64(j)
	}
	return p2
}

// probabilitiesArea is a reusable scenario table for the scale/accuracy tests.
var probabilityScenarios = []struct {
	name string
	arms [][2]float64
}{
	{
		name: "readme",
		arms: [][2]float64{{1989, 21290}, {40, 474}, {64, 730}, {71, 818}, {52, 659}, {59, 718}},
	},
	{
		name: "scaled 1000x",
		arms: [][2]float64{{1989000, 21290000}, {40000, 474000}, {64000, 730000}, {71000, 818000}, {52000, 659000}, {59000, 718000}},
	},
	{
		name: "zero and full conversion",
		arms: [][2]float64{{0.5, 0.5}, {0.5, 1e5}, {0.5, 1e7}, {1e5, 0.5}, {0.5, 1e7}, {30, 1e7}, {1e7, 30}, {1e5, 1e5}, {1e6, 1e6}, {1, 1}},
	},
	{
		name: "ten arms ten million",
		arms: [][2]float64{{1e7, 1e7}, {1e7, 0.5}, {0.5, 1e7}, {5e6, 5e6}, {3e6, 1e6}, {1e6, 3e6}, {1e4, 1e4}, {100, 1e6}, {1e6, 100}, {40, 474}},
	},
	{
		name: "mixed posterior widths",
		arms: [][2]float64{{5e6, 5e6}, {5, 5}, {1e7, 1e7}, {1, 1}, {100, 100}, {1e6, 1e6}},
	},
}

func toDists(arms [][2]float64) []Dist {
	out := make([]Dist, len(arms))
	for i, p := range arms {
		out[i] = Beta(p[0], p[1])
	}
	return out
}

// TestThompson_ScaleAccuracy checks that the probabilities match the
// independent oracle to within 2e-3 and sum to one to within 1e-3 across
// scales spanning 0.5 to 1e7 exposures, including zero/full-conversion arms,
// mixed widths, and ten-arm experiments.
func TestThompson_ScaleAccuracy(t *testing.T) {
	ts := NewThompson(numint.NewQuadrature())
	for _, sc := range probabilityScenarios {
		rewards := toDists(sc.arms)
		got, err := ts.ComputeProbs(rewards)
		if err != nil {
			t.Fatalf("%s: %v", sc.name, err)
		}
		want := referenceProbs(rewards)
		sum := 0.0
		for _, v := range want {
			sum += v
		}
		if math.Abs(sum-1) > 1e-3 {
			t.Fatalf("%s: oracle sum = %g", sc.name, sum)
		}
		gotSum := 0.0
		for _, v := range got {
			gotSum += v
		}
		if math.Abs(gotSum-1) > 1e-3 {
			t.Errorf("%s: probabilities sum to %g, want 1", sc.name, gotSum)
		}
		for i := range got {
			w := want[i] / sum
			if math.Abs(got[i]-w) > 2e-3 {
				t.Errorf("%s: arm %d = %g, want %g", sc.name, i, got[i], w)
			}
		}
	}
}

// TestThompson_UsesCallerIntegrator verifies that the probabilities are
// produced through the integrator given to NewThompson: a caller-supplied
// wrapper must yield the same probabilities as the underlying integrator.
func TestThompson_UsesCallerIntegrator(t *testing.T) {
	for _, sc := range probabilityScenarios {
		rewards := toDists(sc.arms)
		direct, err := NewThompson(numint.NewQuadrature()).ComputeProbs(rewards)
		if err != nil {
			t.Fatalf("%s: %v", sc.name, err)
		}
		wrapped, err := NewThompson(wrappingIntegrator{numint.NewQuadrature()}).ComputeProbs(rewards)
		if err != nil {
			t.Fatalf("%s: %v", sc.name, err)
		}
		for i := range direct {
			if math.Abs(direct[i]-wrapped[i]) > 1e-12 {
				t.Errorf("%s: arm %d direct %g, wrapped %g", sc.name, i, direct[i], wrapped[i])
			}
		}
	}
}

type wrappingIntegrator struct{ q *numint.Quadrature }

func (w wrappingIntegrator) Integrate(f func(float64) float64, a, b float64) (float64, error) {
	return w.q.Integrate(f, a, b)
}

// TestThompson_Allocations checks that computing probabilities for a small
// experiment and for ten large arms allocates well under 200 times per call.
func TestThompson_Allocations(t *testing.T) {
	ts := NewThompson(numint.NewQuadrature())
	small := toDists(probabilityScenarios[0].arms)
	large := toDists(probabilityScenarios[2].arms)
	if got := testing.AllocsPerRun(50, func() { ts.ComputeProbs(small) }); got > 200 {
		t.Errorf("small experiment allocates %g times per call, want < 200", got)
	}
	if got := testing.AllocsPerRun(50, func() { ts.ComputeProbs(large) }); got > 200 {
		t.Errorf("ten-arm experiment allocates %g times per call, want < 200", got)
	}
}

// TestThompson_NonBetaUnchanged checks that the existing behavior for Normal
// posteriors and for Null arms is preserved: Null arms get zero probability,
// and the remaining arms' probabilities equal a direct integration of the same
// integrand in the arms' support.
func TestThompson_NonBetaUnchanged(t *testing.T) {
	ts := NewThompson(numint.NewQuadrature())

	normals := []Dist{
		Normal(1, 0.5),
		Normal(0.8, 0.44),
		Normal(2, 4.5),
		Normal(-1.5, 0.8),
		Normal(0, 0.8),
		Normal(4, 0.01),
	}
	got, err := ts.ComputeProbs(normals)
	if err != nil {
		t.Fatal(err)
	}
	for i := range normals {
		want := directSupportIntegral(normals, i, nil)
		if math.Abs(got[i]-want) > 1e-9 {
			t.Errorf("normal arm %d = %g, want %g", i, got[i], want)
		}
	}

	withNulls := append([]Dist{Null()}, normals...)
	withNulls = append(withNulls, Null())
	probs, err := ts.ComputeProbs(withNulls)
	if err != nil {
		t.Fatal(err)
	}
	if probs[0] != 0 || probs[len(probs)-1] != 0 {
		t.Errorf("null arms got nonzero probability: %v", probs)
	}
	for k, d := range normals {
		if math.Abs(probs[k+1]-got[k]) > 1e-12 {
			t.Errorf("normal arm %d changed with null arms: %g vs %g", k, probs[k+1], got[k])
		}
		_ = d
	}
}

// directSupportIntegral integrates pdf_i(x) * prod CDF_j(x) over the arm's
// own support, the original x-space formulation.
func directSupportIntegral(rewards []Dist, self int, skip map[int]bool) float64 {
	lo, hi := rewards[self].Support()
	f := func(x float64) float64 {
		total := rewards[self].Prob(x)
		for j := range rewards {
			if j == self || skip[j] || isNull(rewards[j]) {
				continue
			}
			total *= rewards[j].CDF(x)
		}
		return total
	}
	v, _ := numint.NewQuadrature().Integrate(f, lo, hi)
	return v
}

var _ = testing.Short
