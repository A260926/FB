package bunrouter_test

import (
	"fmt"
	"net/http"
	"net/http/httptest"
	"strings"
	"sync"
	"sync/atomic"
	"testing"

	"github.com/uptrace/bunrouter"
)

//------------------------------------------------------------------------------
// Test helpers
//------------------------------------------------------------------------------

func newMediaRequest(method, target, contentType, accept string) *http.Request {
	req := httptest.NewRequest(method, target, nil)
	if contentType != "" {
		req.Header.Set("Content-Type", contentType)
	}
	if accept != "" {
		req.Header.Set("Accept", accept)
	}
	return req
}

func dispatch(t *testing.T, r *bunrouter.Router, viaError bool, req *http.Request) *httptest.ResponseRecorder {
	t.Helper()
	rec := httptest.NewRecorder()
	if viaError {
		if err := r.ServeHTTPError(rec, req); err != nil {
			t.Fatalf("ServeHTTPError returned unexpected error: %v", err)
		}
	} else {
		r.ServeHTTP(rec, req)
	}
	return rec
}

type mediaWant struct {
	code        int
	body        string
	contentType string
	varyHas     []string
}

// checkMediaEntries runs the same request through both ServeHTTP and
// ServeHTTPError and asserts the recorded response is identical.
func checkMediaEntries(t *testing.T, r *bunrouter.Router, want mediaWant, mkReq func() *http.Request) {
	t.Helper()
	for _, viaError := range []bool{false, true} {
		entry := "ServeHTTP"
		if viaError {
			entry = "ServeHTTPError"
		}
		rec := dispatch(t, r, viaError, mkReq())

		if rec.Code != want.code {
			t.Errorf("[%s] status = %d, want %d (body=%q)", entry, rec.Code, want.code, rec.Body.String())
		}
		if rec.Body.String() != want.body {
			t.Errorf("[%s] body = %q, want %q", entry, rec.Body.String(), want.body)
		}
		if want.contentType != "" {
			if got := rec.Header().Get("Content-Type"); got != want.contentType {
				t.Errorf("[%s] Content-Type = %q, want %q", entry, got, want.contentType)
			}
		}
		for _, token := range want.varyHas {
			if !varyHeaderHasToken(rec.Header().Values("Vary"), token) {
				t.Errorf("[%s] Vary = %v does not contain token %q", entry, rec.Header().Values("Vary"), token)
			}
		}
	}
}

func varyHeaderHasToken(values []string, token string) bool {
	for _, value := range values {
		for _, part := range strings.Split(value, ",") {
			if strings.EqualFold(strings.TrimSpace(part), token) {
				return true
			}
		}
	}
	return false
}

func countMiddleware(counter *int32) bunrouter.MiddlewareFunc {
	return func(next bunrouter.HandlerFunc) bunrouter.HandlerFunc {
		return func(w http.ResponseWriter, req bunrouter.Request) error {
			atomic.AddInt32(counter, 1)
			return next(w, req)
		}
	}
}

func markerHandler(body string, biz *int32) bunrouter.HandlerFunc {
	return func(w http.ResponseWriter, req bunrouter.Request) error {
		if biz != nil {
			atomic.AddInt32(biz, 1)
		}
		_, _ = fmt.Fprint(w, body)
		return nil
	}
}

// ownershipHandler reports the selected candidate's own route template and
// parameter view in the response body.
func ownershipHandler(label string, biz *int32) bunrouter.HandlerFunc {
	return func(w http.ResponseWriter, req bunrouter.Request) error {
		if biz != nil {
			atomic.AddInt32(biz, 1)
		}
		ps := req.Params()
		slice := make([]string, 0, len(ps.Slice()))
		for _, p := range ps.Slice() {
			slice = append(slice, p.Key+"="+p.Value)
		}
		_, _ = fmt.Fprintf(w,
			"%s|route=%s|id=%q|slug=%q|path=%q|map=%s|slice=%s",
			label, req.Route(), req.Param("id"), req.Param("slug"), req.Param("path"),
			fmt.Sprint(ps.Map()), strings.Join(slice, ","))
		return nil
	}
}

// paramObserver records what middleware sees for Route() and Params.Map().
type paramObserver struct {
	mu     sync.Mutex
	routes []string
	maps   []map[string]string
}

func (o *paramObserver) middleware() bunrouter.MiddlewareFunc {
	return func(next bunrouter.HandlerFunc) bunrouter.HandlerFunc {
		return func(w http.ResponseWriter, req bunrouter.Request) error {
			o.mu.Lock()
			o.routes = append(o.routes, req.Route())
			o.maps = append(o.maps, req.Params().Map())
			o.mu.Unlock()
			return next(w, req)
		}
	}
}

func (o *paramObserver) last() (string, map[string]string) {
	o.mu.Lock()
	defer o.mu.Unlock()
	if len(o.routes) == 0 {
		return "", nil
	}
	return o.routes[len(o.routes)-1], o.maps[len(o.maps)-1]
}

func expectPanic(t *testing.T, name string, fn func()) {
	t.Helper()
	defer func() {
		if recover() == nil {
			t.Fatalf("%s: expected a registration panic, but none occurred", name)
		}
	}()
	fn()
}

func assertBodyContains(t *testing.T, rec *httptest.ResponseRecorder, wants ...string) {
	t.Helper()
	body := rec.Body.String()
	for _, want := range wants {
		if !strings.Contains(body, want) {
			t.Errorf("response body %q does not contain %q", body, want)
		}
	}
}

