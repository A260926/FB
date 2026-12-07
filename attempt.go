package raymond

import (
	"reflect"
	"runtime"

	"github.com/aymerick/raymond/ast"
)

// attemptHelperName is the name of the builtin attempt block.
const attemptHelperName = "attempt"

// RenderFailure describes the error captured by an attempt block.
//
// When the body of an {{#attempt}} block fails, a RenderFailure is exposed to
// its fallback block through the @failure private variable, and to Go helpers
// through Options.Data("failure").
type RenderFailure struct {
	// Message is the original error description.
	Message string

	// Line is the 1-based line number, in the template where the failure
	// actually happened, of the node being evaluated when the error occurred.
	// When a partial could not be parsed or found, it is the line of the
	// statement that invoked the partial.
	Line int

	// Partials lists the names of the partials that had been entered, from the
	// root template to the innermost one. A partial that failed to parse or be
	// found is included even though it could not be entered. It is empty when
	// the failure happens outside of any partial.
	Partials []string

	// Cause is the original error. It can be inspected with errors.Is.
	Cause error
}

// Error implements the error interface.
func (f *RenderFailure) Error() string {
	return f.Message
}

// Unwrap exposes the original error to errors.Is and errors.As.
func (f *RenderFailure) Unwrap() error {
	return f.Cause
}

// evalError wraps an evaluation error together with the location at which it
// happened. It is the value panicked by evalVisitor.errPanic, so that attempt
// blocks can recover ordinary evaluation errors while runtime errors and
// non-error panics keep propagating to the top of the rendering.
type evalError struct {
	// err is the original error.
	err error

	// node is the node being evaluated when the error happened.
	node ast.Node

	// line is the 1-based line number of the failing node, in the template
	// that contains it.
	line int

	// partials is the root-to-inner chain of partials entered at failure time.
	partials []string
}

// Error implements the error interface.
func (e *evalError) Error() string {
	return e.err.Error()
}

// Unwrap exposes the original error to errors.Is and errors.As.
func (e *evalError) Unwrap() error {
	return e.err
}

// errPanic panics an evalError for the given error at the current node.
//
// The panic value stays an ordinary error, but carries the location and
// partial chain needed by attempt blocks.
func (v *evalVisitor) errPanic(err error) {
	node := v.curNode
	line := 0
	if node != nil {
		line = node.Location().Line
	}

	panic(&evalError{
		err:      err,
		node:     node,
		line:     line,
		partials: v.partialChain(),
	})
}

// classifyPanic turns a value recovered from an evaluation panic into an
// evalError. Runtime errors (such as nil dereferences) and non-error panic
// values are re-panicked: they must not be swallowed as card failures.
//
// It must be fed the result of recover() called directly by the deferred
// function, since recover() only works in that context.
func (v *evalVisitor) classifyPanic(e interface{}) *evalError {
	if e == nil {
		return nil
	}

	switch p := e.(type) {
	case runtime.Error:
		panic(e)
	case *evalError:
		return p
	case error:
		// Ordinary errors panicked by user or third-party code: anchor them at
		// the node currently being evaluated.
		node := v.curNode
		line := 0
		if node != nil {
			line = node.Location().Line
		}

		return &evalError{
			err:      p,
			node:     node,
			line:     line,
			partials: v.partialChain(),
		}
	default:
		panic(e)
	}
}

// renderFailure turns a recovered evalError into the RenderFailure exposed to
// the fallback block.
func renderFailure(e *evalError) *RenderFailure {
	line := e.line
	if line == 0 && e.node != nil {
		line = e.node.Location().Line
	}

	return &RenderFailure{
		Message:  e.err.Error(),
		Line:     line,
		Partials: append([]string(nil), e.partials...),
		Cause:    e.err,
	}
}

// evalSnapshot captures the evaluation state that an attempt fallback must
// restart from. A failed each, with, partial or block helper must not leave
// the contexts, @index data frame, block parameter aliases, block stack,
// expression stack or entered partials it pushed.
type evalSnapshot struct {
	ctx          []reflect.Value
	dataFrame    *DataFrame
	blockParams  []map[string]interface{}
	blocks       []*ast.BlockStatement
	exprs        []*ast.Expression
	partialNames []string
	curNode      ast.Node
}

// snapshotEval stores the current evaluation state.
func (v *evalVisitor) snapshotEval() *evalSnapshot {
	return &evalSnapshot{
		ctx:          append([]reflect.Value(nil), v.ctx...),
		dataFrame:    v.dataFrame,
		blockParams:  append([]map[string]interface{}(nil), v.blockParams...),
		blocks:       append([]*ast.BlockStatement(nil), v.blocks...),
		exprs:        append([]*ast.Expression(nil), v.exprs...),
		partialNames: append([]string(nil), v.partialNames...),
		curNode:      v.curNode,
	}
}

// restoreEval puts the visitor back into the captured state. The expression
// memoization map is intentionally discarded for a fresh one: its entries
// belong to expressions whose evaluation did not finish successfully.
func (v *evalVisitor) restoreEval(snap *evalSnapshot) {
	v.ctx = append([]reflect.Value(nil), snap.ctx...)
	v.dataFrame = snap.dataFrame
	v.blockParams = append([]map[string]interface{}(nil), snap.blockParams...)
	v.blocks = append([]*ast.BlockStatement(nil), snap.blocks...)
	v.exprs = append([]*ast.Expression(nil), snap.exprs...)
	v.partialNames = append([]string(nil), snap.partialNames...)
	v.exprFunc = make(map[*ast.Expression]bool)
	v.curNode = snap.curNode
}
