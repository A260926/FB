package regression_test

import (
	"fmt"
	"math"
	"sync"
	"testing"

	"github.com/expr-lang/expr"
	"github.com/expr-lang/expr/ast"
	"github.com/expr-lang/expr/taskcheck"
)

// partial compiles and partially evaluates a rule, asserting both steps succeed.
func partial(t *testing.T, c *taskcheck.Checks, source string, schema, values map[string]any, unknown []string) expr.PartialResult {
	t.Helper()
	p, err := expr.CompilePartial(source, expr.Env(schema))
	c.Check(err == nil, fmt.Sprintf("compile %q: %v", source, err))
	r, err := expr.RunPartial(p, values, unknown)
	c.Check(err == nil, fmt.Sprintf("partial %q: %v", source, err))
	return r
}

// resume compiles a residual with plain Expr and runs it with only the
// previously unknown fields filled in.
func resume(c *taskcheck.Checks, residual string, env map[string]any) (any, error) {
	p, err := expr.Compile(residual, expr.Env(env))
	c.Check(err == nil, fmt.Sprintf("residual %q compiles: %v", residual, err))
	return expr.Run(p, env)
}

func TestPartialBranches(t *testing.T) {
	taskcheck.Run(t, func(c *taskcheck.Checks) {
		schema := map[string]any{"flag": false, "rows": []any{1}}

		// An unknown condition defers a branch that would fail.
		r := partial(t, c, "flag ? rows[9] : 7", schema, map[string]any{"rows": []any{1}}, []string{"flag"})
		c.Check(!r.Known, "unknown condition stays residual")
		c.Equal(r.Missing, []string{"flag"})
		c.Equal(r.Residual, "flag ? [1][9] : 7")
		v, err := resume(c, r.Residual, map[string]any{"flag": false})
		c.Check(err == nil && v == 7, "false branch is safe")
		_, err = resume(c, r.Residual, map[string]any{"flag": true})
		c.Check(err != nil, "selected branch errors normally")

		// A known condition keeps only the selected branch.
		r = partial(t, c, "flag ? rows[9] : 7", schema, map[string]any{"flag": false, "rows": []any{1}}, nil)
		c.Check(r.Known && r.Value == 7 && r.Residual == "", "known false prunes the failing branch")
		p, err := expr.CompilePartial("flag ? rows[9] : 7", expr.Env(schema))
		c.Check(err == nil, "compile branch rule")
		_, err = expr.RunPartial(p, map[string]any{"flag": true, "rows": []any{1}}, nil)
		c.Check(err != nil, "known selected branch surfaces its error")

		// Short-circuit discards the unknown side.
		r = partial(t, c, "false && missing > 0", map[string]any{"missing": 0}, nil, []string{"missing"})
		c.Check(r.Known && r.Value == false && len(r.Missing) == 0, "false && unknown is known false")
		r = partial(t, c, "true || missing > 0", map[string]any{"missing": 0}, nil, []string{"missing"})
		c.Check(r.Known && r.Value == true && len(r.Missing) == 0, "true || unknown is known true")

		// An undecided left side keeps the right side as a deferred residual.
		r = partial(t, c, "missing > 0 && flag", map[string]any{"missing": 0, "flag": false}, map[string]any{"flag": true}, []string{"missing"})
		c.Check(!r.Known, "undecided left keeps a residual")
		c.Equal(r.Missing, []string{"missing"})
		v, err = resume(c, r.Residual, map[string]any{"missing": 5})
		c.Check(err == nil && v == true, "residual && evaluates once filled")

		// A field marked unknown is not read even when present in the input.
		r = partial(t, c, "a >= b", map[string]any{"a": 0, "b": 0}, map[string]any{"a": 1, "b": 999}, []string{"b"})
		c.Check(!r.Known, "explicit unknown is not a known value")
		c.Equal(r.Residual, "1 >= b")
		v, err = resume(c, r.Residual, map[string]any{"b": 0})
		c.Check(err == nil && v == true, "filled unknown drives the residual")

		// Native short-circuit inside all/any skips iterations that would fail.
		r = partial(t, c, "all(rows, # > 0 && rows[9] > 0)", map[string]any{"rows": []any{-1}}, map[string]any{"rows": []any{-1}}, nil)
		c.Check(r.Known && r.Value == false, "all short-circuits before the bad index")
	})
}

