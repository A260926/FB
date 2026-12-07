package main

import (
	"fmt"
	"io"
	"log"
	"net"
	"time"

	socks5 "github.com/armon/go-socks5"
)

func observe(rules socks5.RuleSet, want byte) error {
	s, err := socks5.New(&socks5.Config{Rules: rules, Logger: log.New(io.Discard, "", 0)})
	if err != nil {
		return err
	}
	client, server := net.Pipe()
	defer client.Close()
	done := make(chan error, 1)
	go func() { done <- s.ServeConn(server) }()
	client.SetDeadline(time.Now().Add(3 * time.Second))
	if _, err = client.Write([]byte{5, 1, 0}); err != nil {
		return err
	}
	greeting := make([]byte, 2)
	if _, err = io.ReadFull(client, greeting); err != nil {
		return err
	}
	if greeting[0] != 5 || greeting[1] != 0 {
		return fmt.Errorf("greeting %v", greeting)
	}
	if _, err = client.Write([]byte{5, 2, 0, 1, 127, 0, 0, 1, 0, 0}); err != nil {
		return err
	}
	reply := make([]byte, 10)
	if _, err = io.ReadFull(client, reply); err != nil {
		return err
	}
	if reply[0] != 5 || reply[1] != want {
		return fmt.Errorf("reply %v, want status %d", reply, want)
	}
	client.Close()
	select {
	case err = <-done:
		if want == 7 && err != nil {
			return err
		}
		if want == 2 && err == nil {
			return fmt.Errorf("denied BIND returned nil")
		}
	case <-time.After(3 * time.Second):
		return fmt.Errorf("ServeConn did not return")
	}
	return nil
}

func main() {
	if err := observe(socks5.PermitAll(), 7); err != nil {
		panic(err)
	}
	fmt.Println("existing_bind_status=7 command_not_supported")
	if err := observe(socks5.PermitNone(), 2); err != nil {
		panic(err)
	}
	fmt.Println("denied_bind_status=2 rules_preserved")
}
