// Command elevator-demo 是电梯群控教学演示的 Go 标准库服务端。
//
// 用法：
//
//	go run .                 启动 Web 服务（默认 127.0.0.1:8080，可用 HOST/PORT 覆盖）
//	go run . replay <file>  离线运行一个回放 JSON，打印逐步解释与检查结果
//	go test ./...            运行领域测试与三个场景回放断言
package main

import (
	"embed"
	"encoding/json"
	"fmt"
	"io/fs"
	"log"
	"net/http"
	"os"
	"path/filepath"
	"strings"
	"sync"

	"elevator-demo/internal/elevator"
)

//go:embed web
var webFS embed.FS

type server struct {
	eng *elevator.Engine
	mu  sync.Mutex
}

func main() {
	if len(os.Args) > 1 && os.Args[1] == "replay" {
		if len(os.Args) < 3 {
			fmt.Fprintln(os.Stderr, "用法: elevator-demo replay <replay.json>")
			os.Exit(2)
		}
		os.Exit(runReplayCLI(os.Args[2]))
	}
	if len(os.Args) > 1 && os.Args[1] == "replays" {
		dir := "web/replays"
		if len(os.Args) >= 3 {
			dir = os.Args[2]
		}
		os.Exit(runReplayDirCLI(dir))
	}

	addr := listenAddr()
	srv := &server{eng: elevator.New(8)}
	mux := newMux(srv)

	log.Printf("电梯群控教学演示已启动：http://%s （两台轿厢 / 八层）", addr)
	if err := http.ListenAndServe(addr, mux); err != nil {
		log.Fatal(err)
	}
}

// newMux 装配 API 路由与嵌入的原生 JS 静态资源，供服务与 HTTP 测试共用。
func newMux(srv *server) http.Handler {
	mux := http.NewServeMux()
	mux.HandleFunc("GET /api/health", srv.handleHealth)
	mux.HandleFunc("GET /api/state", srv.handleState)
	mux.HandleFunc("GET /api/script", srv.handleScript)
	mux.HandleFunc("POST /api/action", srv.handleAction)
	mux.HandleFunc("POST /api/replay/run", srv.handleReplayRun)

	webSub, err := fs.Sub(webFS, "web")
	if err != nil {
		log.Fatal(err)
	}
	mux.Handle("GET /", http.FileServer(http.FS(webSub)))
	return mux
}

func listenAddr() string {
	host := os.Getenv("HOST")
	if host == "" {
		host = "127.0.0.1"
	}
	port := os.Getenv("PORT")
	if port == "" {
		port = "8080"
	}
	return host + ":" + port
}

func (s *server) handleHealth(w http.ResponseWriter, r *http.Request) {
	writeJSON(w, http.StatusOK, map[string]any{"ok": true, "service": "elevator-demo"})
}

func (s *server) handleState(w http.ResponseWriter, r *http.Request) {
	s.mu.Lock()
	defer s.mu.Unlock()
	writeJSON(w, http.StatusOK, s.eng)
}

func (s *server) handleScript(w http.ResponseWriter, r *http.Request) {
	s.mu.Lock()
	defer s.mu.Unlock()
	writeJSON(w, http.StatusOK, map[string]any{
		"format":  elevator.ReplayFormat,
		"title":   "课堂会话回放",
		"actions": s.eng.Script,
	})
}

func (s *server) handleAction(w http.ResponseWriter, r *http.Request) {
	var a elevator.Action
	dec := json.NewDecoder(r.Body)
	dec.DisallowUnknownFields()
	if err := dec.Decode(&a); err != nil {
		writeJSON(w, http.StatusBadRequest, map[string]any{"error": "请求体不是合法 Action: " + err.Error()})
		return
	}
	s.mu.Lock()
	defer s.mu.Unlock()
	if err := s.eng.Apply(a); err != nil {
		writeJSON(w, http.StatusBadRequest, map[string]any{"error": err.Error()})
		return
	}
	writeJSON(w, http.StatusOK, map[string]any{"state": s.eng})
}

