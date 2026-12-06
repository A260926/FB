package pongo2

import "fmt"

// renderState holds the per-execution template inheritance state.
//
// Dynamic {% extends %} tags select their parent at execution time, so the
// active inheritance chain cannot live on the shared, parsed Template AST.
// Instead every render owns a renderState reachable through its
// ExecutionContext: concurrent renders of the same cached template get
// independent chains and block override state.
//
// The chain is built by executing the extends nodes from the entry template
// up to the outermost layout (root). Each link is recorded once: an extends
// expression is evaluated exactly one time per render even though the chain
// is later walked several times.
type renderState struct {
	// parents maps a template in the active chain to the template it extends
	// within this render. Static extends are inserted before execution so the
	// chain can be walked without re-running static extends nodes.
	parents map[*Template]*Template

	// children is the reverse map of parents and mirrors what Template.child
	// used to store on the shared AST.
	children map[*Template]*Template

	// visited tracks normalized template identities of the chain currently
	// being resolved, for cycle detection. Independent includes start a new
	// renderState, so including the same layout twice is not a cycle.
	visited map[string]bool
}

func newRenderState() *renderState {
	return &renderState{
		parents:  make(map[*Template]*Template),
		children: make(map[*Template]*Template),
		visited:  make(map[string]bool),
	}
}

// renderState returns the render state shared by this execution and all of
// its child contexts, creating one on the entry context when missing.
func (ctx *ExecutionContext) renderState() *renderState {
	state, _ := ctx.tagState[renderStateKey].(*renderState)
	if state == nil {
		state = newRenderState()
		ctx.tagState[renderStateKey] = state
	}
	return state
}

// renderStateKey is the tagState key under which the active renderState lives.
var renderStateKey = &struct{ name string }{name: "pongo2.renderState"}

// markVisited records the loader-normalized identity of a template that is
// part of the chain currently being resolved.
func (state *renderState) markVisited(tpl *Template) {
	state.visited[tpl.name] = true
}

// setStaticParent records a parse-time (static string) extends link and
// detects cycles using the loader-normalized template identity. Static links
// are inserted while the chain is resolved, without re-evaluating anything.
func (state *renderState) setStaticParent(child, parent *Template) error {
	if _, exists := state.parents[child]; exists {
		return nil
	}
	if state.visited[parent.name] {
		return fmt.Errorf("extends cycle detected: template '%s' is already part of the inheritance chain", parent.name)
	}
	state.visited[parent.name] = true
	state.parents[child] = parent
	state.children[parent] = child
	return nil
}

// linkParent records a dynamically resolved extends link and detects cycles
// using the loader-normalized template identity.
func (state *renderState) linkParent(child, parent *Template) error {
	if state.visited[parent.name] {
		return fmt.Errorf("extends cycle detected: template '%s' is already part of the inheritance chain", parent.name)
	}
	state.visited[parent.name] = true
	state.parents[child] = parent
	state.children[parent] = child
	return nil
}

// parentOf returns the dynamically/statically selected parent of tpl within
// this render, or nil when tpl is the outermost layout.
func (state *renderState) parentOf(tpl *Template) *Template {
	return state.parents[tpl]
}

// rootOf walks the selected chain from tpl up to the outermost layout.
func (state *renderState) rootOf(tpl *Template) *Template {
	root := tpl
	for {
		parent := state.parentOf(root)
		if parent == nil {
			return root
		}
		root = parent
	}
}

// chainOf returns the active inheritance chain starting at tpl, ordered from
// the entry template up to the outermost layout.
func (state *renderState) chainOf(tpl *Template) []*Template {
	chain := make([]*Template, 0, 4)
	for current := tpl; current != nil; current = state.parentOf(current) {
		chain = append(chain, current)
	}
	return chain
}
