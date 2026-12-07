// SPDX-FileCopyrightText: 2022-2023 The go-mail Authors
//
// SPDX-License-Identifier: MIT

package mail

import (
	"bufio"
	"context"
	"net"
	"strings"
	"sync"
	"sync/atomic"
	"testing"
	"time"
)

// lineTrace records the actual SMTP commands and message bodies seen by the
// fixture server.
type lineTrace struct {
	mu       sync.Mutex
	commands []string
	bodies   []string
}

func (t *lineTrace) addCommand(line string) {
	t.mu.Lock()
	defer t.mu.Unlock()
	t.commands = append(t.commands, line)
}

func (t *lineTrace) addBody(body string) {
	t.mu.Lock()
	defer t.mu.Unlock()
	t.bodies = append(t.bodies, body)
}

func (t *lineTrace) commandsContaining(prefix string) []string {
	t.mu.Lock()
	defer t.mu.Unlock()
	var result []string
	for _, command := range t.commands {
		if strings.HasPrefix(command, prefix) {
			result = append(result, command)
		}
	}
	return result
}

func (t *lineTrace) bodyCount() int {
	t.mu.Lock()
	defer t.mu.Unlock()
	return len(t.bodies)
}

func (t *lineTrace) bodyAt(index int) string {
	t.mu.Lock()
	defer t.mu.Unlock()
	if index < 0 || index >= len(t.bodies) {
		return ""
	}
	return t.bodies[index]
}

// contextSMTPFixture is a small, scriptable SMTP server used by the
// SendContext tests. It records the real commands and bodies and can pause in
// specific phases of the transaction.
type contextSMTPFixture struct {
	conn  net.Conn
	trace *lineTrace

	// replies that override the defaults for the next reply
	rcptReply  chan string
	finalReply chan string

	// gates pause the fixture while the test wants to observe or cancel a
	// phase; nil gates do not block
	blockRcpt      chan struct{}
	blockDataReply chan struct{}
	blockBody      chan struct{}
	blockFinal     chan struct{}
	blockReset     chan struct{}

	// signals tell the test that a phase has been reached
	rcptSeen  chan struct{}
	dataSeen  chan struct{}
	bodySeen  chan struct{}
	finalSeen chan struct{}
	resetSeen chan struct{}
}

func signal(ch chan struct{}) {
	select {
	case ch <- struct{}{}:
	default:
	}
}

func waitGate(gate chan struct{}) {
	if gate != nil {
		<-gate
	}
}

func (f *contextSMTPFixture) run() {
	defer f.conn.Close()
	reader := bufio.NewReader(f.conn)
	write := func(s string) {
		_, _ = f.conn.Write([]byte(s + "\r\n"))
	}
	write("220 fixture ESMTP")

	for {
		line, err := reader.ReadString('\n')
		if err != nil {
			return
		}
		line = strings.TrimRight(line, "\r\n")
		switch {
		case strings.HasPrefix(line, "EHLO"):
			f.trace.addCommand(line)
			write("250-fixture")
			write("250 8BITMIME")
		case strings.HasPrefix(line, "MAIL"):
			f.trace.addCommand(line)
			write("250 ok")
		case strings.HasPrefix(line, "RCPT"):
			f.trace.addCommand(line)
			signal(f.rcptSeen)
			waitGate(f.blockRcpt)
			reply := "250 ok"
			select {
			case reply = <-f.rcptReply:
				if reply == "" {
					reply = "250 ok"
				}
			default:
			}
			write(reply)
		case strings.HasPrefix(line, "DATA"):
			f.trace.addCommand(line)
			signal(f.dataSeen)
			waitGate(f.blockDataReply)
			write("354 continue")
			signal(f.bodySeen)
			waitGate(f.blockBody)
			var body strings.Builder
			for {
				s, e := reader.ReadString('\n')
				if e != nil {
					return
				}
				if s == ".\r\n" {
					break
				}
				body.WriteString(s)
			}
			f.trace.addBody(body.String())
			signal(f.finalSeen)
			waitGate(f.blockFinal)
			reply := "250 accepted"
			select {
			case reply = <-f.finalReply:
				if reply == "" {
					reply = "250 accepted"
				}
			default:
			}
			write(reply)
		case strings.HasPrefix(line, "RSET"):
			f.trace.addCommand(line)
			signal(f.resetSeen)
			waitGate(f.blockReset)
			write("250 ok")
		case strings.HasPrefix(line, "QUIT"):
			f.trace.addCommand(line)
			write("221 bye")
			return
		case strings.HasPrefix(line, "NOOP"):
			f.trace.addCommand(line)
			write("250 ok")
		default:
			f.trace.addCommand(line)
			write("250 ok")
		}
	}
}

// writeFull writes exactly the given payload. net.Pipe does not split
// records, so the SMTP client observes a complete, unterminated line.
func (f *contextSMTPFixture) writeFull(payload string) {
	_, _ = f.conn.Write([]byte(payload))
}

func newContextSMTPFixture(t *testing.T) (net.Conn, *contextSMTPFixture, *lineTrace) {
	t.Helper()
	clientSide, serverSide := net.Pipe()
	trace := &lineTrace{}
	fixture := &contextSMTPFixture{
		conn:       serverSide,
		trace:      trace,
		rcptReply:  make(chan string, 16),
		finalReply: make(chan string, 16),
		rcptSeen:   make(chan struct{}, 16),
		dataSeen:   make(chan struct{}, 16),
		bodySeen:   make(chan struct{}, 16),
		finalSeen:  make(chan struct{}, 16),
		resetSeen:  make(chan struct{}, 16),
	}
	go fixture.run()
	t.Cleanup(func() { _ = serverSide.Close() })
	return clientSide, fixture, trace
}

// countingConn wraps a net.Conn and counts Close calls without preventing the
// underlying close.
type countingConn struct {
	net.Conn
	closes int32
}

func (c *countingConn) Close() error {
	atomic.AddInt32(&c.closes, 1)
	return c.Conn.Close()
}

func (c *countingConn) closeCount() int {
	return int(atomic.LoadInt32(&c.closes))
}

func newContextTestClient(t *testing.T, conn net.Conn) *Client {
	t.Helper()
	c, err := newContextTestClientRaw(t, conn)
	if err != nil {
		t.Fatal(err)
	}
	return c
}

func newContextTestClientRaw(t *testing.T, conn net.Conn) (*Client, error) {
	t.Helper()
	c, err := NewClient("example.test",
		WithTLSPolicy(NoTLS),
		WithoutNoop(),
		WithTimeout(5*time.Second),
		WithDialContextFunc(func(context.Context, string, string) (net.Conn, error) {
			return conn, nil
		}))
	if err != nil {
		return nil, err
	}
	return c, c.DialWithContext(context.Background())
}

func contextTestMessage(t *testing.T, subject, body string) *Msg {
	t.Helper()
	m := NewMsg()
	if err := m.From("sender@example.test"); err != nil {
		t.Fatal(err)
	}
	if err := m.To("person@example.test"); err != nil {
		t.Fatal(err)
	}
	m.Subject(subject)
	m.SetBodyString(TypeTextPlain, body)
	return m
}

func waitForSignal(t *testing.T, ch chan struct{}, what string) {
	t.Helper()
	select {
	case <-ch:
	case <-time.After(3 * time.Second):
		t.Fatalf("%s not reached in time", what)
	}
}