func (s *server) handleReplayRun(w http.ResponseWriter, r *http.Request) {
	var doc elevator.ReplayDoc
	if err := json.NewDecoder(r.Body).Decode(&doc); err != nil {
		writeJSON(w, http.StatusBadRequest, map[string]any{"error": err.Error()})
		return
	}
	eng, results, err := elevator.RunDoc(&doc)
	resp := map[string]any{
		"checks": results,
		"log":    eng.Log,
		"state":  eng,
	}
	if err != nil {
		resp["error"] = err.Error()
		writeJSON(w, http.StatusUnprocessableEntity, resp)
		return
	}
	writeJSON(w, http.StatusOK, resp)
}

func writeJSON(w http.ResponseWriter, status int, v any) {
	w.Header().Set("Content-Type", "application/json; charset=utf-8")
	w.Header().Set("Cache-Control", "no-store")
	w.WriteHeader(status)
	enc := json.NewEncoder(w)
	enc.SetIndent("", "  ")
	_ = enc.Encode(v)
}

// ---------------- CLI 回放 ----------------

func runReplayCLI(path string) int {
	doc, err := elevator.LoadReplayFile(path)
	if err != nil {
		fmt.Fprintln(os.Stderr, "读取回放失败:", err)
		return 1
	}
	eng, results, err := elevator.RunDoc(doc)
	if doc.Title != "" {
		fmt.Printf("=== 回放：%s（%s）===\n", doc.Title, doc.ID)
	}
	for _, l := range eng.Log {
		tag := strings.ToUpper(l.Kind)
		if l.Car != "" {
			fmt.Printf("[%03d #%d %s %s] %s\n", l.Idx, l.Seq, tag, l.Car, l.Text)
		} else {
			fmt.Printf("[%03d #%d %s] %s\n", l.Idx, l.Seq, tag, l.Text)
		}
	}
	failed := 0
	for _, cr := range results {
		mark := "PASS"
		if !cr.Pass {
			mark = "FAIL"
			failed++
		}
		note := ""
		if cr.Note != "" {
			note = "（" + cr.Note + "）"
		}
		fmt.Printf("CHECK %s frame=%d %s %s -- %s%s\n", mark, cr.FrameIndex, cr.Type, cr.Detail, note, "")
	}
	if err != nil {
		fmt.Fprintln(os.Stderr, "回放执行中断:", err)
		return 1
	}
	if failed > 0 {
		fmt.Printf("回放检查：%d 条失败\n", failed)
		return 1
	}
	fmt.Printf("回放完成：%d 条解释，%d 条检查全部通过；指纹=%s...\n", len(eng.Log), len(results), eng.Signature()[:16])
	return 0
}

func runReplayDirCLI(dir string) int {
	entries, err := os.ReadDir(dir)
	if err != nil {
		fmt.Fprintln(os.Stderr, "读取回放目录失败:", err)
		return 1
	}
	failed := 0
	total := 0
	for _, ent := range entries {
		if ent.IsDir() || !strings.HasSuffix(ent.Name(), ".json") {
			continue
		}
		path := filepath.Join(dir, ent.Name())
		doc, err := elevator.LoadReplayFile(path)
		if err != nil {
			fmt.Printf("FAIL %s: %v\n", ent.Name(), err)
			failed++
			continue
		}
		_, results, err := elevator.RunDoc(doc)
		if err != nil {
			fmt.Printf("FAIL %s: %v\n", ent.Name(), err)
			failed++
			continue
		}
		bad := 0
		for _, cr := range results {
			total++
			if !cr.Pass {
				bad++
				fmt.Printf("  CHECK FAIL frame=%d %s: %s\n", cr.FrameIndex, cr.Type, cr.Detail)
			}
		}
		if bad > 0 {
			failed++
			fmt.Printf("FAIL %s: %d/%d checks failed\n", ent.Name(), bad, len(results))
		} else {
			fmt.Printf("PASS %s: %d checks\n", ent.Name(), len(results))
		}
	}
	if failed > 0 {
		fmt.Printf("目录回放：%d 个文件失败，%d 条检查\n", failed, total)
		return 1
	}
	fmt.Printf("目录回放全部通过：%d 个文件，%d 条检查\n", len(entries), total)
	return 0
}
