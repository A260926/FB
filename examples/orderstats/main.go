// Command orderstats recomputes the same latency percentiles from the same
// samples delivered in different orders and units, the way a dashboard and
// an offline job each see them.
package main

import (
	"fmt"
	"math"
	"math/rand"

	"github.com/montanaflynn/stats"
)

func main() {
	r := rand.New(rand.NewSource(20261209))
	samples := make([]float64, 40000)
	for i := range samples {
		samples[i] = math.Exp(r.NormFloat64()*1.1 + 1.5) // seconds
	}

	percents := []float64{50, 90, 95, 99, 99.9}
	fmt.Printf("%-14s", "delivery")
	for _, p := range percents {
		fmt.Printf("%14s", fmt.Sprintf("p%g", p))
	}
	fmt.Printf("%14s\n", "median")

	report := func(name string, data []float64, unit float64) []float64 {
		var row []float64
		fmt.Printf("%-14s", name)
		for _, p := range percents {
			v, _ := stats.Percentile(data, p)
			row = append(row, v/unit)
			fmt.Printf("%14.6f", v/unit)
		}
		m, _ := stats.Median(data)
		row = append(row, m/unit)
		fmt.Printf("%14.6f\n", m/unit)
		return row
	}

	var rows [][]float64
	for i := 0; i < 4; i++ {
		data := append([]float64(nil), samples...)
		r.Shuffle(len(data), func(a, b int) { data[a], data[b] = data[b], data[a] })
		rows = append(rows, report(fmt.Sprintf("shuffle-%d", i), data, 1))
	}
	ms := make([]float64, len(samples))
	for i, v := range samples {
		ms[i] = v * 1000
	}
	rows = append(rows, report("as-ms/1000", ms, 1000))

	worst := 0.0
	for c := range rows[0] {
		lo, hi := math.Inf(1), math.Inf(-1)
		for _, row := range rows {
			lo, hi = math.Min(lo, row[c]), math.Max(hi, row[c])
		}
		worst = math.Max(worst, (hi-lo)/lo)
	}
	fmt.Printf("largest relative spread across deliveries: %.3g\n", worst)

	// Gauges that sit near the top of the float64 range
	for _, n := range []int{100, 5000} {
		big := make([]float64, n)
		for i := range big {
			big[i] = 1.5e308 + 2e307*r.Float64()
		}
		m, _ := stats.Median(big)
		p, _ := stats.Percentile(big, 50)
		fmt.Printf("n=%-5d near-max values: median=%g p50=%g\n", n, m, p)
	}
}
