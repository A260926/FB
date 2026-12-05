// Command server 启动击剑淘汰签表修订器：静态页面 + JSON API。
// 默认仅监听 127.0.0.1:8080，可用 PORT 环境变量改端口。
package main

import (
	"encoding/json"
	"log"
	"net/http"
	"os"
	"path/filepath"

	"fencing-camp/internal/app"
	"fencing-camp/internal/demo"
)

func main() {
	staticDir := envOr("STATIC_DIR", filepath.Join("web", "static"))
	addr := "127.0.0.1:" + envOr("PORT", "8080")
	log.Printf("击剑淘汰签表修订器: http://%s （演示签表 id=%s）", addr, demo.DemoID)
	if err := http.ListenAndServe(addr, newHandler(staticDir)); err != nil {
		log.Fatal(err)
	}
}

// newHandler 装配完整路由：应用 API、静态资源与演示专用接口。
// 独立成函数以便在不监听端口的情况下做端到端测试。
func newHandler(staticDir string) http.Handler {
	svc := app.New()

	// 预置十三人演示签表（纠错前状态），失败直接退出以便暴露问题。
	if err := demo.LoadStageA(svc); err != nil {
		log.Fatalf("加载演示签表失败: %v", err)
	}
	srv := app.NewServer(svc, staticDir)
	mux := srv.Mux()

	// 演示剧本接口：每次调用在独立服务上重跑固定步骤，结果确定。
	mux.HandleFunc("GET /api/demo/transcript", func(w http.ResponseWriter, r *http.Request) {
		transcript, err := demo.Run()
		if err != nil {
			writeJSON(w, http.StatusInternalServerError,
				map[string]string{"error": "演示剧本执行失败: " + err.Error()})
			return
		}
		writeJSON(w, http.StatusOK, transcript)
	})
	// 重置演示签表到纠错前状态，方便教练反复练习。
	mux.HandleFunc("POST /api/demo/reset", func(w http.ResponseWriter, r *http.Request) {
		fresh := app.New()
		if err := demo.LoadStageA(fresh); err != nil {
			writeJSON(w, http.StatusInternalServerError, map[string]string{"error": "重置失败"})
			return
		}
		svc.Replace(fresh)
		b, err := svc.Get(demo.DemoID)
		if err != nil {
			writeJSON(w, http.StatusInternalServerError, map[string]string{"error": "重置后读取失败"})
			return
		}
		writeJSON(w, http.StatusOK, b.View())
	})
	return srv.Handler()
}

func envOr(key, fallback string) string {
	if v := os.Getenv(key); v != "" {
		return v
	}
	return fallback
}

func writeJSON(w http.ResponseWriter, status int, v any) {
	w.Header().Set("Content-Type", "application/json; charset=utf-8")
	w.Header().Set("Cache-Control", "no-store")
	w.WriteHeader(status)
	_ = json.NewEncoder(w).Encode(v)
}
