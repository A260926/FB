package expr

import (
	"fmt"
	"reflect"

	"github.com/expr-lang/expr/builtin"
	"github.com/expr-lang/expr/conf"
	"github.com/expr-lang/expr/vm"
)

// Suspend is the marker returned by a SuspendFunction to request an explicit
// suspension of the expression execution. Token is application data that
// identifies the pending request; the Expr engine neither inspects nor
// transports it. The token is exposed on the Continuation returned by
// Start and passed back to the application when the continuation is resumed.
type Suspend = builtin.Suspend

// SuspendFunc is the host function signature for suspendable functions
// registered with SuspendFunction. See builtin.SuspendFunc for the contract.
type SuspendFunc = builtin.SuspendFunc

// ErrSuspendUnsupported is returned by Run (and vm.Run / (*vm.VM).Run) when
// the program contains suspendable host functions. The synchronous entry
// point rejects such a program before executing any host side effect; use
// Start to drive it instead.
var ErrSuspendUnsupported = vm.ErrSuspendUnsupported

// ErrContinuationConsumed is returned when a Continuation is resumed a second
// time or concurrently. Each continuation represents exactly one suspended
// host call and may be resolved once.
var ErrContinuationConsumed = vm.ErrContinuationConsumed

// SuspendFunction registers a host function that may suspend execution and
// hand the request to the application event loop, while keeping the ordinary
// synchronous Function option unchanged.
//
// The registered host has the signature
//
//	func(args ...any) (value any, suspend *expr.Suspend, err error)
//
// For every call it may either return a normal value (which participates in
// the rest of the expression exactly like a Function result), return a
// Suspend marker carrying an application Token (execution pauses at the
// call and Start/Resume yields a Continuation exposing the token), or return
// an error (attributed to the call site).
//
// As with Function, the optional types arguments declare the Go function
// signature used by the type checker to infer the business return value,
// for example new(func(int) int) or a concrete function value. The declared
// signature is independent of the variadic SuspendFunc implementation.
//
// Suspendable functions are never executed at compile time. Combining this
// option with ConstExpr for the same name is a configuration error reported
// by Compile.
func SuspendFunction(name string, fn SuspendFunc, types ...any) Option {
	return func(c *conf.Config) {
		ts := make([]reflect.Type, 0, len(types))
		for _, t := range types {
			t := reflect.TypeOf(t)
			if t.Kind() == reflect.Ptr {
				t = t.Elem()
			}
			if t.Kind() != reflect.Func {
				panic(fmt.Sprintf("expr: type of %s is not a function", name))
			}
			ts = append(ts, t)
		}
		if len(ts) == 0 {
			// Without a declared business signature the checker would see the
			// three-value SuspendFunc signature (which returns more than two
			// values). Default to the same variadic any->any nature that a
			// typeless Function gets.
			ts = append(ts, reflect.TypeOf(func(...any) any { return nil }))
		}
		c.Functions[name] = &builtin.Function{
			Name:    name,
			Suspend: fn,
			Types:   ts,
		}
	}
}

// Continuation is a paused execution of a Program that called a
// SuspendFunction and received a Suspend marker. Token is the application
// request token supplied by the host. The continuation preserves the full
// evaluation state: operands, let-bound variables, nested predicate loop
// cursors and the cumulative memory budget.
//
// A Continuation is consumed exactly once by Resume. Resuming it again (or
// resuming the same continuation concurrently) returns ErrContinuationConsumed
// and does not execute any further bytecode.
type Continuation struct {
	// Token is the application-defined token from the Suspend marker.
	Token any

	inner *vm.Continuation
}

// Resume delivers the result of the suspended host call and continues the
// expression immediately after that call. Pass a non-nil cause to fail the
// run at the original call site; the returned error preserves cause via
// errors.Is and points at the suspended call in the source expression.
//
// The returned triple is the next outcome:
//
//   - value != nil-ish / err == nil / cont == nil: the program finished with
//     value (use the first return);
//   - err != nil / cont == nil: the run terminated with err;
//   - cont != nil: the rule suspended again at another host call; drive the
//     new continuation the same way.
func (c *Continuation) Resume(value any, cause error) (any, error, *Continuation) {
	if c == nil || c.inner == nil {
		return nil, ErrContinuationConsumed, nil
	}
	outcome := c.inner.Resume(value, cause)
	return outcome.Value, outcome.Err, wrapContinuation(outcome.Continuation)
}

func wrapContinuation(c *vm.Continuation) *Continuation {
	if c == nil {
		return nil
	}
	return &Continuation{Token: c.Token, inner: c}
}

// Start executes a compiled Program that uses SuspendFunction registrations.
// It is the suspend-aware counterpart of Run:
//
//   - if the program completes without suspending, it returns (value, nil, nil);
//   - if a host call fails, it returns (nil, err, nil), with err bound to the
//     call site;
//   - if a host returns a Suspend marker, it returns (nil, nil, cont) where
//     cont.Token is the application token. Resolve cont with Resume; a single
//     rule may suspend any number of times by following the returned
//     continuation chain.
//
// Each Start call owns an independent execution state, so two runs of the
// same Program may be resumed interleaved without sharing loop cursors,
// variables or results.
func Start(program *vm.Program, env any) (any, error, *Continuation) {
	if program == nil {
		return nil, fmt.Errorf("program is nil"), nil
	}
	outcome := vm.NewSuspendRun(program, env).Start()
	return outcome.Value, outcome.Err, wrapContinuation(outcome.Continuation)
}
