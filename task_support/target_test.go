package task_support

import (
	"bytes"
	"fmt"
	"io"
	"strings"
	"sync"
	"testing"
	"text/template"

	jet "github.com/CloudyKit/jet/v6"
	"github.com/CloudyKit/jet/v6/task_support/taskcheck"
)

type contextData struct {
	Value     string
	URL       string
	Query     string
	Term      string
	Mask      string
	Count     int
	Items     []string
	Condition bool
}

func loadTemplates(loader *jet.InMemLoader, templates map[string]string) *jet.InMemLoader {
	for name, content := range templates {
		loader.Set(name, content)
	}
	return loader
}

func newContextSet(templates map[string]string) (*jet.Set, *jet.InMemLoader) {
	loader := loadTemplates(jet.NewInMemLoader(), templates)
	set := jet.NewSet(loader, jet.WithContextualAutoescape())
	return set, loader
}

func renderContext(t *testing.T, set *jet.Set, name string, data interface{}) (string, error) {
	t.Helper()
	template, err := set.GetTemplate(name)
	if err != nil {
		return "", err
	}
	var buf bytes.Buffer
	err = template.Execute(&buf, nil, data)
	return buf.String(), err
}

func expectContext(t *testing.T, c *taskcheck.C, set *jet.Set, name string, data interface{}, want string) {
	t.Helper()
	got, err := renderContext(t, set, name, data)
	c.Check(err == nil, "%s: unexpected error: %v", name, err)
	c.Check(got == want, "%s: got %q, want %q", name, got, want)
}

func expectContextError(t *testing.T, c *taskcheck.C, set *jet.Set, name string, data interface{}, wantSubstring ...string) error {
	t.Helper()
	got, err := renderContext(t, set, name, data)
	c.Check(err != nil, "%s: expected an error, got output %q", name, got)
	if err == nil {
		return nil
	}
	for _, part := range wantSubstring {
		c.Check(strings.Contains(err.Error(), part), "%s: error %q does not mention %q", name, err.Error(), part)
	}
	return err
}

type recurseNode struct {
	Name     string
	Children []recurseNode
}

// rendererValue implements jet.Renderer and writes directly to the output.
type rendererValue struct{}

func (rendererValue) Render(r *jet.Runtime) { r.Writer.Write([]byte("<raw>")) }

func expectedAttr(s string) string { return template.HTMLEscapeString(s) }

