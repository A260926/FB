package smux

import (
	"bytes"
	"fmt"
	"io"
	"net"
	"testing"
	"time"
)

func authorPair(t *testing.T, version int) (*Session, *Session) {
	t.Helper()
	a, b := net.Pipe()
	t.Cleanup(func() { a.Close(); b.Close() })
	// Deadlines are failure bounds, not scheduling assumptions.
	a.SetDeadline(time.Now().Add(10 * time.Second))
	b.SetDeadline(time.Now().Add(10 * time.Second))
	cfg := DefaultConfig()
	cfg.Version = version
	cfg.KeepAliveDisabled = true
	client, err := Client(a, cfg)
	if err != nil {
		t.Fatal(err)
	}
	other := *cfg
	server, err := Server(b, &other)
	if err != nil {
		t.Fatal(err)
	}
	t.Cleanup(func() { client.Close(); server.Close() })
	return client, server
}

func authorExchange(t *testing.T, client, server *Session, payload []byte) {
	t.Helper()
	done := make(chan error, 1)
	go func() {
		remote, err := server.AcceptStream()
		if err != nil {
			done <- err
			return
		}
		defer remote.Close()
		body, err := io.ReadAll(remote)
		if err != nil {
			done <- err
			return
		}
		if !bytes.Equal(body, payload) {
			done <- fmt.Errorf("request differs: %d/%d", len(body), len(payload))
			return
		}
		reply := append([]byte("reply:"), body...)
		if _, err = remote.Write(reply); err == nil {
			err = remote.CloseWrite()
		}
		done <- err
	}()
	local, err := client.OpenStream()
	if err != nil {
		t.Fatal(err)
	}
	defer local.Close()
	if _, err = local.Write(payload); err != nil {
		t.Fatal(err)
	}
	if err = local.CloseWrite(); err != nil {
		t.Fatal(err)
	}
	var reply bytes.Buffer
	if _, err = local.WriteTo(&reply); err != nil {
		t.Fatal(err)
	}
	if !bytes.Equal(reply.Bytes(), append([]byte("reply:"), payload...)) {
		t.Fatalf("reply differs: %d", reply.Len())
	}
	if err = <-done; err != nil {
		t.Fatal(err)
	}
}

func TestBaseline_V1Duplex(t *testing.T) {
	c, s := authorPair(t, 1)
	authorExchange(t, c, s, bytes.Repeat([]byte("request-v1-"), 1000))
	t.Log("BASELINE v1 duplex FIN OK")
}

func TestBaseline_V2Duplex(t *testing.T) {
	c, s := authorPair(t, 2)
	// Cross multiple advertised windows, preserving the response direction after FIN.
	authorExchange(t, c, s, bytes.Repeat([]byte("request-v2-"), 30000))
	t.Log("BASELINE v2 duplex FIN OK")
}

func TestBaseline_SiblingAfterClose(t *testing.T) {
	c, s := authorPair(t, 2)
	first, err := c.OpenStream()
	if err != nil {
		t.Fatal(err)
	}
	peer, err := s.AcceptStream()
	if err != nil {
		t.Fatal(err)
	}
	if err = first.Close(); err != nil {
		t.Fatal(err)
	}
	if _, err = io.ReadAll(peer); err != nil {
		t.Fatal(err)
	}
	peer.Close()
	if c.IsClosed() || s.IsClosed() {
		t.Fatal("session closed with stream")
	}
	authorExchange(t, c, s, []byte("sibling-still-live"))
	t.Log("BASELINE sibling after close OK")
}

func TestBaseline_Config(t *testing.T) {
	cfg := DefaultConfig()
	if cfg.Version != 1 {
		t.Fatal("default version changed")
	}
	cfg.Version = 99
	if VerifyConfig(cfg) == nil {
		t.Fatal("unknown version accepted")
	}
	cfg.Version = 2
	cfg.MaxStreamBuffer = cfg.MaxReceiveBuffer + 1
	if VerifyConfig(cfg) == nil {
		t.Fatal("per-stream limit above total accepted")
	}
	cfg.MaxStreamBuffer = 0
	if VerifyConfig(cfg) == nil {
		t.Fatal("zero stream limit accepted")
	}
	t.Log("BASELINE static limits validation OK")
}
