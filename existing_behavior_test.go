package render

import (
	"errors"
	"html/template"
	"net/http/httptest"
	"os"
	"path/filepath"
	"testing"
)

// Existing HTML behavior only. No HTMLContext or ContextFuncs implementation.
func TestBaselineHTMLSources(t *testing.T) {
	for _, source := range []string{"directory", "asset"} {
		t.Run(source, func(t *testing.T) {
			files := map[string]string{
				"page.tmpl":         "{{greet .}}",
				"layout.tmpl":       "L[{{yield}}|{{partial \"summary\"}}|{{current}}]",
				"summary-page.tmpl": "S:{{.}}",
			}
			dir := t.TempDir()
			for name, body := range files {
				if err := os.WriteFile(filepath.Join(dir, name), []byte(body), 0600); err != nil {
					t.Fatal(err)
				}
			}
			opt := Options{Directory: dir, Layout: "layout", Funcs: []template.FuncMap{{"greet": func(s string) string { return "hi:" + s }}}}
			if source == "asset" {
				opt.Directory = "views"
				opt.AssetNames = func() []string { return []string{"views/page.tmpl", "views/layout.tmpl", "views/summary-page.tmpl"} }
				opt.Asset = func(name string) ([]byte, error) {
					body, ok := files[filepath.Base(name)]
					if !ok {
						return nil, errors.New("missing asset")
					}
					return []byte(body), nil
				}
			}
			r := New(opt)
			check := func(value string, options []HTMLOptions, want string) {
				t.Helper()
				w := httptest.NewRecorder()
				if err := r.HTML(w, 201, "page", value, options...); err != nil {
					t.Fatal(err)
				}
				if w.Code != 201 || w.Body.String() != want {
					t.Fatalf("got %d %q want %q", w.Code, w.Body.String(), want)
				}
			}
			check("one", nil, "L[hi:one|S:one|page]")
			check("two", []HTMLOptions{{Funcs: template.FuncMap{"greet": func(s string) string { return "override:" + s }}}}, "L[override:two|S:two|page]")
			check("three", nil, "L[hi:three|S:three|page]")
			// Record an html/template constraint without requiring it to remain a defect.
			_, cloneErr := r.templates.Clone()
			t.Logf("BASELINE %s layout=ok partial=ok current=page per_call=isolated_sequential clone_after_execute_error=%t", source, cloneErr != nil)
		})
	}
}

func TestBaselineHTMLFailureBuffer(t *testing.T) {
	for _, disabled := range []bool{false, true} {
		r := New(Options{
			Directory:                 "views",
			DisableHTTPErrorRendering: disabled,
			AssetNames:                func() []string { return []string{"views/page.tmpl"} },
			Asset:                     func(string) ([]byte, error) { return []byte("partial-page{{fail}}"), nil },
			Funcs:                     []template.FuncMap{{"fail": func() (string, error) { return "", errors.New("fixture-sentinel") }}},
		})
		w := httptest.NewRecorder()
		err := r.HTML(w, 202, "page", nil)
		if err == nil {
			t.Fatal("missing template error")
		}
		if disabled {
			if w.Body.Len() != 0 || w.Result().StatusCode != 200 {
				t.Fatalf("disabled error wrote response: %d %q", w.Code, w.Body.String())
			}
		} else if w.Code != 500 {
			t.Fatalf("error status %d", w.Code)
		}
		if len(w.Body.String()) >= len("partial-page") && w.Body.String()[:len("partial-page")] == "partial-page" {
			t.Fatal("partial page leaked")
		}
	}
	t.Log("BASELINE template_failure buffered_prefix=discarded automatic_error=500 disabled_error=empty")
}
