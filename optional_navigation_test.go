package amber_test

import (
	"bytes"
	"errors"
	"fmt"
	"html/template"
	"os"
	"path/filepath"
	"strings"
	"sync"
	"testing"

	"github.com/eknkc/amber"
)

// ---------------------------------------------------------------------------
// Test fixtures (external test package; only the public amber API is used)
// ---------------------------------------------------------------------------

type optOwner struct {
	Name  string
	URL   string
	Count int
}

type optProfile struct {
	Title  string
	Bio    string
	URL    string
	Name   string
	Owner  *optOwner
	Tags   map[string]string
	Names  []string
	Count  int
	Active bool
	Hidden string
	secret string // unexported field must never be readable via ?.
}

type optRow struct {
	Title string
	Items []string
}

var optBizErr = errors.New("nav business failure")

// optRecorder records evaluation order and call counts for index/method
// expressions. Its methods are bound on the pointer, matching real receivers.
type optRecorder struct {
	mu         sync.Mutex
	Events     []string
	NextCalls  int
	ArgCalls   int
	LabelCalls int
	NextReturn int
	Fail       bool
}

func (r *optRecorder) Next() int {
	r.mu.Lock()
	defer r.mu.Unlock()
	r.NextCalls++
	r.Events = append(r.Events, "Next")
	v := r.NextReturn
	r.NextReturn++
	return v
}

func (r *optRecorder) Arg() int {
	r.mu.Lock()
	defer r.mu.Unlock()
	r.ArgCalls++
	r.Events = append(r.Events, "Arg")
	return 42
}

func (r *optRecorder) Label(v int) (string, error) {
	r.mu.Lock()
	defer r.mu.Unlock()
	r.LabelCalls++
	r.Events = append(r.Events, "Label")
	if r.Fail {
		return "", optBizErr
	}
	return fmt.Sprintf("label(%d)", v), nil
}

type optLegacyPresenter struct{ Calls int }

func (p *optLegacyPresenter) Label(v string) string {
	p.Calls++
	return "label:" + v
}

func optCompileNav(t *testing.T, src string) *template.Template {
	t.Helper()
	tpl, err := amber.Compile(src, amber.Options{PrettyPrint: false})
	if err != nil {
		t.Fatalf("Compile failed for %q: %v", src, err)
	}
	return tpl
}

func optExecuteNav(t *testing.T, tpl *template.Template, data any) string {
	t.Helper()
	var buf bytes.Buffer
	if err := tpl.Execute(&buf, data); err != nil {
		t.Fatalf("Execute failed: %v", err)
	}
	return buf.String()
}

func optExecuteNavExpectError(t *testing.T, tpl *template.Template, data any) error {
	t.Helper()
	var buf bytes.Buffer
	err := tpl.Execute(&buf, data)
	if err == nil {
		t.Fatalf("expected Execute error, got output %q", buf.String())
	}
	return err
}

func optNavContains(t *testing.T, got, want string) {
	t.Helper()
	if !strings.Contains(got, want) {
		t.Fatalf("output %q does not contain %q", got, want)
	}
}

// ---------------------------------------------------------------------------
// Propagation boundaries: nil receivers vs. nil field values vs. parentheses
// ---------------------------------------------------------------------------

func TestOptionalNavNilProfilePropagation(t *testing.T) {
	src := `p #{Profile?.Owner.Name}`

	// nil interface: the optional ?.Owner step skips the whole chain suffix,
	// including the plain .Name, and renders empty.
	tpl := optCompileNav(t, src)
	out := optExecuteNav(t, tpl, map[string]any{"Profile": nil})
	if strings.TrimSpace(out) != "<p></p>" {
		t.Fatalf("nil interface Profile: got %q", out)
	}

	// interface wrapping a typed nil pointer is the same missing state.
	out = optExecuteNav(t, tpl, map[string]any{"Profile": (*optProfile)(nil)})
	if strings.TrimSpace(out) != "<p></p>" {
		t.Fatalf("typed nil *Profile: got %q", out)
	}
}

func TestOptionalNavNilFieldIsStrict(t *testing.T) {
	// Profile exists, but its Owner field is exactly nil. ?.Owner succeeds and
	// yields the nil pointer; the following plain .Name must be a real error.
	src := `p #{Profile?.Owner.Name}`
	tpl := optCompileNav(t, src)
	err := optExecuteNavExpectError(t, tpl, map[string]any{
		"Profile": &optProfile{Owner: nil},
	})
	if !strings.Contains(err.Error(), "nil pointer") {
		t.Fatalf("expected nil pointer evaluation error, got %v", err)
	}

	// Writing the optional step on Owner itself skips instead.
	tplOpt := optCompileNav(t, `p #{Profile?.Owner?.Name}`)
	out := optExecuteNav(t, tplOpt, map[string]any{
		"Profile": &optProfile{Owner: nil},
	})
	if strings.TrimSpace(out) != "<p></p>" {
		t.Fatalf("Profile?.Owner?.Name with nil Owner: got %q", out)
	}

	// A present owner renders the name.
	out = optExecuteNav(t, tplOpt, map[string]any{
		"Profile": &optProfile{Owner: &optOwner{Name: "Ada"}},
	})
	if strings.TrimSpace(out) != "<p>Ada</p>" {
		t.Fatalf("present owner: got %q", out)
	}
}

