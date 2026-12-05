// Command teachpoint serves the offline teach-point management app.
// It never talks to a robot: all endpoints operate on Cartesian poses.
package main

import (
	"encoding/json"
	"errors"
	"flag"
	"log"
	"net/http"
	"sync"

	"teachpoint/internal/project"
	"teachpoint/internal/transform"
)

type server struct {
	mu       sync.Mutex
	proj     *project.Project
	dataPath string
	webRoot  string
}

func main() {
	addr := flag.String("addr", "127.0.0.1:8080", "listen address")
	projPath := flag.String("project", "examples/eccentric-tilted.json", "project file to load and save")
	flag.Parse()

	proj, err := project.Load(*projPath)
	if err != nil {
		log.Fatalf("load project: %v", err)
	}
	s := &server{proj: proj, dataPath: *projPath, webRoot: "web"}

	log.Printf("teachpoint app on http://%s (project %s)", *addr, *projPath)
	if err := http.ListenAndServe(*addr, s.routes()); err != nil {
		log.Fatal(err)
	}
}

func (s *server) routes() *http.ServeMux {
	mux := http.NewServeMux()
	mux.HandleFunc("GET /api/state", s.handleState)
	mux.HandleFunc("PUT /api/state", s.handleReplace)
	mux.HandleFunc("POST /api/recalibrate", s.handleRecalibrate)
	mux.HandleFunc("GET /api/path/{pathID}/samples", s.handleSamples)
	mux.HandleFunc("POST /api/save", s.handleSave)
	mux.Handle("/", http.FileServer(http.Dir(s.webRoot)))
	return mux
}

func writeJSON(w http.ResponseWriter, status int, v any) {
	w.Header().Set("Content-Type", "application/json; charset=utf-8")
	w.Header().Set("Cache-Control", "no-store")
	w.WriteHeader(status)
	_ = json.NewEncoder(w).Encode(v)
}

func writeErr(w http.ResponseWriter, status int, err error) {
	writeJSON(w, status, map[string]string{"error": err.Error()})
}

func (s *server) handleState(w http.ResponseWriter, r *http.Request) {
	s.mu.Lock()
	defer s.mu.Unlock()
	writeJSON(w, http.StatusOK, s.proj)
}

func (s *server) handleReplace(w http.ResponseWriter, r *http.Request) {
	var p project.Project
	if err := json.NewDecoder(r.Body).Decode(&p); err != nil {
		writeErr(w, http.StatusBadRequest, err)
		return
	}
	if err := p.Validate(); err != nil {
		writeErr(w, http.StatusBadRequest, err)
		return
	}
	s.mu.Lock()
	defer s.mu.Unlock()
	if err := project.Save(&p, s.dataPath); err != nil {
		writeErr(w, http.StatusInternalServerError, err)
		return
	}
	s.proj = &p
	writeJSON(w, http.StatusOK, s.proj)
}

type recalibrateRequest struct {
	FrameID string              `json:"frameId"`
	Mode    string              `json:"mode"`
	NewBase transform.Transform `json:"newBase"`
}

func (s *server) handleRecalibrate(w http.ResponseWriter, r *http.Request) {
	var req recalibrateRequest
	if err := json.NewDecoder(r.Body).Decode(&req); err != nil {
		writeErr(w, http.StatusBadRequest, err)
		return
	}
	// The mode must name one of the two distinct semantics; there is no
	// implicit default that could merge them into one kind of save.
	if req.Mode != project.ModeKeepWorld && req.Mode != project.ModeMoveWithFrame {
		writeErr(w, http.StatusBadRequest, errors.New("mode must be keep_world or move_with_frame"))
		return
	}

	s.mu.Lock()
	defer s.mu.Unlock()

	work := s.proj.Clone()
	var result project.RecalibrationResult
	var err error
	if req.Mode == project.ModeKeepWorld {
		result, err = work.RecalibrateKeepWorld(req.FrameID, req.NewBase)
	} else {
		result, err = work.RecalibrateMoveWithFrame(req.FrameID, req.NewBase)
	}
	if err != nil {
		writeErr(w, http.StatusBadRequest, err)
		return
	}
	if err := project.Save(work, s.dataPath); err != nil {
		writeErr(w, http.StatusInternalServerError, err)
		return
	}
	s.proj = work
	writeJSON(w, http.StatusOK, map[string]any{"result": result, "project": s.proj})
}

func (s *server) handleSamples(w http.ResponseWriter, r *http.Request) {
	pathID := r.PathValue("pathID")
	s.mu.Lock()
	defer s.mu.Unlock()
	samples, err := s.proj.ResolvePath(pathID)
	if err != nil {
		writeErr(w, http.StatusBadRequest, err)
		return
	}
	writeJSON(w, http.StatusOK, map[string]any{"samples": samples})
}

func (s *server) handleSave(w http.ResponseWriter, r *http.Request) {
	s.mu.Lock()
	defer s.mu.Unlock()
	if err := project.Save(s.proj, s.dataPath); err != nil {
		writeErr(w, http.StatusInternalServerError, err)
		return
	}
	writeJSON(w, http.StatusOK, map[string]string{"saved": s.dataPath})
}
