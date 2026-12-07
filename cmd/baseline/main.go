package main

import (
	"bytes"
	"encoding/json"
	"fmt"
	"github.com/expr-lang/expr"
	"github.com/expr-lang/expr/app"
	"io"
	"net/http"
	"net/http/httptest"
	"reflect"
)

var checks int

func require(ok bool, msg string) {
	checks++
	if !ok {
		panic(msg)
	}
}
func main() {
	in, e := app.LoadFixture()
	require(e == nil, "fixture")
	engine, e := app.NewEngine(in.Source, in.Schema)
	require(e == nil, "compile fixture")
	v, e := engine.Evaluate(in.Values)
	require(e == nil && v == "review", "full result")
	rule := `sum(map(rows, { let k = #; sum(map([1,2], {# + k + limit})) }))`
	env := map[string]any{"rows": []any{1, 2}, "limit": 3}
	for _, opt := range []bool{false, true} {
		p, e := expr.Compile(rule, expr.Env(env), expr.Optimize(opt))
		require(e == nil, "nested compile")
		v, e = expr.Run(p, env)
		require(e == nil && v == 24, "nested sum=24")
	}
	p, e := expr.Compile("flag ? rows[9] : 7", expr.Env(map[string]any{"flag": false, "rows": []any{1}}))
	require(e == nil, "branch compile")
	v, e = expr.Run(p, map[string]any{"flag": false, "rows": []any{1}})
	require(e == nil && v == 7, "lazy false")
	_, e = expr.Run(p, map[string]any{"flag": true, "rows": []any{1}})
	require(e != nil, "selected invalid index errors")
	p, e = expr.Compile("optional == nil", expr.Env(map[string]any{"optional": nil}))
	require(e == nil, "nil compile")
	v, e = expr.Run(p, map[string]any{"optional": nil})
	require(e == nil && v == true, "known nil")
	s := httptest.NewServer(app.Handler())
	defer s.Close()
	b, _ := json.Marshal(in)
	resp, e := http.Post(s.URL+"/api/full", "application/json", bytes.NewReader(b))
	require(e == nil, "HTTP full")
	body, e := io.ReadAll(resp.Body)
	resp.Body.Close()
	require(e == nil && resp.StatusCode == 200, "HTTP 200")
	var out map[string]any
	e = json.Unmarshal(body, &out)
	require(e == nil && reflect.DeepEqual(out, map[string]any{"value": "review"}), "HTTP body")
	resp, e = http.Get(s.URL + "/")
	require(e == nil, "page GET")
	body, _ = io.ReadAll(resp.Body)
	resp.Body.Close()
	require(resp.StatusCode == 200 && bytes.Contains(body, []byte("/form.mjs")), "page production script")
	fmt.Printf("BASELINE CHECK: full=review; nested=24 optimized/unoptimized; lazy=false-safe/true-error; nil=true; HTTP=200; page=served; checks=%d\n", checks)
}
