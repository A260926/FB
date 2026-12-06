package tasksupport

import (
	"bytes"
	"errors"
	"fmt"
	"io"
	"path"
	"strings"
	"sync"
	"sync/atomic"
	"testing"

	p "github.com/flosch/pongo2/v7"

	"github.com/flosch/pongo2/v7/task_support/taskcheck"
)

// mapLoader is an in-memory TemplateLoader mirroring support/baseline:
// relative paths resolve against the directory of the referencing template.
type mapLoader struct {
	files map[string]string
}

func (l mapLoader) Abs(base, name string) string {
	if path.IsAbs(name) {
		return path.Clean(name)
	}
	return path.Join(path.Dir(base), name)
}

func (l mapLoader) Get(name string) (io.Reader, error) {
	s, ok := l.files[name]
	if !ok {
		return nil, fmt.Errorf("missing template %s", name)
	}
	return strings.NewReader(s), nil
}

// failingWriter always rejects writes, used to verify write errors keep
// flowing through the unbuffered writer entry point.
type failingWriter struct{}

func (failingWriter) Write([]byte) (int, error) {
	return 0, errors.New("disk full")
}

// chainTemplates builds the shared fixture set used by the dynamic-layout
// tests. It mixes static and dynamic extends across three levels and includes
// counting functions so per-render evaluation counts can be asserted.
func chainTemplates(t *testing.T) (*p.TemplateSet, *atomic.Int64, *atomic.Int64) {
	t.Helper()

	var layoutCalls atomic.Int64
	var midCalls atomic.Int64

	set := p.NewSet("dynamic", mapLoader{files: map[string]string{
		// Outermost base layout.
		"base.tpl": `<main>{% block body %}base{% endblock %}</main>`,

		// Middle layout with a static parent (parse-time link).
		"mid.tpl": `{% extends "base.tpl" %}{% block body %}M({{ block.Super }}){% endblock %}`,

		// A different middle layout that dynamically picks its own parent and
		// counts every evaluation of its extends expression.
		"dynmid.tpl": `{% extends midParent %}{% block body %}D({{ block.Super }}){% endblock %}`,

		// Single-ancestor layout: page -> solo -> (no block override of body
		// beyond solo itself), so only the really existing chain is expanded.
		"solo.tpl": `<solo>{% block body %}solo{% endblock %}</solo>`,

		// Entry page selecting its layout dynamically (evaluated once).
		"page.tpl": `{% extends layout %}{% block body %}P({{ block.Super }}) {{ term }} {{n}}{% endblock %}`,

		// Entry page selecting through a nested field, plus a filter
		// expression to prove arbitrary expressions are accepted.
		"page_field.tpl": `{% extends tenant.layout %}{% block body %}F({{ block.Super }}){% endblock %}`,
		"page_expr.tpl":  `{% extends "mid"|add:".tpl" %}{% block body %}E({{ block.Super }}){% endblock %}`,

		// Page that sets a private variable inside a block: dynamic extends
		// resolution must not observe block-local variables.
		"page_local.tpl": `{% extends layout %}{% block body %}{% set layout = "base.tpl" %}L({{ block.Super }}){% endblock %}`,

		// Nested blocks with repeated Super calls to check super positions.
		"nested.tpl": `{% extends "base.tpl" %}
{% block body %}outer[{{ block.Super }}|{% block inner %}inner-default{% endblock %}|{{ block.Super }}]{% endblock %}`,
		"nested_child.tpl": `{% extends "nested.tpl" %}
{% block inner %}inner-child({{ block.Super }}){% endblock %}
{% block body %}N({{ block.Super }}){% endblock %}`,

		// Relative-path fixtures in subdirectories.
		"views/page_rel.tpl":  `{% extends rel %}{% block body %}R({{ block.Super }}){% endblock %}`,
		"layouts/relbase.tpl": `{% block body %}relbase{% endblock %}`,
		"layouts/relmid.tpl":  `{% extends "relbase.tpl" %}{% block body %}RM({{ block.Super }}){% endblock %}`,

		// Include with an independent inheritance chain of its own.
		"inc.tpl":            `{% include "card.tpl" %}`,
		"inc_dyn.tpl":        `{% include widget %}`,
		"inc_only.tpl":       `{% include "card_dyn.tpl" only %}`,
		"inc_only_outer.tpl": `{% include "card_outer.tpl" only %}`,
		"inc_only_with.tpl":  `{% include "card_outer.tpl" with outerOnly="cardbase2.tpl" only %}`,
		"card.tpl":           `{% extends "cardbase.tpl" %}{% block body %}C({{ block.Super }}){% endblock %}`,
		"cardbase.tpl":       `<aside>{% block body %}card{% endblock %}</aside>`,
		"card_dyn.tpl":       `{% extends cardLayout %}{% block body %}CD({{ block.Super }}){% endblock %}`,
		"card_outer.tpl":     `{% extends outerOnly %}{% block body %}X({{ block.Super }}){% endblock %}`,
		"cardbase2.tpl":      `<box>{% block body %}card2{% endblock %}</box>`,
		"host.tpl":           `{% extends "base.tpl" %}{% block body %}H({{ block.Super }}){% include "inc.tpl" %}{% endblock %}`,
		"host2.tpl":          `{% include "a.tpl" %}{% include "b.tpl" %}`,
		"a.tpl":              `{% include "shared.tpl" %}`,
		"b.tpl":              `{% include "shared.tpl" %}`,
		"shared.tpl":         `{% extends "sharedbase.tpl" %}{% block body %}S{% endblock %}`,
		"sharedbase.tpl":     `{% block body %}sharedbase{% endblock %}`,

		// Cycle fixtures: a.tpl's identity is already used above in another
		// chain; here cycles are local to their own render.
		"cyc1.tpl": `{% extends "cyc2.tpl" %}{% block body %}1{% endblock %}`,
		"cyc2.tpl": `{% extends cycNext %}{% block body %}2{% endblock %}`,
	}})

	// Functions exposed as globals: each invocation increments a counter so
	// tests can assert that an extends expression runs exactly once per render.
	set.Globals["layout"] = func() string {
		layoutCalls.Add(1)
		return "mid.tpl"
	}
	set.Globals["midParent"] = func() string {
		midCalls.Add(1)
		return "base.tpl"
	}
	set.Globals["cardLayout"] = "cardbase.tpl"
	set.Globals["widget"] = "card.tpl"
	set.Globals["rel"] = "../layouts/relmid.tpl"

	return set, &layoutCalls, &midCalls
}

