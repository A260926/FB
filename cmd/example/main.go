//go:build partial_target

package main

import (
	"encoding/json"
	example "github.com/expr-lang/expr/examples/partial"
	"github.com/expr-lang/expr/taskdemo"
	"os"
)

func main() {
	d, e := taskdemo.New()
	if e != nil {
		panic(e)
	}
	if e = example.Run(d); e != nil {
		panic(e)
	}
	if e = d.Check(); e != nil {
		panic(e)
	}
	if e = os.MkdirAll(".output", 0755); e != nil {
		panic(e)
	}
	b, e := json.MarshalIndent(map[string]any{"views": d.Views}, "", "  ")
	if e != nil {
		panic(e)
	}
	if e = os.WriteFile(".output/example.json", append(b, '\n'), 0644); e != nil {
		panic(e)
	}
	os.Stdout.WriteString("OBSERVED_EXAMPLE CHECK: partial and both completions executed\n")
}
