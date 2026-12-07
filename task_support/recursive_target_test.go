package tasksupport

import (
	"bytes"
	"fmt"
	"strings"
	"sync"
	"testing"

	"github.com/tyler-sommer/stick"
	"github.com/tyler-sommer/stick/parse"
	"github.com/tyler-sommer/stick/task_support/taskcheck"
	"github.com/tyler-sommer/stick/twig"
)

// rtNode builds a frame-test navigation node. Every node carries a single
// tag so the alias call inside an inner ordinary for runs exactly once per
// retained node.
func rtNode(name string, show bool, children ...stick.Value) map[string]stick.Value {
	n := map[string]stick.Value{
		"name": name,
		"show": show,
		"tags": []stick.Value{"t"},
		"id":   name,
	}
	if len(children) > 0 {
		n["children"] = children
	}
	return n
}

// rtNav builds an HTML-rendering navigation node with a plain id (so the
// href attribute does not interfere with text-escaping assertions).
func rtNav(id, name string, show bool, children ...stick.Value) map[string]stick.Value {
	n := map[string]stick.Value{
		"id":   id,
		"name": name,
		"show": show,
	}
	if len(children) > 0 {
		n["children"] = children
	}
	return n
}

// rtVisibleCounter is the side-effectful `visible` test function: it counts
// every condition evaluation and records the candidate names in Iterate order.
type rtVisibleCounter struct {
	mu    sync.Mutex
	calls int
	order []string
}

func (c *rtVisibleCounter) fn() stick.Func {
	return func(_ stick.Context, args ...stick.Value) stick.Value {
		c.mu.Lock()
		defer c.mu.Unlock()
		c.calls++
		if len(args) > 0 {
			if m, ok := args[0].(map[string]stick.Value); ok {
				if name, ok := m["name"].(string); ok {
					c.order = append(c.order, name)
				}
				if show, ok := m["show"].(bool); ok {
					return show
				}
			}
		}
		return false
	}
}

func rtExecute(env *stick.Env, name string, ctx map[string]stick.Value) (string, error) {
	var buf bytes.Buffer
	err := env.Execute(name, &buf, ctx)
	return buf.String(), err
}

