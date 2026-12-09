package sliding_test

import (
	"fmt"
	"math/rand/v2"
	"strconv"
	"testing"

	"github.com/keilerkonzept/topk"
	"github.com/keilerkonzept/topk/sliding"
)

// exactWindow counts per-tick totals for a fixed set of tracked items over a
// ring buffer covering one window.
type exactWindow struct {
	window  int
	tick    int
	filled  bool
	perTick []uint32 // per-tick totals of the tracked items
}

func newExactWindow(window int) *exactWindow {
	return &exactWindow{window: window, perTick: make([]uint32, window)}
}

func (e *exactWindow) record(n uint32) {
	e.perTick[e.tick] += n
}

func (e *exactWindow) advance() {
	e.tick++
	if e.tick == e.window {
		e.tick = 0
		e.filled = true
	}
	// the slot we are about to reuse holds counts that have now left the window
	e.perTick[e.tick] = 0
}

func (e *exactWindow) total() uint64 {
	if !e.filled {
		var out uint64
		for i := 0; i < e.tick; i++ {
			out += uint64(e.perTick[i])
		}
		return out
	}
	var out uint64
	for _, v := range e.perTick {
		out += uint64(v)
	}
	return out
}

// TestValidation_StableClients_AgingAccuracy drives steady clients through
// many combinations of window size, history length and tick batch size and
// checks that the sketch tracks the exact in-window counts.
//
// The long-tail traffic is sparse (large key space relative to the buckets),
// matching the production dashboard workload, so HeavyKeeper collision decay
// stays small and any deviation is attributable to the aging logic.
//
// Fine-grained histories (at least 10 cells per window) must stay within a
// +-10% band at >=99.5% of sampling points. Coarser histories cannot do
// better than their aging granularity by construction (a cell is on average
// half full), so for those the structural invariants are checked: no
// overshoot past one aging interval and a mean ratio at or above the
// theoretical uniform-traffic level 1-1/(2d), instead of systematically
// shrinking with the window the way the old aging bug did.
func TestValidation_StableClients_AgingAccuracy(t *testing.T) {
	type config struct {
		window  int
		history int // 0 means library default
		step    int
	}
	var configs []config
	for _, window := range []int{60, 240, 900} {
		for _, history := range []int{0, 1, 2, 5, 24} {
			for _, step := range []int{1, 7, 37} {
				h := history
				if h > window {
					h = window
				}
				configs = append(configs, config{window, h, step})
			}
		}
	}

	const (
		k             = 20
		clients       = 12
		tailSpace     = 100_000
		tailPerTick   = 4
		relBand       = 0.10 // "reasonable range": +-10% of the exact count
		maxViolations = 0.005
	)

	for _, cfg := range configs {
		name := fmt.Sprintf("window=%d/history=%d/step=%d", cfg.window, cfg.history, cfg.step)
		t.Run(name, func(t *testing.T) {
			rng := rand.New(rand.NewPCG(7, 13))

			var opts []sliding.Option
			if cfg.history > 0 {
				opts = append(opts, sliding.WithBucketHistoryLength(cfg.history))
			}
			s := sliding.New(k, cfg.window, opts...)
			d := s.BucketHistoryLength

			rates := make([]int, clients)
			exact := make([]*exactWindow, clients)
			clientNames := make([]string, clients)
			for i := range rates {
				rates[i] = 1 + i
				exact[i] = newExactWindow(cfg.window)
				clientNames[i] = "client-" + strconv.Itoa(i)
			}

			ticks := 4 * cfg.window
			samples, violations := 0, 0
			sumRatio, ratioCount := 0.0, 0
			overshoot := 0
			var worst float64
			for now := 0; now < ticks; now++ {
				for i, name := range clientNames {
					n := uint32(rng.IntN(2*rates[i] + 1))
					if n > 0 {
						s.Add(name, n)
						exact[i].record(n)
					}
				}
				for j := 0; j < tailPerTick; j++ {
					s.Incr("tail-" + strconv.Itoa(rng.IntN(tailSpace)))
				}

				s.Tick()
				for i := range exact {
					exact[i].advance()
				}

				if (now+1)%cfg.step != 0 {
					continue
				}
				for i, name := range clientNames {
					want := exact[i].total()
					if want == 0 {
						continue
					}
					got := uint64(s.Count(name))
					samples++
					ratio := float64(got) / float64(want)
					if ratio < 1-worst {
						worst = 1 - ratio
					}
					if ratio > 1+worst {
						worst = ratio - 1
					}
					if ratio > 1+1.0/float64(d) {
						overshoot++
					}
					if now >= cfg.window {
						sumRatio += ratio
						ratioCount++
					}
					if d*10 >= cfg.window && (ratio < 1-relBand || ratio > 1+relBand) {
						violations++
					}
				}
			}

			meanRatio := sumRatio / float64(ratioCount)
			t.Logf("samples=%d bandViolations=%d overshoots=%d worst=%.4f meanRatio=%.4f history=%d",
				samples, violations, overshoot, worst, meanRatio, d)

			if overshoot > 0 {
				t.Fatalf("count overshot the exact window count by more than one aging interval at %d/%d samples", overshoot, samples)
			}
			// Uniform traffic fills the current cell linearly: a structurally
			// perfect sketch of depth d averages 1-1/(2d); allow a small slack
			// for HeavyKeeper collision noise. The old aging bug produced a
			// window-shrunk mean (~0.2) independent of d.
			if floor := 1.0 - 1.0/(2.0*float64(d)) - 0.05; meanRatio < floor {
				t.Fatalf("mean ratio %.4f below structural floor %.4f for d=%d (window effectively shortened)",
					meanRatio, floor, d)
			}
			if d*10 >= cfg.window {
				frac := float64(violations) / float64(samples)
				if frac > maxViolations {
					t.Fatalf("%.3f%% of samples outside +-%.0f%% band (limit %.2f%%)",
						100*frac, 100*relBand, 100*maxViolations)
				}
			}
		})
	}
}

