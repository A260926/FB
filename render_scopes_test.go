package render

import (
	"errors"
	"html/template"
	"net/http"
	"net/http/httptest"
	"strings"
	"sync"
	"testing"
)

// pageScopeOptions builds the standard two-scope configuration used by the
// fixture-based tests.
func pageScopeOptions(fs FileSystem, directory string) Options {
	return Options{
		Directory:  directory,
		FileSystem: fs,
		Layout:     "layout",
		PageScopes: []PageScope{
			{RelativePath: "pages/home", Entry: "index"},
			{RelativePath: "pages/about", Entry: "index"},
		},
	}
}

const (
	homePageName  = "pages/home/index"
	aboutPageName = "pages/about/index"
)

func expectedHomePage() string {
	return strings.Join([]string{
		`<header><b>brand</b> head gophers</header>`,
		`<div class="layout">`,
		``,
		``,
		`<main><p>home content gophers</p></main>`,
		``,
		`<aside><nav>home sidebar</nav></aside>`,
		`<span>home widget</span>`,
		`</div>`,
		`<footer>foot</footer>`,
		``,
	}, "\n")
}

func expectedAboutPage() string {
	return strings.Join([]string{
		`<header><b>brand</b> head gophers</header>`,
		`<div class="layout">`,
		``,
		``,
		`<main><p>about content gophers</p></main>`,
		``,
		`<aside><nav>about sidebar</nav></aside>`,
		`<span>about widget</span>`,
		`</div>`,
		`<footer>foot</footer>`,
		``,
	}, "\n")
}

// doHTML executes one HTML request and returns the recorder status, body and
// the renderer's error.
func doHTML(t *testing.T, r *Render, name string, binding interface{}) (int, string, error) {
	t.Helper()

	var renderErr error

	res := httptest.NewRecorder()
	req, err := http.NewRequestWithContext(ctx, http.MethodGet, "/x", nil)
	if err != nil {
		t.Fatalf("request: %v", err)
	}

	http.HandlerFunc(func(w http.ResponseWriter, _ *http.Request) {
		renderErr = r.HTML(w, http.StatusOK, name, binding)
	}).ServeHTTP(res, req)

	return res.Code, res.Body.String(), renderErr
}

// TestPageScopesRenderBothPages verifies that two pages defining the same
// "content", "sidebar" and "widget" blocks each render their own definitions
// through one shared layout, including nested shared partials.
func TestPageScopesRenderBothPages(t *testing.T) {
	r := New(pageScopeOptions(&LocalFileSystem{}, "testdata/pagescopes"))

	homeCode, homeBody, homeErr := doHTML(t, r, homePageName, "gophers")
	expectNil(t, homeErr)
	expect(t, homeCode, http.StatusOK)
	expect(t, homeBody, expectedHomePage())

	aboutCode, aboutBody, aboutErr := doHTML(t, r, aboutPageName, "gophers")
	expectNil(t, aboutErr)
	expect(t, aboutCode, http.StatusOK)
	expect(t, aboutBody, expectedAboutPage())

	// Re-rendering in either order must keep the outputs stable: the page
	// compiled second must not have overridden the first page's defines.
	homeCode, homeBody, homeErr = doHTML(t, r, homePageName, "gophers")
	expectNil(t, homeErr)
	expect(t, homeCode, http.StatusOK)
	expect(t, homeBody, expectedHomePage())
}

// TestPageScopesTemplateLookup checks local templates resolve inside their
// page tree while shared templates resolve globally, and a local name never
// leaks into the other page's tree.
func TestPageScopesTemplateLookup(t *testing.T) {
	r := New(pageScopeOptions(&LocalFileSystem{}, "testdata/pagescopes"))

	homeTree := r.TemplateLookup(homePageName)
	aboutTree := r.TemplateLookup(aboutPageName)
	if homeTree == nil || aboutTree == nil {
		t.Fatalf("page entry templates must be lookup-able")
	}

	if homeTree == aboutTree {
		t.Fatalf("the two pages must be compiled into separate trees")
	}

	// Local partials are only visible inside their own page.
	if homeTree.Lookup("pages/home/widget") == nil {
		t.Errorf("home widget missing from its own page tree")
	}

	if homeTree.Lookup("pages/about/widget") != nil {
		t.Errorf("about widget leaked into the home page tree")
	}

	// Shared templates are visible in every page tree and via the shared set.
	if r.TemplateLookup("layout") == nil {
		t.Errorf("shared layout not lookup-able")
	}

	if r.TemplateLookup("partials/brand") == nil {
		t.Errorf("shared nested partial not lookup-able")
	}

	if r.TemplateLookup("does/not/exist") != nil {
		t.Errorf("unknown template should resolve to nil")
	}
}