// TestRecursiveFilteredSequence covers the parser modifier, per-candidate
// filter evaluation with side effects/order, retained-sequence loop metadata
// (including original keys), the filtered-empty else, and preservation of the
// ordinary for / for-if behavior.
func TestRecursiveFilteredSequence(t *testing.T) {
	taskcheck.Run(t, func(c *taskcheck.C) {
		// --- Syntax: both recursive forms parse and record the modifier. ---
		treeIF, err := parse.Parse(`{% for key, node in nodes if visible(node) recursive %}{{ node.name }}{% endfor %}`)
		c.Check(err == nil, "recursive for-if should parse: %v", err)
		if err == nil {
			f := treeIF.Root().All()[0].(*parse.ForNode)
			c.Check(f.Recursive, "trailing recursive sets ForNode.Recursive")
			c.Check(f.Filter != nil, "recursive if condition is stored on ForNode.Filter")
			_, wrapped := f.Body.(*parse.IfNode)
			c.Check(!wrapped, "recursive if must be filtered by the executor, not wrapped as IfNode")
			c.Check(f.Key == "key" && f.Val == "node", "key/value names preserved: %q/%q", f.Key, f.Val)
		}

		treePlain, err := parse.Parse(`{% for node in nodes recursive %}{{ node.name }}{% endfor %}`)
		c.Check(err == nil, "plain recursive for should parse: %v", err)
		if err == nil {
			f := treePlain.Root().All()[0].(*parse.ForNode)
			c.Check(f.Recursive && f.Filter == nil, "recursive without if has Recursive=true and nil Filter")
		}

		treeOrd, err := parse.Parse(`{% for node in nodes if node.show %}{{ node.name }}{% endfor %}`)
		c.Check(err == nil, "ordinary for-if still parses: %v", err)
		if err == nil {
			f := treeOrd.Root().All()[0].(*parse.ForNode)
			c.Check(!f.Recursive, "ordinary for-if keeps Recursive=false")
			c.Check(f.Filter == nil, "ordinary for-if does not use ForNode.Filter")
			_, wrapped := f.Body.(*parse.IfNode)
			c.Check(wrapped, "ordinary for-if keeps the historical IfNode-wrapped body")
		}

		// --- Filtered sequence: counts, order, outer variable, keys, metadata. ---
		tplA := `{% for key, node in nodes if visible(node) and node.tier >= minTier recursive %}` +
			`{{ key }}:{{ node.name }}|{{ loop.index }}|{{ loop.index0 }}|{{ loop.length }}|` +
			`{{ loop.revindex }}|{{ loop.revindex0 }}|{{ loop.depth }}|{{ loop.depth0 }}` +
			`{% if loop.first %}F{% endif %}{% if loop.last %}L{% endif %};{% else %}ELSE;{% endfor %}`
		cntA := &rtVisibleCounter{}
		envA := stick.New(&stick.MemoryLoader{Templates: map[string]string{"a.twig": tplA}})
		envA.Functions["visible"] = cntA.fn()
		nodesA := []stick.Value{
			map[string]stick.Value{"name": "n0", "show": true, "tier": 1},
			map[string]stick.Value{"name": "n1", "show": false, "tier": 9},
			map[string]stick.Value{"name": "n2", "show": true, "tier": 2},
			map[string]stick.Value{"name": "n3", "show": true, "tier": 1},
			map[string]stick.Value{"name": "n4", "show": false, "tier": 9},
			map[string]stick.Value{"name": "n5", "show": true, "tier": 3},
		}
		outA, errA := rtExecute(envA, "a.twig", map[string]stick.Value{
			"nodes":   nodesA,
			"minTier": 2,
		})
		c.Check(errA == nil, "scenario A executes without error: %v", errA)
		wantA := `2:n2|1|0|2|2|1|1|0F;5:n5|2|1|2|1|0|1|0L;`
		c.Check(outA == wantA, "retained sequence metadata/keys/depth mismatch\nwant=%q\ngot =%q", wantA, outA)
		c.Check(cntA.calls == 6, "filter evaluated exactly once per raw candidate: calls=%d want=6", cntA.calls)
		c.Check(fmt.Sprintf("%v", cntA.order) == "[n0 n1 n2 n3 n4 n5]",
			"filter evaluations follow Iterate order and see every candidate: %v", cntA.order)

		// --- All filtered / nil / empty -> else runs exactly once. ---
		tplB := `{% for node in nodes if visible(node) recursive %}KEEP[{{ node.name }}]{% else %}EMPTY{% endfor %}`
		cntB := &rtVisibleCounter{}
		envB := stick.New(&stick.MemoryLoader{Templates: map[string]string{"b.twig": tplB}})
		envB.Functions["visible"] = cntB.fn()
		hidden := []stick.Value{
			map[string]stick.Value{"name": "h0", "show": false},
			map[string]stick.Value{"name": "h1", "show": false},
		}
		outB1, errB1 := rtExecute(envB, "b.twig", map[string]stick.Value{"nodes": hidden})
		c.Check(errB1 == nil, "all-hidden render: %v", errB1)
		c.Check(outB1 == "EMPTY", "all-filtered sequence executes else once: got=%q", outB1)
		c.Check(cntB.calls == 2, "all-hidden filter count is raw candidate count: calls=%d", cntB.calls)

		outB2, errB2 := rtExecute(envB, "b.twig", map[string]stick.Value{"nodes": nil})
		c.Check(errB2 == nil, "nil input render: %v", errB2)
		c.Check(outB2 == "EMPTY", "nil input executes else: got=%q", outB2)

		outB3, errB3 := rtExecute(envB, "b.twig", map[string]stick.Value{"nodes": []stick.Value{}})
		c.Check(errB3 == nil, "empty slice render: %v", errB3)
		c.Check(outB3 == "EMPTY", "empty collection executes else: got=%q", outB3)
		c.Check(cntB.calls == 2, "nil/empty inputs must not evaluate the filter: calls=%d want=2", cntB.calls)

		// --- Ordinary for-if keeps raw counts and raw emptiness semantics. ---
		tplC := `{% for node in nodes if node.show %}[{{ loop.index }}/{{ loop.length }}:{{ node.name }}]{% else %}empty{% endfor %}`
		envC := stick.New(&stick.MemoryLoader{Templates: map[string]string{
			"c.twig":  tplC,
			"c0.twig": `{% for x in [1,2,3] %}{{ x }}{% endfor %}`,
		}})
		raw := []stick.Value{
			map[string]stick.Value{"name": "hidden", "show": false},
			map[string]stick.Value{"name": "B", "show": true},
			map[string]stick.Value{"name": "C", "show": true},
		}
		outC, errC := rtExecute(envC, "c.twig", map[string]stick.Value{"nodes": raw})
		c.Check(errC == nil, "ordinary for-if render: %v", errC)
		c.Check(outC == "[2/3:B][3/3:C]", "ordinary for-if uses raw index/length: got=%q", outC)

		outC2, errC2 := rtExecute(envC, "c.twig", map[string]stick.Value{"nodes": raw[:1]})
		c.Check(errC2 == nil, "ordinary for-if all-hidden render: %v", errC2)
		c.Check(outC2 == "", "ordinary for-if with one raw candidate runs body-filter (no else): got=%q", outC2)

		outC0, errC0 := rtExecute(envC, "c0.twig", nil)
		c.Check(errC0 == nil, "ordinary for render: %v", errC0)
		c.Check(outC0 == "123", "plain ordinary for behavior unchanged: got=%q", outC0)
	})
}

