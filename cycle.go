package di

import (
	"errors"
	"fmt"
	"strings"
	"sync"
)

// ErrDependencyCycle is the sentinel error returned when independent build
// attempts wait for each other through synchronous Get/SafeGet calls made
// inside their Build functions, forming a cycle in the dynamic wait graph.
//
// Use errors.Is(err, di.ErrDependencyCycle) to detect this condition. It works
// for the error returned by SafeGet, for the panic raised by Get (recovered by
// a test or middleware), and for a cycle reached through a Get call used
// inside a Build function: the panic recovery keeps the error chain with %w so
// that an outer SafeGet still reports a cause that errors.Is recognizes.
var ErrDependencyCycle = errors.New("di: dependency cycle between concurrent build attempts")

// CycleService identifies one service participating in a DependencyCycleError.
type CycleService struct {
	// Index is the definition index inside the container core.
	Index int
	// Name is the definition name.
	Name string
	// Scope is the scope owning the definition (for example "app" or
	// "request"). It is the actual scope of the container core in which the
	// build attempt runs.
	Scope string
}

// DependencyCycleError describes a cycle detected in the dynamic wait-for
// graph of concurrent construction attempts of the same actual scope.
type DependencyCycleError struct {
	// Cycle is the ordered list of services around the cycle. The first and
	// last entries are the same service: the attempt that recorded the edge
	// closing the cycle.
	Cycle []CycleService
}

// Error returns a message containing every service of the cycle together
// with the scope that owns it.
func (e *DependencyCycleError) Error() string {
	var b strings.Builder
	b.WriteString("could not build the object because a dependency cycle was detected between concurrent construction attempts: ")

	for i, service := range e.Cycle {
		if i > 0 {
			b.WriteString(" -> ")
		}
		fmt.Fprintf(&b, "%s (%s scope)", service.Name, service.Scope)
	}

	return b.String()
}

// Unwrap exposes ErrDependencyCycle so that errors.Is matches the cycle
// reason through any wrapping error.
func (e *DependencyCycleError) Unwrap() error {
	return ErrDependencyCycle
}

// buildAttempt represents a single execution of a shared definition Build
// function. For a given definition index of a container core, at most one
// active attempt is registered in core.building at a time.
//
// An attempt is owned by the goroutine that created it and runs the Build
// function synchronously. Other Get/SafeGet calls that find the attempt in
// core.building wait on its done channel and receive its terminal result
// instead of starting a new Build.
type buildAttempt struct {
	index int
	core  *containerCore

	// done is closed exactly once when the attempt reaches its terminal
	// state (success, build error, panic or cycle abortion).
	done buildingChan

	termMu    sync.Mutex
	finalized bool
	obj       interface{}
	err       error

	// waits is the set of attempts this attempt is synchronously blocked
	// waiting for because its Build function called Get/SafeGet and found
	// those attempts already in progress in another call.
	// All accesses are guarded by waitGraphMu.
	waits map[*buildAttempt]struct{}
}

// newBuildAttempt creates a fresh attempt for the given definition index.
// Each construction try gets its own attempt object, so a failed attempt can
// never poison a later explicit retrieval.
func newBuildAttempt(index int, core *containerCore) *buildAttempt {
	return &buildAttempt{
		index: index,
		core:  core,
		done:  make(buildingChan),
		waits: make(map[*buildAttempt]struct{}),
	}
}

// terminate records the terminal result and closes done exactly once.
// It returns true when this call performed the termination.
func (a *buildAttempt) terminate(obj interface{}, err error) bool {
	a.termMu.Lock()
	defer a.termMu.Unlock()

	if a.finalized {
		return false
	}

	a.finalized = true
	a.obj = obj
	a.err = err
	close(a.done)

	return true
}

// finish tears down the wait relationships of the attempt and records its
// terminal result. It is used by the owning call when its Build returns.
func (a *buildAttempt) finish(obj interface{}, err error) {
	waitGraphMu.Lock()
	a.waits = make(map[*buildAttempt]struct{})
	waitGraphMu.Unlock()

	a.terminate(obj, err)
}

// result returns the terminal result of the attempt.
func (a *buildAttempt) result() (interface{}, error) {
	a.termMu.Lock()
	defer a.termMu.Unlock()

	return a.obj, a.err
}

// isFinalized reports whether the attempt already reached a terminal state
// through cycle abortion before its owning Build call finished.
func (a *buildAttempt) isFinalized() bool {
	a.termMu.Lock()
	defer a.termMu.Unlock()

	return a.finalized
}

