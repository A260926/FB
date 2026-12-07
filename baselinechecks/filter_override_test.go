package baselinechecks

import (
	"bytes"
	"errors"
	"fmt"
	"io"
	"io/fs"
	"strings"
	"sync"
	"testing"

	pongo2 "github.com/flosch/pongo2/v7"
)

// moneyFilter builds a filter that prefixes a value with a currency tag.
func moneyFilter(currency string) pongo2.FilterFunction {
	return func(in, param *pongo2.Value) (*pongo2.Value, error) {
		return pongo2.AsValue(currency + " " + in.String()), nil
	}
}

// newBrandSet creates a TemplateSet whose registered money filter renders the
// baseline "BASE" binding, plus a second custom "units" filter used to prove
// that non-overridden names keep their registered binding.
func newBrandSet(t *testing.T) *pongo2.TemplateSet {
	t.Helper()
	input, err := fs.Sub(templates, "testdata")
	if err != nil {
		t.Fatal(err)
	}
	set := pongo2.NewSet("brand", pongo2.NewFSLoader(input))
	if err := set.RegisterFilter("money", moneyFilter("BASE")); err != nil {
		t.Fatal(err)
	}
	if err := set.RegisterFilter("units", func(in, param *pongo2.Value) (*pongo2.Value, error) {
		return pongo2.AsValue("u:" + in.String()), nil
	}); err != nil {
		t.Fatal(err)
	}
	return set
}

// brandPageExpectation is the fully rendered brand_page.html for one currency
// tag. The same tag must show up in the header, block.Super, the macro, the
// static include, the "only" include (with amount 7), the dynamic include and
// the footer, proving one binding covers the whole page render.
func brandPageExpectation(cur string) string {
	return "<header>" + cur + " 1000</header>" +
		"S=<b>" + cur + " 1000</b>" +
		"|M=[" + cur + " 1000]" +
		"|P=<p>" + cur + " 1000</p>" +
		"|O=<p>" + cur + " 7</p>" +
		"|D=<d>" + cur + " 1000</d>" +
		"<footer>" + cur + " 1000</footer>"
}

func brandContext() pongo2.Context {
	return pongo2.Context{"amount": 1000, "part": "brand_rows.html"}
}

// TestPerRenderOverridesInterleaved uses a single cached page to serve
// alternating requests with different money implementations. One replacement
// filter mutates the caller-owned mapping before returning; the header and
// footer must nevertheless see the version captured at the entry point.
func TestPerRenderOverridesInterleaved(t *testing.T) {
	set := newBrandSet(t)

	page, err := set.FromCache("brand_page.html")
	if err != nil {
		t.Fatal(err)
	}
	pageAgain, err := set.FromCache("brand_page.html")
	if err != nil || page != pageAgain {
		t.Fatalf("FromCache must return the shared compiled template: %v", err)
	}

	// eurMap is the mapping the application owns. The EUR filter tampers with
	// it on its first call of every render to prove snapshot isolation.
	var mutated bool
	eurMap := map[string]pongo2.FilterFunction{}
	eurFn := func(in, param *pongo2.Value) (*pongo2.Value, error) {
		mutated = true
		delete(eurMap, "money")
		eurMap["money"] = moneyFilter("JPY")
		return pongo2.AsValue("EUR " + in.String()), nil
	}

	usdMap := map[string]pongo2.FilterFunction{"money": moneyFilter("USD")}

	for round := 0; round < 3; round++ {
		// Re-seed the caller's mapping before each EUR request; the filter
		// itself will mutate it again while rendering the header.
		eurMap["money"] = eurFn
		mutated = false

		gotEUR, err := page.ExecuteWithFilters(brandContext(), eurMap)
		if err != nil {
			t.Fatalf("round %d EUR: %v", round, err)
		}
		if want := brandPageExpectation("EUR"); gotEUR != want {
			t.Fatalf("round %d EUR:\n got %q\nwant %q", round, gotEUR, want)
		}
		if !mutated {
			t.Fatalf("round %d: replacement filter did not run, mutation check is void", round)
		}
		// The caller's mapping really was changed mid-render: its current
		// entry now formats as JPY. The completed render stayed EUR.
		if v, err := eurMap["money"](pongo2.AsValue("x"), nil); err != nil || v.String() != "JPY x" {
			t.Fatalf("round %d: expected caller map to be mutated to JPY, got %v %v", round, v, err)
		}

		gotUSD, err := page.ExecuteWithFilters(brandContext(), usdMap)
		if err != nil {
			t.Fatalf("round %d USD: %v", round, err)
		}
		if want := brandPageExpectation("USD"); gotUSD != want {
			t.Fatalf("round %d USD:\n got %q\nwant %q", round, gotUSD, want)
		}
	}

	// A request without overrides keeps the TemplateSet's registered binding
	// and does not inherit any previous request's replacement.
	gotBase, err := page.Execute(brandContext())
	if err != nil {
		t.Fatal(err)
	}
	if want := brandPageExpectation("BASE"); gotBase != want {
		t.Fatalf("plain Execute:\n got %q\nwant %q", gotBase, want)
	}

	// A later override request still works, proving the registry and cache
	// were never replaced or rebuilt.
	gotUSD, err := page.ExecuteWithFilters(brandContext(), usdMap)
	if err != nil {
		t.Fatal(err)
	}
	if want := brandPageExpectation("USD"); gotUSD != want {
		t.Fatalf("follow-up USD render:\n got %q\nwant %q", gotUSD, want)
	}
}

