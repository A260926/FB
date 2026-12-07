package amber

import (
	"fmt"
	"go/ast"
	gp "go/parser"
	"sort"
	"strings"

	"github.com/eknkc/amber/parser"
)

const (
	componentDefinePrefix = "amber_cc_"
	slotDefinePrefix      = "amber_slot_"
	componentRTVar        = "$__amber_rt"
)

type componentGenMode int

const (
	genMain componentGenMode = iota
	genComponent
	genSlot
)

// componentPlan is the result of the compile-time analysis of the component
// (recursive mixin + named content slot) system. It is rebuilt for every
// CompileWriter invocation and only used while generating the template source;
// the returned *template.Template carries no mutable compiler state.
type componentPlan struct {
	uid          int
	mixins       []*parser.Mixin
	calls        []*parser.MixinCall
	fills        []*parser.Fill
	signatures   map[string]map[string]int // mixin name -> slot name -> yield arity
	component    map[string]bool           // mixin names compiled as runtime components
	callDefine   map[*parser.MixinCall]string
	slotDefine   map[*parser.Fill]string
	fillCaptures map[*parser.Fill][]string
	directFill   map[*parser.Fill]bool
	activeCall   *parser.MixinCall
	activeSlots  map[string]*parser.Fill
}

// walkCtx carries lexical context while walking the parsed Amber tree.
type walkCtx struct {
	mixin  *parser.Mixin // nearest enclosing mixin definition
	inFill bool          // currently inside a fill block body
}

// walkComponentTree walks every node of the Amber tree, including the blocks
// attached to tags, conditions, each loops, mixins, mixin calls and fills.
func walkComponentTree(n parser.Node, ctx walkCtx, fn func(parser.Node, walkCtx)) {
	if n == nil {
		return
	}

	fn(n, ctx)

	switch v := n.(type) {
	case *parser.Block:
		for _, child := range v.Children {
			walkComponentTree(child, ctx, fn)
		}
	case *parser.Tag:
		if v.Block != nil {
			walkComponentTree(v.Block, ctx, fn)
		}
	case *parser.Comment:
		if v.Block != nil {
			walkComponentTree(v.Block, ctx, fn)
		}
	case *parser.Condition:
		if v.Positive != nil {
			walkComponentTree(v.Positive, ctx, fn)
		}
		if v.Negative != nil {
			walkComponentTree(v.Negative, ctx, fn)
		}
	case *parser.Each:
		if v.Block != nil {
			walkComponentTree(v.Block, ctx, fn)
		}
	case *parser.Mixin:
		if v.Block != nil {
			walkComponentTree(v.Block, walkCtx{mixin: v}, fn)
		}
	case *parser.MixinCall:
		if v.Block != nil {
			walkComponentTree(v.Block, ctx, fn)
		}
	case *parser.Fill:
		if v.Block != nil {
			walkComponentTree(v.Block, walkCtx{mixin: ctx.mixin, inFill: true}, fn)
		}
	}
}

// failAt panics with the same "Amber Error ... Line/Column" formatting used by
// the rest of the compiler, so every new semantic error points at the Amber
// source position (and filename when known).
func (c *Compiler) failAt(pos parser.SourcePosition, format string, args ...interface{}) {
	msg := fmt.Sprintf(format, args...)
	if len(pos.Filename) > 0 {
		panic(fmt.Sprintf("Amber Error in <%s>: %s - Line: %d, Column: %d, Length: %d",
			pos.Filename, msg, pos.LineNum, pos.ColNum, pos.TokenLength))
	}
	panic(fmt.Sprintf("Amber Error: %s - Line: %d, Column: %d, Length: %d",
		msg, pos.LineNum, pos.ColNum, pos.TokenLength))
}

func sortedSlotNames(sigs map[string]int) string {
	names := make([]string, 0, len(sigs))
	for name := range sigs {
		names = append(names, name)
	}
	sort.Strings(names)
	return strings.Join(names, ", ")
}

