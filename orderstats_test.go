package stats_test

import (
	"math"
	"math/rand"
	"sort"
	"strconv"
	"testing"

	"github.com/montanaflynn/stats"
)

// orderStatsRefPercentile is the independent oracle: a full sort of a copy
// followed by the documented Hyndman & Fan type-7 linear interpolation.
func orderStatsRefPercentile(data []float64, percent float64) float64 {
	c := append([]float64(nil), data...)
	sort.Float64s(c)
	n := len(c)
	rank := (percent / 100) * float64(n-1)
	k := int(rank)
	f := rank - float64(k)
	if f == 0 || k+1 >= n || c[k+1] == c[k] {
		return c[k]
	}
	return c[k] + f*(c[k+1]-c[k])
}

func orderStatsRelErr(got, want float64) float64 {
	if want == 0 {
		if got == 0 {
			return 0
		}
		return math.Abs(got)
	}
	return math.Abs(got-want) / math.Abs(want)
}

func orderStatsFinite(v float64) bool { return !math.IsNaN(v) && !math.IsInf(v, 0) }

// orderStatsPercents are the percentiles called out by the dashboard
// scenario plus boundary and fractional values.
var orderStatsPercents = []float64{0.13, 1, 5, 10, 25, 49.9, 50, 75, 90, 95, 99, 99.9, 100}

func checkOrderStatsTolerance(t *testing.T, got, want float64, fn, dist string, n, order int, p float64) {
	t.Helper()
	if !orderStatsFinite(got) {
		t.Fatalf("%s(%s n=%d order=%d p=%g) = %v; want finite %.17g", fn, dist, n, order, p, got, want)
	}
	if e := orderStatsRelErr(got, want); e > 1e-12 {
		t.Fatalf("%s(%s n=%d order=%d p=%g) = %.17g vs sorted reference %.17g: relative error %.3g",
			fn, dist, n, order, p, got, want, e)
	}
}

// TestOrderStatsMatchSortedReference checks that Percentile and Median agree
// with the full-sort linear-interpolation definition to well within 1e-12
// relative error for every length, order and distribution under test,
// including heavily duplicated data and lengths on both sides of the
// partial-selection threshold.
func TestOrderStatsMatchSortedReference(t *testing.T) {
	rng := rand.New(rand.NewSource(5551212))

	distributions := []struct {
		name string
		gen  func(r *rand.Rand, n int) []float64
	}{
		{"uniform", func(r *rand.Rand, n int) []float64 {
			d := make([]float64, n)
			for i := range d {
				d[i] = r.Float64() * 100
			}
			return d
		}},
		{"normal", func(r *rand.Rand, n int) []float64 {
			d := make([]float64, n)
			for i := range d {
				d[i] = r.NormFloat64() * 10
			}
			return d
		}},
		{"duplicates-low", func(r *rand.Rand, n int) []float64 {
			d := make([]float64, n)
			for i := range d {
				d[i] = float64(r.Intn(5))
			}
			return d
		}},
		{"duplicates-high", func(r *rand.Rand, n int) []float64 {
			d := make([]float64, n)
			for i := range d {
				d[i] = float64(r.Intn(1000))
			}
			return d
		}},
		{"constant", func(r *rand.Rand, n int) []float64 {
			d := make([]float64, n)
			for i := range d {
				d[i] = 42.0
			}
			return d
		}},
		{"mixed-sign", func(r *rand.Rand, n int) []float64 {
			d := make([]float64, n)
			for i := range d {
				d[i] = (r.Float64() - 0.5) * 20
			}
			return d
		}},
		{"lognormal", func(r *rand.Rand, n int) []float64 {
			d := make([]float64, n)
			for i := range d {
				d[i] = math.Exp(r.NormFloat64()*1.1 + 1.5)
			}
			return d
		}},
	}

	lengths := []int{1, 2, 3, 12, 13, 14, 255, 256, 257, 258, 1000, 5000}

	for _, dist := range distributions {
		for _, n := range lengths {
			base := dist.gen(rng, n)

			// The same multiset in four arrival orders: original, reversed
			// and two independent shuffles.
			orders := [][]float64{base}
			rev := append([]float64(nil), base...)
			for i, j := 0, len(rev)-1; i < j; i, j = i+1, j-1 {
				rev[i], rev[j] = rev[j], rev[i]
			}
			orders = append(orders, rev)
			for s := 0; s < 2; s++ {
				sh := append([]float64(nil), base...)
				rng.Shuffle(len(sh), func(a, b int) { sh[a], sh[b] = sh[b], sh[a] })
				orders = append(orders, sh)
			}

			for oi, data := range orders {
				for _, p := range orderStatsPercents {
					want := orderStatsRefPercentile(base, p)
					got, err := stats.Percentile(data, p)
					if err != nil {
						t.Fatalf("%s n=%d order=%d p=%g: unexpected error %v", dist.name, n, oi, p, err)
					}
					checkOrderStatsTolerance(t, got, want, "Percentile", dist.name, n, oi, p)
				}

				wantMedian := orderStatsRefPercentile(base, 50)
				gotMedian, err := stats.Median(data)
				if err != nil {
					t.Fatalf("%s n=%d order=%d Median: unexpected error %v", dist.name, n, oi, err)
				}
				checkOrderStatsTolerance(t, gotMedian, wantMedian, "Median", dist.name, n, oi, 50)

				// Median is the p50 type-7 interpolant; the small-input
				// path evaluates the even midpoint via Mean, which can
				// differ by an ulp, so compare at the spec tolerance.
				p50, err := stats.Percentile(data, 50)
				if err != nil {
					t.Fatalf("%s n=%d order=%d: Percentile(50): %v", dist.name, n, oi, err)
				}
				if e := orderStatsRelErr(gotMedian, p50); e > 1e-12 {
					t.Fatalf("%s n=%d order=%d: Median=%v vs Percentile(50)=%v rel err %.3g",
						dist.name, n, oi, gotMedian, p50, e)
				}
			}
		}
	}
}

