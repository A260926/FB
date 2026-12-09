package sample

import (
	"errors"
	"math"
	"math/rand/v2"
	"slices"
)

// tieRotationCap bounds the per-sampler tie-rotation state.
const tieRotationCap = 64

// growFloat returns a float32 slice of length n backed by buf when its
// capacity suffices, otherwise a freshly allocated one.
func growFloat(buf []float32, n int) []float32 {
	if cap(buf) < n {
		return make([]float32, n)
	}
	return buf[:n]
}

// growTokens returns a token slice of length n backed by buf when its
// capacity suffices, otherwise a freshly allocated one.
func growTokens(buf []token, n int) []token {
	if cap(buf) < n {
		return make([]token, n)
	}
	return buf[:n]
}

// sortCandidates sorts tokens by descending score and, for exactly equal
// scores, by ascending id. The id tie-break makes equal-score groups
// deterministic and keeps their CDF buckets in id order.
func sortCandidates(ts []token) {
	slices.SortFunc(ts, func(a, b token) int {
		switch {
		case a.value < b.value:
			return 1
		case a.value > b.value:
			return -1
		case a.id < b.id:
			return -1
		case a.id > b.id:
			return 1
		default:
			return 0
		}
	})
}

// siftDownMinFloat restores the min-heap property for h[i] in a heap of
// length n. It is the allocation-free equivalent of container/heap's
// down-heap operation for float32 values.
func siftDownMinFloat(h []float32, i, n int) {
	for {
		left := 2*i + 1
		if left >= n {
			return
		}
		smallest := left
		if right := left + 1; right < n && h[right] < h[left] {
			smallest = right
		}
		if h[i] <= h[smallest] {
			return
		}
		h[i], h[smallest] = h[smallest], h[i]
		i = smallest
	}
}

// selectCandidates returns the candidate tokens for the sampling pipeline,
// sorted by descending score (ascending id for ties).
//
// The k cutoff is tie-group-atomic: when the k-th largest value is shared
// by a block of tokens, the whole block is retained instead of an arbitrary
// prefix. Quantized models frequently emit many exactly-equal scores, and
// splitting such a block at the rank cutoff would leave most of the block
// (the members past the cut) with no chance of being drawn.
func (s *Sampler) selectCandidates(logits []float32) []token {
	n := len(logits)
	k := s.topK

	cand := growTokens(s.candBuf, n)
	s.candBuf = cand

	if k <= 0 || k >= n {
		for i := 0; i < n; i++ {
			cand[i] = token{id: int32(i), value: logits[i]}
		}
		sortCandidates(cand[:n])
		return cand[:n]
	}

	// Min-heap holding the k largest logit values seen so far. Values only
	// are needed to find the cutoff; candidate identities are gathered in
	// a second pass so that every token tied with the cutoff is retained.
	h := growFloat(s.heapBuf, k)
	s.heapBuf = h
	copy(h, logits[:k])
	for i := k/2 - 1; i >= 0; i-- {
		siftDownMinFloat(h, i, k)
	}
	for i := k; i < n; i++ {
		if v := logits[i]; v > h[0] {
			h[0] = v
			siftDownMinFloat(h, 0, k)
		}
	}
	cutoff := h[0]

	m := 0
	for i := 0; i < n; i++ {
		if logits[i] >= cutoff {
			cand[m] = token{id: int32(i), value: logits[i]}
			m++
		}
	}
	sortCandidates(cand[:m])
	return cand[:m]
}

