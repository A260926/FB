package main

import (
	"example.com/mailoutbox/internal/outbox"
	"flag"
	"log"
	"net/http"
)

func main() {
	addr := flag.String("addr", "127.0.0.1:8085", "HTTP listen address")
	data := flag.String("data", "var/outbox", "exclusive spool directory")
	relay := flag.String("relay", "127.0.0.1:2525", "trusted SMTP relay address")
	flag.Parse()
	store, err := outbox.OpenStore(*data)
	if err != nil {
		log.Fatal(err)
	}
	service, err := outbox.New(store, *relay)
	if err != nil {
		log.Fatal(err)
	}
	log.Printf("mail outbox http=%s relay=%s", *addr, *relay)
	log.Fatal(http.ListenAndServe(*addr, service))
}