func TestOptionalNavParenthesesEndPropagation(t *testing.T) {
	// The parenthesized chain is a regular sub-expression: when the inner
	// optional chain skips it yields nil, and the outer plain .Name is strict.
	tpl := optCompileNav(t, `p #{(Profile?.Owner).Name}`)
	err := optExecuteNavExpectError(t, tpl, map[string]any{"Profile": nil})
	if err == nil {
		t.Fatal("expected error from (Profile?.Owner).Name with nil Profile")
	}

	err = optExecuteNavExpectError(t, tpl, map[string]any{
		"Profile": &optProfile{Owner: nil},
	})
	if !strings.Contains(err.Error(), "nil") {
		t.Fatalf("expected nil receiver error across parenthesis boundary, got %v", err)
	}

	// With a fully present chain the parenthesized form still works.
	out := optExecuteNav(t, tpl, map[string]any{
		"Profile": &optProfile{Owner: &optOwner{Name: "Grace"}},
	})
	if strings.TrimSpace(out) != "<p>Grace</p>" {
		t.Fatalf("parenthesized present chain: got %q", out)
	}
}

func TestOptionalNavNilMapsAndSlices(t *testing.T) {
	tplMember := optCompileNav(t, `p #{M?.Key}`)
	out := optExecuteNav(t, tplMember, map[string]any{"M": map[string]string(nil)})
	if strings.TrimSpace(out) != "<p></p>" {
		t.Fatalf("nil map member: %q", out)
	}

	tplIndex := optCompileNav(t, `p #{S?[0]}`)
	out = optExecuteNav(t, tplIndex, map[string]any{"S": []string(nil)})
	if strings.TrimSpace(out) != "<p></p>" {
		t.Fatalf("nil slice index: %q", out)
	}

	out = optExecuteNav(t, tplIndex, map[string]any{"S": []string{}})
	if strings.TrimSpace(out) != "<p></p>" {
		t.Fatalf("empty slice index: %q", out)
	}

	// nil interface receiver for an optional index.
	out = optExecuteNav(t, tplIndex, map[string]any{"S": nil})
	if strings.TrimSpace(out) != "<p></p>" {
		t.Fatalf("nil interface index: %q", out)
	}
}

// ---------------------------------------------------------------------------
// Missing keys / out of bounds / preserved zero values
// ---------------------------------------------------------------------------

func TestOptionalNavMissingKeyAndBounds(t *testing.T) {
	tpl := optCompileNav(t, `p A=[#{M?["present"]}] B=[#{M?["missing"]}] C=[#{S?[0]}] D=[#{S?[2]}] E=[#{A?[1]}] F=[#{A?[9]}] G=[#{N?["k"]}]`)
	data := map[string]any{
		"M": map[string]string{"present": "ok"},
		"S": []string{"zero", "one"},
		"A": [2]string{"x", "y"},
		"N": map[string]string{"k": "v"},
	}
	out := optExecuteNav(t, tpl, data)
	want := "<p>A=[ok] B=[] C=[zero] D=[] E=[y] F=[] G=[v]</p>"
	if strings.TrimSpace(out) != want {
		t.Fatalf("got %q want %q", out, want)
	}
}

func TestOptionalNavZeroValuesPreserved(t *testing.T) {
	// Fetched 0, false and "" are real values, not missing state.
	tpl := optCompileNav(t, `p N=[#{Profile?.Count}] B=[#{Profile?.Active}] E=[#{Profile?.Name}]`)
	out := optExecuteNav(t, tpl, map[string]any{
		"Profile": &optProfile{Count: 0, Active: false, Name: ""},
	})
	want := "<p>N=[0] B=[false] E=[]</p>"
	if strings.TrimSpace(out) != want {
		t.Fatalf("zero values: got %q want %q", out, want)
	}

	// String map values that are "0"/"false"/"" likewise pass through.
	tplMap := optCompileNav(t, `p [#{M?.Zero}][#{M?.False}][#{M?.Empty}]`)
	out = optExecuteNav(t, tplMap, map[string]any{
		"M": map[string]string{"Zero": "0", "False": "false", "Empty": ""},
	})
	want = "<p>[0][false][]</p>"
	if strings.TrimSpace(out) != want {
		t.Fatalf("map zero values: got %q want %q", out, want)
	}
}

