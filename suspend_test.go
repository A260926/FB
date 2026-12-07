package expr_test

// suspend_test.go exercises explicit suspension of host functions registered
// with expr.SuspendFunction. The three groups mandated by the task are:
//
//   - TestSuspendSequence: the canonical
//     `let base = mark(10); base + sum(map([1, 2, 3], { lookup(#) }))`
//     sequence, with mark returning directly and lookup suspending three
//     times; asserts the 22 result, exact side-effect counts, the
//     synchronous Run unsupported error and compile-time non-execution,
//     under both optimizer settings.
//   - TestSuspendPredicates: nested map/filter/any predicate state, two
//     interleaved runs of the SAME Program, and short-circuit skipping.
//   - TestSuspendFailure: resumed error identity and call-site location,
//     halt after a failure, one-shot continuations (sequential and
//     concurrent duplicate resumes), the ConstExpr conflict and the
//     cumulative memory budget across suspensions.

import (
	"errors"
	"fmt"
	"reflect"
	"strings"
	"sync"
	"sync/atomic"
	"testing"

	"github.com/expr-lang/expr"
	"github.com/expr-lang/expr/file"
	"github.com/expr-lang/expr/task_support/taskcheck"
	"github.com/expr-lang/expr/vm"
)

// ---- shared test helpers -------------------------------------------------

// tok is the application-defined request token carried by suspend markers.
// The engine treats it as opaque data.
type tok struct {
	Kind string
	N    int
	Name string
}

func deepEqual(c *taskcheck.C, got, want any, msg string, args ...any) {
	if !reflect.DeepEqual(got, want) {
		c.Check(false, msg+" | got %#v, want %#v", append(args, got, want)...)
		return
	}
	c.Check(true, msg, args...)
}

// countingHost records calls and the integer arguments seen by a suspendable
// host. Counters are atomic so the concurrent duplicate-resume test is safe.
type countingHost struct {
	markCalls   int64
	lookupCalls int64
	keepCalls   int64
	probeCalls  int64
	flakyCalls  int64
	boomCalls   int64
	firstCalls  int64
	secondCalls int64
	onceCalls   int64
	budgetCalls int64
	afterCalls  int64
	conflict    int64
	fourCalls   int64
	echoCalls   int64

	mu       sync.Mutex
	intArgs  []int
	markArgs []any
	fourArgs []int
	echoArgs []any
}

func (h *countingHost) recordInt(n int) {
	h.mu.Lock()
	h.intArgs = append(h.intArgs, n)
	h.mu.Unlock()
}

// mark mirrors the baseline example: it is registered as suspendable but
// returns its argument directly on every call (the direct-return path).
func (h *countingHost) mark(args ...any) (any, *expr.Suspend, error) {
	atomic.AddInt64(&h.markCalls, 1)
	h.mu.Lock()
	h.markArgs = append(h.markArgs, args[0])
	h.mu.Unlock()
	return args[0], nil, nil
}

// lookup suspends with a token naming the looked-up number.
func (h *countingHost) lookup(args ...any) (any, *expr.Suspend, error) {
	n := args[0].(int)
	atomic.AddInt64(&h.lookupCalls, 1)
	h.recordInt(n)
	return nil, &expr.Suspend{Token: tok{Kind: "lookup", N: n}}, nil
}

func (h *countingHost) keep(args ...any) (any, *expr.Suspend, error) {
	n := args[0].(int)
	atomic.AddInt64(&h.keepCalls, 1)
	h.recordInt(n)
	return nil, &expr.Suspend{Token: tok{Kind: "keep", N: n}}, nil
}

func (h *countingHost) probe(args ...any) (any, *expr.Suspend, error) {
	n := args[0].(int)
	atomic.AddInt64(&h.probeCalls, 1)
	h.recordInt(n)
	return nil, &expr.Suspend{Token: tok{Kind: "probe", N: n}}, nil
}

func (h *countingHost) gated(args ...any) (any, *expr.Suspend, error) {
	n := args[0].(int)
	atomic.AddInt64(&h.keepCalls, 1)
	h.recordInt(n)
	return nil, &expr.Suspend{Token: tok{Kind: "gated", N: n}}, nil
}

func (h *countingHost) flaky(args ...any) (any, *expr.Suspend, error) {
	atomic.AddInt64(&h.flakyCalls, 1)
	return nil, &expr.Suspend{Token: tok{Kind: "flaky", N: args[0].(int)}}, nil
}

