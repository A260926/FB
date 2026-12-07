// Package di_test contains the concurrent cycle regression tests.
//
// These tests drive real goroutines and real Container/SafeGet/Get calls and
// assert through taskcheck.C. They only use the Go standard library together
// with github.com/sarulabs/di/v2 and its taskcheck helper.
package di_test

import (
	"errors"
	"fmt"
	"reflect"
	"strings"
	"sync/atomic"
	"testing"
	"time"

	di "github.com/sarulabs/di/v2"
	"github.com/sarulabs/di/v2/task_support/taskcheck"
)

// ---------------------------------------------------------------------------
// Shared test fixtures
// ---------------------------------------------------------------------------

type ccService struct {
	Name string
	Peer interface{}
}

type ccHub struct {
	L1 *ccService
	L2 *ccService
}

type retBase struct {
	ID string
}

type retA struct {
	Base *retBase
	B    *retB
}

type retB struct {
	Base *retBase
	A    *retA
}

type retBoom struct {
	BuildNo int32
}

type retPanic struct{}

type sibService struct {
	ID int32
}

type reqCycService struct {
	Name string
	Peer interface{}
}

type subService struct{}

type parOneService struct {
	Name string
}

type parTwoService struct {
	Name string
}

// ccResult is the outcome of one asynchronous Get/SafeGet call.
type ccResult struct {
	label string
	obj   interface{}
	err   error
}

// launchSafeGet runs ctn.SafeGet in a goroutine and sends the result on out.
func launchSafeGet(ctn di.Container, key interface{}, label string, out chan<- ccResult) {
	go func() {
		obj, err := ctn.SafeGet(key)
		out <- ccResult{label: label, obj: obj, err: err}
	}()
}

// launchGet runs ctn.Get in a goroutine, turning a panic into an error result
// so that both retrieval entries can be observed with the same helpers.
func launchGet(ctn di.Container, key interface{}, label string, out chan<- ccResult) {
	go func() {
		defer func() {
			if r := recover(); r != nil {
				if panicErr, ok := r.(error); ok {
					out <- ccResult{label: label, err: panicErr}
					return
				}
				out <- ccResult{label: label, err: fmt.Errorf("Get panicked with %v", r)}
			}
		}()

		obj := ctn.Get(key)
		out <- ccResult{label: label, obj: obj}
	}()
}

// collectCCResults waits for exactly n results, failing the task check when a
// call does not return in time (which would indicate a waiting channel deadlock).
func collectCCResults(c *taskcheck.C, out <-chan ccResult, n int) []ccResult {
	results := make([]ccResult, 0, n)

	for i := 0; i < n; i++ {
		select {
		case r := <-out:
			results = append(results, r)
		case <-time.After(10 * time.Second):
			c.Check(false, "timed out waiting for construction result %d/%d (got %d)", i+1, n, len(results))
			return results
		}
	}

	return results
}

// waitSignal waits for a factory rendezvous signal.
func waitSignal(c *taskcheck.C, ch <-chan struct{}, what string) {
	select {
	case <-ch:
	case <-time.After(10 * time.Second):
		c.Check(false, "timed out waiting for %s", what)
	}
}

// waitRendezvous gives freshly launched waiter goroutines time to reach the
// attempt wait inside the container while the gated factories are held.
func waitRendezvous() {
	time.Sleep(200 * time.Millisecond)
}

// checkCycleCCResult asserts that a result is a recognizable dependency cycle
// mentioning every expected service and its owning scope.
func checkCycleCCResult(c *taskcheck.C, r ccResult, scope string, names ...string) {
	c.Check(r.err != nil, "%s: expected a cycle error but got object=%v err=<nil>", r.label, r.obj)
	if r.err == nil {
		return
	}

	c.Check(errors.Is(r.err, di.ErrDependencyCycle),
		"%s: errors.Is(%v, ErrDependencyCycle) = false", r.label, r.err)

	var cycleErr *di.DependencyCycleError
	c.Check(errors.As(r.err, &cycleErr),
		"%s: error %v is not a *di.DependencyCycleError", r.label, r.err)

	msg := r.err.Error()
	c.Check(strings.Contains(msg, scope),
		"%s: cycle message %q does not mention scope %q", r.label, msg, scope)

	for _, name := range names {
		c.Check(strings.Contains(msg, name),
			"%s: cycle message %q does not mention service %q", r.label, msg, name)
	}
}

// addDef is a small helper that records definition registration failures.
func addDef(c *taskcheck.C, b *di.EnhancedBuilder, def *di.Def) {
	c.Check(b.Add(def) == nil, "Add(%s) failed", def.Name)
}

// deleteContainers deletes containers in leaf-first order and records errors.
func deleteContainers(c *taskcheck.C, ctns ...di.Container) {
	for i, ctn := range ctns {
		c.Check(ctn.Delete() == nil, "Delete container #%d failed (closed=%v)", i, ctn.IsClosed())
	}
}

// ---------------------------------------------------------------------------
// TestConcurrentCycles: two-party / three-party dynamic cycles, both Get and
// SafeGet entries, and a non-cycle fan-in with parallel independent factories.
// ---------------------------------------------------------------------------

