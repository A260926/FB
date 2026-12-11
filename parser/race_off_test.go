//go:build !race

package parser_test

// raceEnabled is false for normal (non-instrumented) test builds.
const raceEnabled = false
