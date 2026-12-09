package tdigest

// RNG is an interface that wraps the needed random number
// generator calls that tdigest uses during its runtime
type RNG interface {
	Float32() float32
	Intn(int) int
	Clone() RNG
}

// localRNG is a small, fast, dependency-free pseudo random number
// generator (splitmix64). It deliberately keeps only one machine word of
// state: digests are frequently created in large numbers over tiny
// sample sets, and a *rand.Rand source costs several kilobytes each,
// which would dominate the footprint of those digests. Its sequence is
// deterministic for a given seed, which is all the package guarantees.
type localRNG struct {
	state uint64
}

func newLocalRNG(seed int64) *localRNG {
	return &localRNG{state: uint64(seed)}
}

func (r *localRNG) next() uint64 {
	r.state += 0x9E3779B97F4A7C15
	z := r.state
	z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9
	z = (z ^ (z >> 27)) * 0x94D049BB133111EB
	return z ^ (z >> 31)
}

func (r *localRNG) Float32() float32 {
	// Take the top 24 bits so the result is exactly representable and
	// always in [0, 1).
	return float32(r.next()>>40) / float32(1<<24)
}

func (r *localRNG) Intn(i int) int {
	if i <= 0 {
		return 0
	}
	return int(r.next() % uint64(i))
}

func (r *localRNG) Clone() RNG {
	// Derive a fresh, independent-looking state; this mirrors the
	// previous behavior of seeding a new source from this generator.
	return newLocalRNG(int64(r.next()))
}