// TestOrderStatsShuffleScenario reproduces examples/orderstats with the same
// seed and checks that every shuffle and the unit-scaled row agree with the
// sorted reference and with each other to the required tolerance.
func TestOrderStatsShuffleScenario(t *testing.T) {
	r := rand.New(rand.NewSource(20261209))
	samples := make([]float64, 40000)
	for i := range samples {
		samples[i] = math.Exp(r.NormFloat64()*1.1 + 1.5)
	}

	percents := []float64{50, 90, 95, 99, 99.9}
	ref := make([]float64, len(percents)+1)
	for i, p := range percents {
		ref[i] = orderStatsRefPercentile(samples, p)
	}
	ref[len(percents)] = orderStatsRefPercentile(samples, 50)

	var rows [][]float64
	for i := 0; i < 4; i++ {
		data := append([]float64(nil), samples...)
		r.Shuffle(len(data), func(a, b int) { data[a], data[b] = data[b], data[a] })
		row := orderStatsRow(t, data, percents, 1)
		rows = append(rows, row)
		for c := range ref {
			if e := orderStatsRelErr(row[c], ref[c]); e > 1e-12 {
				t.Fatalf("shuffle-%d column %d: got %.17g ref %.17g rel err %.3g", i, c, row[c], ref[c], e)
			}
		}
	}

	// The millisecond row scales the same samples by 1000 and divides the
	// result back by 1000, mirroring the example's unit conversion.
	ms := make([]float64, len(samples))
	for i, v := range samples {
		ms[i] = v * 1000
	}
	msRow := orderStatsRow(t, ms, percents, 1000)
	rows = append(rows, msRow)
	for c := range ref {
		if e := orderStatsRelErr(msRow[c], ref[c]); e > 1e-12 {
			t.Fatalf("as-ms/1000 column %d: got %.17g ref %.17g rel err %.3g", c, msRow[c], ref[c], e)
		}
	}

	worst := 0.0
	for c := range rows[0] {
		lo, hi := math.Inf(1), math.Inf(-1)
		for _, row := range rows {
			lo = math.Min(lo, row[c])
			hi = math.Max(hi, row[c])
		}
		if spread := (hi - lo) / lo; spread > worst {
			worst = spread
		}
	}
	if worst > 1e-12 {
		t.Fatalf("largest relative spread across deliveries = %.3g; want <= 1e-12", worst)
	}

	// Near-float64-max gauge readings: 100 samples were already fine on the
	// old code; 5000 used to produce +Inf for the median.
	for _, n := range []int{100, 5000} {
		big := make([]float64, n)
		for i := range big {
			big[i] = 1.5e308 + 2e307*r.Float64()
		}
		m, err := stats.Median(big)
		if err != nil || !orderStatsFinite(m) {
			t.Fatalf("n=%d Median = %v, %v; want finite", n, m, err)
		}
		p, err := stats.Percentile(big, 50)
		if err != nil || !orderStatsFinite(p) {
			t.Fatalf("n=%d Percentile(50) = %v, %v; want finite", n, p, err)
		}
		want := orderStatsRefPercentile(big, 50)
		if e := orderStatsRelErr(m, want); e > 1e-12 {
			t.Fatalf("n=%d median %.17g vs ref %.17g rel err %.3g", n, m, want, e)
		}
		if e := orderStatsRelErr(m, p); e > 1e-12 {
			t.Fatalf("n=%d Median=%v vs Percentile(50)=%v rel err %.3g", n, m, p, e)
		}
	}
}

