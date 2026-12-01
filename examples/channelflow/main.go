// Copyright 2026 Google LLC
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

// Command channelflow runs the channelflow.Analyze analysis over the
// communication samples of task_support/fixture and writes the number of
// findings per sample to the file named on the command line.
//
// The counts describe potential message leak paths in the declared
// communication abstraction (see internal/pkg/channelflow); they are not
// confirmed concrete leaks or specific exploits.
package main

import (
	"fmt"
	"io/ioutil"
	"os"
	"strings"

	"github.com/google/go-flow-levee/internal/pkg/channelflow"
	"github.com/google/go-flow-levee/task_support/fixture"
	"golang.org/x/tools/go/ssa"
)

func main() {
	if len(os.Args) != 2 {
		fmt.Fprintln(os.Stderr, "usage: channelflow <output-file>")
		os.Exit(2)
	}
	u, err := fixture.Build(fixture.Program)
	if err != nil {
		fmt.Fprintln(os.Stderr, err)
		os.Exit(1)
	}
	isSink := func(f *ssa.Function) bool { return f != nil && f.Name() == "Sink" }
	samples := []struct{ name, key string }{
		{"FIFO", "fifo"},
		{"Closed", "closed"},
		{"Handshake", "handshake"},
		{"Impossible", "impossible"},
		{"SelectEmpty", "select_empty"},
	}
	var b strings.Builder
	for _, s := range samples {
		fn := u.Pkg.Func(s.name)
		findings, err := channelflow.Analyze(fn, []ssa.Value{fn.Params[0]}, isSink)
		if err != nil {
			fmt.Fprintf(os.Stderr, "%s: %v\n", s.name, err)
			os.Exit(1)
		}
		fmt.Fprintf(&b, "%s=%d\n", s.key, len(findings))
	}
	if err := ioutil.WriteFile(os.Args[1], []byte(b.String()), 0644); err != nil {
		fmt.Fprintln(os.Stderr, err)
		os.Exit(1)
	}
}