// TestRecursiveLoopFrames covers depth/depth0, parent linkage to the
// initiating iteration, the callable loop value, saving an alias with
// {% set branch = loop %} and invoking it from an inner ordinary for,
// binding restoration after the call, per-call re-filtering, and pruning of
// hidden branches across at least four levels.
func TestRecursiveLoopFrames(t *testing.T) {
	taskcheck.Run(t, func(c *taskcheck.C) {
		tpl := `{% for outer in outerNodes %}OUT{{ loop.index }}/{{ loop.length }};` +
			`{% for node in nav if node.show recursive %}` +
			`N[d{{ loop.depth }}|d0{{ loop.depth0 }}|i{{ loop.index }}/{{ loop.length }}|pi{{ loop.parent.index }}|pd{{ loop.parent.depth }}|{{ node.name }}]` +
			`{% set branch = loop %}{% set mymark = node.name %}` +
			`{% for tag in node.tags %}{{ tag }}:CALL[{{ branch(node.children) }}]END;MK={{ mymark }};{% endfor %}` +
			`AFTER[{{ node.name }}|MK={{ mymark }}|d{{ loop.depth }}|i{{ loop.index }}|pd{{ loop.parent.depth }}]` +
			`{% else %}<EMPTY-REC>{% endfor %}{% endfor %}`

		env := stick.New(&stick.MemoryLoader{Templates: map[string]string{"frames.twig": tpl}})
		// Decoy global function with the same name as the alias: the scope
		// alias (the original recursive frame) must win.
		env.Functions["branch"] = func(_ stick.Context, _ ...stick.Value) stick.Value {
			return "GLOBAL_BRANCH_FN"
		}

		// Explicit tree: two root branches; the R1 chain reaches four levels
		// with hidden siblings/children pruned; R2 has its own filtered
		// empty sub-level so parent/depth must follow the owning iteration.
		r1a1x := rtNode("R1a1x", true)
		r1a2 := rtNode("R1a2", false, rtNode("HIDDEN-DEEP", true))
		r1a1 := rtNode("R1a1", true, r1a1x, r1a2)
		r1b := rtNode("R1b", false, rtNode("R1b1", true))
		r1a := rtNode("R1a", true, r1a1, r1b)
		r1 := rtNode("R1", true, r1a)
		r2z := rtNode("R2z", false)
		r2a := rtNode("R2a", true, r2z)
		r2b := rtNode("R2b", false)
		r2 := rtNode("R2", true, r2a, r2b)
		nav := []stick.Value{r1, r2}
		out, err := rtExecute(env, "frames.twig", map[string]stick.Value{
			"nav":        nav,
			"outerNodes": []stick.Value{map[string]stick.Value{"id": "O1"}},
		})
		c.Check(err == nil, "frames template executes: %v", err)
		t.Logf("RECURSIVE_FRAMES_OUTPUT=%q", out)

		// Outer ordinary loop metadata still surrounds the root recursive level.
		c.Check(strings.Contains(out, "OUT1/1;"), "root parent keeps outer ordinary loop meaning: %q", out)

		// Exactly the six retained nodes across four levels emit frame markers.
		c.Check(strings.Count(out, "N[d") == 6, "six retained frame markers across levels: count=%d out=%q", strings.Count(out, "N[d"), out)
		c.Check(strings.Count(out, "AFTER[") == 6, "six post-call restoration markers: count=%d", strings.Count(out, "AFTER["))
		c.Check(strings.Count(out, "CALL[") == 6, "alias call issued once per retained node from the inner ordinary for: count=%d", strings.Count(out, "CALL["))

		// Root level depth 1/0 with parent = outer ordinary loop (index 1,
		// which has no depth attribute -> the pd value renders empty).
		c.Check(strings.Contains(out, "N[d1|d00|i1/2|pi1|pd|R1]"), "root R1 frame: %q", out)
		c.Check(strings.Contains(out, "N[d1|d00|i2/2|pi1|pd|R2]"), "root R2 retained sequence index/length: %q", out)

		// Child frames: depth increments; parent points at the exact initiating
		// recursive iteration (R1 is root index 1; R2 is root index 2).
		c.Check(strings.Contains(out, "N[d2|d01|i1/1|pi1|pd1|R1a]"), "R1a child frame parent=R1(depth1,index1): %q", out)
		c.Check(strings.Contains(out, "N[d2|d01|i1/1|pi2|pd1|R2a]"), "R2a child frame parent=R2(depth1,index2), alias follows owning iteration: %q", out)
		c.Check(strings.Contains(out, "N[d3|d02|i1/1|pi1|pd2|R1a1]"), "third level R1a1: %q", out)
		c.Check(strings.Contains(out, "N[d4|d03|i1/1|pi1|pd3|R1a1x]"), "fourth level R1a1x (>=3 levels required): %q", out)

		// The alias call is what drives the recursion from inside the inner
		// ordinary for; the child fragment starts with the child frame marker.
		c.Check(strings.Contains(out, "t:CALL[N[d2|d01|i1/1|pi1|pd1|R1a]"), "branch() invoked from inner for renders the same recursive body: %q", out)
		c.Check(!strings.Contains(out, "GLOBAL_BRANCH_FN"), "scope alias must not fall through to a global same-name function: %q", out)

		// Filtered-empty sub-calls (R2a's only child R2z hidden; leaf
		// R1a1x has no children -> nil) render the recursive else marker.
		c.Check(strings.Count(out, "<EMPTY-REC>") >= 2, "sub-calls with empty/fully-filtered levels run else: count=%d", strings.Count(out, "<EMPTY-REC>"))

		// Hidden branches are pruned and their subtrees never render.
		for _, hidden := range []string{"R1b", "R1a2", "R2b", "R2z", "R1b1", "HIDDEN-DEEP"} {
			c.Check(!strings.Contains(out, hidden), "filtered/hidden node %q must not appear: %q", hidden, out)
		}

		// After each alias call returns, the caller's node, set variable and
		// recursive frame metadata are restored to the owning iteration.
		c.Check(strings.Contains(out, "AFTER[R1|MK=R1|d1|i1|pd]"), "R1 caller node/mymark/frame restored after child call: %q", out)
		c.Check(strings.Contains(out, "AFTER[R2|MK=R2|d1|i2|pd]"), "R2 caller frame index restored: %q", out)
		c.Check(strings.Contains(out, "AFTER[R1a|MK=R1a|d2|i1|pd1]"), "R1a caller restored with its own depth/parent: %q", out)
		c.Check(strings.Contains(out, "AFTER[R1a1|MK=R1a1|d3|i1|pd2]"), "R1a1 caller restored: %q", out)
		c.Check(strings.Contains(out, "AFTER[R1a1x|MK=R1a1x|d4|i1|pd3]"), "R1a1x caller restored at depth4: %q", out)
		c.Check(strings.Contains(out, "AFTER[R2a|MK=R2a|d2|i1|pd1]"), "R2a caller restored after empty child call: %q", out)

		// Depth-first ordering of the chain proves nested calls complete and
		// return in the right order.
		idxR1 := strings.Index(out, "N[d1|d00|i1/2|pi1|pd|R1]")
		idxR1a := strings.Index(out, "N[d2|d01|i1/1|pi1|pd1|R1a]")
		idxR1a1 := strings.Index(out, "N[d3|d02|i1/1|pi1|pd2|R1a1]")
		idxR1a1x := strings.Index(out, "N[d4|d03|i1/1|pi1|pd3|R1a1x]")
		c.Check(idxR1 >= 0 && idxR1 < idxR1a && idxR1a < idxR1a1 && idxR1a1 < idxR1a1x,
			"depth-first chain order R1<R1a<R1a1<R1a1x: indices %d,%d,%d,%d", idxR1, idxR1a, idxR1a1, idxR1a1x)
	})
}

