// (c) Copyright gosec's authors
//
// Licensed under the Apache License, Version 2.0 (the "License");
// you may not use this file except in compliance with the License.
// You may obtain a copy of the License at
//
//     http://www.apache.org/licenses/LICENSE-2.0
//
// Unless required by applicable law or agreed to in writing, software
// distributed under the License is distributed on an "AS IS" BASIS,
// WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
// See the License for the specific language governing permissions and
// limitations under the License.

package analyzers

import (
	"go/token"

	"golang.org/x/tools/go/analysis"
	"golang.org/x/tools/go/analysis/passes/buildssa"
	"golang.org/x/tools/go/ssa"

	"github.com/securego/gosec/v2/internal/ssautil"
	"github.com/securego/gosec/v2/issue"
)

// msgTLSKeyLogWriterEnabled only states that TLS key logging is still
// enabled on the configuration actually handed to crypto/tls.
const msgTLSKeyLogWriterEnabled = "TLS KeyLogWriter remains enabled on the configuration passed to crypto/tls" // #nosec G101 -- Message string includes API identifiers, not credentials.

func newTLSKeyLogWriterAnalyzer(id string, description string) *analysis.Analyzer {
	return &analysis.Analyzer{
		Name:     id,
		Doc:      description,
		Run:      runTLSKeyLogWriterAnalysis,
		Requires: []*analysis.Analyzer{buildssa.Analyzer},
	}
}

// keyLogMask is a bitmask of the states a tls.Config.KeyLogWriter field
// can be in on the paths leading to a program point.
type keyLogMask uint8

const (
	// keyLogOff: the field is known to be nil/unset on the path, either
	// because the config was never configured with a writer or because the
	// field was explicitly assigned nil.
	keyLogOff keyLogMask = 1 << iota
	// keyLogOn: the field is known to hold a non-nil writer on the path.
	keyLogOn
	// keyLogUnknown: the field holds a value whose nil-ness cannot be
	// decided statically. Unknown never raises an issue on its own.
	keyLogUnknown
)

func joinKeyLogMasks(a, b keyLogMask) keyLogMask {
	return a | b
}

// tlsKeyLogAnalyzer holds the analysis state shared across the functions of
// one package. Per-function environments are kept in tlsKeyLogFuncAnalysis.
type tlsKeyLogAnalyzer struct {
	pass        *analysis.Pass
	pkgPath     string
	issuesByPos map[token.Pos]*issue.Issue
	// active marks helpers currently being summarized, so recursive calls
	// degrade to unknown instead of looping forever.
	active map[*ssa.Function]bool
	depth  int
}

// tlsKeyLogSummary is the per-call-site effect of an in-package helper.
type tlsKeyLogSummary struct {
	// paramFinal records the joined field state of every *tls.Config
	// parameter at the helper's return points.
	paramFinal map[*ssa.Parameter]keyLogMask
	// resultByIndex records the joined field state of each *tls.Config
	// result value, keyed by its position in the result tuple.
	resultByIndex map[int]keyLogMask
}

// tlsKeyLogFuncAnalysis runs the block-environment fixpoint for a single
// function. Every environment maps the SSA value identifying a configuration
// to the state of its KeyLogWriter field at the corresponding program point.
type tlsKeyLogFuncAnalysis struct {
	analyzer *tlsKeyLogAnalyzer
	fn       *ssa.Function
	envIn    []map[ssa.Value]keyLogMask
	envOut   []map[ssa.Value]keyLogMask
	// tupleStates records the state of *tls.Config results produced by
	// helper calls that return tuples; SSA exposes those through
	// *ssa.Extract values keyed by the tuple-producing call.
	tupleStates map[ssa.Value]map[int]keyLogMask
}