// TestPageScopesAssetNaming verifies the Asset callback follows the same
// relative naming rules as the directory loader and produces identical output.
func TestPageScopesAssetNaming(t *testing.T) {
	fs := newMemFS()
	if err := seedMemFSFromDir(fs, "testdata/pagescopes", "testdata/pagescopes"); err != nil {
		t.Fatalf("seed memfs: %v", err)
	}

	var names []string
	contents := make(map[string]string)

	fs.mu.RLock()
	for name, content := range fs.files {
		names = append(names, name)
		contents[name] = string(content)
	}
	fs.mu.RUnlock()

	r := New(Options{
		Directory: "testdata/pagescopes",
		Layout:    "layout",
		PageScopes: []PageScope{
			{RelativePath: "pages/home", Entry: "index"},
			{RelativePath: "pages/about", Entry: "index"},
		},
		Asset: func(name string) ([]byte, error) {
			body, ok := contents[name]
			if !ok {
				return nil, errors.New("missing asset " + name)
			}

			return []byte(body), nil
		},
		AssetNames: func() []string { return names },
	})

	_, homeBody, homeErr := doHTML(t, r, homePageName, "gophers")
	expectNil(t, homeErr)
	expect(t, homeBody, expectedHomePage())

	_, aboutBody, aboutErr := doHTML(t, r, aboutPageName, "gophers")
	expectNil(t, aboutErr)
	expect(t, aboutBody, expectedAboutPage())
}

// TestPageScopesEmbedFS verifies embedded filesystems use the same relative
// naming and scoping rules.
func TestPageScopesEmbedFS(t *testing.T) {
	r := New(pageScopeOptions(&EmbedFileSystem{FS: EmbedFixtures}, "testdata/pagescopes"))

	_, body, err := doHTML(t, r, homePageName, "gophers")
	expectNil(t, err)
	expect(t, body, expectedHomePage())

	_, body, err = doHTML(t, r, aboutPageName, "gophers")
	expectNil(t, err)
	expect(t, body, expectedAboutPage())
}

// TestPageScopesBlockFallbackAndLayoutOverride covers the shared {{block}}
// fallback when a page does not override it and per-call layout overrides.
func TestPageScopesBlockFallbackAndLayoutOverride(t *testing.T) {
	m := newMemFS()
	if err := seedMemFSFromDir(m, "root", "testdata/pagescopes"); err != nil {
		t.Fatalf("seed memfs: %v", err)
	}

	// A third page that defines no sidebar: the shared block fallback must be
	// rendered instead. It still provides its own widget so the full layout
	// executes successfully.
	m.Write("root/pages/plain/index.tmpl", `{{define "widget"}}<span>plain widget</span>{{end}}
<main>plain page</main>`)

	r, err := NewWithError(Options{
		Directory:  "root",
		FileSystem: m,
		Layout:     "layout",
		PageScopes: []PageScope{
			{RelativePath: "pages/home", Entry: "index"},
			{RelativePath: "pages/about", Entry: "index"},
			{RelativePath: "pages/plain", Entry: "index"},
		},
	})
	expectNil(t, err)

	_, body, renderErr := doHTML(t, r, "pages/plain/index", nil)
	expectNil(t, renderErr)

	if !strings.Contains(body, "<aside>fallback sidebar</aside>") {
		t.Errorf("expected shared block fallback, got: %q", body)
	}

	if !strings.Contains(body, "<span>plain widget</span>") {
		t.Errorf("expected the page-local widget, got: %q", body)
	}

	// Per-call layout override uses another shared layout.
	code, body, renderErr := doHTMLOptions(t, r, homePageName, "gophers", HTMLOptions{Layout: "alt_layout"})
	expectNil(t, renderErr)
	expect(t, code, http.StatusOK)
	expect(t, strings.Contains(body, "ALT HEAD"), true)
	expect(t, strings.Contains(body, "ALT FOOT"), true)
}

