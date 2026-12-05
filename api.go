package main

import (
	"embed"
	"encoding/json"
	"io/fs"
	"log"
	"net/http"
	"strconv"
	"time"
)

//go:embed web
var webAssets embed.FS

// Server 把 Store 暴露为 HTTP API 并内嵌浏览器页面。
type Server struct {
	store   *Store
	webRoot fs.FS
}

func NewServer(store *Store) (*Server, error) {
	root, err := fs.Sub(webAssets, "web")
	if err != nil {
		return nil, err
	}
	return &Server{store: store, webRoot: root}, nil
}

// Handler 构造路由。仅使用 Go 标准库 net/http。
func (s *Server) Handler() http.Handler {
	mux := http.NewServeMux()

	mux.HandleFunc("GET /api/health", s.handleHealth)
	mux.HandleFunc("GET /api/state", s.handleState)
	mux.HandleFunc("GET /api/events", s.handleEvents)
	mux.HandleFunc("POST /api/plans", s.handleSubmitPlan)
	mux.HandleFunc("POST /api/presence", s.handlePresence)
	mux.HandleFunc("POST /api/host", s.handleHost)
	mux.HandleFunc("POST /api/reset", s.handleReset)

	// 浏览器控制台（web/ 目录通过 embed 打包进二进制）。
	mux.Handle("GET /", http.FileServer(http.FS(s.webRoot)))

	return loggingMiddleware(recoverMiddleware(mux))
}

func (s *Server) handleHealth(w http.ResponseWriter, r *http.Request) {
	writeJSON(w, http.StatusOK, map[string]any{"ok": true, "service": "relais-console"})
}

func (s *Server) handleState(w http.ResponseWriter, r *http.Request) {
	writeJSON(w, http.StatusOK, s.store.Snapshot())
}

func (s *Server) handleEvents(w http.ResponseWriter, r *http.Request) {
	after, _ := strconv.ParseInt(r.URL.Query().Get("after"), 10, 64)
	writeJSON(w, http.StatusOK, map[string]any{"events": s.store.EventsAfter(after)})
}

func (s *Server) handleSubmitPlan(w http.ResponseWriter, r *http.Request) {
	var req PlanRequest
	if err := decodeJSON(w, r, &req); err != nil {
		writeAPIError(w, &APIError{Status: http.StatusBadRequest, Code: "bad-json", Message: "请求体不是合法 JSON: " + err.Error()})
		return
	}
	st, apiErr := s.store.SubmitPlan(req)
	if apiErr != nil {
		writeAPIError(w, apiErr)
		return
	}
	writeJSON(w, http.StatusOK, st)
}

type presenceRequest struct {
	Seat     string `json:"seat"`
	Online   bool   `json:"online"`
	Operator string `json:"operator"`
}

func (s *Server) handlePresence(w http.ResponseWriter, r *http.Request) {
	var req presenceRequest
	if err := decodeJSON(w, r, &req); err != nil {
		writeAPIError(w, &APIError{Status: http.StatusBadRequest, Code: "bad-json", Message: "请求体不是合法 JSON: " + err.Error()})
		return
	}
	st, apiErr := s.store.SetPresence(req.Seat, req.Online, req.Operator)
	if apiErr != nil {
		writeAPIError(w, apiErr)
		return
	}
	writeJSON(w, http.StatusOK, st)
}

type hostRequest struct {
	Active   bool   `json:"active"`
	Operator string `json:"operator"`
}

func (s *Server) handleHost(w http.ResponseWriter, r *http.Request) {
	var req hostRequest
	if err := decodeJSON(w, r, &req); err != nil {
		writeAPIError(w, &APIError{Status: http.StatusBadRequest, Code: "bad-json", Message: "请求体不是合法 JSON: " + err.Error()})
		return
	}
	st, apiErr := s.store.SetHost(req.Active, req.Operator)
	if apiErr != nil {
		writeAPIError(w, apiErr)
		return
	}
	writeJSON(w, http.StatusOK, st)
}

type resetRequest struct {
	Operator string `json:"operator"`
}

func (s *Server) handleReset(w http.ResponseWriter, r *http.Request) {
	var req resetRequest
	_ = json.NewDecoder(r.Body).Decode(&req)
	writeJSON(w, http.StatusOK, s.store.Reset(req.Operator))
}

func decodeJSON(w http.ResponseWriter, r *http.Request, dst any) error {
	dec := json.NewDecoder(http.MaxBytesReader(w, r.Body, 1<<20))
	return dec.Decode(dst)
}

func writeJSON(w http.ResponseWriter, status int, v any) {
	w.Header().Set("Content-Type", "application/json; charset=utf-8")
	w.WriteHeader(status)
	_ = json.NewEncoder(w).Encode(v)
}

func writeAPIError(w http.ResponseWriter, e *APIError) {
	body := map[string]any{
		"error": e.Message,
		"code":  e.Code,
	}
	for k, v := range e.Extra {
		body[k] = v
	}
	writeJSON(w, e.Status, body)
}

// statusRecorder 捕获状态码用于访问日志。
type statusRecorder struct {
	http.ResponseWriter
	status int
}

func (r *statusRecorder) WriteHeader(code int) {
	r.status = code
	r.ResponseWriter.WriteHeader(code)
}

func loggingMiddleware(next http.Handler) http.Handler {
	return http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		start := time.Now()
		rec := &statusRecorder{ResponseWriter: w, status: http.StatusOK}
		next.ServeHTTP(rec, r)
		log.Printf("%s %s -> %d (%s)", r.Method, r.URL.RequestURI(), rec.status, time.Since(start).Round(time.Millisecond))
	})
}

func recoverMiddleware(next http.Handler) http.Handler {
	return http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		defer func() {
			if rec := recover(); rec != nil {
				log.Printf("panic serving %s %s: %v", r.Method, r.URL.Path, rec)
				writeAPIError(w, &APIError{Status: 500, Code: "internal", Message: "服务器内部错误"})
			}
		}()
		next.ServeHTTP(w, r)
	})
}