func TestOptionalNavNestedIndex(t *testing.T) {
	tpl := optCompileNav(t, `p #{D?["outer"]?["inner"]?[1]}`)
	data := map[string]any{
		"D": map[string]any{
			"outer": map[string][]int{"inner": {7, 8, 9}},
		},
	}
	out := optExecuteNav(t, tpl, data)
	if strings.TrimSpace(out) != "<p>8</p>" {
		t.Fatalf("nested index: got %q", out)
	}

	// A missing inner hop skips the rest.
	dataMissing := map[string]any{
		"D": map[string]any{
			"outer": map[string][]int{"other": {1}},
		},
	}
	out = optExecuteNav(t, tpl, dataMissing)
	if strings.TrimSpace(out) != "<p></p>" {
		t.Fatalf("nested missing hop: got %q", out)
	}
}

// ---------------------------------------------------------------------------
// Strict access and type errors must still surface
// ---------------------------------------------------------------------------

func TestOptionalNavTypeErrors(t *testing.T) {
	cases := []struct {
		name string
		src  string
		data any
		want string
	}{
		{
			name: "struct missing field",
			src:  `p #{Profile?.NoSuchField}`,
			data: map[string]any{"Profile": &optProfile{}},
			want: "has no field",
		},
		{
			name: "unexported field",
			src:  `p #{Profile?.secret}`,
			data: map[string]any{"Profile": &optProfile{}},
			want: "unexported",
		},
		{
			name: "member on int",
			src:  `p #{N?.Name}`,
			data: map[string]any{"N": 42},
			want: "not supported",
		},
		{
			name: "string key into slice no conversion",
			src:  `p #{S?["0"]}`,
			data: map[string]any{"S": []string{"a"}},
			want: "integer key",
		},
		{
			name: "integer key into string map",
			src:  `p #{M?[1]}`,
			data: map[string]any{"M": map[string]string{"1": "x"}},
			want: "string key",
		},
		{
			name: "index on int",
			src:  `p #{N?[0]}`,
			data: map[string]any{"N": 42},
			want: "not supported",
		},
		{
			name: "plain index out of range in chain suffix",
			src:  `p #{Rows?[0].Items[2]}`,
			data: map[string]any{"Rows": []optRow{{Title: "r", Items: []string{"a", "b"}}}},
			want: "out of range",
		},
		{
			name: "plain index missing map key in chain suffix",
			src:  `p #{M?["present"]["missing"]}`,
			data: map[string]any{"M": map[string]map[string]string{"present": {"k": "v"}}},
			want: "map key",
		},
		{
			name: "plain index on nil slice field",
			src:  `p #{Rows?[0].Items[0]}`,
			data: map[string]any{"Rows": []optRow{{Title: "r", Items: nil}}},
			want: "nil",
		},
		{
			name: "plain member on nil owner after optional fetch",
			src:  `p #{Profile?.Owner.Name}`,
			data: map[string]any{"Profile": &optProfile{Owner: nil}},
			want: "nil pointer",
		},
	}

	for _, tc := range cases {
		t.Run(tc.name, func(t *testing.T) {
			tpl := optCompileNav(t, tc.src)
			err := optExecuteNavExpectError(t, tpl, tc.data)
			if !strings.Contains(err.Error(), tc.want) {
				t.Fatalf("error %q does not contain %q", err.Error(), tc.want)
			}
		})
	}
}

func TestOptionalNavStrictIndexWorksWhenValid(t *testing.T) {
	tpl := optCompileNav(t, `p #{Rows?[0].Items[1]}`)
	out := optExecuteNav(t, tpl, map[string]any{
		"Rows": []optRow{{Title: "r", Items: []string{"a", "b"}}},
	})
	if strings.TrimSpace(out) != "<p>b</p>" {
		t.Fatalf("strict suffix index: got %q", out)
	}
}

// Plain Go-style bracket indexing outside an optional chain keeps strict
// semantics (and now compiles through the shared strict index runtime).
func TestOptionalNavPlainBracketIndexExpression(t *testing.T) {
	tpl := optCompileNav(t, `p #{Names[1]} #{M["k"]}`)
	out := optExecuteNav(t, tpl, map[string]any{
		"Names": []string{"zero", "<one>"},
		"M":     map[string]string{"k": "map-value"},
	})
	want := "<p>&lt;one&gt; map-value</p>"
	if strings.TrimSpace(out) != want {
		t.Fatalf("plain bracket index: got %q want %q", out, want)
	}

	for _, src := range []string{`p #{Names[9]}`, `p #{M["missing"]}`, `p #{Nil[0]}`} {
		tplErr := optCompileNav(t, src)
		data := map[string]any{
			"Names": []string{"a"},
			"M":     map[string]string{"k": "v"},
			"Nil":   []string(nil),
		}
		if err := optExecuteNavExpectError(t, tplErr, data); err == nil {
			t.Fatalf("expected strict index error for %q", src)
		}
	}

	// Bracket access on a parenthesized chain result crosses the boundary and
	// stays strict when the chain skipped.
	parenIdx := optCompileNav(t, `p #{(Profile?.Names)[0]}`)
	err := optExecuteNavExpectError(t, parenIdx, map[string]any{"Profile": nil})
	if err == nil {
		t.Fatal("expected error for (Profile?.Names)[0] with nil Profile")
	}
}

