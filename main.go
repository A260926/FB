// Command examconsole runs the oral-exam follow-up console: a JSON API for
// the question graph and live sessions plus the static JavaScript console,
// big screen and replay pages. Only the Go standard library is used.
package main

import (
	"embed"
	"encoding/json"
	"errors"
	"io/fs"
	"log"
	"net/http"
	"os"
	"strconv"
	"strings"
	"sync"

	"examconsole/internal/exam"
)

//go:embed all:web
var webEmbed embed.FS

//go:embed data/demo_graph.json
var demoGraphJSON []byte

type server struct {
	graphs   *exam.GraphStore
	sessions *exam.Store

	mu   sync.Mutex
	live map[string]*exam.Session
}

func newServer(dataDir string) *server {
	if dataDir == "" {
		dataDir = "data"
	}
	sessionDir := dataDir + "/sessions"
	if err := os.MkdirAll(sessionDir, 0o755); err != nil {
		log.Fatalf("创建数据目录 %s 失败: %v", sessionDir, err)
	}
	return &server{
		graphs: &exam.GraphStore{
			OverridePath: dataDir + "/graph.edited.json",
			DefaultBytes: demoGraphJSON,
		},
		sessions: &exam.Store{Dir: sessionDir},
		live:     map[string]*exam.Session{},
	}
}

// getSession returns an in-memory session or loads it from disk (e.g. after
// a server restart), so a saved session can always continue.
func (s *server) getSession(id string) (*exam.Session, error) {
	s.mu.Lock()
	defer s.mu.Unlock()
	if sess, ok := s.live[id]; ok {
		return sess, nil
	}
	sess, err := s.sessions.Load(id)
	if err != nil {
		return nil, err
	}
	s.live[id] = sess
	return sess, nil
}

func (s *server) persist(sess *exam.Session) {
	if err := s.sessions.Save(sess); err != nil {
		log.Printf("warning: 自动保存会话 %s 失败: %v", sess.ID, err)
	}
}

func writeJSON(w http.ResponseWriter, status int, v any) {
	w.Header().Set("Content-Type", "application/json; charset=utf-8")
	w.WriteHeader(status)
	_ = json.NewEncoder(w).Encode(v)
}

func writeError(w http.ResponseWriter, status int, msg string) {
	writeJSON(w, status, map[string]any{"ok": false, "error": msg})
}

func decodeBody(w http.ResponseWriter, r *http.Request, v any) error {
	r.Body = http.MaxBytesReader(w, r.Body, 1<<20)
	dec := json.NewDecoder(r.Body)
	if err := dec.Decode(v); err != nil {
		return errors.New("请求体 JSON 无效: " + err.Error())
	}
	return nil
}

func liveSecFromQuery(r *http.Request) int {
	v := r.URL.Query().Get("liveSec")
	if v == "" {
		return -1
	}
	n, err := strconv.Atoi(v)
	if err != nil || n < 0 {
		return -1
	}
	return n
}

// ---- graph API ----

func (s *server) handleGetGraph(w http.ResponseWriter, r *http.Request) {
	g, err := s.graphs.Load()
	if err != nil {
		writeError(w, http.StatusInternalServerError, err.Error())
		return
	}
	writeJSON(w, http.StatusOK, map[string]any{"ok": true, "graph": g})
}

func (s *server) handlePutGraph(w http.ResponseWriter, r *http.Request) {
	var g exam.Graph
	if err := decodeBody(w, r, &g); err != nil {
		writeError(w, http.StatusBadRequest, err.Error())
		return
	}
	if err := s.graphs.Save(&g); err != nil {
		writeError(w, http.StatusBadRequest, "图校验/保存失败: "+err.Error())
		return
	}
	log.Printf("问题图已编辑保存: %s（卡片 %d）", g.ID, len(g.Cards))
	writeJSON(w, http.StatusOK, map[string]any{"ok": true, "graph": &g})
}

func (s *server) handleResetGraph(w http.ResponseWriter, r *http.Request) {
	if err := s.graphs.Reset(); err != nil {
		writeError(w, http.StatusInternalServerError, err.Error())
		return
	}
	g, err := s.graphs.Load()
	if err != nil {
		writeError(w, http.StatusInternalServerError, err.Error())
		return
	}
	writeJSON(w, http.StatusOK, map[string]any{"ok": true, "graph": g})
}