func (h *countingHost) boom(args ...any) (any, *expr.Suspend, error) {
	atomic.AddInt64(&h.boomCalls, 1)
	return nil, nil, errDirectBoom
}

func (h *countingHost) first(args ...any) (any, *expr.Suspend, error) {
	atomic.AddInt64(&h.firstCalls, 1)
	return nil, &expr.Suspend{Token: tok{Kind: "first", Name: "first"}}, nil
}

func (h *countingHost) second(args ...any) (any, *expr.Suspend, error) {
	atomic.AddInt64(&h.secondCalls, 1)
	return nil, &expr.Suspend{Token: tok{Kind: "second", Name: "second"}}, nil
}

func (h *countingHost) once(args ...any) (any, *expr.Suspend, error) {
	atomic.AddInt64(&h.onceCalls, 1)
	return nil, &expr.Suspend{Token: tok{Kind: "once"}}, nil
}

func (h *countingHost) budgetWait(args ...any) (any, *expr.Suspend, error) {
	n := args[0].(int)
	atomic.AddInt64(&h.budgetCalls, 1)
	h.recordInt(n)
	return nil, &expr.Suspend{Token: tok{Kind: "budget", N: n}}, nil
}

// after is a plain synchronous Function used to prove the run stops after a
// resumed error.
func (h *countingHost) after(args ...any) (any, error) {
	atomic.AddInt64(&h.afterCalls, 1)
	return 7, nil
}

func (h *countingHost) conflictFn(args ...any) (any, *expr.Suspend, error) {
	atomic.AddInt64(&h.conflict, 1)
	return args[0], nil, nil
}

// four is a four-argument suspendable host: calls with argc >= 4 use the
// generic OpLoadSuspendFunc + OpCallSuspendN path.
func (h *countingHost) four(args ...any) (any, *expr.Suspend, error) {
	vals := make([]int, len(args))
	for i, a := range args {
		vals[i] = a.(int)
	}
	atomic.AddInt64(&h.fourCalls, 1)
	h.mu.Lock()
	h.fourArgs = append(h.fourArgs, vals...)
	h.mu.Unlock()
	return nil, &expr.Suspend{Token: tok{Kind: "four", N: len(args)}}, nil
}

// echo is a typeless suspendable registration (no declared Go signature);
// it returns its last argument directly through the generic call path.
func (h *countingHost) echo(args ...any) (any, *expr.Suspend, error) {
	atomic.AddInt64(&h.echoCalls, 1)
	h.mu.Lock()
	h.echoArgs = append(h.echoArgs, args...)
	h.mu.Unlock()
	return args[len(args)-1], nil, nil
}

var (
	errResumeBoom = errors.New("resumed host request failed")
	errDirectBoom = errors.New("direct host failure")
)

func intsLogged(h *countingHost) []int {
	h.mu.Lock()
	defer h.mu.Unlock()
	out := make([]int, len(h.intArgs))
	copy(out, h.intArgs)
	return out
}

func anyMarks(h *countingHost) []any {
	h.mu.Lock()
	defer h.mu.Unlock()
	out := make([]any, len(h.markArgs))
	copy(out, h.markArgs)
	return out
}

// driveChain follows a continuation chain with a caller-supplied resolver.
// It returns the final value, terminal error and every token seen.
func driveChain(c *taskcheck.C, first *expr.Continuation, resolve func(t tok, step int) (any, error)) (any, error, []tok) {
	var tokens []tok
	cont := first
	var value any
	step := 0
	for cont != nil {
		t, ok := cont.Token.(tok)
		if !ok {
			c.Check(false, "unexpected continuation token type %T", cont.Token)
			return nil, fmt.Errorf("bad token"), tokens
		}
		tokens = append(tokens, t)
		rv, cause := resolve(t, step)
		var err error
		value, err, cont = cont.Resume(rv, cause)
		if err != nil {
			return value, err, tokens
		}
		step++
	}
	return value, nil, tokens
}

// ---- TestSuspendSequence --------------------------------------------------

const canonicalSequence = `let base = mark(10); base + sum(map([1, 2, 3], { lookup(#) }))`