// TestDynamicLayoutChain covers mixed static/dynamic three-level chains,
// block.Super nesting, relative paths, expression forms and single-ancestor
// layouts.
func TestDynamicLayoutChain(t *testing.T) {
	taskcheck.Run(t, func(c *taskcheck.C) {
		set, layoutCalls, midCalls := chainTemplates(t)

		page, err := set.FromCache("page.tpl")
		c.Check(err == nil, "FromCache page.tpl: %v", err)

		// Dynamic three-level chain: page -> mid (dynamic) -> base (static).
		out, err := page.Execute(p.Context{"term": "<x>", "n": 9})
		c.Check(err == nil, "Execute dynamic chain: %v", err)
		c.Check(out == "<main>P(M(base)) &lt;x&gt; 9</main>", "dynamic chain output = %q", out)
		c.Check(strings.Contains(out, " 9</main>"), "number field rendered verbatim in %q", out)
		c.Check(strings.Count(out, "base") == 1, "base appears once in %q", out)

		// Same cached page, different tenant layout chosen per request.
		out, err = page.Execute(p.Context{"term": "y", "n": 7, "layout": "solo.tpl"})
		c.Check(err == nil, "Execute single-ancestor chain: %v", err)
		c.Check(out == "<solo>P(solo) y 7</solo>", "single ancestor output = %q", out)

		// A chain ending in a dynamically selected parent with its own
		// dynamic extends (page -> dynmid -> base). Every level's expression
		// is evaluated exactly once for the single execution.
		midBefore := midCalls.Load()
		out, err = page.Execute(p.Context{"layout": "dynmid.tpl", "term": "z", "n": 1})
		c.Check(err == nil, "Execute nested dynamic chain: %v", err)
		c.Check(out == "<main>P(D(base)) z 1</main>", "nested dynamic output = %q", out)
		c.Check(midCalls.Load()-midBefore == 1, "parent-level extends expression evaluated once, delta=%d",
			midCalls.Load()-midBefore)

		// Nested-field and filtered-expression extends forms.
		fieldPage, err := set.FromCache("page_field.tpl")
		c.Check(err == nil, "FromCache page_field.tpl: %v", err)
		out, err = fieldPage.Execute(p.Context{"tenant": map[string]any{"layout": "mid.tpl"}})
		c.Check(err == nil, "Execute tenant.layout chain: %v", err)
		c.Check(out == "<main>F(M(base))</main>", "tenant.layout output = %q", out)

		exprPage, err := set.FromCache("page_expr.tpl")
		c.Check(err == nil, "FromCache page_expr.tpl: %v", err)
		out, err = exprPage.Execute(nil)
		c.Check(err == nil, "Execute filtered expression chain: %v", err)
		c.Check(out == "<main>E(M(base))</main>", "expression extends output = %q", out)

		// The function-backed extends expression must be evaluated once per
		// execution even though the chain is walked multiple times internally.
		before := layoutCalls.Load()
		for range 3 {
			_, err = page.Execute(p.Context{"term": "q", "n": 2})
			c.Check(err == nil, "repeat Execute: %v", err)
		}
		c.Check(layoutCalls.Load()-before == 3, "layout expression evaluated once per render, delta=%d",
			layoutCalls.Load()-before)

		// Block-local private variables must not leak into extends resolution.
		localPage, err := set.FromCache("page_local.tpl")
		c.Check(err == nil, "FromCache page_local.tpl: %v", err)
		out, err = localPage.Execute(p.Context{"layout": "mid.tpl"})
		c.Check(err == nil, "Execute page_local: %v", err)
		c.Check(out == "<main>L(M(base))</main>", "block-local variable ignored by extends, got %q", out)

		// Nested block then repeated block.Super must return to the same
		// override position; the inner block must not clobber outer super.
		nested, err := set.FromCache("nested_child.tpl")
		c.Check(err == nil, "FromCache nested_child.tpl: %v", err)
		out, err = nested.Execute(nil)
		c.Check(err == nil, "Execute nested blocks: %v", err)
		c.Check(strings.Contains(out, "outer[base|inner-child(inner-default)|base]"),
			"repeated Super keeps outer position; inner Super uses its own chain in %q", out)
		c.Check(strings.Contains(out, "N(outer[base|inner-child(inner-default)|base])"), "child override wraps whole chain in %q", out)

		// Dynamic relative paths resolve against the file containing extends.
		relPage, err := set.FromCache("views/page_rel.tpl")
		c.Check(err == nil, "FromCache views/page_rel.tpl: %v", err)
		out, err = relPage.Execute(nil)
		c.Check(err == nil, "Execute relative dynamic chain: %v", err)
		c.Check(strings.Contains(out, "R(RM(relbase))"), "relative dynamic chain output = %q", out)

		// The static string-literal form keeps working exactly as before.
		mid, err := set.FromCache("mid.tpl")
		c.Check(err == nil, "FromCache mid.tpl: %v", err)
		out, err = mid.Execute(nil)
		c.Check(err == nil, "Execute static mid.tpl: %v", err)
		c.Check(out == "<main>M(base)</main>", "static chain output = %q", out)

		// All three writer entry points share the same selection rules and
		// escaping behavior.
		var buf bytes.Buffer
		err = page.ExecuteWriter(p.Context{"term": "<b>", "n": 4}, &buf)
		c.Check(err == nil, "ExecuteWriter: %v", err)
		c.Check(buf.String() == "<main>P(M(base)) &lt;b&gt; 4</main>", "buffered writer output = %q", buf.String())

		buf.Reset()
		err = page.ExecuteWriterUnbuffered(p.Context{"term": "<i>", "n": 5}, &buf)
		c.Check(err == nil, "ExecuteWriterUnbuffered: %v", err)
		c.Check(buf.String() == "<main>P(M(base)) &lt;i&gt; 5</main>", "direct writer output = %q", buf.String())

		raw, err := page.ExecuteBytes(p.Context{"term": "k", "n": 6})
		c.Check(err == nil, "ExecuteBytes: %v", err)
		c.Check(string(raw) == "<main>P(M(base)) k 6</main>", "bytes output = %q", string(raw))

		// The direct writer keeps propagating underlying write errors instead
		// of swallowing them.
		fw := &failingWriter{}
		err = page.ExecuteWriterUnbuffered(p.Context{"term": "w", "n": 8}, fw)
		c.Check(err != nil && strings.Contains(err.Error(), "disk full"), "direct writer propagates write error, got %v", err)
	})
}

