// Command regionnavserver is a database-free Fir app used by the region
// navigation browser test. It supports slow and failing navigation targets, a
// same-path redirect and ordinary fir events, all driven through query
// parameters so the tests only need real link clicks and history calls.
package main

import (
	"fmt"
	"log"
	"net"
	"net/http"
	"strconv"
	"sync/atomic"
	"time"

	"github.com/livefir/fir"
)

// failOnceCount makes theme=failonce succeed on its first render (so a real
// history entry exists) and fail on every later render (so popping back to it
// exercises the navigation failure compensation path).
var failOnceCount atomic.Int64

func main() {
	controller := fir.NewController("region-nav-browser", fir.WithDisableWebsocket())
	mux := http.NewServeMux()
	// test-only hook: reset the fail-once counter so each browser test starts
	// with a renderable failonce entry.
	mux.HandleFunc("/__reset", func(w http.ResponseWriter, r *http.Request) {
		failOnceCount.Store(0)
		w.WriteHeader(http.StatusNoContent)
	})
	mux.HandleFunc("/fir.js", func(w http.ResponseWriter, r *http.Request) {
		http.ServeFile(w, r, "alpinejs-plugin/dist/fir.min.js")
	})
	mux.HandleFunc("/alpine.js", func(w http.ResponseWriter, r *http.Request) {
		http.ServeFile(w, r, "task_support/static/alpine.min.js")
	})

	mux.Handle("/", controller.RouteFunc(func() fir.RouteOptions {
		return fir.RouteOptions{
			fir.ID("region-nav-browser"),
			fir.Content("alpinejs-plugin/test/regionnavserver/page.html"),
			fir.ErrorContent("alpinejs-plugin/test/regionnavserver/error.html"),
			fir.NavigationRegion("themes"),
			fir.OnLoad(func(ctx fir.RouteContext) error {
				q := ctx.Request().URL.Query()
				if delay := q.Get("delay"); delay != "" {
					if ms, err := strconv.Atoi(delay); err == nil && ms > 0 {
						time.Sleep(time.Duration(ms) * time.Millisecond)
					}
				}
				switch q.Get("theme") {
				case "fail":
					return ctx.Status(http.StatusNotFound, fmt.Errorf("theme unavailable"))
				case "failonce":
					if failOnceCount.Add(1) > 1 {
						return ctx.Status(http.StatusNotFound, fmt.Errorf("theme unavailable on revisit"))
					}
				case "redir":
					return ctx.Redirect("/?theme=b", http.StatusFound)
				}
				theme := q.Get("theme")
				if theme == "" {
					theme = "a"
				}
				// a fresh nonce per render proves pop navigation re-GETs
				// instead of reusing cached HTML.
				nonce := time.Now().UnixNano()
				return ctx.Data(map[string]any{
					"theme":       theme,
					"nonce":       nonce,
					"eventTarget": "event-" + theme,
				})
			}),
			fir.OnEvent("ping", func(ctx fir.RouteContext) error {
				var req struct {
					Delay int `json:"delay"`
				}
				if err := ctx.Bind(&req); err != nil {
					return err
				}
				if req.Delay > 0 {
					time.Sleep(time.Duration(req.Delay) * time.Millisecond)
				}
				return ctx.KV("eventTarget", "pong")
			}),
		}
	}))

	listener, err := net.Listen("tcp", "127.0.0.1:0")
	if err != nil {
		log.Fatal(err)
	}
	fmt.Printf("REGION_NAV_TEST_SERVER http://%s\n", listener.Addr())
	log.Fatal(http.Serve(listener, mux))
}
