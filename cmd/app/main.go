// cmd/app 启动本地颜料薄层配色工作台。
package main

import (
	"flag"
	"fmt"
	"log"
	"net/http"
	"os"

	"taskapp/app"
)

func main() {
	addr := flag.String("addr", "127.0.0.1:8080", "监听地址")
	input := flag.String("input", "data/scenario.json", "场景输入 JSON（人工构造的公开合成输入）")
	flag.Parse()

	b, err := os.ReadFile(*input)
	if err != nil {
		log.Fatalf("读取输入失败: %v", err)
	}
	h := app.NewHandler(b)
	fmt.Printf("颜料薄层配色工作台: http://%s/ （只读输入 http://%s/input）\n", *addr, *addr)
	log.Fatal(http.ListenAndServe(*addr, h))
}
