package regression

import (
	"math"
	"math/rand"
	"runtime"
	"testing"
)

// capacitySample builds a deterministic sample with three raw variables and
// the two feature crosses the capacity dashboard uses (qps^2 and qps*payload).
// The observation is a fixed linear model plus a small noise term.
func capacitySample(m int) []*dataPoint {
	rng := rand.New(rand.NewSource(42))
	points := make([]*dataPoint, m)
	for i := range points {
		qps := 400 + rng.NormFloat64()*60
		payload := 400 + rng.NormFloat64()*120
		hit := 0.85 + rng.NormFloat64()*0.05
		obs := 30 + 0.012*qps + 0.02*payload - 29*hit +
			1.1e-6*qps*qps + 2e-5*qps*payload + rng.NormFloat64()*0.5
		points[i] = DataPoint(obs, []float64{qps, payload, hit})
	}
	return points
}

func fitWithCrosses(points []*dataPoint) *Regression {
	r := new(Regression)
	r.Train(points...)
	r.AddCross(PowCross(0, 2))
	r.AddCross(MultiplierCross(0, 1))
	if err := r.Run(); err != nil {
		panic(err)
	}
	return r
}

// unitScales rescales, per column, qps, payload, cache hit and the observed
// p99. The two crosses inherit the products of the raw scales.
type unitScales struct {
	qps, payload, hit, obs float64
}

func rescale(points []*dataPoint, u unitScales) []*dataPoint {
	out := make([]*dataPoint, len(points))
	for i, p := range points {
		out[i] = DataPoint(p.Observed*u.obs, []float64{
			p.Variables[0] * u.qps,
			p.Variables[1] * u.payload,
			p.Variables[2] * u.hit,
		})
	}
	return out
}

func TestUnitInvariance(t *testing.T) {
	base := fitWithCrosses(capacitySample(300))

	cases := []unitScales{
		{1, 1, 1, 1},           // identical units
		{1, 1024, 1, 1000},     // the pipeline change: bytes and microseconds
		{1000, 1, 100, 1},      // per-column changes, observations untouched
		{1e-3, 1e6, 1e9, 1e6},  // extreme mixed scales
		{7, 7, 7, 7},           // one common factor on everything
		{0.5, 3.25, 17, 0.125}, // arbitrary fractional factors
	}

	// scale each coefficient carries under the unit change: intercept is
	// unaffected, crossed features pick up the product of their inputs.
	featureScale := func(u unitScales) []float64 {
		return []float64{
			1,
			u.qps,
			u.payload,
			u.hit,
			u.qps * u.qps,
			u.qps * u.payload,
		}
	}

	for _, u := range cases {
		scaled := fitWithCrosses(rescale(capacitySample(300), u))

		if math.Abs(scaled.R2-base.R2) > 1e-10 {
			t.Errorf("R2 changed under units %+v: %.12f vs %.12f", u, scaled.R2, base.R2)
		}

		fs := featureScale(u)
		for j := 0; j < 6; j++ {
			// convert the coefficient back to the original units
			got := scaled.Coeff(j) * fs[j] / u.obs
			want := base.Coeff(j)
			tol := 1e-8 * math.Max(1, math.Abs(want))
			if math.Abs(got-want) > tol {
				t.Errorf("coefficient %d under units %+v: got %.10g want %.10g", j, u, got, want)
			}
		}

		// fitted values, converted back, must be the same
		for i, p := range capacitySample(300) {
			want, _ := base.Predict(append([]float64(nil), p.Variables...))
			got, _ := scaled.Predict([]float64{
				p.Variables[0] * u.qps,
				p.Variables[1] * u.payload,
				p.Variables[2] * u.hit,
			})
			got /= u.obs
			tol := 1e-8 * math.Max(1, math.Abs(want))
			if math.Abs(got-want) > tol {
				t.Errorf("prediction %d under units %+v: got %.10g want %.10g", i, u, got, want)
			}
		}
	}
}

func TestRedundantFeatures(t *testing.T) {
	rng := rand.New(rand.NewSource(7))
	const m = 60
	raw := make([][3]float64, m)
	obs := make([]float64, m)
	for i := range raw {
		x1 := rng.NormFloat64()
		x2 := rng.NormFloat64() * 3
		x3 := rng.NormFloat64() / 2
		raw[i] = [3]float64{x1, x2, x3}
		obs[i] = 2 - x1 + 2.5*x2 + 0.7*x3 + rng.NormFloat64()*0.1
	}

	// reference fit on the three independent variables
	ref := new(Regression)
	for i := range raw {
		ref.Train(DataPoint(obs[i], []float64{raw[i][0], raw[i][1], raw[i][2]}))
	}
	if err := ref.Run(); err != nil {
		t.Fatal(err)
	}

	// add, in order: a duplicated column (same metric in other units), a
	// total of earlier columns, a constant input and, as a feature cross,
	// the square of that constant. Every one of them is a linear combination
	// of columns before it.
	red := new(Regression)
	for i := range raw {
		x1, x2, x3 := raw[i][0], raw[i][1], raw[i][2]
		red.Train(DataPoint(obs[i], []float64{
			x1, x2, x3,
			x2 * 1000, // variable 3: duplicate of variable 1
			x1 + x2,   // variable 4: total of earlier columns
			7,         // variable 5: constant input, collinear with the intercept
		}))
	}
	red.AddCross(PowCross(5, 2)) // variable 6: square of the constant input
	if err := red.Run(); err != nil {
		t.Fatal(err)
	}

	// coeff 0 is the intercept; coefficients 4..7 map to variables 3..6.
	for _, j := range []int{4, 5, 6, 7} {
		if red.Coeff(j) != 0 {
			t.Errorf("redundant coefficient %d = %.17g, want exactly 0", j, red.Coeff(j))
		}
	}
	for j := 0; j < 4; j++ {
		tol := 1e-9 * math.Max(1, math.Abs(ref.Coeff(j)))
		if math.Abs(red.Coeff(j)-ref.Coeff(j)) > tol {
			t.Errorf("kept coefficient %d = %.10g with redundant columns, want %.10g",
				j, red.Coeff(j), ref.Coeff(j))
		}
	}
}

func TestRunMemoryBudget(t *testing.T) {
	const rows = 4000
	rng := rand.New(rand.NewSource(1))
	r := new(Regression)
	for i := 0; i < rows; i++ {
		x := float64(i)
		r.Train(DataPoint(30+0.01*x+rng.NormFloat64(), []float64{
			500 + x,
			500 + 0.5*x,
			0.9 - 0.0001*x,
		}))
	}
	r.AddCross(PowCross(0, 2))
	r.AddCross(MultiplierCross(0, 1))

	var before, after runtime.MemStats
	runtime.GC()
	runtime.ReadMemStats(&before)
	if err := r.Run(); err != nil {
		t.Fatal(err)
	}
	runtime.ReadMemStats(&after)

	alloc := after.TotalAlloc - before.TotalAlloc
	const budget = 1_300_000
	if alloc > budget {
		t.Errorf("Run allocated %d bytes, budget is %d", alloc, budget)
	}
	t.Logf("Run allocated %d bytes (budget %d)", alloc, budget)
}
