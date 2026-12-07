package expr

import (
	"fmt"
	"sort"

	"github.com/expr-lang/expr/ast"
	"github.com/expr-lang/expr/compiler"
	"github.com/expr-lang/expr/parser"
	"github.com/expr-lang/expr/vm"
)

// evaluator residualizes a checked expression against a set of known root
// values and an explicit set of unknown root fields. It never reimplements
// the arithmetic, comparison, collection, or conversion semantics of Expr:
// whenever a reached subtree no longer depends on any unknown field, the
// subtree is evaluated by the ordinary compiler and VM (evalNode) and frozen
// into a literal. Anything still depending on an unknown field is rebuilt as
// a residual source expression that ordinary Expr can compile and run later.
type evaluator struct {
	known   map[string]any
	unknown map[string]bool
	scopes  []map[string]*binding
	missing map[string]bool
}

// binding is a let-bound name while residualizing.
type binding struct {
	concrete bool // the value is a concrete literal; substitute it
	val      any  // the concrete value (when concrete)
	unknown  bool // the value depends on an unknown root field
}

// pval is the partial value of a subtree.
type pval struct {
	node  ast.Node // residual expression (a frozen literal when conc)
	val   any      // concrete value (when conc)
	known bool     // the subtree does not depend on any unknown root field
	conc  bool     // val holds a concrete, fully evaluated value
}

// concPval wraps a concrete literal value.
func concPval(val any) pval {
	return pval{node: valueToNode(val), val: val, known: true, conc: true}
}

// evalNode evaluates a self-contained subtree with the ordinary Expr compiler
// and VM. The subtree must not reference the environment, unknown fields, or
// free pointers; those stay residual instead.
func evalNode(node ast.Node) (any, error) {
	program, err := compiler.Compile(&parser.Tree{Node: node}, nil)
	if err != nil {
		return nil, err
	}
	return vm.Run(program, map[string]any{})
}

// freeze evaluates a reached, fully known operation and freezes the outcome
// into a literal. Results that cannot be represented as finite literal data
// are reported as errors.
func freeze(node ast.Node) (pval, error) {
	val, err := evalNode(node)
	if err != nil {
		return pval{}, err
	}
	if err := validateData(val); err != nil {
		return pval{}, fmt.Errorf("partial: result is not representable: %v", err)
	}
	return concPval(val), nil
}

// walk residualizes node. In reached mode (deferred=false) fully known
// operations are executed and frozen; in deferred mode (deferred=true) nothing
// is executed, known inputs are only captured as literals, so a branch that
// may be skipped never triggers its index reads or builtins early.
func (e *evaluator) walk(node ast.Node, deferred bool) (pval, error) {
	switch n := node.(type) {
	case *ast.NilNode:
		return concPval(nil), nil
	case *ast.IntegerNode:
		return concPval(n.Value), nil
	case *ast.FloatNode:
		return concPval(n.Value), nil
	case *ast.BoolNode:
		return concPval(n.Value), nil
	case *ast.StringNode:
		return concPval(n.Value), nil
	case *ast.IdentifierNode:
		return e.identifier(n)
	case *ast.PointerNode:
		// A pointer belongs to the enclosing predicate; it is residual but
		// does not depend on any unknown root field.
		return pval{node: &ast.PointerNode{Name: n.Name}, known: true}, nil
	case *ast.UnaryNode:
		return e.unary(n, deferred)
	case *ast.BinaryNode:
		return e.binary(n, deferred)
	case *ast.MemberNode:
		return e.member(n, deferred)
	case *ast.ConditionalNode:
		return e.conditional(n, deferred)
	case *ast.VariableDeclaratorNode:
		return e.variable(n, deferred)
	case *ast.ArrayNode:
		return e.array(n, deferred)
	case *ast.MapNode:
		return e.mapLiteral(n, deferred)
	case *ast.BuiltinNode:
		return e.builtin(n, deferred)
	}
	return pval{}, fmt.Errorf("partial: unsupported syntax %T", node)
}

func (e *evaluator) identifier(n *ast.IdentifierNode) (pval, error) {
	name := n.Value
	for i := len(e.scopes) - 1; i >= 0; i-- {
		if b, ok := e.scopes[i][name]; ok {
			if b.concrete {
				return concPval(b.val), nil
			}
			return pval{node: &ast.IdentifierNode{Value: name}, known: !b.unknown}, nil
		}
	}
	if e.unknown[name] {
		e.missing[name] = true
		return pval{node: &ast.IdentifierNode{Value: name}, known: false}, nil
	}
	if val, ok := e.known[name]; ok {
		return concPval(val), nil
	}
	return pval{}, fmt.Errorf("partial: undefined identifier %q", name)
}

