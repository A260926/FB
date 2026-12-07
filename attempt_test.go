package raymond_test

import (
	"errors"
	"fmt"
	"strings"
	"sync"
	"testing"

	"github.com/aymerick/raymond"
)

// errSentinel is used to check error identity preservation through attempts.
var errSentinel = errors.New("sentinel boom")

// newFailingHelper returns a helper that panics with an ordinary, wrapped
// error, the kind an attempt block must capture.
func newFailingHelper() interface{} {
	return func() string {
		panic(fmt.Errorf("helper exploded: %w", errSentinel))
	}
}

// mustContain fails the test when got does not contain want.
func mustContain(t *testing.T, got, want string) {
	t.Helper()
	if !strings.Contains(got, want) {
		t.Fatalf("expected %q to contain %q", got, want)
	}
}

// TestAttemptRecovery covers the card-level recovery contract: a failing
// optional card stays in its own fallback area, later siblings keep
// rendering, missing else blocks output an empty string, escaping and
// SafeString are untouched, side effects are not rolled back, and runtime
// errors or non-error panics are not swallowed.
func TestAttemptRecovery(t *testing.T) {
	t.Run("missing partial falls back and siblings continue", func(t *testing.T) {
		tpl := raymond.MustParse(`[{{#attempt}}{{> ghost}}{{else}}fallback{{/attempt}}]|next card`)

		got, err := tpl.Exec(nil)
		if err != nil {
			t.Fatalf("unexpected error: %v", err)
		}
		if want := `[fallback]|next card`; got != want {
			t.Fatalf("got %q want %q", got, want)
		}
	})

	t.Run("partial that fails to parse falls back", func(t *testing.T) {
		tpl := raymond.MustParse(`{{#attempt}}{{> broken}}{{else}}recovered{{/attempt}}`)
		tpl.RegisterPartial("broken", `{{#each}}`)

		got, err := tpl.Exec(nil)
		if err != nil {
			t.Fatalf("unexpected error: %v", err)
		}
		if got != "recovered" {
			t.Fatalf("got %q want recovered", got)
		}
	})

	t.Run("helper ordinary error falls back", func(t *testing.T) {
		tpl := raymond.MustParse(`{{#attempt}}{{explode}}{{else}}ok{{/attempt}}`)
		tpl.RegisterHelper("explode", newFailingHelper())

		got, err := tpl.Exec(nil)
		if err != nil {
			t.Fatalf("unexpected error: %v", err)
		}
		if got != "ok" {
			t.Fatalf("got %q want ok", got)
		}
	})

	t.Run("failure inside each does not stop later iterations", func(t *testing.T) {
		source := `{{#each items}}{{#attempt}}[{{@index}}:{{boom}}]{{else}}<fb {{@index}}>{{/attempt}}{{/each}}|done`
		tpl := raymond.MustParse(source)
		tpl.RegisterHelper("boom", newFailingHelper())

		got, err := tpl.Exec(map[string]interface{}{
			"items": []string{"a", "b", "c"},
		})
		if err != nil {
			t.Fatalf("unexpected error: %v", err)
		}
		if want := `<fb 0><fb 1><fb 2>|done`; got != want {
			t.Fatalf("got %q want %q", got, want)
		}
	})

	t.Run("failure inside with restores outer context in fallback", func(t *testing.T) {
		source := `{{#attempt}}{{#with item}}{{explode}}{{/with}}{{else}}fb:{{title}}{{/attempt}}`
		tpl := raymond.MustParse(source)
		tpl.RegisterHelper("explode", newFailingHelper())

		got, err := tpl.Exec(map[string]interface{}{
			"title": "root",
			"item":  map[string]string{"name": "card"},
		})
		if err != nil {
			t.Fatalf("unexpected error: %v", err)
		}
		if want := `fb:root`; got != want {
			t.Fatalf("got %q want %q", got, want)
		}
	})

	t.Run("missing else outputs empty string", func(t *testing.T) {
		tpl := raymond.MustParse(`A{{#attempt}}{{> ghost}}{{/attempt}}B`)

		got, err := tpl.Exec(nil)
		if err != nil {
			t.Fatalf("unexpected error: %v", err)
		}
		if got != "AB" {
			t.Fatalf("got %q want AB", got)
		}
	})

	t.Run("inverse first form is treated as a body without fallback", func(t *testing.T) {
		okTpl := raymond.MustParse(`{{^attempt}}x{{/attempt}}`)
		if got, err := okTpl.Exec(nil); err != nil || got != "x" {
			t.Fatalf("success case got %q err=%v", got, err)
		}

		failTpl := raymond.MustParse(`A{{^attempt}}{{explode}}{{/attempt}}B`)
		failTpl.RegisterHelper("explode", newFailingHelper())
		if got, err := failTpl.Exec(nil); err != nil || got != "AB" {
			t.Fatalf("failure case got %q err=%v want AB", got, err)
		}
	})

	t.Run("successful body outputs once and keeps escaping rules", func(t *testing.T) {
		source := `{{#attempt}}{{title}}-{{safe}}{{else}}unused{{/attempt}}`
		tpl := raymond.MustParse(source)
		tpl.RegisterHelper("safe", func() raymond.SafeString {
			return raymond.SafeString("<i>safe</i>")
		})

		got, err := tpl.Exec(map[string]interface{}{"title": "<b>"})
		if err != nil {
			t.Fatalf("unexpected error: %v", err)
		}
		if want := `&lt;b&gt;-<i>safe</i>`; got != want {
			t.Fatalf("got %q want %q", got, want)
		}
	})

	t.Run("partial indentation is preserved on success", func(t *testing.T) {
		partialTpl := raymond.MustParse("line1\nline2")

		plain := raymond.MustParse("cards:\n  {{> card}}")
		plain.RegisterPartialTemplate("card", partialTpl)
		plainGot, err := plain.Exec(nil)
		if err != nil {
			t.Fatalf("unexpected error: %v", err)
		}
		if want := "cards:\n  line1\n  line2"; plainGot != want {
			t.Fatalf("plain rendering changed: got %q want %q", plainGot, want)
		}

		// a standalone partial inside a successful attempt body keeps the
		// same indentation rules as outside the block
		wrapped := raymond.MustParse("cards:\n{{#attempt}}\n  {{> card}}\n{{else}}fb{{/attempt}}")
		wrapped.RegisterPartialTemplate("card", partialTpl)
		wrappedGot, err := wrapped.Exec(nil)
		if err != nil {
			t.Fatalf("unexpected error: %v", err)
		}
		if want := "cards:\n  line1\n  line2"; wrappedGot != want {
			t.Fatalf("attempt body indentation changed: got %q want %q", wrappedGot, want)
		}
	})

	t.Run("fallback message is html escaped", func(t *testing.T) {
		tpl := raymond.MustParse(`{{#attempt}}{{explode}}{{else}}{{@failure.Message}}{{/attempt}}`)
		tpl.RegisterHelper("explode", func() string {
			panic(errors.New("a<b>&c"))
		})

		got, err := tpl.Exec(nil)
		if err != nil {
			t.Fatalf("unexpected error: %v", err)
		}
		if want := `a&lt;b&gt;&amp;c`; got != want {
			t.Fatalf("got %q want %q", got, want)
		}
	})

	t.Run("helper side effects survive and body is not re-run", func(t *testing.T) {
		calls := 0
		tpl := raymond.MustParse(`{{#attempt}}{{count}}{{explode}}{{else}}fb{{/attempt}}`)
		tpl.RegisterHelper("count", func() string {
			calls++
			return "x"
		})
		tpl.RegisterHelper("explode", newFailingHelper())

		got, err := tpl.Exec(nil)
		if err != nil {
			t.Fatalf("unexpected error: %v", err)
		}
		if got != "fb" || calls != 1 {
			t.Fatalf("got %q calls=%d, want fb and exactly one side effect", got, calls)
		}
	})

	t.Run("runtime error is not captured", func(t *testing.T) {
		tpl := raymond.MustParse(`{{#attempt}}{{boom}}{{else}}fb{{/attempt}}`)
		tpl.RegisterHelper("boom", func() string {
			var p *int
			return fmt.Sprint(*p)
		})

		defer func() {
			if r := recover(); r == nil {
				t.Fatal("expected a runtime panic to propagate")
			}
		}()
		_, _ = tpl.Exec(nil)
	})

	t.Run("non error panic is not captured", func(t *testing.T) {
		tpl := raymond.MustParse(`{{#attempt}}{{boom}}{{else}}fb{{/attempt}}`)
		tpl.RegisterHelper("boom", func() string {
			panic("plain string panic")
		})

		defer func() {
			if r := recover(); r != "plain string panic" {
				t.Fatalf("expected plain panic to propagate, got %v", r)
			}
		}()
		_, _ = tpl.Exec(nil)
	})

	t.Run("root template parse failure still returns an error", func(t *testing.T) {
		if _, err := raymond.Parse(`{{#attempt}}`); err == nil {
			t.Fatal("expected parse error for unclosed attempt block")
		}
	})

	t.Run("Exec and ExecWith keep working with private data", func(t *testing.T) {
		tpl := raymond.MustParse(`{{#attempt}}{{@prefix}}:{{explode}}{{else}}{{@prefix}}:fb{{/attempt}}`)
		tpl.RegisterHelper("explode", newFailingHelper())

		priv := raymond.NewDataFrame()
		priv.Set("prefix", "P")

		got, err := tpl.ExecWith(nil, priv)
		if err != nil {
			t.Fatalf("unexpected error: %v", err)
		}
		if got != "P:fb" {
			t.Fatalf("got %q want P:fb", got)
		}
		if priv.Get("failure") != nil {
			t.Fatal("fallback @failure binding leaked into the caller data frame")
		}
	})
}

