package amber

import (
	"bytes"
	"fmt"
	"html/template"
	"os"
	"path/filepath"
	"regexp"
	"strings"
	"sync"
	"testing"
)

// This file covers the runtime component extension: direct and mutual
// recursion with the depth limit, named content slots (fill/yield), caller
// lexical scope capture, argument list parsing, escaping contexts,
// compatibility with the existing mixin/include/extends pipeline and
// concurrent reuse of one compiled template.

var componentTagSpaceRegexp = regexp.MustCompile(`>\s+<`)

func compactComponentOutput(s string) string {
	return componentTagSpaceRegexp.ReplaceAllString(strings.TrimSpace(s), "><")
}

func newComponentCompiler(t *testing.T, src string, depth int) *Compiler {
	t.Helper()
	c := New()
	c.PrettyPrint = false
	if depth != 0 {
		c.MixinDepthLimit = depth
	}
	if err := c.ParseData([]byte(src), "component_target_test.amber"); err != nil {
		t.Fatalf("ParseData failed: %v", err)
	}
	return c
}

func compileComponent(t *testing.T, src string, depth int) *template.Template {
	t.Helper()
	c := newComponentCompiler(t, src, depth)
	tpl, err := c.Compile()
	if err != nil {
		t.Fatalf("Compile failed: %v", err)
	}
	return tpl
}

func executeComponent(t *testing.T, tpl *template.Template, data interface{}) string {
	t.Helper()
	var buf bytes.Buffer
	if err := tpl.Execute(&buf, data); err != nil {
		t.Fatalf("Execute failed: %v", err)
	}
	return buf.String()
}

func renderComponent(t *testing.T, src string, depth int, data interface{}) string {
	t.Helper()
	tpl := compileComponent(t, src, depth)
	return compactComponentOutput(executeComponent(t, tpl, data))
}

func compileComponentError(src string, depth int) error {
	c := New()
	c.PrettyPrint = false
	if depth != 0 {
		c.MixinDepthLimit = depth
	}
	if err := c.ParseData([]byte(src), "component_target_test.amber"); err != nil {
		return err
	}
	_, err := c.Compile()
	return err
}

func executeComponentError(t *testing.T, tpl *template.Template, data interface{}) error {
	t.Helper()
	var buf bytes.Buffer
	return tpl.Execute(&buf, data)
}

// --- per-yield evaluation counter (registered once into the global FuncMap) ---

var componentCounterMu sync.Mutex
var componentCounterValue int

func componentTestCounter() int {
	componentCounterMu.Lock()
	defer componentCounterMu.Unlock()
	componentCounterValue++
	return componentCounterValue
}

func resetComponentCounter() {
	componentCounterMu.Lock()
	componentCounterValue = 0
	componentCounterMu.Unlock()
}

func componentCounterSnapshot() int {
	componentCounterMu.Lock()
	defer componentCounterMu.Unlock()
	return componentCounterValue
}

func init() {
	FuncMap["__component_test_counter"] = componentTestCounter
}

