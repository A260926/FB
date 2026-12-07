# Suspendable functions

Ordinary [`Function`](./functions.md) options call a host function synchronously: the call returns a value (or an error) and the VM keeps running on the same call stack. That is the right model for pure computation.

Some business rules need to ask the application's event loop for data — for example a query served outside the Expr engine. Blocking a goroutine for every waiting rule wastes resources, and re-running the whole expression after the answer arrives would re-evaluate arguments and side effects.

For those cases Expr provides **explicitly suspendable host functions**. A suspendable function can either return a normal result immediately or return a *suspend marker* carrying an application-defined **token**. The engine then pauses at that exact call, preserves the whole evaluation state, and hands a `Continuation` to the caller. The application resolves the continuation with the value or error later; execution resumes immediately after the suspended call. No goroutine is kept per waiting rule, and the expression bytecode is never re-run.

Suspension is opt-in per registered function. Existing `expr.Function` registrations and `expr.Run` semantics are unchanged.

## Registration

Register a suspendable function with [`expr.SuspendFunction`](https://pkg.go.dev/github.com/expr-lang/expr#SuspendFunction):

```go
func SuspendFunction(name string, fn SuspendFunc, types ...any) Option

type SuspendFunc func(args ...any) (value any, suspend *Suspend, err error)

type Suspend struct {
    Token any // application-defined request data; opaque to Expr
}
```

The implementation has the same variadic `args ...any` shape as a regular `Function`, but three possible outcomes:

| Return | Meaning |
| --- | --- |
| `value, nil, nil` | Normal direct result. The value participates in the rest of the expression exactly like a `Function` result. |
| `nil, &expr.Suspend{Token: t}, nil` | Suspend at this call. `t` is application data (a request id, a struct, a channel, …). The run returns a `Continuation` exposing the token. |
| `nil, nil, err` | The host call failed. The error is attributed to the call site and propagates like an error from a regular function. |

As with `expr.Function`, the optional `types` arguments declare the Go function signature the type checker uses to infer the business return value (and to check arguments):

```go
expr.SuspendFunction("lookup", lookup, new(func(int) int))
```

The declared signature is independent of the variadic `SuspendFunc` implementation, exactly as for `expr.Function` with `new(func(int) int)`.

## Start and resume

`expr.Start` is the suspend-aware counterpart of `expr.Run`:

```go
func Start(program *vm.Program, env any) (value any, err error, cont *Continuation)

type Continuation struct {
    Token any // the token from the Suspend marker
    // ...
}

func (c *Continuation) Resume(value any, cause error) (value any, err error, next *Continuation)
```

`Start` returns exactly one meaningful outcome:

- `value != nil` (or zero value with `err == nil && cont == nil`): the program finished; the first return is the final result;
- `err != nil && cont == nil`: the run terminated with an error;
- `cont != nil`: execution is paused at a host call; `cont.Token` is the application token.

Call `cont.Resume(answer, nil)` to deliver a successful result, or `cont.Resume(nil, cause)` to fail the suspended call. `Resume` returns the same triple: the final value, a terminal error, or the next continuation. A single rule may suspend any number of times — just follow the returned continuation chain.

### Complete example

The expression

```
let base = mark(10); base + sum(map([1, 2, 3], { lookup(#) }))
```

registers `mark` as a suspendable function that returns directly (`mark(10) == 10`), and `lookup` as a suspendable function that returns a token for each element of the `map`. Resuming the three lookups with `2`, `4`, and `6` gives `10 + (2 + 4 + 6) == 22`. `mark` and each `lookup` execute exactly once; the arguments and the nested predicate loop are preserved across the suspensions.

```go
package main

import (
	"fmt"

	"github.com/expr-lang/expr"
)

type request struct {
	Kind string
	N    int
}

func main() {
	markCalls, lookupCalls := 0, 0

	// mark is suspendable but always answers directly.
	mark := func(args ...any) (any, *expr.Suspend, error) {
		markCalls++
		return args[0], nil, nil
	}

	// lookup asks the application event loop for the value of n.
	lookup := func(args ...any) (any, *expr.Suspend, error) {
		n := args[0].(int)
		lookupCalls++
		// Token is application data. Expr never inspects, serializes or
		// sends it; it is returned verbatim on the Continuation.
		return nil, &expr.Suspend{Token: request{Kind: "lookup", N: n}}, nil
	}

	program, err := expr.Compile(
		`let base = mark(10); base + sum(map([1, 2, 3], { lookup(#) }))`,
		expr.SuspendFunction("mark", mark, new(func(int) int)),
		expr.SuspendFunction("lookup", lookup, new(func(int) int)),
	)
	if err != nil {
		panic(err)
	}

	value, err, cont := expr.Start(program, nil)
	if err != nil {
		panic(err)
	}

	for cont != nil {
		req := cont.Token.(request)

		// Hand req to your application event loop here (a query, an RPC,
		// a queue). When the answer arrives, resume the continuation.
		answer := 2 * req.N // request 1 -> 2, 2 -> 4, 3 -> 6

		value, err, cont = cont.Resume(answer, nil)
		if err != nil {
			panic(err)
		}
	}

	fmt.Printf("result=%d markCalls=%d lookupCalls=%d\n", value, markCalls, lookupCalls)
	// Output: result=22 markCalls=1 lookupCalls=3
}
```

The same flow is shipped as the runnable example `ExampleSuspendFunction` in `suspend_example_test.go`.

## Plain `expr.Run` is rejected

A compiled program that contains calls to suspendable functions **cannot** be driven by the synchronous API. Calling `expr.Run` (or `vm.Run` / `(*vm.VM).Run`) on such a program returns `expr.ErrSuspendUnsupported` **before any bytecode runs and therefore before any host function executes**:

```go
out, err := expr.Run(program, nil)
errors.Is(err, expr.ErrSuspendUnsupported) // true
// The suspend marker is never returned as the expression value, and the
// engine never blocks waiting for a host that might suspend.
```

This is deliberate: `Run` has no way to hand a continuation to the caller, so silently blocking would defeat the design, and treating a `Suspend` marker as a ordinary result would be a type-level lie. Use `expr.Start` (or `vm.NewSuspendRun`) for every program that registers `SuspendFunction`. Programs using only ordinary `expr.Function` keep the exact synchronous behavior.

## Errors delivered on resume

If the application resolves a request with an error, pass it as the `cause` argument:

```go
value, err, next := cont.Resume(nil, myRequestErr)
```

The run terminates with a bound `*file.Error` located at the original suspended call in the source expression (the same location a host-returned error gets). The original error is wrapped, so identity is preserved:

```go
errors.Is(err, myRequestErr) // true
var fileErr *file.Error
errors.As(err, &fileErr)    // true; fileErr.Line / fileErr.Column point at the call
```

After a terminal error no further bytecode executes, so later business functions in the expression are not called. A host that returns an error directly (third return value) behaves the same way through `Start`.

## One-shot continuations

A `Continuation` represents exactly one suspended host call and can be consumed **once**. A second `Resume` on the same continuation — including a concurrent duplicate from several goroutines — returns `expr.ErrContinuationConsumed` and never touches the VM again. The first successful resume may yield a brand-new continuation for the next suspension; that new continuation is an independent one-shot handle.

The engine itself starts no goroutines and contains no worker pool; concurrency is entirely the application's responsibility when it dispatches tokens to its event loop.

## State preservation and interleaved runs

Suspension exits the bytecode loop with the single VM still alive. On resume the engine pushes the delivered result as the call result and continues at the instruction after the call. Nothing already evaluated is re-run:

- evaluated arguments and prefixes stay consumed (the host call itself runs exactly once);
- operand-stack values of enclosing expressions remain on the stack;
- `let` bindings live in the VM variable slots;
- nested `map`/`filter`/`any` predicate scopes keep their iteration index, length, accumulator and typed slice cursors.

Each `expr.Start` (or `vm.NewSuspendRun`) owns its own VM. The compiled `*vm.Program` is immutable and shared safely, so two executions of the same program — for example two rules processing different environments — can be started and resumed interleaved without sharing iteration cursors, variables or results.

Short-circuiting is preserved exactly as in synchronous evaluation: a function on a branch that is not reached (`false && lookup(...)`, `true || lookup(...)`, or a `filter` predicate whose condition is false) is never called, whether the program runs with `expr.Start` or any optimizer setting.

## Memory budget

The VM memory counter belongs to the run and is **not** reset between resume segments, so the configured memory budget accumulates across all suspensions of one rule, matching the synchronous `MemoryBudget` semantics. The public `expr.Start` uses the default budget (`conf.DefaultMemoryBudget`). To set a custom budget, drive the lower-level runner from the `vm` package:

```go
run := vm.NewSuspendRun(program, env)
run.MemoryBudget = 10_000_000 // embedded *vm.VM field
outcome := run.Start()
// outcome.Continuation.Resume(...) returns *vm.Outcome
```

## Compilation and optimization

Suspendable host functions are **never executed at compile time**, under either `expr.Optimize(true)` (the default) or `expr.Optimize(false)`; compile-time call counters stay zero after `expr.Compile`. Both optimizer modes are covered by the suspend tests.

Marking the same name with `expr.ConstExpr` is a configuration conflict: `ConstExpr` asks the optimizer to evaluate the host at compile time, which is impossible for a function that may return a suspend marker. `expr.Compile` rejects the combination with a clear error before checking or optimizing the expression:

```
expr: ConstExpr("lookup") conflicts with SuspendFunction("lookup"): ...
```

Register the function with `expr.Function` instead if compile-time folding is desired.

## Scope

This feature adds no new expression syntax (there is no `await`), no network client and no background thread pool. It is a small explicit protocol between the Expr VM and the host application: the host returns a marker and token, the engine persists the continuation, and the application resolves it.
