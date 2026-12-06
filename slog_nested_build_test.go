//go:build !binary_log

package zerolog_test

// isBinaryBuild reports whether the package was compiled with the
// binary_log (CBOR) build tag.
const isBinaryBuild = false