func TestSuspendSequence(t *testing.T) {
	taskcheck.Run(t, func(c *taskcheck.C) {
		for _, optimized := range []bool{false, true} {
			label := fmt.Sprintf("optimized=%v", optimized)
			h := &countingHost{}
			opts := []expr.Option{
				expr.Optimize(optimized),
				expr.SuspendFunction("mark", h.mark, new(func(int) int)),
				expr.SuspendFunction("lookup", h.lookup, new(func(int) int)),
			}
			program, err := expr.Compile(canonicalSequence, opts...)
			c.Check(err == nil, "Compile canonical sequence %s: %v", label, err)
			if err != nil {
				continue
			}

			// Compilation must not execute either host function.
			c.Check(atomic.LoadInt64(&h.markCalls) == 0, "mark executed at compile time %s", label)
			c.Check(atomic.LoadInt64(&h.lookupCalls) == 0, "lookup executed at compile time %s", label)

			// Plain Run on a suspend-capable program fails up front, before
			// any host side effect, and never returns a marker as a value.
			guard := &countingHost{}
			guardProg, gerr := expr.Compile(canonicalSequence,
				expr.Optimize(optimized),
				expr.SuspendFunction("mark", guard.mark, new(func(int) int)),
				expr.SuspendFunction("lookup", guard.lookup, new(func(int) int)),
			)
			c.Check(gerr == nil, "Compile guard program %s: %v", label, gerr)
			guardOut, guardErr := expr.Run(guardProg, nil)
			c.Check(errors.Is(guardErr, expr.ErrSuspendUnsupported),
				"expr.Run must return ErrSuspendUnsupported %s, got %v", label, guardErr)
			c.Check(guardOut == nil, "expr.Run must not return a value for suspend program %s", label)
			c.Check(atomic.LoadInt64(&guard.markCalls) == 0 && atomic.LoadInt64(&guard.lookupCalls) == 0,
				"expr.Run executed host side effects before unsupported error %s", label)

			// Suspend-aware start: mark(10) returns directly; the first
			// suspension is lookup(1).
			result, startErr, cont := expr.Start(program, nil)
			c.Check(startErr == nil, "Start %s error: %v", label, startErr)
			c.Check(cont != nil, "Start %s must return a continuation", label)
			c.Check(result == nil, "suspended Start must not yield a final value %s", label)

			var seen []int
			final, driveErr, tokens := driveChain(c, cont, func(t tok, step int) (any, error) {
				c.Check(t.Kind == "lookup", "sequence token kind %s", label)
				seen = append(seen, t.N)
				// The application resolves requests 1,2,3 with 2,4,6.
				return 2 * t.N, nil
			})
			c.Check(driveErr == nil, "drive chain %s error: %v", label, driveErr)
			deepEqual(c, seen, []int{1, 2, 3}, "lookup argument order %s", label)
			deepEqual(c, tokens, []tok{
				{Kind: "lookup", N: 1},
				{Kind: "lookup", N: 2},
				{Kind: "lookup", N: 3},
			}, "continuation token sequence %s", label)
			// base=mark(10)=10; sum of resumed lookup results = 2+4+6 = 12;
			// 10 + 12 = 22.
			deepEqual(c, final, 22, "canonical result %s", label)

			// Each host ran exactly once per required call site.
			c.Check(atomic.LoadInt64(&h.markCalls) == 1, "mark call count %s", label)
			c.Check(atomic.LoadInt64(&h.lookupCalls) == 3, "lookup call count %s", label)
			deepEqual(c, intsLogged(h), []int{1, 2, 3}, "lookup args once each %s", label)
			deepEqual(c, anyMarks(h), []any{10}, "mark received 10 once %s", label)

			// argc >= 4 takes the generic OpLoadSuspendFunc +
			// OpCallSuspendN path; all four evaluated arguments must arrive
			// at the host and the single resume must continue past the call.
			h4 := &countingHost{}
			fourProg, ferr := expr.Compile(`four(1, 2, 3, 4)`,
				expr.Optimize(optimized),
				expr.SuspendFunction("four", h4.four, new(func(int, int, int, int) int)),
			)
			c.Check(ferr == nil, "compile four-arg %s: %v", label, ferr)
			if ferr == nil {
				c.Check(strings.Contains(fourProg.Disassemble(), "OpCallSuspendN"),
					"disassembly should show the generic suspend call %s", label)
				fv, fe, fc := expr.Start(fourProg, nil)
				c.Check(fe == nil && fc != nil, "four-arg start suspends %s: err=%v", label, fe)
				if fc != nil {
					c.Check(fc.Token.(tok).Kind == "four" && fc.Token.(tok).N == 4,
						"four-arg token carries arg count %s", label)
					fv, fe, fc = fc.Resume(100, nil)
					c.Check(fe == nil && fc == nil && fv == 100,
						"four-arg resume yields 100 %s: v=%#v err=%v cont=%v", label, fv, fe, fc != nil)
				}
				c.Check(atomic.LoadInt64(&h4.fourCalls) == 1, "four called once %s", label)
				h4.mu.Lock()
				fourArgs := append([]int(nil), h4.fourArgs...)
				h4.mu.Unlock()
				deepEqual(c, fourArgs, []int{1, 2, 3, 4}, "four received all args in order %s", label)
			}

			// A registration without a declared Go signature defaults to
			// variadic any -> any; the direct return must flow through the
			// same generic call path as a normal result.
			he := &countingHost{}
			echoProg, eerr := expr.Compile(`echo(1, 2, 3, 4)`,
				expr.Optimize(optimized),
				expr.SuspendFunction("echo", he.echo),
			)
			c.Check(eerr == nil, "compile typeless echo %s: %v", label, eerr)
			if eerr == nil {
				ev, ee, ec := expr.Start(echoProg, nil)
				c.Check(ee == nil && ec == nil, "typeless direct call completes %s: err=%v cont=%v", label, ee, ec != nil)
				c.Check(ev == 4, "typeless echo returns last arg 4 %s: got %#v", label, ev)
				c.Check(atomic.LoadInt64(&he.echoCalls) == 1, "echo called once %s", label)
				he.mu.Lock()
				echoArgs := append([]any(nil), he.echoArgs...)
				he.mu.Unlock()
				deepEqual(c, echoArgs, []any{1, 2, 3, 4}, "echo received all args %s", label)
			}
		}
	})
}

