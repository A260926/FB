package outbox

import (
	"encoding/json"
	"errors"
	"net/http"
	"strings"
)

func respond(w http.ResponseWriter, status int, value any) {
	w.Header().Set("Content-Type", "application/json")
	w.WriteHeader(status)
	json.NewEncoder(w).Encode(value)
}
func (s *Service) ServeHTTP(w http.ResponseWriter, r *http.Request) {
	if r.Method == "POST" && r.URL.Path == "/jobs" {
		var j Job
		if err := json.NewDecoder(http.MaxBytesReader(w, r.Body, 1<<20)).Decode(&j); err != nil {
			respond(w, 400, map[string]string{"error": err.Error()})
			return
		}
		j, err := s.Create(j)
		if err != nil {
			respond(w, 400, map[string]string{"error": err.Error()})
			return
		}
		respond(w, 201, j)
		return
	}
	parts := strings.Split(strings.Trim(r.URL.Path, "/"), "/")
	if len(parts) < 2 || parts[0] != "jobs" {
		http.NotFound(w, r)
		return
	}
	var j Job
	var err error
	if r.Method == "GET" && len(parts) == 2 {
		j, err = s.Get(parts[1])
	} else if r.Method == "POST" && len(parts) == 3 && parts[2] == "attempt" {
		j, err = s.Attempt(r.Context(), parts[1])
	} else {
		http.NotFound(w, r)
		return
	}
	if errors.Is(err, ErrNotFound) {
		respond(w, 404, map[string]string{"error": err.Error()})
		return
	}
	if err != nil {
		respond(w, 500, map[string]any{"error": err.Error(), "job": j})
		return
	}
	respond(w, 200, j)
}