// buildComponentPlan collects the component graph, runs all compile-time
// component/slot validation and assigns the generated template names.
func (c *Compiler) buildComponentPlan() *componentPlan {
	p := &componentPlan{
		signatures:   map[string]map[string]int{},
		component:    map[string]bool{},
		callDefine:   map[*parser.MixinCall]string{},
		slotDefine:   map[*parser.Fill]string{},
		fillCaptures: map[*parser.Fill][]string{},
		directFill:   map[*parser.Fill]bool{},
	}
	c.plan = p
	c.genMode = genMain

	// Collect definitions, calls and fills in source order and assign stable
	// ids used in generated template names.
	walkComponentTree(c.node, walkCtx{}, func(n parser.Node, ctx walkCtx) {
		switch v := n.(type) {
		case *parser.Mixin:
			p.mixins = append(p.mixins, v)
			c.mixins[v.Name] = v
		case *parser.MixinCall:
			p.uid++
			v.UID = p.uid
			p.calls = append(p.calls, v)
		case *parser.Fill:
			p.uid++
			v.UID = p.uid
			p.fills = append(p.fills, v)
		case *parser.Yield:
			p.uid++
			v.UID = p.uid
		}
	})

	// Yield placement and per-mixin slot signature (arity declared by the
	// first yield of each slot name).
	walkComponentTree(c.node, walkCtx{}, func(n parser.Node, ctx walkCtx) {
		y, ok := n.(*parser.Yield)
		if !ok {
			return
		}

		if ctx.mixin == nil || ctx.inFill {
			c.failAt(y.SourcePosition, "yield %q is only allowed inside a mixin definition", y.Name)
		}

		sigs := p.signatures[ctx.mixin.Name]
		if sigs == nil {
			sigs = map[string]int{}
			p.signatures[ctx.mixin.Name] = sigs
		}

		arity := len(y.Args)
		if previous, declared := sigs[y.Name]; declared && previous != arity {
			c.failAt(y.SourcePosition,
				"slot %q of mixin %q was first yielded with %d argument(s), but this yield passes %d",
				y.Name, ctx.mixin.Name, previous, arity)
		} else {
			sigs[y.Name] = arity
		}
	})

	// Fill rules for every mixin call: target must exist, every fill must
	// name a declared slot, fills for one slot are unique and the fill formal
	// parameter count must match the yield arity.
	for _, call := range p.calls {
		target := c.mixins[call.Name]
		if target == nil {
			c.failAt(call.SourcePosition, "unknown mixin %q", call.Name)
		}

		if call.Block == nil {
			continue
		}

		seenSlots := map[string]bool{}
		for _, child := range call.Block.Children {
			fill, ok := child.(*parser.Fill)
			if !ok {
				continue
			}

			p.directFill[fill] = true

			for _, param := range fill.Params {
				if !isSlotParameter(param) {
					c.failAt(fill.SourcePosition,
						"invalid fill parameter %q in fill %q: slot parameters must be $-prefixed names such as $label",
						param, fill.Name)
				}
			}

			sigs := p.signatures[call.Name]
			arity, declared := sigs[fill.Name]
			if !declared {
				c.failAt(fill.SourcePosition,
					"fill %q provides slot %q which is not declared by any yield in mixin %q (available slots: %s)",
					fill.Name, fill.Name, call.Name, sortedSlotNames(sigs))
			}

			if seenSlots[fill.Name] {
				c.failAt(fill.SourcePosition,
					"duplicate fill for slot %q in call to mixin %q: each slot may be filled at most once per call",
					fill.Name, call.Name)
			}
			seenSlots[fill.Name] = true

			if len(fill.Params) != arity {
				c.failAt(fill.SourcePosition,
					"fill %q declares %d parameter(s) but yield %q in mixin %q declares %d argument(s)",
					fill.Name, len(fill.Params), fill.Name, call.Name, arity)
			}
		}
	}

	// A fill must be a direct child of a mixin call block.
	for _, fill := range p.fills {
		if !p.directFill[fill] {
			c.failAt(fill.SourcePosition,
				"fill %q must be placed directly inside the indented block of a mixin call", fill.Name)
		}
	}

	// Mixins that contain slots always use the runtime component path.
	for name, sigs := range p.signatures {
		if len(sigs) > 0 {
			p.component[name] = true
		}
	}

	// Mixins participating in a direct or mutual recursion cycle also need
	// the runtime path so the compiler never expands a recursive body forever.
	edges := map[string]map[string]bool{}
	walkComponentTree(c.node, walkCtx{}, func(n parser.Node, ctx walkCtx) {
		call, ok := n.(*parser.MixinCall)
		if !ok || ctx.mixin == nil {
			return
		}
		if edges[ctx.mixin.Name] == nil {
			edges[ctx.mixin.Name] = map[string]bool{}
		}
		edges[ctx.mixin.Name][call.Name] = true
	})
	for _, mixin := range p.mixins {
		if componentInCycle(mixin.Name, edges) {
			p.component[mixin.Name] = true
		}
	}

	// Generated template names for every runtime call site and every fill.
	for _, call := range p.calls {
		if p.component[call.Name] {
			p.callDefine[call] = fmt.Sprintf("%s%d", componentDefinePrefix, call.UID)
		}
	}
	for _, fill := range p.fills {
		p.slotDefine[fill] = fmt.Sprintf("%s%d", slotDefinePrefix, fill.UID)
	}
	// Compute capture sets after every fill is known (the closure spans
	// nested fills).
	captureCache := map[*parser.Fill][]string{}
	for _, fill := range p.fills {
		p.fillCaptures[fill] = c.fillCaptureNames(fill, captureCache)
	}

	return p
}