func (e *evaluator) unary(n *ast.UnaryNode, deferred bool) (pval, error) {
	operand, err := e.walk(n.Node, deferred)
	if err != nil {
		return pval{}, err
	}
	next := &ast.UnaryNode{Operator: n.Operator, Node: operand.node}
	if operand.conc && !deferred {
		return freeze(next)
	}
	return pval{node: next, known: operand.known}, nil
}

func (e *evaluator) binary(n *ast.BinaryNode, deferred bool) (pval, error) {
	switch n.Operator {
	case "&&", "and", "||", "or":
		return e.logical(n, deferred)
	}
	left, err := e.walk(n.Left, deferred)
	if err != nil {
		return pval{}, err
	}
	right, err := e.walk(n.Right, deferred)
	if err != nil {
		return pval{}, err
	}
	next := &ast.BinaryNode{Operator: n.Operator, Left: left.node, Right: right.node}
	if left.conc && right.conc && !deferred {
		return freeze(next)
	}
	return pval{node: next, known: left.known && right.known}, nil
}

// logical keeps && and || lazy from left to right: a deciding left value
// short-circuits without touching the right side; an undecided left keeps the
// right side as a deferred residual.
func (e *evaluator) logical(n *ast.BinaryNode, deferred bool) (pval, error) {
	isAnd := n.Operator == "&&" || n.Operator == "and"
	left, err := e.walk(n.Left, deferred)
	if err != nil {
		return pval{}, err
	}
	if left.conc {
		b, ok := left.val.(bool)
		if !ok {
			if !deferred {
				return pval{}, fmt.Errorf("partial: invalid operation: logical operator on %T", left.val)
			}
		} else if isAnd {
			if !b {
				return concPval(false), nil
			}
			return e.walk(n.Right, deferred)
		} else {
			if b {
				return concPval(true), nil
			}
			return e.walk(n.Right, deferred)
		}
	}
	right, err := e.walk(n.Right, true)
	if err != nil {
		return pval{}, err
	}
	next := &ast.BinaryNode{Operator: n.Operator, Left: left.node, Right: right.node}
	return pval{node: next, known: left.known && right.known}, nil
}

// conditional evaluates a known condition and keeps only the selected branch;
// an unknown condition keeps both branches as deferred residuals without
// executing either.
func (e *evaluator) conditional(n *ast.ConditionalNode, deferred bool) (pval, error) {
	cond, err := e.walk(n.Cond, deferred)
	if err != nil {
		return pval{}, err
	}
	if cond.conc {
		if b, ok := cond.val.(bool); ok {
			if b {
				return e.walk(n.Exp1, deferred)
			}
			return e.walk(n.Exp2, deferred)
		}
		if !deferred {
			return pval{}, fmt.Errorf("partial: invalid operation: condition on %T", cond.val)
		}
	}
	exp1, err := e.walk(n.Exp1, true)
	if err != nil {
		return pval{}, err
	}
	exp2, err := e.walk(n.Exp2, true)
	if err != nil {
		return pval{}, err
	}
	next := &ast.ConditionalNode{Ternary: n.Ternary, Cond: cond.node, Exp1: exp1.node, Exp2: exp2.node}
	return pval{node: next, known: cond.known && exp1.known && exp2.known}, nil
}

func (e *evaluator) member(n *ast.MemberNode, deferred bool) (pval, error) {
	obj, err := e.walk(n.Node, deferred)
	if err != nil {
		return pval{}, err
	}
	prop, err := e.walk(n.Property, deferred)
	if err != nil {
		return pval{}, err
	}
	next := &ast.MemberNode{Node: obj.node, Property: prop.node}
	if obj.conc && prop.conc && !deferred {
		return freeze(next)
	}
	return pval{node: next, known: obj.known && prop.known}, nil
}

// variable handles let bindings. A concrete value is substituted and the
// binding dropped; any other value keeps the let so its eager evaluation (and
// a possible error) is preserved exactly once the unknown fields are filled.
func (e *evaluator) variable(n *ast.VariableDeclaratorNode, deferred bool) (pval, error) {
	val, err := e.walk(n.Value, deferred)
	if err != nil {
		return pval{}, err
	}
	if val.conc {
		e.pushScope(n.Name, &binding{concrete: true, val: val.val})
		body, err := e.walk(n.Expr, deferred)
		e.popScope()
		if err != nil {
			return pval{}, err
		}
		return body, nil
	}
	e.pushScope(n.Name, &binding{unknown: !val.known})
	body, err := e.walk(n.Expr, deferred)
	e.popScope()
	if err != nil {
		return pval{}, err
	}
	next := &ast.VariableDeclaratorNode{Name: n.Name, Value: val.node, Expr: body.node}
	return pval{node: next, known: val.known && body.known}, nil
}

