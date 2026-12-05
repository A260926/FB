// Package server 用标准库 net/http 暴露论证练习的 API 与静态页面。
package server

import (
	"encoding/json"
	"errors"
	"io/fs"
	"net/http"
	"strconv"
	"strings"

	"argmap/internal/argmap"
)

// Server 持有存储与课堂材料。
type Server struct {
	store     *argmap.Store
	materials []byte
	webFS     fs.FS
	mux       *http.ServeMux
}

// New 组装路由。webFS 是前端静态资源根目录，materialsRaw 是课堂材料 JSON 原文。
func New(store *argmap.Store, materialsRaw []byte, webFS fs.FS) *Server {
	s := &Server{store: store, materials: materialsRaw, webFS: webFS}
	mux := http.NewServeMux()
	mux.HandleFunc("GET /api/materials", s.handleMaterials)
	mux.HandleFunc("GET /api/sessions", s.handleListSessions)
	mux.HandleFunc("POST /api/sessions", s.handleCreateSession)
	mux.HandleFunc("GET /api/sessions/{id}", s.handleGetSession)
	mux.HandleFunc("GET /api/sessions/{id}/rounds/{round}", s.handleGetRound)
	mux.HandleFunc("POST /api/sessions/{id}/actions", s.handleAction)
	mux.Handle("GET /", http.FileServer(http.FS(webFS)))
	s.mux = mux
	return s
}

func (s *Server) ServeHTTP(w http.ResponseWriter, r *http.Request) {
	w.Header().Set("Cache-Control", "no-store")
	s.mux.ServeHTTP(w, r)
}

func writeJSON(w http.ResponseWriter, code int, v any) {
	w.Header().Set("Content-Type", "application/json; charset=utf-8")
	w.WriteHeader(code)
	_ = json.NewEncoder(w).Encode(v)
}

func writeErr(w http.ResponseWriter, code int, err error) {
	writeJSON(w, code, map[string]string{"error": err.Error()})
}

func (s *Server) handleMaterials(w http.ResponseWriter, r *http.Request) {
	// 直接回传原文即可，前端与测试共用同一份材料。
	w.Header().Set("Content-Type", "application/json; charset=utf-8")
	w.Write(s.materials)
}

func (s *Server) handleListSessions(w http.ResponseWriter, r *http.Request) {
	sessions := s.store.ListSessions()
	// 列表视图去掉每轮完整图，减小响应体。
	type brief struct {
		ID         string `json:"id"`
		Title      string `json:"title"`
		TemplateID string `json:"templateId"`
		UpdatedAt  string `json:"updatedAt"`
		Rounds     int    `json:"rounds"`
		MainStatus string `json:"mainStatus"`
	}
	out := make([]brief, 0, len(sessions))
	for _, sess := range sessions {
		b := brief{ID: sess.ID, Title: sess.Title, TemplateID: sess.TemplateID,
			UpdatedAt: sess.UpdatedAt, Rounds: len(sess.Rounds)}
		if n := len(sess.Rounds); n > 0 {
			b.MainStatus = string(sess.Rounds[n-1].MainStatus)
		}
		out = append(out, b)
	}
	writeJSON(w, http.StatusOK, out)
}

type createRequest struct {
	TemplateID string `json:"templateId"`
	Title      string `json:"title"`
}

func (s *Server) handleCreateSession(w http.ResponseWriter, r *http.Request) {
	var req createRequest
	if err := json.NewDecoder(r.Body).Decode(&req); err != nil {
		writeErr(w, http.StatusBadRequest, err)
		return
	}
	var mf struct {
		Templates []struct {
			ID    string      `json:"id"`
			Title string      `json:"title"`
			Case  argmap.Case `json:"case"`
		} `json:"templates"`
	}
	if err := json.Unmarshal(s.materials, &mf); err != nil {
		writeErr(w, http.StatusInternalServerError, err)
		return
	}
	var picked *argmap.Case
	for i := range mf.Templates {
		if mf.Templates[i].ID == req.TemplateID {
			picked = &mf.Templates[i].Case
			break
		}
	}
	if picked == nil {
		writeErr(w, http.StatusNotFound, errors.New("模板不存在: "+req.TemplateID))
		return
	}
	title := strings.TrimSpace(req.Title)
	if title == "" {
		title = "课堂练习：" + picked.Title
	}
	sess, err := s.store.CreateSession(picked, title, req.TemplateID)
	if err != nil {
		writeErr(w, http.StatusBadRequest, err)
		return
	}
	writeJSON(w, http.StatusCreated, sess)
}

func (s *Server) handleGetSession(w http.ResponseWriter, r *http.Request) {
	sess, err := s.store.GetSession(r.PathValue("id"))
	if err != nil {
		writeErr(w, http.StatusNotFound, err)
		return
	}
	writeJSON(w, http.StatusOK, sess)
}

func (s *Server) handleGetRound(w http.ResponseWriter, r *http.Request) {
	round, err := strconv.Atoi(r.PathValue("round"))
	if err != nil || round < 0 {
		writeErr(w, http.StatusBadRequest, errors.New("轮次必须是非负整数"))
		return
	}
	snap, err := s.store.GetRound(r.PathValue("id"), round)
	if err != nil {
		writeErr(w, http.StatusNotFound, err)
		return
	}
	writeJSON(w, http.StatusOK, snap)
}

func (s *Server) handleAction(w http.ResponseWriter, r *http.Request) {
	var act argmap.Action
	if err := json.NewDecoder(r.Body).Decode(&act); err != nil {
		writeErr(w, http.StatusBadRequest, err)
		return
	}
	snap, err := s.store.Apply(r.PathValue("id"), act)
	if err != nil {
		if errors.Is(err, argmap.ErrNotFound) {
			writeErr(w, http.StatusNotFound, err)
			return
		}
		writeErr(w, http.StatusBadRequest, err)
		return
	}
	writeJSON(w, http.StatusCreated, snap)
}
