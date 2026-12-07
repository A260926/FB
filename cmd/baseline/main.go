package main

import (
	"context"
	"errors"
	"fmt"
	"net"
	"time"

	"github.com/cenkalti/rpc2"
)

type observedCodec struct {
	rpc2.Codec
	decoded chan struct{}
}

func (c *observedCodec) ReadResponseBody(reply interface{}) error {
	err := c.Codec.ReadResponseBody(reply)
	c.decoded <- struct{}{}
	return err
}

func main() {
	left, right := net.Pipe()
	defer left.Close()
	defer right.Close()
	left.SetDeadline(time.Now().Add(5 * time.Second))
	right.SetDeadline(time.Now().Add(5 * time.Second))
	entered, release := make(chan struct{}), make(chan struct{})
	server := rpc2.NewServer()
	server.Handle("hold", func(_ *rpc2.Client, _ int, reply *int) error {
		close(entered)
		<-release
		*reply = 73
		return nil
	})
	server.Handle("echo", func(_ *rpc2.Client, value int, reply *int) error {
		*reply = value
		return nil
	})
	serverDone := make(chan struct{})
	go func() { server.ServeConn(left); close(serverDone) }()
	codec := &observedCodec{Codec: rpc2.NewGobCodec(right), decoded: make(chan struct{}, 4)}
	client := rpc2.NewClientWithCodec(codec)
	clientDone := make(chan struct{})
	go func() { client.Run(); close(clientDone) }()
	ctx, cancel := context.WithCancel(context.Background())
	var reply int
	callDone := make(chan error, 1)
	go func() { callDone <- client.CallWithContext(ctx, "hold", 0, &reply) }()
	<-entered
	cancel()
	if err := <-callDone; !errors.Is(err, context.Canceled) {
		panic(fmt.Sprintf("cancel result: %v", err))
	}
	fmt.Println("local_cancel=context canceled handler_waiting=true")
	close(release)
	<-codec.decoded
	if reply != 73 {
		panic(fmt.Sprintf("late reply: %d", reply))
	}
	fmt.Println("existing_late_reply=73")
	var next int
	if err := client.Call("echo", 9, &next); err != nil || next != 9 {
		panic(fmt.Sprintf("echo: %d %v", next, err))
	}
	fmt.Println("following_rpc=9")
	client.Close()
	<-clientDone
	<-serverDone
}
