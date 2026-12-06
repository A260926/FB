package render

import (
	"errors"
	"fmt"
	"net/http"
	"os"
	"path/filepath"
	"strings"
	"sync"
	"testing"
)

// TestDevelopmentPerRequestRecompileFallback exercises the no-watcher
// development fallback (in-memory FileSystem cannot provide real watch
// directories): every HTML request rebuilds the generation, a broken snapshot
// keeps serving the last good one, and fixing the snapshot heals on the next
// request — all driven explicitly, with no watcher timing involved.
func TestDevelopmentPerRequestRecompileFallback(t *testing.T) {
	m := newMemFS()
	if err := seedMemFSFromDir(m, "root", "testdata/pagescopes"); err != nil {
		t.Fatalf("seed memfs: %v", err)
	}

	o := pageScopeOptions(m, "root")
	o.IsDevelopment = true

	r, err := NewWithError(o)
	expectNil(t, err)

	// No real directory was watchable, so the per-request fallback is active.
	r.lock.RLock()
	hasWatcher := r.hasWatcher
	r.lock.RUnlock()
	expect(t, hasWatcher, false)

	_, goodBody, goodErr := doHTML(t, r, homePageName, "gophers")
	expectNil(t, goodErr)

	m.Write("root/pages/home/index.tmpl", `{{define "content"}}{{ if }}{{end}}`)

	// The broken snapshot must not replace the last good generation: the
	// request recompiles, records a readable compile error, and still serves
	// the previous generation rather than a 500.
	code, body, renderErr := doHTML(t, r, homePageName, "gophers")
	expectNil(t, renderErr)
	expect(t, code, http.StatusOK)
	expect(t, body, goodBody)
	expectNotNil(t, r.CompileError())

	_, stillGood, stillErr := doHTML(t, r, aboutPageName, "gophers")
	expectNil(t, stillErr)
	expect(t, stillGood, expectedAboutPage())

	m.Write("root/pages/home/index.tmpl", `{{define "content"}}<p>home fixed {{.}}</p>{{end}}
<main>{{template "content" .}}</main>`)

	_, healed, healedErr := doHTML(t, r, homePageName, "gophers")
	expectNil(t, healedErr)

	if !strings.Contains(healed, "home fixed gophers") {
		t.Errorf("per-request recompile did not pick up the fix: %q", healed)
	}

	expectNil(t, r.CompileError())
}

// TestDevelopmentWatcherKeepsStableGeneration uses a real on-disk directory so
// a watcher is available: requests must not rebuild generations themselves, and
// an explicit CompileTemplates (the same call the watcher goroutine makes
// after an event) swaps in a complete new generation atomically.
func TestDevelopmentWatcherKeepsStableGeneration(t *testing.T) {
	dir := t.TempDir()

	if err := seedOnDisk(dir, "testdata/pagescopes"); err != nil {
		t.Fatalf("seed temp dir: %v", err)
	}

	r, err := NewWithError(Options{
		Directory:     dir,
		Layout:        "layout",
		IsDevelopment: true,
		PageScopes: []PageScope{
			{RelativePath: "pages/home", Entry: "index"},
			{RelativePath: "pages/about", Entry: "index"},
		},
	})
	expectNil(t, err)
	defer func() { _ = r.Close() }()

	r.lock.RLock()
	hasWatcher := r.hasWatcher
	r.lock.RUnlock()
	expect(t, hasWatcher, true)

	first := r.currentTemplateSet()

	for i := 0; i < 5; i++ {
		_, _, renderErr := doHTML(t, r, homePageName, "gophers")
		expectNil(t, renderErr)
	}

	if r.currentTemplateSet() != first {
		t.Fatalf("requests must not rebuild generations while a watcher is active")
	}

	// Simulate exactly what the watcher goroutine does after one event.
	homeFile := filepath.Join(dir, "pages/home/index.tmpl")
	if writeErr := os.WriteFile(homeFile, []byte(`{{define "content"}}<p>watched {{.}}</p>{{end}}
<main>{{template "content" .}}</main>`), 0o644); writeErr != nil {
		t.Fatalf("write watched file: %v", writeErr)
	}

	expectNil(t, r.CompileTemplates())

	if r.currentTemplateSet() == first {
		t.Fatalf("explicit recompile must publish a new generation")
	}

	_, body, renderErr := doHTML(t, r, homePageName, "gophers")
	expectNil(t, renderErr)

	if !strings.Contains(body, "watched gophers") {
		t.Errorf("new generation not served after watcher-style recompile: %q", body)
	}

	// A broken event leaves the good generation in place.
	if writeErr := os.WriteFile(homeFile, []byte(`{{ if }}`), 0o644); writeErr != nil {
		t.Fatalf("corrupt watched file: %v", writeErr)
	}

	expectNotNil(t, r.CompileTemplates())
	expect(t, r.currentTemplateSet() != first, true)

	_, body, renderErr = doHTML(t, r, homePageName, "gophers")
	expectNil(t, renderErr)

	if !strings.Contains(body, "watched gophers") {
		t.Errorf("broken recompile must keep the previous good generation, got: %q", body)
	}
}