// ---------------------------------------------------------------------------
// Evaluation once, left-to-right order and skipped arguments
// ---------------------------------------------------------------------------

func TestOptionalNavIndexEvaluationOnceAndLazy(t *testing.T) {
	// rows is nil: the index expression Counter.Next() must not run at all.
	rec := &optRecorder{}
	tpl := optCompileNav(t, `a[title=Rows?[Counter.Next()].Title]`)
	out := optExecuteNav(t, tpl, map[string]any{"Rows": nil, "Counter": rec})
	if rec.NextCalls != 0 {
		t.Fatalf("Next called %d times with nil rows, want 0", rec.NextCalls)
	}
	if !strings.Contains(out, `title=""`) {
		t.Fatalf("nil rows output %q", out)
	}

	// rows non-empty but Next yields an out-of-range index: Next runs exactly
	// once, the optional index becomes missing and the plain .Title is skipped.
	rec = &optRecorder{NextReturn: 5}
	out = optExecuteNav(t, tpl, map[string]any{
		"Rows":    []optRow{{Title: "Zero"}, {Title: "One"}},
		"Counter": rec,
	})
	if rec.NextCalls != 1 {
		t.Fatalf("Next called %d times, want 1", rec.NextCalls)
	}
	if !strings.Contains(out, `title=""`) {
		t.Fatalf("out-of-range output %q", out)
	}

	// In-range: Next once and the title is read through the strict suffix.
	rec = &optRecorder{NextReturn: 1}
	out = optExecuteNav(t, tpl, map[string]any{
		"Rows":    []optRow{{Title: "Zero"}, {Title: "One"}},
		"Counter": rec,
	})
	if rec.NextCalls != 1 {
		t.Fatalf("Next called %d times, want 1", rec.NextCalls)
	}
	if !strings.Contains(out, `title="One"`) {
		t.Fatalf("in-range output %q", out)
	}
}

func TestOptionalNavCallArgumentOrderAndLaziness(t *testing.T) {
	// Presenter nil: neither Arg nor Label may be evaluated.
	rec := &optRecorder{}
	tpl := optCompileNav(t, `p #{Presenter?.Label(Counter.Arg())}`)
	out := optExecuteNav(t, tpl, map[string]any{"Presenter": nil, "Counter": rec})
	if rec.ArgCalls != 0 || rec.LabelCalls != 0 {
		t.Fatalf("nil presenter calls arg=%d label=%d, want 0/0", rec.ArgCalls, rec.LabelCalls)
	}
	if strings.TrimSpace(out) != "<p></p>" {
		t.Fatalf("nil presenter output %q", out)
	}

	// Receiver present: arguments and receiver call execute in source order,
	// each exactly once. The same recorder stands in for both objects so the
	// shared event log proves ordering.
	rec = &optRecorder{}
	out = optExecuteNav(t, tpl, map[string]any{"Presenter": rec, "Counter": rec})
	if rec.ArgCalls != 1 || rec.LabelCalls != 1 {
		t.Fatalf("calls arg=%d label=%d, want 1/1", rec.ArgCalls, rec.LabelCalls)
	}
	wantEvents := []string{"Arg", "Label"}
	if strings.Join(rec.Events, ",") != strings.Join(wantEvents, ",") {
		t.Fatalf("event order %v, want %v", rec.Events, wantEvents)
	}
	if strings.TrimSpace(out) != "<p>label(42)</p>" {
		t.Fatalf("call output %q", out)
	}
}

func TestOptionalNavFailingMethodUnwraps(t *testing.T) {
	rec := &optRecorder{Fail: true}
	tpl := optCompileNav(t, `p #{Presenter?.Label(1)}`)
	err := optExecuteNavExpectError(t, tpl, map[string]any{"Presenter": rec})
	if !errors.Is(err, optBizErr) {
		t.Fatalf("errors.Is(%v, optBizErr) = false", err)
	}
	if rec.LabelCalls != 1 {
		t.Fatalf("Label called %d times, want 1", rec.LabelCalls)
	}
}

