package goji

import (
	"context"
	"net/http"

	"goji.io/internal"
)

/*
Mux is a HTTP multiplexer / router similar to net/http.ServeMux.

Muxes multiplex traffic between many http.Handlers by selecting the first
applicable Pattern. They then call a common middleware stack, finally passing
control to the selected http.Handler. See the documentation on the Handle
function for more information about how routing is performed, the documentation
on the Pattern type for more information about request matching, and the
documentation for the Use method for more about middleware.

Muxes cannot be configured concurrently from multiple goroutines, nor can they
be configured concurrently with requests.
*/
type Mux struct {
	handler    http.Handler
	middleware []func(http.Handler) http.Handler
	router     router
	root       bool

	// automaticMethods toggles the automatic OPTIONS and 405 responses
	// implemented by method_probe.go. It is configured at boot (typically on
	// the root Mux returned by NewMux) and defaults to false, which preserves
	// Goji's historical routing behavior exactly.
	automaticMethods bool
}

/*
NewMux returns a new Mux with no configured middleware or routes.
*/
func NewMux() *Mux {
	m := SubMux()
	m.root = true
	return m
}

/*
SubMux returns a new Mux with no configured middleware or routes, and which
inherits routing information from the passed context. This is especially useful
when using one Mux as a http.Handler registered to another "parent" Mux.

For example, a common pattern is to organize applications in a way that mirrors
the structure of its URLs: a photo-sharing site might have URLs that start with
"/users/" and URLs that start with "/albums/", and might be organized using
three Muxes:

	root := NewMux()
	users := SubMux()
	root.Handle(pat.New("/users/*"), users)
	albums := SubMux()
	root.Handle(pat.New("/albums/*"), albums)

	// e.g., GET /users/carl
	users.Handle(pat.Get("/:name"), renderProfile)
	// e.g., POST /albums/
	albums.Handle(pat.Post("/"), newAlbum)
*/
func SubMux() *Mux {
	m := &Mux{}
	m.buildChain()
	return m
}

// ServeHTTP implements net/http.Handler.
func (m *Mux) ServeHTTP(w http.ResponseWriter, r *http.Request) {
	if m.root {
		ctx := r.Context()
		ctx = context.WithValue(ctx, internal.Path, r.URL.EscapedPath())
		r = r.WithContext(ctx)
	}

	// When automatic method responses are enabled at the entry Mux, the
	// read-only method probe decides whether the request's own method reaches
	// a real route. Requests that do reach one fall through to the ordinary
	// routing and middleware pipeline below; the probe itself never runs
	// middleware or handlers.
	if m.automaticMethods && m.respondAutomaticMethods(w, r) {
		return
	}

	r = m.router.route(r)
	m.handler.ServeHTTP(w, r)
}

var _ http.Handler = &Mux{}
