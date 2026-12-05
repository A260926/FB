// 命令 volleyballboard 启动训练用排球轮转板的本地服务。
// 只使用 Go 标准库：net/http 提供编辑页、只读场地图与 JSON API，
// go:embed 内嵌前端静态资源；数据保存在本地 JSON 文件，不接入任何赛事系统。
package main

import (
	"embed"
	"encoding/json"
	"errors"
	"flag"
	"io/fs"
	"log"
	"net/http"
	"sync"
	"time"

	"volleyballboard/internal/engine"
)

//go:embed web
var webFS embed.FS

// server 持有当前编辑中的板与本地文件存储。
type server struct {
	mu      sync.Mutex
	store   *engine.Store
	current *engine.Match
	demoLog []engine.DemoEvent
}

func main() {
	addr := flag.String("addr", "127.0.0.1:8080", "监听地址")
	dataDir := flag.String("data", "data", "轮转板 JSON 保存目录")
	flag.Parse()

	store, err := engine.NewStore(*dataDir)
	if err != nil {
		log.Fatalf("初始化数据目录失败: %v", err)
	}
	srv := &server{store: store}
	log.Printf("排球训练轮转板已启动：编辑页 http://%s/  只读场地图 http://%s/view", *addr, *addr)
	log.Fatal(http.ListenAndServe(*addr, newMux(srv)))
}

// newMux 装配全部路由，独立成函数以便测试使用 httptest 驱动。
func newMux(srv *server) http.Handler {
	mux := http.NewServeMux()
	// 静态页面与脚本（嵌入文件系统）。
	static, err := fs.Sub(webFS, "web")
	if err != nil {
		log.Fatal(err)
	}
	mux.Handle("GET /static/", http.StripPrefix("/static/", http.FileServer(http.FS(static))))
	mux.HandleFunc("GET /", func(w http.ResponseWriter, r *http.Request) {
		if r.URL.Path != "/" {
			http.NotFound(w, r)
			return
		}
		http.ServeFileFS(w, r, static, "index.html")
	})
	mux.HandleFunc("GET /view", func(w http.ResponseWriter, r *http.Request) {
		http.ServeFileFS(w, r, static, "view.html")
	})

	// JSON API。
	mux.HandleFunc("GET /api/state", srv.handleState)
	mux.HandleFunc("GET /api/rules", handleRules)
	mux.HandleFunc("POST /api/new", srv.handleNew)
	mux.HandleFunc("POST /api/demo", srv.handleDemo)
	mux.HandleFunc("POST /api/score", srv.handleScore)
	mux.HandleFunc("POST /api/undo", srv.handleUndo)
	mux.HandleFunc("POST /api/libero", srv.handleLibero)
	mux.HandleFunc("POST /api/sub", srv.handleSub)
	mux.HandleFunc("POST /api/placement", srv.handlePlacement)
	mux.HandleFunc("POST /api/endset", srv.handleEndSet)
	mux.HandleFunc("POST /api/save", srv.handleSave)
	mux.HandleFunc("GET /api/boards", srv.handleBoards)
	mux.HandleFunc("GET /api/board", srv.handleBoard)
	mux.HandleFunc("POST /api/load", srv.handleLoad)
	return mux
}

// rules 是写在页面上的同一套简化训练规则，API 只用于保持前后端文案一致。
var rules = []string{
	"获得发球权时全队顺时针轮转一次（6号位队员轮转到1号位发球）；继续发球的一方不轮转。",
	"普通换人按换人组合登记，同一局里该组合只能由固定的原搭档互换，不能换人或换位置。",
	"自由人仅可替换后排队员，不能发球；上场时保留被替队员的身份，随其轮转位置一起移动。",
	"自由人轮转到前排或发球位之前必须先换回；自由人在场时不能用普通换人洗掉替换链。",
	"拖动接发站位只改变实际站位，不改变六个轮转序号。",
	"撤销一次得分会同时恢复发球方、轮转、接发站位以及依赖那次轮转的合法性提示。",
	"一局结束后归档本局回放并清空本局替换资格；上一局的逐回合回放仍可查看。",
}

func handleRules(w http.ResponseWriter, _ *http.Request) {
	writeJSON(w, http.StatusOK, map[string]any{"rules": rules})
}

