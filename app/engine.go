package app

import (
	"github.com/expr-lang/expr"
	"github.com/expr-lang/expr/vm"
)

type Engine struct{ program *vm.Program }

func NewEngine(source string, schema map[string]any) (*Engine, error) {
	p, e := expr.Compile(source, expr.Env(schema))
	if e != nil {
		return nil, e
	}
	return &Engine{p}, nil
}
func (e *Engine) Evaluate(values map[string]any) (any, error) { return expr.Run(e.program, values) }