// ---- TestSuspendPredicates ------------------------------------------------

// interleaveRun is one execution of a shared Program driven one suspension
// at a time.
type interleaveRun struct {
	name     string
	cont     *expr.Continuation
	result   any
	err      error
	tokens   []int
	finished bool
}

func startInterleave(c *taskcheck.C, name string, program *vm.Program, env map[string]any) *interleaveRun {
	value, err, cont := expr.Start(program, env)
	c.Check(err == nil, "[%s] Start error: %v", name, err)
	return &interleaveRun{name: name, cont: cont, result: value, err: err}
}

func (r *interleaveRun) step(c *taskcheck.C, policy func(n int) any) {
	if r.finished {
		return
	}
	if r.cont == nil {
		r.finished = true
		return
	}
	t, ok := r.cont.Token.(tok)
	if !ok {
		c.Check(false, "[%s] unexpected token type %T", r.name, r.cont.Token)
		r.finished = true
		return
	}
	r.tokens = append(r.tokens, t.N)
	value, err, next := r.cont.Resume(policy(t.N), nil)
	if err != nil {
		r.err = err
		r.finished = true
		c.Check(false, "[%s] Resume error: %v", r.name, err)
		return
	}
	r.result = value
	r.cont = next
	if next == nil {
		r.finished = true
	}
}

func interleave(c *taskcheck.C, a, b *interleaveRun, pa, pb func(n int) any) {
	for !a.finished || !b.finished {
		if !a.finished {
			a.step(c, pa)
		}
		if !b.finished {
			b.step(c, pb)
		}
		// Progress guard: a step that neither suspends nor finishes would
		// loop forever; step() always transitions.
		if a.cont == nil && b.cont == nil {
			break
		}
	}
}