//------------------------------------------------------------------------------
// TestMediaDispatch: joint consumes/Accept selection, ordering, q=0, Vary
// merging, and the legacy/Compat/Verbose entry points.
//------------------------------------------------------------------------------

func TestMediaDispatch(t *testing.T) {
	t.Run("joint selection across consumes and Accept", func(t *testing.T) {
		r := bunrouter.New()
		g := r.NewGroup("/d")
		g.HandleMedia("POST", "/joint", "application/json", "application/json",
			markerHandler("joint:json->json", nil))
		g.HandleMedia("POST", "/joint", "application/json", "text/plain",
			markerHandler("joint:json->text", nil))
		g.HandleMedia("POST", "/joint", "application/xml", "application/xml",
			markerHandler("joint:xml->xml", nil))

		checkMediaEntries(t, r, mediaWant{
			code:        http.StatusOK,
			body:        "joint:json->json",
			contentType: "application/json",
			varyHas:     []string{"Accept"},
		}, func() *http.Request {
			return newMediaRequest(http.MethodPost, "/d/joint", "application/json; charset=utf-8", "application/json")
		})

		checkMediaEntries(t, r, mediaWant{
			code:        http.StatusOK,
			body:        "joint:xml->xml",
			contentType: "application/xml",
			varyHas:     []string{"Accept"},
		}, func() *http.Request {
			return newMediaRequest(http.MethodPost, "/d/joint", "application/xml", "application/xml")
		})

		// Among the two JSON-consuming candidates, Accept prefers the text
		// representation with q=1 over the exact JSON match with q=0.9.
		checkMediaEntries(t, r, mediaWant{
			code:        http.StatusOK,
			body:        "joint:json->text",
			contentType: "text/plain",
			varyHas:     []string{"Accept"},
		}, func() *http.Request {
			return newMediaRequest(http.MethodPost, "/d/joint", "application/json",
				"text/plain, application/json;q=0.9")
		})

		// An XML request can never reach a JSON-consuming candidate even when
		// Accept prefers JSON; the XML candidate produces XML which Accept does
		// not list, so the result is 406 rather than a JSON response.
		checkMediaEntries(t, r, mediaWant{
			code: http.StatusNotAcceptable,
			body: "",
		}, func() *http.Request {
			return newMediaRequest(http.MethodPost, "/d/joint", "application/xml", "application/json")
		})
	})

	t.Run("equal score follows registration order", func(t *testing.T) {
		build := func(jsonFirst bool) *bunrouter.Router {
			r := bunrouter.New()
			g := r.NewGroup("/order")
			if jsonFirst {
				g.HandleMedia("POST", "/tie", "*/*", "application/json", markerHandler("first-json", nil))
				g.HandleMedia("POST", "/tie", "*/*", "text/plain", markerHandler("second-text", nil))
			} else {
				g.HandleMedia("POST", "/tie", "*/*", "text/plain", markerHandler("first-text", nil))
				g.HandleMedia("POST", "/tie", "*/*", "application/json", markerHandler("second-json", nil))
			}
			return r
		}

		rJSONFirst := build(true)
		checkMediaEntries(t, rJSONFirst, mediaWant{
			code:        http.StatusOK,
			body:        "first-json",
			contentType: "application/json",
		}, func() *http.Request {
			return newMediaRequest(http.MethodPost, "/order/tie", "application/json", "")
		})
		checkMediaEntries(t, rJSONFirst, mediaWant{
			code:        http.StatusOK,
			body:        "first-json",
			contentType: "application/json",
		}, func() *http.Request {
			return newMediaRequest(http.MethodPost, "/order/tie", "application/json", "*/*;q=0.8")
		})
		// An explicit Accept for text breaks the tie by response specificity.
		checkMediaEntries(t, rJSONFirst, mediaWant{
			code:        http.StatusOK,
			body:        "second-text",
			contentType: "text/plain",
		}, func() *http.Request {
			return newMediaRequest(http.MethodPost, "/order/tie", "application/json", "text/plain")
		})

		// Reversing registration order reverses the tie-break winner.
		rTextFirst := build(false)
		checkMediaEntries(t, rTextFirst, mediaWant{
			code:        http.StatusOK,
			body:        "first-text",
			contentType: "text/plain",
		}, func() *http.Request {
			return newMediaRequest(http.MethodPost, "/order/tie", "application/json", "")
		})
	})

	t.Run("q=0 excludes the most specific match", func(t *testing.T) {
		r := bunrouter.New()
		g := r.NewGroup("/q")
		g.HandleMedia("POST", "/zero", "*/*", "application/json", markerHandler("qzero-json", nil))
		g.HandleMedia("POST", "/zero", "*/*", "text/plain", markerHandler("qzero-text", nil))

		// The exact JSON range carries q=0; the lower-specificity */* q=1
		// must not rescue the JSON candidate. The text candidate matches the
		// wildcard and is selected instead.
		checkMediaEntries(t, r, mediaWant{
			code:        http.StatusOK,
			body:        "qzero-text",
			contentType: "text/plain",
		}, func() *http.Request {
			return newMediaRequest(http.MethodPost, "/q/zero", "application/json",
				"application/json;q=0,*/*;q=1")
		})

		checkMediaEntries(t, r, mediaWant{
			code:        http.StatusOK,
			body:        "qzero-json",
			contentType: "application/json",
		}, func() *http.Request {
			return newMediaRequest(http.MethodPost, "/q/zero", "application/json",
				"application/json;q=0.5")
		})

		// With only the JSON candidate registered, the q=0 governing match
		// leaves no acceptable candidate: empty 406.
		rOnlyJSON := bunrouter.New()
		rOnlyJSON.HandleMedia("POST", "/q/only", "*/*", "application/json",
			markerHandler("qzero-only-json", nil))
		checkMediaEntries(t, rOnlyJSON, mediaWant{
			code: http.StatusNotAcceptable,
			body: "",
		}, func() *http.Request {
			return newMediaRequest(http.MethodPost, "/q/only", "application/json",
				"application/json;q=0,*/*;q=1")
		})
		checkMediaEntries(t, rOnlyJSON, mediaWant{
			code: http.StatusNotAcceptable,
			body: "",
		}, func() *http.Request {
			return newMediaRequest(http.MethodPost, "/q/only", "application/json",
				"application/json;q=0")
		})
	})

	t.Run("Vary Accept is merged with existing tokens", func(t *testing.T) {
		r := bunrouter.New()
		varyMiddleware := func(next bunrouter.HandlerFunc) bunrouter.HandlerFunc {
			return func(w http.ResponseWriter, req bunrouter.Request) error {
				w.Header().Add("Vary", "*")
				w.Header().Add("Vary", "X-Custom-Token")
				return next(w, req)
			}
		}
		g := r.NewGroup("/vary", bunrouter.Use(varyMiddleware))
		g.HandleMedia("POST", "/merge", "*/*", "application/json",
			markerHandler("vary-ok", nil))

		checkMediaEntries(t, r, mediaWant{
			code:        http.StatusOK,
			body:        "vary-ok",
			contentType: "application/json",
			varyHas:     []string{"Accept", "*", "X-Custom-Token"},
		}, func() *http.Request {
			return newMediaRequest(http.MethodPost, "/vary/merge", "application/json", "application/json")
		})

		rec := dispatch(t, r, false, newMediaRequest(http.MethodPost, "/vary/merge",
			"application/json", "application/json"))
		if got := rec.Header().Get("Vary"); !strings.Contains(got, "Accept") ||
			!strings.Contains(got, "*") || !strings.Contains(got, "X-Custom-Token") {
			t.Fatalf("merged Vary header = %q", got)
		}
	})

	t.Run("legacy Handle and Compat/Verbose entries keep working", func(t *testing.T) {
		r := bunrouter.New()

		var legacyHits int32
		r.GET("/dispatch/legacy-get", func(w http.ResponseWriter, req bunrouter.Request) error {
			atomic.AddInt32(&legacyHits, 1)
			_, _ = fmt.Fprint(w, "legacy-get:"+req.Route())
			return nil
		})
		r.Handle(http.MethodPost, "/dispatch/legacy-post", func(w http.ResponseWriter, req bunrouter.Request) error {
			_, _ = fmt.Fprint(w, "legacy-post")
			return nil
		})

		// A media route on the same router must coexist with the old API.
		r.HandleMedia(http.MethodPost, "/dispatch/media-coexist",
			"application/json", "application/json", markerHandler("media-coexist", nil))

		cr := r.Compat()
		cr.POST("/dispatch/compat", func(w http.ResponseWriter, req *http.Request) {
			_, _ = fmt.Fprint(w, "compat-post")
		})
		cr.Handle(http.MethodGet, "/dispatch/compat-get", func(w http.ResponseWriter, req *http.Request) {
			_, _ = fmt.Fprint(w, "compat-get")
		})

		vr := r.Verbose()
		vr.POST("/dispatch/verbose/:name", func(w http.ResponseWriter, req *http.Request, ps bunrouter.Params) {
			_, _ = fmt.Fprintf(w, "verbose:%s:%s", ps.ByName("name"), req.URL.Path)
		})

		checkMediaEntries(t, r, mediaWant{
			code: http.StatusOK, body: "legacy-get:/dispatch/legacy-get",
		}, func() *http.Request {
			return httptest.NewRequest(http.MethodGet, "/dispatch/legacy-get", nil)
		})
		if atomic.LoadInt32(&legacyHits) != 2 {
			t.Fatalf("legacy GET middleware/handler hits = %d, want 2 (both entries)", legacyHits)
		}

		checkMediaEntries(t, r, mediaWant{
			code: http.StatusOK, body: "legacy-post",
		}, func() *http.Request {
			return newMediaRequest(http.MethodPost, "/dispatch/legacy-post", "", "")
		})

		checkMediaEntries(t, r, mediaWant{
			code:        http.StatusOK,
			body:        "media-coexist",
			contentType: "application/json",
		}, func() *http.Request {
			return newMediaRequest(http.MethodPost, "/dispatch/media-coexist",
				"application/json", "application/json")
		})

		checkMediaEntries(t, r, mediaWant{
			code: http.StatusOK, body: "compat-post",
		}, func() *http.Request {
			return httptest.NewRequest(http.MethodPost, "/dispatch/compat", nil)
		})
		checkMediaEntries(t, r, mediaWant{
			code: http.StatusOK, body: "compat-get",
		}, func() *http.Request {
			return httptest.NewRequest(http.MethodGet, "/dispatch/compat-get", nil)
		})
		checkMediaEntries(t, r, mediaWant{
			code: http.StatusOK, body: "verbose:ada:/dispatch/verbose/ada",
		}, func() *http.Request {
			return httptest.NewRequest(http.MethodPost, "/dispatch/verbose/ada", nil)
		})
	})
}

