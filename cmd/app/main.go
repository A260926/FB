// Command app serves the pin-route planning web application.
//
// It is a software planning/demonstration tool: it only serves the planner
// UI and JSON API and never communicates with any hardware.
package main

import (
	"flag"
	"log"
	"net/http"
	"os"

	"taskapp/app"
)

func main() {
	addr := flag.String("addr", "127.0.0.1:8080", "HTTP listen address")
	inputPath := flag.String("input", "data/scenario.json", "initial fixture JSON path (read-only starting material)")
	flag.Parse()

	raw, err := os.ReadFile(*inputPath)
	if err != nil {
		log.Fatalf("read initial fixture %s: %v", *inputPath, err)
	}
	handler := app.NewHandler(raw)

	log.Printf("电测夹具针路规划演示 (software planning only, no hardware commands)")
	log.Printf("serving %s on http://%s", *inputPath, *addr)
	srv := &http.Server{Addr: *addr, Handler: handler}
	if err := srv.ListenAndServe(); err != nil && err != http.ErrServerClosed {
		log.Fatalf("server error: %v", err)
	}
}