// seedOnDisk copies a fixture tree into a destination directory.
func seedOnDisk(dst, src string) error {
	return filepath.Walk(src, func(filePath string, info os.FileInfo, err error) error {
		if err != nil {
			return err
		}

		if info.IsDir() {
			return nil
		}

		rel, err := filepath.Rel(src, filePath)
		if err != nil {
			return err
		}

		target := filepath.Join(dst, rel)
		if err := os.MkdirAll(filepath.Dir(target), 0o755); err != nil {
			return err
		}

		content, err := os.ReadFile(filePath)
		if err != nil {
			return err
		}

		return os.WriteFile(target, content, 0o644)
	})
}

// TestConcurrentCompileAndRender interleaves compilations (alternating good
// and broken snapshots) with concurrent renders. Every render must observe one
// complete generation, never a partially built one.
func TestConcurrentCompileAndRender(t *testing.T) {
	m := newMemFS()
	if err := seedMemFSFromDir(m, "root", "testdata/pagescopes"); err != nil {
		t.Fatalf("seed memfs: %v", err)
	}

	r, err := NewWithError(func() Options {
		o := pageScopeOptions(m, "root")
		// Runtime recompilation concurrent with renders requires the real
		// mutex lock (the default lock-free mode assumes construction-time
		// only template sets).
		o.UseMutexLock = true

		return o
	}())
	expectNil(t, err)

	goodHome, readErr := os.ReadFile("testdata/pagescopes/pages/home/index.tmpl")
	if readErr != nil {
		t.Fatalf("read fixture: %v", readErr)
	}

	const rounds = 50

	var wg sync.WaitGroup

	wg.Add(1)

	go func() {
		defer wg.Done()

		for i := 0; i < rounds; i++ {
			if i%2 == 0 {
				m.Write("root/pages/home/index.tmpl", string(goodHome))
			} else {
				m.Write("root/pages/home/index.tmpl", `{{ if }}`)
			}

			_ = r.CompileTemplates()
		}

		m.Write("root/pages/home/index.tmpl", string(goodHome))
		_ = r.CompileTemplates()
	}()

	for i := 0; i < 8; i++ {
		wg.Add(1)

		go func() {
			defer wg.Done()

			for j := 0; j < rounds; j++ {
				_, body, renderErr := doHTML(t, r, aboutPageName, "gophers")
				if renderErr != nil {
					// A failed compile leaves the previous generation; renders
					// themselves must still succeed against that generation.
					t.Errorf("render failed during concurrent compiles: %v", renderErr)

					return
				}

				if body != expectedAboutPage() {
					t.Errorf("torn generation observed: %q", body)

					return
				}
			}
		}()
	}

	wg.Wait()

	expectNil(t, r.CompileError())
}