// TestDynamicLayoutIsolation covers include-only data isolation, independent
// include inheritance chains and concurrent use of one cached entry template
// across tenants.
func TestDynamicLayoutIsolation(t *testing.T) {
	taskcheck.Run(t, func(c *taskcheck.C) {
		set, _, _ := chainTemplates(t)

		// A static include renders its own inheritance chain without bringing
		// the host page's overrides into it.
		host, err := set.FromCache("host.tpl")
		c.Check(err == nil, "FromCache host.tpl: %v", err)
		out, err := host.Execute(nil)
		c.Check(err == nil, "Execute host with include: %v", err)
		c.Check(strings.Contains(out, "H(base)"), "host chain rendered in %q", out)
		c.Check(strings.Contains(out, "<aside>C(card)</aside>"), "include kept its own chain in %q", out)

		// The same layout included through two independent include branches is
		// not treated as a cycle (cycle detection is per inheritance path).
		host2, err := set.FromCache("host2.tpl")
		c.Check(err == nil, "FromCache host2.tpl: %v", err)
		out, err = host2.Execute(nil)
		c.Check(err == nil, "Execute repeated independent includes: %v", err)
		c.Check(strings.Count(out, "S") == 2, "both includes rendered in %q", out)

		// include only isolates page data: the outer request's outerOnly must
		// not reach the included template, whose own dynamic extends then fails.
		only, err := set.FromCache("inc_only_outer.tpl")
		c.Check(err == nil, "FromCache inc_only_outer.tpl: %v", err)
		_, err = only.Execute(p.Context{"outerOnly": "cardbase2.tpl"})
		c.Check(err != nil, "outer data must not leak into include-only: %v", err)

		// With an isolated "with" pair the included dynamic extends can resolve
		// using exactly that public data.
		onlyWith, err := set.FromCache("inc_only_with.tpl")
		c.Check(err == nil, "FromCache inc_only_with.tpl: %v", err)
		out, err = onlyWith.Execute(p.Context{"outerOnly": "cardbase.tpl"})
		c.Check(err == nil, "Execute include-only with isolated data: %v", err)
		c.Check(out == "<box>X(card2)</box>", "include-only dynamic extends uses isolated data, got %q", out)

		// A non-isolated include with its own dynamic extends still works and
		// keeps its independent chain.
		incCardDyn, err := set.FromCache("inc_only.tpl")
		c.Check(err == nil, "FromCache inc_only.tpl: %v", err)
		out, err = incCardDyn.Execute(nil)
		c.Check(err == nil, "Execute included dynamic chain: %v", err)
		c.Check(out == "<aside>CD(card)</aside>", "included dynamic chain output = %q", out)

		// A dynamic include resolves and renders its own chain as well.
		incDyn, err := set.FromCache("inc_dyn.tpl")
		c.Check(err == nil, "FromCache inc_dyn.tpl: %v", err)
		out, err = incDyn.Execute(nil)
		c.Check(err == nil, "Execute dynamic include: %v", err)
		c.Check(out == "<aside>C(card)</aside>", "dynamic include output = %q", out)

		// One FromCache entry template serves different tenants concurrently;
		// parsed templates are reused without rebuilding the TemplateSet.
		page, err := set.FromCache("page.tpl")
		c.Check(err == nil, "FromCache shared page.tpl: %v", err)
		pageAgain, err := set.FromCache("page.tpl")
		c.Check(err == nil, "second FromCache: %v", err)
		c.Check(page == pageAgain, "FromCache returns the reused parsed template")

		tenants := []struct {
			layout string
			term   string
			n      int
			want   string
		}{
			{"mid.tpl", "a", 1, "<main>P(M(base)) a 1</main>"},
			{"solo.tpl", "b", 2, "<solo>P(solo) b 2</solo>"},
			{"dynmid.tpl", "c", 3, "<main>P(D(base)) c 3</main>"},
		}

		var wg sync.WaitGroup
		var failures atomic.Int64
		const iterations = 25
		for _, tenant := range tenants {
			wg.Add(1)
			go func(tenant struct {
				layout string
				term   string
				n      int
				want   string
			}) {
				defer wg.Done()
				for range iterations {
					got, err := page.Execute(p.Context{"layout": tenant.layout, "term": tenant.term, "n": tenant.n})
					if err != nil || got != tenant.want {
						failures.Add(1)
						t.Errorf("tenant %s: got %q err=%v want %q", tenant.layout, got, err, tenant.want)
						return
					}
				}
			}(tenant)
		}
		wg.Wait()
		c.Check(failures.Load() == 0, "concurrent tenant renders had %d failures", failures.Load())

		// After concurrent renders the cached AST still serves a fresh request.
		out, err = page.Execute(p.Context{"layout": "mid.tpl", "term": "d", "n": 4})
		c.Check(err == nil, "post-concurrency Execute: %v", err)
		c.Check(out == "<main>P(M(base)) d 4</main>", "post-concurrency output = %q", out)
	})
}