func TestContextControlFlow(t *testing.T) {
	taskcheck.Run(t, func(c *taskcheck.C) {
		// Zero iterations and multiple iterations must both work when the
		// loop body is context-neutral.
		set, _ := newContextSet(map[string]string{
			"loop": `<ul>{{range .Items}}<li>{{.}}</li>{{end}}</ul>`,
		})
		out, err := renderContext(t, set, "loop", contextData{Items: nil})
		c.Check(err == nil, "zero iterations: unexpected error: %v", err)
		c.Check(out == "<ul></ul>", "zero iterations: got %q", out)

		out, err = renderContext(t, set, "loop", contextData{Items: []string{"a", "b<c>", "d&e"}})
		c.Check(err == nil, "multiple iterations: unexpected error: %v", err)
		c.Check(out == "<ul><li>a</li><li>b&lt;c&gt;</li><li>d&amp;e</li></ul>", "multiple iterations: got %q", out)

		// Loop body that leaves and re-enters the text state with a nested
		// tag is fine; the body must return to the entry context.
		set, _ = newContextSet(map[string]string{
			"loopTags": `<div>{{range .Items}}<p>{{.}}</p>{{end}}</div>`,
		})
		out, err = renderContext(t, set, "loopTags", contextData{Items: []string{"x", "y"}})
		c.Check(err == nil, "loop with nested tags: unexpected error: %v", err)
		c.Check(out == "<div><p>x</p><p>y</p></div>", "loop with nested tags: got %q", out)

		// A loop body that leaves a quoted attribute open must be rejected:
		// with zero iterations the attribute would never be opened.
		set, _ = newContextSet(map[string]string{
			"unbalancedLoop": `{{range .Items}}<a title="{{end}}">y</a>`,
		})
		expectContextError(t, c, set, "unbalancedLoop", contextData{Items: nil}, "loop", "HTML context")

		// A loop body that opens and closes a quoted attribute (returning to
		// the entry state) is accepted for zero and many iterations.
		set, _ = newContextSet(map[string]string{
			"balancedLoop": `<div>{{range .Items}}<a title="{{.}}">i</a>{{end}}</div>`,
		})
		out, err = renderContext(t, set, "balancedLoop", contextData{Items: nil})
		c.Check(err == nil, "balanced loop zero: unexpected error: %v", err)
		c.Check(out == "<div></div>", "balanced loop zero: got %q", out)
		out, err = renderContext(t, set, "balancedLoop", contextData{Items: []string{"<a", "<b"}})
		c.Check(err == nil, "balanced loop many: unexpected error: %v", err)
		c.Check(out == `<div><a title="&lt;a">i</a><a title="&lt;b">i</a></div>`, "balanced loop many: got %q", out)

		// if/else must agree on the resulting HTML context; here the true
		// branch leaves a quoted attribute open and the false branch does not.
		set, _ = newContextSet(map[string]string{
			"badIf": `<a {{if .Condition}}title="{{else}}title="x">{{end}}">y</a>`,
		})
		err = expectContextError(t, c, set, "badIf", contextData{Condition: true}, "if branches", "inconsistent")
		c.Check(err != nil, "badIf: expected branch mismatch error: %v", err)

		// if with no else is compared to the empty branch too.
		set, _ = newContextSet(map[string]string{
			"badEmptyElse": `<a {{if .Condition}}title="{{end}}">y</a>`,
		})
		expectContextError(t, c, set, "badEmptyElse", contextData{Condition: true}, "if branches")

		// if/else branches that both stay in text context and print escaped
		// values are fine.
		set, _ = newContextSet(map[string]string{
			"goodIf": `{{if .Condition}}<p>{{.Value}}</p>{{else}}<span>{{.Value}}</span>{{end}}`,
		})
		out, err = renderContext(t, set, "goodIf", contextData{Condition: true, Value: "<v>"})
		c.Check(err == nil, "goodIf true: unexpected error: %v", err)
		c.Check(out == "<p>&lt;v&gt;</p>", "goodIf true: got %q", out)
		out, err = renderContext(t, set, "goodIf", contextData{Condition: false, Value: "<v>"})
		c.Check(err == nil, "goodIf false: unexpected error: %v", err)
		c.Check(out == "<span>&lt;v&gt;</span>", "goodIf false: got %q", out)

		// A branch that opens a quoted attribute and returns inside it must be
		// rejected because the other branch would remain in text.
		set, _ = newContextSet(map[string]string{
			"attrBranch": `<span title="{{if .Condition}}a{{end}}">x</span>`,
		})
		// This is actually safe: the attribute is opened by surrounding static
		// text, so both branches leave the same attribute-value context.
		out, err = renderContext(t, set, "attrBranch", contextData{Condition: true})
		c.Check(err == nil, "attrBranch true: unexpected error: %v", err)
		c.Check(out == `<span title="a">x</span>`, "attrBranch true: got %q", out)
		out, err = renderContext(t, set, "attrBranch", contextData{Condition: false})
		c.Check(err == nil, "attrBranch false: unexpected error: %v", err)
		c.Check(out == `<span title="">x</span>`, "attrBranch false: got %q", out)

		// Structural positions must be rejected with the real template and
		// line number, even when reached through extends and include.
		structuralCases := map[string]struct {
			template string
			data     contextData
		}{
			"eventAttr":    {`<a onclick="{{.Value}}">x</a>`, contextData{Value: "alert(1)"}},
			"styleAttr":    {`<a style="{{.Value}}">x</a>`, contextData{Value: "color:red"}},
			"scriptBody":   {`<script>{{.Value}}</script>`, contextData{Value: "alert(1)"}},
			"styleBody":    {`<style>{{.Value}}</style>`, contextData{Value: "color:red"}},
			"comment":      {`<!-- {{.Value}} -->`, contextData{Value: "x"}},
			"tagName":      {`<{{.Value}}>x</{{.Value}}>`, contextData{Value: "b"}},
			"attrName":     {`<a {{.Value}}="x">y</a>`, contextData{Value: "href"}},
			"unquotedAttr": {`<a title={{.Value}}>y</a>`, contextData{Value: "x"}},
			"urlScheme":    {`<a href="{{.Value}}://x">y</a>`, contextData{Value: "javascript"}},
			"urlQueryName": {`<a href="/search?{{.Value}}=1">y</a>`, contextData{Value: "q"}},
			"urlPathPart":  {`<a href="/search/{{.Value}}">y</a>`, contextData{Value: "q"}},
			"urlFragment":  {`<a href="/search#{{.Value}}">y</a>`, contextData{Value: "q"}},
			"urlAfterFull": {`<a href="{{.Value}}/x">y</a>`, contextData{Value: "http://e"}},
		}
		for name, tc := range structuralCases {
			set, _ := newContextSet(map[string]string{
				"layout": `<div>{{yield value()}}</div>`,
				"child":  `{{extends "layout"}}{{block value()}}{{include "struct"}}{{end}}`,
				"struct": tc.template,
			})
			err := expectContextError(t, c, set, "child", tc.data, "HTML context", "/struct")
			c.Check(err != nil, "%s: expected rejection", name)
		}

		// The composition is checked before expressions are evaluated: even
		// an expression that would fail at runtime reports the HTML context
		// problem first.
		set, _ = newContextSet(map[string]string{
			"order": `<script>{{.Missing.Field}}</script>`,
		})
		err = expectContextError(t, c, set, "order", contextData{}, "HTML context", "/order")
		c.Check(err != nil && !strings.Contains(err.Error(), "no field or method"), "order: unexpected error kind: %v", err)

		// Values implementing Renderer bypass escaping and are rejected.
		set, _ = newContextSet(map[string]string{
			"renderer": `<p>{{.Rendered}}</p>`,
		})
		_, err = renderContext(t, set, "renderer", map[string]interface{}{"Rendered": rendererValue{}})
		c.Check(err != nil, "Renderer value should be rejected: %v", err)
		c.Check(err != nil && strings.Contains(err.Error(), "Renderer"), "Renderer value error: %v", err)

		// raw / unsafe / SafeWriter bypasses are rejected.
		for _, expr := range []string{
			`{{.Value|raw}}`,
			`{{.Value|unsafe}}`,
			`{{safeHtml(.Value)}}`,
			`{{safeJs(.Value)}}`,
			`{{writeJson(.Value)}}`,
		} {
			set, _ := newContextSet(map[string]string{
				"bypass": expr,
			})
			err := expectContextError(t, c, set, "bypass", contextData{Value: "<x>"}, "bypass")
			c.Check(err != nil, "bypass %q: expected rejection", expr)
		}

		// Recursive composition with a context that cannot converge must
		// report an error instead of analyzing forever.
		set, _ = newContextSet(map[string]string{
			"recurse": `{{block rec()}}<a title="{{yield rec()}}">{{end}}{{yield rec()}}`,
		})
		_, err = renderContext(t, set, "recurse", contextData{})
		c.Check(err != nil, "recursive block should fail: %v", err)
		c.Check(err != nil && strings.Contains(err.Error(), "HTML context"), "recursive block error: %v", err)

		// A recursive block that converges (yields itself in the same text
		// context) must be accepted; runtime recursion is bounded by data.
		set, _ = newContextSet(map[string]string{
			"recurseGood": `{{import "menuLib"}}{{yield menu()}}`,
			"menuLib":     `{{block menu()}}<ul>{{range .}}{{if .Children}}<li>{{.Name}}{{yield menu() .Children}}</li>{{else}}<li>{{.Name}}</li>{{end}}{{end}}</ul>{{end}}`,
		})
		out, err = renderContext(t, set, "recurseGood", []recurseNode{
			{Name: "a"},
			{Name: "b", Children: []recurseNode{{Name: "c"}}},
		})
		c.Check(err == nil, "converged recursion: unexpected error: %v", err)
		c.Check(out == "<ul><li>a</li><li>b<ul><li>c</li></ul></li></ul>", "converged recursion: got %q", out)

		// A block yielding the same content twice from different HTML
		// contexts gets the right policy per position.
		set, _ = newContextSet(map[string]string{
			"recurseMulti": `{{import "recLib"}}{{yield wrap() content}}{{.Term}}{{end}}`,
			"recLib":       `{{block wrap()}}<p>{{yield content}}</p><a href="/q?x={{yield content}}">q</a>{{end}}`,
		})
		out, err = renderContext(t, set, "recurseMulti", contextData{Term: "a&b"})
		c.Check(err == nil, "block content reused: unexpected error: %v", err)
		c.Check(out == "<p>a&amp;b</p><a href=\"/q?x=a%26b\">q</a>", "block content reused: got %q", out)

		// Dynamic include is checked once the concrete template is known and
		// runs with the caller's context.
		set, _ = newContextSet(map[string]string{
			"dynTemplate": `{{.Term}}`,
			"dynBad":      `<script>{{.Term}}</script>`,
			"dynQuery":    `<a href="/search?q={{include .Value}}">x</a>`,
			"dynText":     `<p>{{include .Value}}</p>`,
			"dynBadUse":   `<script>{{include .Value}}</script>`,
		})
		out, err = renderContext(t, set, "dynQuery", contextData{Value: "dynTemplate", Term: "a&b"})
		c.Check(err == nil, "dynamic include in query: unexpected error: %v", err)
		c.Check(out == `<a href="/search?q=a%26b">x</a>`, "dynamic include in query: got %q", out)
		out, err = renderContext(t, set, "dynText", contextData{Value: "dynTemplate", Term: "a&b"})
		c.Check(err == nil, "dynamic include in text: unexpected error: %v", err)
		c.Check(out == "<p>a&amp;b</p>", "dynamic include in text: got %q", out)
		_, err = renderContext(t, set, "dynBadUse", contextData{Value: "dynTemplate", Term: "x"})
		c.Check(err != nil, "dynamic include in script should fail: %v", err)
		_, err = renderContext(t, set, "dynText", contextData{Value: "dynBad", Term: "x"})
		c.Check(err != nil, "dynamic include of bad template should fail: %v", err)

		// Errors must point at the real template and line and trace the call
		// position.
		set, _ = newContextSet(map[string]string{
			"layoutErr": `<div>{{yield value()}}</div>`,
			"childErr":  "{{extends \"layoutErr\"}}\n{{block value()}}\n\n{{include \"incErr\"}}{{end}}",
			"incErr":    "\n<a onclick=\"{{.Value}}\">x</a>",
		})
		err = expectContextError(t, c, set, "childErr", contextData{Value: "go()"}, "HTML context", "/incErr", ":2", "included from", "/childErr")

		// Structural rejection through a three-layer extends chain names the
		// real offending template.
		set, _ = newContextSet(map[string]string{
			"top":    `<p>{{yield body()}}</p>`,
			"middle": `{{extends "top"}}{{block body()}}{{include "leaf"}}{{end}}`,
			"leaf":   `<a href="{{.Value}}">x</a>`,
		})
		out, err = renderContext(t, set, "middle", contextData{Value: "javascript:alert(1)"})
		// Safe within the full URL position if sanitized; verify sanitization
		// through the composition.
		c.Check(err == nil, "three-layer URL: unexpected error: %v", err)
		c.Check(out == `<p><a href="#ZgotmplZ">x</a></p>`, "three-layer URL: got %q", out)

		// Failure must not poison the Set for later successful renders.
		set, _ = newContextSet(map[string]string{
			"badOnce":  `<script>{{.Value}}</script>`,
			"goodNext": `<p>{{.Value}}</p>`,
		})
		_, err = renderContext(t, set, "badOnce", contextData{Value: "x"})
		c.Check(err != nil, "failure should be reported: %v", err)
		if err != nil {
			c.Check(strings.Contains(err.Error(), "HTML context"), "failure error: %v", err)
		}
		out, err = renderContext(t, set, "goodNext", contextData{Value: "<y>"})
		c.Check(err == nil, "same Set after failure: unexpected error: %v", err)
		c.Check(out == "<p>&lt;y&gt;</p>", "same Set after failure: got %q", out)

		// Repeat a successful render on the same Set (analysis cache hit).
		first, err := renderContext(t, set, "goodNext", contextData{Value: "<one>"})
		c.Check(err == nil, "reuse first: unexpected error: %v", err)
		second, err := renderContext(t, set, "goodNext", contextData{Value: "<two>"})
		c.Check(err == nil, "reuse second: unexpected error: %v", err)
		c.Check(first == "<p>&lt;one&gt;</p>" && second == "<p>&lt;two&gt;</p>", "reuse outputs: %q and %q", first, second)
	})
}

