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

	switch {
	case r.Method == "GET" && len(parts) == 2:
		j, err := s.Get(parts[1])
		writeResult(w, j, err)
	case r.Method == "POST" && len(parts) == 3 && parts[2] == "attempt":
		j, err := s.Attempt(r.Context(), parts[1])
		writeResult(w, j, err)
	case r.Method == "POST" && len(parts) == 3 && parts[2] == "resolve":
		var req ResolveRequest
		if err := json.NewDecoder(http.MaxBytesReader(w, r.Body, 1<<20)).Decode(&req); err != nil {
			respond(w, 400, map[string]string{"error": err.Error()})
			return
		}
		j, err := s.Resolve(parts[1], req)
		writeResult(w, j, err)
	default:
		http.NotFound(w, r)
	}
}

func writeResult(w http.ResponseWriter, j Job, err error) {
	switch {
	case errors.Is(err, ErrNotFound):
		respond(w, 404, map[string]string{"error": err.Error()})
	case errors.Is(err, ErrConflict), errors.Is(err, ErrStaleRevision):
		respond(w, 409, map[string]any{"error": err.Error(), "job": j})
	case errors.Is(err, ErrInvalidRequest):
		respond(w, 400, map[string]any{"error": err.Error(), "job": j})
	case err != nil:
		respond(w, 500, map[string]any{"error": err.Error(), "job": j})
	default:
		respond(w, 200, j)
	}
}