func TestConcurrentCycles(t *testing.T) {
	taskcheck.Run(t, func(c *taskcheck.C) {
		// ----- 1. Two-party App cycle started from two Request containers,
		//          all entries use SafeGet. This is the headline scenario:
		//          r1 gets App A, r2 gets App B; after both Builds entered,
		//          A waits on B and B waits on A through the received Container.
		{
			b, err := di.NewEnhancedBuilder()
			c.Check(err == nil, "NewEnhancedBuilder: %v", err)

			var buildsA, buildsB atomic.Int32
			enteredA := make(chan struct{}, 1)
			enteredB := make(chan struct{}, 1)
			gate := make(chan struct{})

			addDef(c, b, &di.Def{
				Name: "ccA", Scope: di.App,
				Build: func(ctn di.Container) (interface{}, error) {
					buildsA.Add(1)
					enteredA <- struct{}{}
					<-gate

					peer, err := ctn.SafeGet("ccB")
					if err != nil {
						return nil, err
					}
					return &ccService{Name: "ccA", Peer: peer}, nil
				},
			})
			addDef(c, b, &di.Def{
				Name: "ccB", Scope: di.App,
				Build: func(ctn di.Container) (interface{}, error) {
					buildsB.Add(1)
					enteredB <- struct{}{}
					<-gate

					peer, err := ctn.SafeGet("ccA")
					if err != nil {
						return nil, err
					}
					return &ccService{Name: "ccB", Peer: peer}, nil
				},
			})

			app, err := b.Build()
			c.Check(err == nil, "Build app: %v", err)

			r1, err := app.SubContainer()
			c.Check(err == nil, "SubContainer r1: %v", err)
			r2, err := app.SubContainer()
			c.Check(err == nil, "SubContainer r2: %v", err)

			out := make(chan ccResult, 2)
			launchSafeGet(r1, "ccA", "request-1 SafeGet ccA", out)
			launchSafeGet(r2, "ccB", "request-2 SafeGet ccB", out)

			waitSignal(c, enteredA, "ccA Build entered")
			waitSignal(c, enteredB, "ccB Build entered")
			close(gate) // Both builds are inside their factories: release the mutual waits.

			results := collectCCResults(c, out, 2)
			for _, r := range results {
				checkCycleCCResult(c, r, di.App, "ccA", "ccB")
			}
			c.Check(buildsA.Load() == 1, "ccA Build calls=%d want exactly 1", buildsA.Load())
			c.Check(buildsB.Load() == 1, "ccB Build calls=%d want exactly 1", buildsB.Load())

			deleteContainers(c, r1, r2, app)
		}

		// ----- 2. Two-party cycle with Get on the outer calls AND Get inside
		//          the factories (panic style on every entry).
		{
			b, err := di.NewEnhancedBuilder()
			c.Check(err == nil, "NewEnhancedBuilder: %v", err)

			var buildsA, buildsB atomic.Int32
			enteredA := make(chan struct{}, 1)
			enteredB := make(chan struct{}, 1)
			gate := make(chan struct{})

			addDef(c, b, &di.Def{
				Name: "ggA", Scope: di.App,
				Build: func(ctn di.Container) (interface{}, error) {
					buildsA.Add(1)
					enteredA <- struct{}{}
					<-gate
					return &ccService{Name: "ggA", Peer: ctn.Get("ggB")}, nil
				},
			})
			addDef(c, b, &di.Def{
				Name: "ggB", Scope: di.App,
				Build: func(ctn di.Container) (interface{}, error) {
					buildsB.Add(1)
					enteredB <- struct{}{}
					<-gate
					return &ccService{Name: "ggB", Peer: ctn.Get("ggA")}, nil
				},
			})

			app, err := b.Build()
			c.Check(err == nil, "Build app: %v", err)
			r1, err := app.SubContainer()
			c.Check(err == nil, "SubContainer r1: %v", err)
			r2, err := app.SubContainer()
			c.Check(err == nil, "SubContainer r2: %v", err)

			out := make(chan ccResult, 2)
			launchGet(r1, "ggA", "request-1 Get ggA", out)
			launchGet(r2, "ggB", "request-2 Get ggB", out)

			waitSignal(c, enteredA, "ggA Build entered")
			waitSignal(c, enteredB, "ggB Build entered")
			close(gate)

			results := collectCCResults(c, out, 2)
			for _, r := range results {
				checkCycleCCResult(c, r, di.App, "ggA", "ggB")
			}
			c.Check(buildsA.Load() == 1, "ggA Build calls=%d want exactly 1", buildsA.Load())
			c.Check(buildsB.Load() == 1, "ggB Build calls=%d want exactly 1", buildsB.Load())

			deleteContainers(c, r1, r2, app)
		}

		// ----- 3. Mixed entries: outer SafeGet, but the factories use Get.
		//          The panic inside the factory must survive buildObject's
		//          recovery and stay recognizable through the outer SafeGet.
		{
			b, err := di.NewEnhancedBuilder()
			c.Check(err == nil, "NewEnhancedBuilder: %v", err)

			var buildsA, buildsB atomic.Int32
			enteredA := make(chan struct{}, 1)
			enteredB := make(chan struct{}, 1)
			gate := make(chan struct{})

			addDef(c, b, &di.Def{
				Name: "mxA", Scope: di.App,
				Build: func(ctn di.Container) (interface{}, error) {
					buildsA.Add(1)
					enteredA <- struct{}{}
					<-gate
					return &ccService{Name: "mxA", Peer: ctn.Get("mxB")}, nil
				},
			})
			addDef(c, b, &di.Def{
				Name: "mxB", Scope: di.App,
				Build: func(ctn di.Container) (interface{}, error) {
					buildsB.Add(1)
					enteredB <- struct{}{}
					<-gate
					return &ccService{Name: "mxB", Peer: ctn.Get("mxA")}, nil
				},
			})

			app, err := b.Build()
			c.Check(err == nil, "Build app: %v", err)
			r1, err := app.SubContainer()
			c.Check(err == nil, "SubContainer r1: %v", err)
			r2, err := app.SubContainer()
			c.Check(err == nil, "SubContainer r2: %v", err)

			out := make(chan ccResult, 2)
			launchSafeGet(r1, "mxA", "request-1 SafeGet mxA (factory Get)", out)
			launchSafeGet(r2, "mxB", "request-2 SafeGet mxB (factory Get)", out)

			waitSignal(c, enteredA, "mxA Build entered")
			waitSignal(c, enteredB, "mxB Build entered")
			close(gate)

			results := collectCCResults(c, out, 2)
			for _, r := range results {
				checkCycleCCResult(c, r, di.App, "mxA", "mxB")
			}
			c.Check(buildsA.Load() == 1, "mxA Build calls=%d want exactly 1", buildsA.Load())
			c.Check(buildsB.Load() == 1, "mxB Build calls=%d want exactly 1", buildsB.Load())

			deleteContainers(c, r1, r2, app)
		}

		// ----- 4. Three-service ring: triA -> triB -> triC -> triA.
		{
			b, err := di.NewEnhancedBuilder()
			c.Check(err == nil, "NewEnhancedBuilder: %v", err)

			var buildsA, buildsB, buildsC atomic.Int32
			entered := make(chan struct{}, 3)
			gate := make(chan struct{})

			addDef(c, b, &di.Def{
				Name: "triA", Scope: di.App,
				Build: func(ctn di.Container) (interface{}, error) {
					buildsA.Add(1)
					entered <- struct{}{}
					<-gate
					peer, err := ctn.SafeGet("triB")
					if err != nil {
						return nil, err
					}
					return &ccService{Name: "triA", Peer: peer}, nil
				},
			})
			addDef(c, b, &di.Def{
				Name: "triB", Scope: di.App,
				Build: func(ctn di.Container) (interface{}, error) {
					buildsB.Add(1)
					entered <- struct{}{}
					<-gate
					peer, err := ctn.SafeGet("triC")
					if err != nil {
						return nil, err
					}
					return &ccService{Name: "triB", Peer: peer}, nil
				},
			})
			addDef(c, b, &di.Def{
				Name: "triC", Scope: di.App,
				Build: func(ctn di.Container) (interface{}, error) {
					buildsC.Add(1)
					entered <- struct{}{}
					<-gate
					peer, err := ctn.SafeGet("triA")
					if err != nil {
						return nil, err
					}
					return &ccService{Name: "triC", Peer: peer}, nil
				},
			})

			app, err := b.Build()
			c.Check(err == nil, "Build app: %v", err)
			r1, err := app.SubContainer()
			c.Check(err == nil, "SubContainer r1: %v", err)
			r2, err := app.SubContainer()
			c.Check(err == nil, "SubContainer r2: %v", err)
			r3, err := app.SubContainer()
			c.Check(err == nil, "SubContainer r3: %v", err)

			out := make(chan ccResult, 3)
			launchSafeGet(r1, "triA", "request-1 triA", out)
			launchSafeGet(r2, "triB", "request-2 triB", out)
			launchSafeGet(r3, "triC", "request-3 triC", out)

			for i := 0; i < 3; i++ {
				waitSignal(c, entered, fmt.Sprintf("tri ring Build #%d entered", i+1))
			}
			close(gate)

			results := collectCCResults(c, out, 3)
			for _, r := range results {
				checkCycleCCResult(c, r, di.App, "triA", "triB", "triC")
			}
			c.Check(buildsA.Load() == 1, "triA Build calls=%d want 1", buildsA.Load())
			c.Check(buildsB.Load() == 1, "triB Build calls=%d want 1", buildsB.Load())
			c.Check(buildsC.Load() == 1, "triC Build calls=%d want 1", buildsC.Load())

			deleteContainers(c, r1, r2, r3, app)
		}

		// ----- 5. Independent slow factories must stay parallel: both Builds
		//          are entered and blocked on the same gate before it opens.
		{
			b, err := di.NewEnhancedBuilder()
			c.Check(err == nil, "NewEnhancedBuilder: %v", err)

			var buildsOne, buildsTwo atomic.Int32
			enteredOne := make(chan struct{}, 1)
			enteredTwo := make(chan struct{}, 1)
			gate := make(chan struct{})

			addDef(c, b, &di.Def{
				Name: "parOne", Scope: di.App, Is: []reflect.Type{reflect.TypeOf((*parOneService)(nil))},
				Build: func(ctn di.Container) (interface{}, error) {
					buildsOne.Add(1)
					enteredOne <- struct{}{}
					<-gate
					return &parOneService{Name: "parOne"}, nil
				},
			})
			addDef(c, b, &di.Def{
				Name: "parTwo", Scope: di.App, Is: []reflect.Type{reflect.TypeOf((*parTwoService)(nil))},
				Build: func(ctn di.Container) (interface{}, error) {
					buildsTwo.Add(1)
					enteredTwo <- struct{}{}
					<-gate
					return &parTwoService{Name: "parTwo"}, nil
				},
			})

			app, err := b.Build()
			c.Check(err == nil, "Build app: %v", err)

			out := make(chan ccResult, 2)
			launchSafeGet(app, "parOne", "parOne", out)
			waitSignal(c, enteredOne, "parOne Build entered")
			launchSafeGet(app, "parTwo", "parTwo", out)
			waitSignal(c, enteredTwo, "parTwo Build entered")

			// Both slow factories are concurrently parked at the gate. A
			// global construction lock or serial Build execution would make
			// the second entered signal impossible before the gate opens.
			close(gate)

			results := collectCCResults(c, out, 2)
			for _, r := range results {
				c.Check(r.err == nil, "%s: unexpected error %v", r.label, r.err)
				c.Check(r.obj != nil, "%s: nil object", r.label)
			}
			c.Check(buildsOne.Load() == 1, "parOne Build calls=%d want 1", buildsOne.Load())
			c.Check(buildsTwo.Load() == 1, "parTwo Build calls=%d want 1", buildsTwo.Load())

			// reflect.Type entry keeps returning the same cached instance.
			byType, err := app.SafeGet(reflect.TypeOf((*parOneService)(nil)))
			c.Check(err == nil, "SafeGet by reflect.Type parOne: %v", err)
			first := results[0].obj
			if results[1].label == "parOne" {
				first = results[1].obj
			}
			c.Check(byType == first, "reflect.Type lookup must return the cached parOne instance")
			c.Check(buildsOne.Load() == 1, "type lookup must not rebuild parOne")

			c.Check(app.Delete() == nil, "delete app")
		}

		// ----- 6. Non-cycle fan-in: hub waits on two independently gated
		//          leaves while extra concurrent callers singleflight them.
		{
			b, err := di.NewEnhancedBuilder()
			c.Check(err == nil, "NewEnhancedBuilder: %v", err)

			var leaf1Builds, leaf2Builds atomic.Int32
			enteredLeaf1 := make(chan struct{}, 1)
			enteredLeaf2 := make(chan struct{}, 1)
			gateLeaf1 := make(chan struct{})
			gateLeaf2 := make(chan struct{})

			addDef(c, b, &di.Def{
				Name: "fanLeaf1", Scope: di.App,
				Build: func(ctn di.Container) (interface{}, error) {
					leaf1Builds.Add(1)
					enteredLeaf1 <- struct{}{}
					<-gateLeaf1
					return &ccService{Name: "fanLeaf1"}, nil
				},
			})
			addDef(c, b, &di.Def{
				Name: "fanLeaf2", Scope: di.App,
				Build: func(ctn di.Container) (interface{}, error) {
					leaf2Builds.Add(1)
					enteredLeaf2 <- struct{}{}
					<-gateLeaf2
					return &ccService{Name: "fanLeaf2"}, nil
				},
			})
			addDef(c, b, &di.Def{
				Name: "fanHub", Scope: di.App,
				Build: func(ctn di.Container) (interface{}, error) {
					l1, err := ctn.SafeGet("fanLeaf1")
					if err != nil {
						return nil, err
					}
					l2, err := ctn.SafeGet("fanLeaf2")
					if err != nil {
						return nil, err
					}
					return &ccHub{L1: l1.(*ccService), L2: l2.(*ccService)}, nil
				},
			})

			app, err := b.Build()
			c.Check(err == nil, "Build app: %v", err)

			hubOut := make(chan ccResult, 1)
			launchSafeGet(app, "fanHub", "fanHub", hubOut)

			waitSignal(c, enteredLeaf1, "fanLeaf1 entered inside hub Build")

			// Extra callers attach to the in-progress leaf1 attempt.
			leafOut := make(chan ccResult, 4)
			launchSafeGet(app, "fanLeaf1", "leaf1-waiter-1", leafOut)
			launchSafeGet(app, "fanLeaf1", "leaf1-waiter-2", leafOut)
			waitRendezvous()
			close(gateLeaf1)

			// The hub then builds/waits leaf2.
			waitSignal(c, enteredLeaf2, "fanLeaf2 entered inside hub Build")
			launchSafeGet(app, "fanLeaf2", "leaf2-waiter-1", leafOut)
			launchSafeGet(app, "fanLeaf2", "leaf2-waiter-2", leafOut)
			waitRendezvous()
			close(gateLeaf2)

			hubResults := collectCCResults(c, hubOut, 1)
			c.Check(len(hubResults) == 1 && hubResults[0].err == nil,
				"fanHub must succeed without a cycle: %+v", hubResults)
			var hub *ccHub
			if len(hubResults) == 1 {
				hub, _ = hubResults[0].obj.(*ccHub)
				c.Check(hub != nil, "fanHub object type %T", hubResults[0].obj)
				if hub != nil {
					c.Check(hub.L1 != nil && hub.L1.Name == "fanLeaf1", "hub.L1 = %+v", hub.L1)
					c.Check(hub.L2 != nil && hub.L2.Name == "fanLeaf2", "hub.L2 = %+v", hub.L2)
				}
			}

			leafResults := collectCCResults(c, leafOut, 4)
			for _, r := range leafResults {
				c.Check(r.err == nil, "%s: unexpected error %v", r.label, r.err)
				s, ok := r.obj.(*ccService)
				c.Check(ok && s != nil, "%s: unexpected object %#v", r.label, r.obj)
				if hub != nil && ok {
					switch s.Name {
					case "fanLeaf1":
						c.Check(s == hub.L1, "%s did not receive the single flight leaf1 instance", r.label)
					case "fanLeaf2":
						c.Check(s == hub.L2, "%s did not receive the single flight leaf2 instance", r.label)
					}
				}
			}

			c.Check(leaf1Builds.Load() == 1, "fanLeaf1 Build calls=%d want 1", leaf1Builds.Load())
			c.Check(leaf2Builds.Load() == 1, "fanLeaf2 Build calls=%d want 1", leaf2Builds.Load())

			// A later explicit lookup is served from the success cache.
			cached1, err := app.SafeGet("fanLeaf1")
			c.Check(err == nil, "cached fanLeaf1: %v", err)
			if hub != nil {
				c.Check(cached1 == hub.L1, "post-success lookup must return the cached leaf1")
			}
			c.Check(leaf1Builds.Load() == 1, "cached lookup must not rebuild fanLeaf1")

			c.Check(app.Delete() == nil, "delete app")
		}
	})
}

