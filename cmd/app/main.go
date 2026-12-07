// Command app serves the observable steno candidate debug page and the
// contract HTTP API. The scenario document is the same synthetic input
// exposed at GET /input and passed to app.NewHandler.
//
//	go run ./cmd/app -addr=127.0.0.1:8080 [-input=data/scenario.json]
package main

import (
	"flag"
	"log"
	"net/http"
	"os"

	"taskapp/app"
)

func main() {
	addr := flag.String("addr", ":8080", "listen address (host:port)")
	inputPath := flag.String("input", "data/scenario.json", "path to the scenario JSON document")
	flag.Parse()

	raw, err := os.ReadFile(*inputPath)
	if err != nil {
		log.Fatalf("read scenario %q: %v", *inputPath, err)
	}
	handler := app.NewHandler(raw)
	log.Printf("steno candidate observer listening on http://%s (scenario=%s)", *addr, *inputPath)
	srv := &http.Server{Addr: *addr, Handler: handler}
	if err := srv.ListenAndServe(); err != nil && err != http.ErrServerClosed {
		log.Fatalf("server error: %v", err)
	}
}
