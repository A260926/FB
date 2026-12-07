package main

import (
	"github.com/expr-lang/expr/app"
	"log"
	"net/http"
)

func main() {
	log.Println("rule form http://127.0.0.1:8080")
	log.Fatal(http.ListenAndServe("127.0.0.1:8080", app.Handler()))
}