func runTLSKeyLogWriterAnalysis(pass *analysis.Pass) (any, error) {
	ssaResult, err := ssautil.GetSSAResult(pass)
	if err != nil {
		return nil, err
	}

	a := &tlsKeyLogAnalyzer{
		pass:        pass,
		pkgPath:     pass.Pkg.Path(),
		issuesByPos: make(map[token.Pos]*issue.Issue),
		active:      make(map[*ssa.Function]bool),
	}

	for _, fn := range ssaResult.SSA.SrcFuncs {
		if fn == nil || fn.Blocks == nil || fn.Pkg == nil {
			continue
		}
		if fn.Pkg.Pkg == nil || fn.Pkg.Pkg.Path() != a.pkgPath {
			continue
		}
		// Nested functions are closures: their entry points are covered by
		// the unknown degradation at MakeClosure sites, so they are not
		// analyzed as standalone entry points.
		if fn.Parent() != nil {
			continue
		}
		// Entry points get unknown parameter seeds: nothing is known about
		// values passed in by callers outside the analyzed package.
		a.analyzeFunction(fn, nil)
	}

	if len(a.issuesByPos) == 0 {
		return nil, nil
	}

	issues := make([]*issue.Issue, 0, len(a.issuesByPos))
	for _, i := range a.issuesByPos {
		issues = append(issues, i)
	}
	return issues, nil
}

// analyzeFunction computes the KeyLogWriter state for every configuration
// value used in fn. paramSeeds binds parameters to caller-provided states
// when summarizing an in-package helper; nil seeds (the entry-point case)
// means every parameter starts unknown.
func (a *tlsKeyLogAnalyzer) analyzeFunction(fn *ssa.Function, paramSeeds map[ssa.Value]keyLogMask) *tlsKeyLogSummary {
	fa := &tlsKeyLogFuncAnalysis{
		analyzer:    a,
		fn:          fn,
		envIn:       make([]map[ssa.Value]keyLogMask, len(fn.Blocks)),
		envOut:      make([]map[ssa.Value]keyLogMask, len(fn.Blocks)),
		tupleStates: make(map[ssa.Value]map[int]keyLogMask),
	}

	seed := make(map[ssa.Value]keyLogMask)
	for _, param := range fn.Params {
		if paramSeeds != nil {
			if state, ok := paramSeeds[param]; ok {
				seed[param] = state
				continue
			}
		}
		seed[param] = keyLogUnknown
	}
	fa.envIn[0] = seed

	// Worklist fixpoint over the CFG. The state lattice is a bitmask joined
	// by union, so states only gain bits and iteration always converges,
	// including on loops and other back edges.
	inQueue := make([]bool, len(fn.Blocks))
	queue := []*ssa.BasicBlock{fn.Blocks[0]}
	inQueue[0] = true
	for len(queue) > 0 {
		block := queue[0]
		queue = queue[1:]
		inQueue[block.Index] = false

		out := fa.transfer(block)
		fa.envOut[block.Index] = out
		for _, succ := range block.Succs {
			merged := mergeEnvironment(fa.envIn[succ.Index], out)
			if !environmentEquals(merged, fa.envIn[succ.Index]) {
				fa.envIn[succ.Index] = merged
				if !inQueue[succ.Index] {
					queue = append(queue, succ)
					inQueue[succ.Index] = true
				}
			}
		}
	}

	return fa.summarize()
}

// transfer executes one block straight-line on top of its input environment.
func (fa *tlsKeyLogFuncAnalysis) transfer(block *ssa.BasicBlock) map[ssa.Value]keyLogMask {
	env := cloneEnvironment(fa.envIn[block.Index])
	for _, instr := range block.Instrs {
		switch v := instr.(type) {
		case *ssa.Store:
			fa.trackFieldStore(v, env)
		case *ssa.MakeClosure:
			// A closure may mutate any captured configuration at a time the
			// straight-line model cannot see, so captured configs go unknown.
			fa.taintClosureBindings(v, env)
		case *ssa.Call:
			fa.handleCall(block, v.Call, v, env, false)
		case *ssa.Go:
			// Concurrent use can race with any later field write, so the
			// arguments and any captured configuration degrade to unknown.
			fa.handleCall(block, v.Call, nil, env, true)
			fa.taintClosureBindings(v.Call.Value, env)
		case *ssa.Defer:
			// Deferred execution is ordered outside the straight-line view,
			// so configurations reaching a deferred call go unknown.
			fa.handleCall(block, v.Call, nil, env, true)
			fa.taintClosureBindings(v.Call.Value, env)
		}
	}
	return env
}