// TestPageScopesSharedTreeIsolation verifies page define blocks never leak
// into the shared tree or into the sibling page tree.
func TestPageScopesSharedTreeIsolation(t *testing.T) {
	r := New(pageScopeOptions(&LocalFileSystem{}, "testdata/pagescopes"))

	set := r.currentTemplateSet()
	if set == nil || !set.scoped {
		t.Fatalf("expected a published scoped generation")
	}

	// The shared tree only knows shared templates: page blocks must not leak.
	if set.shared.Lookup("content") != nil {
		t.Errorf("page-level content define leaked into the shared tree")
	}

	if set.shared.Lookup("widget") != nil {
		t.Errorf("page-level widget define leaked into the shared tree")
	}

	homeTree := set.pages[homePageName]
	aboutTree := set.pages[aboutPageName]

	if homeTree == aboutTree {
		t.Fatalf("pages must use independent cloned trees")
	}

	if homeTree.Lookup("pages/about/widget") != nil {
		t.Errorf("about's local widget is visible inside the home tree")
	}

	if aboutTree.Lookup("pages/home/widget") != nil {
		t.Errorf("home's local widget is visible inside the about tree")
	}

	// Both pages still see every shared template.
	for _, name := range []string{"layout", "alt_layout", "partials/head", "partials/brand", "partials/foot"} {
		if homeTree.Lookup(name) == nil || aboutTree.Lookup(name) == nil {
			t.Errorf("shared template %q missing from a page tree", name)
		}
	}
}

// TestStartupMissingDirectoryReturnsError covers a missing template directory
// at first startup: readable error, no panic, no blank 200.
func TestStartupMissingDirectoryReturnsError(t *testing.T) {
	missing := filepath.Join(t.TempDir(), "does-not-exist")

	r, err := NewWithError(Options{Directory: missing})
	expectNotNil(t, err)

	var compileErr *ErrTemplateCompile
	if !errors.As(err, &compileErr) {
		t.Errorf("expected ErrTemplateCompile, got %T: %v", err, err)
	}

	code, body, renderErr := doHTML(t, r, "anything", nil)
	expectNotNil(t, renderErr)
	expect(t, code, http.StatusInternalServerError)

	if strings.TrimSpace(body) == "" {
		t.Errorf("missing directory must not produce a blank response")
	}
}

// TestScopeNameNormalization covers relative naming hygiene for configured
// scope paths and entries across OS-specific separators.
func TestScopeNameNormalization(t *testing.T) {
	cases := map[string]string{
		"pages/home":      "pages/home",
		"./pages/home":    "pages/home",
		"/pages/home/":    "pages/home",
		`pages\home`:      "pages/home",
		"  pages/home  ":  "pages/home",
		"pages/./home":    "pages/home",
		"pages/home/../x": "pages/x",
	}

	for input, want := range cases {
		if got := normalizeScopeName(input); got != want {
			t.Errorf("normalizeScopeName(%q) = %q, want %q", input, got, want)
		}
	}
}

// TestScopeConfigurationValidation rejects invalid scope declarations before
// any template is published.
func TestScopeConfigurationValidation(t *testing.T) {
	m := newMemFS()
	m.Write("root/layout.tmpl", `{{yield}}`)
	m.Write("root/pages/home/index.tmpl", `home`)

	invalid := [][]PageScope{
		{{RelativePath: "", Entry: "index"}},
		{{RelativePath: "pages/home", Entry: ""}},
		{{RelativePath: "../escape", Entry: "index"}},
		{
			{RelativePath: "pages/home", Entry: "index"},
			{RelativePath: "pages/home", Entry: "index"},
		},
	}

	for i, scopes := range invalid {
		_, err := NewWithError(Options{
			Directory:  "root",
			FileSystem: m,
			Layout:     "layout",
			PageScopes: scopes,
		})

		if err == nil {
			t.Errorf("case %d: expected validation error for %#v", i, scopes)
		}
	}
}