// TestValidation_BurstClients checks that a one-shot burst client keeps at
// least 90% of its batch at every sampling point strictly inside the window,
// even when the heap is already full. The last aging sweep of the window is
// the boundary zone in which the burst's cell is allowed to retire.
func TestValidation_BurstClients(t *testing.T) {
	const (
		k          = 10
		batch      = 3000
		steadyRate = 20
		width      = 64
		depth      = 2
	)
	for _, window := range []int{600, 2400} {
		for _, history := range []int{0, 24} {
			for _, step := range []int{1, 11} {
				name := fmt.Sprintf("window=%d/history=%d/step=%d", window, history, step)
				t.Run(name, func(t *testing.T) {
					var opts []sliding.Option
					if history > 0 {
						opts = append(opts, sliding.WithBucketHistoryLength(history))
					}
					opts = append(opts, sliding.WithWidth(width), sliding.WithDepth(depth))
					s := sliding.New(k, window, opts...)
					numBuckets := width * depth
					// A cell may retire up to one aging sweep early.
					boundaryZone := (window + numBuckets - 1) / numBuckets

					// fill the heap with k steady clients first
					for c := 0; c < k; c++ {
						name := "steady-" + strconv.Itoa(c)
						for j := 0; j < steadyRate; j++ {
							s.Incr(name)
						}
					}

					// one-shot burst, then silence
					const burstItem = "sudden-burst"
					s.Add(burstItem, batch)

					samples, violations := 0, 0
					minRatio := 1.0
					for now := 0; now < window; now++ {
						s.Tick()
						if (now+1)%step != 0 {
							continue
						}
						got := uint64(s.Count(burstItem))
						ratio := float64(got) / float64(batch)
						if ratio < minRatio {
							minRatio = ratio
						}
						if now+1 <= window-boundaryZone {
							samples++
							if ratio < 0.9 {
								violations++
							}
						}
					}
					frac := float64(violations) / float64(samples)
					t.Logf("samples=%d violations=%d (%.4f) min ratio=%.4f boundaryZone=%d inHeap=%v",
						samples, violations, frac, minRatio, boundaryZone, s.Query(burstItem))
					if frac > 0.01 {
						t.Fatalf("burst under-counted (<90%%) at %.3f%% of in-window samples (limit 1%%)", 100*frac)
					}
				})
			}
		}
	}
}

// TestValidation_BurstClients_CoarseHistory documents the structural limit
// of coarse histories: with d cells the burst can lose at most one cell
// (1/d of the batch) per retirement, and must be fully gone after the window
// plus one aging interval.
func TestValidation_BurstClients_CoarseHistory(t *testing.T) {
	const (
		k      = 10
		batch  = 3000
		window = 600
		width  = 64
		depth  = 2
	)
	for _, d := range []int{1, 3} {
		t.Run(fmt.Sprintf("history=%d", d), func(t *testing.T) {
			s := sliding.New(k, window,
				sliding.WithBucketHistoryLength(d),
				sliding.WithWidth(width), sliding.WithDepth(depth))
			for c := 0; c < k; c++ {
				for j := 0; j < 20; j++ {
					s.Incr("steady-" + strconv.Itoa(c))
				}
			}
			const burstItem = "sudden-burst"
			s.Add(burstItem, batch)

			minRatio := 1.0
			for now := 0; now < window; now++ {
				s.Tick()
				if ratio := float64(s.Count(burstItem)) / float64(batch); ratio < minRatio {
					minRatio = ratio
				}
			}
			// Whole-cell retirement can only remove multiples of ~1/d; below
			// 1-1/d (minus collision slack) would indicate an additional bug.
			if floor := 1.0 - 1.0/float64(d) - 0.02; minRatio < floor && minRatio != 0 {
				t.Fatalf("d=%d min ratio %.4f below structural floor %.4f", d, minRatio, floor)
			}
			// after the window and one extra interval, the burst must be gone
			interval := window / d
			for j := 0; j < interval; j++ {
				s.Tick()
			}
			if got := s.Count(burstItem); got != 0 {
				t.Fatalf("d=%d burst retained %d counts after window+interval", d, got)
			}
		})
	}
}

