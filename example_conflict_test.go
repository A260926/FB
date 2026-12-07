// Copyright 2012 The Gorilla Authors. All rights reserved.
// Use of this source code is governed by a BSD-style
// license that can be found in the LICENSE file.

package mux_test

import (
	"fmt"
	"log"
	"net/http"

	"github.com/gorilla/mux"
)

// This example runs the static conflict analysis before the server starts
// and prints the names of every pair of routes that can accept the same
// request, together with a concrete method/path witness. No handler is
// executed and no request is ever sent during the analysis.
func ExampleRouter_AnalyzeConflicts() {
	r := mux.NewRouter()
	noOp := http.HandlerFunc(func(http.ResponseWriter, *http.Request) {})

	r.Handle("/v/{id:[0-9]+}", noOp).Methods("GET").Name("numeric")
	r.Handle("/v/12", noOp).Methods("GET").Name("exact")
	r.Handle("/v/12", noOp).Methods("POST").Name("post-only")

	// Call this before http.ListenAndServe: it only reads route
	// definitions. The budgets bound automaton work per pair.
	conflicts, err := r.AnalyzeConflicts(4096, 128)
	if err != nil {
		log.Fatalf("startup conflict analysis failed: %v", err)
	}
	for _, c := range conflicts {
		fmt.Printf("conflict: %q <-> %q | witness: %s %s\n",
			c.RouteA.GetName(), c.RouteB.GetName(), c.Method, c.Path)
	}
	// Output:
	// conflict: "numeric" <-> "exact" | witness: GET /v/12
}