func TestComponentRecursion(t *testing.T) {
	// The fixed consumer scenario: runtime self recursion with a runtime if
	// condition terminates and emits 3 spans in order.
	countdown := "mixin countdown($n)\n" +
		"  if $n > 0\n" +
		"    span #{$n}\n" +
		"    +countdown($n - 1)\n" +
		"+countdown(3)\n"

	if got := renderComponent(t, countdown, 0, nil); got != "<span>3</span><span>2</span><span>1</span>" {
		t.Fatalf("countdown output mismatch:\n got: %s\nwant: <span>3</span><span>2</span><span>1</span>", got)
	}

	// Direct recursion must not be expanded at compile time: compiling and
	// executing a deep-but-terminating recursion works with the default limit.
	deep := "mixin depth($n)\n" +
		"  span #{$n}\n" +
		"  if $n > 1\n" +
		"    +depth($n - 1)\n" +
		"+depth(64)\n"
	got := renderComponent(t, deep, 0, nil)
	if strings.Count(got, "<span>") != 64 {
		t.Fatalf("default depth should allow exactly 64 layers, got %d spans: %s", strings.Count(got, "<span>"), got)
	}
	if !strings.HasPrefix(got, "<span>64</span>") || !strings.HasSuffix(got, "<span>1</span>") {
		t.Fatalf("deep recursion order wrong: %s", got)
	}

	// Exactly N active layers are allowed.
	depth3 := "mixin depth($n)\n" +
		"  span #{$n}\n" +
		"  if $n > 1\n" +
		"    +depth($n - 1)\n" +
		"+depth(3)\n"
	if got := renderComponent(t, depth3, 3, nil); got != "<span>3</span><span>2</span><span>1</span>" {
		t.Fatalf("limit=3 should allow exactly 3 layers, got: %s", got)
	}

	// Attempting to enter layer N+1 fails with an execution error that carries
	// the component call chain.
	tpl := compileComponent(t, depth3, 2)
	err := executeComponentError(t, tpl, nil)
	if err == nil {
		t.Fatal("expected depth limit error for limit=2 with 3 nested calls")
	}
	msg := err.Error()
	if !strings.Contains(msg, "depth limit") {
		t.Fatalf("depth error should mention the limit: %v", err)
	}
	if !strings.Contains(msg, "depth -> depth -> depth") {
		t.Fatalf("depth error should contain the component call chain, got: %v", err)
	}

	// A limit of 1 permits sequential calls inside a loop: loop iterations are
	// not recursion depth because each activation leaves before the next one.
	loopCalls := "mixin tick($i)\n" +
		"  span #{$i}\n" +
		"  yield note($i)\n" +
		"each $i in Items\n" +
		"  +tick($i)\n"
	tpl = compileComponent(t, loopCalls, 1)
	out := executeComponent(t, tpl, map[string]interface{}{"Items": []int{1, 2, 3, 4, 5, 6, 7, 8, 9, 10}})
	if got := compactComponentOutput(out); got != "<span>1</span><span>2</span><span>3</span><span>4</span><span>5</span><span>6</span><span>7</span><span>8</span><span>9</span><span>10</span>" {
		t.Fatalf("loop calls at depth limit 1 mismatch: %s", got)
	}

	// Mutual recursion between two components terminates through runtime
	// conditions.
	mutual := "mixin even($n)\n" +
		"  if $n == 0\n" +
		"    span even-zero\n" +
		"  else\n" +
		"    span even-#{$n}\n" +
		"    +odd($n - 1)\n" +
		"mixin odd($n)\n" +
		"  span odd-#{$n}\n" +
		"  if $n > 0\n" +
		"    +even($n - 1)\n" +
		"+even(3)\n"
	if got := renderComponent(t, mutual, 0, nil); got !=
		"<span>even-3</span><span>odd-2</span><span>even-1</span><span>odd-0</span>" {
		t.Fatalf("mutual recursion mismatch: %s", got)
	}

	// Negative limits are rejected at compile time.
	if err := compileComponentError(countdown, -1); err == nil || !strings.Contains(err.Error(), "MixinDepthLimit") {
		t.Fatalf("negative MixinDepthLimit should be a compile error, got: %v", err)
	}

	// Concurrent executions of the over-limit template each get their own
	// depth bookkeeping and chain error.
	over := compileComponent(t, depth3, 2)
	var wg sync.WaitGroup
	errs := make(chan error, 16)
	for i := 0; i < 16; i++ {
		wg.Add(1)
		go func() {
			defer wg.Done()
			errs <- executeComponentError(t, over, nil)
		}()
	}
	wg.Wait()
	close(errs)
	for err := range errs {
		if err == nil || !strings.Contains(err.Error(), "depth -> depth -> depth") {
			t.Fatalf("concurrent depth execution must report the chain error, got: %v", err)
		}
	}
}

