// Package httpapi exposes the solver as a small offline HTTP API and serves
// the editor page.  It has no external dependencies and never dials out.
package httpapi

import (
	"encoding/json"
	"io"
	"net/http"
	"strings"

	"forkrelay/fixtures"
	"forkrelay/internal/fair"
	"forkrelay/internal/model"
	"forkrelay/internal/route"
	"forkrelay/web"
)

type Server struct {
	Mux *http.ServeMux
}

type requestEnvelope struct {
	Scenario model.Scenario `json:"scenario"`
}

type validateResponse struct {
	OK     bool          `json:"ok"`
	Issues []model.Issue `json:"issues"`
	Limits struct {
		Teams int `json:"teams"`
		Legs  int `json:"legs"`
		Edges int `json:"edges"`
	} `json:"limits"`
}

type routesResponse struct {
	OK      bool          `json:"ok"`
	Issues  []model.Issue `json:"issues"`
	Legs    []legRoutes   `json:"legs"`
	Note    string        `json:"note"`
	MaxEdge int           `json:"maxEdges"`
}

type legRoutes struct {
	Leg    model.Leg     `json:"leg"`
	Routes []route.Route `json:"routes"`
}

type solveResponse struct {
	OK       bool          `json:"ok"`
	Issues   []model.Issue `json:"issues"`
	Result   *fair.Result  `json:"result,omitempty"`
	SolveLog []string      `json:"solveLog"`
}

func New() *Server {
	s := &Server{Mux: http.NewServeMux()}
	s.Mux.HandleFunc("/", s.handleIndex)
	s.Mux.HandleFunc("/style.css", s.serveWeb("style.css", "text/css; charset=utf-8"))
	s.Mux.HandleFunc("/js/", s.handleJS)
	s.Mux.HandleFunc("/api/health", s.handleHealth)
	s.Mux.HandleFunc("/api/validate", s.handleValidate)
	s.Mux.HandleFunc("/api/routes", s.handleRoutes)
	s.Mux.HandleFunc("/api/solve", s.handleSolve)
	s.Mux.HandleFunc("/api/fixtures", s.handleFixtureList)
	s.Mux.HandleFunc("/api/fixtures/", s.handleFixture)
	return s
}

func (s *Server) ServeHTTP(w http.ResponseWriter, r *http.Request) {
	s.Mux.ServeHTTP(w, r)
}

func (s *Server) handleIndex(w http.ResponseWriter, r *http.Request) {
	if r.URL.Path != "/" {
		http.NotFound(w, r)
		return
	}
	body, err := web.FS.ReadFile("index.html")
	if err != nil {
		http.Error(w, "missing web assets", http.StatusInternalServerError)
		return
	}
	w.Header().Set("Content-Type", "text/html; charset=utf-8")
	w.Header().Set("Cache-Control", "no-store")
	w.Write(body)
}

func (s *Server) handleJS(w http.ResponseWriter, r *http.Request) {
	name := strings.TrimPrefix(r.URL.Path, "/js/")
	if name == "" || strings.Contains(name, "/") || strings.Contains(name, "..") || !strings.HasSuffix(name, ".js") {
		http.NotFound(w, r)
		return
	}
	body, err := web.FS.ReadFile("js/" + name)
	if err != nil {
		http.NotFound(w, r)
		return
	}
	w.Header().Set("Content-Type", "text/javascript; charset=utf-8")
	w.Header().Set("Cache-Control", "no-store")
	w.Write(body)
}

func (s *Server) serveWeb(name, contentType string) http.HandlerFunc {
	return func(w http.ResponseWriter, r *http.Request) {
		body, err := web.FS.ReadFile(name)
		if err != nil {
			http.Error(w, "missing web asset", http.StatusInternalServerError)
			return
		}
		w.Header().Set("Content-Type", contentType)
		w.Header().Set("Cache-Control", "no-store")
		w.Write(body)
	}
}

func (s *Server) handleHealth(w http.ResponseWriter, r *http.Request) {
	writeJSON(w, http.StatusOK, map[string]any{
		"ok":      true,
		"service": "forkrelay",
		"offline": true,
		"limits": map[string]int{
			"teams": model.MaxTeams, "legs": model.MaxLegs, "edges": model.MaxEdges,
		},
	})
}

func (s *Server) handleValidate(w http.ResponseWriter, r *http.Request) {
	if r.Method != http.MethodPost {
		w.Header().Set("Allow", http.MethodPost)
		http.Error(w, "POST required", http.StatusMethodNotAllowed)
		return
	}
	var env requestEnvelope
	if !decodeBody(w, r, &env) {
		return
	}
	env.Scenario.Course.Normalise()
	issues := env.Scenario.Validate()
	resp := validateResponse{OK: len(issues) == 0, Issues: issues}
	resp.Limits.Teams, resp.Limits.Legs, resp.Limits.Edges = model.MaxTeams, model.MaxLegs, model.MaxEdges
	if resp.Issues == nil {
		resp.Issues = []model.Issue{}
	}
	writeJSON(w, http.StatusOK, resp)
}

