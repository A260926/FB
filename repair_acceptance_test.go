package bayesian

import (
	"bytes"
	"math"
	"math/rand"
	"path/filepath"
	"reflect"
	"runtime"
	"strconv"
	"testing"
)

// This file is the regression suite for the TF-IDF / calibration /
// footprint repair described by the task. All generators and helpers are
// prefixed with repFix to avoid colliding with any externally supplied
// test file in the package.

var repFixQueues = []Class{"billing", "login", "shipping", "refund"}

// repFixProfile mirrors examples/routing genTickets parameters.
type repFixProfile struct {
	lens   []int
	shares []float64
	vocab  int
	spec   float64
}

var repFixRouting = repFixProfile{
	lens:   []int{120, 25, 60, 15},
	shares: []float64{0.15, 0.35, 0.30, 0.20},
	vocab:  3000,
	spec:   0.3,
}

type repFixTicket struct {
	words []string
	q     int
}

func repFixGen(r *rand.Rand, n int, p repFixProfile) []repFixTicket {
	out := make([]repFixTicket, 0, n)
	k := len(p.shares)
	for i := 0; i < n; i++ {
		u, q := r.Float64(), 0
		for acc := p.shares[0]; u > acc && q < k-1; {
			q++
			acc += p.shares[q]
		}
		l := p.lens[q]/2 + r.Intn(p.lens[q])
		ws := make([]string, l)
		for j := range ws {
			var id int
			if r.Float64() < p.spec {
				id = q*50 + r.Intn(50)
			} else {
				id = int(math.Pow(r.Float64(), 2.5) * float64(p.vocab))
			}
			ws[j] = "t" + strconv.Itoa(id)
		}
		out = append(out, repFixTicket{words: ws, q: q})
	}
	return out
}

func repFixTrain(t *testing.T, tfidf bool, train []repFixTicket) *Classifier {
	t.Helper()
	var c *Classifier
	if tfidf {
		c = NewClassifierTfIdf(repFixQueues...)
	} else {
		c = NewClassifier(repFixQueues...)
	}
	for _, tk := range train {
		c.Learn(tk.words, repFixQueues[tk.q])
	}
	if tfidf {
		c.ConvertTermsFreqToTfIdf()
	}
	return c
}

func repFixDocShares(train []repFixTicket) []float64 {
	counts := make([]int, len(repFixQueues))
	for _, tk := range train {
		counts[tk.q]++
	}
	total := 0
	for _, n := range counts {
		total += n
	}
	shares := make([]float64, len(counts))
	for i, n := range counts {
		shares[i] = float64(n) / float64(total)
	}
	return shares
}

func repFixGlobalVocab(train []repFixTicket) []string {
	set := make(map[string]struct{})
	for _, tk := range train {
		for _, w := range tk.words {
			set[w] = struct{}{}
		}
	}
	words := make([]string, 0, len(set))
	for w := range set {
		words = append(words, w)
	}
	return words
}

func repFixAccuracy(c *Classifier, test []repFixTicket) (float64, []int) {
	hits := 0
	routed := make([]int, len(c.Classes))
	for _, tk := range test {
		_, inx, _ := c.LogScores(tk.words)
		routed[inx]++
		if inx == tk.q {
			hits++
		}
	}
	return float64(hits) / float64(len(test)), routed
}

// TestRepairBlankDocumentCalibration: an empty document must score each
// queue according to the empirical training queue shares, within 2pp, in
// both modes and through both probability entry points.
func TestRepairBlankDocumentCalibration(t *testing.T) {
	r := rand.New(rand.NewSource(20261211))
	train := repFixGen(r, 2000, repFixRouting)
	want := repFixDocShares(train)

	for _, tfidf := range []bool{false, true} {
		c := repFixTrain(t, tfidf, train)
		probs, _, _ := c.ProbScores([]string{})
		for i, q := range repFixQueues {
			diff := math.Abs(probs[i] - want[i])
			if diff > 0.02 {
				t.Fatalf("tfidf=%v queue=%s blank prob %.4f vs share %.4f diff %.4f > 0.02",
					tfidf, q, probs[i], want[i], diff)
			}
		}
		safe, _, _, err := c.SafeProbScores([]string{})
		if err != nil {
			t.Fatalf("SafeProbScores(empty) unexpected error: %v", err)
		}
		for i := range repFixQueues {
			if math.Abs(safe[i]-want[i]) > 0.02 {
				t.Fatalf("tfidf=%v SafeProb blank[%d]=%.4f vs share %.4f", tfidf, i, safe[i], want[i])
			}
		}
	}
}