// TestDynamicLayoutErrors covers invalid parent expressions, missing files,
// cycles, error metadata and recovery of subsequent requests.
func TestDynamicLayoutErrors(t *testing.T) {
	taskcheck.Run(t, func(c *taskcheck.C) {
		set, _, _ := chainTemplates(t)
		page, err := set.FromCache("page.tpl")
		c.Check(err == nil, "FromCache page.tpl: %v", err)
		fieldPage, err := set.FromCache("page_field.tpl")
		c.Check(err == nil, "FromCache page_field.tpl: %v", err)

		wantErr := func(name string, tpl *p.Template, wantName string, ctx p.Context, fragments ...string) {
			t.Helper()
			_, err := tpl.Execute(ctx)
			c.Check(err != nil, "%s: expected error", name)
			if err == nil {
				return
			}
			var pErr *p.Error
			c.Check(errors.As(err, &pErr), "%s: error is *pongo2.Error, got %T", name, err)
			c.Check(pErr != nil && pErr.Filename == wantName, "%s: error names extending template, got %q", name, filenameOf(pErr))
			c.Check(pErr != nil && pErr.Line >= 1 && pErr.Column >= 1, "%s: error carries extends position, got line=%d col=%d",
				name, lineOf(pErr), colOf(pErr))
			for _, fragment := range fragments {
				c.Check(strings.Contains(err.Error(), fragment), "%s: error %q contains %q", name, err.Error(), fragment)
			}
		}

		wantErr("nil parent", page, "page.tpl", p.Context{"layout": nil}, "nil")
		wantErr("non-string parent", page, "page.tpl", p.Context{"layout": 42}, "string")
		wantErr("empty parent", page, "page.tpl", p.Context{"layout": ""}, "empty string")
		wantErr("missing file", page, "page.tpl", p.Context{"layout": "does-not-exist.tpl"}, "does-not-exist.tpl")
		wantErr("missing nested field", fieldPage, "page_field.tpl", p.Context{}, "nil")

		// A cycle in one level of the chain is reported at the extends level
		// that closes the loop, using loader-normalized template identities.
		cyc1, err := set.FromCache("cyc1.tpl")
		c.Check(err == nil, "FromCache cyc1.tpl: %v", err)
		_, err = cyc1.Execute(p.Context{"cycNext": "cyc1.tpl"})
		c.Check(err != nil, "cycle expected an error")
		if err != nil {
			c.Check(strings.Contains(err.Error(), "cycle"), "cycle error mentions cycle: %q", err.Error())
			c.Check(strings.Contains(err.Error(), "cyc1.tpl"), "cycle error names repeated identity: %q", err.Error())
			var pErr *p.Error
			c.Check(errors.As(err, &pErr), "cycle error is *pongo2.Error")
			c.Check(pErr != nil && pErr.Filename == "cyc2.tpl", "cycle error points at the failing extends level, got %q",
				filenameOf(pErr))
		}

		// Reusing the same layout in two independent includes is not a cycle
		// (already rendered in isolation group; assert here directly too).
		host2, err := set.FromCache("host2.tpl")
		c.Check(err == nil, "FromCache host2.tpl: %v", err)
		_, err = host2.Execute(nil)
		c.Check(err == nil, "independent includes must not form a cycle: %v", err)

		// After every failure, a later request selecting a valid layout still
		// succeeds: no failed selection is remembered on the shared AST.
		for _, bad := range []p.Context{
			{"layout": nil},
			{"layout": 7},
			{"layout": ""},
			{"layout": "missing.tpl"},
		} {
			_, err = page.Execute(bad)
			c.Check(err != nil, "bad layout %v should fail", bad)
			out, ok := page.Execute(p.Context{"layout": "mid.tpl", "term": "ok", "n": 0})
			c.Check(ok == nil, "recovery Execute: %v", ok)
			c.Check(out == "<main>P(M(base)) ok 0</main>", "recovery output = %q", out)
		}

		// Failures happen before the layout body is rendered: buffered output
		// must not contain partial layout content.
		var buf bytes.Buffer
		err = page.ExecuteWriter(p.Context{"layout": "missing.tpl"}, &buf)
		c.Check(err != nil, "ExecuteWriter with bad layout should fail")
		c.Check(buf.Len() == 0, "nothing is written before chain resolution, got %q", buf.String())
	})
}

func filenameOf(e *p.Error) string {
	if e == nil {
		return ""
	}
	return e.Filename
}

func lineOf(e *p.Error) int {
	if e == nil {
		return 0
	}
	return e.Line
}

func colOf(e *p.Error) int {
	if e == nil {
		return 0
	}
	return e.Column
}