func TestSuspendPredicates(t *testing.T) {
	taskcheck.Run(t, func(c *taskcheck.C) {
		for _, optimized := range []bool{false, true} {
			label := fmt.Sprintf("optimized=%v", optimized)

			// 1) Nested map + filter predicates, one Program executed twice
			//    with different environments and interleaved resumes.
			h := &countingHost{}
			mapFilterExpr := `map(groups, { filter(#, { keep(#) }) })`
			prog, err := expr.Compile(mapFilterExpr,
				expr.Optimize(optimized),
				expr.Env(map[string]any{"groups": [][]int{}}),
				expr.SuspendFunction("keep", h.keep, new(func(int) bool)),
			)
			c.Check(err == nil, "compile map/filter %s: %v", label, err)
			if err == nil {
				a := startInterleave(c, "A", prog, map[string]any{
					"groups": [][]int{{1, 2, 3}, {4, 5}},
				})
				b := startInterleave(c, "B", prog, map[string]any{
					"groups": [][]int{{2, 4}, {6, 8, 9}},
				})
				// Both runs use the same oddness policy; the interleaving
				// order below is deterministic because we alternate A,B.
				policy := func(n int) any { return n%2 == 1 }
				interleave(c, a, b, policy, policy)

				c.Check(a.err == nil, "run A error %s: %v", label, a.err)
				c.Check(b.err == nil, "run B error %s: %v", label, b.err)
				deepEqual(c, a.tokens, []int{1, 2, 3, 4, 5}, "A filter iteration tokens %s", label)
				deepEqual(c, b.tokens, []int{2, 4, 6, 8, 9}, "B filter iteration tokens %s", label)
				deepEqual(c, a.result, []any{[]any{1, 3}, []any{5}}, "A nested map/filter result %s", label)
				deepEqual(c, b.result, []any{[]any{}, []any{9}}, "B nested map/filter result %s", label)
				// The shared host saw the strictly alternating call order
				// produced by the interleaved drives; separate VM cursors
				// mean no cursor/result cross-talk.
				deepEqual(c, intsLogged(h), []int{1, 2, 2, 4, 3, 6, 4, 8, 5, 9},
					"interleaved host call order %s", label)
				c.Check(atomic.LoadInt64(&h.keepCalls) == 10, "keep total calls %s", label)
			}

			// 2) Nested any + any with short-circuit at both loop levels.
			h2 := &countingHost{}
			anyExpr := `any(groups, { any(#, { probe(#) }) })`
			prog2, err := expr.Compile(anyExpr,
				expr.Optimize(optimized),
				expr.Env(map[string]any{"groups": [][]int{}}),
				expr.SuspendFunction("probe", h2.probe, new(func(int) bool)),
			)
			c.Check(err == nil, "compile nested any %s: %v", label, err)
			if err == nil {
				a := startInterleave(c, "A-any", prog2, map[string]any{
					"groups": [][]int{{1, 2, 3}, {4, 5}},
				})
				b := startInterleave(c, "B-any", prog2, map[string]any{
					"groups": [][]int{{10, 20}, {30, 40, 50}},
				})
				interleave(c, a, b,
					func(n int) any { return n == 3 },  // A stops at 3
					func(n int) any { return n == 40 }, // B stops at 40
				)
				c.Check(a.err == nil && b.err == nil, "nested any drives %s: A=%v B=%v", label, a.err, b.err)
				c.Check(a.result == true, "A nested any result %s got %#v", label, a.result)
				c.Check(b.result == true, "B nested any result %s got %#v", label, b.result)
				deepEqual(c, a.tokens, []int{1, 2, 3}, "A any short-circuit tokens %s", label)
				deepEqual(c, b.tokens, []int{10, 20, 30, 40}, "B any short-circuit tokens %s", label)
				// Skipped tail elements (A: 4,5; B: 50) were never probed.
				deepEqual(c, intsLogged(h2), []int{1, 10, 2, 20, 3, 30, 40},
					"nested any call order and skipping %s", label)
				c.Check(atomic.LoadInt64(&h2.probeCalls) == 7, "probe total calls %s", label)
			}

			// 3) Short-circuit inside a filter predicate: the gated call on
			// the element that fails `# > 1` must never happen.
			h3 := &countingHost{}
			shortPred := `filter(items, { # > 1 && gated(#) })`
			prog3, err := expr.Compile(shortPred,
				expr.Optimize(optimized),
				expr.Env(map[string]any{"items": []int{}}),
				expr.SuspendFunction("gated", h3.gated, new(func(int) bool)),
			)
			c.Check(err == nil, "compile filter short-circuit %s: %v", label, err)
			if err == nil {
				a := startInterleave(c, "filter-short", prog3, map[string]any{"items": []int{1, 2, 3}})
				a.step(c, func(n int) any { return true })
				// The chain has two suspensions (elements 2 and 3).
				for a.cont != nil && a.err == nil {
					a.step(c, func(n int) any { return true })
				}
				c.Check(a.err == nil, "filter short drive %s: %v", label, a.err)
				deepEqual(c, a.result, []any{2, 3}, "filter short-circuit result %s", label)
				deepEqual(c, a.tokens, []int{2, 3}, "gated only for passing elements %s", label)
				deepEqual(c, intsLogged(h3), []int{2, 3}, "gated call args %s", label)
			}

			// 4) Top-level short-circuit operators must not reach a
			// suspendable function on the skipped branch, and Start returns
			// the boolean directly without a continuation.
			h4 := &countingHost{}
			scFalse, err := expr.Compile(`false && lookup(0) > 0`,
				expr.Optimize(optimized),
				expr.SuspendFunction("lookup", h4.lookup, new(func(int) int)),
			)
			c.Check(err == nil, "compile && short %s: %v", label, err)
			if err == nil {
				v, e, cont := expr.Start(scFalse, nil)
				c.Check(e == nil, "false && ... Start %s: %v", label, e)
				c.Check(cont == nil, "short-circuited expression must not suspend %s", label)
				c.Check(v == false, "false && lookup result %s got %#v", label, v)
				c.Check(atomic.LoadInt64(&h4.lookupCalls) == 0, "lookup called on skipped && branch %s", label)
			}
			h5 := &countingHost{}
			scTrue, err := expr.Compile(`true || lookup(0) > 0`,
				expr.Optimize(optimized),
				expr.SuspendFunction("lookup", h5.lookup, new(func(int) int)),
			)
			c.Check(err == nil, "compile || short %s: %v", label, err)
			if err == nil {
				v, e, cont := expr.Start(scTrue, nil)
				c.Check(e == nil, "true || ... Start %s: %v", label, e)
				c.Check(cont == nil, "short-circuited expression must not suspend %s", label)
				c.Check(v == true, "true || lookup result %s got %#v", label, v)
				c.Check(atomic.LoadInt64(&h5.lookupCalls) == 0, "lookup called on skipped || branch %s", label)
			}
		}
	})
}