// TestPerRenderOverridesConcurrent proves one cached template concurrently
// serves requests with different money implementations without shared state.
func TestPerRenderOverridesConcurrent(t *testing.T) {
	set := newBrandSet(t)
	page, err := set.FromCache("brand_page.html")
	if err != nil {
		t.Fatal(err)
	}

	const goroutines = 32
	var wait sync.WaitGroup
	errCh := make(chan error, goroutines)
	for i := 0; i < goroutines; i++ {
		wait.Add(1)
		go func(i int) {
			defer wait.Done()
			currency := "USD"
			if i%2 == 0 {
				currency = "EUR"
			}
			// Every request owns its own mapping.
			overrides := map[string]pongo2.FilterFunction{"money": moneyFilter(currency)}
			got, err := page.ExecuteWithFilters(brandContext(), overrides)
			if err != nil {
				errCh <- err
				return
			}
			if want := brandPageExpectation(currency); got != want {
				errCh <- fmt.Errorf("goroutine %d:\n got %q\nwant %q", i, got, want)
			}
		}(i)
	}
	wait.Wait()
	close(errCh)
	for err := range errCh {
		t.Error(err)
	}
}

// TestPerRenderOverridesNonOverriddenKept ensures names absent from the
// override mapping keep their TemplateSet binding.
func TestPerRenderOverridesNonOverriddenKept(t *testing.T) {
	set := newBrandSet(t)
	tpl, err := set.FromString("{{ amount|money }}|{{ amount|units }}")
	if err != nil {
		t.Fatal(err)
	}
	got, err := tpl.ExecuteWithFilters(
		pongo2.Context{"amount": 9},
		map[string]pongo2.FilterFunction{"money": moneyFilter("EUR")},
	)
	if err != nil {
		t.Fatal(err)
	}
	if want := "EUR 9|u:9"; got != want {
		t.Fatalf("got %q want %q", got, want)
	}
}