// TestAttemptFailureOrigin checks that RenderFailure exposes the original
// error identity, the real failing node line and the root-to-inner partial
// chain, including partials that could not be parsed or found.
func TestAttemptFailureOrigin(t *testing.T) {
	t.Run("helper failure in root keeps cause and line", func(t *testing.T) {
		source := "line one\n{{#attempt}}\n{{explode}}\n{{else}}{{probe}}{{/attempt}}"
		tpl := raymond.MustParse(source)
		tpl.RegisterHelper("explode", newFailingHelper())

		var failure *raymond.RenderFailure
		tpl.RegisterHelper("probe", func(o *raymond.Options) string {
			var ok bool
			failure, ok = o.Data("failure").(*raymond.RenderFailure)
			if !ok {
				t.Error("Options.Data(failure) is not *RenderFailure")
			}
			return "fb"
		})

		got, err := tpl.Exec(nil)
		if err != nil {
			t.Fatalf("unexpected error: %v", err)
		}
		if !strings.HasSuffix(got, "fb") {
			t.Fatalf("got %q want fb", got)
		}
		if failure == nil {
			t.Fatal("no RenderFailure captured")
		}
		if failure.Line != 3 {
			t.Fatalf("got line %d want 3", failure.Line)
		}
		if len(failure.Partials) != 0 {
			t.Fatalf("got partials %v want empty chain", failure.Partials)
		}
		if !errors.Is(failure.Cause, errSentinel) {
			t.Fatalf("cause %v does not wrap sentinel", failure.Cause)
		}
		mustContain(t, failure.Message, "helper exploded")
	})

	t.Run("missing partial reports call line and partial name", func(t *testing.T) {
		source := "first\nsecond\n{{#attempt}}\n{{> ghost}}\n{{else}}{{probe}}{{/attempt}}"
		tpl := raymond.MustParse(source)

		var failure *raymond.RenderFailure
		tpl.RegisterHelper("probe", func(o *raymond.Options) string {
			failure, _ = o.Data("failure").(*raymond.RenderFailure)
			return "fb"
		})

		if _, err := tpl.Exec(nil); err != nil {
			t.Fatalf("unexpected error: %v", err)
		}
		if failure.Line != 4 {
			t.Fatalf("got line %d want 4", failure.Line)
		}
		if len(failure.Partials) != 1 || failure.Partials[0] != "ghost" {
			t.Fatalf("got partials %v want [ghost]", failure.Partials)
		}
		mustContain(t, failure.Message, "Partial not found: ghost")
	})

	t.Run("unparsable partial reports call line and keeps it in chain", func(t *testing.T) {
		source := "first\n{{#attempt}}\n{{> broken}}\n{{else}}{{probe}}{{/attempt}}"
		tpl := raymond.MustParse(source)
		tpl.RegisterPartial("broken", `{{#each}}`)

		var failure *raymond.RenderFailure
		tpl.RegisterHelper("probe", func(o *raymond.Options) string {
			failure, _ = o.Data("failure").(*raymond.RenderFailure)
			return "fb"
		})

		if _, err := tpl.Exec(nil); err != nil {
			t.Fatalf("unexpected error: %v", err)
		}
		if failure.Line != 3 {
			t.Fatalf("got line %d want 3", failure.Line)
		}
		if len(failure.Partials) != 1 || failure.Partials[0] != "broken" {
			t.Fatalf("got partials %v want [broken]", failure.Partials)
		}
		mustContain(t, failure.Message, "Parse error")
	})

	t.Run("nested partials report inner node line and full chain", func(t *testing.T) {
		inner := raymond.MustParse("inner first line\n{{explode}}")
		outer := raymond.MustParse("outer first line\n{{> inner}}")

		source := "root first line\n{{#attempt}}\n{{> outer}}\n{{else}}{{probe}}{{/attempt}}"
		tpl := raymond.MustParse(source)
		tpl.RegisterPartialTemplate("outer", outer)
		tpl.RegisterPartialTemplate("inner", inner)
		tpl.RegisterHelper("explode", newFailingHelper())

		var failure *raymond.RenderFailure
		tpl.RegisterHelper("probe", func(o *raymond.Options) string {
			failure, _ = o.Data("failure").(*raymond.RenderFailure)
			return "fb"
		})

		if _, err := tpl.Exec(nil); err != nil {
			t.Fatalf("unexpected error: %v", err)
		}
		if failure.Line != 2 {
			t.Fatalf("got line %d want inner template line 2", failure.Line)
		}
		wantChain := []string{"outer", "inner"}
		if len(failure.Partials) != len(wantChain) {
			t.Fatalf("got partials %v want %v", failure.Partials, wantChain)
		}
		for i := range wantChain {
			if failure.Partials[i] != wantChain[i] {
				t.Fatalf("got partials %v want %v", failure.Partials, wantChain)
			}
		}
		if !errors.Is(failure.Cause, errSentinel) {
			t.Fatalf("cause %v does not wrap sentinel", failure.Cause)
		}
	})

	t.Run("missing partial inside partial extends the chain", func(t *testing.T) {
		inner := raymond.MustParse("inner line one\n{{> missing}}")
		outer := raymond.MustParse("outer line one\n{{> inner}}")

		source := "root line\n{{#attempt}}\n{{> outer}}\n{{else}}{{probe}}{{/attempt}}"
		tpl := raymond.MustParse(source)
		tpl.RegisterPartialTemplate("outer", outer)
		tpl.RegisterPartialTemplate("inner", inner)

		var failure *raymond.RenderFailure
		tpl.RegisterHelper("probe", func(o *raymond.Options) string {
			failure, _ = o.Data("failure").(*raymond.RenderFailure)
			return "fb"
		})

		if _, err := tpl.Exec(nil); err != nil {
			t.Fatalf("unexpected error: %v", err)
		}
		wantChain := []string{"outer", "inner", "missing"}
		if len(failure.Partials) != len(wantChain) {
			t.Fatalf("got partials %v want %v", failure.Partials, wantChain)
		}
		for i := range wantChain {
			if failure.Partials[i] != wantChain[i] {
				t.Fatalf("got partials %v want %v", failure.Partials, wantChain)
			}
		}
		if failure.Line != 2 {
			t.Fatalf("got line %d want inner call line 2", failure.Line)
		}
	})

	t.Run("failure through a parameterized partial keeps origin and restores context", func(t *testing.T) {
		// the partial is invoked with an explicit context argument and fails
		// inside its own template
		cardPartial := raymond.MustParse("partial first line\n{{explode}}")

		source := "root first line\n{{#attempt}}\n{{> card item}}\n{{else}}{{probe}}:{{title}}{{/attempt}}"
		tpl := raymond.MustParse(source)
		tpl.RegisterPartialTemplate("card", cardPartial)
		tpl.RegisterHelper("explode", newFailingHelper())

		var failure *raymond.RenderFailure
		tpl.RegisterHelper("probe", func(o *raymond.Options) string {
			failure, _ = o.Data("failure").(*raymond.RenderFailure)
			return "fb"
		})

		got, err := tpl.Exec(map[string]interface{}{
			"title": "root title",
			"item":  map[string]string{"name": "card name"},
		})
		if err != nil {
			t.Fatalf("unexpected error: %v", err)
		}
		if !strings.HasSuffix(got, "fb:root title") {
			t.Fatalf("fallback must run with the entry context, got %q", got)
		}
		if failure.Line != 2 {
			t.Fatalf("got line %d want partial inner line 2", failure.Line)
		}
		if len(failure.Partials) != 1 || failure.Partials[0] != "card" {
			t.Fatalf("got partials %v want [card]", failure.Partials)
		}
		if !errors.Is(failure.Cause, errSentinel) {
			t.Fatalf("cause %v does not wrap sentinel", failure.Cause)
		}
	})
}

