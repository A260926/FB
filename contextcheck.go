package jet

import (
	"fmt"
	"path/filepath"
	"reflect"
	"strings"
)

// contentRef describes which list of nodes a {{yield content}} would execute
// in the current composition, mirroring the runtime st.content closure.
type contentRef struct {
	list  *ListNode
	outer *contentRef
}

type analyzeFrame struct {
	path string
	line int
	what string
}

type callKey struct {
	kind    uint8
	node    uintptr
	owner   *Template
	ctxSig  string
	content uintptr
	blocks  uintptr
}

type activeNodeKey struct {
	kind    uint8
	node    uintptr
	owner   *Template
	content uintptr
	blocks  uintptr
}

const (
	analyzeKindRoot    uint8 = 1
	analyzeKindBlock   uint8 = 2
	analyzeKindContent uint8 = 3
)

const maxContextAnalysisDepth = 1000

// contextAnalyzer performs a static dry-run of the template composition. It
// tracks HTML context through extends/block/yield/include and control flow,
// rejecting dynamic output in structural positions and requiring all control
// flow paths to converge on the same context.
//
// It is shared by all executions of a Set (as it only depends on parsed
// templates) but is not safe for concurrent use; Runtime.executeTemplate
// serializes access.
type contextAnalyzer struct {
	set *Set

	frames []analyzeFrame
	depth  int

	// location of the node currently being analyzed, used for errors raised
	// outside analyzeNode (e.g. recursion detection)
	curPath    string
	curLine    int
	rootPath   string
	rootLine   int
	hasCurrent bool

	done       map[callKey]htmlContext
	activeNode map[activeNodeKey]htmlContext
	contentIDs map[string]uintptr

	blocks map[string]*BlockNode
}

func newContextAnalyzer(s *Set) *contextAnalyzer {
	return &contextAnalyzer{
		set:        s,
		done:       make(map[callKey]htmlContext),
		activeNode: make(map[activeNodeKey]htmlContext),
		contentIDs: make(map[string]uintptr),
	}
}

func contextSignature(c htmlContext) string {
	return fmt.Sprintf("%d|%s|%t|%t|%d|%t|%t|%s|%s", c.state, c.tagName, c.closingTag, c.selfClosing, c.urlPart, c.urlSeenNonWS, c.urlFullUsed, c.attrName, c.rawTag)
}

func (a *contextAnalyzer) contentID(ref *contentRef) uintptr {
	if ref == nil || ref.list == nil {
		return 0
	}
	outer := a.contentID(ref.outer)
	key := fmt.Sprintf("%p|%d", ref.list, outer)
	if id, ok := a.contentIDs[key]; ok {
		return id
	}
	id := uintptr(len(a.contentIDs) + 1)
	a.contentIDs[key] = id
	return id
}

func (a *contextAnalyzer) fail(format string, args ...interface{}) error {
	msg := fmt.Sprintf(format, args...)
	path, line := a.rootPath, a.rootLine
	if a.hasCurrent {
		path, line = a.curPath, a.curLine
	}
	var b strings.Builder
	fmt.Fprintf(&b, "Jet Runtime Error (%q:%d): HTML context error: %s", filepath.ToSlash(path), line, msg)
	if len(a.frames) > 0 {
		b.WriteString("; called from ")
		parts := make([]string, 0, len(a.frames))
		for i := len(a.frames) - 1; i >= 0; i-- {
			f := a.frames[i]
			parts = append(parts, fmt.Sprintf("%s at %q:%d", f.what, filepath.ToSlash(f.path), f.line))
		}
		b.WriteString(strings.Join(parts, ", "))
	}
	return fmt.Errorf("%s", b.String())
}

func (a *contextAnalyzer) errorAt(node Node, format string, args ...interface{}) error {
	a.curPath = node.templatePath()
	a.curLine = node.line()
	a.hasCurrent = true
	err := a.fail(format, args...)
	a.hasCurrent = false
	return err
}

func (a *contextAnalyzer) pushFrame(what string, node Node) {
	a.frames = append(a.frames, analyzeFrame{path: node.templatePath(), line: node.line(), what: what})
}

func (a *contextAnalyzer) popFrame() {
	a.frames = a.frames[:len(a.frames)-1]
}

func nodePtr(v interface{}) uintptr {
	return reflect.ValueOf(v).Pointer()
}

// templateRoot mirrors execution: the root of the top-most extended template.
// Blocks are looked up in the template that entered the chain (owner), while
// this returns the root actually executed.
func templateRoot(t *Template) (*Template, *ListNode) {
	root := t.Root
	for t.extends != nil {
		t = t.extends
		root = t.Root
	}
	return t, root
}

