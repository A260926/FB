// Command fitcheck fits the capacity model used by the latency dashboard on the
// sample in testdata/capacity.csv twice: once with the columns as recorded
// (p99 in ms, payload in KiB, cache hit as a ratio) and once after the metrics
// pipeline's unit change (p99 in µs, payload in bytes).
// It converts the second model back to the recorded units and prints both side
// by side, together with the memory Run allocated.
package main

import (
	"encoding/csv"
	"fmt"
	"log"
	"math"
	"os"
	"path/filepath"
	"runtime"
	"strconv"

	"github.com/sajari/regression"
)

type row struct{ qps, kib, hit, p99 float64 }

func load(path string) []row {
	f, err := os.Open(path)
	if err != nil {
		log.Fatal(err)
	}
	defer f.Close()
	recs, err := csv.NewReader(f).ReadAll()
	if err != nil {
		log.Fatal(err)
	}
	rows := make([]row, 0, len(recs))
	for _, rec := range recs[1:] {
		var v [4]float64
		for i := range v {
			v[i], err = strconv.ParseFloat(rec[i], 64)
			if err != nil {
				log.Fatal(err)
			}
		}
		rows = append(rows, row{v[0], v[1], v[2], v[3]})
	}
	return rows
}

// unit factors applied to qps, payload, cache hit and p99.
type units struct {
	name               string
	qps, kib, hit, p99 float64
}

func fit(rows []row, u units) (*regression.Regression, uint64) {
	r := new(regression.Regression)
	r.SetObserved("p99")
	r.SetVar(0, "qps")
	r.SetVar(1, "payload")
	r.SetVar(2, "cache_hit")
	for _, x := range rows {
		r.Train(regression.DataPoint(x.p99*u.p99, []float64{x.qps * u.qps, x.kib * u.kib, x.hit * u.hit}))
	}
	r.AddCross(regression.PowCross(0, 2))
	r.AddCross(regression.MultiplierCross(0, 1))

	var before, after runtime.MemStats
	runtime.GC()
	runtime.ReadMemStats(&before)
	if err := r.Run(); err != nil {
		log.Fatal(err)
	}
	runtime.ReadMemStats(&after)
	return r, after.TotalAlloc - before.TotalAlloc
}

func main() {
	dir := "testdata"
	if _, err := os.Stat(dir); err != nil {
		dir = filepath.Join("cmd", "fitcheck", "testdata")
	}
	rows := load(filepath.Join(dir, "capacity.csv"))

	recorded := units{"recorded (ms, KiB, ratio)", 1, 1, 1, 1}
	pipeline := units{"pipeline (µs, bytes, ratio)", 1, 1024, 1, 1000}

	ra, allocA := fit(rows, recorded)
	rb, allocB := fit(rows, pipeline)

	// scale that maps a coefficient of model b back to recorded units
	back := []float64{
		1 / pipeline.p99,
		pipeline.qps / pipeline.p99,
		pipeline.kib / pipeline.p99,
		pipeline.hit / pipeline.p99,
		pipeline.qps * pipeline.qps / pipeline.p99,
		pipeline.qps * pipeline.kib / pipeline.p99,
	}
	names := []string{"intercept", "qps", "payload", "cache_hit", "qps^2", "qps*payload"}

	fmt.Printf("rows: %d\n\n", len(rows))
	fmt.Printf("%-12s %16s %16s\n", "coefficient", "recorded", "pipeline->rec")
	for i, name := range names {
		fmt.Printf("%-12s %16.6g %16.6g\n", name, ra.Coeff(i), rb.Coeff(i)*back[i])
	}
	fmt.Printf("\nR2           %16.6f %16.6f\n", ra.R2, rb.R2)

	worst := 0.0
	for _, x := range rows {
		pa, _ := ra.Predict([]float64{x.qps, x.kib, x.hit})
		pb, _ := rb.Predict([]float64{x.qps * pipeline.qps, x.kib * pipeline.kib, x.hit * pipeline.hit})
		pb /= pipeline.p99
		worst = math.Max(worst, math.Abs(pa-pb))
	}
	fmt.Printf("max |p99 difference| after converting back: %.4g ms\n", worst)
	fmt.Printf("Run allocated: %.1f MiB (recorded), %.1f MiB (pipeline)\n",
		float64(allocA)/(1<<20), float64(allocB)/(1<<20))
}