// taintClosureBindings marks every *tls.Config value captured by a closure
// value as unknown. Non-closure callees have nothing to taint here.
func (fa *tlsKeyLogFuncAnalysis) taintClosureBindings(value ssa.Value, env map[ssa.Value]keyLogMask) {
	closure, ok := value.(*ssa.MakeClosure)
	if !ok {
		return
	}
	for _, binding := range closure.Bindings {
		if !isTLSConfigPointerType(binding.Type()) {
			continue
		}
		for _, root := range configRoots(binding, 0) {
			env[root] = keyLogUnknown
		}
	}
}

// trackFieldStore applies a write to tls.Config.KeyLogWriter. Other fields
// are ignored, and writes through a phi pointer update every object the phi
// may select, which is sound because each of them may receive the write.
func (fa *tlsKeyLogFuncAnalysis) trackFieldStore(store *ssa.Store, env map[ssa.Value]keyLogMask) {
	fieldAddr, ok := store.Addr.(*ssa.FieldAddr)
	if !ok || !isTLSConfigPointerType(fieldAddr.X.Type()) {
		return
	}
	fieldName, ok := tlsConfigFieldName(fieldAddr)
	if !ok || fieldName != "KeyLogWriter" {
		return
	}

	state := fa.classifyWriterValue(store.Val, env)
	for _, root := range configRoots(fieldAddr.X, 0) {
		env[root] = state
	}
}

// classifyWriterValue resolves the nil-ness of a value written into
// KeyLogWriter. Parameters seeded from a helper call use the caller-provided
// state; every other value is classified structurally.
func (fa *tlsKeyLogFuncAnalysis) classifyWriterValue(v ssa.Value, env map[ssa.Value]keyLogMask) keyLogMask {
	if state, ok := env[v]; ok {
		return state
	}
	return classifyKeyLogWriter(v, 0)
}

// handleCall dispatches on the callee. resultValue is the *ssa.Call for
// ordinary calls (its result may itself be a *tls.Config) and nil for
// concurrent/deferred calls, which only taint their arguments.
func (fa *tlsKeyLogFuncAnalysis) handleCall(block *ssa.BasicBlock, common ssa.CallCommon, resultValue ssa.Value, env map[ssa.Value]keyLogMask, degrade bool) {
	if degrade || common.IsInvoke() {
		fa.taintArgumentsUnknown(common, env)
		fa.markUnknownResults(common, resultValue, env)
		return
	}

	callee := common.StaticCallee()
	if callee == nil {
		// Dynamic function values and builtins cannot be resolved to a body.
		fa.taintArgumentsUnknown(common, env)
		fa.markUnknownResults(common, resultValue, env)
		return
	}

	if _, isClosure := common.Value.(*ssa.MakeClosure); isClosure || callee.Parent() != nil {
		// Closures capture state that the per-call summary model cannot see.
		fa.taintArgumentsUnknown(common, env)
		fa.taintClosureBindings(common.Value, env)
		fa.markUnknownResults(common, resultValue, env)
		return
	}

	if entryArg, ok := tlsEntryArgument(callee, common.Args); ok {
		if fa.resolveState(block, entryArg, env, 0)&keyLogOn != 0 {
			fa.analyzer.addIssue(common.Pos())
		}
		return
	}

	if isTLSConfigClone(callee) {
		if resultValue != nil && len(common.Args) >= 1 {
			// Clone snapshots the field at the call point; later writes to
			// the original configuration must not alter the clone.
			env[resultValue] = fa.resolveState(block, common.Args[0], env, 0)
		}
		return
	}

	if !fa.analyzer.isResolvableHelper(callee) {
		// External-package helpers and other unanalyzable bodies can only
		// taint the configurations actually passed to them.
		fa.taintArgumentsUnknown(common, env)
		fa.markUnknownResults(common, resultValue, env)
		return
	}

	fa.applyInPackageHelper(block, callee, common, resultValue, env)
}