func TestContextComposition(t *testing.T) {
	taskcheck.Run(t, func(c *taskcheck.C) {
		set, _ := newContextSet(map[string]string{
			"layout": `<p>{{yield value()}}</p>`,
			"child":  `{{extends "layout"}}{{block value()}}{{.Value}}{{end}}`,
		})
		out, err := renderContext(t, set, "child", contextData{Value: "<A&B>"})
		c.Check(err == nil, "three layers: unexpected error: %v", err)
		c.Check(out == "<p>&lt;A&amp;B&gt;</p>", "three layers: got %q", out)

		// A real three-layer inheritance chain: child -> middle -> base. The
		// child only overrides value once; base uses it in text, a double
		// quoted attribute, a single quoted attribute and a query value.
		set, _ = newContextSet(map[string]string{
			"gbase":  `<p>{{yield value()}}</p><b title="{{yield value()}}"></b><c data-x='{{yield value()}}'></c><a href="/search?q={{yield value()}}">q</a>`,
			"gmid":   `{{extends "gbase"}}{{block value()}}{{.Value}}{{end}}`,
			"gchild": `{{extends "gmid"}}{{block value()}}{{include "gterm"}}{{end}}`,
			"gterm":  `{{.Term}}`,
		})
		out, err = renderContext(t, set, "gchild", contextData{Term: "a&b=c d+e"})
		c.Check(err == nil, "three-layer chain: unexpected error: %v", err)
		want := `<p>a&amp;b=c d+e</p><b title="a&amp;b=c d+e"></b><c data-x='a&amp;b=c d+e'></c><a href="/search?q=a%26b%3Dc%20d%2Be">q</a>`
		c.Check(out == want, "three-layer chain: got %q, want %q", out, want)

		// Multiple positions, same block, same include.
		set, _ = newContextSet(map[string]string{
			"page":   `<p>{{yield value()}}</p><span title="{{yield value()}}">t</span><a href="/search?q={{include "term"}}">s</a>`,
			"child2": `{{extends "page"}}{{block value()}}{{include "term"}}{{end}}`,
			"term":   `{{.Term}}`,
		})
		out, err = renderContext(t, set, "child2", contextData{Term: "a&b=c d+e"})
		c.Check(err == nil, "multi position: unexpected error: %v", err)
		want = `<p>a&amp;b=c d+e</p><span title="a&amp;b=c d+e">t</span><a href="/search?q=a%26b%3Dc%20d%2Be">s</a>`
		c.Check(out == want, "multi position: got %q, want %q", out, want)

		// The same parsed block used from multiple contexts in one template
		// must not be pinned to the first position's policy. The inline block
		// definition is also invoked immediately, giving a fourth text use.
		set, _ = newContextSet(map[string]string{
			"positions": `<i>{{block v()}}{{.Value}}{{end}}</i>` +
				`<p>{{yield v()}}</p>` +
				`<b title="{{yield v()}}"></b>` +
				`<a href="{{yield v()}}">u</a>` +
				`<a href="/search?q={{yield v()}}">q</a>`,
		})
		out, err = renderContext(t, set, "positions", contextData{Value: "<x>"})
		c.Check(err == nil, "positions: unexpected error: %v", err)
		c.Check(strings.Count(out, "&lt;x&gt;") == 4, "positions: escaped count in %q", out)
		c.Check(strings.Contains(out, "href=\"&lt;x&gt;\""), "positions: relative URL should be attribute-escaped in %q", out)
		// As a relative URL (no scheme before ':'), "<x>" is not a scheme.
		// Query position percent-encodes it.
		c.Check(strings.Contains(out, "q=%3Cx%3E"), "positions: query value should be percent-encoded in %q", out)

		// The block reused first in a text position and then in a query
		// position must not keep the text policy on the second call.
		set, _ = newContextSet(map[string]string{
			"mask":     `{{.Mask}}`,
			"reuse":    `{{import "reuseLib"}}<p>{{yield mask()}}</p><a href="/s?q={{yield mask()}}">q</a>`,
			"reuseLib": `{{block mask()}}{{include "mask"}}{{end}}`,
		})
		out, err = renderContext(t, set, "reuse", contextData{Term: "a&b", Mask: "a&b"})
		c.Check(err == nil, "block mask reuse: unexpected error: %v", err)
		c.Check(out == `<p>a&amp;b</p><a href="/s?q=a%26b">q</a>`, "block mask reuse: got %q", out)

		// include used from a text position and inside a query value.
		set, _ = newContextSet(map[string]string{
			"inc":      `{{.Term}}`,
			"incText":  `<p>{{include "inc"}}</p>`,
			"incQuery": `<a href="/search?q={{include "inc"}}">x</a>`,
			"incTitle": `<span title="{{include "inc"}}"></span>`,
		})
		for name, wantOut := range map[string]string{
			"incText":  "<p>a&amp;b</p>",
			"incQuery": `<a href="/search?q=a%26b">x</a>`,
			"incTitle": `<span title="a&amp;b"></span>`,
		} {
			out, err = renderContext(t, set, name, contextData{Term: "a&b"})
			c.Check(err == nil, "%s: unexpected error: %v", name, err)
			c.Check(out == wantOut, "%s: got %q, want %q", name, out, wantOut)
		}

		// Full URL policy: explicit unsafe scheme becomes #ZgotmplZ, safe
		// schemes and relative URLs pass through with attribute escaping.
		set, _ = newContextSet(map[string]string{
			"urls": `<a href="{{.URL}}">x</a><img src="{{.URL}}"><form action="{{.URL}}"></form>`,
		})
		out, err = renderContext(t, set, "urls", contextData{URL: "javascript:alert(7)"})
		c.Check(err == nil, "urls unsafe: unexpected error: %v", err)
		c.Check(strings.Count(out, `href="#ZgotmplZ"`) == 1, "urls unsafe: href in %q", out)
		c.Check(strings.Count(out, `src="#ZgotmplZ"`) == 1, "urls unsafe: src in %q", out)
		c.Check(strings.Count(out, `action="#ZgotmplZ"`) == 1, "urls unsafe: action in %q", out)
		for _, safeURL := range []string{
			"http://example.com/?a=1&b=2",
			"https://example.com/x",
			"mailto:user@example.com",
			"/relative/path",
		} {
			out, err = renderContext(t, set, "urls", contextData{URL: safeURL})
			c.Check(err == nil, "urls %q: unexpected error: %v", safeURL, err)
			c.Check(strings.Contains(out, "href=\""+expectedAttr(safeURL)+"\""), "urls %q: got %q", safeURL, out)
		}

		// Full URL: scheme check happens before attribute escaping.
		set, _ = newContextSet(map[string]string{
			"urlCheck": `<a href="{{.URL}}">x</a>`,
		})
		out, err = renderContext(t, set, "urlCheck", contextData{URL: "java&script:alert(1)"})
		c.Check(err == nil, "full URL scheme with &: unexpected error: %v", err)
		c.Check(out == `<a href="#ZgotmplZ">x</a>`, "full URL scheme with &: got %q", out)
		out, err = renderContext(t, set, "urlCheck", contextData{URL: `http://x/?a=1&b="`})
		c.Check(err == nil, "full URL escaping order: unexpected error: %v", err)
		c.Check(out == `<a href="http://x/?a=1&amp;b=&#34;">x</a>`, "full URL escaping order: got %q", out)

		// Query value: percent-encode by UTF-8 byte first, then attribute
		// escape; unreserved characters are preserved.
		set, _ = newContextSet(map[string]string{
			"queryEscape": `<a href="/search?q={{.Term}}">x</a>`,
		})
		for raw, wantEncoded := range map[string]string{
			"a&b=c+d":  `<a href="/search?q=a%26b%3Dc%2Bd">x</a>`,
			"space x":  `<a href="/search?q=space%20x">x</a>`,
			"a-z._~09": `<a href="/search?q=a-z._~09">x</a>`,
			"a/b?c":    `<a href="/search?q=a%2Fb%3Fc">x</a>`,
			"%":        `<a href="/search?q=%25">x</a>`,
			"é":        `<a href="/search?q=%C3%A9">x</a>`,
		} {
			out, err = renderContext(t, set, "queryEscape", contextData{Term: raw})
			c.Check(err == nil, "query value %q: unexpected error: %v", raw, err)
			c.Check(out == wantEncoded, "query value %q: got %q, want %q", raw, out, wantEncoded)
		}
		// The query escaping yields no raw "&", "=" or "+" in the output.
		q, err := renderContext(t, set, "queryEscape", contextData{Term: "a&b=c+d"})
		c.Check(err == nil, "query value parameters: unexpected error: %v", err)
		c.Check(!strings.Contains(strings.SplitN(q, `">x</a>`, 2)[0], "&="), "query value must not introduce raw parameter separators: %q", q)

		// Attribute escaping, text escaping.
		c.Check(expectedAttr("<A&B>") == "&lt;A&amp;B&gt;", "text escaping")
		c.Check(expectedAttr(`"x'`) == "&#34;x&#39;", "attribute escaping of quotes")

		// A static-only value (no interpolation) is never rewritten.
		set, _ = newContextSet(map[string]string{
			"staticURL": `<a href="javascript:void(0)">x</a><a href="{{.URL}}">y</a>`,
		})
		out, err = renderContext(t, set, "staticURL", contextData{URL: "javascript:void(0)"})
		c.Check(err == nil, "static URL: unexpected error: %v", err)
		c.Check(out == `<a href="javascript:void(0)">x</a><a href="#ZgotmplZ">y</a>`, "static URL: got %q", out)
	})
}

