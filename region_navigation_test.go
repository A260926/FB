package fir

import (
	"encoding/json"
	"net/http"
	"net/http/httptest"
	"os"
	"path/filepath"
	"strings"
	"testing"
)

const navPageHTML = `<!DOCTYPE html>
<html>
<head><title>{{.theme}} picker</title></head>
<body>
<header>global header</header>
<main data-fir-navigation="themes">
  <h1>{{.theme}} theme</h1>
  <a id="nav-red" href="/?theme=red">red</a>
  <div id="value" @fir:double:ok="$fir.replace()">{{.num}}</div>
  <button id="double" @click="$fir.emit('double',{num:7})">Double</button>
</main>
</body>
</html>`

const missingRegionHTML = `<html><head><title>no region</title></head><body><main>nothing here</main></body></html>`

const dupRegionHTML = `<html><body>
<section data-fir-navigation="themes">one</section>
<section data-fir-navigation="themes">two</section>
</body></html>`

const otherPageHTML = `<html><head><title>other</title></head>
<body><main data-fir-navigation="themes"><h1>other page</h1></main></body></html>`

// navTestDir lays the templates out as files. The fir inline-content parser
// only keeps the last event block template, so region pages use real files.
func navTestDir(t *testing.T) string {
	t.Helper()
	dir := t.TempDir()
	files := map[string]string{
		"page.html":    navPageHTML,
		"missing.html": missingRegionHTML,
		"dup.html":     dupRegionHTML,
		"other.html":   otherPageHTML,
	}
	for name, content := range files {
		if err := os.WriteFile(filepath.Join(dir, name), []byte(content), 0o600); err != nil {
			t.Fatal(err)
		}
	}
	return dir
}

func navRoute() RouteFunc {
	return func() RouteOptions {
		return RouteOptions{
			ID("nav"),
			Content("page.html"),
			NavigationRegion("themes"),
			OnLoad(func(ctx RouteContext) error {
				theme := ctx.Request().URL.Query().Get("theme")
				if theme == "" {
					theme = "plain"
				}
				if theme == "redirect-me" {
					return ctx.Redirect("/?theme=red", http.StatusFound)
				}
				return ctx.Data(map[string]any{"theme": theme, "num": 3})
			}),
			OnEvent("double", func(ctx RouteContext) error {
				var req struct {
					Num int `json:"num"`
				}
				if err := ctx.Bind(&req); err != nil {
					return err
				}
				return ctx.KV("num", req.Num*2)
			}),
		}
	}
}

func doRequest(handler http.HandlerFunc, target string, headers map[string]string) *httptest.ResponseRecorder {
	req := httptest.NewRequest(http.MethodGet, target, nil)
	for k, v := range headers {
		req.Header.Set(k, v)
	}
	rec := httptest.NewRecorder()
	handler(rec, req)
	return rec
}

