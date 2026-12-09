package rardecode

import (
	"errors"
	"fmt"
)

// errDecodePanic wraps an unexpected runtime panic raised while decoding a
// malformed archive. It keeps the package's "rardecode:" error prefix so
// callers can classify bad uploads as archive errors rather than runtime
// failures. The decoder itself is hardened to return errors for all known
// malformed-input paths; this is a last-resort boundary so a single bad
// archive can never crash the calling process.
var errDecodePanic = errors.New("rardecode: malformed archive decode failed")

// recoverDecodePanic converts a panic in the current call into *err.
func recoverDecodePanic(err *error) {
	if r := recover(); r != nil {
		*err = fmt.Errorf("%w: %v", errDecodePanic, r)
	}
}