// TestPerRenderOverridesRejectedBeforeOutput verifies that unregistered names,
// built-in filter names and nil functions are rejected up front, on every entry
// point, before any filter runs or any byte is written.
func TestPerRenderOverridesRejectedBeforeOutput(t *testing.T) {
	set := newBrandSet(t)
	tpl, err := set.FromString("X{{ amount|money }}Y")
	if err != nil {
		t.Fatal(err)
	}
	ctx := pongo2.Context{"amount": 1}

	cases := []struct {
		name      string
		overrides map[string]pongo2.FilterFunction
		wantHint  string
	}{
		{
			name:      "unregistered name",
			overrides: map[string]pongo2.FilterFunction{"does_not_exist": moneyFilter("X")},
			wantHint:  "does_not_exist",
		},
		{
			name:      "built-in filter name",
			overrides: map[string]pongo2.FilterFunction{"upper": moneyFilter("X")},
			wantHint:  "upper",
		},
		{
			name:      "nil function",
			overrides: map[string]pongo2.FilterFunction{"money": nil},
			wantHint:  "money",
		},
	}

	for _, tc := range cases {
		t.Run(tc.name, func(t *testing.T) {
			if _, err := tpl.ExecuteWithFilters(ctx, tc.overrides); err == nil ||
				!strings.Contains(err.Error(), tc.wantHint) {
				t.Fatalf("ExecuteWithFilters: got %v, want error mentioning %q", err, tc.wantHint)
			}
			if b, err := tpl.ExecuteBytesWithFilters(ctx, tc.overrides); err == nil || b != nil {
				t.Fatalf("ExecuteBytesWithFilters: got %q %v, want rejection", b, err)
			}

			// Buffered writer: nothing must reach the writer on rejection.
			var buf bytes.Buffer
			if err := tpl.ExecuteWriterWithFilters(ctx, &buf, tc.overrides); err == nil ||
				!strings.Contains(err.Error(), tc.wantHint) {
				t.Fatalf("ExecuteWriterWithFilters: got %v, want error", err)
			}
			if buf.Len() != 0 {
				t.Fatalf("buffered writer received %q despite rejected overrides", buf.String())
			}

			// Unbuffered writer: validation still happens ahead of execution,
			// so no partial output is produced either.
			buf.Reset()
			if err := tpl.ExecuteWriterUnbufferedWithFilters(ctx, &buf, tc.overrides); err == nil {
				t.Fatal("ExecuteWriterUnbufferedWithFilters: expected rejection error")
			}
			if buf.Len() != 0 {
				t.Fatalf("unbuffered writer received %q despite rejected overrides", buf.String())
			}
		})
	}
}

// TestPerRenderOverridesBusinessFilterError checks that a failing business
// filter keeps the existing error location and write semantics: buffered
// renders write nothing, unbuffered renders keep their partial output.
func TestPerRenderOverridesBusinessFilterError(t *testing.T) {
	set := newBrandSet(t)
	tpl, err := set.FromFile("fail_money.html") // A{{ amount|money }}Z
	if err != nil {
		t.Fatal(err)
	}
	boom := func(in, param *pongo2.Value) (*pongo2.Value, error) {
		// A *pongo2.Error is the shape the engine enriches with the
		// template/token location (as for any registered filter).
		return nil, &pongo2.Error{
			Sender:    "filter:money",
			OrigError: errors.New("money backend down"),
		}
	}
	overrides := map[string]pongo2.FilterFunction{"money": boom}
	ctx := pongo2.Context{"amount": 1}

	var buf bytes.Buffer
	err = tpl.ExecuteWriterWithFilters(ctx, &buf, overrides)
	if err == nil {
		t.Fatal("buffered render: expected error")
	}
	if buf.Len() != 0 {
		t.Fatalf("buffered render wrote %q on error", buf.String())
	}

	buf.Reset()
	err = tpl.ExecuteWriterUnbufferedWithFilters(ctx, &buf, overrides)
	if err == nil {
		t.Fatal("unbuffered render: expected error")
	}
	if got, want := buf.String(), "A"; got != want {
		t.Fatalf("unbuffered partial write: got %q want %q", got, want)
	}

	// The original error and its template/token location are preserved.
	var pErr *pongo2.Error
	if !errors.As(err, &pErr) {
		t.Fatalf("expected *pongo2.Error, got %T", err)
	}
	if pErr.Token == nil || pErr.Line != 1 {
		t.Fatalf("error location lost: %+v", pErr)
	}
	if !strings.Contains(pErr.Error(), "money backend down") {
		t.Fatalf("original error lost: %v", pErr)
	}
}

