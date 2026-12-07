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
	flag.Parse()

	// Prefer the repository's public input when launched from the repo root
	// (go run ./cmd/app or the built binary at the repo root); fall back to
	// the embedded copy so the server works from any working directory.
	input := app.DefaultScenario
	if b, err := os.ReadFile("data/scenario.json"); err == nil && len(b) > 0 {
		input = b
	}

	handler := app.NewHandler(input)
	log.Printf("偏置滚子凸轮运动设计器: http://%s  (Ctrl+C 退出)", *addr)
	srv := &http.Server{Addr: *addr, Handler: handler}
	if err := srv.ListenAndServe(); err != nil && err != http.ErrServerClosed {
		log.Fatal(err)
	}
}