func isSlotParameter(name string) bool {
	if len(name) < 2 || name[0] != '$' {
		return false
	}
	for i := 1; i < len(name); i++ {
		r := rune(name[i])
		if r == '_' || r == '-' || (r >= '0' && r <= '9') || (r >= 'a' && r <= 'z') || (r >= 'A' && r <= 'Z') {
			continue
		}
		return false
	}
	return true
}

// componentInCycle reports whether start can reach itself through mixin call
// edges (including a direct self call).
func componentInCycle(start string, edges map[string]map[string]bool) bool {
	visited := map[string]bool{start: true}
	queue := []string{start}
	for len(queue) > 0 {
		current := queue[0]
		queue = queue[1:]
		for next := range edges[current] {
			if next == start {
				return true
			}
			if !visited[next] {
				visited[next] = true
				queue = append(queue, next)
			}
		}
	}
	return false
}

// dollarIdentNames parses Amber expressions the same way visitRawInterpolation
// does and returns the $-variable names referenced by it (without the leading
// "$"). The bare "$" data root is excluded.
func dollarIdentNames(expr string) []string {
	expr = strings.TrimSpace(expr)
	if expr == "" {
		return nil
	}

	replaced := strings.Replace(expr, "$", dollar, -1)
	file, err := gp.ParseExpr(replaced)
	if err != nil {
		return nil
	}

	names := map[string]bool{}
	ast.Inspect(file, func(node ast.Node) bool {
		ident, ok := node.(*ast.Ident)
		if !ok {
			return true
		}
		if !strings.HasPrefix(ident.Name, dollar) {
			return true
		}
		if ident.Name == dollar {
			return true // bare "$" is the template data root
		}
		names[strings.TrimPrefix(ident.Name, dollar)] = true
		return true
	})

	result := make([]string, 0, len(names))
	for name := range names {
		result = append(result, name)
	}
	sort.Strings(result)
	return result
}