// TestRepairWordProbabilityNormalization: for every queue the word
// probabilities over the whole training vocabulary sum into [0.97, 1] in
// both modes, including a small, length-skewed business line.
func TestRepairWordProbabilityNormalization(t *testing.T) {
	profiles := []struct {
		name string
		n    int
		p    repFixProfile
		seed int64
	}{
		{"routing-2000", 2000, repFixRouting, 1},
		{"small-skewed-300", 300, repFixRouting, 7},
		{"small-extreme-240", 240, repFixProfile{
			lens:   []int{400, 6, 80, 5},
			shares: []float64{0.3, 0.2, 0.3, 0.2},
			vocab:  2000,
			spec:   0.5,
		}, 3},
	}
	for _, tc := range profiles {
		r := rand.New(rand.NewSource(tc.seed))
		train := repFixGen(r, tc.n, tc.p)
		vocab := repFixGlobalVocab(train)
		for _, tfidf := range []bool{false, true} {
			c := repFixTrain(t, tfidf, train)
			matrix := c.WordFrequencies(vocab)
			for i, q := range repFixQueues {
				sum := 0.0
				for _, p := range matrix[i] {
					if p < 0 || p > 1 {
						t.Fatalf("%s tfidf=%v q=%s prob out of range: %v", tc.name, tfidf, q, p)
					}
					sum += p
				}
				if sum < 0.97 || sum > 1.0+1e-9 {
					t.Fatalf("%s tfidf=%v q=%s vocabSum=%.6f not in [0.97,1]", tc.name, tfidf, q, sum)
				}
			}
		}
	}
}

// TestRepairAccuracyGates encodes the launch accuracy standard on the
// provided routing generator for a small (few hundred) and a large
// (few thousand) line: TF-IDF >= 0.80 and within 3pp of the plain model on
// the same batch; the fixed plain model stays strong.
func TestRepairAccuracyGates(t *testing.T) {
	for _, n := range []int{300, 2000, 8000} {
		r := rand.New(rand.NewSource(1))
		testDocs := repFixGen(r, 2000, repFixRouting)
		tr := rand.New(rand.NewSource(1000 + int64(n)))
		train := repFixGen(tr, n, repFixRouting)

		plain := repFixTrain(t, false, train)
		tf := repFixTrain(t, true, train)
		ap, rp := repFixAccuracy(plain, testDocs)
		at, rt := repFixAccuracy(tf, testDocs)

		if ap < 0.90 {
			t.Fatalf("n=%d plain accuracy %.3f below the expected ~0.97 baseline", n, ap)
		}
		if at < 0.80 {
			t.Fatalf("n=%d tf-idf accuracy %.3f < 0.80 (routed=%v)", n, at, rt)
		}
		if ap-at > 0.03 {
			t.Fatalf("n=%d tf-idf %.3f is %.3f below plain %.3f (> 3pp) tfRouted=%v plainRouted=%v",
				n, at, ap-at, ap, rt, rp)
		}
		t.Logf("n=%d plain=%.3f tfidf=%.3f gap=%+.3f tfRouted=%v", n, ap, at, at-ap, rt)
	}
}

// TestRepairGobRoundTripScores: a full classifier gob round-trip must preserve
// every score and the argmax/strict result exactly, for both modes and
// especially for a converted TF-IDF model.
func TestRepairGobRoundTripScores(t *testing.T) {
	r := rand.New(rand.NewSource(99))
	train := repFixGen(r, 800, repFixRouting)
	docs := []repFixTicket{
		{words: []string{"t0", "t1", "t2"}, q: 0},
		{words: []string{"t50", "t51", "t52", "t53"}, q: 1},
		{words: []string{"t100", "t101"}, q: 2},
		{words: []string{"t150", "t151", "t152"}, q: 3},
		{words: []string{"unknown", "words", "here"}, q: -1},
		{words: nil, q: -1},
	}
	for _, tfidf := range []bool{false, true} {
		c := repFixTrain(t, tfidf, train)
		var buf bytes.Buffer
		if err := c.WriteGob(&buf); err != nil {
			t.Fatalf("WriteGob: %v", err)
		}
		back, err := NewClassifierFromReader(&buf)
		if err != nil {
			t.Fatalf("NewClassifierFromReader: %v", err)
		}
		if back.Learned() != c.Learned() {
			t.Fatalf("tfidf=%v learned %d != %d", tfidf, back.Learned(), c.Learned())
		}
		for _, d := range docs {
			s1, i1, st1 := c.LogScores(d.words)
			s2, i2, st2 := back.LogScores(d.words)
			if !reflect.DeepEqual(s2, s1) || i2 != i1 || st2 != st1 {
				t.Fatalf("tfidf=%v LogScores mismatch after gob: %v/%d/%v vs %v/%d/%v",
					tfidf, s2, i2, st2, s1, i1, st1)
			}
			p1, pi1, ps1 := c.ProbScores(d.words)
			p2, pi2, ps2 := back.ProbScores(d.words)
			if !reflect.DeepEqual(p2, p1) || pi2 != pi1 || ps2 != ps1 {
				t.Fatalf("tfidf=%v ProbScores mismatch after gob", tfidf)
			}
		}
	}
}

