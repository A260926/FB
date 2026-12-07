package mail

import (
	"bufio"
	"context"
	"fmt"
	"io"
	"net"
	"reflect"
	"strings"
	"sync"
	"testing"
	"time"
)

type baselineTrace struct {
	mu       sync.Mutex
	commands []string
	bodies   []string
}

func (x *baselineTrace) add(s string) {
	x.mu.Lock()
	defer x.mu.Unlock()
	x.commands = append(x.commands, s)
}
func baselineSMTP(conn net.Conn, trace *baselineTrace, reject bool) {
	defer conn.Close()
	rd := bufio.NewReader(conn)
	fmt.Fprint(conn, "220 fixture ESMTP\r\n")
	for {
		line, err := rd.ReadString('\n')
		if err != nil {
			return
		}
		line = strings.TrimSpace(line)
		trace.add(line)
		switch {
		case strings.HasPrefix(line, "EHLO"):
			fmt.Fprint(conn, "250-fixture\r\n250 8BITMIME\r\n")
		case strings.HasPrefix(line, "DATA"):
			fmt.Fprint(conn, "354 continue\r\n")
			var body strings.Builder
			for {
				s, e := rd.ReadString('\n')
				if e != nil {
					return
				}
				if s == ".\r\n" {
					break
				}
				body.WriteString(s)
			}
			trace.mu.Lock()
			trace.bodies = append(trace.bodies, body.String())
			trace.mu.Unlock()
			if reject {
				fmt.Fprint(conn, "554 final refused\r\n")
			} else {
				fmt.Fprint(conn, "250 accepted\r\n")
			}
		case strings.HasPrefix(line, "QUIT"):
			fmt.Fprint(conn, "221 bye\r\n")
			return
		default:
			fmt.Fprint(conn, "250 ok\r\n")
		}
	}
}
func baselineClient(t *testing.T, reject bool) (*Client, *baselineTrace) {
	t.Helper()
	a, b := net.Pipe()
	x := &baselineTrace{}
	go baselineSMTP(b, x, reject)
	c, e := NewClient("example.test", WithTLSPolicy(NoTLS), WithoutNoop(), WithTimeout(3*time.Second), WithDialContextFunc(func(context.Context, string, string) (net.Conn, error) { return a, nil }))
	if e != nil {
		t.Fatal(e)
	}
	t.Cleanup(func() { a.Close() })
	if e = c.DialWithContext(context.Background()); e != nil {
		t.Fatal(e)
	}
	return c, x
}
func baselineMessage(t *testing.T) *Msg {
	t.Helper()
	m := NewMsg()
	if e := m.From("sender@example.test"); e != nil {
		t.Fatal(e)
	}
	if e := m.To("person@example.test"); e != nil {
		t.Fatal(e)
	}
	m.Subject("baseline")
	m.SetBodyString(TypeTextPlain, "hello from baseline")
	return m
}
func TestBaseline(t *testing.T) {
	c, x := baselineClient(t, false)
	m := baselineMessage(t)
	if e := c.Send(m); e != nil {
		t.Fatal(e)
	}
	if !m.IsDelivered() {
		t.Fatal("server accepted message not recorded")
	}
	x.mu.Lock()
	count := len(x.bodies)
	body := strings.Join(x.bodies, "")
	x.mu.Unlock()
	if count != 1 || !strings.Contains(body, "hello from baseline") {
		t.Fatalf("MIME count=%d body=%q", count, body)
	}
	if e := c.Close(); e != nil {
		t.Fatal(e)
	}
	_, exists := reflect.TypeOf(c).MethodByName("SendContext")
	t.Logf("BASELINE smtp_handshake=ok mime_data=ok final_accept=ok quit=ok send_context_api=%v", exists)
}
func TestFinalReplyObservation(t *testing.T) {
	c, _ := baselineClient(t, true)
	m := baselineMessage(t)
	err := c.Send(m)
	if err == nil {
		t.Fatal("SMTP 554 must fail")
	}
	// An observation of the starting implementation, not a required future outcome.
	t.Logf("OBSERVED final554_error=true delivered_flag=%v", m.IsDelivered())
	if err = c.Close(); err != nil && err != io.EOF {
		t.Fatal(err)
	}
}