// walkFillOwn walks a fill body for the purpose of analyzing the fill's own
// lexical scope. Unlike walkComponentTree it stops at nested Fill boundaries:
// a nested fill is compiled as its own slot template with its own parameter
// scope, so variables referenced inside it do not belong to the outer fill.
func walkFillOwn(n parser.Node, fn func(parser.Node)) {
	if n == nil {
		return
	}

	fn(n)

	switch v := n.(type) {
	case *parser.Block:
		for _, child := range v.Children {
			walkFillOwn(child, fn)
		}
	case *parser.Tag:
		if v.Block != nil {
			walkFillOwn(v.Block, fn)
		}
	case *parser.Comment:
		if v.Block != nil {
			walkFillOwn(v.Block, fn)
		}
	case *parser.Condition:
		if v.Positive != nil {
			walkFillOwn(v.Positive, fn)
		}
		if v.Negative != nil {
			walkFillOwn(v.Negative, fn)
		}
	case *parser.Each:
		if v.Block != nil {
			walkFillOwn(v.Block, fn)
		}
	case *parser.Mixin:
		if v.Block != nil {
			walkFillOwn(v.Block, fn)
		}
	case *parser.MixinCall:
		if v.Block != nil {
			walkFillOwn(v.Block, fn)
		}
	case *parser.Fill:
		// Boundary: the fill body is a separate slot template.
		return
	}
}

// fillExpressionNames collects the $-variable names referenced by every
// expression-bearing node in the walked subtree.
func fillExpressionNames(block *parser.Block) map[string]bool {
	referenced := map[string]bool{}
	addExpression := func(expr string) {
		for _, name := range dollarIdentNames(expr) {
			referenced[name] = true
		}
	}

	walkFillOwn(block, func(n parser.Node) {
		switch v := n.(type) {
		case *parser.Text:
			for _, match := range textInterpolateRegexp.FindAllStringSubmatch(v.Value, -1) {
				addExpression(match[1])
			}
		case *parser.Tag:
			for _, attr := range v.Attributes {
				if !attr.IsRaw && attr.Value != "" {
					addExpression(attr.Value)
				}
				if attr.Condition != "" {
					addExpression(attr.Condition)
				}
			}
		case *parser.Condition:
			addExpression(v.Expression)
		case *parser.Each:
			addExpression(v.Expression)
		case *parser.Assignment:
			addExpression(v.Expression)
		case *parser.MixinCall:
			for _, arg := range v.Args {
				addExpression(arg)
			}
		case *parser.Yield:
			for _, arg := range v.Args {
				addExpression(arg)
			}
		}
	})

	return referenced
}

// fillBoundNames returns the names bound inside a fill's own scope: its formal
// parameters plus assignment targets and each variables in its body.
func fillBoundNames(fill *parser.Fill) map[string]bool {
	bound := map[string]bool{}
	for _, param := range fill.Params {
		bound[strings.TrimPrefix(param, "$")] = true
	}
	walkFillOwn(fill.Block, func(n parser.Node) {
		switch v := n.(type) {
		case *parser.Assignment:
			if v.X != "" {
				bound[strings.TrimPrefix(v.X, "$")] = true
			}
		case *parser.Each:
			if v.X != "" {
				bound[strings.TrimPrefix(v.X, "$")] = true
			}
			if v.Y != "" {
				bound[strings.TrimPrefix(v.Y, "$")] = true
			}
		}
	})
	return bound
}

// descendantFills returns every Fill node nested anywhere inside fill's body
// (including fills reached through nested call blocks).
func descendantFills(fill *parser.Fill) []*parser.Fill {
	result := make([]*parser.Fill, 0)
	walkComponentTree(fill.Block, walkCtx{}, func(n parser.Node, ctx walkCtx) {
		if f, ok := n.(*parser.Fill); ok && f != fill {
			result = append(result, f)
		}
	})
	return result
}