func orderStatsRow(t *testing.T, data []float64, percents []float64, unit float64) []float64 {
	t.Helper()
	row := make([]float64, 0, len(percents)+1)
	for _, p := range percents {
		v, err := stats.Percentile(data, p)
		if err != nil {
			t.Fatalf("Percentile(p=%g): %v", p, err)
		}
		row = append(row, v/unit)
	}
	m, err := stats.Median(data)
	if err != nil {
		t.Fatalf("Median: %v", err)
	}
	row = append(row, m/unit)
	return row
}

// TestOrderStatsScaleEquivarianceExtreme scales bounded datasets by positive
// factors up to 1e308 (and an exact MaxFloat64 factor on +/-1 neighbours) and
// requires f(a*x) == a*f(x) within 1e-12 with no Inf or NaN, for both all
// positive and mixed-sign data, across the partial-selection threshold.
func TestOrderStatsScaleEquivarianceExtreme(t *testing.T) {
	rng := rand.New(rand.NewSource(31337))

	baseSets := map[string][]float64{}
	for _, n := range []int{2, 3, 256, 257, 1000, 5000} {
		signed := make([]float64, n)
		positive := make([]float64, n)
		for i := range signed {
			signed[i] = rng.Float64()*2 - 1 // (-1, 1)
			positive[i] = rng.Float64()     // [0, 1)
		}
		baseSets["signed-"+strconv.Itoa(n)] = signed
		baseSets["positive-"+strconv.Itoa(n)] = positive
	}
	for _, n := range []int{256, 257, 1000, 5000} {
		dups := make([]float64, n)
		for i := range dups {
			dups[i] = []float64{-1, 0, 1}[i%3]
		}
		baseSets["dups-"+strconv.Itoa(n)] = dups
	}
	baseSets["constant-half"] = makeOrderStatsConstant(1000, 0.5)
	baseSets["constant-negative"] = makeOrderStatsConstant(1000, -0.25)

	factors := []float64{1e100, 1e200, 1e300, 1e307, 1e308}
	scalePercents := []float64{0.13, 25, 49.9, 50, 50.1, 75, 90, 99, 99.9}

	for name, base := range baseSets {
		for _, a := range factors {
			for _, p := range scalePercents {
				r0, err := stats.Percentile(base, p)
				if err != nil {
					t.Fatalf("%s a=%g p=%g base Percentile: %v", name, a, p, err)
				}
				scaled := orderStatsScale(base, a)
				got, err := stats.Percentile(scaled, p)
				if err != nil {
					t.Fatalf("%s a=%g p=%g scaled Percentile: %v", name, a, p, err)
				}
				if !orderStatsFinite(got) {
					t.Fatalf("%s a=%g p=%g: scaled result %v is not finite", name, a, p, got)
				}
				want := r0 * a
				if !orderStatsFinite(want) {
					t.Fatalf("%s a=%g p=%g: reference scale product %v not finite (test setup too extreme)", name, a, p, want)
				}
				if e := orderStatsRelErr(got, want); e > 1e-12 {
					t.Fatalf("%s a=%g p=%g: got %.17g want a*base=%.17g (base %.17g) rel err %.3g",
						name, a, p, got, want, r0, e)
				}

				m0, err := stats.Median(base)
				if err != nil {
					t.Fatalf("%s a=%g Median base: %v", name, a, err)
				}
				mGot, err := stats.Median(scaled)
				if err != nil || !orderStatsFinite(mGot) {
					t.Fatalf("%s a=%g Median scaled = %v, %v", name, a, mGot, err)
				}
				if e := orderStatsRelErr(mGot, m0*a); e > 1e-12 {
					t.Fatalf("%s a=%g Median: got %.17g want %.17g rel err %.3g", name, a, mGot, m0*a, e)
				}
			}
		}
	}

	// The exact overflow-boundary shape through the select path: 256
	// values split 128 x -1 / 128 x +1, scaled by MaxFloat64. The p50
	// neighbours are opposite-sign maxima whose difference overflows; the
	// result must stay finite and equal a times the unscaled interpolation.
	paired := make([]float64, 256)
	for i := 0; i < 128; i++ {
		paired[i] = -1
		paired[i+128] = 1
	}
	for _, p := range []float64{49.9, 50, 50.1} {
		r0, _ := stats.Percentile(paired, p)
		scaled := orderStatsScale(paired, math.MaxFloat64)
		got, err := stats.Percentile(scaled, p)
		if err != nil || !orderStatsFinite(got) {
			t.Fatalf("paired Max scale p=%g: got %v err %v", p, got, err)
		}
		want := r0 * math.MaxFloat64
		if e := orderStatsRelErr(got, want); e > 1e-12 {
			t.Fatalf("paired Max scale p=%g: got %.17g want %.17g rel err %.3g", p, got, want, e)
		}
	}
	med, err := stats.Median(orderStatsScale(paired, math.MaxFloat64))
	if err != nil || med != 0 {
		t.Fatalf("paired Max scale Median = %v, %v; want 0", med, err)
	}

	// Symmetric +/-Max data at n=5000 exercises the same overflow in the
	// median fast path with many duplicates.
	extreme := make([]float64, 5000)
	for i := range extreme {
		if i%2 == 0 {
			extreme[i] = -math.MaxFloat64
		} else {
			extreme[i] = math.MaxFloat64
		}
	}
	for _, p := range []float64{50} {
		got, err := stats.Percentile(extreme, p)
		if err != nil || !orderStatsFinite(got) || got != 0 {
			t.Fatalf("extreme symmetric p=%g: got %v err %v; want 0", p, got, err)
		}
	}
	if m, err := stats.Median(extreme); err != nil || m != 0 {
		t.Fatalf("extreme symmetric Median = %v, %v; want 0", m, err)
	}
}