// ---------------------------------------------------------------------------
// Repeat and concurrent execution of one compiled template
// ---------------------------------------------------------------------------

func TestOptionalNavRepeatExecute(t *testing.T) {
	tpl := optCompileNav(t, `p #{Profile?.Owner?.Name} | #{Presenter?.Label(Counter.Arg())}`)

	rec := &optRecorder{}
	data := map[string]any{
		"Profile":   &optProfile{Owner: &optOwner{Name: "Ada"}},
		"Presenter": rec,
		"Counter":   rec,
	}

	out1 := optExecuteNav(t, tpl, data)
	out2 := optExecuteNav(t, tpl, data)
	if out1 != out2 {
		t.Fatalf("repeat output differs:\nfirst=%q\nsecond=%q", out1, out2)
	}
	if !strings.Contains(out1, "Ada") || !strings.Contains(out1, "label(42)") {
		t.Fatalf("unexpected repeat output %q", out1)
	}
	if rec.ArgCalls != 2 || rec.LabelCalls != 2 {
		t.Fatalf("cumulative calls arg=%d label=%d, want 2/2", rec.ArgCalls, rec.LabelCalls)
	}

	// Same compiled template with missing data renders empty and makes no calls.
	out3 := optExecuteNav(t, tpl, map[string]any{"Profile": nil, "Presenter": nil, "Counter": rec})
	if !strings.Contains(out3, " | ") {
		t.Fatalf("missing-data output %q", out3)
	}
	if rec.ArgCalls != 2 || rec.LabelCalls != 2 {
		t.Fatalf("skipped render incremented calls: arg=%d label=%d", rec.ArgCalls, rec.LabelCalls)
	}
}

func TestOptionalNavConcurrentExecute(t *testing.T) {
	tpl := optCompileNav(t, `
html
  body
    h1 #{Profile?.Name}
    p #{Profile?.Owner?.Name}
    a[title=Rows?[Counter.Next()].Title] #{Presenter?.Label(Counter.Arg())}
    each $n in Profile?.Names
      span #{$n}
`)

	const n = 32
	var wg sync.WaitGroup
	errs := make(chan error, n)
	wg.Add(n)
	for i := 0; i < n; i++ {
		go func(i int) {
			defer wg.Done()
			rec := &optRecorder{NextReturn: i % 2}
			rows := []optRow{{Title: "zero"}, {Title: "one"}}
			data := map[string]any{
				"Profile": &optProfile{
					Name:  fmt.Sprintf("P%d", i),
					Owner: &optOwner{Name: fmt.Sprintf("O%d", i)},
					Names: []string{fmt.Sprintf("n%d-a", i), fmt.Sprintf("n%d-b", i)},
				},
				"Rows":      rows,
				"Counter":   rec,
				"Presenter": rec,
			}
			var buf bytes.Buffer
			if err := tpl.Execute(&buf, data); err != nil {
				errs <- err
				return
			}
			out := buf.String()
			for _, want := range []string{
				fmt.Sprintf("P%d", i), fmt.Sprintf("O%d", i),
				fmt.Sprintf(`title="%s"`, rows[i%2].Title),
				"label(42)", fmt.Sprintf("n%d-a", i), fmt.Sprintf("n%d-b", i),
			} {
				if !strings.Contains(out, want) {
					errs <- fmt.Errorf("goroutine %d output %q missing %q", i, out, want)
					return
				}
			}
			if rec.NextCalls != 1 || rec.ArgCalls != 1 || rec.LabelCalls != 1 {
				errs <- fmt.Errorf("goroutine %d calls next=%d arg=%d label=%d", i, rec.NextCalls, rec.ArgCalls, rec.LabelCalls)
			}
		}(i)
	}
	wg.Wait()
	close(errs)
	for err := range errs {
		if err != nil {
			t.Fatal(err)
		}
	}
}

// ---------------------------------------------------------------------------
// if / each / assignment / mixin argument entry points
// ---------------------------------------------------------------------------

