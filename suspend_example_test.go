package expr_test

import (
	"fmt"

	"github.com/expr-lang/expr"
)

// ExampleSuspendFunction demonstrates explicit suspension of a host
// function. The host hands a request token to the application event loop via
// expr.Suspend; expr.Start returns a Continuation, and Resume delivers the
// answer exactly at the suspended call. The expression is never re-run and no
// goroutine is blocked waiting.
func ExampleSuspendFunction() {
	type request struct {
		Kind string
		N    int
	}

	markCalls, lookupCalls := 0, 0

	// mark is registered as suspendable but returns a normal result
	// directly; its result participates in the rest of the expression
	// exactly like an ordinary expr.Function.
	mark := func(args ...any) (any, *expr.Suspend, error) {
		markCalls++
		return args[0], nil, nil
	}

	// lookup always suspends and returns an application-defined token.
	lookup := func(args ...any) (any, *expr.Suspend, error) {
		n := args[0].(int)
		lookupCalls++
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

	// Start returns (final value, error, continuation). While suspended the
	// value and error are nil and the continuation is non-nil.
	value, err, cont := expr.Start(program, nil)
	if err != nil {
		panic(err)
	}

	// Drive the continuation chain. A single rule may suspend many times;
	// each Resume returns the next continuation or the final outcome.
	for cont != nil {
		req := cont.Token.(request)

		// In a real application the token would be handed to the event loop
		// (an HTTP request, a queue, a future). Here the "response" is the
		// deterministic business answer 2*n for the requested number.
		answer := 2 * req.N

		value, err, cont = cont.Resume(answer, nil)
		if err != nil {
			panic(err)
		}
	}

	fmt.Printf("result=%d markCalls=%d lookupCalls=%d\n", value, markCalls, lookupCalls)
	// Output: result=22 markCalls=1 lookupCalls=3
}