// ---- TestSuspendFailure ---------------------------------------------------

func TestSuspendFailure(t *testing.T) {
	taskcheck.Run(t, func(c *taskcheck.C) {
		// 1) An error delivered to Resume keeps its original identity via
		//    errors.Is, is bound to the suspended call site, and stops the
		//    run before the later synchronous business function runs.
		h := &countingHost{}
		failExpr := `flaky(1) + after()`
		prog, err := expr.Compile(failExpr,
			expr.Optimize(true),
			expr.SuspendFunction("flaky", h.flaky, new(func(int) int)),
			expr.Function("after", h.after, new(func() int)),
		)
		c.Check(err == nil, "compile failure expression: %v", err)
		if err == nil {
			_, startErr, cont := expr.Start(prog, nil)
			c.Check(startErr == nil, "flaky Start: %v", startErr)
			c.Check(cont != nil, "flaky must suspend")
			if cont != nil {
				_, resumeErr, next := cont.Resume(0, errResumeBoom)
				c.Check(resumeErr != nil, "resume with error must fail")
				c.Check(next == nil, "failed resume returns no continuation")
				c.Check(errors.Is(resumeErr, errResumeBoom),
					"resume error must preserve errors.Is identity, got %v", resumeErr)
				var fileErr *file.Error
				c.Check(errors.As(resumeErr, &fileErr), "resume error must be *file.Error, got %T", resumeErr)
				if fileErr != nil {
					c.Check(fileErr.Line == 1, "error must point at line 1, got line %d", fileErr.Line)
					c.Check(fileErr.Column == 0, "error must point at flaky call column 0, got column %d", fileErr.Column)
					c.Check(strings.Contains(fileErr.Error(), "flaky(1) + after()"),
						"error snippet must show the original expression: %s", fileErr.Error())
					c.Check(strings.Contains(fileErr.Error(), "^"), "error must include caret pointer: %s", fileErr.Error())
				}
				c.Check(strings.Contains(resumeErr.Error(), "resumed host request failed"),
					"error message must carry original text: %s", resumeErr.Error())
			}
			c.Check(atomic.LoadInt64(&h.flakyCalls) == 1, "flaky called exactly once")
			c.Check(atomic.LoadInt64(&h.afterCalls) == 0,
				"later business function after() must not run after resumed error")
		}

		// 2) A host returning an error directly (no marker) fails through
		//    Start with the same identity and call-site attribution.
		hDirect := &countingHost{}
		directProg, err := expr.Compile(`boom(42)`,
			expr.Optimize(false),
			expr.SuspendFunction("boom", hDirect.boom, new(func(int) int)),
		)
		c.Check(err == nil, "compile direct boom: %v", err)
		if err == nil {
			v, e, cont := expr.Start(directProg, nil)
			c.Check(v == nil && cont == nil, "direct error yields no value/continuation")
			c.Check(errors.Is(e, errDirectBoom), "direct host error identity: %v", e)
			var fe *file.Error
			c.Check(errors.As(e, &fe) && fe.Column == 0, "direct error at boom call site: %v", e)
			c.Check(atomic.LoadInt64(&hDirect.boomCalls) == 1, "boom called once")
		}

		// 3) A continuation is consumed once: re-resuming the old
		//    continuation after a successful step is a clear error and does
		//    not execute anything; the fresh continuation for the next
		//    suspension still completes the rule.
		hChain := &countingHost{}
		chainProg, err := expr.Compile(`first() + second()`,
			expr.Optimize(true),
			expr.SuspendFunction("first", hChain.first, new(func() int)),
			expr.SuspendFunction("second", hChain.second, new(func() int)),
		)
		c.Check(err == nil, "compile chain: %v", err)
		if err == nil {
			_, e1, c1 := expr.Start(chainProg, nil)
			c.Check(e1 == nil && c1 != nil, "chain start suspends at first: %v", e1)
			if c1 != nil {
				v1, e1r, c2 := c1.Resume(10, nil)
				c.Check(e1r == nil, "resume first: %v", e1r)
				c.Check(v1 == nil && c2 != nil, "second call must suspend next")
				c.Check(c2 != nil && c2.Token.(tok).Name == "second", "new continuation exposes second token")

				// Stale reuse of c1.
				_, reuseErr, reuseCont := c1.Resume(10, nil)
				c.Check(errors.Is(reuseErr, expr.ErrContinuationConsumed),
					"reusing consumed continuation must return ErrContinuationConsumed, got %v", reuseErr)
				c.Check(reuseCont == nil, "reused continuation returns no next continuation")

				// The live c2 still works and finishes the expression.
				final, e2, c3 := c2.Resume(20, nil)
				c.Check(e2 == nil, "resume second: %v", e2)
				c.Check(c3 == nil, "chain must finish")
				c.Check(final == 30, "first(10)+second(20)=30 got %#v", final)
				c.Check(atomic.LoadInt64(&hChain.firstCalls) == 1, "first executed once")
				c.Check(atomic.LoadInt64(&hChain.secondCalls) == 1, "second executed once (stale reuse ran nothing)")
			}
		}

		// 4) Concurrent duplicate resumes of one continuation: exactly one
		//    resume wins and produces the final value; every other goroutine
		//    gets ErrContinuationConsumed.
		hConc := &countingHost{}
		concProg, err := expr.Compile(`once(7) + 1`,
			expr.Optimize(true),
			expr.SuspendFunction("once", hConc.once, new(func(int) int)),
		)
		c.Check(err == nil, "compile concurrent: %v", err)
		if err == nil {
			_, e0, c0 := expr.Start(concProg, nil)
			c.Check(e0 == nil && c0 != nil, "concurrent scenario suspends: %v", e0)
			if c0 != nil {
				const goroutines = 16
				var wg sync.WaitGroup
				type resumeResult struct {
					value any
					err   error
					cont  *expr.Continuation
				}
				results := make(chan resumeResult, goroutines)
				start := make(chan struct{})
				for i := 0; i < goroutines; i++ {
					wg.Add(1)
					go func() {
						defer wg.Done()
						<-start
						v, e, nc := c0.Resume(41, nil)
						results <- resumeResult{value: v, err: e, cont: nc}
					}()
				}
				close(start)
				wg.Wait()
				close(results)

				winners, consumed := 0, 0
				for rr := range results {
					if rr.err == nil {
						winners++
						c.Check(rr.cont == nil && rr.value == 42,
							"winning resume yields once(41)+1=42, got value=%#v cont=%v", rr.value, rr.cont)
					} else if errors.Is(rr.err, expr.ErrContinuationConsumed) {
						consumed++
					} else {
						c.Check(false, "unexpected concurrent resume error: %v", rr.err)
					}
				}
				c.Check(winners == 1, "exactly one concurrent resume wins, got %d", winners)
				c.Check(consumed == goroutines-1, "all duplicate resumes reported consumed, got %d/%d", consumed, goroutines-1)
				c.Check(atomic.LoadInt64(&hConc.onceCalls) == 1, "once host still called once")
			}
		}

		// 5) ConstExpr together with SuspendFunction is a clear compile
		//    error (suspend hosts must never be folded at compile time).
		hConflict := &countingHost{}
		_, conflictErr := expr.Compile(`conflict(1)`,
			expr.SuspendFunction("conflict", hConflict.conflictFn, new(func(int) int)),
			expr.ConstExpr("conflict"),
		)
		c.Check(conflictErr != nil, "ConstExpr+SuspendFunction must fail compile")
		if conflictErr != nil {
			c.Check(strings.Contains(conflictErr.Error(), "conflicts with SuspendFunction"),
				"conflict error must explain the clash: %v", conflictErr)
			c.Check(strings.Contains(conflictErr.Error(), "ConstExpr"),
				"conflict error must name ConstExpr: %v", conflictErr)
		}
		c.Check(atomic.LoadInt64(&hConflict.conflict) == 0, "conflicting host never executed")

		// 6) Memory budget accumulates across suspensions. The expression
		//    performs two runtime string concatenations (each charged 2 by
		//    the OpAdd budget accounting) separated by two suspensions.
		//    Concatenation operands include let-bound identifiers, so the
		//    optimizer cannot constant-fold them and the charge happens
		//    under both optimize settings. With budget 3 the cumulative
		//    charge (2 after the first concat, 4 after the second) trips on
		//    the final segment; resetting the counter per resume would let
		//    the run finish. A generous budget drives the same rule through
		//    both suspensions to "aabbcc".
		budgetExpr := `let x = "aa"; let p1 = budgetWait(1); let y = x + "bb"; let p2 = budgetWait(2); y + "cc"`
		for _, optimized := range []bool{false, true} {
			label := fmt.Sprintf("budget optimized=%v", optimized)
			hb := &countingHost{}
			bp, berr := expr.Compile(budgetExpr,
				expr.Optimize(optimized),
				expr.SuspendFunction("budgetWait", hb.budgetWait, new(func(int) int)),
			)
			c.Check(berr == nil, "compile budget expr %s: %v", label, berr)
			if berr != nil {
				continue
			}

			tight := vm.NewSuspendRun(bp, nil)
			tight.MemoryBudget = 3
			o1 := tight.Start()
			c.Check(o1.Err == nil && o1.Continuation != nil, "tight budget first segment suspends %s: %+v", label, o1)
			if o1.Continuation != nil {
				c.Check(o1.Continuation.Token.(tok).N == 1, "first budget token %s", label)
				// Resume p1: `x + "bb"` charges 2 (memory=2), then the
				// rule suspends at budgetWait(2).
				o2 := o1.Continuation.Resume(0, nil)
				c.Check(o2.Err == nil && o2.Continuation != nil,
					"first resume reaches second suspension %s: err=%v suspended=%v", label, o2.Err, o2.Continuation != nil)
				if o2.Continuation != nil {
					c.Check(o2.Continuation.Token.(tok).N == 2, "second budget token %s", label)
					// Resume p2: the final `y + "cc"` raises the cumulative
					// counter from 2 to 4; budget 3 must reject it.
					o3 := o2.Continuation.Resume(0, nil)
					c.Check(o3.Err != nil && strings.Contains(o3.Err.Error(), "memory budget exceeded"),
						"cumulative budget must trip across suspensions %s: %v", label, o3.Err)
					c.Check(o3.Continuation == nil, "budget failure ends the run %s", label)
				}
			}
			c.Check(atomic.LoadInt64(&hb.budgetCalls) == 2, "both budgetWaits ran before cumulative trip %s", label)

			hb2 := &countingHost{}
			bp2, berr2 := expr.Compile(budgetExpr,
				expr.Optimize(optimized),
				expr.SuspendFunction("budgetWait", hb2.budgetWait, new(func(int) int)),
			)
			c.Check(berr2 == nil, "compile generous budget expr %s: %v", label, berr2)
			if berr2 == nil {
				loose := vm.NewSuspendRun(bp2, nil)
				loose.MemoryBudget = 100
				g1 := loose.Start()
				c.Check(g1.Err == nil && g1.Continuation != nil, "loose start suspends %s: %+v", label, g1)
				g2 := g1.Continuation.Resume(0, nil)
				c.Check(g2.Err == nil && g2.Continuation != nil, "loose resumes to second wait %s: %v", label, g2.Err)
				if g2.Continuation != nil {
					c.Check(g2.Continuation.Token.(tok).N == 2, "second budget token %s", label)
					g3 := g2.Continuation.Resume(0, nil)
					c.Check(g3.Err == nil && g3.Continuation == nil, "loose run completes %s: %v", label, g3.Err)
					deepEqual(c, g3.Value, "aabbcc", "budget rule final value %s", label)
				}
				c.Check(atomic.LoadInt64(&hb2.budgetCalls) == 2, "both budgetWaits ran %s", label)
			}
		}
	})
}
