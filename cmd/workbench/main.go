package main

import (
	"example.com/workbench/internal/broker"
	"example.com/workbench/internal/session"
	"example.com/workbench/internal/web"
	"flag"
	"fmt"
	"net"
	"net/http"
	"os"
	"os/signal"
	"syscall"
)

func main() {
	brokerMode := flag.Bool("broker", false, "internal session broker")
	fixture := flag.String("fixture", "build/actor", "fixed actor executable")
	listen := flag.String("listen", "127.0.0.1:8080", "local HTTP address")
	flag.Parse()
	if *brokerMode {
		broker.Main(*fixture)
		return
	}
	binary, err := os.Executable()
	if err != nil {
		panic(err)
	}
	s, err := session.Open(binary, *fixture)
	if err != nil {
		panic(err)
	}
	defer s.Close()
	l, err := net.Listen("tcp", *listen)
	if err != nil {
		panic(err)
	}
	fmt.Println("WORKBENCH http://" + l.Addr().String())
	signals := make(chan os.Signal, 1)
	signal.Notify(signals, syscall.SIGINT, syscall.SIGTERM)
	go func() { <-signals; _ = s.Close(); _ = l.Close() }()
	err = http.Serve(l, web.Handler(s))
	if err != nil {
		fmt.Fprintln(os.Stderr, err)
	}
}
