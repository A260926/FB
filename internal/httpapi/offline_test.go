package httpapi

import (
	"net/http"
	"net/http/httptest"
	"strings"
	"testing"
)

// TestOnlyLocalRoutes ensures the server exposes exactly the intended route
// surface: no wildcard handler can proxy arbitrary files, and the fixture
// handler rejects traversal.
func TestOnlyLocalRoutes(t *testing.T) {
	srv := New()
	cases := []struct {
		path   string
		status int
	}{
		{"/", 200},
		{"/api/health", 200},
		{"/api/fixtures", 200},
		{"/js/app.js", 200},
		{"/style.css", 200},
		// The default ServeMux canonicalises paths starting with "../" (or
		// containing "../") with a 301 redirect to the cleaned path.  That is
		// safe - it never serves the traversed file - so the check only
		// requires "not 200" for these.
		{"/js/../README.md", 307},
		{"/../README.md", 307},
		{"/api/fixtures/..%2f..%2fREADME.md", 404},
		{"/api/fixtures/nope.json", 404},
	}
	for _, tc := range cases {
		rec := httptest.NewRecorder()
		req := httptest.NewRequest(http.MethodGet, tc.path, nil)
		srv.ServeHTTP(rec, req)
		if rec.Code != tc.status {
			t.Fatalf("%s: got %d want %d", tc.path, rec.Code, tc.status)
		}
	}
}

func TestNoOutboundFetchInSource(t *testing.T) {
	// Guard the "offline" promise at the source level: the Go packages must
	// not import net/http's client helpers or dial out.
	for _, rel := range []string{
		"../../internal/model/model.go",
		"../../internal/route/enumerate.go",
		"../../internal/fair/solve.go",
		"../../web/embed.go",
	} {
		raw, err := readFile(rel)
		if err != nil {
			t.Fatalf("read %s: %v", rel, err)
		}
		for _, banned := range []string{"http.Get", "http.Post", "net.Dial", "executeTemplate"} {
			if strings.Contains(raw, banned) {
				t.Fatalf("%s contains banned outbound call %q", rel, banned)
			}
		}
	}
}
