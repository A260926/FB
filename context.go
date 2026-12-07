package pongo2

import (
	"errors"
	"fmt"
	"maps"
)

// A Context type provides constants, variables, instances or functions to a template.
//
// pongo2 automatically provides meta-information or functions through the "pongo2"-key.
// Currently, context["pongo2"] contains the following keys:
//  1. version: returns the version string
//
// Template examples for accessing items from your context:
//
//	{{ myconstant }}
//	{{ myfunc("test", 42) }}
//	{{ user.name }}
//	{{ pongo2.version }}
type Context map[string]any

func (c Context) checkForValidIdentifiers() error {
	for k, v := range c {
		if !isValidIdentifier(k) {
			return &Error{
				Sender:    "checkForValidIdentifiers",
				OrigError: fmt.Errorf("context-key '%s' (value: '%+v') is not a valid identifier", k, v),
			}
		}
	}
	return nil
}

func isValidIdentifier(s string) bool {
	if len(s) == 0 {
		return false
	}
	for i := range s {
		if !isValidIdentifierChar(s[i]) {
			return false
		}
	}
	return true
}

func isValidIdentifierChar(c byte) bool {
	return (c >= 'a' && c <= 'z') ||
		(c >= 'A' && c <= 'Z') ||
		(c >= '0' && c <= '9') ||
		c == '_'
}

// Update updates this context with the key/value-pairs from another context.
func (c Context) Update(other Context) Context {
	maps.Copy(c, other)
	return c
}

// filterOverrideMap is an immutable per-render snapshot of filter replacements.
// It maps filter names to the FilterFunction that must be used for the whole
// render. It is built once at the render entry point and is never mutated
// afterwards, so child contexts can share the same instance safely.
type filterOverrideMap map[string]FilterFunction

// lookup returns the per-render override for name, or nil when this render
// uses the TemplateSet's registered binding. A nil map is a valid receiver.
func (m filterOverrideMap) lookup(name string) FilterFunction {
	if m == nil {
		return nil
	}
	return m[name]
}

// ExecutionContext holds the runtime state during template rendering.
//
// Custom tags receive this in their Execute() method. Use NewChildExecutionContext
// to create scoped child contexts within tags.
//
// Context hierarchy:
//   - Public: User data (READ-ONLY)
//   - Private: Scoped engine data (copied per child context)
//   - Shared: Global state (same instance across all contexts)
type ExecutionContext struct {
	// The template being executed (provides config, inheritance, and TemplateSet access).
	template *Template

	// Tracks recursive macro call depth; errors if exceeding maxMacroDepth.
	macroDepth int

	// When true, {{ variable }} output is HTML-escaped. Toggle with {% autoescape %}.
	// The |safe filter bypasses escaping.
	Autoescape bool

	// User-provided data from Execute(). Treat as READ-ONLY to avoid side effects.
	Public Context

	// Engine-managed scoped data (e.g., "forloop" from {% for %}, variables
	// from {% set %}, or macros). Child contexts receive a copy, enabling
	// isolated modifications.
	Private Context

	// Data shared across all contexts during a single render. Use for cross-scope
	// tag communication.
	Shared Context

	// filterOverrides holds the per-render filter replacement snapshot. It is
	// shared unchanged by every child context (blocks, block.Super, macros,
	// loops) and propagated to included templates, so an entire page render
	// uses the same bindings. nil means the TemplateSet registry is used.
	filterOverrides filterOverrideMap

	// tagState stores per-execution mutable state for tags that need it
	// (e.g., cycle index, ifchanged last values). Keyed by the tag node
	// pointer to ensure each tag instance has its own state. This map is
	// shared across all child contexts within a single execution, so tags
	// maintain consistent state regardless of nesting depth.
	tagState map[any]any
}

var pongo2MetaContext = Context{
	"version": Version,
}

func newExecutionContext(tpl *Template, ctx Context, overrides filterOverrideMap) *ExecutionContext {
	privateCtx := make(Context)

	// Make the pongo2-related funcs/vars available to the context
	privateCtx["pongo2"] = pongo2MetaContext

	return &ExecutionContext{
		template: tpl,

		Public:          ctx,
		Private:         privateCtx,
		Shared:          make(Context),
		Autoescape:      tpl.set.autoescape,
		filterOverrides: overrides,
		tagState:        make(map[any]any),
	}
}

// NewChildExecutionContext creates a new execution context that inherits from
// a parent context. The child context shares the same Public context and Shared
// context as the parent, but gets its own Private context (pre-populated with
// copies of the parent's private data). This is useful for custom tags that need
// to create isolated scopes while maintaining access to the template's data.
//
// The per-render filter override snapshot is shared unchanged, so blocks,
// block.Super, macros and loops render with the same filter bindings as the
// rest of the page.
func NewChildExecutionContext(parent *ExecutionContext) *ExecutionContext {
	newctx := &ExecutionContext{
		template: parent.template,

		Public:          parent.Public,
		Private:         make(Context),
		Autoescape:      parent.Autoescape,
		filterOverrides: parent.filterOverrides,
		tagState:        parent.tagState,
	}
	newctx.Shared = parent.Shared

	// Copy all existing private items
	newctx.Private.Update(parent.Private)

	return newctx
}

func (ctx *ExecutionContext) Error(msg string, token *Token) error {
	return ctx.OrigError(errors.New(msg), token)
}

// resolveFilter returns the FilterFunction bound to name for this render.
// A per-render override (see Template.ExecuteWithFilters) takes precedence;
// otherwise the TemplateSet's registry is consulted. It returns nil when the
// filter is not registered, mirroring a direct map lookup on the set.
func (ctx *ExecutionContext) resolveFilter(name string) FilterFunction {
	if fn := ctx.filterOverrides.lookup(name); fn != nil {
		return fn
	}
	return ctx.template.set.filters[name]
}

// applyFilter invokes the filter bound to name for this render, preferring a
// per-render override over the TemplateSet registry. The not-found error
// matches TemplateSet.ApplyFilter so existing tag error handling is unchanged.
func (ctx *ExecutionContext) applyFilter(name string, value, param *Value) (*Value, error) {
	fn := ctx.resolveFilter(name)
	if fn == nil {
		return nil, &Error{
			Sender:    "applyfilter",
			OrigError: fmt.Errorf("filter with name '%s' not found", name),
		}
	}

	// Make sure param is a *Value
	if param == nil {
		param = AsValue(nil)
	}

	return fn(value, param)
}

func (ctx *ExecutionContext) OrigError(err error, token *Token) error {
	filename := ctx.template.name
	var line, col int
	if token != nil {
		// No tokens available
		// TODO: Add location (from where?)
		filename = token.Filename
		line = token.Line
		col = token.Col
	}
	return &Error{
		Template:  ctx.template,
		Filename:  filename,
		Line:      line,
		Column:    col,
		Token:     token,
		Sender:    "execution",
		OrigError: err,
	}
}

func (ctx *ExecutionContext) Logf(format string, args ...any) {
	ctx.template.set.logf(format, args...)
}