// applyInPackageHelper summarizes a helper from the same package using the
// caller's argument states as seeds. Each call is evaluated independently, so
// two calls sharing a helper never borrow each other's state.
func (fa *tlsKeyLogFuncAnalysis) applyInPackageHelper(block *ssa.BasicBlock, callee *ssa.Function, common ssa.CallCommon, resultValue ssa.Value, env map[ssa.Value]keyLogMask) {
	a := fa.analyzer
	if a.depth >= MaxDepth || a.active[callee] {
		// Recursion or excessive nesting: degrade only the values involved.
		fa.taintArgumentsUnknown(common, env)
		fa.markUnknownResults(common, resultValue, env)
		return
	}

	seeds := make(map[ssa.Value]keyLogMask)
	for i, param := range callee.Params {
		if i >= len(common.Args) {
			continue
		}
		if isTLSConfigPointerType(param.Type()) {
			seeds[param] = fa.resolveState(block, common.Args[i], env, 0)
		} else {
			// Writer parameters (e.g. an io.Writer stored into
			// KeyLogWriter) keep the nil-ness of the caller's argument.
			seeds[param] = classifyKeyLogWriter(common.Args[i], 0)
		}
	}

	a.active[callee] = true
	a.depth++
	summary := a.analyzeFunction(callee, seeds)
	a.depth--
	delete(a.active, callee)

	// Mutators: propagate the helper's final parameter state back onto the
	// caller's configuration objects.
	for i, param := range callee.Params {
		if !isTLSConfigPointerType(param.Type()) || i >= len(common.Args) {
			continue
		}
		state, ok := summary.paramFinal[param]
		if !ok {
			continue
		}
		for _, root := range configRoots(common.Args[i], 0) {
			env[root] = state
		}
	}

	// Constructors/passthrough helpers: bind the result value to the state
	// computed at the helper's return points.
	resultCount := callee.Signature.Results().Len()
	for resultIndex := 0; resultIndex < resultCount; resultIndex++ {
		state, ok := summary.resultByIndex[resultIndex]
		if !ok {
			continue
		}
		if resultCount == 1 {
			if resultValue != nil {
				env[resultValue] = state
			}
			continue
		}
		if resultValue != nil {
			byIndex := fa.tupleStates[resultValue]
			if byIndex == nil {
				byIndex = make(map[int]keyLogMask)
				fa.tupleStates[resultValue] = byIndex
			}
			byIndex[resultIndex] = state
		}
	}
}

// summarize collects the field state at every return point of the function.
func (fa *tlsKeyLogFuncAnalysis) summarize() *tlsKeyLogSummary {
	summary := &tlsKeyLogSummary{
		paramFinal:    make(map[*ssa.Parameter]keyLogMask),
		resultByIndex: make(map[int]keyLogMask),
	}

	for _, block := range fa.fn.Blocks {
		env := fa.envOut[block.Index]
		if env == nil {
			continue
		}
		ret, ok := block.Instrs[len(block.Instrs)-1].(*ssa.Return)
		if !ok {
			continue
		}

		for _, param := range fa.fn.Params {
			if !isTLSConfigPointerType(param.Type()) {
				continue
			}
			if state, ok := env[param]; ok {
				summary.paramFinal[param] = joinKeyLogMasks(summary.paramFinal[param], state)
			}
		}

		for resultIndex, result := range ret.Results {
			if !isTLSConfigPointerType(result.Type()) {
				continue
			}
			state := fa.resolveState(block, result, env, 0)
			summary.resultByIndex[resultIndex] = joinKeyLogMasks(summary.resultByIndex[resultIndex], state)
		}
	}

	return summary
}

// resolveState returns the field state mask reachable for v at block. Phi
// nodes are resolved edge by edge using each predecessor's exit environment,
// so a state written on a branch that selects another object is never counted
// for the unselected object.
func (fa *tlsKeyLogFuncAnalysis) resolveState(block *ssa.BasicBlock, v ssa.Value, env map[ssa.Value]keyLogMask, depth int) keyLogMask {
	if v == nil || depth > MaxDepth || block == nil {
		return keyLogUnknown
	}

	if phi, ok := v.(*ssa.Phi); ok {
		var state keyLogMask
		for i, edge := range phi.Edges {
			if i >= len(block.Preds) {
				continue
			}
			pred := block.Preds[i]
			predEnv := fa.envOut[pred.Index]
			state = joinKeyLogMasks(state, fa.resolveState(pred, edge, predEnv, depth+1))
		}
		return state
	}

	if state, ok := env[v]; ok {
		return state
	}
	if extract, ok := v.(*ssa.Extract); ok {
		if byIndex, ok := fa.tupleStates[extract.Tuple]; ok {
			if state, ok := byIndex[extract.Index]; ok {
				return state
			}
		}
	}

	switch x := v.(type) {
	case *ssa.Alloc:
		// A fresh configuration starts with the field unset.
		return keyLogOff
	case *ssa.Parameter, *ssa.FreeVar:
		return keyLogUnknown
	case *ssa.UnOp:
		if x.Op == token.MUL {
			return fa.resolveState(block, x.X, env, depth+1)
		}
	case *ssa.MakeInterface:
		return fa.resolveState(block, x.X, env, depth+1)
	case *ssa.ChangeType:
		return fa.resolveState(block, x.X, env, depth+1)
	case *ssa.TypeAssert:
		return fa.resolveState(block, x.X, env, depth+1)
	}
	return keyLogUnknown
}