// doHTMLOptions executes an HTML call with per-call HTMLOptions.
func doHTMLOptions(t *testing.T, r *Render, name string, binding interface{}, opt HTMLOptions) (int, string, error) {
	t.Helper()

	var renderErr error

	res := httptest.NewRecorder()
	req, reqErr := http.NewRequestWithContext(ctx, http.MethodGet, "/x", nil)
	if reqErr != nil {
		t.Fatalf("request: %v", reqErr)
	}

	http.HandlerFunc(func(w http.ResponseWriter, _ *http.Request) {
		renderErr = r.HTML(w, http.StatusOK, name, binding, opt)
	}).ServeHTTP(res, req)

	return res.Code, res.Body.String(), renderErr
}

// TestPageScopesDuplicateDefineRejected ensures two local files inside one
// scope cannot silently override one another's define block.
func TestPageScopesDuplicateDefineRejected(t *testing.T) {
	m := newMemFS()
	if err := seedMemFSFromDir(m, "root", "testdata/pagescopes"); err != nil {
		t.Fatalf("seed memfs: %v", err)
	}

	m.Write("root/pages/home/extra.tmpl", `{{define "widget"}}<span>intruder</span>{{end}}`)

	r, err := NewWithError(pageScopeOptions(m, "root"))
	expectNotNil(t, err)

	var compileErr *ErrTemplateCompile
	if !errors.As(err, &compileErr) {
		t.Fatalf("expected ErrTemplateCompile, got %T: %v", err, err)
	}

	if !strings.Contains(err.Error(), "duplicate template definition") {
		t.Errorf("error must mention the duplicate definition: %v", err)
	}

	if !strings.Contains(err.Error(), "widget") {
		t.Errorf("error must name the conflicting block: %v", err)
	}

	// No generation was ever published: rendering must fail readably instead
	// of panicking or returning an empty 200.
	if r.CompileError() == nil {
		t.Errorf("CompileError must retain the startup failure")
	}

	code, body, renderErr := doHTML(t, r, homePageName, "gophers")
	expectNotNil(t, renderErr)
	expect(t, code, http.StatusInternalServerError)
	if !errors.Is(renderErr, ErrNoTemplatesAvailable) {
		t.Errorf("expected ErrNoTemplatesAvailable, got %v", renderErr)
	}

	if !strings.Contains(body, "no templates are available") {
		t.Errorf("response body must be readable, got: %q", body)
	}
}

// TestPageScopesSyntaxErrorKeepsPreviousGeneration replays a broken update
// against a controllable filesystem: every page must keep serving the previous
// generation while the compile error stays readable, then recover.
func TestPageScopesSyntaxErrorKeepsPreviousGeneration(t *testing.T) {
	m := newMemFS()
	if err := seedMemFSFromDir(m, "root", "testdata/pagescopes"); err != nil {
		t.Fatalf("seed memfs: %v", err)
	}

	// Development mode without a real watcher: each request recompiles, but
	// the update is still replayed explicitly so the test never depends on
	// filesystem event timing.
	r, err := NewWithError(func() Options {
		o := pageScopeOptions(m, "root")
		o.IsDevelopment = true

		return o
	}())
	expectNil(t, err)

	// Baseline generation is available to both pages.
	_, homeBefore, homeErr := doHTML(t, r, homePageName, "gophers")
	expectNil(t, homeErr)
	_, aboutBefore, aboutErr := doHTML(t, r, aboutPageName, "gophers")
	expectNil(t, aboutErr)

	// Replay a broken update: syntax error in one page.
	m.Write("root/pages/home/index.tmpl", `{{define "content"}}{{ if }}{{end}}`)

	compileErr := r.CompileTemplates()
	expectNotNil(t, compileErr)

	if !strings.Contains(compileErr.Error(), "pages/home/index") {
		t.Errorf("compile error must identify the broken source: %v", compileErr)
	}

	if r.CompileError() == nil {
		t.Errorf("CompileError must expose the readable failure")
	}

	// All pages keep serving the previous generation; no request may see a
	// partially compiled mix of new layout and old partials.
	_, homeAfter, homeErr := doHTML(t, r, homePageName, "gophers")
	expectNil(t, homeErr)
	expect(t, homeAfter, homeBefore)

	_, aboutAfter, aboutErr := doHTML(t, r, aboutPageName, "gophers")
	expectNil(t, aboutErr)
	expect(t, aboutAfter, aboutBefore)

	// Replay recovery: a valid new generation is published atomically.
	m.Write("root/pages/home/index.tmpl", `{{define "content"}}<p>home fixed {{.}}</p>{{end}}
<main>{{template "content" .}}</main>`)
	expectNil(t, r.CompileTemplates())
	expectNil(t, r.CompileError())

	_, homeFixed, homeErr := doHTML(t, r, homePageName, "gophers")
	expectNil(t, homeErr)

	if !strings.Contains(homeFixed, "<p>home fixed gophers</p>") {
		t.Errorf("recovered generation must be used, got: %q", homeFixed)
	}

	// The untouched page still renders its own generation-consistent output.
	_, aboutRecovered, aboutErr := doHTML(t, r, aboutPageName, "gophers")
	expectNil(t, aboutErr)
	expect(t, aboutRecovered, aboutBefore)
}

