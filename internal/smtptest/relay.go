// Package smtptest provides a scripted loopback relay for application checks.
package smtptest

import (
	"bufio"
	"fmt"
	"net"
	"net/textproto"
	"strings"
	"sync"
	"time"
)

type Plan struct {
	Rcpt          map[string]int
	Final         int
	DropAfterBody bool
	BodyRead      chan struct{}
	Continue      <-chan struct{}
}
type Record struct {
	Recipients []string
	Body       string
	Accepted   []string
}
type Relay struct {
	ln      net.Listener
	plans   []Plan
	mu      sync.Mutex
	next    int
	records []Record
	conns   map[net.Conn]bool
	wg      sync.WaitGroup
}

func Start(plans ...Plan) (*Relay, error) {
	ln, err := net.Listen("tcp", "127.0.0.1:0")
	if err != nil {
		return nil, err
	}
	r := &Relay{ln: ln, plans: plans, conns: map[net.Conn]bool{}}
	r.wg.Add(1)
	go func() {
		defer r.wg.Done()
		for {
			c, e := ln.Accept()
			if e != nil {
				return
			}
			r.mu.Lock()
			i := r.next
			r.next++
			r.conns[c] = true
			r.mu.Unlock()
			r.wg.Add(1)
			go r.handle(c, i)
		}
	}()
	return r, nil
}
func (r *Relay) Addr() string { return r.ln.Addr().String() }
func (r *Relay) Records() []Record {
	r.mu.Lock()
	defer r.mu.Unlock()
	out := make([]Record, len(r.records))
	for i, v := range r.records {
		out[i] = Record{append([]string(nil), v.Recipients...), v.Body, append([]string(nil), v.Accepted...)}
	}
	return out
}
func (r *Relay) Close() {
	r.ln.Close()
	r.mu.Lock()
	for c := range r.conns {
		c.Close()
	}
	r.mu.Unlock()
	r.wg.Wait()
}
func (r *Relay) handle(c net.Conn, i int) {
	defer r.wg.Done()
	defer c.Close()
	defer func() { r.mu.Lock(); delete(r.conns, c); r.mu.Unlock() }()
	c.SetDeadline(time.Now().Add(12 * time.Second))
	p := Plan{Final: 250}
	if i < len(r.plans) {
		p = r.plans[i]
	}
	if p.Final == 0 {
		p.Final = 250
	}
	reader := textproto.NewReader(bufio.NewReader(c))
	writer := bufio.NewWriter(c)
	reply := func(code int, msg string) bool {
		_, e := fmt.Fprintf(writer, "%d %s\r\n", code, msg)
		if e != nil {
			return false
		}
		return writer.Flush() == nil
	}
	if !reply(220, "local relay") {
		return
	}
	rec := Record{}
	for {
		line, err := reader.ReadLine()
		if err != nil {
			return
		}
		switch {
		case strings.HasPrefix(line, "EHLO "), strings.HasPrefix(line, "HELO "):
			if !reply(250, "local relay") {
				return
			}
		case strings.HasPrefix(line, "MAIL FROM:"):
			rec = Record{}
			if !reply(250, "sender ok") {
				return
			}
		case strings.HasPrefix(line, "RCPT TO:<"):
			addr := strings.TrimSuffix(strings.TrimPrefix(line, "RCPT TO:<"), ">")
			rec.Recipients = append(rec.Recipients, addr)
			code := 250
			if v, ok := p.Rcpt[addr]; ok {
				code = v
			}
			if code == 250 {
				rec.Accepted = append(rec.Accepted, addr)
			}
			if !reply(code, "recipient result") {
				return
			}
		case line == "DATA":
			if !reply(354, "send content") {
				return
			}
			b, e := reader.ReadDotBytes()
			if e != nil {
				return
			}
			rec.Body = string(b)
			r.mu.Lock()
			r.records = append(r.records, rec)
			r.mu.Unlock()
			if p.BodyRead != nil {
				close(p.BodyRead)
			}
			if p.Continue != nil {
				select {
				case <-p.Continue:
				case <-time.After(10 * time.Second):
					return
				}
			}
			if p.DropAfterBody {
				return
			}
			if !reply(p.Final, "content result") {
				return
			}
		case line == "RSET":
			rec = Record{}
			if !reply(250, "reset") {
				return
			}
		case line == "QUIT":
			reply(221, "bye")
			return
		default:
			reply(500, "unsupported")
		}
	}
}