// checkTemplate verifies that executing t starting at ctx (with the given
// ambient content list) never produces a structurally unsafe HTML context.
// Because the analysis mirrors execution, the runtime simply replays the same
// state machine; the analysis runs before any expression is evaluated.
func (a *contextAnalyzer) checkTemplate(t *Template, ctx htmlContext, amb *contentRef, blocks map[string]*BlockNode) error {
	owner := t
	_, root := templateRoot(t)
	if root == nil {
		return nil
	}
	if blocks == nil {
		blocks = owner.processedBlocks
	}
	a.blocks = blocks
	a.rootPath = owner.Name
	a.rootLine = 1
	a.hasCurrent = false
	_, err := a.analyzeCached(analyzeKindRoot, root, ctx, amb, owner, func(rootAmb *contentRef) (htmlContext, error) {
		return a.analyzeList(root, ctx, rootAmb, owner)
	})
	if err != nil {
		return fmt.Errorf("%v", err)
	}
	return nil
}

func (a *contextAnalyzer) analyzeList(list *ListNode, ctx htmlContext, amb *contentRef, owner *Template) (htmlContext, error) {
	if list == nil {
		return ctx, nil
	}
	for _, node := range list.Nodes {
		var err error
		ctx, err = a.analyzeNode(node, ctx, amb, owner)
		if err != nil {
			return ctx, err
		}
	}
	return ctx, nil
}

func (a *contextAnalyzer) analyzeNode(node Node, ctx htmlContext, amb *contentRef, owner *Template) (htmlContext, error) {
	a.curPath = node.templatePath()
	a.curLine = node.line()
	a.hasCurrent = true
	defer func() { a.hasCurrent = false }()

	switch node := node.(type) {
	case *TextNode:
		if msg := ctx.consumeStaticText(node.Text); msg != "" {
			return ctx, a.errorAt(node, "%s", msg)
		}
		return ctx, nil

	case *ActionNode:
		if node.Pipe == nil {
			return ctx, nil
		}
		if err := a.checkUnsafeAction(node.Pipe); err != nil {
			return ctx, err
		}
		if _, msg := ctx.beginAction(); msg != "" {
			return ctx, a.errorAt(node, "%s", msg)
		}
		return ctx, nil

	case *IfNode:
		branchCtx, err := a.analyzeList(node.List, ctx, amb, owner)
		if err != nil {
			return ctx, err
		}
		otherCtx := ctx
		if node.ElseList != nil {
			otherCtx, err = a.analyzeList(node.ElseList, ctx, amb, owner)
			if err != nil {
				return ctx, err
			}
		}
		if branchCtx != otherCtx {
			return ctx, a.errorAt(node, "if branches leave inconsistent HTML contexts (%s vs %s)", branchCtx.String(), otherCtx.String())
		}
		return branchCtx, nil

	case *RangeNode:
		bodyCtx, err := a.analyzeList(node.List, ctx, amb, owner)
		if err != nil {
			return ctx, err
		}
		if bodyCtx != ctx {
			return ctx, a.errorAt(node, "loop body leaves HTML context %s but entered at %s; zero or multiple iterations would produce different structure", bodyCtx.String(), ctx.String())
		}
		if node.ElseList != nil {
			elseCtx, err := a.analyzeList(node.ElseList, ctx, amb, owner)
			if err != nil {
				return ctx, err
			}
			if elseCtx != ctx {
				return ctx, a.errorAt(node, "loop else branch leaves HTML context %s but entered at %s", elseCtx.String(), ctx.String())
			}
		}
		return ctx, nil

	case *TryNode:
		tryCtx, err := a.analyzeList(node.List, ctx, amb, owner)
		if err != nil {
			return ctx, err
		}
		catchCtx := ctx
		if node.Catch != nil {
			catchCtx, err = a.analyzeList(node.Catch.List, ctx, amb, owner)
			if err != nil {
				return ctx, err
			}
		}
		if tryCtx != catchCtx {
			return ctx, a.errorAt(node, "try and catch branches leave inconsistent HTML contexts (%s vs %s)", tryCtx.String(), catchCtx.String())
		}
		return tryCtx, nil

	case *YieldNode:
		if node.IsContent {
			if amb == nil || amb.list == nil {
				return ctx, nil
			}
			a.pushFrame("content yielded from", node)
			defer a.popFrame()
			return a.analyzeContent(amb.list, ctx, amb.outer, owner)
		}
		if block, found := a.blocks[node.Name]; found && block != nil {
			blockAmb := amb
			if node.Content != nil {
				blockAmb = &contentRef{list: node.Content, outer: amb}
			}
			a.pushFrame("yielded from", node)
			defer a.popFrame()
			return a.analyzeBlock(block, ctx, blockAmb, owner)
		}
		return ctx, a.errorAt(node, "unresolved block %q during HTML context analysis", node.Name)

	case *BlockNode:
		block, found := a.blocks[node.Name]
		if !found || block == nil {
			block = node
		}
		blockAmb := amb
		if block.Content != nil {
			blockAmb = &contentRef{list: block.Content, outer: amb}
		}
		a.pushFrame("block declared at", node)
		defer a.popFrame()
		return a.analyzeBlock(block, ctx, blockAmb, owner)

	case *IncludeNode:
		if staticName, ok := staticTemplateName(node.Name); ok {
			t, err := a.set.getSiblingTemplate(staticName, node.TemplatePath, true)
			if err != nil {
				return ctx, a.errorAt(node, "including %q: %v", staticName, err)
			}
			a.pushFrame("included from", node)
			defer a.popFrame()
			return a.checkTemplateInclude(t, ctx, amb, node, t.processedBlocks)
		}
		// Dynamic include: deferred until the concrete template is known at
		// execution time (executeInclude performs the check then).
		return ctx, nil

	case *ReturnNode:
		return ctx, nil
	}
	return ctx, nil
}