func (s *Server) handleRoutes(w http.ResponseWriter, r *http.Request) {
	if r.Method != http.MethodPost {
		w.Header().Set("Allow", http.MethodPost)
		http.Error(w, "POST required", http.StatusMethodNotAllowed)
		return
	}
	var env requestEnvelope
	if !decodeBody(w, r, &env) {
		return
	}
	env.Scenario.Course.Normalise()
	issues := env.Scenario.Validate()
	resp := routesResponse{OK: len(issues) == 0, Issues: issues, MaxEdge: model.MaxEdges,
		Note: "路线编号由棒次、训练段编号与通过方向确定；锁定项引用这里的编号。"}
	if resp.Issues == nil {
		resp.Issues = []model.Issue{}
	}
	if !resp.OK {
		writeJSON(w, http.StatusOK, resp)
		return
	}
	all, err := route.EnumerateAll(&env.Scenario.Course)
	if err != nil {
		resp.OK = false
		resp.Issues = append(resp.Issues, model.Issue{Code: "enumeration", Message: err.Error()})
		writeJSON(w, http.StatusOK, resp)
		return
	}
	for _, leg := range env.Scenario.Course.Legs {
		resp.Legs = append(resp.Legs, legRoutes{Leg: leg, Routes: all[leg.Number]})
	}
	if resp.Legs == nil {
		resp.Legs = []legRoutes{}
	}
	writeJSON(w, http.StatusOK, resp)
}

func (s *Server) handleSolve(w http.ResponseWriter, r *http.Request) {
	if r.Method != http.MethodPost {
		w.Header().Set("Allow", http.MethodPost)
		http.Error(w, "POST required", http.StatusMethodNotAllowed)
		return
	}
	var env requestEnvelope
	if !decodeBody(w, r, &env) {
		return
	}
	env.Scenario.Course.Normalise()
	issues := env.Scenario.Validate()
	resp := solveResponse{OK: len(issues) == 0, Issues: issues}
	if resp.Issues == nil {
		resp.Issues = []model.Issue{}
	}
	if resp.OK {
		result, err := fair.Solve(&env.Scenario.Course, env.Scenario.Locks)
		if err != nil {
			resp.OK = false
			resp.Issues = append(resp.Issues, model.Issue{Code: "enumeration", Message: err.Error()})
		} else {
			resp.Result = result
		}
	}
	resp.SolveLog = []string{
		"校验输入结构与方向声明的显式性。",
		"枚举每一棒的合法简单路线（方向 + 禁连二元组）。",
		"按每队每棒锁定筛选路线组合，并按逐段累计次数向量分组。",
		"求各队次数向量的交集；空交集时不改动锁定，改为报告冲突锁定与失衡段。",
	}
	writeJSON(w, http.StatusOK, resp)
}

func (s *Server) handleFixtureList(w http.ResponseWriter, r *http.Request) {
	entries, err := fixtures.FS.ReadDir(".")
	if err != nil {
		http.Error(w, err.Error(), http.StatusInternalServerError)
		return
	}
	type item struct {
		Name string `json:"name"`
		Path string `json:"path"`
	}
	var items []item
	for _, e := range entries {
		if e.IsDir() || !strings.HasSuffix(e.Name(), ".json") {
			continue
		}
		// sample.json is the original public input-material sample, not a
		// scenario; it must not appear as a loadable example.
		if e.Name() == "sample.json" {
			continue
		}
		items = append(items, item{Name: strings.TrimSuffix(e.Name(), ".json"), Path: "/api/fixtures/" + e.Name()})
	}
	if items == nil {
		items = []item{}
	}
	writeJSON(w, http.StatusOK, map[string]any{"fixtures": items, "offline": true})
}

func (s *Server) handleFixture(w http.ResponseWriter, r *http.Request) {
	name := strings.TrimPrefix(r.URL.Path, "/api/fixtures/")
	if name == "" || strings.Contains(name, "/") || strings.Contains(name, "..") {
		http.NotFound(w, r)
		return
	}
	body, err := fixtures.FS.ReadFile(name)
	if err != nil {
		http.NotFound(w, r)
		return
	}
	w.Header().Set("Content-Type", "application/json; charset=utf-8")
	w.Header().Set("Cache-Control", "no-store")
	w.Write(body)
}

func decodeBody(w http.ResponseWriter, r *http.Request, dst any) bool {
	r.Body = http.MaxBytesReader(w, r.Body, 4<<20)
	defer r.Body.Close()
	raw, err := io.ReadAll(r.Body)
	if err != nil {
		http.Error(w, "request body too large or unreadable", http.StatusBadRequest)
		return false
	}
	if err := json.Unmarshal(raw, dst); err != nil {
		http.Error(w, "invalid JSON: "+err.Error(), http.StatusBadRequest)
		return false
	}
	return true
}

func writeJSON(w http.ResponseWriter, status int, v any) {
	w.Header().Set("Content-Type", "application/json; charset=utf-8")
	w.Header().Set("Cache-Control", "no-store")
	w.WriteHeader(status)
	enc := json.NewEncoder(w)
	enc.SetIndent("", "  ")
	_ = enc.Encode(v)
}