// taintArgumentsUnknown marks every *tls.Config argument as unknown without
// touching any independent configuration held in the same environment.
func (fa *tlsKeyLogFuncAnalysis) taintArgumentsUnknown(common ssa.CallCommon, env map[ssa.Value]keyLogMask) {
	for _, arg := range common.Args {
		if !isTLSConfigPointerType(arg.Type()) {
			continue
		}
		for _, root := range configRoots(arg, 0) {
			env[root] = keyLogUnknown
		}
	}
}

// markUnknownResults records that *tls.Config values produced by an
// unresolvable call have an unknown field state.
func (fa *tlsKeyLogFuncAnalysis) markUnknownResults(common ssa.CallCommon, resultValue ssa.Value, env map[ssa.Value]keyLogMask) {
	if resultValue == nil {
		return
	}
	results := common.Signature().Results()
	if results.Len() == 1 {
		if isTLSConfigPointerType(results.At(0).Type()) {
			env[resultValue] = keyLogUnknown
		}
		return
	}
	byIndex := make(map[int]keyLogMask)
	for i := 0; i < results.Len(); i++ {
		if isTLSConfigPointerType(results.At(i).Type()) {
			byIndex[i] = keyLogUnknown
		}
	}
	if len(byIndex) > 0 {
		fa.tupleStates[resultValue] = byIndex
	}
}

// isResolvableHelper reports whether callee is an ordinary, non-closure
// function of the analyzed package with an available body.
func (a *tlsKeyLogAnalyzer) isResolvableHelper(callee *ssa.Function) bool {
	if callee == nil || callee.Blocks == nil || callee.Parent() != nil || callee.Synthetic != "" {
		return false
	}
	if callee.Pkg == nil || callee.Pkg.Pkg == nil {
		return false
	}
	return callee.Pkg.Pkg.Path() == a.pkgPath
}

func (a *tlsKeyLogAnalyzer) addIssue(pos token.Pos) {
	if pos == token.NoPos {
		return
	}
	if _, exists := a.issuesByPos[pos]; exists {
		return
	}
	a.issuesByPos[pos] = newIssue(a.pass.Analyzer.Name, msgTLSKeyLogWriterEnabled,
		a.pass.Fset, pos, issue.High, issue.High)
}

// configRoots flattens the pointer-identity chain of a *tls.Config value to
// the concrete values it may denote. Direct pointer aliasing and phi
// selections are followed; other indirection stays unknown.
func configRoots(v ssa.Value, depth int) []ssa.Value {
	if v == nil || depth > MaxDepth {
		return nil
	}
	if isTLSConfigPointerType(v.Type()) {
		switch x := v.(type) {
		case *ssa.Phi:
			var roots []ssa.Value
			for _, edge := range x.Edges {
				roots = append(roots, configRoots(edge, depth+1)...)
			}
			return roots
		case *ssa.UnOp:
			if x.Op == token.MUL {
				return configRoots(x.X, depth+1)
			}
		case *ssa.MakeInterface:
			return configRoots(x.X, depth+1)
		case *ssa.ChangeType:
			return configRoots(x.X, depth+1)
		case *ssa.TypeAssert:
			return configRoots(x.X, depth+1)
		}
		return []ssa.Value{v}
	}

	switch x := v.(type) {
	case *ssa.MakeInterface:
		return configRoots(x.X, depth+1)
	case *ssa.ChangeType:
		return configRoots(x.X, depth+1)
	case *ssa.TypeAssert:
		return configRoots(x.X, depth+1)
	case *ssa.UnOp:
		if x.Op == token.MUL {
			return configRoots(x.X, depth+1)
		}
	}
	return nil
}

