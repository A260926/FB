package main

import (
	"context"
	"errors"
	"flag"
	"log"
	"net/http"
	"os"
	"os/signal"
	"syscall"
	"time"
)

func defaultAddr() string {
	if a := os.Getenv("CONSOLE_ADDR"); a != "" {
		return a
	}
	// 与 tools/preview.mjs 的 PORT 约定保持一致，方便培训环境换端口。
	if p := os.Getenv("PORT"); p != "" {
		return "127.0.0.1:" + p
	}
	return "127.0.0.1:8080"
}

func main() {
	addr := flag.String("addr", defaultAddr(), "监听地址（也可用 CONSOLE_ADDR 或 PORT 环境变量）")
	dataDir := flag.String("data", "data", "状态持久化目录（state.json / audit.jsonl）")
	flag.Parse()

	store, err := OpenStore(*dataDir)
	if err != nil {
		log.Fatalf("初始化存储失败: %v", err)
	}
	server, err := NewServer(store)
	if err != nil {
		log.Fatalf("初始化 HTTP 服务失败: %v", err)
	}

	httpSrv := &http.Server{
		Addr:              *addr,
		Handler:           server.Handler(),
		ReadHeaderTimeout: 10 * time.Second,
	}

	ctx, stop := signal.NotifyContext(context.Background(), os.Interrupt, syscall.SIGTERM)
	defer stop()

	go func() {
		log.Printf("离线同传控制台已启动：http://%s （数据目录 %s）", *addr, *dataDir)
		if err := httpSrv.ListenAndServe(); err != nil && !errors.Is(err, http.ErrServerClosed) {
			log.Fatalf("HTTP 服务失败: %v", err)
		}
	}()

	<-ctx.Done()
	log.Println("收到退出信号，正在优雅关闭…")
	shutdownCtx, cancel := context.WithTimeout(context.Background(), 3*time.Second)
	defer cancel()
	if err := httpSrv.Shutdown(shutdownCtx); err != nil {
		log.Printf("关闭超时: %v", err)
	}
}
