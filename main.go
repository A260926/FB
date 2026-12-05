// Command drillserver 启动无人机课程纯软件状态演练台。
//
// 逻辑时间由 Go 标准库 time.Ticker 驱动（100ms 节拍 → 0.1 逻辑秒），
// 前端为原生 JavaScript 两块控制页 + 回放页，全部资源通过 go:embed 打包。
// 本程序不连接任何真实飞控，也不提供实飞参数。
package main

import (
	"embed"
	"io/fs"
	"log"
	"net/http"
	"os"
	"time"

	"drone-rehearsal/internal/server"
	"drone-rehearsal/internal/sim"
)

//go:embed web
var webEmbed embed.FS

//go:embed scenarios
var scenarioEmbed embed.FS

func main() {
	webFS, err := fs.Sub(webEmbed, "web")
	if err != nil {
		log.Fatalf("前端资源: %v", err)
	}
	scenarios, err := sim.LoadScenariosFS(scenarioEmbed, "scenarios")
	if err != nil {
		log.Fatalf("课堂剧本材料: %v", err)
	}
	if len(scenarios) == 0 {
		log.Fatal("未找到任何课堂剧本")
	}

	eng := sim.NewEngine(sim.DefaultConfig())
	// 默认会话直接开钟：打开两块页面即可看到无人机在起降点的实时虚拟态势；
	// 教员应用新设置或载入剧本时会复位并按新配置运行。
	if err := eng.Command(sim.Command{Cmd: "start"}); err != nil {
		log.Fatalf("初始开钟失败: %v", err)
	}
	srv := server.New(eng, scenarios, webFS)

	// Go 标准库推进逻辑时间：固定墙钟节拍调用内核的逻辑步进。
	go func() {
		ticker := time.NewTicker(100 * time.Millisecond)
		defer ticker.Stop()
		for range ticker.C {
			eng.TickWall()
		}
	}()

	port := os.Getenv("PORT")
	if port == "" {
		port = "8080"
	}
	addr := "127.0.0.1:" + port
	log.Printf("无人机课程状态演练台已启动：http://%s/", addr)
	log.Printf("  教员台  http://%s/instructor.html", addr)
	log.Printf("  学生页  http://%s/student.html", addr)
	log.Printf("  回放页  http://%s/replay.html", addr)
	log.Printf("  剧本材料 %d 份；纯软件仿真，不连接真实飞控", len(scenarios))

	httpSrv := &http.Server{
		Addr:              addr,
		Handler:           srv.Handler(),
		ReadHeaderTimeout: 5 * time.Second,
	}
	if err := httpSrv.ListenAndServe(); err != nil && err != http.ErrServerClosed {
		log.Fatalf("HTTP 服务失败: %v", err)
	}
}