// TestAttemptNestedScope covers nested attempts, state isolation of failed
// each/with/block-helper frames, @failure binding lifetime and concurrent
// rendering of one pre-parsed template.
func TestAttemptNestedScope(t *testing.T) {
	t.Run("inner fallback success lets outer body continue", func(t *testing.T) {
		source := `{{#attempt}}before-{{#attempt}}{{explode}}{{else}}innerfb{{/attempt}}-after{{else}}outerfb{{/attempt}}`
		tpl := raymond.MustParse(source)
		tpl.RegisterHelper("explode", newFailingHelper())

		got, err := tpl.Exec(nil)
		if err != nil {
			t.Fatalf("unexpected error: %v", err)
		}
		if want := `before-innerfb-after`; got != want {
			t.Fatalf("got %q want %q", got, want)
		}
	})

	t.Run("inner fallback failure bubbles to outer with its real origin", func(t *testing.T) {
		errInnerFallback := errors.New("fallback boom")
		source := "l1\n{{#attempt}}\nl3\n{{#attempt}}{{explode}}{{else}}\n{{fallbackBoom}}\n{{/attempt}}\n{{else}}{{probe}}{{/attempt}}"
		tpl := raymond.MustParse(source)
		tpl.RegisterHelper("explode", newFailingHelper())
		tpl.RegisterHelper("fallbackBoom", func() string { panic(errInnerFallback) })

		innerFallbackRuns := 0
		var failure *raymond.RenderFailure
		tpl.RegisterHelper("probe", func(o *raymond.Options) string {
			innerFallbackRuns++
			failure, _ = o.Data("failure").(*raymond.RenderFailure)
			return "outerfb"
		})

		got, err := tpl.Exec(nil)
		if err != nil {
			t.Fatalf("unexpected error: %v", err)
		}
		if !strings.HasSuffix(got, "outerfb") {
			t.Fatalf("got %q want outerfb", got)
		}
		if innerFallbackRuns != 1 {
			t.Fatalf("outer fallback ran %d times, want 1", innerFallbackRuns)
		}
		if failure == nil {
			t.Fatal("outer fallback received no RenderFailure")
		}
		// {{fallbackBoom}} is on line 5 of the root template
		if failure.Line != 5 {
			t.Fatalf("got line %d want 5 (inner fallback failure node)", failure.Line)
		}
		if !errors.Is(failure.Cause, errInnerFallback) {
			t.Fatalf("cause %v is not the inner fallback error", failure.Cause)
		}
		if errors.Is(failure.Cause, errSentinel) {
			t.Fatal("outer attempt should see the fallback failure, not the original body failure")
		}
	})

	t.Run("failed each frame does not leak index or block params into fallback", func(t *testing.T) {
		source := `{{#attempt}}{{#each items as |item idx|}}{{explode}}{{/each}}{{else}}idx=[{{@index}}] x=[{{x}}] title={{title}}{{/attempt}}`
		tpl := raymond.MustParse(source)
		tpl.RegisterHelper("explode", newFailingHelper())

		got, err := tpl.Exec(map[string]interface{}{
			"title": "root",
			"items": []map[string]string{{"name": "one"}},
		})
		if err != nil {
			t.Fatalf("unexpected error: %v", err)
		}
		if want := `idx=[] x=[] title=root`; got != want {
			t.Fatalf("got %q want %q", got, want)
		}
	})

	t.Run("failed block helper does not leave its block on the stack", func(t *testing.T) {
		source := `{{#attempt}}{{#wrap}}{{explode}}{{/wrap}}{{else}}{{#if ok}}yes{{/if}}{{/attempt}}`
		tpl := raymond.MustParse(source)
		tpl.RegisterHelper("explode", newFailingHelper())
		tpl.RegisterHelper("wrap", func(o *raymond.Options) raymond.SafeString {
			return raymond.SafeString("(" + o.Fn() + ")")
		})

		got, err := tpl.Exec(map[string]interface{}{"ok": true})
		if err != nil {
			t.Fatalf("unexpected error: %v", err)
		}
		if got != "yes" {
			t.Fatalf("got %q want yes: the fallback #if must see a clean block stack", got)
		}
	})

	t.Run("block parameter alias does not leak into fallback", func(t *testing.T) {
		source := `{{#attempt}}{{#each rows as |item|}}{{explode}}{{/each}}{{else}}{{item}}{{/attempt}}`
		tpl := raymond.MustParse(source)
		tpl.RegisterHelper("explode", newFailingHelper())

		got, err := tpl.Exec(map[string]interface{}{
			"item": "ROOTITEM",
			"rows": []map[string]string{{"name": "one"}},
		})
		if err != nil {
			t.Fatalf("unexpected error: %v", err)
		}
		if got != "ROOTITEM" {
			t.Fatalf("got %q want ROOTITEM from the root context", got)
		}
	})

	t.Run("fallback failure reports a clean partial chain", func(t *testing.T) {
		// the body fails inside the outer/inner partial chain; the inner
		// fallback then fails outside any partial. The outer attempt must see
		// no partial in the chain, because the frames were restored.
		inner := raymond.MustParse(`{{explode}}`)
		outer := raymond.MustParse(`{{> inner}}`)

		source := `{{#attempt}}{{#attempt}}{{> outer}}{{else}}{{fallbackBoom}}{{/attempt}}{{else}}{{probe}}{{/attempt}}`
		tpl := raymond.MustParse(source)
		tpl.RegisterPartialTemplate("outer", outer)
		tpl.RegisterPartialTemplate("inner", inner)
		tpl.RegisterHelper("explode", newFailingHelper())
		errFallback := errors.New("fallback boom")
		tpl.RegisterHelper("fallbackBoom", func() string { panic(errFallback) })

		var failure *raymond.RenderFailure
		tpl.RegisterHelper("probe", func(o *raymond.Options) string {
			failure, _ = o.Data("failure").(*raymond.RenderFailure)
			return "outerfb"
		})

		got, err := tpl.Exec(nil)
		if err != nil {
			t.Fatalf("unexpected error: %v", err)
		}
		if got != "outerfb" {
			t.Fatalf("got %q want outerfb", got)
		}
		if len(failure.Partials) != 0 {
			t.Fatalf("fallback failure must not carry the body partial chain, got %v", failure.Partials)
		}
		if !errors.Is(failure.Cause, errFallback) {
			t.Fatalf("cause %v is not the fallback error", failure.Cause)
		}
	})

	t.Run("partial entered by fallback is attributed to the fallback failure", func(t *testing.T) {
		bodyPartial := raymond.MustParse(`{{explode}}`)
		fbPartial := raymond.MustParse("fb line one\n{{fallbackBoom}}")

		source := "root\n{{#attempt}}{{#attempt}}{{> bodyP}}{{else}}{{> fbP}}{{/attempt}}{{else}}{{probe}}{{/attempt}}"
		tpl := raymond.MustParse(source)
		tpl.RegisterPartialTemplate("bodyP", bodyPartial)
		tpl.RegisterPartialTemplate("fbP", fbPartial)
		tpl.RegisterHelper("explode", newFailingHelper())
		errFallback := errors.New("fallback boom")
		tpl.RegisterHelper("fallbackBoom", func() string { panic(errFallback) })

		var failure *raymond.RenderFailure
		tpl.RegisterHelper("probe", func(o *raymond.Options) string {
			failure, _ = o.Data("failure").(*raymond.RenderFailure)
			return "outerfb"
		})

		if _, err := tpl.Exec(nil); err != nil {
			t.Fatalf("unexpected error: %v", err)
		}
		if len(failure.Partials) != 1 || failure.Partials[0] != "fbP" {
			t.Fatalf("got partials %v want [fbP]", failure.Partials)
		}
		if failure.Line != 2 {
			t.Fatalf("got line %d want fbP line 2", failure.Line)
		}
		if !errors.Is(failure.Cause, errFallback) {
			t.Fatalf("cause %v is not the fallback error", failure.Cause)
		}
	})

	t.Run("failure binding is restored after the block", func(t *testing.T) {
		source := `{{#attempt}}{{explode}}{{else}}{{probe}}{{/attempt}}-{{after}}`
		tpl := raymond.MustParse(source)
		tpl.RegisterHelper("explode", newFailingHelper())
		tpl.RegisterHelper("probe", func(o *raymond.Options) string {
			if o.Data("failure") == nil {
				t.Error("failure must be bound inside the fallback")
			}
			return "fb"
		})
		tpl.RegisterHelper("after", func(o *raymond.Options) string {
			if o.Data("failure") != nil {
				t.Error("failure must not stay bound after leaving the fallback")
			}
			return "end"
		})

		got, err := tpl.Exec(nil)
		if err != nil {
			t.Fatalf("unexpected error: %v", err)
		}
		if want := `fb-end`; got != want {
			t.Fatalf("got %q want %q", got, want)
		}
	})

	t.Run("nested fallback restores previous failure binding", func(t *testing.T) {
		source := `{{#attempt}}{{outerBoom}}{{else}}O:{{#attempt}}{{innerBoom}}{{else}}I:{{probeInner}}{{/attempt}}:{{probeOuter}}{{/attempt}}`
		tpl := raymond.MustParse(source)
		errOuter := errors.New("outer boom")
		errInner := errors.New("inner boom")
		tpl.RegisterHelper("outerBoom", func() string { panic(errOuter) })
		tpl.RegisterHelper("innerBoom", func() string { panic(errInner) })
		tpl.RegisterHelper("probeInner", func(o *raymond.Options) string {
			f, _ := o.Data("failure").(*raymond.RenderFailure)
			if f == nil || !errors.Is(f.Cause, errInner) {
				t.Error("inner fallback must see the inner failure")
			}
			return "i"
		})
		tpl.RegisterHelper("probeOuter", func(o *raymond.Options) string {
			f, _ := o.Data("failure").(*raymond.RenderFailure)
			if f == nil || !errors.Is(f.Cause, errOuter) {
				t.Error("outer fallback must see the outer failure again after inner block")
			}
			return "o"
		})

		got, err := tpl.Exec(nil)
		if err != nil {
			t.Fatalf("unexpected error: %v", err)
		}
		if want := `O:I:i:o`; got != want {
			t.Fatalf("got %q want %q", got, want)
		}
	})

	t.Run("concurrent renders of one pre-parsed template", func(t *testing.T) {
		page := raymond.MustParse(`{{#each rows}}{{#attempt}}{{> rowCard}}{{else}}row {{@index}}:{{name}} ok{{/attempt}};{{/each}}`)
		// all partials are parsed up front, as required for concurrent use
		page.RegisterPartialTemplate("rowCard", raymond.MustParse(`{{explode}}`))
		page.RegisterHelper("explode", newFailingHelper())

		card := raymond.MustParse(`{{#attempt}}{{name}}-{{explode}}{{else}}fb:{{name}}{{/attempt}}`)
		card.RegisterHelper("explode", newFailingHelper())

		const goroutines = 32
		var wg sync.WaitGroup
		errs := make(chan error, goroutines)
		wg.Add(goroutines)
		for i := 0; i < goroutines; i++ {
			go func(i int) {
				defer wg.Done()

				got, err := page.Exec(map[string]interface{}{
					"rows": []map[string]string{{"name": "a"}, {"name": "b"}},
				})
				if err != nil {
					errs <- err
					return
				}
				if want := `row 0:a ok;row 1:b ok;`; got != want {
					errs <- fmt.Errorf("page goroutine %d: got %q want %q", i, got, want)
					return
				}

				cardGot, cardErr := card.Exec(map[string]interface{}{"name": "z"})
				if cardErr != nil {
					errs <- cardErr
					return
				}
				if cardGot != "fb:z" {
					errs <- fmt.Errorf("card goroutine %d: got %q want fb:z", i, cardGot)
				}
			}(i)
		}
		wg.Wait()
		close(errs)
		for err := range errs {
			t.Error(err)
		}
	})
}

// Example_attemptBlock shows an optional card rendering inside its fallback
// area without giving up the whole page.
func Example_attemptBlock() {
	tpl := raymond.MustParse(`{{#each cards}}<div>{{#attempt}}{{> card}}{{else}}unavailable ({{@failure.Message}}){{/attempt}}</div>{{/each}}`)
	tpl.RegisterPartialTemplate("card", raymond.MustParse(`{{title}}`))

	out, err := tpl.Exec(map[string]interface{}{
		"cards": []map[string]string{{"title": "hello"}, {"title": "world"}},
	})
	if err != nil {
		fmt.Println(err)
		return
	}
	fmt.Println(out)
	// Output: <div>hello</div><div>world</div>
}
