package sample

import (
	"errors"
	"math"
	"math/rand/v2"
	"slices"
)

// token represents information about a single token during sampling
type token struct {
	id    int32   // The token's unique identifier
	value float32 // The raw logit or probability from the model
}

type Sampler struct {
	rng         *rand.Rand
	topK        int
	topP        float32
	minP        float32
	temperature float32
	grammar     *GrammarSampler

	// Reusable scratch buffers for the sampling core. They avoid per-step
	// allocations over the full vocabulary; a Sampler is stateful (its RNG
	// advances per draw) and is not safe for concurrent use.
	gramIDs    []int32
	gramLogits []float32
	candBuf    []token
	heapBuf    []float32

	// tieRotation balances draws inside runs of exactly equal scores. The
	// key identifies a tie run (lowest token id + run size) for the current
	// step's scores; the value is the next rotating member offset. A fresh
	// Sampler starts with no state, so same-seed samplers replay identically.
	tieRotation map[int64]int
}

func (s *Sampler) Sample(logits []float32) (int32, error) {
	if len(logits) == 0 {
		return -1, errors.New("sample: no logits provided to sample")
	}

	values := logits
	if s.grammar != nil {
		// Apply the constraint before sampling, on a private copy of the
		// logits. Masking disallowed tokens and then running the ordinary
		// pipeline is exactly the "pre-masked" reference path: one
		// selection/sampling pass and one RNG draw per step, so the
		// constrained and unconstrained-masked distributions (and the
		// seeded draw sequences) line up exactly.
		s.gramLogits = growFloat(s.gramLogits, len(logits))
		copy(s.gramLogits[:len(logits)], logits)

		// Token ids are always the vector positions 0..n-1, so the id
		// buffer is filled once per size and reused across steps.
		if cap(s.gramIDs) < len(logits) {
			s.gramIDs = make([]int32, len(logits))
			for i := range s.gramIDs {
				s.gramIDs[i] = int32(i)
			}
		}
		s.grammar.grammar.Apply(s.gramIDs[:len(logits)], s.gramLogits[:len(logits)])
		values = s.gramLogits[:len(logits)]
	}

	id, err := s.sampleFlat(values)
	if err != nil {
		return -1, err
	}

	if s.grammar != nil {
		s.grammar.Accept(id)
	}

	return id, nil
}

// greedy returns the highest probability token from the tokens
func greedy(tokens []token) token {
	max := tokens[0]
	for i := 1; i < len(tokens); i++ {
		if tokens[i].value > max.value {
			max = tokens[i]
		}
	}

	return max
}

// sample returns the highest probability token from the tokens
// given sampler parameters. It also has side effects of modifying the tokens
func (s *Sampler) sample(tokens []token) (token, error) {
	if s.temperature == 0 {
		return greedy(tokens), nil
	}

	// topK also sorts the tokens in descending order of logits
	tokens = topK(tokens, s.topK)

	// scale and normalize the tokens in place
	temperature(tokens, s.temperature)
	softmax(tokens)

	tokens = topP(tokens, s.topP)
	tokens = minP(tokens, s.minP)

	var r float32
	if s.rng != nil {
		r = s.rng.Float32()
	} else {
		r = rand.Float32()
	}

	// Calculate cumulative sum of probabilities
	var sum float32
	for i := range tokens {
		sum += tokens[i].value
		tokens[i].value = sum
	}
	r *= tokens[len(tokens)-1].value

	idx, _ := slices.BinarySearchFunc(tokens, r, func(token token, target float32) int {
		if token.value < target {
			return -1
		}
		return 1
	})

	if math.IsNaN(float64(sum)) {
		return token{}, errors.New("sample: logits sum to NaN, check model output")
	}
	return tokens[idx], nil
}

// TODO(parthsareen): update sampler interface to use json unmarshal https://github.com/ollama/ollama/issues/9278
func NewSampler(temperature float32, topK int, topP float32, minP float32, seed int, grammar *GrammarSampler) Sampler {
	var rng *rand.Rand
	if seed != -1 {
		// PCG requires two parameters: sequence and stream
		// Use original seed for sequence
		sequence := uint64(seed)
		// Use golden ratio hash to generate statistically independent seeds
		rng = rand.New(rand.NewPCG(sequence, sequence^0x9E3779B9))
	}
	if temperature < 0.0 {
		temperature = 0.0
	}

	if topP < 0.0 {
		topP = 0.0
	}
	if topP >= 1.0 {
		topP = 1.0
	}

	if minP < 0.0 {
		minP = 0.0
	}
	if minP >= 1.0 {
		minP = 1.0
	}

	return Sampler{
		rng:         rng,
		topK:        topK,
		topP:        topP,
		minP:        minP,
		temperature: temperature,
		grammar:     grammar,
	}
}

// Grammar constrains which tokens may be emitted next. The production
// implementation is backed by the llama.cpp grammar engine.
type Grammar interface {
	// Apply sets the logit of every disallowed token to -Inf.
	Apply(ids []int32, logits []float32)
	Accept(token int32)
}

type GrammarSampler struct {
	grammar Grammar
}

func NewGrammarSampler(g Grammar) *GrammarSampler {
	return &GrammarSampler{grammar: g}
}

func (g *GrammarSampler) Apply(tokens []token) {
	ids := make([]int32, len(tokens))
	logits := make([]float32, len(tokens))
	for i, token := range tokens {
		ids[i] = token.id
		logits[i] = token.value
	}
	g.grammar.Apply(ids, logits)

	for i := range tokens {
		tokens[i].value = logits[i]
	}
}

func (g *GrammarSampler) Accept(token int32) {
	g.grammar.Accept(token)
}
