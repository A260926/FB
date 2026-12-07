package expr

import (
	"errors"
	"fmt"
	"math"
	"reflect"
	"sort"

	"github.com/expr-lang/expr/ast"
	"github.com/expr-lang/expr/checker"
	"github.com/expr-lang/expr/conf"
	"github.com/expr-lang/expr/parser"
)

// PartialProgram is a rule compiled for partial evaluation. It is created by
// CompilePartial and consumed by RunPartial. A PartialProgram is immutable
// after compilation: any number of requests may evaluate it, sequentially,
// interleaved, or concurrently, without affecting each other or the plan.
type PartialProgram struct {
	tree   *parser.Tree
	fields map[string]bool
}

// PartialResult is the outcome of a partial evaluation.
//
// When Known is true the result is fully determined: Value holds the
// independently owned result, Missing is empty and Residual is empty.
//
// When Known is false, Value is nil and Residual holds a readable source
// expression that depends only on the unknown fields listed in Missing
// (deduplicated, sorted). Filling those fields and running the residual with
// the plain expr.Compile/expr.Run yields the same value as the original rule
// over the complete input; no known field from this request is needed again.
type PartialResult struct {
	Known    bool
	Value    any
	Missing  []string
	Residual string
}

// CompilePartial compiles a rule for partial evaluation. It accepts only
// Env(map[string]any) describing the complete field types and Optimize(bool);
// every other option (host functions, ConstExpr, custom visitors, operator
// overloading, result-type options, relaxed strictness, and so on) is
// rejected with an error. The rule is parsed and type checked exactly like
// expr.Compile does, then restricted to the supported pure-expression subset
// documented in API.md. Unsupported configuration or syntax is reported as an
// error; registered host callbacks are never invoked.
func CompilePartial(input string, options ...Option) (program *PartialProgram, err error) {
	defer func() {
		if r := recover(); r != nil {
			program = nil
			err = fmt.Errorf("partial: %v", r)
		}
	}()

	config := conf.CreateNew()
	for _, op := range options {
		op(config)
	}

	schema, ok := config.EnvObject.(map[string]any)
	if !ok || schema == nil {
		return nil, errors.New("partial: Env(map[string]any) schema is required")
	}
	if len(config.Visitors) > 0 {
		return nil, errors.New("partial: custom AST visitors are not supported")
	}
	if len(config.ConstFns) > 0 {
		return nil, errors.New("partial: ConstExpr is not supported")
	}
	if len(config.Functions) > 0 {
		return nil, errors.New("partial: host functions are not supported")
	}
	if len(config.Disabled) > 0 {
		return nil, errors.New("partial: disabling builtins is not supported")
	}
	if config.ExpectAny || config.Expect != reflect.Invalid {
		return nil, errors.New("partial: result type options are not supported")
	}
	if !config.Strict {
		return nil, errors.New("partial: undefined variables are not supported")
	}
	if !config.ShortCircuit {
		return nil, errors.New("partial: disabling short-circuit is not supported")
	}
	if config.DisableIfOperator {
		return nil, errors.New("partial: DisableIfOperator is not supported")
	}
	if config.MaxNodes != conf.DefaultMaxNodes {
		return nil, errors.New("partial: MaxNodes is not supported")
	}

	fields := make(map[string]bool, len(schema))
	for name, value := range schema {
		if err := validateData(value); err != nil {
			return nil, fmt.Errorf("partial: schema field %q: %v", name, err)
		}
		fields[name] = true
	}

	tree, err := checker.ParseCheck(input, config)
	if err != nil {
		return nil, err
	}
	if err := validateSupport(tree.Node); err != nil {
		return nil, err
	}
	return &PartialProgram{tree: tree, fields: fields}, nil
}

// RunPartial evaluates a partial program with the concrete values of env and
// the explicit set of unknown root fields. Unknown fields are case sensitive,
// must be declared in the schema, and are deduplicated. A field marked unknown
// may be absent from env and its value is ignored when present; every other
// schema field must be provided. An explicit unknown is never treated as a
// known nil, false, or zero. Invalid unknown sets or unsupported data fail
// before any evaluation; nothing is silently coerced to a zero value.
func RunPartial(program *PartialProgram, env map[string]any, unknown []string) (PartialResult, error) {
	if program == nil {
		return PartialResult{}, errors.New("partial: program is nil")
	}

	unknownSet := make(map[string]bool, len(unknown))
	for _, name := range unknown {
		if !program.fields[name] {
			return PartialResult{}, fmt.Errorf("partial: unknown field %q is not declared in schema", name)
		}
		unknownSet[name] = true
	}

	known := make(map[string]any, len(program.fields)-len(unknownSet))
	for name := range program.fields {
		if unknownSet[name] {
			continue
		}
		value, ok := env[name]
		if !ok {
			return PartialResult{}, fmt.Errorf("partial: missing value for known field %q", name)
		}
		if err := validateData(value); err != nil {
			return PartialResult{}, fmt.Errorf("partial: field %q: %v", name, err)
		}
		// Detach every known container from the request so neither the
		// residual nor the result can borrow or mutate the caller's data.
		known[name] = deepCopyData(value)
	}

	e := &evaluator{
		known:   known,
		unknown: unknownSet,
		missing: map[string]bool{},
	}
	out, err := e.walk(program.tree.Node, false)
	if err != nil {
		return PartialResult{}, err
	}
	if out.conc {
		if err := validateData(out.val); err != nil {
			return PartialResult{}, fmt.Errorf("partial: result is not representable: %v", err)
		}
		return PartialResult{Known: true, Value: out.val, Missing: []string{}, Residual: ""}, nil
	}

	missing := make([]string, 0, len(e.missing))
	for name := range e.missing {
		missing = append(missing, name)
	}
	sort.Strings(missing)
	return PartialResult{
		Known:    false,
		Value:    nil,
		Missing:  missing,
		Residual: out.node.String(),
	}, nil
}