// ---------------------------------------------------------------------------
// TestAttemptRetirement: a failed construction try is scoped to that attempt.
// Cycle, ordinary Build error and panic all wake the exact waiters with the
// same failure, do not make waiters rebuild, and allow a later explicit retry.
// Successfully built common dependencies stay owned by their scope and are
// closed exactly once when the scope is deleted.
// ---------------------------------------------------------------------------

func TestAttemptRetirement(t *testing.T) {
	taskcheck.Run(t, func(c *taskcheck.C) {
		// ----- 1. Switch-controlled A/B mutual wait after a barrier, plus
		//          extra waiters on both services. The whole round exits with
		//          the cycle reason; after switching the dependency off, an
		//          explicit retry succeeds and the common App dependency is
		//          reused and closed once.
		{
			b, err := di.NewEnhancedBuilder()
			c.Check(err == nil, "NewEnhancedBuilder: %v", err)

			var cycleOn atomic.Bool
			cycleOn.Store(true)

			var buildsA, buildsB, buildsBase atomic.Int32
			var closesA, closesB, closesBase atomic.Int32
			var baseInstance atomic.Pointer[retBase]

			enteredA := make(chan struct{}, 2)
			enteredB := make(chan struct{}, 2)
			gate := make(chan struct{})

			addDef(c, b, &di.Def{
				Name: "rtA", Scope: di.App,
				Build: func(ctn di.Container) (interface{}, error) {
					buildsA.Add(1)
					enteredA <- struct{}{}
					<-gate

					baseObj, err := ctn.SafeGet("rtBase")
					if err != nil {
						return nil, err
					}
					base := baseObj.(*retBase)
					baseInstance.Store(base)

					if cycleOn.Load() {
						peer, err := ctn.SafeGet("rtB")
						if err != nil {
							return nil, err
						}
						return &retA{Base: base, B: peer.(*retB)}, nil
					}
					return &retA{Base: base}, nil
				},
				Close: func(obj interface{}) error {
					closesA.Add(1)
					return nil
				},
			})
			addDef(c, b, &di.Def{
				Name: "rtB", Scope: di.App,
				Build: func(ctn di.Container) (interface{}, error) {
					buildsB.Add(1)
					enteredB <- struct{}{}
					<-gate

					baseObj, err := ctn.SafeGet("rtBase")
					if err != nil {
						return nil, err
					}
					base := baseObj.(*retBase)
					baseInstance.Store(base)

					if cycleOn.Load() {
						peer, err := ctn.SafeGet("rtA")
						if err != nil {
							return nil, err
						}
						return &retB{Base: base, A: peer.(*retA)}, nil
					}
					return &retB{Base: base}, nil
				},
				Close: func(obj interface{}) error {
					closesB.Add(1)
					return nil
				},
			})
			addDef(c, b, &di.Def{
				Name: "rtBase", Scope: di.App,
				Build: func(ctn di.Container) (interface{}, error) {
					buildsBase.Add(1)
					return &retBase{ID: "common-base"}, nil
				},
				Close: func(obj interface{}) error {
					closesBase.Add(1)
					return nil
				},
			})

			app, err := b.Build()
			c.Check(err == nil, "Build app: %v", err)
			r1, err := app.SubContainer()
			c.Check(err == nil, "SubContainer r1: %v", err)
			r2, err := app.SubContainer()
			c.Check(err == nil, "SubContainer r2: %v", err)

			out := make(chan ccResult, 4)
			launchSafeGet(r1, "rtA", "ring r1 rtA", out)
			launchSafeGet(r2, "rtB", "ring r2 rtB", out)

			waitSignal(c, enteredA, "rtA Build entered")
			waitSignal(c, enteredB, "rtB Build entered")

			// Extra callers waiting on the same two attempts must be broadcast
			// the same failure when the cycle is aborted.
			launchSafeGet(app, "rtA", "extra waiter rtA", out)
			launchSafeGet(app, "rtB", "extra waiter rtB", out)
			waitRendezvous()

			close(gate)

			results := collectCCResults(c, out, 4)
			for _, r := range results {
				checkCycleCCResult(c, r, di.App, "rtA", "rtB")
			}

			// The failed round ran each factory exactly once: attached waiters
			// did not wake up and re-execute Build.
			c.Check(buildsA.Load() == 1, "round 1 rtA Build calls=%d want 1", buildsA.Load())
			c.Check(buildsB.Load() == 1, "round 1 rtB Build calls=%d want 1", buildsB.Load())
			c.Check(buildsBase.Load() == 1, "common rtBase Build calls=%d want 1", buildsBase.Load())

			// Switch the mutual dependency off and explicitly retry.
			cycleOn.Store(false)

			retryAObj, err := app.SafeGet("rtA")
			c.Check(err == nil, "explicit retry rtA after cycle: %v", err)
			retryBObj, err := app.SafeGet("rtB")
			c.Check(err == nil, "explicit retry rtB after cycle: %v", err)

			retryA, okA := retryAObj.(*retA)
			retryB, okB := retryBObj.(*retB)
			c.Check(okA && retryA != nil, "retry rtA object type %T", retryAObj)
			c.Check(okB && retryB != nil, "retry rtB object type %T", retryBObj)

			c.Check(buildsA.Load() == 2, "retry rtA Build calls=%d want 2", buildsA.Load())
			c.Check(buildsB.Load() == 2, "retry rtB Build calls=%d want 2", buildsB.Load())
			c.Check(buildsBase.Load() == 1, "common rtBase rebuilt %d times, want 1 (successful dep survives)", buildsBase.Load())

			base := baseInstance.Load()
			c.Check(base != nil && base.ID == "common-base", "captured common base=%v", base)
			if retryA != nil && base != nil {
				c.Check(retryA.Base == base, "retried rtA must reuse the original App-scoped rtBase instance")
			}
			if retryB != nil && base != nil {
				c.Check(retryB.Base == base, "retried rtB must reuse the original App-scoped rtBase instance")
			}
			if retryA != nil {
				c.Check(retryA.B == nil, "switch off: retried rtA must not hold rtB")
			}
			if retryB != nil {
				c.Check(retryB.A == nil, "switch off: retried rtB must not hold rtA")
			}

			// Release after all Get calls have ended. Sibling request
			// containers own no objects here; deleting them must not close
			// App instances. Deleting the App scope closes only the actually
			// successful instances, each exactly once.
			c.Check(r1.Delete() == nil, "delete request r1")
			c.Check(r2.Delete() == nil, "delete request r2")
			c.Check(app.Delete() == nil, "delete app")

			c.Check(closesBase.Load() == 1, "rtBase Close calls=%d want exactly 1", closesBase.Load())
			c.Check(closesA.Load() == 1, "rtA Close calls=%d want exactly 1 (only the retried instance)", closesA.Load())
			c.Check(closesB.Load() == 1, "rtB Close calls=%d want exactly 1 (only the retried instance)", closesB.Load())
		}

		// ----- 2. Ordinary Build error: the owner and two waiters all receive
		//          the same attempt failure; waiters do not rebuild; an
		//          explicit retry after the factory starts succeeding works.
		{
			b, err := di.NewEnhancedBuilder()
			c.Check(err == nil, "NewEnhancedBuilder: %v", err)

			var shouldFail atomic.Bool
			shouldFail.Store(true)
			var builds atomic.Int32
			var closes atomic.Int32
			entered := make(chan struct{}, 1)
			gate := make(chan struct{})

			addDef(c, b, &di.Def{
				Name: "rtBoom", Scope: di.App,
				Build: func(ctn di.Container) (interface{}, error) {
					no := builds.Add(1)
					entered <- struct{}{}
					<-gate
					if shouldFail.Load() {
						return nil, errors.New("rtBoom deliberate build failure")
					}
					return &retBoom{BuildNo: no}, nil
				},
				Close: func(obj interface{}) error {
					closes.Add(1)
					return nil
				},
			})

			app, err := b.Build()
			c.Check(err == nil, "Build app: %v", err)

			out := make(chan ccResult, 3)
			launchSafeGet(app, "rtBoom", "boom owner", out)
			waitSignal(c, entered, "rtBoom Build entered")
			launchSafeGet(app, "rtBoom", "boom waiter-1", out)
			launchSafeGet(app, "rtBoom", "boom waiter-2", out)
			waitRendezvous()
			close(gate)

			results := collectCCResults(c, out, 3)
			for _, r := range results {
				c.Check(r.err != nil && strings.Contains(r.err.Error(), "rtBoom deliberate build failure"),
					"%s: expected broadcast build failure, got %v", r.label, r.err)
				c.Check(r.obj == nil, "%s: failed attempt must not return an object", r.label)
			}
			c.Check(builds.Load() == 1, "failed rtBoom Build calls=%d want 1 (waiters must not rebuild)", builds.Load())

			shouldFail.Store(false)
			obj, err := app.SafeGet("rtBoom")
			c.Check(err == nil, "explicit retry rtBoom: %v", err)
			boom, ok := obj.(*retBoom)
			c.Check(ok && boom != nil && boom.BuildNo == 2, "retried rtBoom=%#v", obj)
			c.Check(builds.Load() == 2, "rtBoom Build calls=%d want 2 after explicit retry", builds.Load())

			cached, err := app.SafeGet("rtBoom")
			c.Check(err == nil && cached == obj, "successful rtBoom must be cached")
			c.Check(builds.Load() == 2, "cached rtBoom lookup rebuilt: %d calls", builds.Load())

			c.Check(app.Delete() == nil, "delete app")
			c.Check(closes.Load() == 1, "rtBoom Close calls=%d want 1", closes.Load())
		}

		// ----- 3. Panic inside a Build is recovered, broadcast to waiters,
		//          retires the attempt and can be retried explicitly.
		{
			b, err := di.NewEnhancedBuilder()
			c.Check(err == nil, "NewEnhancedBuilder: %v", err)

			var panicOn atomic.Bool
			panicOn.Store(true)
			var builds atomic.Int32
			var closes atomic.Int32
			entered := make(chan struct{}, 1)
			gate := make(chan struct{})

			addDef(c, b, &di.Def{
				Name: "rtPanic", Scope: di.App,
				Build: func(ctn di.Container) (interface{}, error) {
					builds.Add(1)
					entered <- struct{}{}
					<-gate
					if panicOn.Load() {
						panic("rtPanic deliberate panic")
					}
					return &retPanic{}, nil
				},
				Close: func(obj interface{}) error {
					closes.Add(1)
					return nil
				},
			})

			app, err := b.Build()
			c.Check(err == nil, "Build app: %v", err)

			out := make(chan ccResult, 3)
			launchSafeGet(app, "rtPanic", "panic owner", out)
			waitSignal(c, entered, "rtPanic Build entered")
			launchSafeGet(app, "rtPanic", "panic waiter-1", out)
			launchSafeGet(app, "rtPanic", "panic waiter-2", out)
			waitRendezvous()
			close(gate)

			results := collectCCResults(c, out, 3)
			for _, r := range results {
				c.Check(r.err != nil, "%s: expected panic-derived error", r.label)
				if r.err != nil {
					msg := r.err.Error()
					c.Check(strings.Contains(msg, "build function panicked"),
						"%s: panic error %q lacks recovery wording", r.label, msg)
					c.Check(strings.Contains(msg, "rtPanic deliberate panic"),
						"%s: panic error %q lacks original panic message", r.label, msg)
				}
			}
			c.Check(builds.Load() == 1, "panicking rtPanic Build calls=%d want 1", builds.Load())

			panicOn.Store(false)
			obj, err := app.SafeGet("rtPanic")
			c.Check(err == nil, "explicit retry rtPanic: %v", err)
			_, ok := obj.(*retPanic)
			c.Check(ok, "retried rtPanic object type %T", obj)
			c.Check(builds.Load() == 2, "rtPanic Build calls=%d want 2 after retry", builds.Load())

			c.Check(app.Delete() == nil, "delete app")
			c.Check(closes.Load() == 1, "rtPanic Close calls=%d want 1", closes.Load())
		}
	})
}