func TestComponentSlots(t *testing.T) {
	// Multiple named slots; each slot may be yielded several times with
	// different arguments; an unfilled slot yields nothing (its surrounding
	// markup is still rendered by the component).
	multi := "mixin card($title)\n" +
		"  header\n" +
		"    yield header($title)\n" +
		"  body\n" +
		"    yield content($title)\n" +
		"    yield content($title + \"!\")\n" +
		"  footer\n" +
		"    yield footer()\n" +
		"+card(\"Hi\")\n" +
		"  fill header($t)\n" +
		"    h1 #{$t}\n" +
		"  fill content($label)\n" +
		"    p #{$label}\n"
	want := "<header><h1>Hi</h1></header>" +
		"<body><p>Hi</p><p>Hi!</p></body>" +
		"<footer></footer>"
	if got := renderComponent(t, multi, 0, nil); got != want {
		t.Fatalf("multi-slot output mismatch:\n got: %s\nwant: %s", got, want)
	}

	// Slot arguments are bound per yield and reflect the current call value
	// inside a loop (no first-output caching).
	loopSlots := "mixin row($n)\n" +
		"  yield cell($n)\n" +
		"each $i in Items\n" +
		"  +row($i)\n" +
		"    fill cell($v)\n" +
		"      td #{$v}\n"
	if got := renderComponent(t, loopSlots, 0, map[string]interface{}{"Items": []int{1, 2, 3}}); got !=
		"<td>1</td><td>2</td><td>3</td>" {
		t.Fatalf("loop slot args mismatch: %s", got)
	}

	// Yield argument expressions are evaluated once per actual yield
	// execution, never at compile time and never cached.
	counterTpl := "mixin counter-box\n" +
		"  yield slot(__component_test_counter())\n" +
		"  yield slot(__component_test_counter())\n" +
		"+counter-box\n" +
		"  fill slot($v)\n" +
		"    span #{$v}\n"
	c := newComponentCompiler(t, counterTpl, 0)
	tpl, err := c.Compile()
	if err != nil {
		t.Fatalf("compile counter template: %v", err)
	}
	if got := componentCounterSnapshot(); got != 0 {
		t.Fatalf("counter function must not run at compile time, calls=%d", got)
	}
	resetComponentCounter()
	out1 := compactComponentOutput(executeComponent(t, tpl, nil))
	if out1 != "<span>1</span><span>2</span>" {
		t.Fatalf("first counter execution mismatch: %s", out1)
	}
	if got := componentCounterSnapshot(); got != 2 {
		t.Fatalf("each yield must evaluate its argument once, counter calls=%d", got)
	}
	out2 := compactComponentOutput(executeComponent(t, tpl, nil))
	if out2 != "<span>3</span><span>4</span>" {
		t.Fatalf("second counter execution must re-evaluate arguments, got: %s", out2)
	}

	// Argument lists handle commas inside strings and nested function calls
	// with parentheses at every level (both yield and mixin call lists).
	commaYield := "mixin box($s)\n" +
		"  yield content($s, printf(\"x,%d\", 2))\n" +
		"+box(\"hello, world\")\n" +
		"  fill content($a, $b)\n" +
		"    p #{$a} | #{$b}\n"
	if got := renderComponent(t, commaYield, 0, nil); got != "<p>hello, world | x,2</p>" {
		t.Fatalf("comma/nested yield args mismatch: %s", got)
	}

	commaCall := "mixin echo($x)\n" +
		"  yield content($x)\n" +
		"+echo(printf(\"v=%s,%d\", \"a,b\", 7))\n" +
		"  fill content($v)\n" +
		"    p #{$v}\n"
	if got := renderComponent(t, commaCall, 0, nil); got != "<p>v=a,b,7</p>" {
		t.Fatalf("comma/nested mixin call args mismatch: %s", got)
	}

	// Compile-time slot rule errors must carry Amber file position.
	errorCases := []struct {
		name string
		src  string
		want string
	}{
		{
			name: "duplicate fill",
			src: "mixin box\n" +
				"  yield content($x)\n" +
				"+box\n" +
				"  fill content($label)\n" +
				"    p #{$label}\n" +
				"  fill content($other)\n" +
				"    p #{$other}\n",
			want: "duplicate fill for slot \"content\"",
		},
		{
			name: "extra fill",
			src: "mixin box\n" +
				"  yield content($x)\n" +
				"+box\n" +
				"  fill footer($label)\n" +
				"    p #{$label}\n",
			want: "not declared by any yield in mixin \"box\"",
		},
		{
			name: "fill arity mismatch",
			src: "mixin box\n" +
				"  yield content($a, $b)\n" +
				"+box\n" +
				"  fill content($label)\n" +
				"    p #{$label}\n",
			want: "fill \"content\" declares 1 parameter(s) but yield \"content\"",
		},
		{
			name: "yield arity mismatch",
			src: "mixin box\n" +
				"  yield content($a)\n" +
				"  yield content($a, $b)\n" +
				"+box\n" +
				"  fill content($label)\n" +
				"    p #{$label}\n",
			want: "was first yielded with 1 argument(s), but this yield passes 2",
		},
		{
			name: "yield outside mixin",
			src:  "yield content($x)\n",
			want: "yield \"content\" is only allowed inside a mixin definition",
		},
		{
			name: "fill nested outside call block",
			src: "mixin box\n" +
				"  yield content($x)\n" +
				"+box\n" +
				"  div\n" +
				"    fill content($label)\n" +
				"      p #{$label}\n",
			want: "fill \"content\" must be placed directly inside the indented block of a mixin call",
		},
		{
			name: "unknown mixin call",
			src:  "+missing(1)\n",
			want: "unknown mixin \"missing\"",
		},
	}
	for _, tc := range errorCases {
		t.Run(tc.name, func(t *testing.T) {
			err := compileComponentError(tc.src, 0)
			if err == nil {
				t.Fatalf("expected compile error containing %q", tc.want)
			}
			msg := err.Error()
			if !strings.Contains(msg, tc.want) {
				t.Fatalf("error %q does not contain %q", msg, tc.want)
			}
			if !strings.Contains(msg, "Line:") {
				t.Fatalf("error should include Amber line location: %v", err)
			}
			if !strings.Contains(msg, "component_target_test.amber") {
				t.Fatalf("error should include Amber filename: %v", err)
			}
		})
	}
}

