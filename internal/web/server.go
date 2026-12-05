// Package web 用 net/http 暴露合成电源状态服务，页面静态资源通过 go:embed 打包。
package web

import (
	"embed"
	"encoding/json"
	"io/fs"
	"net/http"
	"sync"

	"powerlab/internal/powerlab"
)

//go:embed static
var staticFS embed.FS

// Server 持有当前配置与引擎；替换配置会重建引擎与虚拟时钟。
type Server struct {
	mu     sync.Mutex
	cfg    powerlab.Config
	engine *powerlab.Engine
}

// NewServer 用给定配置初始化服务；配置本身的硬性校验错误直接返回。
func NewServer(cfg powerlab.Config) (*Server, error) {
	eng, err := powerlab.NewEngine(cfg)
	if err != nil {
		return nil, err
	}
	return &Server{cfg: cfg, engine: eng}, nil
}

type advanceReq struct {
	Ms int64 `json:"ms"`
}

type glitchReq struct {
	RailID     string  `json:"railId"`
	DurationMs int64   `json:"durationMs"`
	Voltage    float64 `json:"voltage"`
}

type configResp struct {
	Config powerlab.Config `json:"config"`
}

// Handler 注册全部 HTTP 路由。
func (s *Server) Handler() http.Handler {
	mux := http.NewServeMux()

	sub, _ := fs.Sub(staticFS, "static")
	mux.Handle("GET /", http.FileServerFS(sub))

	mux.HandleFunc("GET /api/config", func(w http.ResponseWriter, r *http.Request) {
		s.mu.Lock()
		cfg := s.cfg
		s.mu.Unlock()
		writeJSON(w, http.StatusOK, configResp{Config: cfg})
	})

	mux.HandleFunc("POST /api/config", func(w http.ResponseWriter, r *http.Request) {
		var cfg powerlab.Config
		if err := json.NewDecoder(r.Body).Decode(&cfg); err != nil {
			writeError(w, http.StatusBadRequest, "配置 JSON 无法解析："+err.Error())
			return
		}
		eng, err := powerlab.NewEngine(cfg)
		if err != nil {
			writeError(w, http.StatusBadRequest, err.Error())
			return
		}
		s.mu.Lock()
		s.cfg = cfg
		s.engine = eng
		snap := eng.Snapshot()
		s.mu.Unlock()
		writeJSON(w, http.StatusOK, snap)
	})

	mux.HandleFunc("POST /api/start", func(w http.ResponseWriter, r *http.Request) {
		s.mu.Lock()
		snap := s.engine.Start()
		s.mu.Unlock()
		writeJSON(w, http.StatusOK, snap)
	})

	mux.HandleFunc("POST /api/advance", func(w http.ResponseWriter, r *http.Request) {
		var req advanceReq
		if err := json.NewDecoder(r.Body).Decode(&req); err != nil {
			writeError(w, http.StatusBadRequest, err.Error())
			return
		}
		s.mu.Lock()
		snap := s.engine.Advance(req.Ms)
		s.mu.Unlock()
		writeJSON(w, http.StatusOK, snap)
	})

	mux.HandleFunc("POST /api/glitch", func(w http.ResponseWriter, r *http.Request) {
		var req glitchReq
		if err := json.NewDecoder(r.Body).Decode(&req); err != nil {
			writeError(w, http.StatusBadRequest, err.Error())
			return
		}
		if req.DurationMs <= 0 {
			writeError(w, http.StatusBadRequest, "扰动时长必须为正数")
			return
		}
		s.mu.Lock()
		snap := s.engine.InjectGlitch(req.RailID, powerlab.Glitch{
			AtMs:       0,
			DurationMs: req.DurationMs,
			Voltage:    req.Voltage,
		})
		s.mu.Unlock()
		writeJSON(w, http.StatusOK, snap)
	})

	mux.HandleFunc("GET /api/state", func(w http.ResponseWriter, r *http.Request) {
		s.mu.Lock()
		snap := s.engine.Snapshot()
		s.mu.Unlock()
		writeJSON(w, http.StatusOK, snap)
	})

	mux.HandleFunc("GET /api/scenarios", func(w http.ResponseWriter, r *http.Request) {
		writeJSON(w, http.StatusOK, map[string]powerlab.Config{
			"default": powerlab.DefaultConfig(),
			"cycle":   powerlab.CycleConfig(),
		})
	})

	return mux
}

func writeJSON(w http.ResponseWriter, status int, v any) {
	w.Header().Set("Content-Type", "application/json; charset=utf-8")
	w.Header().Set("Cache-Control", "no-store")
	w.WriteHeader(status)
	_ = json.NewEncoder(w).Encode(v)
}

func writeError(w http.ResponseWriter, status int, msg string) {
	writeJSON(w, status, map[string]string{"error": msg})
}