func TestOptionalNavControlFlowEntries(t *testing.T) {
	// if: present true -> positive; missing/false/zero -> negative.
	ifTpl := optCompileNav(t, "if Profile?.Active\n  p yes\nelse\n  p no\n")
	if out := optExecuteNav(t, ifTpl, map[string]any{"Profile": &optProfile{Active: true}}); !strings.Contains(out, "<p>yes</p>") {
		t.Fatalf("if true: %q", out)
	}
	if out := optExecuteNav(t, ifTpl, map[string]any{"Profile": nil}); !strings.Contains(out, "<p>no</p>") {
		t.Fatalf("if nil: %q", out)
	}
	if out := optExecuteNav(t, ifTpl, map[string]any{"Profile": &optProfile{Active: false}}); !strings.Contains(out, "<p>no</p>") {
		t.Fatalf("if false: %q", out)
	}

	zeroTpl := optCompileNav(t, "if Profile?.Count\n  p counted\nelse\n  p zero\n")
	if out := optExecuteNav(t, zeroTpl, map[string]any{"Profile": &optProfile{Count: 0}}); !strings.Contains(out, "<p>zero</p>") {
		t.Fatalf("if zero: %q", out)
	}

	// each over an optional chain: zero iterations when missing/nil.
	eachTpl := optCompileNav(t, "ul\n  each $n in Profile?.Names\n    li #{$n}\n")
	out := optExecuteNav(t, eachTpl, map[string]any{"Profile": &optProfile{Names: []string{"a", "b"}}})
	if strings.Count(out, "<li>") != 2 || !strings.Contains(out, "<li>a</li>") || !strings.Contains(out, "<li>b</li>") {
		t.Fatalf("each present: %q", out)
	}
	out = optExecuteNav(t, eachTpl, map[string]any{"Profile": nil})
	if strings.Count(out, "<li>") != 0 {
		t.Fatalf("each nil should iterate zero times: %q", out)
	}
	out = optExecuteNav(t, eachTpl, map[string]any{"Profile": &optProfile{Names: nil}})
	if strings.Count(out, "<li>") != 0 {
		t.Fatalf("each nil slice should iterate zero times: %q", out)
	}

	// assignment entry point.
	assignTpl := optCompileNav(t, "$label = Profile?.Owner?.Name\np #{$label}\n")
	out = optExecuteNav(t, assignTpl, map[string]any{"Profile": &optProfile{Owner: &optOwner{Name: "Assigned"}}})
	if strings.TrimSpace(out) != "<p>Assigned</p>" {
		t.Fatalf("assignment present: %q", out)
	}
	out = optExecuteNav(t, assignTpl, map[string]any{"Profile": nil})
	if strings.TrimSpace(out) != "<p></p>" {
		t.Fatalf("assignment missing: %q", out)
	}

	// mixin arguments accept navigation chains.
	mixinTpl := optCompileNav(t, "mixin row($v)\n  li #{$v}\nul\n  +row(Profile?.Owner?.Name)\n")
	out = optExecuteNav(t, mixinTpl, map[string]any{"Profile": &optProfile{Owner: &optOwner{Name: "Mixin"}}})
	if strings.TrimSpace(out) != "<ul><li>Mixin</li></ul>" {
		t.Fatalf("mixin chain arg present: %q", out)
	}
	out = optExecuteNav(t, mixinTpl, map[string]any{"Profile": nil})
	if strings.TrimSpace(out) != "<ul><li></li></ul>" {
		t.Fatalf("mixin chain arg missing: %q", out)
	}

	// String content with nav-like punctuation inside a mixin argument.
	mixinStrTpl := optCompileNav(t, "mixin row($v)\n  li #{$v}\nul\n  +row(\"a,b?.[x]\")\n")
	out = optExecuteNav(t, mixinStrTpl, nil)
	if strings.TrimSpace(out) != `<ul><li>a,b?.[x]</li></ul>` {
		t.Fatalf("mixin string content: %q", out)
	}

	// Navigation in a conditional attribute condition.
	condAttrTpl := optCompileNav(t, "div\n  [class=\"on\"] ? Profile?.Active\n")
	out = optExecuteNav(t, condAttrTpl, map[string]any{"Profile": &optProfile{Active: true}})
	if !strings.Contains(out, `class="on"`) {
		t.Fatalf("conditional attr with nav condition true: %q", out)
	}
	out = optExecuteNav(t, condAttrTpl, map[string]any{"Profile": nil})
	if strings.Contains(out, `class="on"`) {
		t.Fatalf("conditional attr with nav condition missing should drop class: %q", out)
	}
}

// ---------------------------------------------------------------------------
// String literals containing ?. / ?[ / comma / ] are content, not syntax
// ---------------------------------------------------------------------------

func TestOptionalNavStringContentUntouched(t *testing.T) {
	tpl := optCompileNav(t, `p #{ "literal ?. and ?[ and comma, and ] bracket" }`)
	out := optExecuteNav(t, tpl, nil)
	if !strings.Contains(out, "literal ?. and ?[ and comma, and ] bracket") {
		t.Fatalf("text string content mangled: %q", out)
	}

	// Quoted attribute value is static raw text even with nav-like chars.
	attrTpl := optCompileNav(t, `a[data-x="a?.b?[c,d]"] Text`)
	out = optExecuteNav(t, attrTpl, nil)
	if !strings.Contains(out, `data-x="a?.b?[c,d]"`) {
		t.Fatalf("quoted attribute content mangled: %q", out)
	}

	// Nav-like text inside a string argument of a builtin call, alongside a
	// real chain in the same expression.
	callTpl := optCompileNav(t, `p #{printf("%s/%s", "?.?[", Profile?.Name)}`)
	out = optExecuteNav(t, callTpl, map[string]any{"Profile": &optProfile{Name: "Real"}})
	if !strings.Contains(out, "?.?[/Real") {
		t.Fatalf("string arg with nav punctuation: %q", out)
	}
}

