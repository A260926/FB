package main

import (
	"embed"
	"encoding/json"
	"errors"
	"fmt"
	"io/fs"
	"log"
	"net"
	"net/http"
	"os"
	"sync"
)

//go:embed web/* fixtures/*.json
var assets embed.FS

type server struct {
	mu      sync.RWMutex
	project *Project
}

type solveRequest struct {
	Target [][]*int `json:"target"`
	Locks  *Locks   `json:"locks"`
}

type errorBody struct {
	Error string `json:"error"`
}

func writeJSON(w http.ResponseWriter, status int, v any) {
	w.Header().Set("Content-Type", "application/json")
	w.WriteHeader(status)
	_ = json.NewEncoder(w).Encode(v)
}

func writeError(w http.ResponseWriter, status int, format string, args ...any) {
	writeJSON(w, status, errorBody{Error: fmt.Sprintf(format, args...)})
}

func (s *server) handleProject(w http.ResponseWriter, r *http.Request) {
	s.mu.RLock()
	defer s.mu.RUnlock()
	writeJSON(w, http.StatusOK, cloneProject(s.project))
}

func (s *server) handleSolve(w http.ResponseWriter, r *http.Request) {
	var req solveRequest
	dec := json.NewDecoder(r.Body)
	dec.DisallowUnknownFields()
	if err := dec.Decode(&req); err != nil {
		writeError(w, http.StatusUnprocessableEntity, "invalid JSON body: %v", err)
		return
	}
	if req.Target == nil {
		writeError(w, http.StatusUnprocessableEntity, "target is required")
		return
	}
	locks := Locks{}
	if req.Locks != nil {
		locks = *req.Locks
	}

	s.mu.RLock()
	base := cloneProject(s.project)
	s.mu.RUnlock()

	if err := validateSolveRequest(base, req.Target, locks); err != nil {
		writeError(w, http.StatusUnprocessableEntity, "%v", err)
		return
	}
	sol, fail := solve(base, req.Target, locks)
	if fail != nil {
		writeJSON(w, http.StatusOK, Solution{
			Feasible:          false,
			Reason:            fail.reason,
			ContradictionRows: fail.rows,
		})
		return
	}
	writeJSON(w, http.StatusOK, sol)
}

func (s *server) handleApply(w http.ResponseWriter, r *http.Request) {
	var prop Proposal
	dec := json.NewDecoder(r.Body)
	dec.DisallowUnknownFields()
	if err := dec.Decode(&prop); err != nil {
		writeError(w, http.StatusUnprocessableEntity, "invalid JSON body: %v", err)
		return
	}

	s.mu.Lock()
	defer s.mu.Unlock()
	if err := validateProposal(s.project, &prop); err != nil {
		writeError(w, http.StatusUnprocessableEntity, "%v", err)
		return
	}
	if err := checkLocks(s.project, &prop); err != nil {
		writeError(w, http.StatusUnprocessableEntity, "%v", err)
		return
	}
	nextTieup := make([][]int, len(prop.Tieup))
	for i := range prop.Tieup {
		nextTieup[i] = append([]int(nil), prop.Tieup[i]...)
	}
	s.project.Tieup = nextTieup
	for i := range s.project.Treadling {
		s.project.Treadling[i] = prop.Treadling[i]
	}
	writeJSON(w, http.StatusOK, cloneProject(s.project))
}

// checkLocks 保证 apply 的候选不破坏当前锁定。
func checkLocks(p *Project, prop *Proposal) error {
	for _, lk := range p.Locks.Tieup {
		if prop.Tieup[lk.Treadle][lk.Shaft] != lk.Value {
			return fmt.Errorf("proposal violates tieup lock at treadle %d shaft %d (locked to %d)",
				lk.Treadle, lk.Shaft, lk.Value)
		}
	}
	for _, lk := range p.Locks.Treadling {
		if prop.Treadling[lk.Pick] != lk.Treadle {
			return fmt.Errorf("proposal violates treadling lock at pick %d (locked to treadle %d)",
				lk.Pick, lk.Treadle)
		}
	}
	return nil
}

func (s *server) handleExport(w http.ResponseWriter, r *http.Request) {
	s.mu.RLock()
	defer s.mu.RUnlock()
	w.Header().Set("Content-Type", "application/json")
	w.Header().Set("Content-Disposition", `attachment; filename="loom-project.json"`)
	_ = json.NewEncoder(w).Encode(cloneProject(s.project))
}

// handleImport 用与导出相同的完整格式重载草图，尺寸与 threading 也一并替换。
func (s *server) handleImport(w http.ResponseWriter, r *http.Request) {
	var p Project
	dec := json.NewDecoder(r.Body)
	dec.DisallowUnknownFields()
	if err := dec.Decode(&p); err != nil {
		writeError(w, http.StatusUnprocessableEntity, "invalid JSON body: %v", err)
		return
	}
	if err := validateProject(&p); err != nil {
		writeError(w, http.StatusUnprocessableEntity, "%v", err)
		return
	}
	s.mu.Lock()
	s.project = &p
	s.mu.Unlock()
	writeJSON(w, http.StatusOK, cloneProject(&p))
}

func loadInitialProject() *Project {
	b, err := assets.ReadFile("fixtures/project.json")
	if err != nil {
		log.Fatal(err)
	}
	var p Project
	if err := json.Unmarshal(b, &p); err != nil {
		log.Fatalf("invalid embedded fixture: %v", err)
	}
	if err := validateProject(&p); err != nil {
		log.Fatalf("embedded fixture fails validation: %v", err)
	}
	return &p
}

func newApp() http.Handler {
	s := &server{project: loadInitialProject()}
	m := http.NewServeMux()
	m.HandleFunc("GET /api/project", s.handleProject)
	m.HandleFunc("POST /api/solve", s.handleSolve)
	m.HandleFunc("POST /api/apply", s.handleApply)
	m.HandleFunc("GET /api/export", s.handleExport)
	m.HandleFunc("POST /api/import", s.handleImport)
	m.HandleFunc("/api/", func(w http.ResponseWriter, r *http.Request) {
		writeError(w, http.StatusNotFound, "unknown API path: %s", r.URL.Path)
	})
	web, err := fs.Sub(assets, "web")
	if err != nil {
		panic(err)
	}
	m.Handle("/", http.FileServer(http.FS(web)))
	return m
}

func main() {
	addr := os.Getenv("APP_ADDR")
	if addr == "" {
		addr = "127.0.0.1:0"
	}
	l, err := net.Listen("tcp", addr)
	if err != nil {
		log.Fatal(err)
	}
	fmt.Println("APP_URL=http://" + l.Addr().String())
	err = http.Serve(l, newApp())
	if err != nil && !errors.Is(err, http.ErrServerClosed) {
		log.Fatal(err)
	}
}