// TestPageScopesDuplicateDefineDuringHotReload keeps the old generation when a
// running system is updated with a cross-file duplicate definition.
func TestPageScopesDuplicateDefineDuringHotReload(t *testing.T) {
	m := newMemFS()
	if err := seedMemFSFromDir(m, "root", "testdata/pagescopes"); err != nil {
		t.Fatalf("seed memfs: %v", err)
	}

	r, err := NewWithError(pageScopeOptions(m, "root"))
	expectNil(t, err)

	_, homeBefore, homeErr := doHTML(t, r, homePageName, "gophers")
	expectNil(t, homeErr)

	m.Write("root/pages/about/extra.tmpl", `{{define "widget"}}<span>intruder</span>{{end}}`)

	if compileErr := r.CompileTemplates(); compileErr == nil {
		t.Errorf("expected duplicate definition error")
	}

	_, homeAfter, homeErr := doHTML(t, r, homePageName, "gophers")
	expectNil(t, homeErr)
	expect(t, homeAfter, homeBefore)

	m.Remove("root/pages/about/extra.tmpl")
	expectNil(t, r.CompileTemplates())
	expectNil(t, r.CompileError())
}

// TestPageScopesMissingLayoutRejected verifies a scope referencing a layout
// that does not exist fails the whole compilation before anything is served.
func TestPageScopesMissingLayoutRejected(t *testing.T) {
	o := pageScopeOptions(&LocalFileSystem{}, "testdata/pagescopes")
	o.Layout = "missing_layout"

	r, err := NewWithError(o)
	expectNotNil(t, err)

	if !strings.Contains(err.Error(), "missing layout") {
		t.Errorf("error must explain the missing layout reference: %v", err)
	}

	if r.TemplateLookup("layout") != nil {
		t.Errorf("no generation should be published after a failed compile")
	}
}

// TestPageScopesMissingEntryRejected verifies a scope whose configured entry
// template does not exist fails compilation with a readable error.
func TestPageScopesMissingEntryRejected(t *testing.T) {
	m := newMemFS()
	m.Write("root/layout.tmpl", `{{yield}}`)
	m.Write("root/pages/home/index.tmpl", `<main>home</main>`)

	_, err := NewWithError(Options{
		Directory:  "root",
		FileSystem: m,
		Layout:     "layout",
		PageScopes: []PageScope{{RelativePath: "pages/home", Entry: "does-not-exist"}},
	})
	expectNotNil(t, err)

	if !strings.Contains(err.Error(), "missing its entry template") {
		t.Errorf("error must explain the missing entry: %v", err)
	}
}