// ---- session API ----

type createSessionReq struct {
	Candidate string `json:"candidate"`
	BudgetSec int    `json:"budgetSec"`
}

func (s *server) handleListSessions(w http.ResponseWriter, r *http.Request) {
	metas, err := s.sessions.List()
	if err != nil {
		writeError(w, http.StatusInternalServerError, err.Error())
		return
	}
	writeJSON(w, http.StatusOK, map[string]any{"ok": true, "sessions": metas})
}

func (s *server) handleCreateSession(w http.ResponseWriter, r *http.Request) {
	req := createSessionReq{}
	// Body is optional.
	if r.ContentLength != 0 {
		if err := decodeBody(w, r, &req); err != nil {
			writeError(w, http.StatusBadRequest, err.Error())
			return
		}
	}
	g, err := s.graphs.Load()
	if err != nil {
		writeError(w, http.StatusInternalServerError, err.Error())
		return
	}
	sess, err := exam.NewSession(*g, strings.TrimSpace(req.Candidate), req.BudgetSec)
	if err != nil {
		writeError(w, http.StatusBadRequest, err.Error())
		return
	}
	s.mu.Lock()
	s.live[sess.ID] = sess
	s.mu.Unlock()
	s.persist(sess)
	writeJSON(w, http.StatusCreated, map[string]any{"ok": true, "view": sess.BuildView(-1)})
}

func (s *server) handleGetSession(w http.ResponseWriter, r *http.Request) {
	id := r.PathValue("id")
	sess, err := s.getSession(id)
	if err != nil {
		writeError(w, http.StatusNotFound, "会话不存在或已损坏: "+id)
		return
	}
	writeJSON(w, http.StatusOK, map[string]any{"ok": true, "view": sess.BuildView(liveSecFromQuery(r))})
}

func (s *server) handleSaveSession(w http.ResponseWriter, r *http.Request) {
	id := r.PathValue("id")
	sess, err := s.getSession(id)
	if err != nil {
		writeError(w, http.StatusNotFound, "会话不存在: "+id)
		return
	}
	s.mu.Lock()
	defer s.mu.Unlock()
	if err := s.sessions.Save(sess); err != nil {
		writeError(w, http.StatusInternalServerError, err.Error())
		return
	}
	writeJSON(w, http.StatusOK, map[string]any{"ok": true, "savedAt": sess.UpdatedAt, "sessionId": sess.ID})
}

type actionReq struct {
	Op            string   `json:"op"`
	CardID        string   `json:"cardId"`
	To            string   `json:"to"`
	ToRoundID     string   `json:"toRoundId"`
	CompIDs       []string `json:"compIds"`
	Note          string   `json:"note"`
	ActualSec     *int     `json:"actualSec"`
	CurrentActual *int     `json:"currentActualSec"`
	LiveSec       int      `json:"liveSec"`
}

func (s *server) handleAction(w http.ResponseWriter, r *http.Request) {
	id := r.PathValue("id")
	sess, err := s.getSession(id)
	if err != nil {
		writeError(w, http.StatusNotFound, "会话不存在: "+id)
		return
	}
	var req actionReq
	if err := decodeBody(w, r, &req); err != nil {
		writeError(w, http.StatusBadRequest, err.Error())
		return
	}

	s.mu.Lock()
	defer s.mu.Unlock()

	resp := map[string]any{"ok": true}
	switch req.Op {
	case "record-time":
		sec := 0
		if req.ActualSec != nil {
			sec = *req.ActualSec
		}
		if err := sess.RecordActual(sec); err != nil {
			writeError(w, http.StatusBadRequest, err.Error())
			return
		}
	case "evidence":
		rep, err := sess.AddEvidence(req.CompIDs, strings.TrimSpace(req.Note))
		if err != nil {
			writeError(w, http.StatusBadRequest, err.Error())
			return
		}
		resp["evidenceReport"] = rep
	case "advance":
		sec := -1
		if req.ActualSec != nil {
			sec = *req.ActualSec
		}
		if err := sess.Advance(req.To, sec); err != nil {
			writeError(w, http.StatusBadRequest, err.Error())
			return
		}
	case "back":
		sec := -1
		if req.CurrentActual != nil {
			sec = *req.CurrentActual
		} else if req.ActualSec != nil {
			sec = *req.ActualSec
		}
		rep, err := sess.Backtrack(req.ToRoundID, req.CardID, sec)
		if err != nil {
			writeError(w, http.StatusBadRequest, err.Error())
			return
		}
		resp["backtrackReport"] = rep
	case "start":
		// Resuming/entering a specific card is not a normal live op; the
		// session always starts at root. Keep it as a no-op state refresh.
		if req.CardID != "" {
			writeError(w, http.StatusBadRequest, "start 不支持跳转；请使用 advance/back")
			return
		}
	default:
		writeError(w, http.StatusBadRequest, "未知操作: "+req.Op)
		return
	}

	s.persist(sess)
	resp["view"] = sess.BuildView(req.LiveSec)
	writeJSON(w, http.StatusOK, resp)
}

