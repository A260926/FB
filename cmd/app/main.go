// Command app serves the manual memory-layout review tool.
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
	input := flag.String("input", "data/scenario.json", "path to the manual scenario document")
	flag.Parse()

	raw, err := os.ReadFile(*input)
	if err != nil {
		log.Fatalf("read scenario %s: %v", *input, err)
	}
	h := app.NewHandler(raw)
	log.Printf("layout review service listening on %s (input: %s)", *addr, *input)
	if err := http.ListenAndServe(*addr, h); err != nil {
		log.Fatal(err)
	}
}