// ---------------------------------------------------------------------------
// TestScopeCycleIsolation: wait graphs and build slots are scoped to the
// actual container core. Sibling Request containers building same-named
// Request definitions must not wait on each other or be reported as a cycle;
// identical Request cycles running in both siblings are detected per core;
// SubRequest lookup still works; close counts reflect successful instances.
// ---------------------------------------------------------------------------

func TestScopeCycleIsolation(t *testing.T) {
	taskcheck.Run(t, func(c *taskcheck.C) {
		b, err := di.NewEnhancedBuilder()
		c.Check(err == nil, "NewEnhancedBuilder: %v", err)

		var sibBuilds atomic.Int32
		var sibCloses atomic.Int32
		sibEntered := make(chan struct{}, 2)
		sibGate := make(chan struct{})

		addDef(c, b, &di.Def{
			Name: "sibSame", Scope: di.Request,
			Build: func(ctn di.Container) (interface{}, error) {
				id := sibBuilds.Add(1)
				sibEntered <- struct{}{}
				<-sibGate
				return &sibService{ID: id}, nil
			},
			Close: func(obj interface{}) error {
				sibCloses.Add(1)
				return nil
			},
		})

		var rcABuilds, rcBBuilds atomic.Int32
		var rcACloses, rcBCloses atomic.Int32
		rcEntered := make(chan struct{}, 8)
		rcGate := make(chan struct{})

		addDef(c, b, &di.Def{
			Name: "reqCycA", Scope: di.Request,
			Build: func(ctn di.Container) (interface{}, error) {
				rcABuilds.Add(1)
				rcEntered <- struct{}{}
				<-rcGate
				peer, err := ctn.SafeGet("reqCycB")
				if err != nil {
					return nil, err
				}
				return &reqCycService{Name: "reqCycA", Peer: peer}, nil
			},
			Close: func(obj interface{}) error {
				rcACloses.Add(1)
				return nil
			},
		})
		addDef(c, b, &di.Def{
			Name: "reqCycB", Scope: di.Request,
			Build: func(ctn di.Container) (interface{}, error) {
				rcBBuilds.Add(1)
				rcEntered <- struct{}{}
				<-rcGate
				peer, err := ctn.SafeGet("reqCycA")
				if err != nil {
					return nil, err
				}
				return &reqCycService{Name: "reqCycB", Peer: peer}, nil
			},
			Close: func(obj interface{}) error {
				rcBCloses.Add(1)
				return nil
			},
		})

		var subBuilds, subCloses atomic.Int32
		subDef := &di.Def{
			Name: "subOnly", Scope: di.SubRequest,
			Is: []reflect.Type{reflect.TypeOf((*subService)(nil))},
			Build: func(ctn di.Container) (interface{}, error) {
				subBuilds.Add(1)
				return &subService{}, nil
			},
			Close: func(obj interface{}) error {
				subCloses.Add(1)
				return nil
			},
		}
		addDef(c, b, subDef)

		app, err := b.Build()
		c.Check(err == nil, "Build app: %v", err)

		r1, err := app.SubContainer()
		c.Check(err == nil, "SubContainer r1: %v", err)
		r2, err := app.SubContainer()
		c.Check(err == nil, "SubContainer r2: %v", err)
		sub, err := r1.SubContainer()
		c.Check(err == nil, "SubContainer sub: %v", err)

		c.Check(app.Scope() == di.App, "app scope=%q", app.Scope())
		c.Check(r1.Scope() == di.Request && r2.Scope() == di.Request,
			"request scopes: r1=%q r2=%q", r1.Scope(), r2.Scope())
		c.Check(sub.Scope() == di.SubRequest, "sub scope=%q", sub.Scope())

		// ----- 1. Same-named Request definition built concurrently in two
		//          sibling containers: independent attempts, no mutual wait
		//          and no false cycle.
		{
			out := make(chan ccResult, 2)
			launchSafeGet(r1, "sibSame", "r1 sibSame", out)
			launchSafeGet(r2, "sibSame", "r2 sibSame", out)

			waitSignal(c, sibEntered, "r1 sibSame entered")
			waitSignal(c, sibEntered, "r2 sibSame entered")
			close(sibGate)

			results := collectCCResults(c, out, 2)
			var s1, s2 *sibService
			for _, r := range results {
				c.Check(r.err == nil, "%s: unexpected error %v", r.label, r.err)
				s, ok := r.obj.(*sibService)
				c.Check(ok && s != nil, "%s: unexpected object %#v", r.label, r.obj)
				if r.label == "r1 sibSame" {
					s1 = s
				} else {
					s2 = s
				}
			}
			c.Check(s1 != nil && s2 != nil && s1 != s2,
				"sibling Request containers must own distinct instances: s1=%p s2=%p", s1, s2)
			c.Check(sibBuilds.Load() == 2, "sibSame Build calls=%d want 2 (one per sibling core)", sibBuilds.Load())
		}

		// ----- 2. The same Request A/B cycle runs concurrently inside both
		//          sibling cores. Each core must detect its own ring and the
		//          two rings must not be merged into one cross-sibling cycle.
		{
			out := make(chan ccResult, 4)
			launchSafeGet(r1, "reqCycA", "r1 reqCycA", out)
			launchSafeGet(r1, "reqCycB", "r1 reqCycB", out)
			launchSafeGet(r2, "reqCycA", "r2 reqCycA", out)
			launchSafeGet(r2, "reqCycB", "r2 reqCycB", out)

			for i := 0; i < 4; i++ {
				waitSignal(c, rcEntered, fmt.Sprintf("request cycle Build #%d entered", i+1))
			}
			close(rcGate)

			results := collectCCResults(c, out, 4)
			for _, r := range results {
				checkCycleCCResult(c, r, di.Request, "reqCycA", "reqCycB")
			}
			c.Check(rcABuilds.Load() == 2, "reqCycA Build calls=%d want 2 (one attempt per sibling)", rcABuilds.Load())
			c.Check(rcBBuilds.Load() == 2, "reqCycB Build calls=%d want 2 (one attempt per sibling)", rcBBuilds.Load())
		}

		// ----- 3. SubRequest lookup through name, Def and reflect.Type.
		subByName, err := sub.SafeGet("subOnly")
		c.Check(err == nil, "SubRequest SafeGet by name: %v", err)
		subByDef, err := sub.SafeGet(subDef)
		c.Check(err == nil, "SubRequest SafeGet by Def: %v", err)
		subByType, err := sub.SafeGet(reflect.TypeOf((*subService)(nil)))
		c.Check(err == nil, "SubRequest SafeGet by reflect.Type: %v", err)
		c.Check(subBuilds.Load() == 1, "subOnly Build calls=%d want 1", subBuilds.Load())
		c.Check(subByName == subByDef && subByDef == subByType,
			"name/Def/type entries must return the same SubRequest instance")

		// ----- 4. Leaf-first deletion and exact close counts. Failed cycle
		//          attempts never registered objects, so their Close funcs
		//          must not run; the two sibling instances and the SubRequest
		//          instance are each closed once.
		c.Check(sub.Delete() == nil, "delete subrequest container")
		c.Check(subCloses.Load() == 1, "subOnly Close calls=%d want 1", subCloses.Load())

		c.Check(r1.Delete() == nil, "delete request container r1")
		c.Check(r2.Delete() == nil, "delete request container r2")
		c.Check(sibCloses.Load() == 2, "sibSame Close calls=%d want 2 (one per sibling)", sibCloses.Load())

		c.Check(rcACloses.Load() == 0, "failed reqCycA Close calls=%d want 0 (no empty instance registered)", rcACloses.Load())
		c.Check(rcBCloses.Load() == 0, "failed reqCycB Close calls=%d want 0 (no empty instance registered)", rcBCloses.Load())

		c.Check(app.Delete() == nil, "delete app container")
		c.Check(sibCloses.Load() == 2, "sibSame Close count changed to %d after app delete", sibCloses.Load())
		c.Check(subCloses.Load() == 1, "subOnly Close count changed to %d after app delete", subCloses.Load())
		c.Check(rcACloses.Load() == 0 && rcBCloses.Load() == 0,
			"failed cycle services closed: A=%d B=%d, want 0", rcACloses.Load(), rcBCloses.Load())
	})
}