func (s *server) handleHealth(w http.ResponseWriter, r *http.Request) {
	g, err := s.graphs.Load()
	if err != nil {
		writeJSON(w, http.StatusOK, map[string]any{"ok": true, "cards": 0, "graphError": err.Error()})
		return
	}
	writeJSON(w, http.StatusOK, map[string]any{"ok": true, "cards": len(g.Cards), "graphId": g.ID})
}

// routes builds the mux. Tests call it with a recorder, no network socket.
func (s *server) routes() http.Handler {
	mux := http.NewServeMux()
	mux.HandleFunc("GET /api/health", s.handleHealth)
	mux.HandleFunc("GET /api/graph", s.handleGetGraph)
	mux.HandleFunc("PUT /api/graph", s.handlePutGraph)
	mux.HandleFunc("POST /api/graph/reset", s.handleResetGraph)
	mux.HandleFunc("GET /api/sessions", s.handleListSessions)
	mux.HandleFunc("POST /api/sessions", s.handleCreateSession)
	mux.HandleFunc("GET /api/sessions/{id}", s.handleGetSession)
	mux.HandleFunc("POST /api/sessions/{id}/save", s.handleSaveSession)
	mux.HandleFunc("POST /api/sessions/{id}/action", s.handleAction)

	webFS, err := fs.Sub(webEmbed, "web")
	if err != nil {
		log.Fatal(err)
	}
	fileServer := http.FileServer(http.FS(webFS))
	mux.Handle("GET /", http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		if strings.HasPrefix(r.URL.Path, "/api/") {
			writeError(w, http.StatusNotFound, "未知 API 路径: "+r.URL.Path)
			return
		}
		// Nice page aliases.
		switch r.URL.Path {
		case "/console", "/console/":
			r.URL.Path = "/index.html"
		case "/screen", "/screen/":
			r.URL.Path = "/screen.html"
		case "/replay", "/replay/":
			r.URL.Path = "/replay.html"
		case "/edit", "/edit/":
			r.URL.Path = "/edit.html"
		}
		fileServer.ServeHTTP(w, r)
	}))
	return logRequests(mux)
}

func logRequests(h http.Handler) http.Handler {
	return http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		log.Printf("%s %s", r.Method, r.URL.RequestURI())
		h.ServeHTTP(w, r)
	})
}

func main() {
	dataDir := os.Getenv("DATA_DIR")
	addr := os.Getenv("ADDR")
	if addr == "" {
		port := os.Getenv("PORT")
		if port == "" {
			port = "8080"
		}
		addr = "127.0.0.1:" + port
	}
	srv := newServer(dataDir)
	httpSrv := &http.Server{Addr: addr, Handler: srv.routes()}
	log.Printf("口试追问控制台已启动: http://%s/ （控制台 /console，大屏 /screen，回看 /replay，编辑 /edit）", addr)
	log.Printf("数据目录: %s", dataDirOrDefault(dataDir))
	if err := httpSrv.ListenAndServe(); err != nil && !errors.Is(err, http.ErrServerClosed) {
		log.Fatalf("服务器启动失败: %v", err)
	}
}

func dataDirOrDefault(d string) string {
	if d == "" {
		return "data"
	}
	return d
}
