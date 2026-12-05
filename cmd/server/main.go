// 命令行入口：合成多路电源上电虚拟控制台。
// 仅监听 127.0.0.1，所有电压均为课堂合成数值，不连接任何真实电源硬件。
package main

import (
	"flag"
	"log"
	"net/http"

	"powerlab/internal/powerlab"
	"powerlab/internal/web"
)

func main() {
	addr := flag.String("addr", "127.0.0.1:8080", "HTTP 监听地址")
	scenario := flag.String("scenario", "default", "内置示例：default（三路级联+独立）或 cycle（依赖环）")
	flag.Parse()

	cfg := powerlab.DefaultConfig()
	if *scenario == "cycle" {
		cfg = powerlab.CycleConfig()
	}
	srv, err := web.NewServer(cfg)
	if err != nil {
		log.Fatalf("初始化失败：%v", err)
	}
	log.Printf("合成电源虚拟控制台（示例=%s）监听 http://%s", *scenario, *addr)
	if err := http.ListenAndServe(*addr, srv.Handler()); err != nil {
		log.Fatal(err)
	}
}