func TestPartialBindings(t *testing.T) {
	taskcheck.Run(t, func(c *taskcheck.Checks) {
		// A let with a known value is folded and the binding dropped.
		schema := map[string]any{"subtotal": float64(0), "eligible": false, "threshold": float64(0)}
		r := partial(t, c, "let adjusted = subtotal * 0.9; eligible ? adjusted >= threshold : false", schema,
			map[string]any{"subtotal": float64(100), "eligible": true}, []string{"threshold"})
		c.Check(!r.Known, "threshold is unknown")
		c.Equal(r.Missing, []string{"threshold"})
		c.Equal(r.Residual, "90.0 >= threshold")
		v, err := resume(c, r.Residual, map[string]any{"threshold": float64(80)})
		c.Check(err == nil && v == true, "let value frozen to 90")

		// Nested predicates keep their own let and # bindings straight.
		source := `sum(map(rows, { let k = #; sum(map([1,2], {# + k + limit})) }))`
		r = partial(t, c, source, map[string]any{"rows": []any{1, 2}, "limit": 0},
			map[string]any{"rows": []any{1, 2}}, []string{"limit"})
		c.Check(!r.Known, "limit is unknown")
		c.Equal(r.Missing, []string{"limit"})
		v, err = resume(c, r.Residual, map[string]any{"limit": 3})
		c.Check(err == nil && v == 24, "nested let and pointer predicates")

		// A let over an unknown value stays a binding in the residual.
		r = partial(t, c, "let x = limit; x + 1", map[string]any{"limit": 0}, nil, []string{"limit"})
		c.Check(!r.Known, "let over unknown stays residual")
		c.Equal(r.Residual, "let x = limit; x + 1")
		v, err = resume(c, r.Residual, map[string]any{"limit": 5})
		c.Check(err == nil && v == 6, "residual let binding")
	})
}

func TestPartialIsolation(t *testing.T) {
	taskcheck.Run(t, func(c *taskcheck.Checks) {
		// A known container in the result is detached from the request.
		p, err := expr.CompilePartial(`{"items": rows}`, expr.Env(map[string]any{"rows": []any{1, 2}}))
		c.Check(err == nil, "compile container rule")
		rows := []any{1, 2}
		r, err := expr.RunPartial(p, map[string]any{"rows": rows}, nil)
		c.Check(err == nil && r.Known, "container rule is known")
		r.Value.(map[string]any)["items"].([]any)[0] = 100
		c.Equal(rows[0], 1)
		r2, err := expr.RunPartial(p, map[string]any{"rows": rows}, nil)
		c.Check(err == nil, "re-evaluate container rule")
		c.Equal(r2.Value, map[string]any{"items": []any{1, 2}})

		// A frozen residual does not observe later mutations of the request.
		p3, err := expr.CompilePartial(`sum(map(rows, {# + limit}))`, expr.Env(map[string]any{"rows": []any{1, 2}, "limit": 0}))
		c.Check(err == nil, "compile sum rule")
		rows3 := []any{1, 2}
		r3, err := expr.RunPartial(p3, map[string]any{"rows": rows3}, []string{"limit"})
		c.Check(err == nil && !r3.Known, "sum stays residual")
		rows3[0] = 100
		v, err := resume(c, r3.Residual, map[string]any{"limit": 1})
		c.Check(err == nil, "resume sum")
		c.Equal(v, 5)

		// One shared plan serves concurrent requests without cross-talk.
		p4, err := expr.CompilePartial(`flag ? label : "off"`, expr.Env(map[string]any{"flag": false, "label": ""}))
		c.Check(err == nil, "compile shared plan")
		var wg sync.WaitGroup
		errs := make(chan error, 16)
		for i := 0; i < 16; i++ {
			wg.Add(1)
			go func(i int) {
				defer wg.Done()
				label := fmt.Sprintf("value-%d", i)
				r, err := expr.RunPartial(p4, map[string]any{"label": label}, []string{"flag"})
				if err != nil {
					errs <- err
					return
				}
				pr, err := expr.Compile(r.Residual, expr.Env(map[string]any{"flag": true}))
				if err != nil {
					errs <- err
					return
				}
				v, err := expr.Run(pr, map[string]any{"flag": true})
				if err != nil || v != label {
					errs <- fmt.Errorf("cross-talk got %v err %v", v, err)
				}
			}(i)
		}
		wg.Wait()
		close(errs)
		errList := []error{}
		for err := range errs {
			errList = append(errList, err)
		}
		c.Check(len(errList) == 0, fmt.Sprintf("concurrent evaluations: %v", errList))
	})
}