func (e *evaluator) array(n *ast.ArrayNode, deferred bool) (pval, error) {
	nodes := make([]ast.Node, len(n.Nodes))
	vals := make([]any, len(n.Nodes))
	allConc, allKnown := true, true
	for i, el := range n.Nodes {
		p, err := e.walk(el, deferred)
		if err != nil {
			return pval{}, err
		}
		nodes[i] = p.node
		if p.conc {
			vals[i] = p.val
		} else {
			allConc = false
		}
		if !p.known {
			allKnown = false
		}
	}
	if allConc {
		return concPval(vals), nil
	}
	return pval{node: &ast.ArrayNode{Nodes: nodes}, known: allKnown}, nil
}

func (e *evaluator) mapLiteral(n *ast.MapNode, deferred bool) (pval, error) {
	pairs := make([]ast.Node, len(n.Pairs))
	vals := make(map[string]any, len(n.Pairs))
	allConc, allKnown := true, true
	for i, pn := range n.Pairs {
		pair := pn.(*ast.PairNode)
		key := pair.Key.(*ast.StringNode).Value
		vp, err := e.walk(pair.Value, deferred)
		if err != nil {
			return pval{}, err
		}
		pairs[i] = &ast.PairNode{Key: &ast.StringNode{Value: key}, Value: vp.node}
		if vp.conc {
			vals[key] = vp.val
		} else {
			allConc = false
		}
		if !vp.known {
			allKnown = false
		}
	}
	if allConc {
		return concPval(vals), nil
	}
	return pval{node: &ast.MapNode{Pairs: pairs}, known: allKnown}, nil
}

func (e *evaluator) builtin(n *ast.BuiltinNode, deferred bool) (pval, error) {
	switch n.Name {
	case "len":
		return e.plainBuiltin(n, deferred)
	case "sum":
		if len(n.Arguments) == 1 {
			return e.plainBuiltin(n, deferred)
		}
		return e.collectionBuiltin(n, deferred)
	case "map", "filter", "all", "any":
		return e.collectionBuiltin(n, deferred)
	}
	return pval{}, fmt.Errorf("partial: builtin %q is not supported", n.Name)
}

// plainBuiltin handles len and single-argument sum, which take no predicate.
func (e *evaluator) plainBuiltin(n *ast.BuiltinNode, deferred bool) (pval, error) {
	arg, err := e.walk(n.Arguments[0], deferred)
	if err != nil {
		return pval{}, err
	}
	next := &ast.BuiltinNode{Name: n.Name, Arguments: []ast.Node{arg.node}}
	if arg.conc && !deferred {
		return freeze(next)
	}
	return pval{node: next, known: arg.known}, nil
}

// collectionBuiltin handles map, filter, all, any, and two-argument sum. The
// predicate body is residualized in deferred mode so nothing per element runs
// early; only when the whole call no longer depends on unknown fields is it
// evaluated as a unit by the ordinary VM, which preserves the native
// iteration, short-circuit, and empty-collection behavior.
func (e *evaluator) collectionBuiltin(n *ast.BuiltinNode, deferred bool) (pval, error) {
	coll, err := e.walk(n.Arguments[0], deferred)
	if err != nil {
		return pval{}, err
	}
	pred := n.Arguments[1].(*ast.PredicateNode)
	body, err := e.walk(pred.Node, true)
	if err != nil {
		return pval{}, err
	}
	next := &ast.BuiltinNode{
		Name:      n.Name,
		Arguments: []ast.Node{coll.node, &ast.PredicateNode{Node: body.node}},
	}
	if coll.conc && body.known && !deferred {
		return freeze(next)
	}
	return pval{node: next, known: coll.known && body.known}, nil
}

func (e *evaluator) pushScope(name string, b *binding) {
	e.scopes = append(e.scopes, map[string]*binding{name: b})
}

func (e *evaluator) popScope() {
	e.scopes = e.scopes[:len(e.scopes)-1]
}

// valueToNode freezes concrete literal data into a fresh literal node. Map
// keys are sorted so the residual is canonical and independent of Go map
// traversal order.
func valueToNode(v any) ast.Node {
	switch x := v.(type) {
	case nil:
		return &ast.NilNode{}
	case bool:
		return &ast.BoolNode{Value: x}
	case int:
		return &ast.IntegerNode{Value: x}
	case float64:
		return &ast.FloatNode{Value: x}
	case string:
		return &ast.StringNode{Value: x}
	case []any:
		nodes := make([]ast.Node, len(x))
		for i, e := range x {
			nodes[i] = valueToNode(e)
		}
		return &ast.ArrayNode{Nodes: nodes}
	case map[string]any:
		keys := make([]string, 0, len(x))
		for k := range x {
			keys = append(keys, k)
		}
		sort.Strings(keys)
		pairs := make([]ast.Node, len(keys))
		for i, k := range keys {
			pairs[i] = &ast.PairNode{Key: &ast.StringNode{Value: k}, Value: valueToNode(x[k])}
		}
		return &ast.MapNode{Pairs: pairs}
	}
	return &ast.NilNode{}
}