func (s *server) handleState(w http.ResponseWriter, _ *http.Request) {
	s.mu.Lock()
	defer s.mu.Unlock()
	if s.current == nil {
		writeJSON(w, http.StatusNotFound, map[string]string{"error": "当前没有打开的轮转板，请先新建或载入示例"})
		return
	}
	writeJSON(w, http.StatusOK, s.statePayload())
}

func (s *server) statePayload() map[string]any {
	return map[string]any{
		"match":   s.current,
		"demoLog": s.demoLog,
		"rules":   rules,
	}
}

type newRequest struct {
	ID       string   `json:"id"`
	LiberoID string   `json:"liberoId"`
	Rotation []string `json:"rotation"`
	Server   string   `json:"server"`
}

func (s *server) handleNew(w http.ResponseWriter, r *http.Request) {
	var req newRequest
	if err := decode(r, &req); err != nil {
		writeError(w, http.StatusBadRequest, err)
		return
	}
	if req.ID == "" {
		req.ID = "board-" + time.Now().Format("20060102-150405")
	}
	m, err := engine.NewMatch(req.ID, engine.DemoRoster(), req.LiberoID, req.Rotation, req.Server)
	if err != nil {
		writeError(w, http.StatusBadRequest, err)
		return
	}
	s.mu.Lock()
	s.current = m
	s.demoLog = nil
	payload := s.statePayload()
	s.mu.Unlock()
	writeJSON(w, http.StatusOK, payload)
}

func (s *server) handleDemo(w http.ResponseWriter, _ *http.Request) {
	m, demoLog, err := engine.BuildDemoMatch()
	if err != nil {
		writeError(w, http.StatusInternalServerError, err)
		return
	}
	s.mu.Lock()
	s.current = m
	s.demoLog = demoLog
	payload := s.statePayload()
	s.mu.Unlock()
	writeJSON(w, http.StatusOK, payload)
}

type scoreRequest struct {
	Winner string `json:"winner"`
}

func (s *server) handleScore(w http.ResponseWriter, r *http.Request) {
	var req scoreRequest
	if err := decode(r, &req); err != nil {
		writeError(w, http.StatusBadRequest, err)
		return
	}
	s.mu.Lock()
	defer s.mu.Unlock()
	if s.current == nil {
		writeError(w, http.StatusNotFound, errors.New("没有打开的轮转板"))
		return
	}
	if err := s.current.ScorePoint(req.Winner); err != nil {
		writeDomainError(w, err)
		return
	}
	writeJSON(w, http.StatusOK, s.statePayload())
}

func (s *server) handleUndo(w http.ResponseWriter, _ *http.Request) {
	s.mu.Lock()
	defer s.mu.Unlock()
	if s.current == nil {
		writeError(w, http.StatusNotFound, errors.New("没有打开的轮转板"))
		return
	}
	if err := s.current.Undo(); err != nil {
		writeDomainError(w, err)
		return
	}
	writeJSON(w, http.StatusOK, s.statePayload())
}

type positionRequest struct {
	Position int `json:"position"`
}

func (s *server) handleLibero(w http.ResponseWriter, r *http.Request) {
	var req positionRequest
	if err := decode(r, &req); err != nil {
		writeError(w, http.StatusBadRequest, err)
		return
	}
	s.mu.Lock()
	defer s.mu.Unlock()
	if s.current == nil {
		writeError(w, http.StatusNotFound, errors.New("没有打开的轮转板"))
		return
	}
	if err := s.current.LiberoSwap(req.Position); err != nil {
		writeDomainError(w, err)
		return
	}
	writeJSON(w, http.StatusOK, s.statePayload())
}

type subRequest struct {
	PairKey  string `json:"pairKey"`
	BenchID  string `json:"benchId"`
	Position int    `json:"position"`
}

func (s *server) handleSub(w http.ResponseWriter, r *http.Request) {
	var req subRequest
	if err := decode(r, &req); err != nil {
		writeError(w, http.StatusBadRequest, err)
		return
	}
	s.mu.Lock()
	defer s.mu.Unlock()
	if s.current == nil {
		writeError(w, http.StatusNotFound, errors.New("没有打开的轮转板"))
		return
	}
	if err := s.current.NormalSub(req.PairKey, req.BenchID, req.Position); err != nil {
		writeDomainError(w, err)
		return
	}
	writeJSON(w, http.StatusOK, s.statePayload())
}

