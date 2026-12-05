// Package api 提供演练台的 JSON HTTP 接口与静态页面托管（仅 Go 标准库）。
package api

import (
	"encoding/json"
	"errors"
	"io/fs"
	"log"
	"net/http"

	"firedrill/internal/drill"
)

// Server 持有演练状态机与路由。
type Server struct {
	store *drill.Store
	mux   *http.ServeMux
}

// New 创建 API 服务器（只注册 /api/* 路由；静态资源由 RegisterWeb 挂载）。
func New(store *drill.Store) *Server {
	s := &Server{store: store, mux: http.NewServeMux()}
	s.mux.HandleFunc("/api/state", s.handleState)
	s.mux.HandleFunc("/api/move", s.handleMove)
	s.mux.HandleFunc("/api/mark", s.handleMark)
	s.mux.HandleFunc("/api/undo-mark", s.handleUndoMark)
	s.mux.HandleFunc("/api/door", s.handleDoor)
	s.mux.HandleFunc("/api/reset", s.handleReset)
	return s
}

// RegisterWeb 把内嵌（或磁盘）前端文件挂载到根路径。
func (s *Server) RegisterWeb(assets fs.FS) {
	sub, err := fs.Sub(assets, ".")
	if err != nil {
		panic(err)
	}
	s.mux.Handle("/", http.FileServer(http.FS(sub)))
}

// Handler 返回 HTTP 处理器。
func (s *Server) Handler() http.Handler {
	return logRequests(s.mux)
}

func logRequests(h http.Handler) http.Handler {
	return http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		h.ServeHTTP(w, r)
	})
}

func writeJSON(w http.ResponseWriter, status int, v any) {
	w.Header().Set("Content-Type", "application/json; charset=utf-8")
	w.Header().Set("Cache-Control", "no-store")
	w.WriteHeader(status)
	_ = json.NewEncoder(w).Encode(v)
}

func writeError(w http.ResponseWriter, err error) {
	var re *drill.RuleError
	if errors.As(err, &re) {
		writeJSON(w, http.StatusBadRequest, map[string]any{"error": re})
		return
	}
	log.Printf("internal error: %v", err)
	writeJSON(w, http.StatusInternalServerError, map[string]any{
		"error": map[string]string{"code": "internal", "message": "服务器内部错误"},
	})
}

func decodeBody(w http.ResponseWriter, r *http.Request, dst any) bool {
	defer r.Body.Close()
	dec := json.NewDecoder(http.MaxBytesReader(w, r.Body, 1<<20))
	if err := dec.Decode(dst); err != nil {
		writeJSON(w, http.StatusBadRequest, map[string]any{
			"error": map[string]string{"code": "bad_json", "message": "请求体不是合法 JSON：" + err.Error()},
		})
		return false
	}
	return true
}

func (s *Server) handleState(w http.ResponseWriter, r *http.Request) {
	if r.Method != http.MethodGet {
		writeJSON(w, http.StatusMethodNotAllowed, map[string]any{"error": map[string]string{"code": "method", "message": "仅支持 GET"}})
		return
	}
	writeJSON(w, http.StatusOK, s.store.Snapshot())
}

type moveRequest struct {
	TeamID string `json:"teamId"`
	NodeID string `json:"nodeId"`
}

func (s *Server) handleMove(w http.ResponseWriter, r *http.Request) {
	if r.Method != http.MethodPost {
		writeJSON(w, http.StatusMethodNotAllowed, map[string]any{"error": map[string]string{"code": "method", "message": "仅支持 POST"}})
		return
	}
	var req moveRequest
	if !decodeBody(w, r, &req) {
		return
	}
	view, err := s.store.Move(req.TeamID, req.NodeID)
	if err != nil {
		writeError(w, err)
		return
	}
	writeJSON(w, http.StatusOK, view)
}

type markRequest struct {
	TeamID string `json:"teamId"`
	RoomID string `json:"roomId"`
}

func (s *Server) handleMark(w http.ResponseWriter, r *http.Request) {
	if r.Method != http.MethodPost {
		writeJSON(w, http.StatusMethodNotAllowed, map[string]any{"error": map[string]string{"code": "method", "message": "仅支持 POST"}})
		return
	}
	var req markRequest
	if !decodeBody(w, r, &req) {
		return
	}
	view, err := s.store.MarkSearch(req.TeamID, req.RoomID)
	if err != nil {
		writeError(w, err)
		return
	}
	writeJSON(w, http.StatusOK, view)
}

func (s *Server) handleUndoMark(w http.ResponseWriter, r *http.Request) {
	if r.Method != http.MethodPost {
		writeJSON(w, http.StatusMethodNotAllowed, map[string]any{"error": map[string]string{"code": "method", "message": "仅支持 POST"}})
		return
	}
	var req markRequest
	if !decodeBody(w, r, &req) {
		return
	}
	view, err := s.store.UndoMark(req.TeamID, req.RoomID)
	if err != nil {
		writeError(w, err)
		return
	}
	writeJSON(w, http.StatusOK, view)
}

type doorRequest struct {
	EdgeID string `json:"edgeId"`
	Closed bool   `json:"closed"`
}

func (s *Server) handleDoor(w http.ResponseWriter, r *http.Request) {
	if r.Method != http.MethodPost {
		writeJSON(w, http.StatusMethodNotAllowed, map[string]any{"error": map[string]string{"code": "method", "message": "仅支持 POST"}})
		return
	}
	var req doorRequest
	if !decodeBody(w, r, &req) {
		return
	}
	view, err := s.store.SetDoor(req.EdgeID, req.Closed)
	if err != nil {
		writeError(w, err)
		return
	}
	writeJSON(w, http.StatusOK, view)
}

func (s *Server) handleReset(w http.ResponseWriter, r *http.Request) {
	if r.Method != http.MethodPost {
		writeJSON(w, http.StatusMethodNotAllowed, map[string]any{"error": map[string]string{"code": "method", "message": "仅支持 POST"}})
		return
	}
	writeJSON(w, http.StatusOK, s.store.ResetRound())
}
