//go:build partial_target

package taskdemo

import (
	"crypto/rand"
	"encoding/hex"
	"fmt"
	"github.com/expr-lang/expr"
	"github.com/expr-lang/expr/app"
)

type Driver struct {
	engine      *app.PartialEngine
	label       string
	partials    int
	completions int
	residual    string
	Views       []any
}

func New() (*Driver, error) {
	b := make([]byte, 12)
	if _, e := rand.Read(b); e != nil {
		return nil, e
	}
	e, err := app.NewPartialEngine(`flag ? label : "off"`, map[string]any{"flag": false, "label": ""}, true)
	return &Driver{engine: e, label: hex.EncodeToString(b)}, err
}
func (d *Driver) Partial() (string, error) {
	r, e := d.engine.Evaluate(map[string]any{"label": d.label}, []string{"flag"})
	if e != nil {
		return "", e
	}
	if r.Known || r.Residual == "" || len(r.Missing) != 1 || r.Missing[0] != "flag" {
		return "", fmt.Errorf("expected residual for flag")
	}
	d.partials++
	d.residual = r.Residual
	return r.Residual, nil
}
func (d *Driver) Complete(residual string, flag bool) (any, error) {
	if d.partials == 0 || residual != d.residual {
		return nil, fmt.Errorf("use the actual partial result")
	}
	p, e := expr.Compile(residual, expr.Env(map[string]any{"flag": flag}))
	if e != nil {
		return nil, e
	}
	v, e := expr.Run(p, map[string]any{"flag": flag})
	if e != nil {
		return nil, e
	}
	want := "off"
	if flag {
		want = d.label
	}
	if v != want {
		return nil, fmt.Errorf("incorrect frozen value")
	}
	d.completions++
	d.Views = append(d.Views, v)
	return v, nil
}
func (d *Driver) Check() error {
	if d.partials < 1 || d.completions < 2 || len(d.Views) < 2 {
		return fmt.Errorf("example must partially evaluate and complete both flag values")
	}
	hasOn, hasOff := false, false
	for _, v := range d.Views {
		hasOn = hasOn || v == d.label
		hasOff = hasOff || v == "off"
	}
	if !hasOn || !hasOff {
		return fmt.Errorf("example missing a branch")
	}
	return nil
}