// Plain strings flowing through navigation are escaped by html/template; they
// are never promoted to template.HTML.
func TestOptionalNavPlainStringEscaped(t *testing.T) {
	tpl := optCompileNav(t, `#{Profile?.Name}`)
	out := optExecuteNav(t, tpl, map[string]any{"Profile": &optProfile{Name: "<b>&\"'"}})
	if strings.TrimSpace(out) != `&lt;b&gt;&amp;&#34;&#39;` {
		t.Fatalf("plain nav string not HTML-escaped: %q", out)
	}
}

// ---------------------------------------------------------------------------
// Inheritance + mixin page: escaping and URL safety
// ---------------------------------------------------------------------------

func TestOptionalNavInheritanceMixinEscaping(t *testing.T) {
	dir := t.TempDir()
	sources := map[string]string{
		"layout.amber": "mixin card($name, $url)\n" +
			"    section.card\n" +
			"        h2 #{$name}\n" +
			"        a[href=$url] card-link\n" +
			"        span #{$url}\n" +
			"\n" +
			"!!! 5\n" +
			"html\n" +
			"    body\n" +
			"        block content\n" +
			"            p base\n",
		"leaf.amber": "extends layout.amber\n" +
			"\n" +
			"block content\n" +
			"    article\n" +
			"        h1 #{Profile?.Title}\n" +
			"        p #{Profile?.Bio}\n" +
			"        a[href=Profile?.URL] Profile Link\n" +
			"        +card(Profile?.Owner?.Name, Profile?.Owner?.URL)\n",
	}
	for name, content := range sources {
		if err := os.WriteFile(filepath.Join(dir, name), []byte(content), 0o600); err != nil {
			t.Fatal(err)
		}
	}

	tpl, err := amber.CompileFile(filepath.Join(dir, "leaf.amber"), amber.Options{PrettyPrint: false})
	if err != nil {
		t.Fatalf("CompileFile: %v", err)
	}

	data := map[string]any{
		"Profile": &optProfile{
			Title: "Profile <Title>",
			Bio:   "Bio & co <script>x</script>",
			URL:   "https://example.com/profile?a=1&b=2",
			Owner: &optOwner{Name: "Owner <Name>&", URL: "javascript:alert(1)"},
		},
	}
	var buf bytes.Buffer
	if err := tpl.Execute(&buf, data); err != nil {
		t.Fatalf("Execute present: %v", err)
	}
	out := buf.String()
	t.Logf("inheritance output:\n%s", out)

	// Text interpolation is HTML-escaped through the new value path.
	optNavContains(t, out, "Profile &lt;Title&gt;")
	optNavContains(t, out, "Bio &amp; co &lt;script&gt;x&lt;/script&gt;")
	optNavContains(t, out, "Owner &lt;Name&gt;&amp;")

	// Ordinary attribute expression is escaped.
	optNavContains(t, out, `href="https://example.com/profile?a=1&amp;b=2"`)

	// URL attribute sourced through a nav chain + mixin argument is filtered
	// by html/template: the javascript: URL must never reach href verbatim.
	if strings.Contains(out, `href="javascript:`) {
		t.Fatalf("dangerous URL leaked into href: %s", out)
	}
	if !strings.Contains(out, "ZgotmplZ") {
		t.Fatalf("expected html/template safe-URL marker ZgotmplZ, output: %s", out)
	}

	// The dangerous string may still appear as text content.
	if !strings.Contains(out, "javascript:alert(1)") {
		t.Fatalf("URL text content expected in span, output: %s", out)
	}

	// Same page with no Profile renders without error and skips every chain.
	buf.Reset()
	if err := tpl.Execute(&buf, map[string]any{"Profile": nil}); err != nil {
		t.Fatalf("Execute nil profile: %v", err)
	}
	nilOut := buf.String()
	t.Logf("nil inheritance output:\n%s", nilOut)
	if strings.Contains(nilOut, "ZgotmplZ") {
		t.Fatalf("nil chain should yield empty href, not URL filter marker: %s", nilOut)
	}
	if strings.Contains(nilOut, "javascript") {
		t.Fatalf("nil profile must not render owner URL: %s", nilOut)
	}
}

// ---------------------------------------------------------------------------
// Backwards compatibility: expressions without the new operators take the
// original code path and emit no navigation runtime actions.
// ---------------------------------------------------------------------------