// TestRegionNavigationResponses covers the same URL as a full page and as a
// region payload, plus undeclared, missing and duplicated region failures.
func TestRegionNavigationResponses(t *testing.T) {
	dir := navTestDir(t)
	controller := NewController("nav-resp", WithDisableWebsocket(), WithPublicDir(dir))
	handler := controller.RouteFunc(navRoute())

	// full page GET at the same URL is unchanged.
	full := doRequest(handler, "/?theme=blue", nil)
	if full.Code != http.StatusOK {
		t.Fatalf("full page status = %d, want 200", full.Code)
	}
	if ct := full.Header().Get("Content-Type"); !strings.Contains(ct, "text/html") {
		t.Fatalf("full page content-type = %q, want text/html", ct)
	}
	if !strings.Contains(full.Body.String(), `data-fir-navigation="themes"`) {
		t.Fatalf("full page missing region root: %s", full.Body.String())
	}
	if !strings.Contains(full.Body.String(), "blue theme") {
		t.Fatalf("full page not rendered from query params: %s", full.Body.String())
	}

	// navigation GET at the same URL runs the same OnLoad and returns JSON.
	nav := doRequest(handler, "/?theme=blue", map[string]string{
		"X-FIR-MODE":       "navigation",
		"X-FIR-NAVIGATION": "themes",
	})
	if nav.Code != http.StatusOK {
		t.Fatalf("navigation status = %d, want 200, body: %s", nav.Code, nav.Body.String())
	}
	if ct := nav.Header().Get("Content-Type"); !strings.Contains(ct, "application/json") {
		t.Fatalf("navigation content-type = %q, want application/json", ct)
	}
	var payload navigationPayload
	if err := json.Unmarshal(nav.Body.Bytes(), &payload); err != nil {
		t.Fatalf("navigation body is not json: %v, body: %s", err, nav.Body.String())
	}
	if payload.Region != "themes" {
		t.Fatalf("payload region = %q, want themes", payload.Region)
	}
	if payload.Title != "blue picker" {
		t.Fatalf("payload title = %q, want blue picker", payload.Title)
	}
	if !strings.Contains(payload.HTML, `data-fir-navigation="themes"`) {
		t.Fatalf("payload html must contain the region root element, got: %s", payload.HTML)
	}
	if strings.Contains(payload.HTML, "<html") || strings.Contains(payload.HTML, "global header") {
		t.Fatalf("payload html must only contain the region, got: %s", payload.HTML)
	}
	if !strings.Contains(payload.HTML, "blue theme") {
		t.Fatalf("payload html not rendered from query params: %s", payload.HTML)
	}

	// a different query renders different content through the same OnLoad.
	red := doRequest(handler, "/?theme=red", map[string]string{
		"X-FIR-MODE":       "navigation",
		"X-FIR-NAVIGATION": "themes",
	})
	var redPayload navigationPayload
	if err := json.Unmarshal(red.Body.Bytes(), &redPayload); err != nil {
		t.Fatalf("red payload is not json: %v", err)
	}
	if !strings.Contains(redPayload.HTML, "red theme") {
		t.Fatalf("query change not reflected in region: %s", redPayload.HTML)
	}

	// undeclared region is a non-2xx response, never full page HTML.
	badRegion := doRequest(handler, "/?theme=blue", map[string]string{
		"X-FIR-MODE":       "navigation",
		"X-FIR-NAVIGATION": "elsewhere",
	})
	if badRegion.Code < 400 || badRegion.Code > 499 {
		t.Fatalf("undeclared region status = %d, want 4xx", badRegion.Code)
	}
	if strings.Contains(badRegion.Body.String(), "data-fir-navigation") {
		t.Fatalf("undeclared region must not fall back to full page html")
	}

	// missing region in the rendered page.
	missingHandler := NewController("nav-missing", WithDisableWebsocket(), WithPublicDir(dir)).
		RouteFunc(func() RouteOptions {
			return RouteOptions{
				ID("nav-missing"),
				NavigationRegion("themes"),
				Content("missing.html"),
				OnLoad(func(ctx RouteContext) error { return nil }),
			}
		})
	missing := doRequest(missingHandler, "/", map[string]string{
		"X-FIR-MODE":       "navigation",
		"X-FIR-NAVIGATION": "themes",
	})
	if missing.Code != http.StatusNotFound {
		t.Fatalf("missing region status = %d, want 404", missing.Code)
	}

	// duplicated region in the rendered page.
	dupHandler := NewController("nav-dup", WithDisableWebsocket(), WithPublicDir(dir)).
		RouteFunc(func() RouteOptions {
			return RouteOptions{
				ID("nav-dup"),
				NavigationRegion("themes"),
				Content("dup.html"),
				OnLoad(func(ctx RouteContext) error { return nil }),
			}
		})
	dup := doRequest(dupHandler, "/", map[string]string{
		"X-FIR-MODE":       "navigation",
		"X-FIR-NAVIGATION": "themes",
	})
	if dup.Code != http.StatusConflict {
		t.Fatalf("duplicated region status = %d, want 409", dup.Code)
	}
}

// TestRegionNavigationRedirect covers same-path redirects (the client follows
// them and uses the final URL) and cross-path redirects (full page handoff).
func TestRegionNavigationRedirect(t *testing.T) {
	dir := navTestDir(t)
	controller := NewController("nav-redir", WithDisableWebsocket(), WithPublicDir(dir))
	mux := http.NewServeMux()
	mux.HandleFunc("/", controller.RouteFunc(navRoute()))
	mux.HandleFunc("/other", controller.RouteFunc(func() RouteOptions {
		return RouteOptions{
			ID("other"),
			NavigationRegion("themes"),
			Content("other.html"),
			OnLoad(func(ctx RouteContext) error { return nil }),
		}
	}))

	// same-path redirect streams through as a normal 3xx, no JSON payload.
	req := httptest.NewRequest(http.MethodGet, "/?theme=redirect-me", nil)
	req.Header.Set("X-FIR-MODE", "navigation")
	req.Header.Set("X-FIR-NAVIGATION", "themes")
	rec := httptest.NewRecorder()
	mux.ServeHTTP(rec, req)
	if rec.Code != http.StatusFound {
		t.Fatalf("redirect status = %d, want 302", rec.Code)
	}
	if loc := rec.Header().Get("Location"); loc != "/?theme=red" {
		t.Fatalf("redirect location = %q, want /?theme=red", loc)
	}
	if strings.Contains(rec.Header().Get("Content-Type"), "application/json") {
		t.Fatalf("redirect must not be encoded as a navigation payload")
	}

	// following the redirect yields the region payload at the final address.
	final := doRequest(mux.ServeHTTP, "/?theme=red", map[string]string{
		"X-FIR-MODE":       "navigation",
		"X-FIR-NAVIGATION": "themes",
	})
	var payload navigationPayload
	if err := json.Unmarshal(final.Body.Bytes(), &payload); err != nil {
		t.Fatalf("final payload is not json: %v, body: %s", err, final.Body.String())
	}
	if !strings.Contains(payload.HTML, "red theme") {
		t.Fatalf("final region payload wrong: %s", payload.HTML)
	}

	// a cross-path redirect stays a normal 3xx the browser handles wholesale.
	crossHandler := NewController("nav-cross", WithDisableWebsocket(), WithPublicDir(dir)).
		RouteFunc(func() RouteOptions {
			return RouteOptions{
				ID("cross"),
				NavigationRegion("themes"),
				Content("page.html"),
				OnLoad(func(ctx RouteContext) error {
					if ctx.Request().URL.Query().Get("go") == "other" {
						return ctx.Redirect("/other", http.StatusFound)
					}
					return ctx.Data(map[string]any{"theme": "plain", "num": 1})
				}),
			}
		})
	crossReq := httptest.NewRequest(http.MethodGet, "/?go=other", nil)
	crossReq.Header.Set("X-FIR-MODE", "navigation")
	crossReq.Header.Set("X-FIR-NAVIGATION", "themes")
	crossRec := httptest.NewRecorder()
	crossHandler(crossRec, crossReq)
	if crossRec.Code != http.StatusFound || crossRec.Header().Get("Location") != "/other" {
		t.Fatalf("cross-path redirect = %d %q, want 302 /other", crossRec.Code, crossRec.Header().Get("Location"))
	}
}