// TestPageScopesEmptyScopeDirectoryRejected covers a scope path without any
// templates.
func TestPageScopesEmptyScopeDirectoryRejected(t *testing.T) {
	m := newMemFS()
	if err := seedMemFSFromDir(m, "root", "testdata/pagescopes"); err != nil {
		t.Fatalf("seed memfs: %v", err)
	}

	o := pageScopeOptions(m, "root")
	o.PageScopes = append(o.PageScopes, PageScope{RelativePath: "pages/ghost", Entry: "index"})

	_, err := NewWithError(o)
	expectNotNil(t, err)

	if !strings.Contains(err.Error(), "contains no templates") {
		t.Errorf("error must explain the empty scope directory: %v", err)
	}
}

// TestStartupCompileFailureReturnsError guarantees the first failed compile is
// returned by NewWithError and never surfaces as a panic or blank 200.
func TestStartupCompileFailureReturnsError(t *testing.T) {
	m := newMemFS()
	m.Write("root/broken.tmpl", `{{ if }}`)

	// New keeps the legacy no-error constructor contract but must not panic.
	r := New(Options{Directory: "root", FileSystem: m})
	expectNotNil(t, r.CompileError())

	code, body, err := doHTML(t, r, "broken", nil)
	expectNotNil(t, err)
	expect(t, code, http.StatusInternalServerError)

	if strings.TrimSpace(body) == "" {
		t.Errorf("failed startup must not produce a blank response")
	}

	if !strings.Contains(body, "no templates are available") {
		t.Errorf("response must explain the failure readably, got: %q", body)
	}

	// NewWithError returns the same underlying failure.
	_, err = NewWithError(Options{Directory: "root", FileSystem: m})
	expectNotNil(t, err)
}

// TestPageScopesConcurrentRender hammers both pages concurrently to verify
// generation consistency and race-free access.
func TestPageScopesConcurrentRender(t *testing.T) {
	r := New(pageScopeOptions(&LocalFileSystem{}, "testdata/pagescopes"))

	const workers = 24

	var wg sync.WaitGroup

	errCh := make(chan error, workers*2)

	for i := 0; i < workers; i++ {
		wg.Add(2)

		go func() {
			defer wg.Done()

			_, body, err := doHTML(t, r, homePageName, "gophers")
			if err != nil {
				errCh <- err

				return
			}

			if body != expectedHomePage() {
				errCh <- errors.New("home output drifted under concurrency")
			}
		}()

		go func() {
			defer wg.Done()

			_, body, err := doHTML(t, r, aboutPageName, "gophers")
			if err != nil {
				errCh <- err

				return
			}

			if body != expectedAboutPage() {
				errCh <- errors.New("about output drifted under concurrency")
			}
		}()
	}

	wg.Wait()
	close(errCh)

	for err := range errCh {
		t.Errorf("concurrent render failure: %v", err)
	}
}

// TestBufferPoolFailureDoesNotLeak verifies a failed render cannot leave its
// half-written buffer in the pool: the failed buffer is returned without ever
// being flushed to the client, and every later request gets a clean buffer.
func TestBufferPoolFailureDoesNotLeak(t *testing.T) {
	m := newMemFS()
	m.Write("root/pages/p/broken.tmpl", `PREFIX-{{boom "kaboom"}}-SUFFIX`)
	m.Write("root/pages/p/clean.tmpl", `CLEAN OUTPUT`)

	r := New(Options{
		Directory:  "root",
		FileSystem: m,
		BufferPool: NewSizedBufferPool(4, 32),
		Funcs: []template.FuncMap{{
			"boom": func(string) (string, error) { return "", errors.New("kaboom") },
		}},
		PageScopes: []PageScope{{RelativePath: "pages/p", Entry: "broken"}},
	})

	// The broken render fills part of a pooled buffer before the helper
	// errors out. The partial content must never reach the response.
	code, body, err := doHTML(t, r, "pages/p/broken", nil)
	expectNotNil(t, err)
	expect(t, code, http.StatusInternalServerError)

	if strings.Contains(body, "PREFIX-") || strings.Contains(body, "SUFFIX") {
		t.Errorf("half-written failed render leaked into the response: %q", body)
	}

	if !strings.Contains(body, "kaboom") {
		t.Errorf("response must carry the readable execution error, got: %q", body)
	}

	// Subsequent renders must never observe the failed page's fragments, even
	// though the same small pooled buffers are reused.
	for i := 0; i < 32; i++ {
		code, body, err = doHTML(t, r, "pages/p/clean", nil)
		expectNil(t, err)
		expect(t, code, http.StatusOK)
		expect(t, body, "CLEAN OUTPUT")
	}
}