// TestValidation_StaleClientsLeave verifies that a client whose traffic stops
// ages out of the window instead of lingering on the board.
func TestValidation_StaleClientsLeave(t *testing.T) {
	const (
		k      = 5
		window = 300
	)
	for _, history := range []int{0, 1, 4, 24} {
		h := history
		if h > window {
			h = window
		}
		t.Run(fmt.Sprintf("history=%d", h), func(t *testing.T) {
			var opts []sliding.Option
			if h > 0 {
				opts = append(opts, sliding.WithBucketHistoryLength(h))
			}
			s := sliding.New(k, window, opts...)
			interval := window / s.BucketHistoryLength

			s.Add("gone", 10_000)
			if s.Count("gone") != 10_000 {
				t.Fatalf("burst count not recorded: %d", s.Count("gone"))
			}
			for now := 0; now < window+2*interval; now++ {
				s.Tick()
			}
			if got := s.Count("gone"); got > 100 {
				t.Fatalf("stale client retained %d counts after window+grace", got)
			}
			if s.Query("gone") {
				t.Fatalf("stale client still in top-k: %#v", s.SortedSlice())
			}
		})
	}
}

// TestValidation_DefaultDayWindow_MemoryAndError pins the headline
// requirements: default parameters for a 24h window stay under 1 MiB and
// report steady clients within 3% relative error.
func TestValidation_DefaultDayWindow_MemoryAndError(t *testing.T) {
	const (
		k      = 50
		window = 24 * 60 * 60
	)
	s := sliding.New(k, window) // no options: library defaults
	if size := s.SizeBytes(); size > 1<<20 {
		t.Fatalf("default day window uses %d bytes (%.2f MiB), limit 1 MiB", size, float64(size)/(1<<20))
	}
	if s.BucketHistoryLength >= window {
		t.Fatalf("default history length must not scale with the window size, got %d", s.BucketHistoryLength)
	}

	rng := rand.New(rand.NewPCG(2024, 12))
	const clients = 4
	rates := [clients]int{12, 7, 4, 2}
	perSecond := make([][]uint32, clients)
	for i := range perSecond {
		perSecond[i] = make([]uint32, 2*window)
	}
	for now := 0; now < 2*window; now++ {
		for i := 0; i < clients; i++ {
			n := uint32(rng.IntN(2*rates[i] + 1))
			if n > 0 {
				s.Add("client-"+strconv.Itoa(i), n)
				perSecond[i][now] = n
			}
		}
		for j := 0; j < 4; j++ {
			s.Incr("tail-" + strconv.Itoa(rng.IntN(100_000)))
		}
		s.Tick()
	}

	t.Logf("sketch size after run: %d bytes (%.3f MiB)", s.SizeBytes(), float64(s.SizeBytes())/(1<<20))
	for i := 0; i < clients; i++ {
		var exact uint64
		for now := window; now < 2*window; now++ {
			exact += uint64(perSecond[i][now])
		}
		got := uint64(s.Count("client-" + strconv.Itoa(i)))
		rel := float64(abs64(int64(got)-int64(exact))) / float64(exact)
		t.Logf("client %d exact=%d got=%d rel error=%.4f", i, exact, got, rel)
		if rel > 0.03 {
			t.Fatalf("client %d relative error %.4f exceeds 3%%", i, rel)
		}
	}
}

func abs64(x int64) int64 {
	if x < 0 {
		return -x
	}
	return x
}

