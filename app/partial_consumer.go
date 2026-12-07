//go:build partial_target

package app

import (
	"encoding/json"
	"github.com/expr-lang/expr"
	"net/http"
)

type PartialEngine struct{ program *expr.PartialProgram }

func NewPartialEngine(source string, schema map[string]any, optimize bool) (*PartialEngine, error) {
	p, e := expr.CompilePartial(source, expr.Env(schema), expr.Optimize(optimize))
	if e != nil {
		return nil, e
	}
	return &PartialEngine{p}, nil
}
func (e *PartialEngine) Evaluate(values map[string]any, unknown []string) (expr.PartialResult, error) {
	return expr.RunPartial(e.program, values, unknown)
}
func partialHandler(w http.ResponseWriter, r *http.Request) {
	var in Request
	if !decode(w, r, &in) {
		return
	}
	e, err := NewPartialEngine(in.Source, in.Schema, in.Optimize)
	if err != nil {
		http.Error(w, err.Error(), 422)
		return
	}
	out, err := e.Evaluate(in.Values, in.Unknown)
	if err != nil {
		http.Error(w, err.Error(), 422)
		return
	}
	w.Header().Set("Content-Type", "application/json")
	json.NewEncoder(w).Encode(map[string]any{"known": out.Known, "value": out.Value, "missing": out.Missing, "residual": out.Residual})
}
