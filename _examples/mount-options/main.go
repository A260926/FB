// Package main demonstrates mounting the SAME chi sub-router at two
// different application entry points (/console/{tenant} and
// /embed/{tenant}) while giving each mount its own NotFound and
// MethodNotAllowed handlers.
//
// The shared `portal` router - its routes and middleware stack - is built
// exactly once. Each MountWithOptions call creates an independent mount
// instance; per-request the mount chain (console vs embed) is carried on
// chi's routing context through every nested router, so an unknown path or
// unsupported method always renders the error page of the entry the request
// actually came through. Registering console first can never leak its error
// handlers into embed.
//
// Run:
//
//	go run ./_examples/mount-options
//
// Then try:
//
//	curl -i http://localhost:3333/console/acme/home
//	curl -i http://localhost:3333/embed/zenith/home
//	curl -i http://localhost:3333/console/acme/widget/item/42
//	curl -i http://localhost:3333/embed/zenith/widget/item/7
//	curl -i http://localhost:3333/console/acme/unknown
//	curl -i http://localhost:3333/embed/zenith/widget/unknown
//	curl -i -X POST http://localhost:3333/console/acme/home
//	curl -i -X POST http://localhost:3333/embed/zenith/widget/only-get
package main

import (
	"fmt"
	"log"
	"net/http"

	"github.com/go-chi/chi/v5"
	"github.com/go-chi/chi/v5/middleware"
)

// entryError renders the per-mount error page for one application entry.
// The entry name is captured by the closure that configures the mount; the
// tenant and accumulated route pattern come from the request's chi context,
// which follows the request through the shared and nested routers.
func entryError(entry string, status int, label string) http.HandlerFunc {
	return func(w http.ResponseWriter, r *http.Request) {
		rctx := chi.RouteContext(r.Context())
		tenant := chi.URLParam(r, "tenant")

		w.Header().Set("Content-Type", "text/plain; charset=utf-8")
		w.Header().Set("X-Entry", entry)
		w.WriteHeader(status)

		fmt.Fprintf(w,
			"[%s] %s\n"+
				"tenant: %s\n"+
				"request path: %s\n"+
				"route pattern so far: %s\n",
			entry, label, tenant, r.URL.Path, rctx.RoutePattern())
	}
}

// buildPortal builds the shared sub-router once. Both entry mounts use this
// exact *chi.Mux value; nothing here knows whether it is served under
// /console or /embed.
func buildPortal() *chi.Mux {
	portal := chi.NewRouter()

	// Internal middleware is maintained a single time and runs for requests
	// entering through either mount, including requests that end in the
	// mount-specific error handlers.
	portal.Use(middleware.RequestID)
	portal.Use(middleware.RealIP)
	portal.Use(middleware.Logger)
	portal.Use(middleware.Recoverer)

	portal.Get("/home", func(w http.ResponseWriter, r *http.Request) {
		fmt.Fprintf(w, "portal home: tenant=%s, pattern=%s\n",
			chi.URLParam(r, "tenant"), chi.RouteContext(r.Context()).RoutePattern())
	})

	// A second shared nesting layer: the widget router is mounted inside
	// portal with the ordinary Mount call. The entry-specific error handlers
	// still resolve through the per-request mount chain from this depth.
	widget := chi.NewRouter()
	widget.Get("/item/{id}", func(w http.ResponseWriter, r *http.Request) {
		fmt.Fprintf(w, "widget item: id=%s tenant=%s, pattern=%s\n",
			chi.URLParam(r, "id"), chi.URLParam(r, "tenant"),
			chi.RouteContext(r.Context()).RoutePattern())
	})
	widget.Get("/only-get", func(w http.ResponseWriter, r *http.Request) {
		fmt.Fprintln(w, "widget only-get")
	})
	portal.Mount("/widget", widget)

	return portal
}

func newApp() http.Handler {
	portal := buildPortal()

	app := chi.NewRouter()
	app.Use(middleware.Recoverer)

	// Entry 1: the console application, with its own 404/405 pages.
	app.MountWithOptions("/console/{tenant}", portal,
		chi.WithMountNotFound(entryError("console", http.StatusNotFound, "console route not found")),
		chi.WithMountMethodNotAllowed(entryError("console", http.StatusMethodNotAllowed, "console method not allowed")),
	)

	// Entry 2: the embed application. Same portal object, same routes and
	// middleware, independent mount instance and independent error pages.
	// Registration order has no effect on error resolution: each request
	// carries the mount instance it actually entered.
	app.MountWithOptions("/embed/{tenant}", portal,
		chi.WithMountNotFound(entryError("embed", http.StatusNotFound, "embed route not found")),
		chi.WithMountMethodNotAllowed(entryError("embed", http.StatusMethodNotAllowed, "embed method not allowed")),
	)

	return app
}

func main() {
	app := newApp()

	addr := ":3333"
	log.Printf("mount-options example listening on http://localhost%s", addr)
	log.Fatal(http.ListenAndServe(addr, app))
}
