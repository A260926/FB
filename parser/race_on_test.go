//go:build race

package parser_test

// raceEnabled reports that the test binary was built with the race
// detector, whose instrumentation substantially increases per-op
// allocations and resident heap.
const raceEnabled = true
