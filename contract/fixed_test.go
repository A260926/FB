//go:build partial_target

package contract_test

import (
	"bytes"
	"encoding/json"
	"fmt"
	"github.com/expr-lang/expr"
	"github.com/expr-lang/expr/app"
	"github.com/expr-lang/expr/ast"
	"net/http"
	"net/http/httptest"
	"reflect"
	"sync"
	"testing"
)

func must(t *testing.T, ok bool, msg string) {
	t.Helper()
	if !ok {
		t.Fatal(msg)
	}
}
func engine(t *testing.T, s string, schema map[string]any, opt bool) *app.PartialEngine {
	t.Helper()
	e, err := app.NewPartialEngine(s, schema, opt)
	must(t, err == nil, fmt.Sprint(err))
	return e
}
func resume(t *testing.T, r expr.PartialResult, unknown map[string]any) (any, error) {
	t.Helper()
	must(t, !r.Known && r.Residual != "" && r.Value == nil, "unknown shape")
	p, err := expr.Compile(r.Residual, expr.Env(unknown))
	if err != nil {
		return nil, err
	}
	return expr.Run(p, unknown)
}

type workVisitor struct{ multiply, conditional, len int }

func (v *workVisitor) Visit(node *ast.Node) {
	switch n := (*node).(type) {
	case *ast.BinaryNode:
		if n.Operator == "*" {
			v.multiply++
		}
	case *ast.ConditionalNode:
		v.conditional++
	case *ast.BuiltinNode:
		if n.Name == "len" {
			v.len++
		}
	}
}
func inspect(t *testing.T, residual string, env map[string]any) *workVisitor {
	t.Helper()
	p, err := expr.Compile(residual, expr.Env(env), expr.Optimize(false))
	must(t, err == nil, fmt.Sprint(err))
	n := p.Node()
	v := &workVisitor{}
	ast.Walk(&n, v)
	return v
}
func TestFixedFreeze(t *testing.T) {
	for _, opt := range []bool{false, true} {
		schema := map[string]any{"subtotal": float64(0), "eligible": false, "threshold": float64(0)}
		e := engine(t, "let adjusted = subtotal * 0.9; eligible ? adjusted >= threshold : false", schema, opt)
		env := map[string]any{"subtotal": float64(100), "eligible": true, "threshold": float64(0)}
		r, err := e.Evaluate(env, []string{"threshold"})
		must(t, err == nil, fmt.Sprint(err))
		must(t, reflect.DeepEqual(r.Missing, []string{"threshold"}), "missing threshold only")
		work := inspect(t, r.Residual, map[string]any{"threshold": float64(0)})
		must(t, work.multiply == 0 && work.conditional == 0, "known multiplication folded and known conditional pruned")
		v, err := resume(t, r, map[string]any{"threshold": float64(80)})
		must(t, err == nil && v == true, "frozen subtotal 100 =>90")
		env["subtotal"] = float64(200)
		r2, err := e.Evaluate(env, []string{"threshold"})
		must(t, err == nil, fmt.Sprint(err))
		v, err = resume(t, r2, map[string]any{"threshold": float64(150)})
		must(t, err == nil && v == true, "second request subtotal 200 =>180")
		v, err = resume(t, r, map[string]any{"threshold": float64(150)})
		must(t, err == nil && v == false, "first residual independent")
		env["threshold"] = float64(150)
		r3, err := e.Evaluate(env, nil)
		must(t, err == nil && r3.Known && r3.Value == true && r3.Residual == "" && len(r3.Missing) == 0, "fully known result")
	}
}
func TestFixedKnownBuiltin(t *testing.T) {
	e := engine(t, "len(rows) + limit", map[string]any{"rows": []any{1, 2}, "limit": 0}, false)
	r, err := e.Evaluate(map[string]any{"rows": []any{1, 2}}, []string{"limit"})
	must(t, err == nil, fmt.Sprint(err))
	work := inspect(t, r.Residual, map[string]any{"limit": 3})
	must(t, work.len == 0, "reached known len must be frozen, not deferred")
	v, err := resume(t, r, map[string]any{"limit": 3})
	must(t, err == nil && v == 5, "known len frozen as two")
}
func TestFixedLazy(t *testing.T) {
	for _, opt := range []bool{false, true} {
		schema := map[string]any{"flag": false, "rows": []any{1}}
		e := engine(t, "flag ? rows[9] : 7", schema, opt)
		r, err := e.Evaluate(map[string]any{"rows": []any{1}}, []string{"flag"})
		must(t, err == nil, "unknown condition must defer bad index")
		v, err := resume(t, r, map[string]any{"flag": false})
		must(t, err == nil && v == 7, "false branch safe")
		_, err = resume(t, r, map[string]any{"flag": true})
		must(t, err != nil, "selected branch errors normally")
		_, err = e.Evaluate(map[string]any{"flag": true, "rows": []any{1}}, nil)
		must(t, err != nil, "known selected error")
		r, err = e.Evaluate(map[string]any{"flag": false, "rows": []any{1}}, nil)
		must(t, err == nil && r.Known && r.Value == 7, "known false removes failing branch")
		b := engine(t, "false && missing > 0", map[string]any{"missing": 0}, opt)
		r, err = b.Evaluate(nil, []string{"missing"})
		must(t, err == nil && r.Known && r.Value == false && len(r.Missing) == 0, "short-circuit discards unknown")
	}
}
func TestFixedBindings(t *testing.T) {
	for _, opt := range []bool{false, true} {
		source := `sum(map(rows, { let k = #; sum(map([1,2], {# + k + limit})) }))`
		schema := map[string]any{"rows": []any{1, 2}, "limit": 0, "unused": 0}
		e := engine(t, source, schema, opt)
		rows := []any{1, 2}
		r, err := e.Evaluate(map[string]any{"rows": rows, "unused": 99}, []string{"unused", "limit", "limit"})
		must(t, err == nil, fmt.Sprint(err))
		must(t, reflect.DeepEqual(r.Missing, []string{"limit"}), "free roots exclude unused and local k/#")
		rows[0] = 100
		v, err := resume(t, r, map[string]any{"limit": 3})
		must(t, err == nil && v == 24, "nested predicates capture correct outer k, known array frozen")
		r2, err := e.Evaluate(map[string]any{"rows": []any{1, 2}}, []string{"limit", "unused"})
		must(t, err == nil && r.Residual == r2.Residual, "canonical independent of unknown order/duplicates")
	}
}
func TestFixedNilAndReject(t *testing.T) {
	e := engine(t, `optional == nil ? "empty" : optional`, map[string]any{"optional": nil}, true)
	r, err := e.Evaluate(map[string]any{"optional": nil}, nil)
	must(t, err == nil && r.Known && r.Value == "empty", "known nil")
	r, err = e.Evaluate(nil, []string{"optional"})
	must(t, err == nil && !r.Known, "unknown != known nil")
	v, err := resume(t, r, map[string]any{"optional": "filled"})
	must(t, err == nil && v == "filled", "residual nil test")
	_, err = e.Evaluate(nil, []string{"typo"})
	must(t, err != nil, "undeclared unknown rejected")
	calls := 0
	_, err = expr.CompilePartial("boom()", expr.Function("boom", func(...any) (any, error) { calls++; return 1, nil }))
	must(t, err != nil && calls == 0, "unsupported host call rejected without invocation")
}
func TestFixedIsolation(t *testing.T) {
	e := engine(t, `flag ? label : "off"`, map[string]any{"flag": false, "label": ""}, true)
	errs := make(chan error, 12)
	var wg sync.WaitGroup
	for i := 0; i < 12; i++ {
		wg.Add(1)
		go func(i int) {
			defer wg.Done()
			label := fmt.Sprintf("value-%d", i)
			r, err := e.Evaluate(map[string]any{"label": label}, []string{"flag"})
			if err != nil {
				errs <- err
				return
			}
			p, err := expr.Compile(r.Residual, expr.Env(map[string]any{"flag": true}))
			if err != nil {
				errs <- err
				return
			}
			v, err := expr.Run(p, map[string]any{"flag": true})
			if err != nil || v != label {
				errs <- fmt.Errorf("cross-request result %v %v", v, err)
			}
		}(i)
	}
	wg.Wait()
	close(errs)
	for err := range errs {
		t.Error(err)
	}
	c := engine(t, `{"items":rows}`, map[string]any{"rows": []any{1, 2}}, true)
	rows := []any{1, 2}
	r, err := c.Evaluate(map[string]any{"rows": rows}, nil)
	must(t, err == nil && r.Known, "known container")
	out, ok := r.Value.(map[string]any)
	must(t, ok, "map value")
	items, ok := out["items"].([]any)
	must(t, ok, "array value")
	items[0] = 100
	must(t, rows[0] == 1, "result does not borrow input")
	r2, err := c.Evaluate(map[string]any{"rows": rows}, nil)
	must(t, err == nil && reflect.DeepEqual(r2.Value, map[string]any{"items": []any{1, 2}}), "previous result cannot modify plan")
}
func TestFixedHTTP(t *testing.T) {
	s := httptest.NewServer(app.Handler())
	defer s.Close()
	in := app.Request{Source: "subtotal >= threshold", Schema: map[string]any{"subtotal": float64(0), "threshold": float64(0)}, Values: map[string]any{"subtotal": float64(10)}, Unknown: []string{"threshold"}, Optimize: true}
	b, _ := json.Marshal(in)
	resp, err := http.Post(s.URL+"/api/partial", "application/json", bytes.NewReader(b))
	must(t, err == nil, "HTTP request")
	defer resp.Body.Close()
	must(t, resp.StatusCode == 200, "partial route must use new API")
	var out struct {
		Known    bool
		Value    any
		Missing  []string
		Residual string
	}
	err = json.NewDecoder(resp.Body).Decode(&out)
	must(t, err == nil && !out.Known && reflect.DeepEqual(out.Missing, []string{"threshold"}), "partial response contract")
	p, err := expr.Compile(out.Residual, expr.Env(map[string]any{"threshold": float64(5)}))
	must(t, err == nil, "standalone HTTP residual")
	v, err := expr.Run(p, map[string]any{"threshold": float64(5)})
	must(t, err == nil && v == true, "HTTP residual computes true")
}
