// Command server 启动本地排练口令台：Go 标准库 HTTP 服务 + 内嵌原生浏览器页面。
//
// 默认监听 127.0.0.1:8080，可用 HOST / PORT 环境变量覆盖
// （与 tools/preview.mjs 的约定一致）。不连接任何真实舞台设备。
package main

import (
	"context"
	"errors"
	"log"
	"net/http"
	"os"
	"os/signal"
	"syscall"
	"time"

	"stagecue/internal/httpserver"
)

func main() {
	host := os.Getenv("HOST")
	if host == "" {
		host = "127.0.0.1"
	}
	port := os.Getenv("PORT")
	if port == "" {
		port = "8080"
	}
	addr := host + ":" + port

	srv := &http.Server{
		Addr:              addr,
		Handler:           httpserver.New().Handler(),
		ReadHeaderTimeout: 10 * time.Second,
	}

	go func() {
		log.Printf("舞台排练安全口令台已启动：http://%s", addr)
		log.Printf("舞监台 / 演员大按钮视图 / 消息回放验证 均在同一页面；Ctrl+C 退出")
		if err := srv.ListenAndServe(); err != nil && !errors.Is(err, http.ErrServerClosed) {
			log.Fatalf("HTTP 服务启动失败：%v", err)
		}
	}()

	stop := make(chan os.Signal, 1)
	signal.Notify(stop, os.Interrupt, syscall.SIGTERM)
	<-stop
	log.Printf("收到退出信号，正在关闭服务…")
	ctx, cancel := context.WithTimeout(context.Background(), 3*time.Second)
	defer cancel()
	if err := srv.Shutdown(ctx); err != nil {
		log.Printf("优雅关闭失败：%v", err)
	}
}
