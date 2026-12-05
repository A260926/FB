// 论证推演练习台的服务入口。默认只监听 127.0.0.1:8080。
package main

import (
	"embed"
	"flag"
	"io/fs"
	"log"
	"net/http"
	"os"

	"argmap/internal/argmap"
	"argmap/internal/server"
)

//go:embed web
var webFS embed.FS

//go:embed materials/classroom.json
var materialsRaw []byte

func main() {
	addr := flag.String("addr", "127.0.0.1:8080", "监听地址")
	dataDir := flag.String("data", "data", "会话与逐轮快照的存储目录")
	flag.Parse()

	store, err := argmap.NewStore(*dataDir)
	if err != nil {
		log.Fatalf("初始化存储失败: %v", err)
	}
	webSub, err := fs.Sub(webFS, "web")
	if err != nil {
		log.Fatalf("读取内嵌前端失败: %v", err)
	}
	srv := server.New(store, materialsRaw, webSub)

	log.Printf("论证推演练习台已启动：http://%s （数据目录 %s）", *addr, *dataDir)
	httpServer := &http.Server{Addr: *addr, Handler: srv}
	if err := httpServer.ListenAndServe(); err != nil {
		log.Fatal(err)
		os.Exit(1)
	}
}