// TestValidation_NoAgingParityWithPlainSketch checks that, before any history
// cell has retired, the sliding sketch is bit-for-bit equivalent to the plain
// HeavyKeeper sketch with identical dimensions. The stream is built from
// items with distinct bucket indices in every row so no collision (and
// therefore no random decay draw) ever happens, and the two sketches must
// make identical decisions.
func TestValidation_NoAgingParityWithPlainSketch(t *testing.T) {
	const (
		k      = 16
		width  = 512
		depth  = 3
		window = 10_000
		items  = 200
	)
	slidingS := sliding.New(k, window,
		sliding.WithWidth(width), sliding.WithDepth(depth))
	plainS := topk.New(k,
		topk.WithWidth(width), topk.WithDepth(depth))

	names := make([]string, 0, items)
	used := make([]map[int]struct{}, depth)
	for r := range used {
		used[r] = map[int]struct{}{}
	}
	for cand := 0; len(names) < items; cand++ {
		name := "item-" + strconv.Itoa(cand)
		collides := false
		for r := 0; r < depth; r++ {
			idx := topk.BucketIndex(name, r, width)
			if _, ok := used[r][idx]; ok {
				collides = true
				break
			}
		}
		if collides {
			continue
		}
		for r := 0; r < depth; r++ {
			used[r][topk.BucketIndex(name, r, width)] = struct{}{}
		}
		names = append(names, name)
	}

	rng := rand.New(rand.NewPCG(31, 41))
	// no Tick calls: nothing can have aged out yet
	for round := 0; round < window; round++ {
		item := names[rng.IntN(len(names))]
		n := uint32(1 + rng.IntN(20))
		slidingS.Add(item, n)
		plainS.Add(item, n)
	}

	for _, name := range names {
		if a, b := slidingS.Count(name), plainS.Count(name); a != b {
			t.Fatalf("item %s: sliding=%d plain=%d before any aging", name, a, b)
		}
	}
}

// TestValidation_HugeTimeJump verifies that a time jump longer than the
// window empties every bucket efficiently (bounded by one ring of advances)
// instead of performing an unbounded amount of aging work.
func TestValidation_HugeTimeJump(t *testing.T) {
	const (
		k      = 8
		window = 100
		width  = 64
		depth  = 2
	)
	s := sliding.New(k, window,
		sliding.WithWidth(width), sliding.WithDepth(depth),
		sliding.WithBucketHistoryLength(10))
	for i := 0; i < 30; i++ {
		s.Add("item-"+strconv.Itoa(i), uint32(1+i))
	}
	s.Ticks(10 * window) // far beyond one window
	for i := 0; i < 30; i++ {
		if got := s.Count("item-" + strconv.Itoa(i)); got != 0 {
			t.Fatalf("item %d retained %d counts after a 10-window jump", i, got)
		}
	}
	if len(s.SortedSlice()) != 0 {
		t.Fatalf("top-k not empty after huge jump: %#v", s.SortedSlice())
	}

	// the sketch must still be usable afterwards
	s.Add("new-item", 42)
	if got := s.Count("new-item"); got != 42 {
		t.Fatalf("count after huge jump = %d, want 42", got)
	}
}

// TestValidation_ZeroAndNegativeTicks verifies that non-positive tick calls
// leave the state untouched.
func TestValidation_ZeroAndNegativeTicks(t *testing.T) {
	s := sliding.New(4, 100)
	s.Add("a", 10)
	s.Ticks(0)
	s.Ticks(-5)
	if got := s.Count("a"); got != 10 {
		t.Fatalf("count changed after zero/negative ticks: %d", got)
	}
}

// TestValidation_TickBatchingEquivalence checks that advancing time in one
// batch is the same as advancing tick by tick. The workload is built from
// collision-free items so no random decay draws are involved and the two
// sketches must agree exactly.
func TestValidation_TickBatchingEquivalence(t *testing.T) {
	const (
		window  = 120
		history = 7
		width   = 512
		items   = 16
	)
	// pick items whose bucket indices are all distinct
	names := make([]string, 0, items)
	seen := map[int]struct{}{}
	for cand := 0; len(names) < items; cand++ {
		name := "item-" + strconv.Itoa(cand)
		idx := topk.BucketIndex(name, 0, width) % width
		if _, ok := seen[idx]; ok {
			continue
		}
		seen[idx] = struct{}{}
		names = append(names, name)
	}

	mk := func() *sliding.Sketch {
		return sliding.New(8, window,
			sliding.WithBucketHistoryLength(history),
			sliding.WithWidth(width), sliding.WithDepth(1))
	}
	oneByOne := mk()
	batched := mk()

	rng := rand.New(rand.NewPCG(1, 2))
	for round := 0; round < 4*window; round++ {
		item := names[rng.IntN(len(names))]
		n := uint32(1 + rng.IntN(50))
		oneByOne.Add(item, n)
		batched.Add(item, n)
	}

	for step := 1; step <= 25; step++ {
		for i := 0; i < step; i++ {
			oneByOne.Tick()
		}
		batched.Ticks(step)

		for _, item := range names {
			if a, b := oneByOne.Count(item), batched.Count(item); a != b {
				t.Fatalf("step=%d item=%s: tick-by-tick=%d batched=%d", step, item, a, b)
			}
		}
	}
}