//------------------------------------------------------------------------------
// TestMediaRouteOwnership: each selected candidate owns its group chain,
// counters, route template and parameter names, including nested groups and
// trailing wildcard parameters under alternating requests.
//------------------------------------------------------------------------------

func TestMediaRouteOwnership(t *testing.T) {
	r := bunrouter.New()

	var jsonGroupHits, xmlGroupHits int32
	var jsonBizHits, xmlBizHits int32
	jsonObs := &paramObserver{}
	xmlObs := &paramObserver{}

	// Two different groups register the same path shape with different
	// parameter names. Their middleware stacks and counters must stay apart.
	gJSON := r.NewGroup("/own/items",
		bunrouter.Use(countMiddleware(&jsonGroupHits)),
		bunrouter.Use(jsonObs.middleware()),
	)
	gXML := r.NewGroup("/own/items",
		bunrouter.Use(countMiddleware(&xmlGroupHits)),
		bunrouter.Use(xmlObs.middleware()),
	)
	gJSON.HandleMedia("POST", "/:id", "application/json", "application/json",
		ownershipHandler("json-candidate", &jsonBizHits))
	gXML.HandleMedia("POST", "/:slug", "application/xml", "text/plain",
		ownershipHandler("xml-candidate", &xmlBizHits))

	// Consecutive alternating requests, entering through both adapters.
	rec := dispatch(t, r, true, newMediaRequest(http.MethodPost, "/own/items/42",
		"application/json", "application/json"))
	if rec.Code != http.StatusOK {
		t.Fatalf("json request status = %d body=%q", rec.Code, rec.Body.String())
	}
	assertBodyContains(t, rec,
		"json-candidate", "route=/own/items/:id", `id="42"`, `slug=""`,
		"map=map[id:42]", "slice=id=42")
	if got := atomic.LoadInt32(&jsonGroupHits); got != 1 {
		t.Errorf("json group middleware hits = %d, want 1", got)
	}
	if got := atomic.LoadInt32(&xmlGroupHits); got != 0 {
		t.Errorf("xml group middleware hits = %d, want 0", got)
	}
	if route, m := jsonObs.last(); route != "/own/items/:id" || m["id"] != "42" || m["slug"] != "" {
		t.Errorf("json middleware observed route=%q map=%v", route, m)
	}

	rec = dispatch(t, r, false, newMediaRequest(http.MethodPost, "/own/items/77",
		"application/xml", "text/plain"))
	if rec.Code != http.StatusOK {
		t.Fatalf("xml request status = %d body=%q", rec.Code, rec.Body.String())
	}
	assertBodyContains(t, rec,
		"xml-candidate", "route=/own/items/:slug", `slug="77"`, `id=""`,
		"map=map[slug:77]", "slice=slug=77")
	if got := atomic.LoadInt32(&xmlGroupHits); got != 1 {
		t.Errorf("xml group middleware hits = %d, want 1", got)
	}
	if got := atomic.LoadInt32(&jsonGroupHits); got != 1 {
		t.Errorf("json group middleware hits = %d, want still 1", got)
	}
	if route, m := xmlObs.last(); route != "/own/items/:slug" || m["slug"] != "77" || m["id"] != "" {
		t.Errorf("xml middleware observed route=%q map=%v", route, m)
	}

	// More alternation with changing values to rule out borrowed parameters.
	alternating := []struct {
		target     string
		ct         string
		accept     string
		label      string
		route      string
		paramKey   string
		paramValue string
		viaError   bool
		json       bool
	}{
		{"/own/items/43", "application/json", "application/json", "json-candidate", "/own/items/:id", "id", "43", true, true},
		{"/own/items/78", "application/xml", "text/plain", "xml-candidate", "/own/items/:slug", "slug", "78", false, false},
		{"/own/items/44", "application/json", "application/json", "json-candidate", "/own/items/:id", "id", "44", false, true},
		{"/own/items/79", "application/xml", "text/plain", "xml-candidate", "/own/items/:slug", "slug", "79", true, false},
	}
	for i, tc := range alternating {
		rec := dispatch(t, r, tc.viaError, newMediaRequest(http.MethodPost, tc.target, tc.ct, tc.accept))
		if rec.Code != http.StatusOK {
			t.Fatalf("alternation[%d] status = %d body=%q", i, rec.Code, rec.Body.String())
		}
		assertBodyContains(t, rec, tc.label, "route="+tc.route,
			tc.paramKey+"="+tc.paramValue)
		if tc.json {
			if rec.Header().Get("Content-Type") != "application/json" {
				t.Errorf("alternation[%d] CT = %q", i, rec.Header().Get("Content-Type"))
			}
		} else {
			if rec.Header().Get("Content-Type") != "text/plain" {
				t.Errorf("alternation[%d] CT = %q", i, rec.Header().Get("Content-Type"))
			}
		}
	}
	if got := atomic.LoadInt32(&jsonGroupHits); got != 3 { // 1 initial + 2 alternating
		t.Errorf("json group hits = %d, want 3", got)
	}
	if got := atomic.LoadInt32(&xmlGroupHits); got != 3 { // 1 initial + 2 alternating
		t.Errorf("xml group hits = %d, want 3", got)
	}
	if got := atomic.LoadInt32(&jsonBizHits); got != 3 || atomic.LoadInt32(&xmlBizHits) != 3 {
		t.Errorf("business hits json=%d xml=%d, want 3/3", jsonBizHits, xmlBizHits)
	}

	// Nested groups: the outer middleware runs for both candidates while the
	// inner middleware only runs for the winning candidate's group.
	var nestOuter, nestJInner, nestXInner int32
	nestObsJ := &paramObserver{}
	nestObsX := &paramObserver{}
	outer := r.NewGroup("/nest", bunrouter.Use(countMiddleware(&nestOuter)))
	nestJSON := outer.NewGroup("/res",
		bunrouter.Use(countMiddleware(&nestJInner)),
		bunrouter.Use(nestObsJ.middleware()),
	)
	nestXML := outer.NewGroup("/res",
		bunrouter.Use(countMiddleware(&nestXInner)),
		bunrouter.Use(nestObsX.middleware()),
	)
	nestJSON.HandleMedia("POST", "/x/:id", "application/json", "application/json",
		ownershipHandler("nest-json", nil))
	nestXML.HandleMedia("POST", "/x/:slug", "application/xml", "text/plain",
		ownershipHandler("nest-xml", nil))

	checkMediaEntries(t, r, mediaWant{
		code:        http.StatusOK,
		contentType: "application/json",
		// The :id candidate has no slug/path parameter names.
		body: "nest-json|route=/nest/res/x/:id|id=\"1\"|slug=\"\"|path=\"\"|map=map[id:1]|slice=id=1",
	}, func() *http.Request {
		return newMediaRequest(http.MethodPost, "/nest/res/x/1", "application/json", "application/json")
	})
	if got := atomic.LoadInt32(&nestOuter); got != 2 {
		t.Errorf("nested outer middleware hits = %d, want 2 (both entries)", got)
	}
	if got := atomic.LoadInt32(&nestJInner); got != 2 {
		t.Errorf("nested json inner middleware hits = %d, want 2", got)
	}
	if got := atomic.LoadInt32(&nestXInner); got != 0 {
		t.Errorf("nested xml inner middleware hits = %d, want 0", got)
	}
	if route, m := nestObsJ.last(); route != "/nest/res/x/:id" || m["id"] != "1" {
		t.Errorf("nested json observer saw route=%q map=%v", route, m)
	}

	checkMediaEntries(t, r, mediaWant{
		code:        http.StatusOK,
		contentType: "text/plain",
		// The :slug candidate must not answer for the :id name.
		body: "nest-xml|route=/nest/res/x/:slug|id=\"\"|slug=\"2\"|path=\"\"|map=map[slug:2]|slice=slug=2",
	}, func() *http.Request {
		return newMediaRequest(http.MethodPost, "/nest/res/x/2", "application/xml", "text/plain")
	})
	if got := atomic.LoadInt32(&nestOuter); got != 4 {
		t.Errorf("nested outer middleware hits = %d, want 4", got)
	}
	if got := atomic.LoadInt32(&nestXInner); got != 2 {
		t.Errorf("nested xml inner middleware hits = %d, want 2", got)
	}
	if got := atomic.LoadInt32(&nestJInner); got != 2 {
		t.Errorf("nested json inner middleware hits = %d, want still 2", got)
	}
	if route, m := nestObsX.last(); route != "/nest/res/x/:slug" || m["slug"] != "2" {
		t.Errorf("nested xml observer saw route=%q map=%v", route, m)
	}

	// Trailing wildcard parameters with candidate-specific wildcard names.
	var wcJGroup, wcXGroup int32
	wcObsJ := &paramObserver{}
	wcObsX := &paramObserver{}
	wcJ := r.NewGroup("/wc",
		bunrouter.Use(countMiddleware(&wcJGroup)),
		bunrouter.Use(wcObsJ.middleware()),
	)
	wcX := r.NewGroup("/wc",
		bunrouter.Use(countMiddleware(&wcXGroup)),
		bunrouter.Use(wcObsX.middleware()),
	)
	wcJ.HandleMedia("POST", "/files/*path", "application/json", "application/json",
		ownershipHandler("wc-json", nil))
	wcX.HandleMedia("POST", "/files/*name", "application/xml", "text/plain",
		ownershipHandler("wc-xml", nil))

	checkMediaEntries(t, r, mediaWant{
		code:        http.StatusOK,
		contentType: "application/json",
		body:        "wc-json|route=/wc/files/*path|id=\"\"|slug=\"\"|path=\"a/b/c.txt\"|map=map[path:a/b/c.txt]|slice=path=a/b/c.txt",
	}, func() *http.Request {
		return newMediaRequest(http.MethodPost, "/wc/files/a/b/c.txt", "application/json", "application/json")
	})
	if route, m := wcObsJ.last(); route != "/wc/files/*path" || m["path"] != "a/b/c.txt" {
		t.Errorf("wildcard json observer saw route=%q map=%v", route, m)
	}
	if atomic.LoadInt32(&wcJGroup) != 2 || atomic.LoadInt32(&wcXGroup) != 0 {
		t.Errorf("wildcard group counters json=%d xml=%d, want 2/0", wcJGroup, wcXGroup)
	}

	checkMediaEntries(t, r, mediaWant{
		code:        http.StatusOK,
		contentType: "text/plain",
		// The *name candidate exposes "name"; a lookup for the other
		// candidate's wildcard name "path" must be empty.
		body: "wc-xml|route=/wc/files/*name|id=\"\"|slug=\"\"|path=\"\"|map=map[name:x/y]|slice=name=x/y",
	}, func() *http.Request {
		return newMediaRequest(http.MethodPost, "/wc/files/x/y", "application/xml", "text/plain")
	})
	if route, m := wcObsX.last(); route != "/wc/files/*name" || m["name"] != "x/y" {
		t.Errorf("wildcard xml observer saw route=%q map=%v", route, m)
	}
	if atomic.LoadInt32(&wcXGroup) != 2 || atomic.LoadInt32(&wcJGroup) != 2 {
		t.Errorf("wildcard group counters json=%d xml=%d, want 2/2", wcJGroup, wcXGroup)
	}

	// A single wildcard segment is captured without the leading slash, and
	// the *name candidate does not own the *path parameter name.
	rec = dispatch(t, r, false, newMediaRequest(http.MethodPost, "/wc/files/only",
		"application/xml", "text/plain"))
	assertBodyContains(t, rec, `wc-xml`, `route=/wc/files/*name`, `path=""`,
		"map=map[name:only]", "slice=name=only")
}