type placementRequest struct {
	FromSlot string `json:"fromSlot"`
	ToSlot   string `json:"toSlot"`
}

func (s *server) handlePlacement(w http.ResponseWriter, r *http.Request) {
	var req placementRequest
	if err := decode(r, &req); err != nil {
		writeError(w, http.StatusBadRequest, err)
		return
	}
	s.mu.Lock()
	defer s.mu.Unlock()
	if s.current == nil {
		writeError(w, http.StatusNotFound, errors.New("没有打开的轮转板"))
		return
	}
	if err := s.current.MovePlacement(req.FromSlot, req.ToSlot); err != nil {
		writeDomainError(w, err)
		return
	}
	writeJSON(w, http.StatusOK, s.statePayload())
}

func (s *server) handleEndSet(w http.ResponseWriter, _ *http.Request) {
	s.mu.Lock()
	defer s.mu.Unlock()
	if s.current == nil {
		writeError(w, http.StatusNotFound, errors.New("没有打开的轮转板"))
		return
	}
	if err := s.current.EndSet(time.Now().UTC().Format(time.RFC3339)); err != nil {
		writeDomainError(w, err)
		return
	}
	writeJSON(w, http.StatusOK, s.statePayload())
}

func (s *server) handleSave(w http.ResponseWriter, _ *http.Request) {
	s.mu.Lock()
	defer s.mu.Unlock()
	if s.current == nil {
		writeError(w, http.StatusNotFound, errors.New("没有打开的轮转板"))
		return
	}
	if err := s.store.Save(s.current); err != nil {
		writeError(w, http.StatusInternalServerError, err)
		return
	}
	writeJSON(w, http.StatusOK, map[string]any{"saved": true, "id": s.current.ID, "match": s.current})
}

func (s *server) handleBoards(w http.ResponseWriter, _ *http.Request) {
	ids, err := s.store.List()
	if err != nil {
		writeError(w, http.StatusInternalServerError, err)
		return
	}
	writeJSON(w, http.StatusOK, map[string]any{"boards": ids})
}

type loadRequest struct {
	ID string `json:"id"`
}

// handleBoard 只读返回已保存的板，不改变教练当前正在编辑的状态（供只读场地图使用）。
func (s *server) handleBoard(w http.ResponseWriter, r *http.Request) {
	id := r.URL.Query().Get("id")
	if id == "" {
		writeError(w, http.StatusBadRequest, errors.New("缺少 id 参数"))
		return
	}
	m, err := s.store.Load(id)
	if err != nil {
		writeError(w, http.StatusNotFound, err)
		return
	}
	writeJSON(w, http.StatusOK, map[string]any{"match": m})
}

func (s *server) handleLoad(w http.ResponseWriter, r *http.Request) {
	var req loadRequest
	if err := decode(r, &req); err != nil {
		writeError(w, http.StatusBadRequest, err)
		return
	}
	m, err := s.store.Load(req.ID)
	if err != nil {
		writeError(w, http.StatusNotFound, err)
		return
	}
	s.mu.Lock()
	s.current = m
	s.demoLog = nil
	payload := s.statePayload()
	s.mu.Unlock()
	writeJSON(w, http.StatusOK, payload)
}

func decode(r *http.Request, v any) error {
	dec := json.NewDecoder(http.MaxBytesReader(nil, r.Body, 1<<20))
	dec.DisallowUnknownFields()
	return dec.Decode(v)
}

func writeJSON(w http.ResponseWriter, status int, v any) {
	w.Header().Set("Content-Type", "application/json; charset=utf-8")
	w.Header().Set("Cache-Control", "no-store")
	w.WriteHeader(status)
	_ = json.NewEncoder(w).Encode(v)
}

func writeError(w http.ResponseWriter, status int, err error) {
	writeJSON(w, status, map[string]string{"error": err.Error()})
}

// writeDomainError 把领域规则冲突统一映射为 409，其余错误为 400。
func writeDomainError(w http.ResponseWriter, err error) {
	status := http.StatusConflict
	writeJSON(w, status, map[string]string{"error": err.Error()})
}