// validateData reports whether v belongs to the finite literal data set:
// nil, bool, string, int, finite float64, and recursive []any and
// map[string]any. Functions, pointers, structs, cyclic containers, and
// non-finite numbers are rejected.
func validateData(v any) error {
	return validateValue(v, map[uintptr]bool{})
}

func validateValue(v any, seen map[uintptr]bool) error {
	switch x := v.(type) {
	case nil, bool, string, int:
		return nil
	case float64:
		if math.IsNaN(x) || math.IsInf(x, 0) {
			return fmt.Errorf("non-finite float %v", x)
		}
		return nil
	case []any:
		if len(x) == 0 {
			return nil
		}
		p := reflect.ValueOf(x).Pointer()
		if seen[p] {
			return errors.New("cyclic container")
		}
		seen[p] = true
		defer delete(seen, p)
		for _, e := range x {
			if err := validateValue(e, seen); err != nil {
				return err
			}
		}
		return nil
	case map[string]any:
		if x == nil {
			return nil
		}
		p := reflect.ValueOf(x).Pointer()
		if seen[p] {
			return errors.New("cyclic container")
		}
		seen[p] = true
		defer delete(seen, p)
		for _, e := range x {
			if err := validateValue(e, seen); err != nil {
				return err
			}
		}
		return nil
	}
	return fmt.Errorf("unsupported data type %T", v)
}

// deepCopyData returns an independent copy of validated literal data.
func deepCopyData(v any) any {
	switch x := v.(type) {
	case []any:
		out := make([]any, len(x))
		for i, e := range x {
			out[i] = deepCopyData(e)
		}
		return out
	case map[string]any:
		out := make(map[string]any, len(x))
		for k, e := range x {
			out[k] = deepCopyData(e)
		}
		return out
	}
	return v
}

// validateSupport restricts the checked AST to the pure-expression subset
// that partial evaluation understands.
func validateSupport(node ast.Node) error {
	switch n := node.(type) {
	case *ast.NilNode, *ast.IntegerNode, *ast.FloatNode, *ast.BoolNode, *ast.StringNode:
		return nil
	case *ast.IdentifierNode:
		if n.Value == "$env" {
			return errors.New("partial: $env is not supported")
		}
		return nil
	case *ast.PointerNode:
		if n.Name != "" && n.Name != "index" {
			return fmt.Errorf("partial: pointer #%s is not supported", n.Name)
		}
		return nil
	case *ast.UnaryNode:
		switch n.Operator {
		case "+", "-", "!", "not":
		default:
			return fmt.Errorf("partial: unary operator %q is not supported", n.Operator)
		}
		return validateSupport(n.Node)
	case *ast.BinaryNode:
		switch n.Operator {
		case "+", "-", "*", "/", "==", "!=", "<", "<=", ">", ">=", "&&", "||", "and", "or":
		default:
			return fmt.Errorf("partial: operator %q is not supported", n.Operator)
		}
		if err := validateSupport(n.Left); err != nil {
			return err
		}
		return validateSupport(n.Right)
	case *ast.MemberNode:
		if n.Optional {
			return errors.New("partial: optional chaining is not supported")
		}
		if n.Method {
			return errors.New("partial: method calls are not supported")
		}
		if err := validateSupport(n.Node); err != nil {
			return err
		}
		return validateSupport(n.Property)
	case *ast.ConditionalNode:
		if err := validateSupport(n.Cond); err != nil {
			return err
		}
		if err := validateSupport(n.Exp1); err != nil {
			return err
		}
		return validateSupport(n.Exp2)
	case *ast.VariableDeclaratorNode:
		if err := validateSupport(n.Value); err != nil {
			return err
		}
		return validateSupport(n.Expr)
	case *ast.ArrayNode:
		for _, el := range n.Nodes {
			if err := validateSupport(el); err != nil {
				return err
			}
		}
		return nil
	case *ast.MapNode:
		for _, p := range n.Pairs {
			if err := validateSupport(p); err != nil {
				return err
			}
		}
		return nil
	case *ast.PairNode:
		if _, ok := n.Key.(*ast.StringNode); !ok {
			return errors.New("partial: map keys must be string literals")
		}
		return validateSupport(n.Value)
	case *ast.BuiltinNode:
		switch n.Name {
		case "len", "sum", "map", "filter", "all", "any":
		default:
			return fmt.Errorf("partial: builtin %q is not supported", n.Name)
		}
		for _, a := range n.Arguments {
			if err := validateSupport(a); err != nil {
				return err
			}
		}
		return nil
	case *ast.PredicateNode:
		return validateSupport(n.Node)
	default:
		return fmt.Errorf("partial: unsupported syntax %T", node)
	}
}
