// Package server 把 sim.Engine 暴露为 JSON API 并托管前端静态页面。
// 仅使用 Go 标准库。
package server

import (
	"encoding/json"
	"io/fs"
	"log"
	"net/http"
	"time"

	"drone-rehearsal/internal/sim"
)

// Server 组合演练内核、剧本清单与前端资源。
type Server struct {
	eng       *sim.Engine
	scenarios []*sim.Scenario
	web       fs.FS
	mux       *http.ServeMux
}

// New 创建服务器。webFS 的根目录应直接包含 instructor.html 等文件。
func New(eng *sim.Engine, scenarios []*sim.Scenario, webFS fs.FS) *Server {
	s := &Server{eng: eng, scenarios: scenarios, web: webFS, mux: http.NewServeMux()}
	s.routes()
	return s
}

// Handler 返回带日志与基础中间件的 http.Handler。
func (s *Server) Handler() http.Handler {
	return s.logging(s.mux)
}

func (s *Server) routes() {
	s.mux.HandleFunc("GET /api/health", s.handleHealth)
	s.mux.HandleFunc("GET /api/state", s.handleState)
	s.mux.HandleFunc("GET /api/events", s.handleEvents)
	s.mux.HandleFunc("GET /api/replay", s.handleReplay)
	s.mux.HandleFunc("GET /api/scenarios", s.handleScenarios)
	s.mux.HandleFunc("POST /api/command", s.handleCommand)

	// 两块控制页与回放页均为纯静态 JS/HTML/CSS。
	s.mux.Handle("GET /", http.FileServerFS(s.web))
}

func (s *Server) logging(next http.Handler) http.Handler {
	return http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		start := time.Now()
		rec := &statusRecorder{ResponseWriter: w, status: http.StatusOK}
		next.ServeHTTP(rec, r)
		log.Printf("%s %s -> %d (%s)", r.Method, r.URL.Path, rec.status, time.Since(start).Round(time.Millisecond))
	})
}

type statusRecorder struct {
	http.ResponseWriter
	status int
}

func (r *statusRecorder) WriteHeader(code int) {
	r.status = code
	r.ResponseWriter.WriteHeader(code)
}

func writeJSON(w http.ResponseWriter, status int, v any) {
	w.Header().Set("Content-Type", "application/json; charset=utf-8")
	w.Header().Set("Cache-Control", "no-store")
	w.WriteHeader(status)
	enc := json.NewEncoder(w)
	enc.SetIndent("", "  ")
	_ = enc.Encode(v)
}

func writeError(w http.ResponseWriter, status int, msg string) {
	writeJSON(w, status, map[string]any{"ok": false, "error": msg})
}

func (s *Server) handleHealth(w http.ResponseWriter, _ *http.Request) {
	writeJSON(w, http.StatusOK, map[string]any{"ok": true, "service": "drone-rehearsal"})
}

func (s *Server) handleState(w http.ResponseWriter, _ *http.Request) {
	writeJSON(w, http.StatusOK, s.eng.Snapshot())
}

func (s *Server) handleEvents(w http.ResponseWriter, _ *http.Request) {
	rp := s.eng.Replay()
	writeJSON(w, http.StatusOK, map[string]any{"events": rp.Events})
}

func (s *Server) handleReplay(w http.ResponseWriter, _ *http.Request) {
	writeJSON(w, http.StatusOK, s.eng.Replay())
}

func (s *Server) handleScenarios(w http.ResponseWriter, _ *http.Request) {
	out := make([]sim.ScenarioSummary, 0, len(s.scenarios))
	for _, sc := range s.scenarios {
		out = append(out, sc.Summary())
	}
	writeJSON(w, http.StatusOK, map[string]any{"scenarios": out})
}

type commandResponse struct {
	OK    bool       `json:"ok"`
	Error string     `json:"error,omitempty"`
	State *sim.State `json:"state,omitempty"`
}

func (s *Server) handleCommand(w http.ResponseWriter, r *http.Request) {
	r.Body = http.MaxBytesReader(w, r.Body, 1<<20)
	var cmd sim.Command
	dec := json.NewDecoder(r.Body)
	dec.DisallowUnknownFields()
	if err := dec.Decode(&cmd); err != nil {
		writeError(w, http.StatusBadRequest, "指令 JSON 解析失败: "+err.Error())
		return
	}

	// 剧本装载由服务器按 ID 查找材料后交给引擎。
	if cmd.Cmd == "load_scenario" {
		var sc *sim.Scenario
		for _, cand := range s.scenarios {
			if cand.ID == cmd.ScenarioID {
				sc = cand
				break
			}
		}
		if sc == nil {
			writeError(w, http.StatusNotFound, "未找到剧本: "+cmd.ScenarioID)
			return
		}
		s.eng.LoadScenario(sc)
		writeJSON(w, http.StatusOK, commandResponse{OK: true, State: ptrState(s.eng)})
		return
	}

	if err := s.eng.Command(cmd); err != nil {
		writeError(w, http.StatusConflict, err.Error())
		return
	}
	writeJSON(w, http.StatusOK, commandResponse{OK: true, State: ptrState(s.eng)})
}

func ptrState(e *sim.Engine) *sim.State {
	st := e.Snapshot()
	return &st
}
