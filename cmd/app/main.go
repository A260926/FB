package main

import (
	"flag"
	"log"
	"net/http"
	"os"
	"taskapp/app"
)

func main() {
	addr := flag.String("addr", "127.0.0.1:8080", "listen address")
	inputPath := flag.String("input", "data/scenario.json", "path to the synthetic project input")
	flag.Parse()
	raw, err := os.ReadFile(*inputPath)
	if err != nil {
		log.Fatalf("read input: %v", err)
	}
	h := app.NewHandler(raw)
	log.Printf("offline certificate authorization workbench listening on http://%s", *addr)
	if err := http.ListenAndServe(*addr, h); err != nil {
		log.Fatalf("serve: %v", err)
	}
}