func TestContextCompatibility(t *testing.T) {
	taskcheck.Run(t, func(c *taskcheck.C) {
		// Default mode keeps its old behavior: everything is escaped the
		// same way, unsafe schemes included, and structural positions are
		// not rejected.
		loader := loadTemplates(jet.NewInMemLoader(), map[string]string{
			"plain":   `<p>{{.Value}}</p><a title="{{.Value}}" href="{{.Value}}">x</a>`,
			"script":  `<script>{{.Value}}</script>`,
			"query":   `<a href="/search?q={{.Query}}">x</a>`,
			"inherit": `<p>{{yield value()}}</p>|<a title="{{yield value()}}">x</a>`,
			"child":   `{{extends "inherit"}}{{block value()}}{{.Value}}{{end}}`,
		})
		def := jet.NewSet(loader)
		out, err := renderContext(t, def, "plain", contextData{Value: "<A&B>"})
		c.Check(err == nil, "default mode: unexpected error: %v", err)
		c.Check(out == `<p>&lt;A&amp;B&gt;</p><a title="&lt;A&amp;B&gt;" href="&lt;A&amp;B&gt;">x</a>`, "default mode: got %q", out)
		out, err = renderContext(t, def, "script", contextData{Value: "<A&B>"})
		c.Check(err == nil, "default mode script: unexpected error: %v", err)
		c.Check(out == `<script>&lt;A&amp;B&gt;</script>`, "default mode script: got %q", out)
		out, err = renderContext(t, def, "query", contextData{Query: "a&b=c+d"})
		c.Check(err == nil, "default mode query: unexpected error: %v", err)
		c.Check(out == `<a href="/search?q=a&amp;b=c+d">x</a>`, "default mode query: got %q", out)
		out, err = renderContext(t, def, "child", contextData{Value: "<v>"})
		c.Check(err == nil, "default mode inheritance: unexpected error: %v", err)
		c.Check(out == `<p>&lt;v&gt;</p>|<a title="&lt;v&gt;">x</a>`, "default mode inheritance: got %q", out)

		// WithSafeWriter keeps working and wins over default escaping.
		reversed := func(w io.Writer, b []byte) { w.Write([]byte("[" + string(b) + "]")) }
		loader = loadTemplates(jet.NewInMemLoader(), map[string]string{
			"custom": `<p>{{.Value}}</p>`,
		})
		custom := jet.NewSet(loader, jet.WithSafeWriter(reversed))
		out, err = renderContext(t, custom, "custom", contextData{Value: "<A&B>"})
		c.Check(err == nil, "custom SafeWriter: unexpected error: %v", err)
		c.Check(out == "<p>[<A&B>]</p>", "custom SafeWriter: got %q", out)

		// WithSafeWriter(nil) disables escaping entirely in default mode.
		raw := jet.NewSet(loader, jet.WithSafeWriter(nil))
		out, err = renderContext(t, raw, "custom", contextData{Value: "<A&B>"})
		c.Check(err == nil, "nil SafeWriter: unexpected error: %v", err)
		c.Check(out == "<p><A&B></p>", "nil SafeWriter: got %q", out)

		// New mode rejects a custom SafeWriter rather than silently using
		// it as trusted structural output.
		conflict := jet.NewSet(loader, jet.WithSafeWriter(reversed), jet.WithContextualAutoescape())
		_, err = renderContext(t, conflict, "custom", contextData{Value: "<A&B>"})
		c.Check(err != nil, "contextual + custom SafeWriter should fail: %v", err)
		c.Check(err != nil && strings.Contains(err.Error(), "WithSafeWriter"), "contextual + custom SafeWriter error: %v", err)
		if err != nil {
			c.Check(!strings.Contains(err.Error(), "<A&B>"), "error must not embed raw render output: %v", err)
		}
		// WithSafeWriter(nil) combined with the new mode is also rejected: it
		// cannot be used as a confidence bypass.
		conflict = jet.NewSet(loader, jet.WithSafeWriter(nil), jet.WithContextualAutoescape())
		_, err = renderContext(t, conflict, "custom", contextData{Value: "<A&B>"})
		c.Check(err != nil, "contextual + nil SafeWriter should fail: %v", err)

		// Existing production entry points (Execute and Parse, with no new
		// option) behave exactly like the baseline.
		base := `{{extends "baseprobe"}}{{block value()}}{{.Value}}{{end}}`
		loader = loadTemplates(jet.NewInMemLoader(), map[string]string{
			"baseprobe":  `<h1>{{yield value()}}</h1>|<a title="{{yield value()}}" href="{{.URL}}">x</a>|{{include "partprobe"}}`,
			"partprobe":  `{{.Count}}`,
			"childprobe": base,
		})
		prodDefault := jet.NewSet(loader)
		out, err = renderContext(t, prodDefault, "childprobe", contextData{Value: "<A&B>", URL: "javascript:alert(7)", Count: 7})
		c.Check(err == nil, "production default: unexpected error: %v", err)
		c.Check(out == `<h1>&lt;A&amp;B&gt;</h1>|<a title="&lt;A&amp;B&gt;" href="javascript:alert(7)">x</a>|7`, "production default: got %q", out)

		parsed, err := prodDefault.Parse("parsedprobe", `<p>{{.Value}}</p>`)
		c.Check(err == nil, "Parse: unexpected parse error: %v", err)
		var buf bytes.Buffer
		err = parsed.Execute(&buf, nil, contextData{Value: "<p>"})
		c.Check(err == nil, "Parse execute: unexpected error: %v", err)
		c.Check(buf.String() == "<p>&lt;p&gt;</p>", "Parse execute: got %q", buf.String())

		// The baseline support program's expected output must still hold.
		baselineLoader := loadTemplates(jet.NewInMemLoader(), map[string]string{
			"b":  `<h1>{{block value()}}{{.Value}}{{end}}</h1>|<a title="{{yield value()}}" href="{{.URL}}">x</a>|{{include "bp"}}`,
			"bc": `{{extends "b"}}{{block value()}}{{.Value}}{{end}}`,
			"bp": `{{.Count}}`,
			"bq": `<a href="/search?q={{.Query}}">search</a>`,
		})
		baselineSet := jet.NewSet(baselineLoader)
		out, err = renderContext(t, baselineSet, "bc", contextData{Value: "<A&B>", URL: "javascript:alert(7)", Count: 7})
		c.Check(err == nil, "baseline probe: unexpected error: %v", err)
		c.Check(out == `<h1>&lt;A&amp;B&gt;</h1>|<a title="&lt;A&amp;B&gt;" href="javascript:alert(7)">x</a>|7`, "baseline probe: got %q", out)
		out, err = renderContext(t, baselineSet, "bq", contextData{Query: "a&b=c+d"})
		c.Check(err == nil, "baseline query probe: unexpected error: %v", err)
		c.Check(out == `<a href="/search?q=a&amp;b=c+d">search</a>`, "baseline query probe: got %q", out)

		// Concurrency: the same Set must be usable from many goroutines with
		// the same contextual autoescaping results, and Set-wide analysis
		// must not be corrupted by parallel execution.
		loader = loadTemplates(jet.NewInMemLoader(), map[string]string{
			"basec":  `<p>{{yield value()}}</p>|<a title="{{yield value()}}">t</a>|<a href="/search?q={{include "termc"}}">q</a>`,
			"childc": `{{extends "basec"}}{{block value()}}{{include "termc"}}{{end}}`,
			"termc":  `{{.Term}}`,
			"fullc":  `<a href="{{.URL}}">x</a>`,
		})
		conc := jet.NewSet(loader, jet.WithContextualAutoescape())
		var wg sync.WaitGroup
		failures := make(chan string, 64)
		var failureCount int32
		for i := 0; i < 16; i++ {
			wg.Add(1)
			go func(i int) {
				defer wg.Done()
				term := fmt.Sprintf("a&b=%d", i)
				out, err := renderContext(t, conc, "childc", contextData{Term: term})
				if err != nil {
					failures <- err.Error()
					return
				}
				want := `<p>` + template.HTMLEscapeString(term) + `</p>|<a title="` + template.HTMLEscapeString(term) + `">t</a>|<a href="/search?q=` + fmt.Sprintf("a%%26b%%3D%d", i) + `">q</a>`
				if out != want {
					failures <- fmt.Sprintf("goroutine %d output %q want %q", i, out, want)
				}
			}(i)
		}
		wg.Wait()
		close(failures)
		for e := range failures {
			failureCount++
			c.Check(false, "concurrency: %s", e)
		}
		c.Check(failureCount == 0, "concurrency: %d failures", failureCount)
	})
}
