package jet

import (
	"bytes"
	"fmt"
	"strings"
	"sync"
	"sync/atomic"
	"testing"

	"github.com/CloudyKit/jet/v6/task_support/taskcheck"
)

// strictLoad builds a strict set over the given in-memory templates.
func strictLoad(t *testing.T, files map[string]string) (*Set, *InMemLoader) {
	t.Helper()
	loader := NewInMemLoader()
	for name, contents := range files {
		loader.Set(name, contents)
	}
	return NewSet(loader, WithSafeWriter(nil), WithStrictBlockCalls()), loader
}

func renderStrict(t *testing.T, set *Set, name string, vars VarMap, ctx interface{}) (string, error) {
	t.Helper()
	tt, err := set.GetTemplate(name)
	if err != nil {
		return "", err
	}
	var out bytes.Buffer
	if err := tt.Execute(&out, vars, ctx); err != nil {
		return "", err
	}
	return out.String(), nil
}

func TestStrictSignatures(t *testing.T) {
	taskcheck.Run(t, func(c *taskcheck.C) {
		// Duplicate parameter names in one declaration are rejected at parse time.
		set, _ := strictLoad(t, map[string]string{
			"dup.jet": `{{block card(title, title="x")}}x{{end}}`,
		})
		_, err := set.GetTemplate("dup.jet")
		c.Check(err != nil, "duplicate parameter names should fail: %v", err)
		if err != nil {
			c.Check(strings.Contains(err.Error(), `block "card"`), "error should name the block: %v", err)
			c.Check(strings.Contains(err.Error(), "/dup.jet:1"), "error should point at file:line: %v", err)
		}

		// An optional parameter must not become required further down the chain.
		set, _ = strictLoad(t, map[string]string{
			"base.jet": `{{block card(title, subtitle="sub")}}[{{title}}|{{subtitle}}]{{end}}{{yield card(title="t")}}`,
			"bad.jet":  `{{extends "base.jet"}}{{block card(title, subtitle)}}[{{title}}|{{subtitle}}]{{end}}`,
			"ok.jet":   `{{extends "base.jet"}}{{block card(title, subtitle="other")}}[{{title}}|{{subtitle}}]{{end}}`,
		})
		_, err = set.GetTemplate("bad.jet")
		c.Check(err != nil, "optional -> required override should fail: %v", err)
		if err != nil {
			c.Check(strings.Contains(err.Error(), `block "card"`), "error should name block: %v", err)
			c.Check(strings.Contains(err.Error(), "/bad.jet:1"), "error should point at override file:line: %v", err)
			c.Check(strings.Contains(err.Error(), "/bad.jet:1") && strings.Contains(err.Error(), "required"), "error should explain requirement: %v", err)
		}
		out, err := renderStrict(t, set, "ok.jet", nil, nil)
		c.Check(err == nil, "compatible override should parse: %v", err)
		c.Check(out == "[false|other][t|other]", "compatible override should render: %q", out)

		// New parameters must be appended and have defaults.
		set, _ = strictLoad(t, map[string]string{
			"base.jet":  `{{block list(a, b="b")}}{{a}}/{{b}}{{end}}{{yield list(a="1")}}`,
			"req.jet":   `{{extends "base.jet"}}{{block list(a, b="b", c)}}{{a}}{{end}}`,
			"reord.jet": `{{extends "base.jet"}}{{block list(b="b", a)}}{{a}}{{end}}`,
		})
		_, err = set.GetTemplate("req.jet")
		c.Check(err != nil, "appended required parameter should fail: %v", err)
		if err != nil {
			c.Check(strings.Contains(err.Error(), `block "list"`), "error should name block: %v", err)
			c.Check(strings.Contains(err.Error(), "/req.jet:1"), "error should point at file:line: %v", err)
		}
		_, err = set.GetTemplate("reord.jet")
		c.Check(err != nil, "reordered parameter should fail: %v", err)
		if err != nil {
			c.Check(strings.Contains(err.Error(), "/reord.jet:1"), "error should point at file:line: %v", err)
		}

		// Three layers: a compatible-looking final override must not hide the
		// incompatible middle declaration.
		set, _ = strictLoad(t, map[string]string{
			"l1.jet": `{{block deep(a, b="b")}}{{a}}{{b}}{{end}}{{yield deep(a="A")}}`,
			"l2.jet": `{{extends "l1.jet"}}{{block deep(a, b)}}{{a}}{{b}}{{end}}`,
			"l3.jet": `{{extends "l2.jet"}}{{block deep(a, b="from3")}}{{a}}{{b}}{{end}}`,
		})
		_, err = set.GetTemplate("l3.jet")
		c.Check(err != nil, "middle incompatible declaration should be reported: %v", err)
		if err != nil {
			c.Check(strings.Contains(err.Error(), `block "deep"`), "error should name block: %v", err)
			c.Check(strings.Contains(err.Error(), "/l2.jet:1"), "error should point at middle file:line: %v", err)
		}

		// Import chains are checked the same way, and multiple imports are all visited.
		set, _ = strictLoad(t, map[string]string{
			"one.jet":   `{{block shared(a, b="b")}}{{a}}{{b}}{{end}}`,
			"two.jet":   `{{import "one.jet"}}{{block shared(a, b)}}{{a}}{{b}}{{end}}`,
			"page.jet":  `{{import "two.jet"}}{{block shared(a, b="x")}}{{a}}{{b}}{{end}}`,
			"other.jet": `{{block shared(a)}}{{a}}{{end}}`,
		})
		_, err = set.GetTemplate("page.jet")
		c.Check(err != nil, "import chain incompatibility should be reported: %v", err)
		if err != nil {
			c.Check(strings.Contains(err.Error(), "/two.jet:1"), "error should point at offending import: %v", err)
		}
		// Valid import chain still renders.
		set, _ = strictLoad(t, map[string]string{
			"one.jet":  `{{block shared(a, b="b")}}{{a}}/{{b}}{{end}}`,
			"two.jet":  `{{import "one.jet"}}{{block shared(a, b="2")}}{{a}}/{{b}}{{end}}`,
			"page.jet": `{{import "two.jet"}}{{yield shared(a="A")}}`,
		})
		out, err = renderStrict(t, set, "page.jet", nil, nil)
		c.Check(err == nil, "valid import chain should parse/render: %v", err)
		c.Check(out == "A/2", "valid import chain render: %q", out)

		// Multiple direct imports are all checked; the incompatible declaration
		// must not be hidden by a later compatible one. Validation is anchored
		// at the template whose import statements combined the declarations
		// (the importing template, matching how merge errors are reported).
		set, _ = strictLoad(t, map[string]string{
			"alpha.jet": `{{block shared(a, b="b")}}{{a}}/{{b}}{{end}}`,
			"beta.jet":  `{{block shared(a, b)}}{{a}}/{{b}}{{end}}`,
			"gamma.jet": `{{block shared(a, b="g")}}{{a}}/{{b}}{{end}}`,
			"mid.jet":   `{{import "alpha.jet"}}{{import "beta.jet"}}`,
			"multi.jet": `{{import "mid.jet"}}{{import "gamma.jet"}}{{yield shared(a="A")}}`,
		})
		_, err = set.GetTemplate("mid.jet")
		c.Check(err != nil, "incompatible import among several should be reported: %v", err)
		if err != nil {
			c.Check(strings.Contains(err.Error(), "/beta.jet:1"), "error should point at the incompatible import: %v", err)
		}
		_, err = set.GetTemplate("multi.jet")
		c.Check(err != nil, "incompatible chain must propagate through a later import: %v", err)
		if err != nil {
			c.Check(strings.Contains(err.Error(), "/beta.jet:1"), "propagated error should point at offending file: %v", err)
		}

		// In strict mode a block definition still renders in place exactly as
		// before, using its own defaults.
		set, _ = strictLoad(t, map[string]string{
			"inplace.jet": `{{block panel(title, tone="neutral")}}<{{title}}/{{tone}}>{{end}}`,
		})
		out, err = renderStrict(t, set, "inplace.jet", nil, nil)
		c.Check(err == nil, "block definition in strict mode should render: %v", err)
		c.Check(out == "<false/neutral>", "block definition output should be unchanged: %q", out)

		// Without the option, the historical permissive behavior is preserved.
		legacyLoader := NewInMemLoader()
		legacyLoader.Set("loose_lib.jet", `{{block card(title, subtitle="sub")}}{{title}}|{{subtitle}}{{end}}`)
		legacyLoader.Set("loose.jet", `{{import "loose_lib.jet"}}{{yield card(extra="accepted")}}`)
		legacy := NewSet(legacyLoader, WithSafeWriter(nil))
		tt, err := legacy.GetTemplate("loose.jet")
		c.Check(err == nil, "legacy missing/extra should parse: %v", err)
		if err == nil {
			var buf bytes.Buffer
			c.Check(tt.Execute(&buf, nil, nil) == nil, "legacy execution should succeed")
			c.Check(buf.String() == "false|sub", "legacy missing/extra render: %q", buf.String())
		}
		// Same template with strict calls fails at runtime, not at parse time.
		strictSet, _ := strictLoad(t, map[string]string{
			"loose_lib.jet": `{{block card(title, subtitle="sub")}}{{title}}|{{subtitle}}{{end}}`,
			"loose.jet":     `{{import "loose_lib.jet"}}{{yield card(extra="accepted")}}`,
		})
		// The template parses fine; the mismatch is detected during execution.
		strictTemplate, err := strictSet.GetTemplate("loose.jet")
		c.Check(err == nil, "strict unknown parameter is a runtime error, not a parse error: %v", err)
		if err == nil {
			var buf bytes.Buffer
			err = strictTemplate.Execute(&buf, nil, nil)
			c.Check(err != nil, "strict unknown parameter should fail at execution: %v", err)
			if err != nil {
				c.Check(strings.Contains(err.Error(), `unknown parameter "extra"`), "strict error should name unknown parameter: %v", err)
			}
		}
	})
}

