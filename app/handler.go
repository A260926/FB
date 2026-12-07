package app

import (
	_ "embed"
	"encoding/json"
	"errors"
	"io"
	"net/http"
	"sync"

	"taskapp/starter"
)

//go:embed index.html
var indexHTML []byte

const maxFixtureBytes = 1 << 20

// Handler is the application HTTP handler. It serves the interactive planner
// page, the immutable /input raw starting material and the JSON API.
type Handler struct {
	mux http.Handler

	mu    sync.RWMutex
	graph *Fixture
	raw   []byte
	err   error // current graph state error (nil once a valid fixture is loaded)
}

// NewHandler builds the application handler from the initial fixture JSON.
// The initial bytes are also served read-only at /input. A parse/validation
// failure of the initial document does not panic: API requests answer with
// HTTP 400 and an explicit JSON error.
func NewHandler(input []byte) http.Handler {
	h := &Handler{raw: append([]byte(nil), input...)}
	if g, err := parseFixture(input); err != nil {
		h.err = err
	} else {
		h.graph = g
	}

	mux := http.NewServeMux()
	mux.HandleFunc("GET /", h.serveIndex)
	mux.HandleFunc("GET /index.html", h.serveIndex)
	mux.Handle("GET /input", starter.NewReader(input))
	mux.HandleFunc("GET /api/graph", h.handleGetGraph)
	mux.HandleFunc("PUT /api/graph", h.handlePutGraph)
	mux.HandleFunc("POST /api/plan", h.handlePlan)
	h.mux = mux
	return h
}

// ServeHTTP implements http.Handler.
func (h *Handler) ServeHTTP(w http.ResponseWriter, r *http.Request) {
	h.mux.ServeHTTP(w, r)
}

func writeJSON(w http.ResponseWriter, status int, v any) {
	w.Header().Set("Content-Type", "application/json; charset=utf-8")
	w.WriteHeader(status)
	_ = json.NewEncoder(w).Encode(v)
}

func writeError(w http.ResponseWriter, status int, err error) {
	writeJSON(w, status, map[string]any{"error": err.Error()})
}

func (h *Handler) serveIndex(w http.ResponseWriter, r *http.Request) {
	if r.URL.Path != "/" && r.URL.Path != "/index.html" {
		http.NotFound(w, r)
		return
	}
	w.Header().Set("Content-Type", "text/html; charset=utf-8")
	w.Header().Set("Cache-Control", "no-store")
	_, _ = w.Write(indexHTML)
}

func (h *Handler) current() (*Fixture, []byte, error) {
	h.mu.RLock()
	defer h.mu.RUnlock()
	if h.err != nil {
		return nil, nil, h.err
	}
	return h.graph, append([]byte(nil), h.raw...), nil
}

func (h *Handler) handleGetGraph(w http.ResponseWriter, r *http.Request) {
	_, raw, err := h.current()
	if err != nil {
		writeError(w, http.StatusBadRequest, err)
		return
	}
	w.Header().Set("Content-Type", "application/json; charset=utf-8")
	w.WriteHeader(http.StatusOK)
	_, _ = w.Write(raw)
}

func (h *Handler) handlePutGraph(w http.ResponseWriter, r *http.Request) {
	body, err := io.ReadAll(io.LimitReader(r.Body, maxFixtureBytes+1))
	if err != nil {
		writeError(w, http.StatusBadRequest, errors.New("cannot read request body"))
		return
	}
	if len(body) > maxFixtureBytes {
		writeError(w, http.StatusBadRequest, errors.New("fixture too large (max 1 MiB)"))
		return
	}
	// Decode once to reject syntactically invalid JSON and validate fully.
	g, perr := parseFixture(body)
	if perr != nil {
		// Invalid replacement: keep the current graph untouched.
		writeError(w, http.StatusBadRequest, perr)
		return
	}
	h.mu.Lock()
	h.graph = g
	h.raw = append([]byte(nil), body...)
	h.err = nil
	h.mu.Unlock()
	writeJSON(w, http.StatusOK, g)
}

func (h *Handler) handlePlan(w http.ResponseWriter, r *http.Request) {
	// The request body is the empty options object per CONTRACT; drain it so
	// keep-alive connections are reusable but never influence the plan.
	if r.Body != nil {
		_, _ = io.Copy(io.Discard, io.LimitReader(r.Body, maxFixtureBytes))
	}
	g, _, err := h.current()
	if err != nil {
		writeError(w, http.StatusBadRequest, err)
		return
	}
	plan, failure := Solve(g)
	if failure != nil {
		writeJSON(w, http.StatusOK, failure)
		return
	}
	writeJSON(w, http.StatusOK, plan)
}
