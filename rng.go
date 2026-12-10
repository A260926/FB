package tdigest

// RNG is an interface that wraps the needed random number
// generator calls that tdigest uses during its runtime
type RNG interface {
	Float32() float32
	Intn(int) int
	Clone() RNG
}

// localRNG is a small, self-contained deterministic RNG used as the
// default source. It keeps only a single uint64 of state (unlike
// math/rand's source which carries a 607-word table), which matters
// when thousands of short-lived per-route digests each own one.
//
// The generator is a xorshift64* variant; its only role inside the
// digest is tie-breaking during merge candidate selection and
// ordering of merges, so statistical quality is not critical.
type localRNG struct {
	state uint64
}

func newLocalRNG(seed int64) *localRNG {
	r := &localRNG{state: uint64(seed) + 0x9e3779b97f4a7c15}
	// Mix the seed so nearby seeds do not share an initial state.
	r.state = r.splitMix(r.state)
	if r.state == 0 {
		r.state = 0x9e3779b97f4a7c15
	}
	return r
}

func (r *localRNG) splitMix(x uint64) uint64 {
	x += 0x9e3779b97f4a7c15
	x = (x ^ (x >> 30)) * 0xbf58476d1ce4e5b9
	x = (x ^ (x >> 27)) * 0x94d049bb133111eb
	return x ^ (x >> 31)
}

func (r *localRNG) nextUint64() uint64 {
	x := r.state
	x ^= x << 13
	x ^= x >> 7
	x ^= x << 17
	r.state = x
	return x * 0x2545f4914f6cdd1d
}

func (r *localRNG) Float32() float32 {
	// Use 24 random bits so the result is in [0, 1) with the same
	// resolution contract as math/rand's Float32.
	return float32(r.nextUint64()>>40) / float32(1<<24)
}

func (r *localRNG) Intn(i int) int {
	if i <= 0 {
		panic("tdigest: invalid argument to Intn")
	}
	return int(r.nextUint64() % uint64(i))
}

// Clone returns an independent RNG with the same current state.
func (r *localRNG) Clone() RNG {
	c := *r
	return &c
}