func TestStrictArguments(t *testing.T) {
	taskcheck.Run(t, func(c *taskcheck.C) {
		// Explicit expressions see the caller's scope; defaults see bound params.
		set, _ := strictLoad(t, map[string]string{
			"lib.jet":   `{{block pair(x, y=x, z=y)}}{{x}}|{{y}}|{{z}}{{end}}`,
			"scope.jet": `{{import "lib.jet"}}{{yield pair(x="callee", y=x)}}`,
			"defs.jet":  `{{import "lib.jet"}}{{yield pair(x="callee")}}`,
		})
		out, err := renderStrict(t, set, "scope.jet", VarMap{}.Set("x", "caller"), nil)
		c.Check(err == nil, "scope call should succeed: %v", err)
		c.Check(out == "callee|caller|caller", "explicit y must use caller scope: %q", out)
		out, err = renderStrict(t, set, "defs.jet", nil, nil)
		c.Check(err == nil, "defaults call should succeed: %v", err)
		c.Check(out == "callee|callee|callee", "omitted defaults must see bound params: %q", out)

		// Dot context is visible to explicit argument expressions.
		ctxSet, _ := strictLoad(t, map[string]string{
			"ctx_lib.jet": `{{block pair(x, y=x, z=y)}}{{x}}|{{y}}|{{z}}{{end}}`,
			"ctx.jet":     `{{import "ctx_lib.jet"}}{{yield pair(x=., y="lit")}}`,
		})
		out, err = renderStrict(t, ctxSet, "ctx.jet", nil, "dotval")
		c.Check(err == nil, "dot context call should succeed: %v", err)
		c.Check(out == "dotval|lit|lit", "dot context should be visible: %q", out)

		// Positional followed by named; bare identifiers are positional expressions.
		set, _ = strictLoad(t, map[string]string{
			"pos_lib.jet": `{{block need(a, b, c="c")}}{{a}}|{{b}}|{{c}}{{end}}`,
			"pos.jet":     `{{import "pos_lib.jet"}}{{yield need(a, "named")}}`,
		})
		out, err = renderStrict(t, set, "pos.jet", VarMap{}.Set("a", "A"), nil)
		c.Check(err == nil, "positional+bare identifier call should succeed: %v", err)
		c.Check(out == "A|named|c", "positional render: %q", out)

		// Each explicit expression is evaluated exactly once, in written order.
		var calls []string
		var mu sync.Mutex
		record := func(name string, value string) string {
			mu.Lock()
			calls = append(calls, name)
			mu.Unlock()
			return value
		}
		argSet, _ := strictLoad(t, map[string]string{
			"count_lib.jet": `{{block show(a, b, d="d")}}{{a}}|{{b}}|{{d}}{{end}}`,
			"count.jet":     `{{import "count_lib.jet"}}{{yield show(b=rec("b","B"), a=rec("a","A"))}}`,
		})
		argSet.AddGlobal("rec", func(name string, value string) string { return record(name, value) })
		out, err = renderStrict(t, argSet, "count.jet", nil, nil)
		c.Check(err == nil, "record call should succeed: %v", err)
		c.Check(out == "A|B|d", "record render: %q", out)
		mu.Lock()
		gotCalls := append([]string(nil), calls...)
		mu.Unlock()
		c.Check(len(gotCalls) == 2, "each explicit expression evaluates once: %v", gotCalls)
		c.Check(gotCalls[0] == "b" && gotCalls[1] == "a", "explicit expressions evaluate in written order: %v", gotCalls)

		// Invalid call shapes are rejected before any argument expression runs.
		shapes := []struct {
			name    string
			call    string
			message string
		}{
			{"missing.jet", `{{yield need(side(), c=side())}}`, "missing required parameter"},
			{"missing2.jet", `{{yield need(a=side())}}`, "missing required parameter"},
			{"unknown.jet", `{{yield need(side(), "B", nope=side())}}`, `unknown parameter "nope"`},
			{"dupnamed.jet", `{{yield need(a=side(), a=side(), b="C")}}`, `parameter "a" supplied more than once`},
			{"posedup.jet", `{{yield need(side(), a=side(), b="C")}}`, `parameter "a" supplied by both a positional and a named argument`},
			{"toomany.jet", `{{yield need(side(), "B", "C", "D")}}`, "too many positional arguments"},
			{"posafter.jet", `{{yield need(a=side(), "B", b="C")}}`, "positional argument supplied after a named argument"},
		}
		for _, shape := range shapes {
			sideEffects := int64(0)
			shapeSet, _ := strictLoad(t, map[string]string{
				"lib.jet":  `{{block need(a, b, c="c")}}{{a}}|{{b}}|{{c}}{{end}}`,
				shape.name: `{{import "lib.jet"}}` + shape.call,
			})
			shapeSet.AddGlobal("side", func() string {
				atomic.AddInt64(&sideEffects, 1)
				return "boom"
			})
			_, err := renderStrict(t, shapeSet, shape.name, nil, nil)
			c.Check(err != nil, "%s should fail: %v", shape.name, err)
			if err != nil {
				c.Check(strings.Contains(err.Error(), shape.message), "%s error message: %v", shape.name, err)
				c.Check(strings.Contains(err.Error(), "/"+shape.name+`":1`), "%s error should include call file:line: %v", shape.name, err)
			}
			c.Check(atomic.LoadInt64(&sideEffects) == 0, "%s must not evaluate arguments before failing", shape.name)
		}

		// A side-effect argument in a structurally valid call does run once.
		okSet, _ := strictLoad(t, map[string]string{
			"lib.jet":   `{{block need(a, b, c="c")}}{{a}}|{{b}}|{{c}}{{end}}`,
			"valid.jet": `{{import "lib.jet"}}{{yield need(side(), b=side())}}`,
		})
		var okEffects int64
		okSet.AddGlobal("side", func() string { atomic.AddInt64(&okEffects, 1); return "S" })
		out, err = renderStrict(t, okSet, "valid.jet", nil, nil)
		c.Check(err == nil, "valid side-effect call should succeed: %v", err)
		c.Check(out == "S|S|c", "valid side-effect render: %q", out)
		c.Check(atomic.LoadInt64(&okEffects) == 2, "valid explicit args evaluate once each: %d", atomic.LoadInt64(&okEffects))
	})
}