// TestOrderStatsLargeInputNotMutated verifies the public slices are not
// modified by the large-input fast paths.
func TestOrderStatsLargeInputNotMutated(t *testing.T) {
	rng := rand.New(rand.NewSource(8675309))
	for _, n := range []int{256, 1000, 5000} {
		data := make([]float64, n)
		for i := range data {
			data[i] = rng.NormFloat64()
		}
		want := append([]float64(nil), data...)
		for _, p := range orderStatsPercents {
			if _, err := stats.Percentile(data, p); err != nil {
				t.Fatalf("n=%d p=%g: %v", n, p, err)
			}
		}
		if _, err := stats.Median(data); err != nil {
			t.Fatalf("n=%d Median: %v", n, err)
		}
		for i := range data {
			if data[i] != want[i] {
				t.Fatalf("n=%d: Percentile/Median mutated input at index %d", n, i)
			}
		}
	}
}

func makeOrderStatsConstant(n int, c float64) []float64 {
	d := make([]float64, n)
	for i := range d {
		d[i] = c
	}
	return d
}

func orderStatsScale(d []float64, a float64) []float64 {
	out := make([]float64, len(d))
	for i, v := range d {
		out[i] = v * a
	}
	return out
}

// BenchmarkOrderStatsRound200k runs the dashboard's five queries back to
// back on 200k samples: p50, p90, p99, p99.9 and the median.
func BenchmarkOrderStatsRound200k(b *testing.B) {
	r := rand.New(rand.NewSource(20261209))
	data := make([]float64, 200000)
	for i := range data {
		data[i] = math.Exp(r.NormFloat64()*1.1 + 1.5)
	}
	b.ResetTimer()
	for i := 0; i < b.N; i++ {
		_, _ = stats.Percentile(data, 50)
		_, _ = stats.Percentile(data, 90)
		_, _ = stats.Percentile(data, 99)
		_, _ = stats.Percentile(data, 99.9)
		_, _ = stats.Median(data)
	}
}