// TestRepairClassExportImportScores: exporting each queue to its own file
// and importing all of them into a fresh classifier must reproduce the
// pre-export scores, including for a converted TF-IDF model.
func TestRepairClassExportImportScores(t *testing.T) {
	r := rand.New(rand.NewSource(7))
	train := repFixGen(r, 600, repFixRouting)
	docs := [][]string{
		{"t0", "t12", "t13"},
		{"t50", "t51"},
		{"t100", "t101", "t102"},
		{"t150", "t151", "t152", "t153"},
		{"nope", "x"},
		{},
	}
	for _, tfidf := range []bool{false, true} {
		c := repFixTrain(t, tfidf, train)
		dir := t.TempDir()
		if err := c.WriteClassesToFile(dir); err != nil {
			t.Fatalf("WriteClassesToFile: %v", err)
		}
		var fresh *Classifier
		if tfidf {
			fresh = NewClassifierTfIdf(repFixQueues...)
		} else {
			fresh = NewClassifier(repFixQueues...)
		}
		for _, q := range repFixQueues {
			if err := fresh.ReadClassFromFile(q, dir); err != nil {
				t.Fatalf("ReadClassFromFile(%s): %v", q, err)
			}
		}
		if tfidf && !fresh.DidConvertTfIdf {
			t.Fatal("imported converted TF-IDF class files did not mark classifier ready")
		}
		for _, doc := range docs {
			s1, i1, st1 := c.LogScores(doc)
			s2, i2, st2 := fresh.LogScores(doc)
			if !reflect.DeepEqual(s2, s1) || i2 != i1 || st2 != st1 {
				t.Fatalf("tfidf=%v per-class import mismatch for %v:\n got %v/%d/%v\nwant %v/%d/%v",
					tfidf, doc, s2, i2, st2, s1, i1, st1)
			}
		}
	}
}

// TestRepairIncrementalMatchesOneShot models daily incremental training:
// save the unconverted model after each day, reload it, keep training, and
// convert only at the end. The result must match one-shot training and the
// learned document count must be exact.
func TestRepairIncrementalMatchesOneShot(t *testing.T) {
	r := rand.New(rand.NewSource(31337))
	train := repFixGen(r, 3000, repFixRouting)
	testR := rand.New(rand.NewSource(5))
	testDocs := repFixGen(testR, 1000, repFixRouting)

	split := []int{0, 1100, 2100, len(train)}
	for _, tfidf := range []bool{false, true} {
		one := repFixTrain(t, tfidf, train)

		// Save/reload after every day's batch, continuing from the
		// reloaded model.
		dir := t.TempDir()
		inc := repFixNewBlank(tfidf)
		var path string
		for day := 0; day < 3; day++ {
			for _, tk := range train[split[day]:split[day+1]] {
				inc.Learn(tk.words, repFixQueues[tk.q])
			}
			path = filepath.Join(dir, "model.gob")
			if err := inc.WriteToFile(path); err != nil {
				t.Fatalf("day %d write: %v", day, err)
			}
			loaded, err := NewClassifierFromFile(path)
			if err != nil {
				t.Fatalf("day %d read: %v", day, err)
			}
			if loaded.Learned() != split[day+1] {
				t.Fatalf("day %d learned=%d want %d", day, loaded.Learned(), split[day+1])
			}
			inc = loaded
		}
		if tfidf {
			inc.ConvertTermsFreqToTfIdf()
		}
		if inc.Learned() != len(train) {
			t.Fatalf("incremental learned=%d want %d", inc.Learned(), len(train))
		}

		agree := 0
		maxDiff := 0.0
		exactMismatch := 0
		for _, tk := range testDocs {
			sOne, iOne, stOne := one.LogScores(tk.words)
			sInc, iInc, stInc := inc.LogScores(tk.words)
			if iOne == iInc {
				agree++
			}
			if !reflect.DeepEqual(sInc, sOne) || iInc != iOne || stInc != stOne {
				exactMismatch++
			}
			for j := range sOne {
				d := math.Abs(sOne[j] - sInc[j])
				if d > maxDiff {
					maxDiff = d
				}
			}
		}
		if agree != len(testDocs) {
			t.Fatalf("tfidf=%v incremental vs one-shot argmax agree %d/%d (maxScoreDiff %.2e)",
				tfidf, agree, len(testDocs), maxDiff)
		}
		// Deterministic, order-independent sufficient-stat conversion plus
		// gob-preserved counts means the two models score bit-identically.
		if exactMismatch != 0 {
			t.Fatalf("tfidf=%v incremental vs one-shot exact score mismatches: %d/%d (maxScoreDiff %.2e)",
				tfidf, exactMismatch, len(testDocs), maxDiff)
		}
		if maxDiff > 0 {
			t.Fatalf("tfidf=%v incremental score drift nonzero: %.2e", tfidf, maxDiff)
		}
	}
}

