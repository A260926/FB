// Command samplecheck replays one decoding step of a JSON-mode request and
// prints how often the leading schema-valid candidates are drawn with and
// without the grammar constraint.
package main

import (
	"flag"
	"fmt"
	"math"
	"math/rand/v2"
	"sort"

	"github.com/ollama/ollama/sample"
)

// jsonOnly rejects "prose" tokens: every token whose id is not a multiple of 3.
type jsonOnly struct{}

func (jsonOnly) Apply(ids []int32, logits []float32) {
	for i, id := range ids {
		if id%3 != 0 {
			logits[i] = float32(math.Inf(-1))
		}
	}
}

func (jsonOnly) Accept(int32) {}

func main() {
	vocab := flag.Int("vocab", 32000, "vocabulary size")
	n := flag.Int("n", 40000, "draws per run")
	temp := flag.Float64("temperature", 0.8, "temperature")
	topK := flag.Int("top_k", 40, "top_k")
	topP := flag.Float64("top_p", 0.9, "top_p")
	minP := flag.Float64("min_p", 0.0, "min_p")
	seed := flag.Int("seed", 7, "sampler seed")
	flag.Parse()

	r := rand.New(rand.NewPCG(42, 42))
	logits := make([]float32, *vocab)
	for i := range logits {
		logits[i] = float32(r.NormFloat64() * 2.5)
		if i%3 != 0 {
			logits[i] += 2 // the model would rather keep writing prose here
		}
	}

	premasked := make([]float32, len(logits))
	copy(premasked, logits)
	jsonOnly{}.Apply(ids(len(logits)), premasked)

	count := func(in []float32, g *sample.GrammarSampler) map[int32]int {
		s := sample.NewSampler(float32(*temp), *topK, float32(*topP), float32(*minP), *seed, g)
		c := map[int32]int{}
		for i := 0; i < *n; i++ {
			id, err := s.Sample(in)
			if err != nil {
				panic(err)
			}
			c[id]++
		}
		return c
	}
	free := count(logits, nil)
	masked := count(premasked, nil)
	constrained := count(logits, sample.NewGrammarSampler(jsonOnly{}))

	// leading schema-valid candidates by logit
	var valid []int32
	for i := range logits {
		if i%3 == 0 {
			valid = append(valid, int32(i))
		}
	}
	sort.Slice(valid, func(a, b int) bool { return logits[valid[a]] > logits[valid[b]] })

	fmt.Printf("vocab=%d draws=%d temperature=%.2f top_k=%d top_p=%.2f min_p=%.2f\n", *vocab, *n, *temp, *topK, *topP, *minP)
	fmt.Printf("%-8s %-8s %10s %12s %10s\n", "token", "logit", "free", "pre-masked", "grammar")
	for _, id := range valid[:10] {
		fmt.Printf("%-8d %-8.3f %10d %12d %10d\n", id, logits[id], free[id], masked[id], constrained[id])
	}
}

func ids(n int) []int32 {
	out := make([]int32, n)
	for i := range out {
		out[i] = int32(i)
	}
	return out
}