// classifyKeyLogWriter decides the field state implied by a writer value.
// Nil constants disable the field, concrete non-nil values enable it, and
// parameters or unresolvable calls remain unknown.
func classifyKeyLogWriter(v ssa.Value, depth int) keyLogMask {
	if v == nil || depth > MaxDepth {
		return keyLogUnknown
	}
	switch x := v.(type) {
	case *ssa.Const:
		if isNilValue(v) {
			return keyLogOff
		}
		return keyLogOn
	case *ssa.Parameter, *ssa.FreeVar, *ssa.Builtin, *ssa.Lookup, *ssa.Call:
		// Values whose runtime nil-ness cannot be decided from local logic:
		// parameters, captured variables, map/channel operations and
		// unresolvable calls.
		return keyLogUnknown
	case *ssa.Global:
		// A Global denotes the address of a package-level variable and is
		// always non-nil (e.g. &pkgBuffer). Loading its value is a UnOp.
		return keyLogOn
	case *ssa.UnOp:
		if x.Op == token.MUL {
			return classifyKeyLogWriter(x.X, depth+1)
		}
		// Channel receives and other unary values stay unknown.
		return keyLogUnknown
	case *ssa.Phi:
		var state keyLogMask
		for _, edge := range x.Edges {
			state = joinKeyLogMasks(state, classifyKeyLogWriter(edge, depth+1))
		}
		return state
	case *ssa.MakeInterface:
		return classifyKeyLogWriter(x.X, depth+1)
	case *ssa.ChangeType:
		return classifyKeyLogWriter(x.X, depth+1)
	case *ssa.TypeAssert:
		return classifyKeyLogWriter(x.X, depth+1)
	default:
		// Local allocations and other concrete non-nil values are known
		// writers.
		return keyLogOn
	}
}

// tlsEntryArgument returns the *tls.Config argument of a real crypto/tls
// entry point. Same-named methods of other receivers are rejected here
// because the callee package and identity must match exactly.
func tlsEntryArgument(callee *ssa.Function, args []ssa.Value) (ssa.Value, bool) {
	if callee == nil || callee.Pkg == nil || callee.Pkg.Pkg == nil {
		return nil, false
	}
	if callee.Pkg.Pkg.Path() != "crypto/tls" {
		return nil, false
	}
	switch callee.Name() {
	case "Client", "Server", "NewListener":
	default:
		return nil, false
	}
	for _, arg := range args {
		if isTLSConfigPointerType(arg.Type()) {
			return arg, true
		}
	}
	return nil, false
}

// isTLSConfigClone matches (*crypto/tls.Config).Clone only.
func isTLSConfigClone(callee *ssa.Function) bool {
	if callee == nil || callee.Name() != "Clone" {
		return false
	}
	if callee.Pkg == nil || callee.Pkg.Pkg == nil || callee.Pkg.Pkg.Path() != "crypto/tls" {
		return false
	}
	recv := callee.Signature.Recv()
	if recv == nil {
		return false
	}
	return isTLSConfigPointerType(recv.Type())
}

func cloneEnvironment(env map[ssa.Value]keyLogMask) map[ssa.Value]keyLogMask {
	if len(env) == 0 {
		return make(map[ssa.Value]keyLogMask)
	}
	out := make(map[ssa.Value]keyLogMask, len(env))
	for k, v := range env {
		out[k] = v
	}
	return out
}

func mergeEnvironment(in, predecessor map[ssa.Value]keyLogMask) map[ssa.Value]keyLogMask {
	if len(in) == 0 && len(predecessor) == 0 {
		return nil
	}
	out := cloneEnvironment(in)
	for k, v := range predecessor {
		out[k] = joinKeyLogMasks(out[k], v)
	}
	return out
}

func environmentEquals(a, b map[ssa.Value]keyLogMask) bool {
	if len(a) != len(b) {
		return false
	}
	for k, v := range a {
		if b[k] != v {
			return false
		}
	}
	return true
}