// TestRecursiveRendering covers HTML auto-escaping with exactly-once
// escaping of user text while child template markup is rendered and inserted,
// error propagation and re-rendering after a sub-call failure, and independent
// concurrent Executes sharing one Env.
func TestRecursiveRendering(t *testing.T) {
	taskcheck.Run(t, func(c *taskcheck.C) {
		navTpl := `<nav>{% for node in nodes if visible(node) recursive %}` +
			`<a href="/{{ node.id }}">{{ node.name }}</a>` +
			`{% if node.children %}<ul>{{ loop(node.children) }}</ul>{% endif %}` +
			`{% else %}<span>empty nav</span>{% endfor %}</nav>`
		loader := &stick.MemoryLoader{Templates: map[string]string{
			"nav.html.twig":       navTpl,
			"plain-rec.html.twig": `{% for node in nodes recursive %}[{{ node.name }}{% if node.children %}>{{ loop(node.children) }}{% endif %}]{% endfor %}`,
			"bad-zero.html.twig":  `{% for n in nodes recursive %}{{ loop() }}{% endfor %}`,
			"bad-two.html.twig":   `{% for n in nodes recursive %}{{ loop(n.children, n) }}{% endfor %}`,
			"boom.html.twig":      `{% for node in nodes recursive %}{{ loop(node.children) }}{{ rt_boom_missing_fn() }}{% endfor %}`,
		}}
		env := stick.New(loader)
		c.Check(env.Register(twig.NewAutoEscapeExtension()) == nil, "autoescape extension registered")
		env.Functions["visible"] = func(_ stick.Context, args ...stick.Value) stick.Value {
			return args[0].(map[string]stick.Value)["show"].(bool)
		}

		nodes := []stick.Value{
			rtNav("home", `Home <b>&"'</b>`, true,
				rtNav("about", "About", true,
					rtNav("team", "Team <script>x</script>", true,
						rtNav("eng", "Eng & Co", true),
					),
					rtNav("secret", "Secret", false),
				),
				rtNav("hidden", "Hidden", false),
			),
			rtNav("products", "Products", true,
				rtNav("p1", "P1", true),
				rtNav("p2", `P2 <img src=x onerror=alert(1)>`, false),
			),
		}

		wantHTML := `<nav><a href="/home">Home &lt;b&gt;&amp;&quot;&#39;&lt;/b&gt;</a>` +
			`<ul><a href="/about">About</a>` +
			`<ul><a href="/team">Team &lt;script&gt;x&lt;/script&gt;</a>` +
			`<ul><a href="/eng">Eng &amp; Co</a></ul></ul></ul>` +
			`<a href="/products">Products</a><ul><a href="/p1">P1</a></ul></nav>`

		out, err := rtExecute(env, "nav.html.twig", map[string]stick.Value{"nodes": nodes})
		c.Check(err == nil, "HTML recursive render: %v", err)
		c.Check(out == wantHTML, "HTML output with single escaping and nested markup\nwant=%q\ngot =%q", wantHTML, out)

		// User text is escaped exactly once; no double-escaped entities and
		// no raw user-supplied HTML/script reaches the output.
		c.Check(strings.Count(out, "&amp;lt;") == 0, "no double-escaped '<' entities: %q", out)
		c.Check(strings.Count(out, "&amp;amp;") == 0, "no double-escaped '&' entities: %q", out)
		c.Check(!strings.Contains(out, "<script>"), "raw user <script> markup must be escaped: %q", out)
		c.Check(!strings.Contains(out, `onerror=alert`), "raw user event handler must be escaped: %q", out)
		c.Check(strings.Contains(out, `Home &lt;b&gt;&amp;&quot;&#39;&lt;/b&gt;`), "special chars escaped once: %q", out)
		c.Check(strings.Contains(out, `Team &lt;script&gt;x&lt;/script&gt;`), "script payload escaped once: %q", out)
		c.Check(strings.Contains(out, `Eng &amp; Co`), "ampersand escaped once: %q", out)

		// Child call results contribute real rendered template markup (the
		// nested lists/anchors), and filtered nodes stay absent.
		c.Check(strings.Count(out, "<ul>") == 4, "four retained parent levels render <ul>: count=%d", strings.Count(out, "<ul>"))
		c.Check(strings.Count(out, "<a ") == 6, "six retained nodes render anchors: count=%d", strings.Count(out, "<a "))
		for _, absent := range []string{"Secret", "Hidden", "P2"} {
			c.Check(!strings.Contains(out, absent), "filtered node %q absent from HTML output", absent)
		}
		posHome := strings.Index(out, `Home &lt;b&gt;`)
		posAbout := strings.Index(out, `>About</a>`)
		posTeam := strings.Index(out, `Team &lt;script&gt;`)
		posEng := strings.Index(out, `Eng &amp; Co`)
		posProducts := strings.Index(out, `>Products</a>`)
		posP1 := strings.Index(out, `>P1</a>`)
		c.Check(posHome >= 0 && posHome < posAbout && posAbout < posTeam && posTeam < posEng && posEng < posProducts && posProducts < posP1,
			"depth-first rendered order home<about<team<eng<products<p1: %d,%d,%d,%d,%d,%d",
			posHome, posAbout, posTeam, posEng, posProducts, posP1)

		// The no-`if` recursive form retains every candidate and drives the
		// same callable loop through direct loop(children) calls, three
		// levels deep, under the HTML autoescape extension.
		plainTree := []stick.Value{rtNav("a", "A", true,
			rtNav("b", "B", true, rtNav("c", "C", true)))}
		outPlain, errPlain := rtExecute(env, "plain-rec.html.twig", map[string]stick.Value{"nodes": plainTree})
		c.Check(errPlain == nil, "no-if recursive render: %v", errPlain)
		c.Check(outPlain == "[A>[B>[C]]]", "no-if recursive three-level direct loop call: got=%q", outPlain)

		// --- Sub-call / argument errors return through Execute errors. ---
		badCtx := map[string]stick.Value{"nodes": []stick.Value{rtNav("a", "A", true)}}
		_, errZero := rtExecute(env, "bad-zero.html.twig", badCtx)
		c.Check(errZero != nil && strings.Contains(errZero.Error(), "exactly one collection argument"),
			"loop() with zero args errors via Execute: %v", errZero)
		_, errTwo := rtExecute(env, "bad-two.html.twig", badCtx)
		c.Check(errTwo != nil && strings.Contains(errTwo.Error(), "got 2"),
			"loop(a,b) with two args errors via Execute: %v", errTwo)
		_, errBoom := rtExecute(env, "boom.html.twig", map[string]stick.Value{
			"nodes": []stick.Value{rtNav("a", "A", true, rtNav("b", "B", true))},
		})
		c.Check(errBoom != nil && strings.Contains(errBoom.Error(), "rt_boom_missing_fn"),
			"child/body evaluation error propagates through Execute: %v", errBoom)

		// --- Re-render the good template on the same Env after failures. ---
		outAgain, errAgain := rtExecute(env, "nav.html.twig", map[string]stick.Value{"nodes": nodes})
		c.Check(errAgain == nil, "re-render after errors succeeds: %v", errAgain)
		c.Check(outAgain == wantHTML, "re-render after sub-call errors produces identical output\nwant=%q\ngot =%q", wantHTML, outAgain)

		// --- Concurrent Execute on one Env with the shared data. ---
		const sharedG = 16
		var wg sync.WaitGroup
		type concResult struct {
			g   int
			out string
			err error
		}
		shared := make([]concResult, sharedG)
		wg.Add(sharedG)
		for g := 0; g < sharedG; g++ {
			go func(g int) {
				defer wg.Done()
				o, e := rtExecute(env, "nav.html.twig", map[string]stick.Value{"nodes": nodes})
				shared[g] = concResult{g: g, out: o, err: e}
			}(g)
		}
		wg.Wait()
		for _, r := range shared {
			c.Check(r.err == nil, "concurrent shared render g=%d: %v", r.g, r.err)
			c.Check(r.out == wantHTML, "concurrent shared render g=%d is independent and golden", r.g)
		}

		// --- Concurrent Execute with divergent per-goroutine data. ---
		const uniqueG = 8
		unique := make([]concResult, uniqueG)
		wg.Add(uniqueG)
		for g := 0; g < uniqueG; g++ {
			go func(g int) {
				defer wg.Done()
				mark := fmt.Sprintf("G%d<&>", g)
				tree := []stick.Value{
					map[string]stick.Value{
						"id":   fmt.Sprintf("r%d", g),
						"name": mark,
						"show": true,
						"children": []stick.Value{
							map[string]stick.Value{
								"id":   fmt.Sprintf("c%d", g),
								"name": mark + "-c",
								"show": true,
								"children": []stick.Value{
									map[string]stick.Value{"id": fmt.Sprintf("g%d", g), "name": mark + "-g", "show": true},
								},
							},
						},
					},
				}
				o, e := rtExecute(env, "nav.html.twig", map[string]stick.Value{"nodes": tree})
				unique[g] = concResult{g: g, out: o, err: e}
			}(g)
		}
		wg.Wait()
		for _, r := range unique {
			markEsc := fmt.Sprintf("G%d&lt;&amp;&gt;", r.g)
			markRaw := fmt.Sprintf("G%d<&>", r.g)
			c.Check(r.err == nil, "concurrent unique render g=%d: %v", r.g, r.err)
			c.Check(strings.Count(r.out, markEsc) == 3, "g=%d unique marker escaped at all three levels count=%d out=%q",
				r.g, strings.Count(r.out, markEsc), r.out)
			c.Check(!strings.Contains(r.out, markRaw), "g=%d raw special marker must not leak: %q", r.g, r.out)
			c.Check(!strings.Contains(r.out, fmt.Sprintf("G%d", r.g+1)), "g=%d output must not contain another goroutine marker", r.g)
		}
	})
}
