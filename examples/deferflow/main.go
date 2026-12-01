// Copyright 2021 Google LLC
//
// Licensed under the Apache License, Version 2.0 (the "License");
// you may not use this file except in compliance with the License.
// You may obtain a copy of the License at
//
// https://www.apache.org/licenses/LICENSE-2.0
//
// Unless required by applicable law or agreed to in writing, software
// distributed under the License is distributed on an "AS IS" BASIS,
// WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
// See the License for the specific language governing permissions and
// limitations under the License.

// Command deferflow builds SSA from a synthetic Go source, runs the
// deferflow analysis against the real SSA, and writes one line per scenario
// to the file named on the command line. The analyzed functions are never
// executed: only their SSA representation is read.
package main

import (
	"fmt"
	"go/ast"
	"go/parser"
	"go/token"
	"go/types"
	"os"
	"runtime"

	"github.com/google/go-flow-levee/internal/pkg/deferflow"
	"golang.org/x/tools/go/ssa"
)

const source = `package example

type Secret string

func Sink(s string) {}

// The by-value argument is saved when the defer is registered, so the later
// public assignment cannot clear the saved snapshot.
func SnapshotCase(s Secret) {
	x := string(s)
	defer Sink(x)
	x = "public"
	_ = x
}

// The closure reads the shared variable at unwind time, when it is public.
func CaptureCase(s Secret) {
	x := string(s)
	defer func() { Sink(x) }()
	x = "public"
	_ = x
}

// LIFO: the assignment closure registered last runs first and cleans x.
func OrderSafeCase(s Secret) {
	x := string(s)
	defer func() { Sink(x) }()
	defer func() { x = "public" }()
}

// LIFO: the sink closure registered last runs first, while x is still tainted.
func OrderBadCase(s Secret) {
	x := string(s)
	defer func() { x = "public" }()
	defer func() { Sink(x) }()
}
`

func main() {
	if len(os.Args) != 2 {
		fmt.Fprintf(os.Stderr, "usage: %s output-file\n", os.Args[0])
		os.Exit(2)
	}

	unit, err := build(source)
	if err != nil {
		fmt.Fprintf(os.Stderr, "build failed: %v\n", err)
		os.Exit(2)
	}

	isSink := func(f *ssa.Function) bool { return f != nil && f.Name() == "Sink" }

	cases := []struct {
		label string
		name  string
		want  int
	}{
		{"snapshot", "SnapshotCase", 1},
		{"capture", "CaptureCase", 0},
		{"order_safe", "OrderSafeCase", 0},
		{"order_bad", "OrderBadCase", 1},
	}

	var lines []string
	for _, c := range cases {
		fn := unit.pkg.Func(c.name)
		findings, err := deferflow.Analyze(fn, []ssa.Value{fn.Params[0]}, isSink)
		if err != nil {
			fmt.Fprintf(os.Stderr, "analysis of %s failed: %v\n", c.name, err)
			os.Exit(2)
		}
		if len(findings) != c.want {
			fmt.Fprintf(os.Stderr, "%s: got %d findings, want %d\n", c.name, len(findings), c.want)
			os.Exit(2)
		}
		lines = append(lines, fmt.Sprintf("%s=%d", c.label, len(findings)))
	}

	f, err := os.Create(os.Args[1])
	if err != nil {
		fmt.Fprintf(os.Stderr, "create %s: %v\n", os.Args[1], err)
		os.Exit(2)
	}
	defer f.Close()
	for _, line := range lines {
		if _, err := fmt.Fprintln(f, line); err != nil {
			fmt.Fprintf(os.Stderr, "write: %v\n", err)
			os.Exit(2)
		}
	}
}

type built struct {
	fset *token.FileSet
	pkg  *ssa.Package
}

// build parses, type-checks and builds SSA for the synthetic source entirely
// in memory. No function from the source is executed.
func build(text string) (*built, error) {
	fset := token.NewFileSet()
	file, err := parser.ParseFile(fset, "example.go", text, parser.ParseComments)
	if err != nil {
		return nil, err
	}
	info := &types.Info{
		Types:      map[ast.Expr]types.TypeAndValue{},
		Defs:       map[*ast.Ident]types.Object{},
		Uses:       map[*ast.Ident]types.Object{},
		Implicits:  map[ast.Node]types.Object{},
		Selections: map[*ast.SelectorExpr]*types.Selection{},
		Scopes:     map[ast.Node]*types.Scope{},
	}
	cfg := types.Config{Sizes: types.SizesFor("gc", runtime.GOARCH)}
	typ, err := cfg.Check("example", fset, []*ast.File{file}, info)
	if err != nil {
		return nil, err
	}
	prog := ssa.NewProgram(fset, ssa.SanityCheckFunctions)
	pkg := prog.CreatePackage(typ, []*ast.File{file}, info, true)
	pkg.Build()
	return &built{fset: fset, pkg: pkg}, nil
}
