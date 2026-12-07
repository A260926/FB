package main

import (
	"encoding/json"
	"fmt"
	"net/http/httptest"
	"strings"
	"testing"
)

func TestStartingApplication(t *testing.T) {
	h := newApp()
	r := httptest.NewRecorder()
	h.ServeHTTP(r, httptest.NewRequest("GET", "/api/project", nil))
	if r.Code != 200 {
		t.Fatal(r.Code)
	}
	var v map[string]any
	if json.Unmarshal(r.Body.Bytes(), &v) != nil || v["id"] == nil {
		t.Fatal("fixture")
	}
	r = httptest.NewRecorder()
	h.ServeHTTP(r, httptest.NewRequest("GET", "/", nil))
	if r.Code != 200 || !strings.Contains(r.Body.String(), "app.js") {
		t.Fatal("page")
	}
	fmt.Println("STARTING_APPLICATION_OK")
}
