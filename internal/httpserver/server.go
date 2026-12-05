// Package httpserver 把核心状态机暴露为本地 HTTP JSON 接口，并托管原生前端。
// 仅使用 Go 标准库。
package httpserver

import (
	"encoding/json"
	"log"
	"net/http"

	"stagecue/internal/assets"
	"stagecue/internal/core"
	"stagecue/internal/replay"
)

// Server 持有排练引擎与路由。
type Server struct {
	Eng *core.Engine
	mux *http.ServeMux
}

// New 创建并注册全部路由。
func New() *Server {
	s := &Server{Eng: core.NewEngine()}
	mux := http.NewServeMux()

	mux.HandleFunc("GET /api/health", s.handleHealth)
	mux.HandleFunc("GET /api/state", s.handleState)
	mux.HandleFunc("POST /api/events", s.handleEvent)
	mux.HandleFunc("POST /api/reset", s.handleReset)

	mux.HandleFunc("GET /api/scenarios", s.handleScenarios)
	mux.HandleFunc("POST /api/replay/run-all", s.handleReplayRunAll)
	mux.HandleFunc("POST /api/replay/run", s.handleReplayRun)
	mux.HandleFunc("POST /api/replay/prefix", s.handleReplayPrefix)

	// 原生浏览器前端（index.html / styles.css / app.js）。
	mux.Handle("GET /", assets.Handler())

	s.mux = mux
	return s
}

// Handler 返回根 http.Handler。
func (s *Server) Handler() http.Handler { return s.mux }

func writeJSON(w http.ResponseWriter, status int, v any) {
	w.Header().Set("Content-Type", "application/json; charset=utf-8")
	w.Header().Set("Cache-Control", "no-store")
	w.WriteHeader(status)
	if err := json.NewEncoder(w).Encode(v); err != nil {
		log.Printf("write json: %v", err)
	}
}

func (s *Server) handleHealth(w http.ResponseWriter, r *http.Request) {
	writeJSON(w, http.StatusOK, map[string]any{"ok": true, "app": "stagecue", "mode": "local-simulation"})
}

func (s *Server) handleState(w http.ResponseWriter, r *http.Request) {
	b, err := s.Eng.StateJSON()
	if err != nil {
		writeJSON(w, http.StatusInternalServerError, map[string]string{"error": err.Error()})
		return
	}
	w.Header().Set("Content-Type", "application/json; charset=utf-8")
	w.Header().Set("Cache-Control", "no-store")
	_, _ = w.Write(b)
}

type eventResponse struct {
	Outcome core.Outcome `json:"outcome"`
	State   core.State   `json:"state"`
}

func (s *Server) handleEvent(w http.ResponseWriter, r *http.Request) {
	var m core.Msg
	dec := json.NewDecoder(r.Body)
	if err := dec.Decode(&m); err != nil {
		writeJSON(w, http.StatusBadRequest, map[string]any{
			"error":  "请求体必须是一条 JSON 消息（core.Msg）",
			"detail": err.Error(),
		})
		return
	}
	if m.Type == "" {
		writeJSON(w, http.StatusBadRequest, map[string]string{"error": "消息缺少 type 字段"})
		return
	}
	out := s.Eng.Submit(m)
	writeJSON(w, http.StatusOK, eventResponse{Outcome: out, State: s.Eng.Snapshot()})
}

func (s *Server) handleReset(w http.ResponseWriter, r *http.Request) {
	st := s.Eng.Reset()
	writeJSON(w, http.StatusOK, st)
}

func (s *Server) handleScenarios(w http.ResponseWriter, r *http.Request) {
	writeJSON(w, http.StatusOK, map[string]any{"scenarios": replay.ScenarioDTOs()})
}

type replayRunRequest struct {
	ScriptID string `json:"scriptId"`
}

func (s *Server) handleReplayRunAll(w http.ResponseWriter, r *http.Request) {
	writeJSON(w, http.StatusOK, map[string]any{"reports": replay.RunAll()})
}

func (s *Server) handleReplayRun(w http.ResponseWriter, r *http.Request) {
	var req replayRunRequest
	if err := json.NewDecoder(r.Body).Decode(&req); err != nil {
		writeJSON(w, http.StatusBadRequest, map[string]string{"error": err.Error()})
		return
	}
	_, scr := replay.FindScript(req.ScriptID)
	if scr == nil {
		writeJSON(w, http.StatusNotFound, map[string]string{"error": "未知回放脚本：" + req.ScriptID})
		return
	}
	writeJSON(w, http.StatusOK, replay.RunScript(scr))
}

type replayPrefixRequest struct {
	ScriptID string `json:"scriptId"`
	UpTo     int    `json:"upTo"`
}

func (s *Server) handleReplayPrefix(w http.ResponseWriter, r *http.Request) {
	var req replayPrefixRequest
	if err := json.NewDecoder(r.Body).Decode(&req); err != nil {
		writeJSON(w, http.StatusBadRequest, map[string]string{"error": err.Error()})
		return
	}
	steps, st := replay.RunPrefix(req.ScriptID, req.UpTo)
	if st == nil {
		writeJSON(w, http.StatusNotFound, map[string]string{"error": "未知回放脚本：" + req.ScriptID})
		return
	}
	writeJSON(w, http.StatusOK, map[string]any{"steps": steps, "state": st})
}
