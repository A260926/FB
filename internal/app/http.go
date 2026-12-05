package app

import (
	"encoding/json"
	"errors"
	"net/http"
	"strconv"
	"strings"

	"fencing-camp/internal/bracket"
)

// Server 把应用服务暴露为 JSON HTTP 接口，仅使用标准库。
type Server struct {
	svc       *Service
	staticDir string
	mux       *http.ServeMux
}

// NewServer 装配路由。staticDir 为前端静态资源目录。
func NewServer(svc *Service, staticDir string) *Server {
	s := &Server{svc: svc, staticDir: staticDir, mux: http.NewServeMux()}
	s.routes()
	return s
}

func (s *Server) routes() {
	s.mux.HandleFunc("GET /api/brackets/{id}", s.getBracket)
	s.mux.HandleFunc("POST /api/brackets", s.createBracket)
	s.mux.HandleFunc("POST /api/brackets/{id}/preview", s.preview)
	s.mux.HandleFunc("POST /api/brackets/{id}/entries", s.submit)
	s.mux.HandleFunc("POST /api/brackets/{id}/revert", s.revert)
	s.mux.HandleFunc("GET /api/brackets/{id}/sources", s.sources)
	s.mux.Handle("GET /static/", http.StripPrefix("/static/", http.FileServer(http.Dir(s.staticDir))))
	s.mux.HandleFunc("GET /", s.index)
}

// Handler 返回顶层处理器。
func (s *Server) Handler() http.Handler {
	return s.mux
}

// Mux 返回内部路由，供 main 包追加演示专用路由。
func (s *Server) Mux() *http.ServeMux {
	return s.mux
}

func (s *Server) index(w http.ResponseWriter, r *http.Request) {
	if r.URL.Path != "/" {
		http.NotFound(w, r)
		return
	}
	http.ServeFile(w, r, s.staticDir+"/index.html")
}

func writeJSON(w http.ResponseWriter, status int, v any) {
	w.Header().Set("Content-Type", "application/json; charset=utf-8")
	w.Header().Set("Cache-Control", "no-store")
	w.WriteHeader(status)
	_ = json.NewEncoder(w).Encode(v)
}

func writeError(w http.ResponseWriter, err error) {
	switch {
	case errors.Is(err, ErrNotFound):
		writeJSON(w, http.StatusNotFound, map[string]string{"error": err.Error()})
	case errors.Is(err, bracket.ErrBlocked):
		writeJSON(w, http.StatusConflict, map[string]string{"error": err.Error(), "code": "blocked"})
	case errors.Is(err, bracket.ErrDoubleEmpty):
		writeJSON(w, http.StatusBadRequest, map[string]string{"error": err.Error(), "code": "double-empty"})
	default:
		writeJSON(w, http.StatusBadRequest, map[string]string{"error": err.Error()})
	}
}

func decode(r *http.Request, v any) error {
	dec := json.NewDecoder(http.MaxBytesReader(nil, r.Body, 1<<20))
	dec.DisallowUnknownFields()
	return dec.Decode(v)
}

type createRequest struct {
	ID      string           `json:"id"`
	Players []bracket.Player `json:"players"`
}

func (s *Server) createBracket(w http.ResponseWriter, r *http.Request) {
	var req createRequest
	if err := decode(r, &req); err != nil {
		writeJSON(w, http.StatusBadRequest, map[string]string{"error": "请求体无法解析: " + err.Error()})
		return
	}
	req.ID = strings.TrimSpace(req.ID)
	if req.ID == "" {
		writeJSON(w, http.StatusBadRequest, map[string]string{"error": "缺少签表 id"})
		return
	}
	b, err := s.svc.Create(req.ID, req.Players)
	if err != nil {
		writeError(w, err)
		return
	}
	writeJSON(w, http.StatusCreated, b.View())
}

func (s *Server) getBracket(w http.ResponseWriter, r *http.Request) {
	b, err := s.svc.Get(r.PathValue("id"))
	if err != nil {
		writeError(w, err)
		return
	}
	writeJSON(w, http.StatusOK, b.View())
}

func (s *Server) preview(w http.ResponseWriter, r *http.Request) {
	var e bracket.Entry
	if err := decode(r, &e); err != nil {
		writeJSON(w, http.StatusBadRequest, map[string]string{"error": "请求体无法解析: " + err.Error()})
		return
	}
	p, err := s.svc.PreviewEntry(r.PathValue("id"), e)
	if err != nil {
		writeError(w, err)
		return
	}
	writeJSON(w, http.StatusOK, p)
}

func (s *Server) submit(w http.ResponseWriter, r *http.Request) {
	var e bracket.Entry
	if err := decode(r, &e); err != nil {
		writeJSON(w, http.StatusBadRequest, map[string]string{"error": "请求体无法解析: " + err.Error()})
		return
	}
	b, err := s.svc.SubmitEntry(r.PathValue("id"), e)
	if err != nil {
		writeError(w, err)
		return
	}
	writeJSON(w, http.StatusOK, b.View())
}

type revertRequest struct {
	Round int `json:"round"`
	Index int `json:"index"`
}

func (s *Server) revert(w http.ResponseWriter, r *http.Request) {
	var req revertRequest
	if err := decode(r, &req); err != nil {
		writeJSON(w, http.StatusBadRequest, map[string]string{"error": "请求体无法解析: " + err.Error()})
		return
	}
	b, err := s.svc.Revert(r.PathValue("id"), req.Round, req.Index)
	if err != nil {
		writeError(w, err)
		return
	}
	writeJSON(w, http.StatusOK, b.View())
}

func (s *Server) sources(w http.ResponseWriter, r *http.Request) {
	round, err := strconv.Atoi(r.URL.Query().Get("round"))
	if err != nil {
		writeJSON(w, http.StatusBadRequest, map[string]string{"error": "round 须为整数"})
		return
	}
	index, err := strconv.Atoi(r.URL.Query().Get("index"))
	if err != nil {
		writeJSON(w, http.StatusBadRequest, map[string]string{"error": "index 须为整数"})
		return
	}
	src, err := s.svc.Sources(r.PathValue("id"), round, index)
	if err != nil {
		writeError(w, err)
		return
	}
	writeJSON(w, http.StatusOK, map[string]any{"sources": src})
}
