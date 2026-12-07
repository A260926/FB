package di

import (
	"fmt"
)

// buildingChan is closed when a build attempt reaches its terminal state.
// Each active shared construction owns one buildAttempt that wraps this channel.
type buildingChan chan struct{}

// privateBuiltList returns a copy of the current cycle chain with its own
// backing array.
//
// The builtList attached to a root Container is shared by all value copies of
// that Container. Two independent Get/SafeGet calls running concurrently on
// the same Container would otherwise append their first chain index into the
// same backing array (through buildObject), which is a data race and can mix
// the chains of distinct construction attempts. Copying the chain at the
// entry of each retrieval keeps the synchronous cycle detection and dependency
// edge contents unchanged while making every call chain independent.
func privateBuiltList(chain []int) []int {
	private := make([]int, len(chain))
	copy(private, chain)
	return private
}

// buildObject wraps the Build function to recover from a panic.
//
// When the recovered value is an error (for example the cycle error panicked
// by Get, possibly through a chain of nested Get calls), the error is wrapped
// with %w so that errors.Is keeps recognizing the underlying reason, such as
// ErrDependencyCycle, through the error returned to an outer SafeGet.
func buildObject(
	buildFunc func(ctn Container) (interface{}, error),
	ctn Container,
	index int,
	defName string,
) (obj interface{}, err error) {
	defer func() {
		if r := recover(); r != nil {
			if panicErr, ok := r.(error); ok {
				err = fmt.Errorf("could not build `%s` because the build function panicked: %w", defName, panicErr)
				return
			}

			err = fmt.Errorf("could not build `%s` because the build function panicked: %+v", defName, r)
		}
	}()

	ctn.builtList = append(ctn.builtList, index)

	return buildFunc(ctn)
}

// formatBuiltOnClosedContainerError formats the error that happens when you try to build an object with a closed container.
func formatBuiltOnClosedContainerError(def Def, closeObjectErr error) error {
	formattedCloseObjectErr := ""
	if closeObjectErr != nil {
		formattedCloseObjectErr = fmt.Sprintf(" (with an error: %+v)", closeObjectErr)
	}

	return fmt.Errorf(
		"could not get `%s` because the container has been deleted, the object has been created and closed%s",
		def.Name,
		formattedCloseObjectErr,
	)
}

// Fill is similar to SafeGet but it does not return the object.
// Instead it fills the provided object with the value returned by SafeGet.
// The provided object must be a pointer to the value returned by SafeGet.
// It uses reflection so it is slower than Get and SafeGet.
// But it can be convenient in some cases where performance is not a critical factor.
func (ctn Container) Fill(in interface{}, dst interface{}) error {
	obj, err := ctn.SafeGet(in)
	if err != nil {
		return err
	}
	return fill(obj, dst)
}