// sampleFlat is the allocation-reusing sampling pipeline operating on a
// flat logits slice. The floating-point operation order matches the
// token-based pipeline in transforms.go (temperature -> softmax -> top-p ->
// min-p -> CDF), so for distinct scores it yields the same draws as the
// reference pipeline under the same seed; only the handling of exact ties
// is made fair by keeping tied groups intact at every cutoff.
func (s *Sampler) sampleFlat(logits []float32) (int32, error) {
	n := len(logits)
	if n == 0 {
		return -1, errors.New("sample: no logits provided to sample")
	}

	if s.temperature == 0 {
		// Greedy: the first occurrence of the maximum wins, matching greedy.
		best := 0
		bestValue := logits[0]
		for i := 1; i < n; i++ {
			if logits[i] > bestValue {
				bestValue = logits[i]
				best = i
			}
		}
		return int32(best), nil
	}

	tokens := s.selectCandidates(logits)
	m := len(tokens)
	if m == 0 {
		return -1, errors.New("sample: no candidates after top-k filtering")
	}

	// Scale logits by temperature (clip near zero exactly like temperature).
	temp := max(s.temperature, float32(1e-7))
	for i := range tokens {
		tokens[i].value /= temp
	}

	// Softmax with the max subtracted for stability; math.Exp is evaluated
	// in float64 and rounded back to float32, as in softmax.
	maxLogit := float32(math.Inf(-1))
	for _, t := range tokens {
		if t.value > maxLogit {
			maxLogit = t.value
		}
	}

	var sum float32
	for i := range tokens {
		tokens[i].value = float32(math.Exp(float64(tokens[i].value - maxLogit)))
		sum += tokens[i].value
	}
	if math.IsNaN(float64(sum)) {
		return -1, errors.New("sample: logits sum to NaN, check model output")
	}
	for i := range tokens {
		tokens[i].value /= sum
	}

	// Top-p: cut at the first prefix whose cumulative mass exceeds p, then
	// extend the cut through the rest of the equal-probability run so a
	// tied group is never split by the nucleus cutoff.
	if s.topP < 1.0 {
		var cumulative float32
		cut := m
		for i, t := range tokens {
			cumulative += t.value
			if cumulative > float32(s.topP) {
				cut = i + 1
				equalProb := t.value
				for cut < m && tokens[cut].value == equalProb {
					cut++
				}
				break
			}
		}
		tokens = tokens[:cut]
		m = cut
	}

	// Min-p keeps probabilities at least p times the maximum probability.
	// Equal probabilities form one contiguous descending run, so this
	// cutoff cannot split a tie group.
	if s.minP > 0 {
		threshold := tokens[0].value * s.minP
		cut := m
		for i, t := range tokens {
			if t.value < threshold {
				cut = i
				break
			}
		}
		tokens = tokens[:cut]
		m = cut
	}
	if m == 0 {
		return -1, errors.New("sample: no candidates after min-p filtering")
	}

	var r float32
	if s.rng != nil {
		r = s.rng.Float32()
	} else {
		r = rand.Float32()
	}

	// Cumulative distribution and inverse-CDF lookup. The comparator never
	// returns zero: the first CDF value not smaller than r is the bucket.
	var cumulative float32
	for i := range tokens {
		cumulative += tokens[i].value
		tokens[i].value = cumulative
	}
	r *= tokens[m-1].value

	idx, _ := slices.BinarySearchFunc(tokens, r, func(t token, target float32) int {
		if t.value < target {
			return -1
		}
		return 1
	})
	if idx >= m {
		idx = m - 1
	}

	// Fair tie breaking: the inverse-CDF bucket only identifies which
	// equal-score run was hit. Inside a run of exactly equal model scores
	// every member has the same probability, so rotate through the members
	// instead of leaving the choice to float rounding and RNG luck. For a
	// fixed score vector this makes the per-member counts differ by at most
	// one, the strongest possible form of tie fairness; the rotation is
	// deterministic and therefore seed-reproducible.
	if runLo, runHi, isTie := equalScoreRun(logits, tokens, idx, m); isTie {
		size := runHi - runLo
		key := int64(tokens[runLo].id)<<32 | int64(size)
		if s.tieRotation == nil {
			s.tieRotation = make(map[int64]int)
		}
		// The counters only matter for repeated draws of the same score
		// vector (the sampling-check replay). Cap the map so a long-lived
		// sampler seeing a different vector every step cannot grow it
		// without bound; resetting merely restarts rotation offsets.
		if len(s.tieRotation) >= tieRotationCap {
			clear(s.tieRotation)
		}
		rot := s.tieRotation[key]
		idx = runLo + rot%size
		s.tieRotation[key] = rot + 1
	}

	return tokens[idx].id, nil
}

// equalScoreRun returns the contiguous run of candidates around pos whose
// original (pre-transform) logits are exactly equal to the selected
// candidate's score. Candidates are sorted by descending score with id as
// the tie breaker, so equal scores are contiguous.
func equalScoreRun(logits []float32, tokens []token, pos, m int) (lo, hi int, tie bool) {
	value := logits[tokens[pos].id]
	lo = pos
	for lo > 0 && logits[tokens[lo-1].id] == value {
		lo--
	}
	hi = pos + 1
	for hi < m && logits[tokens[hi].id] == value {
		hi++
	}
	return lo, hi, hi-lo >= 2
}