// TestPerRenderOverridesEscaping verifies ordinary replacement-filter strings
// are still HTML-escaped, while safe values keep bypassing escaping.
func TestPerRenderOverridesEscaping(t *testing.T) {
	set := newBrandSet(t)

	plain, err := set.FromString("{{ v|money }}")
	if err != nil {
		t.Fatal(err)
	}
	got, err := plain.ExecuteWithFilters(
		pongo2.Context{"v": "x"},
		map[string]pongo2.FilterFunction{"money": func(in, param *pongo2.Value) (*pongo2.Value, error) {
			return pongo2.AsValue("a<b"), nil
		}},
	)
	if err != nil {
		t.Fatal(err)
	}
	if want := "a&lt;b"; got != want {
		t.Fatalf("escaping: got %q want %q", got, want)
	}

	safe, err := set.FromString("{{ v|money }}")
	if err != nil {
		t.Fatal(err)
	}
	got, err = safe.ExecuteWithFilters(
		pongo2.Context{"v": "x"},
		map[string]pongo2.FilterFunction{"money": func(in, param *pongo2.Value) (*pongo2.Value, error) {
			return pongo2.AsSafeValue("a<b>"), nil
		}},
	)
	if err != nil {
		t.Fatal(err)
	}
	if want := "a<b>"; got != want {
		t.Fatalf("safe value: got %q want %q", got, want)
	}
}

// failingWriter errors on every write, used to prove buffered vs unbuffered
// entry points keep their distinct delivery behavior.
type failingWriter struct{}

func (failingWriter) Write(p []byte) (int, error) { return 0, io.ErrClosedPipe }

// TestPerRenderOverridesWriterVariants checks that all four output shapes
// return identical content and that buffered/unbuffered writer errors differ
// as they do for the existing Execute methods.
func TestPerRenderOverridesWriterVariants(t *testing.T) {
	set := newBrandSet(t)
	tpl, err := set.FromString("{{ amount|money }}")
	if err != nil {
		t.Fatal(err)
	}
	ctx := pongo2.Context{"amount": 42}
	overrides := map[string]pongo2.FilterFunction{"money": moneyFilter("EUR")}
	want := "EUR 42"

	gotString, err := tpl.ExecuteWithFilters(ctx, overrides)
	if err != nil {
		t.Fatal(err)
	}
	if gotString != want {
		t.Fatalf("string: got %q want %q", gotString, want)
	}

	gotBytes, err := tpl.ExecuteBytesWithFilters(ctx, overrides)
	if err != nil {
		t.Fatal(err)
	}
	if string(gotBytes) != want {
		t.Fatalf("bytes: got %q want %q", gotBytes, want)
	}

	var buf bytes.Buffer
	if err := tpl.ExecuteWriterWithFilters(ctx, &buf, overrides); err != nil {
		t.Fatal(err)
	}
	if buf.String() != want {
		t.Fatalf("buffered writer: got %q want %q", buf.String(), want)
	}

	buf.Reset()
	if err := tpl.ExecuteWriterUnbufferedWithFilters(ctx, &buf, overrides); err != nil {
		t.Fatal(err)
	}
	if buf.String() != want {
		t.Fatalf("unbuffered writer: got %q want %q", buf.String(), want)
	}

	// Buffered rendering succeeds against a failing writer only at flush time,
	// i.e. the render itself completed; unbuffered rendering surfaces the
	// writer error mid-render. Both match their non-override counterparts.
	if err := tpl.ExecuteWriterWithFilters(ctx, failingWriter{}, overrides); !errors.Is(err, io.ErrClosedPipe) {
		t.Fatalf("buffered: got %v, want flush error", err)
	}
	if err := tpl.ExecuteWriterUnbufferedWithFilters(ctx, failingWriter{}, overrides); !errors.Is(err, io.ErrClosedPipe) {
		t.Fatalf("unbuffered: got %v, want writer error", err)
	}
}

