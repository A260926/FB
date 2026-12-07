package main

import (
	"encoding/json"
	"fmt"
	"github.com/go-zoo/bone/portal"
	"net/http/httptest"
	"os"
)

func must(ok bool, s string) {
	if !ok {
		panic(s)
	}
}
func main() {
	b, e := os.ReadFile("fixtures/mounts.json")
	if e != nil {
		panic(e)
	}
	var f struct {
		Path           string
		LegacyLocation string `json:"legacy_location"`
	}
	if e = json.Unmarshal(b, &f); e != nil {
		panic(e)
	}
	root := portal.Host(portal.Legacy)
	q := httptest.NewRequest("GET", f.Path, nil)
	w := httptest.NewRecorder()
	root.ServeHTTP(w, q)
	must(w.Code == 302 && w.Header().Get("Location") == f.LegacyLocation, "legacy redirect")
	must(q.URL.Path == "/start", "legacy request mutation changed")
	n := httptest.NewRecorder()
	root.ServeHTTP(n, httptest.NewRequest("GET", "/tenant/console/login", nil))
	must(n.Code == 200 && n.Body.String() == "login portal", "nested login")
	ex := httptest.NewRecorder()
	root.ServeHTTP(ex, httptest.NewRequest("GET", "/embed/external", nil))
	must(ex.Header().Get("Location") == "https://identity.example/login?x=1", "external redirect")
	fmt.Println("BASELINE nested_login=200 legacy_location=/login?return=%2Fdocs#top parent_path=/start external_unchanged=true")
}