//------------------------------------------------------------------------------
// TestMediaFailures: 400/415/406 separation, static-path priority without
// fallback, registration rejection with surviving routes, and the original
// 404/405/redirect flows.
//------------------------------------------------------------------------------

func TestMediaFailures(t *testing.T) {
	t.Run("invalid Content-Type is empty 400", func(t *testing.T) {
		r := bunrouter.New()
		var groupHits, bizHits int32
		g := r.NewGroup("/f400", bunrouter.Use(countMiddleware(&groupHits)))
		g.HandleMedia("POST", "/ct", "*/*", "application/json",
			markerHandler("should-not-run", &bizHits))

		badCTs := []string{
			"application/",
			"not-a-media-type",
			"a/b/c",
			"application/json; badparameter",
			"application/json; q=",
		}
		for i, ct := range badCTs {
			rec := dispatch(t, r, i%2 == 0, newMediaRequest(http.MethodPost, "/f400/ct", ct, "application/json"))
			if rec.Code != http.StatusBadRequest {
				t.Errorf("badCT[%d] %q status = %d, want 400 (body=%q)", i, ct, rec.Code, rec.Body.String())
			}
			if rec.Body.Len() != 0 {
				t.Errorf("badCT[%d] %q body must be empty, got %q", i, ct, rec.Body.String())
			}
		}
		if atomic.LoadInt32(&groupHits) != 0 || atomic.LoadInt32(&bizHits) != 0 {
			t.Errorf("candidate chain ran for invalid Content-Type: group=%d biz=%d", groupHits, bizHits)
		}
	})

	t.Run("missing Content-Type defaults to application/octet-stream", func(t *testing.T) {
		r := bunrouter.New()
		g := r.NewGroup("/fdef")
		g.HandleMedia("POST", "/ct", "application/octet-stream", "text/plain",
			markerHandler("default-octet", nil))
		g.HandleMedia("POST", "/ct", "application/json", "application/json",
			markerHandler("default-json", nil))

		checkMediaEntries(t, r, mediaWant{
			code:        http.StatusOK,
			body:        "default-octet",
			contentType: "text/plain",
		}, func() *http.Request {
			return newMediaRequest(http.MethodPost, "/fdef/ct", "", "*/*")
		})
		checkMediaEntries(t, r, mediaWant{
			code:        http.StatusOK,
			body:        "default-json",
			contentType: "application/json",
		}, func() *http.Request {
			return newMediaRequest(http.MethodPost, "/fdef/ct", "application/json", "*/*")
		})
	})

	t.Run("consumes mismatch is empty 415 and stays separate from 406", func(t *testing.T) {
		r := bunrouter.New()
		var jsonHits int32
		g := r.NewGroup("/f415")
		g.HandleMedia("POST", "/only-json", "application/json", "application/json",
			markerHandler("json-only", &jsonHits))
		g.HandleMedia("POST", "/multi", "application/json", "application/json",
			markerHandler("multi-json", nil))
		g.HandleMedia("POST", "/multi", "application/xml", "application/xml",
			markerHandler("multi-xml", nil))

		// XML request against a JSON-only consumer, with an Accept that would
		// match the response fine: 415, not 406.
		checkMediaEntries(t, r, mediaWant{code: http.StatusUnsupportedMediaType, body: ""},
			func() *http.Request {
				return newMediaRequest(http.MethodPost, "/f415/only-json", "application/xml", "application/json")
			})

		// Even an invalid Accept cannot turn the consumes failure into 406:
		// the consumes filter runs first.
		checkMediaEntries(t, r, mediaWant{code: http.StatusUnsupportedMediaType, body: ""},
			func() *http.Request {
				return newMediaRequest(http.MethodPost, "/f415/only-json", "application/xml", "@@@invalid@@@")
			})

		// A content type consumed by none of the candidates at the shape.
		checkMediaEntries(t, r, mediaWant{code: http.StatusUnsupportedMediaType, body: ""},
			func() *http.Request {
				return newMediaRequest(http.MethodPost, "/f415/multi", "text/csv", "*/*")
			})

		if atomic.LoadInt32(&jsonHits) != 0 {
			t.Errorf("json candidate ran %d times during 415 cases", jsonHits)
		}

		// The same endpoint with a consumable Content-Type but unacceptable
		// Accept is 406, proving the two failures are distinct.
		checkMediaEntries(t, r, mediaWant{code: http.StatusNotAcceptable, body: ""},
			func() *http.Request {
				return newMediaRequest(http.MethodPost, "/f415/only-json", "application/json", "text/xml")
			})
	})

	t.Run("Accept problems are empty 406", func(t *testing.T) {
		r := bunrouter.New()
		var hits int32
		g := r.NewGroup("/f406")
		g.HandleMedia("POST", "/json", "*/*", "application/json",
			markerHandler("json-only", &hits))

		invalidAccepts := []string{
			"@@@",
			"application/json;q=bad",
			", ,",
			"text/xml",
			"application/json;q=0",
			"application/json;q=0,*/*;q=1",
		}
		for i, accept := range invalidAccepts {
			rec := dispatch(t, r, i%2 == 1, newMediaRequest(http.MethodPost, "/f406/json",
				"application/json", accept))
			if rec.Code != http.StatusNotAcceptable {
				t.Errorf("accept[%d] %q status = %d, want 406 (body=%q)", i, accept, rec.Code, rec.Body.String())
			}
			if rec.Body.Len() != 0 {
				t.Errorf("accept[%d] %q body must be empty, got %q", i, accept, rec.Body.String())
			}
		}
		if atomic.LoadInt32(&hits) != 0 {
			t.Errorf("candidate ran %d times during 406 cases", hits)
		}

		// An empty Accept header is the wildcard default and succeeds.
		checkMediaEntries(t, r, mediaWant{
			code:        http.StatusOK,
			body:        "json-only",
			contentType: "application/json",
		}, func() *http.Request {
			return newMediaRequest(http.MethodPost, "/f406/json", "application/json", "")
		})
	})

	t.Run("static path selected by tree does not fall back to param path", func(t *testing.T) {
		r := bunrouter.New()
		var newHits, idHits int32
		g := r.NewGroup("/items")
		// POST /items/new is a static child that has priority over /items/:id.
		g.HandleMedia("POST", "/new", "application/json", "application/json",
			ownershipHandler("static-new", &newHits))
		g.HandleMedia("POST", "/:id", "application/xml", "text/plain",
			ownershipHandler("param-id", &idHits))

		// Static node passes path selection; its only candidate cannot consume
		// XML -> empty 415 at /items/new. The :id candidate (which would
		// happily consume XML) must not be tried.
		checkMediaEntries(t, r, mediaWant{code: http.StatusUnsupportedMediaType, body: ""},
			func() *http.Request {
				return newMediaRequest(http.MethodPost, "/items/new", "application/xml", "*/*")
			})
		if atomic.LoadInt32(&newHits) != 0 || atomic.LoadInt32(&idHits) != 0 {
			t.Errorf("after 415: static biz hits=%d param biz hits=%d, want 0/0", newHits, idHits)
		}

		// Consumable request to the static route works.
		rec := dispatch(t, r, false, newMediaRequest(http.MethodPost, "/items/new",
			"application/json", "application/json"))
		if rec.Code != http.StatusOK {
			t.Fatalf("static json request status=%d body=%q", rec.Code, rec.Body.String())
		}
		assertBodyContains(t, rec, "static-new", "route=/items/new", `id=""`)
		if atomic.LoadInt32(&newHits) != 1 {
			t.Errorf("static biz hits = %d, want 1", newHits)
		}

		// Static candidate consumes JSON but produces JSON while Accept only
		// allows text/plain -> 406 at the static node. The param candidate
		// produces text/plain and consumes XML, but the request is JSON and
		// path priority already fixed /items/new; no fallback.
		checkMediaEntries(t, r, mediaWant{code: http.StatusNotAcceptable, body: ""},
			func() *http.Request {
				return newMediaRequest(http.MethodPost, "/items/new", "application/json", "text/plain")
			})
		if atomic.LoadInt32(&newHits) != 1 || atomic.LoadInt32(&idHits) != 0 {
			t.Errorf("after 406: static biz hits=%d param biz hits=%d, want 1/0", newHits, idHits)
		}

		// The parameter route still owns /items/123 for its own media pair.
		rec = dispatch(t, r, true, newMediaRequest(http.MethodPost, "/items/123",
			"application/xml", "text/plain"))
		if rec.Code != http.StatusOK {
			t.Fatalf("param request status=%d body=%q", rec.Code, rec.Body.String())
		}
		assertBodyContains(t, rec, "param-id", "route=/items/:id", `id="123"`,
			"map=map[id:123]", "slice=id=123")
		if rec.Header().Get("Content-Type") != "text/plain" {
			t.Errorf("param Content-Type = %q, want text/plain", rec.Header().Get("Content-Type"))
		}
		if atomic.LoadInt32(&idHits) != 1 {
			t.Errorf("param biz hits = %d, want 1", idHits)
		}
	})

	t.Run("registration rejection keeps existing candidates serving", func(t *testing.T) {
		r := bunrouter.New()
		g := r.NewGroup("/reg")
		var okHits int32
		g.HandleMedia("POST", "/pair", "application/json", "application/json",
			markerHandler("reg-ok", &okHits))

		expectPanic(t, "identical normalized pair", func() {
			g.HandleMedia("POST", "/pair", "application/json", "application/json",
				markerHandler("dup", nil))
		})
		expectPanic(t, "case-variant duplicate pair", func() {
			g.HandleMedia("POST", "/pair", "Application/JSON", "Application/JSON",
				markerHandler("dup-case", nil))
		})
		for _, badConsumes := range []string{
			"text",
			"application/json; charset=utf-8",
			"*/json",
			"application/",
			"",
			"foo/bar/baz",
		} {
			bad := badConsumes
			expectPanic(t, "illegal consumes "+bad, func() {
				g.HandleMedia("POST", "/pair", bad, "application/json", markerHandler("bad-consumes", nil))
			})
		}
		for _, badProduces := range []string{
			"application/*",
			"*/*",
			"text/plain;q=1",
			"plain",
		} {
			bad := badProduces
			expectPanic(t, "illegal produces "+bad, func() {
				g.HandleMedia("POST", "/pair", "*/*", bad, markerHandler("bad-produces", nil))
			})
		}
		expectPanic(t, "mixing classic Handle after HandleMedia", func() {
			g.POST("/pair", func(w http.ResponseWriter, req bunrouter.Request) error {
				_, _ = fmt.Fprint(w, "classic-after-media")
				return nil
			})
		})

		// The original candidate still serves through both entries.
		checkMediaEntries(t, r, mediaWant{
			code:        http.StatusOK,
			body:        "reg-ok",
			contentType: "application/json",
		}, func() *http.Request {
			return newMediaRequest(http.MethodPost, "/reg/pair", "application/json", "application/json")
		})
		if got := atomic.LoadInt32(&okHits); got != 2 {
			t.Errorf("original candidate hits = %d, want 2 (both entries)", got)
		}

		// A genuinely different normalized pair is accepted and dispatches.
		var xmlHits int32
		g.HandleMedia("POST", "/pair", "application/xml", "text/plain",
			markerHandler("reg-xml", &xmlHits))
		checkMediaEntries(t, r, mediaWant{
			code:        http.StatusOK,
			body:        "reg-xml",
			contentType: "text/plain",
		}, func() *http.Request {
			return newMediaRequest(http.MethodPost, "/reg/pair", "application/xml", "text/plain")
		})
		if atomic.LoadInt32(&xmlHits) != 2 {
			t.Errorf("new xml candidate hits = %d, want 2", xmlHits)
		}

		// Classic-first registration blocks a media registration on the same
		// shape+method, including a different parameter spelling.
		rMix := bunrouter.New()
		gMix := rMix.NewGroup("/mix")
		gMix.POST("/old", func(w http.ResponseWriter, req bunrouter.Request) error {
			_, _ = fmt.Fprint(w, "old-style")
			return nil
		})
		gMix.GET("/items/:id", func(w http.ResponseWriter, req bunrouter.Request) error {
			_, _ = fmt.Fprintf(w, "old-item:%s", req.Param("id"))
			return nil
		})
		expectPanic(t, "HandleMedia after classic static route", func() {
			gMix.HandleMedia("POST", "/old", "*/*", "application/json", markerHandler("media-on-old", nil))
		})
		expectPanic(t, "HandleMedia on same param shape with different name", func() {
			gMix.HandleMedia("GET", "/items/:slug", "*/*", "application/json", markerHandler("media-on-param", nil))
		})
		checkMediaEntries(t, rMix, mediaWant{code: http.StatusOK, body: "old-style"},
			func() *http.Request {
				return httptest.NewRequest(http.MethodPost, "/mix/old", nil)
			})
		checkMediaEntries(t, rMix, mediaWant{code: http.StatusOK, body: "old-item:42"},
			func() *http.Request {
				return httptest.NewRequest(http.MethodGet, "/mix/items/42", nil)
			})
	})

	t.Run("path miss, method not allowed and normalization redirects are unchanged", func(t *testing.T) {
		r := bunrouter.New()
		r.GET("/flow/ping", func(w http.ResponseWriter, req bunrouter.Request) error {
			_, _ = fmt.Fprint(w, "pong")
			return nil
		})
		r.POST("/flow/method", func(w http.ResponseWriter, req bunrouter.Request) error {
			_, _ = fmt.Fprint(w, "post-only")
			return nil
		})
		r.GET("/flow/clean", func(w http.ResponseWriter, req bunrouter.Request) error {
			_, _ = fmt.Fprint(w, "clean")
			return nil
		})

		checkMediaEntries(t, r, mediaWant{
			code: http.StatusNotFound,
			body: "404 page not found\n",
		}, func() *http.Request {
			return httptest.NewRequest(http.MethodGet, "/flow/missing", nil)
		})

		rec := dispatch(t, r, false, httptest.NewRequest(http.MethodGet, "/flow/method", nil))
		if rec.Code != http.StatusMethodNotAllowed || rec.Body.Len() != 0 {
			t.Errorf("GET /flow/method = %d body=%q, want 405 empty", rec.Code, rec.Body.String())
		}
		rec = dispatch(t, r, true, httptest.NewRequest(http.MethodPost, "/flow/ping", nil))
		if rec.Code != http.StatusMethodNotAllowed || rec.Body.Len() != 0 {
			t.Errorf("POST /flow/ping = %d body=%q, want 405 empty", rec.Code, rec.Body.String())
		}

		// Double-slash normalization redirects to the cleaned route.
		rec = dispatch(t, r, false, httptest.NewRequest(http.MethodGet, "/flow//clean", nil))
		if rec.Code != http.StatusMovedPermanently {
			t.Errorf("double-slash status = %d, want 301 (body=%q)", rec.Code, rec.Body.String())
		}
		if loc := rec.Header().Get("Location"); loc != "/flow/clean" {
			t.Errorf("double-slash Location = %q, want /flow/clean", loc)
		}
		rec = dispatch(t, r, true, httptest.NewRequest(http.MethodGet, "/flow/ping/", nil))
		if rec.Code != http.StatusMovedPermanently {
			t.Errorf("trailing-slash status = %d, want 301", rec.Code)
		}
		if loc := rec.Header().Get("Location"); loc != "/flow/ping" {
			t.Errorf("trailing-slash Location = %q, want /flow/ping", loc)
		}

		// The redirected target itself serves normally.
		checkMediaEntries(t, r, mediaWant{code: http.StatusOK, body: "clean"},
			func() *http.Request {
				return httptest.NewRequest(http.MethodGet, "/flow/clean", nil)
			})
	})
}
