package main

import (
	"flag"
	"github.com/emersion/go-ical/app"
	"log"
	"net/http"
)

func main() {
	mode := flag.String("mode", "receipts", "inbox mode")
	flag.Parse()
	h, e := app.NewHandler(*mode)
	if e != nil {
		log.Fatal(e)
	}
	log.Print("http://127.0.0.1:8080")
	log.Fatal(http.ListenAndServe("127.0.0.1:8080", h))
}