// waitGraphMu guards the wait edges stored in buildAttempt.waits and the
// cycle search. The critical sections only touch small in-memory maps; the
// Build functions are never executed while holding this mutex, and construction
// of unrelated services stays fully parallel.
var waitGraphMu sync.Mutex

// recordWaitEdge records that cur is waiting on target because a synchronous
// Get/SafeGet inside cur's Build found target already building.
//
// When the new edge closes a cycle in the dynamic wait graph, every attempt
// of the cycle is aborted with the same DependencyCycleError: their building
// slots are removed, their wait relationships are cleared and their done
// channels are closed. Every caller blocked on one of those attempts then
// receives the cycle reason. The returned error is non-nil only when the
// current call (cur) belongs to the detected cycle.
func recordWaitEdge(cur, target *buildAttempt) error {
	if cur == nil || target == nil || cur == target {
		return nil
	}

	waitGraphMu.Lock()
	cur.waits[target] = struct{}{}

	// The new edge cur -> target closes a cycle iff target can reach cur
	// through the edges already recorded.
	path := findWaitPathLocked(target, cur)
	waitGraphMu.Unlock()

	if path == nil {
		return nil
	}

	cycleWalk := make([]*buildAttempt, 0, len(path)+1)
	cycleWalk = append(cycleWalk, cur)
	cycleWalk = append(cycleWalk, path...) // path starts at target and ends at cur

	cycleErr := newDependencyCycleError(cycleWalk)
	abortCycle(cycleWalk, cycleErr)

	return cycleErr
}

// findWaitPathLocked returns a path from start to end following wait edges,
// including both endpoints. It returns nil when end is not reachable.
// The caller must hold waitGraphMu.
func findWaitPathLocked(start, end *buildAttempt) []*buildAttempt {
	if start == end {
		return []*buildAttempt{start}
	}

	parent := make(map[*buildAttempt]*buildAttempt)
	visited := map[*buildAttempt]struct{}{start: {}}
	queue := []*buildAttempt{start}

	for len(queue) > 0 {
		a := queue[0]
		queue = queue[1:]

		for next := range a.waits {
			if _, ok := visited[next]; ok {
				continue
			}

			visited[next] = struct{}{}
			parent[next] = a

			if next == end {
				path := []*buildAttempt{end}
				for p := parent[end]; p != nil; p = parent[p] {
					path = append([]*buildAttempt{p}, path...)
					if p == start {
						break
					}
				}
				return path
			}

			queue = append(queue, next)
		}
	}

	return nil
}

// abortCycle removes the active building slots of the cycle attempts (only
// when the slot still points at the attempt), clears their wait edges and
// terminates all of them with the cycle error. This retires the whole
// construction try: failed attempts are not cached and a later explicit
// Get/SafeGet starts a fresh attempt.
func abortCycle(cycle []*buildAttempt, cycleErr error) {
	for _, a := range cycle {
		a.core.m.Lock()
		if a.core.building[a.index] == a {
			a.core.building[a.index] = nil
		}
		a.core.m.Unlock()
	}

	waitGraphMu.Lock()
	for _, a := range cycle {
		a.waits = make(map[*buildAttempt]struct{})
	}
	waitGraphMu.Unlock()

	for _, a := range cycle {
		a.terminate(nil, cycleErr)
	}
}

// newDependencyCycleError builds the public cycle error from an ordered walk
// of build attempts.
func newDependencyCycleError(cycle []*buildAttempt) *DependencyCycleError {
	services := make([]CycleService, 0, len(cycle))

	for _, a := range cycle {
		services = append(services, CycleService{
			Index: a.index,
			Name:  a.core.definitions[a.index].Name,
			Scope: a.core.definitions[a.index].Scope,
		})
	}

	return &DependencyCycleError{Cycle: services}
}

// formatCycleError builds the error for a recursive cycle detected on a single
// synchronous call chain through the Container builtList. This preserves the
// existing synchronous cycle detection while making the reason recognizable
// with errors.Is(..., ErrDependencyCycle) and adding the owning scopes.
func formatCycleError(ctn Container, index int) error {
	cycle := make([]CycleService, 0, len(ctn.builtList)+1)

	for _, builtIndex := range ctn.builtList {
		cycle = append(cycle, CycleService{
			Index: builtIndex,
			Name:  ctn.core.definitions[builtIndex].Name,
			Scope: ctn.core.definitions[builtIndex].Scope,
		})
	}

	cycle = append(cycle, CycleService{
		Index: index,
		Name:  ctn.core.definitions[index].Name,
		Scope: ctn.core.definitions[index].Scope,
	})

	return &DependencyCycleError{Cycle: cycle}
}