func TestComponentScope(t *testing.T) {
	// The fixed consumer scope contract: free variables in a fill come from
	// the caller lexical environment; the component's own same-named variable
	// must not leak into the slot.
	outerInner := "$prefix = \"outer\"\n" +
		"mixin frame($title)\n" +
		"  $prefix = \"inner\"\n" +
		"  section\n" +
		"    yield content($title)\n" +
		"+frame(\"B\")\n" +
		"  fill content($label)\n" +
		"    p #{$prefix + \":\" + $label}\n"
	if got := renderComponent(t, outerInner, 0, nil); got != "<section><p>outer:B</p></section>" {
		t.Fatalf("caller capture mismatch: %s", got)
	}

	// Loop call sites capture the per-iteration loop variable and the outer
	// variable independently; component internals stay isolated.
	loopScope := "$prefix = \"outer\"\n" +
		"mixin frame($title)\n" +
		"  $prefix = \"inner\"\n" +
		"  section\n" +
		"    yield content($title)\n" +
		"each $item in Items\n" +
		"  +frame($item)\n" +
		"    fill content($label)\n" +
		"      p #{$prefix + \":\" + $label + \":\" + $item}\n" +
		"p after-#{$prefix}\n"
	want := "<section><p>outer:a:a</p></section>" +
		"<section><p>outer:b:b</p></section>" +
		"<p>after-outer</p>"
	if got := renderComponent(t, loopScope, 0, map[string]interface{}{"Items": []string{"a", "b"}}); got != want {
		t.Fatalf("loop scope/isolation mismatch:\n got: %s\nwant: %s", got, want)
	}

	// Nested components with nested slots: a capture chain through a slot
	// body that calls another component and fills its slot.
	nested := "$prefix = \"root\"\n" +
		"mixin outer($title)\n" +
		"  section.outer\n" +
		"    yield outer-slot($title)\n" +
		"mixin inner($name)\n" +
		"  div.inner\n" +
		"    yield inner-slot($name)\n" +
		"+outer(\"O\")\n" +
		"  fill outer-slot($t)\n" +
		"    +inner($t)\n" +
		"      fill inner-slot($n)\n" +
		"        span #{$prefix + \":\" + $n}\n"
	wantNested := `<section class="outer"><div class="inner"><span>root:O</span></div></section>`
	if got := renderComponent(t, nested, 0, nil); got != wantNested {
		t.Fatalf("nested slot scope mismatch:\n got: %s\nwant: %s", got, wantNested)
	}

	// A slot formal parameter shadows a caller variable of the same name
	// inside the slot body.
	shadow := "$label = \"caller-var\"\n" +
		"mixin frame($title)\n" +
		"  yield content($title)\n" +
		"+frame(\"B\")\n" +
		"  fill content($label)\n" +
		"    p #{$label}\n"
	if got := renderComponent(t, shadow, 0, nil); got != "<p>B</p>" {
		t.Fatalf("same-name parameter shadowing mismatch: %s", got)
	}

	// One compiled template executed concurrently with distinct caller data
	// must not mix slot bindings or runtime state between executions.
	concurrent := "$prefix = \"outer\"\n" +
		"mixin frame($title)\n" +
		"  $prefix = \"inner\"\n" +
		"  section\n" +
		"    yield content($title)\n" +
		"+frame(Tag)\n" +
		"  fill content($label)\n" +
		"    p #{$prefix + \":\" + $label}\n"
	tpl := compileComponent(t, concurrent, 0)
	const goroutines = 32
	var wg sync.WaitGroup
	var mu sync.Mutex
	failures := 0
	for i := 0; i < goroutines; i++ {
		wg.Add(1)
		go func(i int) {
			defer wg.Done()
			data := map[string]interface{}{"Tag": i}
			var b bytes.Buffer
			if err := tpl.Execute(&b, data); err != nil {
				mu.Lock()
				t.Errorf("concurrent execution %d failed: %v", i, err)
				failures++
				mu.Unlock()
				return
			}
			got := compactComponentOutput(b.String())
			want := fmt.Sprintf("<section><p>outer:%d</p></section>", i)
			if got != want {
				mu.Lock()
				failures++
				t.Errorf("concurrent execution %d mismatch: got %q want %q", i, got, want)
				mu.Unlock()
			}
		}(i)
	}
	wg.Wait()
	if failures != 0 {
		t.Fatalf("%d concurrent scope executions failed", failures)
	}
}