// TestAssetReadFailureKeepsPreviousGeneration verifies loader errors are
// treated like any other compile failure and never publish a partial set.
func TestAssetReadFailureKeepsPreviousGeneration(t *testing.T) {
	contents := map[string][]byte{
		"root/layout.tmpl":           []byte(`{{yield}}`),
		"root/pages/home/index.tmpl": []byte(`<main>home</main>`),
	}

	names := func() []string {
		out := make([]string, 0, len(contents))
		for name := range contents {
			out = append(out, name)
		}

		return out
	}

	failReads := false

	r, err := NewWithError(Options{
		Directory: "root",
		Layout:    "layout",
		PageScopes: []PageScope{
			{RelativePath: "pages/home", Entry: "index"},
		},
		Asset: func(name string) ([]byte, error) {
			if failReads {
				return nil, errors.New("asset unavailable: " + name)
			}

			body, ok := contents[name]
			if !ok {
				return nil, errors.New("missing asset " + name)
			}

			return body, nil
		},
		AssetNames: names,
	})
	expectNil(t, err)

	_, bodyBefore, renderErr := doHTML(t, r, "pages/home/index", nil)
	expectNil(t, renderErr)
	expect(t, strings.Contains(bodyBefore, "<main>home</main>"), true)

	failReads = true
	expectNotNil(t, r.CompileTemplates())
	expectNotNil(t, r.CompileError())

	_, bodyAfter, renderErr := doHTML(t, r, "pages/home/index", nil)
	expectNil(t, renderErr)
	expect(t, bodyAfter, bodyBefore)

	failReads = false
	expectNil(t, r.CompileTemplates())
	expectNil(t, r.CompileError())
}

// TestErrTemplateCompileWrapping covers the readable error type, including the
// no-source formatting branch and Unwrap-based error inspection.
func TestErrTemplateCompileWrapping(t *testing.T) {
	base := errors.New("boom")

	withSource := &ErrTemplateCompile{Source: "pages/home/index", Err: base}
	if withSource.Error() != "template pages/home/index: boom" {
		t.Errorf("unexpected error text: %q", withSource.Error())
	}

	if !errors.Is(withSource, base) {
		t.Errorf("errors.Is must reach the wrapped error")
	}

	var target *ErrTemplateCompile
	if !errors.As(fmt.Errorf("wrapped: %w", withSource), &target) {
		t.Errorf("errors.As must find ErrTemplateCompile through wrapping")
	}

	noSource := &ErrTemplateCompile{Err: base}
	if noSource.Error() != "boom" {
		t.Errorf("empty source must render the underlying error, got: %q", noSource.Error())
	}
}

// TestCloseIsIdempotentAndSafeWithoutWatcher verifies Close works with and
// without an active watcher and can be called repeatedly.
func TestCloseIsIdempotentAndSafeWithoutWatcher(t *testing.T) {
	m := newMemFS()
	m.Write("root/page.tmpl", `page`)

	r, err := NewWithError(Options{Directory: "root", FileSystem: m})
	expectNil(t, err)

	// No development mode, so no watcher exists.
	expectNil(t, r.Close())
	expectNil(t, r.Close())

	// After Close, manual recompilation is a no-op rather than starting work.
	m.Write("root/other.tmpl", `other`)
	expectNil(t, r.CompileTemplates())

	if r.TemplateLookup("other") != nil {
		t.Errorf("CompileTemplates must stay a no-op after Close")
	}
}

// TestCloseStopsWatcherLifecycle verifies a development-mode Render closes its
// watcher and stops accepting watcher-driven recompiles.
func TestCloseStopsWatcherLifecycle(t *testing.T) {
	dir := t.TempDir()

	if err := seedOnDisk(dir, "testdata/pagescopes"); err != nil {
		t.Fatalf("seed temp dir: %v", err)
	}

	r, err := NewWithError(Options{
		Directory:     dir,
		Layout:        "layout",
		IsDevelopment: true,
		PageScopes: []PageScope{
			{RelativePath: "pages/home", Entry: "index"},
			{RelativePath: "pages/about", Entry: "index"},
		},
	})
	expectNil(t, err)

	r.lock.RLock()
	watcher := r.watcher
	r.lock.RUnlock()

	if watcher == nil {
		t.Fatalf("expected a development-mode watcher")
	}

	expectNil(t, r.Close())

	r.lock.RLock()
	expect(t, r.watcher == nil, true)
	expect(t, r.hasWatcher, false)
	r.lock.RUnlock()

	expectNil(t, r.Close())
}
