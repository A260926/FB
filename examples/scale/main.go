// Command scale compares the numerical-integration Thompson sampler with a
// Monte Carlo estimate on the same set of Beta reward posteriors.
//
// With no arguments it uses the rewards from the README example and repeats
// the comparison with the same conversion rates at larger traffic volumes.
// A JSON file of the form [{"alpha": 12, "beta": 340}, ...] can be passed
// instead to compare an arbitrary set of posteriors.
package main

import (
	"encoding/json"
	"fmt"
	"os"
	"time"

	"github.com/stitchfix/mab"
	"github.com/stitchfix/mab/numint"
)

type arm struct {
	Alpha float64 `json:"alpha"`
	Beta  float64 `json:"beta"`
}

func main() {
	sets := map[string][]arm{}
	var order []string
	if len(os.Args) > 1 {
		b, err := os.ReadFile(os.Args[1])
		if err != nil {
			fmt.Fprintln(os.Stderr, err)
			os.Exit(1)
		}
		var arms []arm
		if err := json.Unmarshal(b, &arms); err != nil {
			fmt.Fprintln(os.Stderr, err)
			os.Exit(1)
		}
		sets[os.Args[1]] = arms
		order = append(order, os.Args[1])
	} else {
		base := []arm{{1989, 21290}, {40, 474}, {64, 730}, {71, 818}, {52, 659}, {59, 718}}
		for _, k := range []float64{1, 10, 100} {
			name := fmt.Sprintf("traffic x%g", k)
			scaled := make([]arm, len(base))
			for i, a := range base {
				scaled[i] = arm{a.Alpha * k, a.Beta * k}
			}
			sets[name] = scaled
			order = append(order, name)
		}
	}

	for _, name := range order {
		rewards := make([]mab.Dist, len(sets[name]))
		for i, a := range sets[name] {
			rewards[i] = mab.Beta(a.Alpha, a.Beta)
		}
		start := time.Now()
		probs, err := mab.NewThompson(numint.NewQuadrature()).ComputeProbs(rewards)
		elapsed := time.Since(start)
		mc, _ := mab.NewThompsonMC(200000).ComputeProbs(rewards)
		sum := 0.0
		for _, p := range probs {
			sum += p
		}
		fmt.Printf("%s\n  thompson: %.4f sum=%.4f err=%v (%v)\n  monte carlo: %.4f\n", name, probs, sum, err, elapsed, mc)
	}
}
