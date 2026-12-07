//go:build partial_target

// Package partialexample drives the fixed taskdemo.Driver: it partially
// evaluates the driver's rule through the new partial-evaluation API, then
// completes the resulting residual with plain Expr for both values of the
// unknown flag.
package partialexample

import (
	"fmt"

	"github.com/expr-lang/expr/taskdemo"
)

// Run obtains the actual residual from the driver and completes it for both
// flag values, showing each result. The driver observes every call, so an
// empty or constant-only routine cannot satisfy it.
func Run(d *taskdemo.Driver) error {
	residual, err := d.Partial()
	if err != nil {
		return err
	}
	fmt.Printf("residual: %s\n", residual)
	for _, flag := range []bool{true, false} {
		v, err := d.Complete(residual, flag)
		if err != nil {
			return err
		}
		fmt.Printf("flag=%v -> %v\n", flag, v)
	}
	return nil
}
