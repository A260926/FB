// Command drill-server 启动消防搜索演练本地网页：
// Go 标准库 net/http 提供 JSON API，并托管内嵌的 JavaScript + SVG 页面。
//
// 用法：
//
//	go run ./cmd/drill-server            # 默认监听 127.0.0.1:8090
//	PORT=8080 go run ./cmd/drill-server  # 或用 PORT / ADDR 指定监听地址
package main

import (
	"log"
	"net/http"
	"os"

	"firedrill/internal/api"
	"firedrill/internal/drill"
	"firedrill/web"
)

func listenAddr() string {
	if addr := os.Getenv("ADDR"); addr != "" {
		return addr
	}
	if port := os.Getenv("PORT"); port != "" {
		return "127.0.0.1:" + port
	}
	return "127.0.0.1:8090"
}

func main() {
	store := drill.MustNewDefaultStore()
	srv := api.New(store)
	srv.RegisterWeb(web.Files)

	addr := listenAddr()
	log.Printf("消防社团搜索演练台已启动：http://%s （仅本机访问；桌面训练，非真实救援指导）", addr)
	httpSrv := &http.Server{Addr: addr, Handler: srv.Handler()}
	if err := httpSrv.ListenAndServe(); err != nil && err != http.ErrServerClosed {
		log.Fatalf("服务器启动失败：%v", err)
	}
}