type noopVisitor struct{}

func (noopVisitor) Visit(*ast.Node) {}

func TestPartialErrors(t *testing.T) {
	taskcheck.Run(t, func(c *taskcheck.Checks) {
		// Unsupported configuration is rejected without invoking host callbacks.
		calls := 0
		_, err := expr.CompilePartial("boom()", expr.Function("boom", func(...any) (any, error) { calls++; return 1, nil }))
		c.Check(err != nil && calls == 0, "host function rejected without invocation")
		_, err = expr.CompilePartial("1", expr.Env(map[string]any{"a": 0}), expr.Patch(noopVisitor{}))
		c.Check(err != nil, "custom visitor rejected")
		_, err = expr.CompilePartial("1", expr.Env(map[string]any{"a": 0}), expr.ConstExpr("boom"))
		c.Check(err != nil, "ConstExpr rejected")
		_, err = expr.CompilePartial("1", expr.Env(map[string]any{"a": 0}), expr.AllowUndefinedVariables())
		c.Check(err != nil, "undefined variables rejected")
		_, err = expr.CompilePartial("1")
		c.Check(err != nil, "missing schema rejected")

		// Unsupported syntax is rejected, and the let redeclaration rule holds.
		for _, src := range []string{`"a" matches "b"`, `1..3`, `abs(-1)`, `foo?.bar`, `1 % 2`, `let x = 1; let x = 2; x`} {
			_, err = expr.CompilePartial(src, expr.Env(map[string]any{"a": 0, "foo": map[string]any{}}))
			c.Check(err != nil, "unsupported syntax "+src)
		}

		// Illegal unknown sets and unsupported data fail before evaluation.
		p, err := expr.CompilePartial("a >= b", expr.Env(map[string]any{"a": 0, "b": 0}))
		c.Check(err == nil, "compile compare rule")
		_, err = expr.RunPartial(p, map[string]any{"a": 1, "b": 2}, []string{"typo"})
		c.Check(err != nil, "undeclared unknown rejected")
		_, err = expr.RunPartial(p, map[string]any{"a": 1}, nil)
		c.Check(err != nil, "missing known field rejected")
		_, err = expr.RunPartial(p, map[string]any{"a": 1, "b": math.Inf(1)}, nil)
		c.Check(err != nil, "non-finite value rejected")
		_, err = expr.RunPartial(p, map[string]any{"a": 1, "b": int64(2)}, nil)
		c.Check(err != nil, "unsupported data type rejected")

		// A fully known non-finite result is an explicit error, not a guess.
		p2, err := expr.CompilePartial("1 / 0", expr.Env(map[string]any{"a": 0}))
		c.Check(err == nil, "compile division rule")
		_, err = expr.RunPartial(p2, map[string]any{"a": 1}, nil)
		c.Check(err != nil, "non-finite result rejected")
	})
}
