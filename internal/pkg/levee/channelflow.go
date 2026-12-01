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

package levee

import (
	"errors"
	"fmt"
	"go/token"
	"go/types"
	"strings"

	"github.com/google/go-flow-levee/internal/pkg/channelflow"
	"github.com/google/go-flow-levee/internal/pkg/config"
	"github.com/google/go-flow-levee/internal/pkg/source"
	"github.com/google/go-flow-levee/internal/pkg/utils"
	"golang.org/x/tools/go/analysis"
	"golang.org/x/tools/go/ssa"
)

// ValidateEngineConfig rejects incompatible combinations of analysis
// engines. ChannelFlow and UseEAR select different propagation engines and
// cannot be enabled at the same time.
func ValidateEngineConfig(conf *config.Config) error {
	if conf.UseEAR && conf.ChannelFlow {
		return fmt.Errorf("invalid configuration: UseEAR and ChannelFlow cannot both be enabled")
	}
	return nil
}

// channelFlowResult holds the outcome of a successful channel flow analysis
// of one function. Its findings replace the coarse channel diagnostics the
// propagation analysis would have produced for the same network; ordinary
// explicit leaks are unaffected.
type channelFlowResult struct {
	findings       []channelflow.Finding
	receiveDerived map[ssa.Value]bool
	directTaint    map[ssa.Node]bool
}

// analyzeChannelFlow runs the channel flow analysis for fn if it creates
// channels. It returns nil when the analysis does not apply or fails; in the
// latter case the analysis error is reported and the standard diagnostics
// are retained.
func analyzeChannelFlow(conf *config.Config, pass *analysis.Pass, fn *ssa.Function, sources []*source.Source) *channelFlowResult {
	if !createsChannel(fn) {
		return nil
	}
	var roots []ssa.Value
	for _, s := range sources {
		if p, ok := s.Node.(*ssa.Parameter); ok && isStringType(p.Type()) {
			roots = append(roots, p)
		}
	}
	isSink := func(f *ssa.Function) bool {
		return f != nil && conf.IsSink(utils.DecomposeFunction(f))
	}
	findings, err := channelflow.Analyze(fn, roots, isSink)
	if err != nil {
		pos := fn.Pos()
		var cfErr *channelflow.Error
		if errors.As(err, &cfErr) && cfErr.Pos != token.NoPos {
			pos = cfErr.Pos
		}
		pass.Reportf(pos, "channel flow analysis unavailable: %v; retaining standard diagnostics", err)
		return nil
	}
	return &channelFlowResult{
		findings:       findings,
		receiveDerived: receiveDerivedValues(fn),
		directTaint:    directTaintedNodes(sources),
	}
}

// owns reports whether the propagation-based report at a sink call is a
// coarse channel diagnostic now covered by the channel flow analysis: every
// tainted string argument derives from channel receives, and none is also
// tainted through a direct, channel-free path.
func (r *channelFlowResult) owns(call *ssa.Call) bool {
	mediated, direct := false, false
	for _, arg := range call.Call.Args {
		if !isStringType(arg.Type()) {
			continue
		}
		if r.receiveDerived[arg] {
			mediated = true
		}
		if n, ok := arg.(ssa.Node); ok && r.directTaint[n] {
			direct = true
		}
	}
	return mediated && !direct
}

// createsChannel reports whether fn contains a channel creation.
func createsChannel(fn *ssa.Function) bool {
	for _, b := range fn.Blocks {
		for _, instr := range b.Instrs {
			if _, ok := instr.(*ssa.MakeChan); ok {
				return true
			}
		}
	}
	return false
}

// receiveDerivedValues computes the set of SSA values in fn whose contents
// derive from channel receives (receives and select receive results,
// propagated through transparent value operations).
func receiveDerivedValues(fn *ssa.Function) map[ssa.Value]bool {
	derived := map[ssa.Value]bool{}
	var queue []ssa.Value
	push := func(v ssa.Value) {
		if !derived[v] {
			derived[v] = true
			queue = append(queue, v)
		}
	}
	for _, b := range fn.Blocks {
		for _, instr := range b.Instrs {
			switch i := instr.(type) {
			case *ssa.UnOp:
				if i.Op == token.ARROW {
					push(i)
				}
			case *ssa.Select:
				push(i)
			}
		}
	}
	for len(queue) > 0 {
		v := queue[0]
		queue = queue[1:]
		if v.Referrers() == nil {
			continue
		}
		for _, r := range *v.Referrers() {
			switch r.(type) {
			case *ssa.Phi, *ssa.Convert, *ssa.ChangeType, *ssa.BinOp, *ssa.Extract, *ssa.MakeInterface:
				if rv, ok := r.(ssa.Value); ok {
					push(rv)
				}
			}
		}
	}
	return derived
}

// directTaintedNodes computes the set of SSA nodes tainted by the given
// sources without crossing a channel operation (send, receive or select).
func directTaintedNodes(sources []*source.Source) map[ssa.Node]bool {
	tainted := map[ssa.Node]bool{}
	var queue []ssa.Node
	push := func(n ssa.Node) {
		if !tainted[n] {
			tainted[n] = true
			queue = append(queue, n)
		}
	}
	for _, s := range sources {
		push(s.Node)
	}
	for len(queue) > 0 {
		n := queue[0]
		queue = queue[1:]
		if n.Referrers() == nil {
			continue
		}
		for _, r := range *n.Referrers() {
			switch r.(type) {
			case *ssa.Phi, *ssa.Convert, *ssa.ChangeType, *ssa.BinOp, *ssa.Extract, *ssa.MakeInterface:
				if rn, ok := r.(ssa.Node); ok {
					push(rn)
				}
			}
		}
	}
	return tainted
}

func isStringType(t types.Type) bool {
	b, ok := t.Underlying().(*types.Basic)
	return ok && b.Info()&types.IsString != 0
}

// reportChannelFlow reports a channel flow finding. The message keeps the
// abstraction boundary explicit: the finding is a potential message leak
// path in the declared communication abstraction, not a confirmed concrete
// leak or a specific exploit.
func reportChannelFlow(conf *config.Config, pass *analysis.Pass, f channelflow.Finding) {
	var b strings.Builder
	b.WriteString("channel flow analysis: a source may reach a sink through channel messages")
	fmt.Fprintf(&b, "\n source: %v", pass.Fset.Position(f.Source))
	fmt.Fprintf(&b, "\n send: %v", pass.Fset.Position(f.Send))
	fmt.Fprintf(&b, "\n receive: %v", pass.Fset.Position(f.Receive))
	fmt.Fprintf(&b, "\n witness: %s", formatWitness(pass.Fset, f.Witness))
	b.WriteString("\n potential message leak in the declared communication abstraction; not a confirmed concrete leak or a specific exploit")
	if conf.ReportMessage != "" {
		fmt.Fprintf(&b, "\n %v", conf.ReportMessage)
	}
	pass.Reportf(f.Sink, b.String())
}

func formatWitness(fset *token.FileSet, w []channelflow.Step) string {
	parts := make([]string, len(w))
	for i, s := range w {
		pos := "-"
		if s.Pos != token.NoPos {
			pos = fset.Position(s.Pos).String()
		}
		parts[i] = fmt.Sprintf("%d:%s@%s", s.Actor, s.Action, pos)
	}
	return strings.Join(parts, " ")
}
