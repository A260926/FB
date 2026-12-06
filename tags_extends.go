package pongo2

import "fmt"

// tagExtendsNode represents the {% extends %} tag.
//
// The extends tag indicates that this template extends a parent template.
// It must be the first tag in the template if used. The child template can
// override blocks defined in the parent template using {% block %} tags.
//
// Usage with a static parent:
//
//	{% extends "base.html" %}
//	{% block content %}
//	    My custom content that overrides the parent's content block.
//	{% endblock %}
//
// Usage with a dynamic parent:
//
//	{% extends layout %}
//	{% extends tenant.layout %}
//	{% extends "layouts/"|add:tenant.name|add:".html" %}
//
// A dynamic parent is an ordinary pongo2 expression that is evaluated once
// per execution against the merged TemplateSet.Globals and Execute Context.
// It must evaluate to a non-empty string. The resulting path is resolved
// relative to the template containing the extends tag and loaded through the
// TemplateSet's TemplateLoader (TemplateLoader.Abs/Get). Static string
// literals keep being resolved and parsed at parse time.
//
// The inheritance chain selected for an execution (including the block
// override state) is kept in that execution's context only; shared parsed
// templates are never mutated, so the same cached template can render with
// different parents in concurrent requests.
type tagExtendsNode struct {
	// filename is set for the static, parse-time resolved form.
	filename string

	// staticParent is the pre-parsed parent for the static form (nil for
	// dynamic extends).
	staticParent *Template

	// evaluator is set for the dynamic form and evaluates to the parent path.
	evaluator IEvaluator

	// locationToken records the position of the extends tag for error
	// reporting on dynamic chains.
	locationToken *Token
}

// Execute resolves the dynamic parent for this execution (if any) and stores
// the selected inheritance chain in the per-execution render state. It is
// invoked exactly once per render by Template.resolveInheritanceChain.
func (node *tagExtendsNode) Execute(ctx *ExecutionContext, writer TemplateWriter) error {
	if node.staticParent != nil {
		if err := ctx.renderState().setStaticParent(ctx.template, node.staticParent); err != nil {
			return node.chainError(ctx.template, err)
		}
		return nil
	}

	value, err := node.evaluator.Evaluate(ctx)
	if err != nil {
		return err
	}
	if value.IsNil() {
		return node.pathError(ctx, "the 'extends' expression evaluated to nil")
	}
	if !value.IsString() {
		return node.pathError(ctx, fmt.Sprintf(
			"the 'extends' expression must evaluate to a string, got %T", value.Interface()))
	}
	parentPath := value.String()
	if parentPath == "" {
		return node.pathError(ctx, "the 'extends' expression evaluated to an empty string")
	}

	parentFilename := ctx.template.set.resolveFilename(ctx.template, parentPath)
	// FromCache keeps parsed layouts reusable across requests while remaining
	// thread-safe; the per-execution renderState (not the shared AST) holds the
	// selected parent pointer. In Debug mode the cache recompiles as usual.
	parentTemplate, err := ctx.template.set.FromCache(parentFilename)
	if err != nil {
		return node.pathError(ctx, err.Error())
	}
	if err := ctx.renderState().linkParent(ctx.template, parentTemplate); err != nil {
		return node.chainError(ctx.template, err)
	}
	return nil
}

// pathError wraps a dynamic-chain failure with the extending template's name
// and the position of its extends tag.
func (node *tagExtendsNode) pathError(ctx *ExecutionContext, msg string) error {
	return node.chainError(ctx.template, fmt.Errorf("extends in %s: %s", ctx.template.name, msg))
}

// chainError attaches the extending template's name and the extends tag
// position to a chain resolution error.
func (node *tagExtendsNode) chainError(tpl *Template, err error) error {
	return &Error{
		Template:  tpl,
		Filename:  tpl.name,
		Line:      node.locationToken.Line,
		Column:    node.locationToken.Col,
		Token:     node.locationToken,
		Sender:    "execution",
		OrigError: err,
	}
}

// tagExtendsParser parses the {% extends %} tag. A string literal establishes
// the parent at parse time; any other expression is kept for per-execution
// evaluation.
func tagExtendsParser(doc *Parser, start *Token, arguments *Parser) (INodeTag, error) {
	extendsNode := &tagExtendsNode{
		locationToken: start,
	}

	if doc.template.level > 1 {
		return nil, arguments.Error("The 'extends' tag can only defined on root level.", start)
	}

	if doc.template.parent != nil || doc.template.extendsNode != nil {
		// Already one parent
		return nil, arguments.Error("This template has already one parent.", start)
	}
	doc.template.extendsNode = extendsNode

	if filenameToken := arguments.MatchType(TokenString); filenameToken != nil && arguments.Remaining() == 0 {
		// prepared, static template: the old string-literal-only form.

		// Get parent's filename
		parentFilename := doc.template.set.resolveFilename(doc.template, filenameToken.Val)

		// Parse the parent
		parentTemplate, err := doc.template.set.FromFile(parentFilename)
		if err != nil {
			return nil, err
		}

		// Keep track of things
		parentTemplate.child = doc.template
		doc.template.parent = parentTemplate
		extendsNode.filename = parentFilename
		extendsNode.staticParent = parentTemplate
	} else {
		// Dynamic parent: accept any ordinary expression (variables, field
		// access, filters, ...) and resolve it while the template executes.
		// Rewind a consumed string token so e.g. "mid"|add:".tpl" parses as
		// one complete expression.
		if filenameToken != nil {
			arguments.idx--
		}
		evaluator, err := arguments.ParseExpression()
		if err != nil {
			return nil, updateErrorToken(err, doc.template, start)
		}
		extendsNode.evaluator = evaluator
	}

	if arguments.Remaining() > 0 {
		return nil, arguments.Error("Tag 'extends' does only take 1 argument.", nil)
	}

	return extendsNode, nil
}

func init() {
	mustRegisterTag("extends", tagExtendsParser)
}