func TestComponentCompatibility(t *testing.T) {
	// Ordinary mixins keep the legacy inline compilation and exact output.
	baseline := "mixin item($x)\n  p #{$x}\n+item(\"safe\")\n"
	if got := renderComponent(t, baseline, 0, nil); got != "<p>safe</p>" {
		t.Fatalf("ordinary mixin baseline mismatch: %s", got)
	}

	multiArg := "mixin a($a, $b, $c, $d)\n" +
		"  p #{$a} #{$b} #{$c} #{$d}\n" +
		"+a(\"a\", \"b\", \"c\", A)\n"
	if got := renderComponent(t, multiArg, 0, map[string]int{"A": 2}); got != "<p>a b c 2</p>" {
		t.Fatalf("multi-argument mixin mismatch: %s", got)
	}

	dashed := "mixin i-am-mixin($a)\n  p #{$a}\n+i-am-mixin(\"ok\")\n"
	if got := renderComponent(t, dashed, 0, nil); got != "<p>ok</p>" {
		t.Fatalf("dashed mixin name mismatch: %s", got)
	}

	// Repeated calls of one ordinary mixin with per-call arguments.
	repeated := "mixin link($href, $title)\n  a[href=$href] #{$title}\n" +
		"+link(\"/a\", \"A\")\n+link(\"/b\", \"B\")\n"
	if got := renderComponent(t, repeated, 0, nil); got != `<a href="/a">A</a><a href="/b">B</a>` {
		t.Fatalf("repeated mixin calls mismatch: %s", got)
	}

	// Existing compile-time arity/unknown errors keep their messages.
	for _, tc := range []struct {
		src  string
		want string
	}{
		{"mixin foo($a)\n  p #{$a}\n+bar(1)\n", `unknown mixin "bar"`},
		{"mixin foo($a)\n  p #{$a}\n+foo()\n", "not enough arguments in call to mixin \"foo\""},
		{"mixin foo($a)\n  p #{$a}\n+foo(\"a\", \"b\")\n", "too many arguments in call to mixin \"foo\""},
	} {
		if err := compileComponentError(tc.src, 0); err == nil || !strings.Contains(err.Error(), tc.want) {
			t.Fatalf("legacy mixin error regression for %q: %v", tc.want, err)
		}
	}

	// import / include style file inclusion still works.
	dir := t.TempDir()
	if err := writeFileForTest(filepath.Join(dir, "imported.amber"), "p imported-content\n"); err != nil {
		t.Fatal(err)
	}
	mainPath := filepath.Join(dir, "main.amber")
	if err := writeFileForTest(mainPath, "div\n  import imported\n"); err != nil {
		t.Fatal(err)
	}
	included, err := CompileFile(mainPath, Options{PrettyPrint: false})
	if err != nil {
		t.Fatalf("CompileFile with import failed: %v", err)
	}
	var buf bytes.Buffer
	if err := included.Execute(&buf, nil); err != nil {
		t.Fatalf("execute imported template: %v", err)
	}
	if got := compactComponentOutput(buf.String()); got != "<div><p>imported-content</p></div>" {
		t.Fatalf("import behavior mismatch: %s", got)
	}

	// extends inheritance from the shipped samples still compiles/renders.
	compiledDir, err := CompileDir("samples/", DefaultDirOptions, Options{PrettyPrint: false})
	if err != nil {
		t.Fatalf("CompileDir samples: %v", err)
	}
	child, ok := compiledDir["multilevel.inheritance.c"]
	if !ok || child == nil {
		t.Fatal("multilevel.inheritance.c template missing")
	}
	buf.Reset()
	if err := child.Execute(&buf, nil); err != nil {
		t.Fatalf("execute inheritance template: %v", err)
	}
	if got := strings.TrimSpace(buf.String()); got != "<p>This is C</p>" {
		t.Fatalf("extends compatibility mismatch: %s", got)
	}

	// Text, attribute, URL and script contexts inside both a component and
	// its slot keep html/template contextual escaping; no template.HTML path
	// is used by the component machinery.
	contexts := "mixin page($p, $u)\n" +
		"  div\n" +
		"    p.comp #{$p}\n" +
		"    input[value=$p]\n" +
		"    a[href=$u] comp-link\n" +
		"    script\n" +
		"      var note = \"#{$p}\";\n" +
		"    yield body($p, $u)\n" +
		"+page(\"<b>x</b>\\\"'><script>alert(1)</script>\", \"javascript:alert(1)\")\n" +
		"  fill body($sp, $su)\n" +
		"    p.slot #{$sp}\n" +
		"    input[value=$sp]\n" +
		"    a[href=$su] slot-link\n" +
		"    script\n" +
		"      var s = \"#{$sp}\";\n"
	tpl := compileComponent(t, contexts, 0)
	raw := executeComponent(t, tpl, nil)
	for _, fragment := range []string{
		`&lt;b&gt;x&lt;/b&gt;`,
		`&lt;script&gt;alert(1)&lt;/script&gt;`,
		`value="&lt;b&gt;x&lt;/b&gt;`,
		`href="#ZgotmplZ"`,
	} {
		if !strings.Contains(raw, fragment) {
			t.Fatalf("expected escaped fragment %q in output:\n%s", fragment, raw)
		}
	}
	// In script context html/template applies JavaScript escaping, emitting
	// backslash-u escapes for the angle brackets (the "u003c" marker is the
	// escaped form of "<" inside the script block).
	if !strings.Contains(raw, "u003cscript") {
		t.Fatalf("expected JS-escaped script payload in output:\n%s", raw)
	}
	if strings.Contains(raw, "<script>alert(1)</script>") {
		t.Fatalf("raw payload script tag leaked into output:\n%s", raw)
	}
	if strings.Contains(raw, `href="javascript:alert(1)"`) {
		t.Fatalf("unsafe javascript URL was not filtered:\n%s", raw)
	}

	// The same context-rich compiled template is reused concurrently and
	// every execution produces identical, correctly escaped output.
	const concurrentContexts = 16
	var wg2 sync.WaitGroup
	outputs := make(chan string, concurrentContexts)
	for i := 0; i < concurrentContexts; i++ {
		wg2.Add(1)
		go func() {
			defer wg2.Done()
			var b bytes.Buffer
			if err := tpl.Execute(&b, nil); err != nil {
				t.Errorf("concurrent context execute: %v", err)
				return
			}
			outputs <- b.String()
		}()
	}
	wg2.Wait()
	close(outputs)
	wantRaw := raw
	for out := range outputs {
		if out != wantRaw {
			t.Fatal("concurrent reuse of component template produced divergent output")
		}
	}
}

func writeFileForTest(path, content string) error {
	return os.WriteFile(path, []byte(content), 0o644)
}