func (a *contextAnalyzer) analyzeContent(list *ListNode, ctx htmlContext, outer *contentRef, owner *Template) (htmlContext, error) {
	// At runtime the content closure restores the ambient content that was
	// active before the block was yielded, so the content list executes with
	// that outer ambient, not with itself.
	end, err := a.analyzeCached(analyzeKindContent, list, ctx, outer, owner, func(_ *contentRef) (htmlContext, error) {
		return a.analyzeList(list, ctx, outer, owner)
	})
	return end, err
}

func (a *contextAnalyzer) analyzeBlock(block *BlockNode, ctx htmlContext, amb *contentRef, owner *Template) (htmlContext, error) {
	end, err := a.analyzeCached(analyzeKindBlock, block, ctx, amb, owner, func(blockAmb *contentRef) (htmlContext, error) {
		return a.analyzeList(block.List, ctx, blockAmb, owner)
	})
	return end, err
}

func (a *contextAnalyzer) checkTemplateInclude(t *Template, ctx htmlContext, amb *contentRef, node Node, blocks map[string]*BlockNode) (htmlContext, error) {
	owner := t
	_, root := templateRoot(t)
	if root == nil {
		return ctx, nil
	}
	prevBlocks := a.blocks
	a.blocks = blocks
	defer func() { a.blocks = prevBlocks }()
	end, err := a.analyzeCached(analyzeKindRoot, root, ctx, amb, owner, func(includeAmb *contentRef) (htmlContext, error) {
		return a.analyzeList(root, ctx, includeAmb, owner)
	})
	if err != nil {
		return ctx, err
	}
	return end, nil
}

// analyzeCached runs compute for a (kind,node,owner,HTML context,ambient
// content) combination, memoizing the resulting context per HTML context.
// Recursion that re-enters the same node at the same HTML context is treated
// as converged; re-entry at a different context is reported as inconsistent.
func (a *contextAnalyzer) analyzeCached(kind uint8, node interface{}, ctx htmlContext, amb *contentRef, owner *Template, compute func(*contentRef) (htmlContext, error)) (htmlContext, error) {
	if a.depth >= maxContextAnalysisDepth {
		return ctx, a.fail("template composition exceeds maximum analysis depth (%d); recursive composition did not converge", maxContextAnalysisDepth)
	}
	cid := a.contentID(amb)
	bid := nodePtr(a.blocks)
	key := callKey{kind: kind, node: nodePtr(node), owner: owner, ctxSig: contextSignature(ctx), content: cid, blocks: bid}
	nkey := activeNodeKey{kind: kind, node: nodePtr(node), owner: owner, content: cid, blocks: bid}
	if prev, ok := a.activeNode[nkey]; ok {
		if prev != ctx {
			return ctx, a.fail("recursive template composition re-entered with inconsistent HTML context (%s vs %s)", prev.String(), ctx.String())
		}
		return prev, nil
	}
	if end, ok := a.done[key]; ok {
		return end, nil
	}
	a.depth++
	defer func() { a.depth-- }()
	a.activeNode[nkey] = ctx
	defer delete(a.activeNode, nkey)

	computeCtx, err := compute(amb)
	if err != nil {
		return ctx, err
	}
	// Blocks and content lists are analyzed against the HTML context of each
	// invocation position; their result is propagated because the block's
	// escaped output advances that position (e.g. a full URL interpolation).
	a.done[key] = computeCtx
	return computeCtx, nil
}

func staticTemplateName(expr Expression) (string, bool) {
	if s, ok := expr.(*StringNode); ok {
		return s.Text, true
	}
	return "", false
}

// checkUnsafeAction rejects writes that intentionally bypass contextual
// escaping before the expression is evaluated.
func (a *contextAnalyzer) checkUnsafeAction(pipe *PipeNode) error {
	for _, cmd := range pipe.Cmds {
		switch base := cmd.BaseExpr.(type) {
		case *IdentifierNode:
			switch base.Ident {
			case "raw", "unsafe", "safeHtml", "safeJs", "writeJson":
				return a.errorAt(base, "%q is a SafeWriter and bypasses contextual HTML escaping, which is not allowed when contextual autoescaping is enabled", base.Ident)
			}
		}
	}
	return nil
}

// safeWriterName returns the well-known built-in name for a SafeWriter value
// if it is one of Jet's default writers.
func safeWriterName(term reflect.Value) string {
	if !term.IsValid() || term.Type() != safeWriterType {
		return ""
	}
	ptr := term.Pointer()
	for name, v := range defaultVariables {
		if v.Kind() != reflect.Func || v.Type() != safeWriterType {
			continue
		}
		if v.Pointer() == ptr {
			return name
		}
	}
	return ""
}
