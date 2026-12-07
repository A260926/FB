package vm

import (
	"errors"
	"fmt"
	"sync"
	"sync/atomic"

	"github.com/expr-lang/expr/builtin"
	"github.com/expr-lang/expr/file"
)

// ErrContinuationConsumed is returned when a Continuation is resumed more
// than once (or concurrently). A continuation represents exactly one
// suspended host call and can be resolved at most once; after a successful
// resume the run may produce a fresh Continuation for the next suspension.
var ErrContinuationConsumed = errors.New("expr: continuation has already been consumed")

// suspendSignal is the control-flow panic used to leave the bytecode loop at
// a suspendable host call while keeping the whole VM state alive.
type suspendSignal struct {
	state *suspensionState
}

// suspensionState captures everything needed to resume after a suspended host
// call. The VM itself keeps the stack, scopes, variables, ip and memory
// counter; this only adds the application token and the call-site location
// used when a resumed error must be attributed.
type suspensionState struct {
	token any
	loc   file.Location
}

// suspend is called by an OpCallSuspend* handler when the host returned a
// Suspend marker. It records the call site (vm.ip already points past the
// call opcode) and unwinds the loop via suspendSignal.
func (vm *VM) suspend(program *Program, marker *builtin.Suspend) {
	loc := file.Location{}
	if vm.ip-1 < len(program.locations) {
		loc = program.locations[vm.ip-1]
	}
	panic(suspendSignal{state: &suspensionState{
		token: marker.Token,
		loc:   loc,
	}})
}

// Outcome is the result of driving a suspendable run one segment: either a
// final Value, a terminal Err, or a live Continuation when execution is
// paused at a host call. Exactly one of the three is set.
type Outcome struct {
	Value        any
	Err          error
	Continuation *Continuation
}

// Continuation is a paused execution at one suspendable host call. Token is
// the application-defined token returned by the host; the engine never
// interprets it. Resume delivers the host result (or an error) and continues
// immediately after the suspended call, returning the next Outcome (which may
// be another Continuation when the same rule suspends again).
type Continuation struct {
	// Token is the application request token from the Suspend marker.
	Token any

	run   *SuspendRun
	state *suspensionState
	// used is 0 until Resume claims the continuation once; accessed via
	// atomic.CompareAndSwapInt32 so concurrent duplicate resumes are safe.
	used int32
}

// Resume resolves the suspended call with value (success) or cause (failure).
// If cause is non-nil it takes precedence and terminates the run with an
// error bound to the original host call site; errors.Is/As preserve the
// identity of cause.
//
// A continuation can be consumed exactly once. A second call, including a
// concurrent duplicate, returns an Outcome whose Err wraps
// ErrContinuationConsumed and never touches the VM again.
func (c *Continuation) Resume(value any, cause error) *Outcome {
	if !atomic.CompareAndSwapInt32(&c.used, 0, 1) {
		return &Outcome{Err: ErrContinuationConsumed}
	}
	return c.run.resume(c.state, value, cause)
}

// SuspendRun is one execution of a Program that may call suspendable host
// functions. It owns a single VM whose state (operand stack, predicate
// scopes and cursors, let-bound variables, instruction pointer and memory
// counter) lives across all Start/Resume segments, so a Program may be run
// through several independent SuspendRun values interleaved without sharing
// iteration state.
type SuspendRun struct {
	*VM

	program *Program
	env     any

	// mu serializes segments of this run. Different SuspendRun values have
	// their own lock and VM and can be driven interleaved from any goroutine.
	mu sync.Mutex
}

// NewSuspendRun creates a suspendable execution of program with env. The
// embedded VM may be configured before Start (for example MemoryBudget);
// otherwise the default memory budget is applied on Start.
func NewSuspendRun(program *Program, env any) *SuspendRun {
	return &SuspendRun{
		VM:      &VM{},
		program: program,
		env:     env,
	}
}

// Start begins execution from the first bytecode. It returns the final
// value, a terminal error, or the first Continuation.
func (r *SuspendRun) Start() *Outcome {
	r.mu.Lock()
	defer r.mu.Unlock()
	r.VM.reset(r.program)
	return r.drive(nil, nil, nil)
}

// resume runs the next segment after a continuation was consumed.
func (r *SuspendRun) resume(state *suspensionState, value any, cause error) *Outcome {
	r.mu.Lock()
	defer r.mu.Unlock()
	return r.drive(state, value, cause)
}

// drive executes one bytecode segment. For a resume with a successful value
// the value is pushed as the result of the suspended call; for a resumed
// error it is converted to a located file.Error at the suspended call site
// without running any further bytecode.
func (r *SuspendRun) drive(state *suspensionState, value any, cause error) *Outcome {
	vm := r.VM
	program := r.program

	if cause != nil {
		return &Outcome{Err: locatedResumeError(program, state.loc, cause)}
	}
	if state != nil {
		// The call's arguments were already consumed and the host call ran
		// once; this is the single result handed to the suspended call.
		vm.push(value)
	}

	var result any
	var signal *suspendSignal
	var panicErr error

	func() {
		defer func() {
			if rec := recover(); rec != nil {
				if sig, ok := rec.(suspendSignal); ok {
					signal = &sig
					return
				}
				panicErr = vm.panicError(program, rec)
			}
		}()
		result, _ = vm.loop(program, r.env)
	}()

	if panicErr != nil {
		return &Outcome{Err: panicErr}
	}
	if signal != nil {
		return &Outcome{Continuation: &Continuation{
			Token: signal.state.token,
			run:   r,
			state: signal.state,
		}}
	}
	return &Outcome{Value: result}
}

// locatedResumeError builds the same location-bound error the VM would
// produce if the suspended host call had returned cause directly: the
// file.Error points at the call instruction in the original expression and
// wraps cause, preserving errors.Is/As identity.
func locatedResumeError(program *Program, loc file.Location, cause error) error {
	f := &file.Error{
		Location: loc,
		Message:  fmt.Sprintf("%v", cause),
	}
	f.Wrap(cause)
	return f.Bind(program.source)
}