// TestLegacyDuplicateDefineKeepsLastWriteWins locks in the historical behavior
// for users that do not enable page scopes: compilation succeeds and the later
// definition wins, exactly like plain html/template.
func TestLegacyDuplicateDefineKeepsLastWriteWins(t *testing.T) {
	m := newMemFS()
	m.Write("root/a.tmpl", `{{define "shared"}}A{{end}}`)
	m.Write("root/b.tmpl", `{{define "shared"}}B{{end}}`)

	r, err := NewWithError(Options{Directory: "root", FileSystem: m})
	expectNil(t, err)

	tmpl := r.TemplateLookup("shared")
	if tmpl == nil {
		t.Fatalf("legacy duplicate define must still compile")
	}

	var b strings.Builder
	if execErr := tmpl.ExecuteTemplate(&b, "shared", nil); execErr != nil {
		t.Fatalf("execute: %v", execErr)
	}

	expect(t, b.String(), "B")
}

// TestPageScopesPartialResolution verifies the layout `partial` helper resolves
// suffixed partials inside the rendering page's own tree, so two pages may use
// the same partial base name without seeing each other's definitions.
func TestPageScopesPartialResolution(t *testing.T) {
	m := newMemFS()
	m.Write("root/layout.tmpl", `{{partial "header"}}|{{yield}}`)
	m.Write("root/pages/home/index.tmpl",
		`{{define "header-pages/home/index"}}HOME HEADER{{end}}home body`)
	m.Write("root/pages/about/index.tmpl",
		`{{define "header-pages/about/index"}}ABOUT HEADER{{end}}about body`)

	r, err := NewWithError(Options{
		Directory:  "root",
		FileSystem: m,
		Layout:     "layout",
		PageScopes: []PageScope{
			{RelativePath: "pages/home", Entry: "index"},
			{RelativePath: "pages/about", Entry: "index"},
		},
	})
	expectNil(t, err)

	_, homeBody, homeErr := doHTML(t, r, homePageName, nil)
	expectNil(t, homeErr)
	expect(t, homeBody, "HOME HEADER|home body")

	_, aboutBody, aboutErr := doHTML(t, r, aboutPageName, nil)
	expectNil(t, aboutErr)
	expect(t, aboutBody, "ABOUT HEADER|about body")

	// The about page's partial must never be reachable from the home tree.
	homeTree := r.TemplateLookup(homePageName)
	if homeTree.Lookup("header-pages/about/index") != nil {
		t.Errorf("about partial leaked into the home page tree")
	}
}

// TestPageScopesRequirePartialsIsolatesMissing checks RequirePartials reports a
// missing partial for the page that lacks it without affecting the sibling page.
func TestPageScopesRequirePartialsIsolatesMissing(t *testing.T) {
	m := newMemFS()
	m.Write("root/layout.tmpl", `{{partial "header"}}{{yield}}`)
	m.Write("root/pages/home/index.tmpl",
		`{{define "header-pages/home/index"}}HOME HEADER{{end}}home body`)
	m.Write("root/pages/about/index.tmpl", `about body`)

	r, err := NewWithError(Options{
		Directory:       "root",
		FileSystem:      m,
		Layout:          "layout",
		RequirePartials: true,
		PageScopes: []PageScope{
			{RelativePath: "pages/home", Entry: "index"},
			{RelativePath: "pages/about", Entry: "index"},
		},
	})
	expectNil(t, err)

	_, homeBody, homeErr := doHTML(t, r, homePageName, nil)
	expectNil(t, homeErr)
	expect(t, homeBody, "HOME HEADERhome body")

	_, _, aboutErr := doHTML(t, r, aboutPageName, nil)
	expectNotNil(t, aboutErr)

	if !strings.Contains(aboutErr.Error(), "header-pages/about/index") {
		t.Errorf("error must name the missing partial: %v", aboutErr)
	}
}