func TestOptionalNavOldSyntaxCodegenUnchanged(t *testing.T) {
	c := amber.New()
	c.PrettyPrint = false
	if err := c.Parse(`p #{Foo.Bar}`); err != nil {
		t.Fatal(err)
	}
	generated, err := c.CompileString()
	if err != nil {
		t.Fatal(err)
	}
	if strings.Contains(generated, "__amber_nav") {
		t.Fatalf("plain expression should not use nav runtime: %s", generated)
	}

	// The pre-existing strict selector + bound method behavior still works.
	tpl := optCompileNav(t, `p #{Presenter.Label(index(Names, 1))}`)
	p := &optLegacyPresenter{}
	out := optExecuteNav(t, tpl, map[string]any{"Presenter": p, "Names": []string{"zero", "<one>"}})
	if strings.TrimSpace(out) != "<p>label:&lt;one&gt;</p>" || p.Calls != 1 {
		t.Fatalf("legacy method call out=%q calls=%d", out, p.Calls)
	}
}

// Two independent chains inside one expression are both rewritten and
// evaluated, and a chain nested in an ordinary call argument works.
func TestOptionalNavMultipleChainsOneExpression(t *testing.T) {
	tpl := optCompileNav(t, `p #{A?.Name + "-" + B?.Name}`)
	out := optExecuteNav(t, tpl, map[string]any{
		"A": map[string]string{"Name": "One"},
		"B": &optProfile{Name: "Two"},
	})
	if strings.TrimSpace(out) != "<p>One-Two</p>" {
		t.Fatalf("multiple chains in one expression: %q", out)
	}

	tpl2 := optCompileNav(t, `p #{printf("%s!", Profile?.Owner?.Name)}`)
	out = optExecuteNav(t, tpl2, map[string]any{"Profile": &optProfile{Owner: &optOwner{Name: "Nested"}}})
	if strings.TrimSpace(out) != "<p>Nested!</p>" {
		t.Fatalf("nested chain in call arg: %q", out)
	}
}

// Navigation chains may appear directly inside a mixin body on the mixin
// parameter, and mixed optional/plain steps compose in a single chain.
func TestOptionalNavInsideMixinBodyAndMixedSteps(t *testing.T) {
	src := "mixin card($p)\n" +
		"  article\n" +
		"    h2 #{$p?.Name}\n" +
		"    p #{$p?.Owner?.Name}\n" +
		"+card(Profile)\n"

	tpl := optCompileNav(t, src)

	// Present profile with owner.
	out := optExecuteNav(t, tpl, map[string]any{
		"Profile": &optProfile{Name: "Card", Owner: &optOwner{Name: "Owner"}},
	})
	if !strings.Contains(out, "<h2>Card</h2>") || !strings.Contains(out, "<p>Owner</p>") {
		t.Fatalf("mixin body nav chain present: %q", out)
	}

	// Nil profile passed as the mixin argument: chains inside the mixin skip.
	out = optExecuteNav(t, tpl, map[string]any{"Profile": nil})
	if !strings.Contains(out, "<h2></h2>") || !strings.Contains(out, "<p></p>") {
		t.Fatalf("mixin body nav chain missing: %q", out)
	}

	// Mixed chain: optional member, plain member, optional index, plain member.
	mixed := optCompileNav(t, `p #{Data?.A.B?["k"].C}`)
	data := map[string]any{
		"Data": map[string]any{
			"A": map[string]any{"B": map[string]map[string]string{"k": {"C": "mixed-value"}}},
		},
	}
	out = optExecuteNav(t, mixed, data)
	if strings.TrimSpace(out) != "<p>mixed-value</p>" {
		t.Fatalf("mixed optional/plain chain: %q", out)
	}

	// Skipping an early optional hop propagates through later plain suffixes.
	dataSkip := map[string]any{
		"Data": map[string]any{
			"A": map[string]any{}, // A present but B missing -> ?.B skips
		},
	}
	out = optExecuteNav(t, mixed, dataSkip)
	if strings.TrimSpace(out) != "<p></p>" {
		t.Fatalf("mixed chain skip propagation: %q", out)
	}

	// PrettyPrint=true (the library default) must compile and execute the same
	// way; indentation whitespace in the generated output is irrelevant.
	pretty, err := amber.Compile(`p #{Profile?.Owner?.Name}`, amber.DefaultOptions)
	if err != nil {
		t.Fatal(err)
	}
	var buf bytes.Buffer
	if err := pretty.Execute(&buf, map[string]any{"Profile": &optProfile{Owner: &optOwner{Name: "Pretty"}}}); err != nil {
		t.Fatalf("pretty execute: %v", err)
	}
	if !strings.Contains(buf.String(), "Pretty") {
		t.Fatalf("pretty output missing value: %q", buf.String())
	}
}
