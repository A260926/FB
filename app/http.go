package app

import (
	"encoding/json"
	"io"
	"net/http"
	"os"
)

type Request struct {
	Source   string
	Schema   map[string]any
	Values   map[string]any
	Unknown  []string
	Optimize bool
}

func decode(w http.ResponseWriter, r *http.Request, in *Request) bool {
	if r.Method != "POST" {
		http.Error(w, "POST required", 405)
		return false
	}
	d := json.NewDecoder(io.LimitReader(r.Body, 1<<20))
	if err := d.Decode(in); err != nil {
		http.Error(w, err.Error(), 400)
		return false
	}
	return true
}
func Handler() http.Handler {
	m := http.NewServeMux()
	m.HandleFunc("/api/full", func(w http.ResponseWriter, r *http.Request) {
		var in Request
		if !decode(w, r, &in) {
			return
		}
		e, err := NewEngine(in.Source, in.Schema)
		if err != nil {
			http.Error(w, err.Error(), 422)
			return
		}
		out, err := e.Evaluate(in.Values)
		if err != nil {
			http.Error(w, err.Error(), 422)
			return
		}
		w.Header().Set("Content-Type", "application/json")
		json.NewEncoder(w).Encode(map[string]any{"value": out})
	})
	m.HandleFunc("/api/partial", partialHandler)
	static := http.FileServer(http.Dir("web"))
	m.HandleFunc("/", func(w http.ResponseWriter, r *http.Request) {
		// Use buffered writes; Darwin sandbox may reject the sendfile fast path.
		static.ServeHTTP(struct{ http.ResponseWriter }{w}, r)
	})
	return m
}
func LoadFixture() (Request, error) {
	var in Request
	b, e := os.ReadFile("fixtures/rule.json")
	if e == nil {
		e = json.Unmarshal(b, &in)
	}
	return in, e
}