func repFixNewBlank(tfidf bool) *Classifier {
	if tfidf {
		return NewClassifierTfIdf(repFixQueues...)
	}
	return NewClassifier(repFixQueues...)
}

// TestRepairScoreAllocsNoGrowth keeps the per-document scoring hot path at
// the same allocation shape as the original implementation (two slices per
// LogScores call: scores and priors).
func TestRepairScoreAllocsNoGrowth(t *testing.T) {
	r := rand.New(rand.NewSource(11))
	train := repFixGen(r, 500, repFixRouting)
	c := repFixTrain(t, true, train)
	doc := []string{"t0", "t12", "t50", "t100", "t150", "rare-word"}
	allocs := testing.AllocsPerRun(200, func() {
		_, _, _ = c.LogScores(doc)
	})
	t.Logf("LogScores allocations per call = %.1f (original implementation: 2)", allocs)
	if allocs > 4 {
		t.Fatalf("LogScores allocations per run = %.1f, expected at most 4 (original: 2)", allocs)
	}
}

// TestRepairSavedModelFootprint20k checks the converted gob model at 20k
// tickets is at most 10% of the original broken implementation's 7,713,739
// bytes (~771 KB). The repaired model tracks vocabulary size (~200 KB).
func TestRepairSavedModelFootprint20k(t *testing.T) {
	if testing.Short() {
		t.Skip("footprint test trains 20k tickets")
	}
	r := rand.New(rand.NewSource(1))
	train := repFixGen(r, 20000, repFixRouting)
	c := repFixTrain(t, true, train)
	var buf bytes.Buffer
	if err := c.WriteGob(&buf); err != nil {
		t.Fatal(err)
	}
	const originalModel20k = 7_713_739
	limit := originalModel20k / 10
	if buf.Len() > limit {
		t.Fatalf("TF-IDF model gob = %d bytes, limit %d (10%% of original %d)", buf.Len(), limit, originalModel20k)
	}
	t.Logf("TF-IDF 20k model gob = %d bytes (%.1f%% of original)", buf.Len(),
		100*float64(buf.Len())/float64(originalModel20k))
}

// TestRepairTrainingHeapFootprint20k measures retained heap after training
// (before conversion), mirroring examples/routing's liveHeap delta. The
// original TF-IDF trainer retained ~10.3 MB at 20k; the budget is 20%.
func TestRepairTrainingHeapFootprint20k(t *testing.T) {
	if testing.Short() {
		t.Skip("footprint test trains 20k tickets")
	}
	// Generate the training set before the baseline so its own retained
	// memory is present in both snapshots and cancels in the delta,
	// exactly as examples/routing's evaluate measures it.
	r := rand.New(rand.NewSource(1))
	train := repFixGen(r, 20000, repFixRouting)
	before := repFixLiveHeap()
	c := NewClassifierTfIdf(repFixQueues...)
	for _, tk := range train {
		c.Learn(tk.words, repFixQueues[tk.q])
	}
	after := repFixLiveHeap()
	delta := after - before
	const originalHeap20k = 10_298_672
	limit := uint64(originalHeap20k / 5) // 20%
	if delta > limit {
		t.Fatalf("pre-conversion TF heap delta = %d bytes, limit %d (20%% of original %d)", delta, limit, originalHeap20k)
	}
	runtime.KeepAlive(c)
	runtime.KeepAlive(train)
	t.Logf("TF-IDF 20k pre-conversion heap delta = %d bytes (%.1f%% of original)", delta,
		100*float64(delta)/float64(originalHeap20k))
}

func repFixLiveHeap() uint64 {
	var m runtime.MemStats
	runtime.GC()
	runtime.GC()
	runtime.ReadMemStats(&m)
	return m.HeapAlloc
}