func TestStrictIsolation(t *testing.T) {
	taskcheck.Run(t, func(c *taskcheck.C) {
		// Inheritance and imports render through actual templates.
		baseLoader := NewInMemLoader()
		baseLoader.Set("layout.jet", `<main>{{yield body(label="inner")}}</main><aside>{{block tag(name)}}[{{name}}]{{end}}{{yield tag(name="side")}}</aside>`)
		baseLoader.Set("page.jet", `{{extends "layout.jet"}}{{block body(label)}}<b>{{label}}</b>{{end}}`)
		set := NewSet(baseLoader, WithSafeWriter(nil), WithStrictBlockCalls())
		out, err := renderStrict(t, set, "page.jet", nil, nil)
		c.Check(err == nil, "extends strict render should succeed: %v", err)
		c.Check(out == `<main><b>inner</b></main><aside>[false][side]</aside>`, "extends strict render: %q", out)

		impLoader := NewInMemLoader()
		impLoader.Set("widgets.jet", `{{block badge(text, mark="!")}}<i>{{text}}{{mark}}</i>{{end}}`)
		impLoader.Set("import_page.jet", `{{import "widgets.jet"}}a{{yield badge(text="hi")}}b{{yield badge(text="yo", mark="?")}}`)
		impSet := NewSet(impLoader, WithSafeWriter(nil), WithStrictBlockCalls())
		out, err = renderStrict(t, impSet, "import_page.jet", nil, nil)
		c.Check(err == nil, "import strict render should succeed: %v", err)
		c.Check(out == `a<i>hi!</i>b<i>yo?</i>`, "import strict render: %q", out)

		// Recursion still works under strict calls.
		recLoader := NewInMemLoader()
		recLoader.Set("rec.jet", `{{block nest(depth=0, label="x")}}{{depth}}:{{label}}{{if depth > 0}}{{yield nest(depth-1, depth)}}{{end}}{{end}}{{yield nest(depth)}}`)
		recSet := NewSet(recLoader, WithSafeWriter(nil), WithStrictBlockCalls())
		out, err = renderStrict(t, recSet, "rec.jet", VarMap{}.Set("depth", 3), nil)
		c.Check(err == nil, "recursive strict call should succeed: %v", err)
		c.Check(strings.Contains(out, "0:x3:x2:3"), "recursion should render nested levels: %q", out)

		// Anonymous content keeps working with strict calls.
		contentLoader := NewInMemLoader()
		contentLoader.Set("content.jet", `{{block wrap(title)}}<h1>{{title}}</h1>{{yield content}}{{end}}{{yield wrap(title="T") content}}inside T{{end}}`)
		contentSet := NewSet(contentLoader, WithSafeWriter(nil), WithStrictBlockCalls())
		out, err = renderStrict(t, contentSet, "content.jet", nil, nil)
		c.Check(err == nil, "strict content call should succeed: %v", err)
		c.Check(out == "<h1>false</h1><h1>T</h1>inside T", "strict content render: %q", out)

		// Errors caught by try/catch leave siblings with the right scope, dot
		// context and content afterwards.
		isoLoader := NewInMemLoader()
		isoLoader.Set("iso_lib.jet", `{{block item(v)}}<{{v}}>{{end}}{{block wrap2(title)}}<h1>{{title}}</h1>{{yield content}}{{end}}`)
		isoLoader.Set("iso.jet", `{{import "iso_lib.jet"}}`+
			`{{x := "outer"}}`+
			`{{try}}{{yield item(v=missing)}}{{catch err}}{{x}}{{end}}`+
			`|{{x}}|`+
			`{{yield item(v=x)}}`+
			`{{try}}{{yield wrap2(title="caller-scope") content}}{{x}}{{end}}{{catch err}}CAUGHT{{end}}`+
			`|{{x}}|`+
			`{{yield item(v="after")}}`)
		isoSet := NewSet(isoLoader, WithSafeWriter(nil), WithStrictBlockCalls())
		out, err = renderStrict(t, isoSet, "iso.jet", nil, nil)
		c.Check(err == nil, "sibling render after caught errors should succeed: %v", err)
		c.Check(out == "outer|outer|<outer><h1>caller-scope</h1>outer|outer|<after>", "siblings should see correct scope and content: %q", out)

		// An argument-function error is caught without poisoning the next call.
		fnLoader := NewInMemLoader()
		fnLoader.Set("fn_lib.jet", `{{block pick(v)}}[{{v}}]{{end}}`)
		fnLoader.Set("fn.jet", `{{import "fn_lib.jet"}}{{try}}{{yield pick(v=blow())}}{{catch err}}E{{end}}{{yield pick(v="ok")}}`)
		fnSet := NewSet(fnLoader, WithSafeWriter(nil), WithStrictBlockCalls())
		fnSet.AddGlobal("blow", func() string { panic("argument function failed") })
		out, err = renderStrict(t, fnSet, "fn.jet", nil, nil)
		c.Check(err == nil, "argument function error should be catchable: %v", err)
		c.Check(out == "E[ok]", "sibling after argument error: %q", out)

		// Dot context survives an error caught inside a component call.
		dotLoader := NewInMemLoader()
		dotLoader.Set("dot_lib.jet", `{{block show(v)}}<{{.}}|{{v}}>{{end}}`)
		dotLoader.Set("dot.jet", `{{import "dot_lib.jet"}}{{try}}{{yield show(v=blow())}}{{catch err}}E{{end}}{{yield show(v="ctx")}}`)
		dotSet := NewSet(dotLoader, WithSafeWriter(nil), WithStrictBlockCalls())
		dotSet.AddGlobal("blow", func() string { panic("dot argument failed") })
		out, err = renderStrict(t, dotSet, "dot.jet", VarMap{}.Set("ctx", "dotvalue"), "dotvalue")
		c.Check(err == nil, "dot context after caught error should render: %v", err)
		c.Check(out == "E<dotvalue|ctx>", "dot context should be restored after caught error: %q", out)

		// A component body error is caught and later siblings render correctly.
		bodyLoader := NewInMemLoader()
		bodyLoader.Set("body_lib.jet", `{{block explode(v)}}[{{v}}]{{missingInside}}{{end}}{{block fine(v)}}<{{v}}>{{end}}`)
		bodyLoader.Set("body.jet", `{{import "body_lib.jet"}}{{try}}{{yield explode(v="x")}}{{catch err}}C{{end}}{{yield fine(v="next")}}`)
		bodySet := NewSet(bodyLoader, WithSafeWriter(nil), WithStrictBlockCalls())
		out, err = renderStrict(t, bodySet, "body.jet", nil, nil)
		c.Check(err == nil, "component body error should be catchable: %v", err)
		c.Check(out == "C<next>", "sibling after body error: %q", out)

		// Concurrent execution of the same template must not share bindings.
		concLoader := NewInMemLoader()
		concLoader.Set("conc_lib.jet", `{{block cell(tag, echo=tag)}}{{tag}}:{{echo}}{{end}}`)
		concLoader.Set("conc.jet", `{{import "conc_lib.jet"}}{{yield cell(tag, echo=tag)}}`)
		concSet := NewSet(concLoader, WithSafeWriter(nil), WithStrictBlockCalls())
		concTemplate, err := concSet.GetTemplate("conc.jet")
		c.Check(err == nil, "concurrent template should parse: %v", err)
		if err == nil {
			const workers = 24
			var wg sync.WaitGroup
			results := make([]string, workers)
			errors := make([]error, workers)
			wg.Add(workers)
			for i := 0; i < workers; i++ {
				go func(i int) {
					defer wg.Done()
					var buf bytes.Buffer
					var vars = make(VarMap)
					tag := fmt.Sprintf("t%d", i)
					vars.Set("tag", tag)
					errors[i] = concTemplate.Execute(&buf, vars, nil)
					results[i] = buf.String()
				}(i)
			}
			wg.Wait()
			for i := 0; i < workers; i++ {
				tag := fmt.Sprintf("t%d", i)
				c.Check(errors[i] == nil, "worker %d should not error: %v", i, errors[i])
				c.Check(results[i] == tag+":"+tag, "worker %d must not share bindings: %q", i, results[i])
			}
		}
	})
}