// TestRegionNavigationEvents verifies ordinary fir HTTP events keep working on
// a navigation-enabled route and that the page instance id is echoed.
func TestRegionNavigationEvents(t *testing.T) {
	dir := navTestDir(t)
	controller := NewController("nav-events", WithDisableWebsocket(), WithPublicDir(dir))
	handler := controller.RouteFunc(navRoute())

	// establish the session cookie the channel function requires.
	seed := doRequest(handler, "/?theme=blue", nil)
	var session *http.Cookie
	for _, c := range seed.Result().Cookies() {
		if c.Name == "_fir_session_" {
			session = c
		}
	}
	if session == nil {
		t.Fatalf("no session cookie set on initial GET")
	}

	postEvent := func(body string, extraHeaders map[string]string) *httptest.ResponseRecorder {
		req := httptest.NewRequest(http.MethodPost, "/?theme=blue", strings.NewReader(body))
		req.AddCookie(session)
		req.Header.Set("X-FIR-MODE", "event")
		req.Header.Set("Content-Type", "application/json")
		for k, v := range extraHeaders {
			req.Header.Set(k, v)
		}
		rec := httptest.NewRecorder()
		handler(rec, req)
		return rec
	}

	rec := postEvent(`{"event_id":"double","params":{"num":7},"page_id":"page-123","ts":1}`, nil)
	if rec.Code != http.StatusOK {
		t.Fatalf("event status = %d, want 200, body: %s", rec.Code, rec.Body.String())
	}
	var events []map[string]any
	if err := json.Unmarshal(rec.Body.Bytes(), &events); err != nil {
		t.Fatalf("event response is not json events: %v, body: %s", err, rec.Body.String())
	}
	var sawPageID bool
	for _, event := range events {
		if event["page_id"] == "page-123" {
			sawPageID = true
		}
	}
	if !sawPageID {
		t.Fatalf("page id not echoed on event response: %s", rec.Body.String())
	}

	// the same id may be supplied via the dedicated header.
	rec2 := postEvent(`{"event_id":"double","params":{"num":21},"ts":2}`, map[string]string{
		"X-FIR-PAGE": "page-from-header",
	})
	if rec2.Code != http.StatusOK {
		t.Fatalf("header event status = %d, body: %s", rec2.Code, rec2.Body.String())
	}
	var headerEvents []map[string]any
	if err := json.Unmarshal(rec2.Body.Bytes(), &headerEvents); err != nil {
		t.Fatalf("header event response not json: %v", err)
	}
	sawHeaderPageID := false
	for _, event := range headerEvents {
		if event["page_id"] == "page-from-header" {
			sawHeaderPageID = true
		}
	}
	if !sawHeaderPageID {
		t.Fatalf("X-FIR-PAGE not echoed: %s", rec2.Body.String())
	}

	// events without a page id keep the legacy, unstamped server contract.
	rec3 := postEvent(`{"event_id":"double","params":{"num":1},"ts":3}`, nil)
	if rec3.Code != http.StatusOK {
		t.Fatalf("legacy event status = %d, body: %s", rec3.Code, rec3.Body.String())
	}
	var legacyEvents []map[string]any
	if err := json.Unmarshal(rec3.Body.Bytes(), &legacyEvents); err != nil {
		t.Fatalf("legacy event response not json: %v", err)
	}
	for _, event := range legacyEvents {
		if _, present := event["page_id"]; present {
			t.Fatalf("legacy push must not carry a page id: %s", rec3.Body.String())
		}
	}
}
