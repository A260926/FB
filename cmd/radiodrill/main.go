// radiodrill serves the local half-duplex drill pages.
package main

import (
	"flag"
	"fmt"
	"log"
	"net/http"
	"strings"
	"time"

	"radiodrill/internal/server"
)

func main() {
	addr := flag.String("addr", "127.0.0.1:8080", "监听地址（仅局域网演练）")
	tail := flag.Int64("tail", 200, "尾音窗口毫秒数")
	seatList := flag.String("seats", "1:一席,2:二席,3:三席,4:四席",
		"席位列表，格式 编号:名称,编号:名称")
	flag.Parse()

	var stations []server.StationConfig
	for _, item := range strings.Split(*seatList, ",") {
		parts := strings.SplitN(item, ":", 2)
		if len(parts) != 2 {
			log.Fatalf("席位格式错误: %q", item)
		}
		var id int
		if _, err := fmt.Sscanf(strings.TrimSpace(parts[0]), "%d", &id); err != nil {
			log.Fatalf("席位编号无效: %q", parts[0])
		}
		stations = append(stations, server.StationConfig{ID: id, Name: strings.TrimSpace(parts[1])})
	}

	srv := server.New(server.Config{Stations: stations, TailMs: *tail})
	srv.StartTicker(100 * time.Millisecond)
	log.Printf("无线电半双工演练已启动: http://%s/", *addr)
	log.Printf("学员台示例: http://%s/station/1/  教员台: http://%s/instructor/", *addr, *addr)
	if err := http.ListenAndServe(*addr, srv.Handler()); err != nil {
		log.Fatal(err)
	}
}
