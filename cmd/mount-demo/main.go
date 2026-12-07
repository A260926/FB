//go:build tasktarget

package main

import (
	"encoding/json"
	"fmt"
	"github.com/go-zoo/bone"
	"github.com/go-zoo/bone/portal"
	"net/http"
	"net/http/httptest"
	"os"
)

func must(ok bool, s string) {
	if !ok {
		panic(s)
	}
}

type snapshot struct {
	Status   int
	Location string
}
type wire struct {
	header  http.Header
	commits []snapshot
	body    []byte
	final   bool
	flushes int
}

func (w *wire) Header() http.Header { return w.header }
func (w *wire) WriteHeader(s int) {
	if w.final {
		return
	}
	w.commits = append(w.commits, snapshot{s, w.header.Get("Location")})
	if s >= 200 || s == 101 {
		w.final = true
	}
}
func (w *wire) Write(b []byte) (int, error) {
	if !w.final {
		w.WriteHeader(200)
	}
	w.body = append(w.body, b...)
	return len(b), nil
}
func (w *wire) Flush() {
	if !w.final {
		w.WriteHeader(200)
	}
	w.flushes++
}
func main() {
	mount := func(m *bone.Mux, p string, r bone.Router) *bone.Route { return m.SubRouteWithRedirects(p, r) }
	root := portal.Host(mount)
	var f struct {
		Path            string
		ScopedLocation  string `json:"scoped_location"`
		EncodedPath     string `json:"encoded_path"`
		EncodedLocation string `json:"encoded_location"`
	}
	b, e := os.ReadFile("fixtures/mounts.json")
	if e != nil {
		panic(e)
	}
	if e = json.Unmarshal(b, &f); e != nil {
		panic(e)
	}
	q := httptest.NewRequest("GET", f.Path, nil)
	before := q.URL.String()
	w := httptest.NewRecorder()
	root.ServeHTTP(w, q)
	must(w.Code == 302 && w.Header().Get("Location") == f.ScopedLocation, "nested redirect not scoped")
	must(q.URL.String() == before, "outer URL mutated")
	nw := httptest.NewRecorder()
	root.ServeHTTP(nw, httptest.NewRequest("GET", "/embed/start", nil))
	must(nw.Header().Get("Location") == "/embed/login?return=%2Fdocs#top", "shared child remembered other mount")
	ew := httptest.NewRecorder()
	root.ServeHTTP(ew, httptest.NewRequest("GET", f.EncodedPath, nil))
	must(ew.Header().Get("Location") == f.EncodedLocation, "encoded Location changed")
	xw := httptest.NewRecorder()
	root.ServeHTTP(xw, httptest.NewRequest("GET", "/embed/external", nil))
	must(xw.Header().Get("Location") == "https://identity.example/login?x=1", "external URL rewritten")
	child := bone.New()
	child.GetFunc("/info", func(w http.ResponseWriter, r *http.Request) {
		w.Header().Set("Location", "/hint")
		w.WriteHeader(103)
		w.Header().Set("Location", "/login")
		w.WriteHeader(302)
		w.WriteHeader(302)
	})
	child.GetFunc("/stream", func(w http.ResponseWriter, r *http.Request) {
		must(w.(interface{ Unwrap() http.ResponseWriter }).Unwrap() != nil, "missing Unwrap")
		w.(http.Flusher).Flush()
		w.Header().Set("Location", "/late")
		w.WriteHeader(302)
	})
	test := bone.New()
	test.SubRouteWithRedirects("/tools", child)
	iw := &wire{header: make(http.Header)}
	test.ServeHTTP(iw, httptest.NewRequest("GET", "/tools/info", nil))
	must(len(iw.commits) == 2 && iw.commits[0].Status == 103 && iw.commits[0].Location == "/hint" && iw.commits[1].Location == "/tools/login", "informational/final boundary")
	sw := &wire{header: make(http.Header)}
	test.ServeHTTP(sw, httptest.NewRequest("GET", "/tools/stream", nil))
	must(sw.flushes == 1 && len(sw.commits) == 1 && sw.commits[0].Status == 200, "Flush did not commit")
	// Extension methods must reach the selected child before parent 405 handling.
	methods := bone.New()
	methods.Register("PROPFIND", "/caps", http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) { w.WriteHeader(207) }))
	ext := bone.New()
	ext.SubRouteWithRedirects("/dav", methods)
	exw := httptest.NewRecorder()
	ext.ServeHTTP(exw, httptest.NewRequest("PROPFIND", "/dav/caps", nil))
	must(exw.Code == 207, "mount filtered extension method")
	// Longest mount wins even though its less specific sibling was registered first.
	overlap := bone.New()
	overlap.SubRouteWithRedirects("/docs", portal.Child())
	specific := bone.New()
	specific.GetFunc("/start", func(w http.ResponseWriter, r *http.Request) {
		w.Header().Set("Location", "/special")
		w.WriteHeader(302)
	})
	matched := overlap.SubRouteWithRedirects("/docs/admin", specific)
	must(matched.Match(httptest.NewRequest("BREW", "/docs/admin/start", nil)), "Route.Match forgot mount boundary")
	ow := httptest.NewRecorder()
	overlap.ServeHTTP(ow, httptest.NewRequest("GET", "/docs/admin/start", nil))
	must(ow.Header().Get("Location") == "/docs/admin/special", "not longest mount")
	overlap.GetFunc("/docs/admin/start", func(w http.ResponseWriter, r *http.Request) { fmt.Fprint(w, "parent") })
	pw := httptest.NewRecorder()
	overlap.ServeHTTP(pw, httptest.NewRequest("GET", "/docs/admin/start", nil))
	must(pw.Body.String() == "parent", "explicit parent route lost")
	result := map[string]interface{}{"location": w.Header().Get("Location"), "second_mount": nw.Header().Get("Location"), "encoded": ew.Header().Get("Location"), "informational_count": len(iw.commits), "flushes": sw.flushes}
	out, e := json.MarshalIndent(result, "", "  ")
	if e != nil {
		panic(e)
	}
	if e = os.MkdirAll("out", 0755); e != nil {
		panic(e)
	}
	if e = os.WriteFile("out/mounts.json", out, 0644); e != nil {
		panic(e)
	}
	fmt.Println("MOUNT_DEMO nested=true shared=true encoded=true external=true informational=103,302 flush=200 parent_unchanged=true")
}