// fillCaptureNames computes the caller lexical variables that must be carried
// in the fill's capture map and bound by its slot define prologue. Besides the
// fill's own free variables, the closure includes capture names required by
// nested fills (their cap actions are emitted inside this slot's generated
// scope). Names bound locally by the fill (parameters, assignments, each
// variables) are never captured.
func (c *Compiler) fillCaptureNames(fill *parser.Fill, cache map[*parser.Fill][]string) []string {
	if cached, ok := cache[fill]; ok {
		return cached
	}

	names := map[string]bool{}
	for name := range fillExpressionNames(fill.Block) {
		names[name] = true
	}
	for bound := range fillBoundNames(fill) {
		delete(names, bound)
	}

	for _, nested := range descendantFills(fill) {
		for _, name := range c.fillCaptureNames(nested, cache) {
			names[name] = true
		}
	}
	for bound := range fillBoundNames(fill) {
		delete(names, bound)
	}

	result := make([]string, 0, len(names))
	for name := range names {
		result = append(result, name)
	}
	sort.Strings(result)
	cache[fill] = result
	return result
}

// rootData returns the Go template expression addressing the original Execute
// data value. The main template stream keeps dot as the data; component and
// slot defines receive a descriptor whose Root field carries it.
func (c *Compiler) rootData() string {
	if c.genMode == genComponent || c.genMode == genSlot {
		return ".Root"
	}
	return "."
}

// rootField returns the Go template expression for a named field of the
// original Execute data (bare Amber identifiers such as "Name").
func (c *Compiler) rootField(name string) string {
	if c.genMode == genComponent || c.genMode == genSlot {
		return ".Root." + name
	}
	return "." + name
}

// writeRuntimePrologue emits the per-Execute runtime session creation at the top
// of the main template body.
func (c *Compiler) writeRuntimePrologue() {
	limit := c.MixinDepthLimit
	if limit == 0 {
		limit = DefaultMixinDepthLimit
	}
	c.write(fmt.Sprintf(`{{%s := __amber_rt_new %d}}`, componentRTVar, limit))
}

// emitComponentTemplates emits one named define per runtime mixin call site
// (the component body specialized with that call's fill bindings) and one
// named define per fill block. All boundaries are ordinary {{template}}
// actions in the single html/template parse, so contextual escaping is
// provided by html/template itself.
func (c *Compiler) emitComponentTemplates(p *componentPlan) {
	for _, call := range p.calls {
		defName, ok := p.callDefine[call]
		if !ok {
			continue
		}
		target := c.mixins[call.Name]
		if target == nil || target.Block == nil {
			continue
		}

		c.genMode = genComponent
		p.activeCall = call
		p.activeSlots = map[string]*parser.Fill{}
		if call.Block != nil {
			for _, child := range call.Block.Children {
				if fill, ok := child.(*parser.Fill); ok {
					p.activeSlots[fill.Name] = fill
				}
			}
		}

		c.write(`{{define "` + defName + `"}}`)
		c.write(fmt.Sprintf(`{{%s := .RT}}`, componentRTVar))
		for i, param := range target.Args {
			c.write(fmt.Sprintf(`{{%s := index .Args %d}}`, param, i))
		}
		c.visitBlock(target.Block)
		c.write(`{{end}}`)
	}

	for _, fill := range p.fills {
		defName, ok := p.slotDefine[fill]
		if !ok {
			continue
		}

		c.genMode = genSlot
		c.write(`{{define "` + defName + `"}}`)
		c.write(fmt.Sprintf(`{{%s := .RT}}`, componentRTVar))
		for i, param := range fill.Params {
			c.write(fmt.Sprintf(`{{%s := index .Args %d}}`, param, i))
		}
		for _, name := range p.fillCaptures[fill] {
			c.write(fmt.Sprintf(`{{$%s := index .Cap %q}}`, name, name))
		}
		if fill.Block != nil {
			c.visitBlock(fill.Block)
		}
		c.write(`{{end}}`)
	}

	c.genMode = genMain
	p.activeCall = nil
	p.activeSlots = nil
}

