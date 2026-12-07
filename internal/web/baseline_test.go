package web_test

import (
	"example.com/workbench/internal/session"
	"example.com/workbench/internal/web"
	"net/http/httptest"
	"path/filepath"
	"strings"
	"testing"
)

func TestBaselineHTTP(t *testing.T) {
	root, _ := filepath.Abs("../..")
	s, err := session.Open(root+"/build/workbench", root+"/build/actor")
	if err != nil {
		t.Fatal(err)
	}
	defer s.Close()
	h := web.Handler(s)
	for _, p := range []string{"/", "/api/snapshot"} {
		w := httptest.NewRecorder()
		h.ServeHTTP(w, httptest.NewRequest("GET", p, nil))
		if w.Code != 200 {
			t.Fatalf("%s status=%d", p, w.Code)
		}
		if p == "/" && !strings.Contains(w.Body.String(), "/api/input") {
			t.Fatal("missing input page")
		}
	}
	w := httptest.NewRecorder()
	h.ServeHTTP(w, httptest.NewRequest("POST", "/api/input", strings.NewReader("{")))
	if w.Code != 400 {
		t.Fatal("invalid body accepted")
	}
	w = httptest.NewRecorder()
	h.ServeHTTP(w, httptest.NewRequest("GET", "/api/run", nil))
	if w.Code != 405 {
		t.Fatal("run accepted GET")
	}
	t.Log("HTTP_BASELINE page=true snapshot=true malformed=400 method=405")
}
