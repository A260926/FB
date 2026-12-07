package cmux

import (
	"io"
	"net"
	"testing"
	"time"
)

func TestBaselineReplayAndWriter(t *testing.T) {
	root, err := net.Listen("tcp", "127.0.0.1:0")
	if err != nil {
		t.Fatal(err)
	}
	m := New(root)
	first := make(chan string, 1)
	m.Match(func(r io.Reader) bool {
		b := make([]byte, 6)
		_, err := io.ReadFull(r, b)
		if err != nil {
			return false
		}
		first <- string(b)
		return false
	})
	route := m.MatchWithWriters(func(w io.Writer, r io.Reader) bool {
		b := make([]byte, 2)
		if _, err := io.ReadFull(r, b); err != nil {
			return false
		}
		if _, err := w.Write([]byte("ACK")); err != nil {
			return false
		}
		return string(b) == "PR"
	})
	finished := make(chan error, 1)
	go func() { finished <- m.Serve() }()
	defer func() {
		root.Close()
		m.Close()
		select {
		case <-finished:
		case <-time.After(5 * time.Second):
			t.Error("Serve did not stop")
		}
	}()
	client, err := net.Dial("tcp", root.Addr().String())
	if err != nil {
		t.Fatal(err)
	}
	defer client.Close()
	client.SetDeadline(time.Now().Add(5 * time.Second))
	if _, err = client.Write([]byte("PREFIXtail")); err != nil {
		t.Fatal(err)
	}
	ack := make([]byte, 3)
	if _, err = io.ReadFull(client, ack); err != nil || string(ack) != "ACK" {
		t.Fatalf("ack=%q err=%v", ack, err)
	}
	app, err := route.Accept()
	if err != nil {
		t.Fatal(err)
	}
	defer app.Close()
	app.SetDeadline(time.Now().Add(5 * time.Second))
	all := make([]byte, 10)
	if _, err = io.ReadFull(app, all); err != nil || string(all) != "PREFIXtail" {
		t.Fatalf("replay=%q err=%v", all, err)
	}
	if got := <-first; got != "PREFIX" {
		t.Fatalf("first=%q", got)
	}
	t.Log("two matchers share saved prefix; MatchWriter response precedes application handoff; full stream replays exactly")
}

func TestBaselinePendingQueue(t *testing.T) {
	root := newChanListener()
	m := New(root)
	matched := make(chan struct{}, 3)
	route := m.Match(func(r io.Reader) bool { matched <- struct{}{}; return true })
	finished := make(chan error, 1)
	go func() { finished <- m.Serve() }()
	peers := make([]net.Conn, 0, 3)
	defer func() {
		for _, p := range peers {
			p.Close()
		}
		close(root.connCh)
		m.Close()
		select {
		case <-finished:
		case <-time.After(5 * time.Second):
			t.Error("Serve did not stop")
		}
	}()
	for i := 0; i < 3; i++ {
		a, b := net.Pipe()
		peers = append(peers, b)
		root.connCh <- a
		select {
		case <-matched:
		case <-time.After(5 * time.Second):
			t.Fatal("matcher watchdog")
		}
	}
	// Calling Accept verifies actual ownership transfer; no capacity feature is added here.
	for i := 0; i < 3; i++ {
		c, err := route.Accept()
		if err != nil {
			t.Fatal(err)
		}
		c.Close()
	}
	t.Log("original mux admits three connections before the child application accepts them")
}