// TestPerRenderOverridesFilterTagAndEmptyMap covers the {% filter %} block tag
// (a separate dispatch site from {{ | }}) and the nil/empty override mapping,
// which must behave exactly like the registered binding.
func TestPerRenderOverridesFilterTagAndEmptyMap(t *testing.T) {
	set := newBrandSet(t)

	block, err := set.FromString("{% filter money %}{{ amount }}{% endfilter %}")
	if err != nil {
		t.Fatal(err)
	}
	got, err := block.ExecuteWithFilters(
		pongo2.Context{"amount": 3},
		map[string]pongo2.FilterFunction{"money": moneyFilter("EUR")},
	)
	if err != nil {
		t.Fatal(err)
	}
	if want := "EUR 3"; got != want {
		t.Fatalf("{%% filter %%} tag: got %q want %q", got, want)
	}

	plain, err := set.FromString("{{ amount|money }}")
	if err != nil {
		t.Fatal(err)
	}
	for _, overrides := range []map[string]pongo2.FilterFunction{nil, {}} {
		got, err := plain.ExecuteWithFilters(pongo2.Context{"amount": 3}, overrides)
		if err != nil {
			t.Fatal(err)
		}
		if want := "BASE 3"; got != want {
			t.Fatalf("empty overrides %v: got %q want %q", overrides, got, want)
		}
	}
}

// TestPerRenderOverridesFallbackSemantics pins the pre-existing binding
// behavior once overrides are in play: the {{ | }} path keeps the function
// frozen at parse time even if the set replaces the filter afterwards, whereas
// the {% filter %} tag reads the current registry; a per-render override wins
// over both.
func TestPerRenderOverridesFallbackSemantics(t *testing.T) {
	set := newBrandSet(t) // money currently renders "BASE ..."

	inline, err := set.FromString("{{ amount|money }}")
	if err != nil {
		t.Fatal(err)
	}
	block, err := set.FromString("{% filter money %}{{ amount }}{% endfilter %}")
	if err != nil {
		t.Fatal(err)
	}

	// Replace the registry binding after both templates were compiled.
	if err := set.ReplaceFilter("money", moneyFilter("REPLACED")); err != nil {
		t.Fatal(err)
	}

	// {{ | }} stays on the parse-time binding.
	got, err := inline.Execute(pongo2.Context{"amount": 1})
	if err != nil {
		t.Fatal(err)
	}
	if want := "BASE 1"; got != want {
		t.Fatalf("inline fallback: got %q want %q", got, want)
	}

	// {% filter %} reads the registry live, as it did before this feature.
	got, err = block.Execute(pongo2.Context{"amount": 1})
	if err != nil {
		t.Fatal(err)
	}
	if want := "REPLACED 1"; got != want {
		t.Fatalf("block fallback: got %q want %q", got, want)
	}

	// The per-render override wins on both paths, regardless of those fallbacks.
	for _, tpl := range []*pongo2.Template{inline, block} {
		got, err := tpl.ExecuteWithFilters(
			pongo2.Context{"amount": 1},
			map[string]pongo2.FilterFunction{"money": moneyFilter("EUR")},
		)
		if err != nil {
			t.Fatal(err)
		}
		if want := "EUR 1"; got != want {
			t.Fatalf("override must win: got %q want %q", got, want)
		}
	}
}

// TestPerRenderOverridesDoNotTouchRegistry confirms renders never mutate the
// TemplateSet registry: afterwards ApplyFilter and plain Execute still resolve
// the originally registered function.
func TestPerRenderOverridesDoNotTouchRegistry(t *testing.T) {
	set := newBrandSet(t)
	tpl, err := set.FromString("{{ amount|money }}")
	if err != nil {
		t.Fatal(err)
	}
	if _, err := tpl.ExecuteWithFilters(
		pongo2.Context{"amount": 5},
		map[string]pongo2.FilterFunction{"money": moneyFilter("EUR")},
	); err != nil {
		t.Fatal(err)
	}

	v, err := set.ApplyFilter("money", pongo2.AsValue(5), nil)
	if err != nil {
		t.Fatal(err)
	}
	if want := "BASE 5"; v.String() != want {
		t.Fatalf("registry changed after override render: got %q want %q", v.String(), want)
	}
	got, err := tpl.Execute(pongo2.Context{"amount": 5})
	if err != nil {
		t.Fatal(err)
	}
	if want := "BASE 5"; got != want {
		t.Fatalf("plain Execute changed: got %q want %q", got, want)
	}
}
