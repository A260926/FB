// Existing Chi behavior only. This program does not implement named routes.
package main

import (
	"fmt"
	"net/http"
	"net/http/httptest"
	"reflect"
	"strings"

	"github.com/go-chi/chi/v5"
)

func main() {
	checks := 0
	eq := func(got, want any) {
		checks++
		if !reflect.DeepEqual(got, want) {
			panic(fmt.Sprintf("check %d got=%#v want=%#v", checks, got, want))
		}
	}
	events := []string{}
	record := func(name string) func(http.Handler) http.Handler {
		return func(next http.Handler) http.Handler {
			return http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
				events = append(events, name+"+")
				next.ServeHTTP(w, r)
				events = append(events, name+"-")
			})
		}
	}
	root := chi.NewRouter()
	root.Use(record("root"))
	child := chi.NewRouter()
	child.Use(record("child"))
	child.With(record("leaf")).Get("/entries/{slug}", func(w http.ResponseWriter, r *http.Request) {
		events = append(events, "handler")
		eq(r.PathValue("tenant"), chi.URLParam(r, "tenant"))
		eq(r.PathValue("slug"), chi.URLParam(r, "slug"))
		fmt.Fprintf(w, "%s|%s|%s", chi.URLParam(r, "tenant"), chi.URLParam(r, "slug"), r.Pattern)
	})
	child.Get("/entries/new", func(w http.ResponseWriter, r *http.Request) { fmt.Fprint(w, "NEW") })
	root.With(record("mount")).Mount("/public/{tenant}", child)
	root.Mount("/embed/{tenant}", child)
	request := func(method, path string) (int, string) {
		events = events[:0]
		w := httptest.NewRecorder()
		root.ServeHTTP(w, httptest.NewRequest(method, path, nil))
		return w.Code, w.Body.String()
	}
	code, body := request("GET", "/public/acme/entries/alpha")
	eq(code, 200)
	eq(body, "acme|alpha|/public/{tenant}/entries/{slug}")
	eq(events, []string{"root+", "mount+", "child+", "leaf+", "handler", "leaf-", "child-", "mount-", "root-"})
	code, body = request("GET", "/embed/demo/entries/beta")
	eq(code, 200)
	eq(body, "demo|beta|/embed/{tenant}/entries/{slug}")
	code, body = request("GET", "/public/acme/entries/new")
	eq(code, 200)
	eq(body, "NEW")
	code, body = request("GET", "/public/acme/entries/x%2Fy")
	eq(code, 200)
	eq(body, "acme|x%2Fy|/public/{tenant}/entries/{slug}")
	code, _ = request("POST", "/public/acme/entries/alpha")
	eq(code, 405)
	code, _ = request("GET", "/public/acme/missing")
	eq(code, 404)
	before := len(events)
	ctx := chi.NewRouteContext()
	eq(root.Find(ctx, "GET", "/public/acme/entries/alpha"), "/public/{tenant}/entries/{slug}")
	eq(ctx.URLParam("tenant"), "acme")
	eq(ctx.URLParam("slug"), "alpha")
	eq(len(events), before)
	ctx.Reset()
	eq(root.Find(ctx, "POST", "/public/acme/entries/alpha"), "")
	clone := chi.NewRouteContext()
	root.Match(clone, "GET", "/embed/demo/entries/beta")
	saved := clone.Clone()
	clone.Reset()
	eq(saved.URLParam("slug"), "beta")
	eq(saved.RoutePattern(), "/embed/{tenant}/entries/{slug}")
	walkCount := 0
	err := chi.Walk(root, func(method, route string, h http.Handler, mws ...func(http.Handler) http.Handler) error {
		if method == "GET" && strings.Contains(route, "/entries/") {
			walkCount++
		}
		return nil
	})
	eq(err, nil)
	eq(walkCount, 4)
	// Use separate already-configured routers for independent existing capabilities.
	regex := chi.NewRouter()
	regex.Get("/codes/{id:[0-9]{2,4}}", func(w http.ResponseWriter, r *http.Request) { fmt.Fprint(w, r.PathValue("id")) })
	rw := httptest.NewRecorder()
	regex.ServeHTTP(rw, httptest.NewRequest("GET", "/codes/123", nil))
	eq(rw.Code, 200)
	eq(rw.Body.String(), "123")
	rw = httptest.NewRecorder()
	regex.ServeHTTP(rw, httptest.NewRequest("GET", "/codes/1a", nil))
	eq(rw.Code, 404)
	replacement := chi.NewRouter()
	replacement.Get("/{id}", func(w http.ResponseWriter, r *http.Request) { fmt.Fprint(w, "old") })
	replacement.Get("/{id}", func(w http.ResponseWriter, r *http.Request) { fmt.Fprint(w, "new") })
	rw = httptest.NewRecorder()
	replacement.ServeHTTP(rw, httptest.NewRequest("GET", "/x", nil))
	eq(rw.Body.String(), "new")
	fmt.Printf("CHI_BASELINE_OK checks=%d shared_mounts=2 raw_param=x%%2Fy lookup_side_effects=0 static_priority=NEW replacement=new\n", checks)
}