// visitComponentCall emits the runtime call sequence for a mixin call that is
// compiled as a runtime component: capture tables, depth-checked activation,
// the native template invocation of the call-site specialized define and the
// matching depth leave.
func (c *Compiler) visitComponentCall(call *parser.MixinCall) {
	p := c.plan
	defName := p.callDefine[call]

	// Build one capture map per provided fill from the caller lexical scope.
	capEntries := make([]string, 0)
	if call.Block != nil {
		for _, child := range call.Block.Children {
			fill, ok := child.(*parser.Fill)
			if !ok {
				continue
			}

			capVar := c.tempvar()
			pairs := make([]string, 0, len(p.fillCaptures[fill]))
			for _, name := range p.fillCaptures[fill] {
				pairs = append(pairs, fmt.Sprintf(`%q $%s`, name, name))
			}
			c.write(fmt.Sprintf(`{{%s := __amber_slot_cap %s}}`, capVar, strings.Join(pairs, " ")))
			capEntries = append(capEntries, fmt.Sprintf(`%q %s`, fill.Name, capVar))
		}
	}

	capsVar := c.tempvar()
	c.write(fmt.Sprintf(`{{%s := __amber_slot_caps %s}}`, capsVar, strings.Join(capEntries, " ")))

	// Compile argument pipelines first: expression codegen may emit temporary
	// variable actions that must precede the enter action.
	argPipes := make([]string, 0, len(call.Args))
	for _, arg := range call.Args {
		argPipes = append(argPipes, c.visitRawInterpolation(arg))
	}

	actVar := c.tempvar()
	c.write(fmt.Sprintf(`{{%s := __amber_component_enter %s %q %s %s`,
		actVar, componentRTVar, call.Name, c.rootData(), capsVar))
	for _, pipe := range argPipes {
		c.write(" " + pipe)
	}
	c.write(`}}`)

	c.write(fmt.Sprintf(`{{template %q %s}}`, defName, actVar))

	leaveVar := c.tempvar()
	c.write(fmt.Sprintf(`{{%s := __amber_component_leave %s %s}}`,
		leaveVar, componentRTVar, actVar))

	// Non-fill children of the call block are ordinary content and keep the
	// historical behavior of rendering at the call site after the call.
	if call.Block != nil {
		for _, child := range call.Block.Children {
			if _, ok := child.(*parser.Fill); ok {
				continue
			}
			c.visit(child)
		}
	}
}

// visitYield emits a native {{template}} invocation of the fill bound by the
// current call-site specialized component define. A slot absent from the call
// produces no output. Yield argument expressions are compiled as ordinary
// template pipelines, so they are evaluated on every execution of the action.
func (c *Compiler) visitYield(yield *parser.Yield) {
	p := c.plan
	if c.genMode != genComponent || p == nil {
		c.failAt(yield.SourcePosition, "yield %q is only allowed inside a mixin definition", yield.Name)
	}

	fill := p.activeSlots[yield.Name]
	if fill == nil {
		return
	}

	argPipes := make([]string, 0, len(yield.Args))
	for _, arg := range yield.Args {
		argPipes = append(argPipes, c.visitRawInterpolation(arg))
	}

	slotVar := c.tempvar()
	c.write(fmt.Sprintf(`{{%s := __amber_slot_data . %q`, slotVar, yield.Name))
	for _, pipe := range argPipes {
		c.write(" " + pipe)
	}
	c.write(`}}`)

	c.write(fmt.Sprintf(`{{template %q %s}}`, p.slotDefine[fill], slotVar))
}

// visitFill is only reached if a fill node is visited outside its dedicated
// slot define; validation normally rejects that placement first.
func (c *Compiler) visitFill(fill *parser.Fill) {
	c.failAt(fill.SourcePosition,
		"fill %q must be placed directly inside the indented block of a mixin call", fill.Name)
}
