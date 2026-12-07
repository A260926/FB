// Package pgfixture is a deliberately small PostgreSQL wire peer for offline tests.
// It is not a SQL engine: callers provide query behavior, including transaction semantics.
package pgfixture

import (
	"encoding/binary"
	"fmt"
	"io"
	"net"
	"strings"
	"sync"
	"sync/atomic"
)

type Column struct {
	Name string
	OID  uint32
}
type Reply struct {
	Columns                 []Column
	Rows                    [][]string
	Tag                     string
	State                   byte
	ErrorCode, ErrorMessage string
}
type Conn struct{ ID int32 }
type Query struct {
	ConnID int32
	SQL    string
}
type Server struct {
	listener       net.Listener
	Handler        func(*Conn, string) Reply
	CancelRequests chan int32
	mu             sync.Mutex
	peers          map[net.Conn]struct{}
	queries        []Query
	next           atomic.Int32
	wg             sync.WaitGroup
}

func Start(handler func(*Conn, string) Reply) (*Server, error) {
	l, e := net.Listen("tcp", "127.0.0.1:0")
	if e != nil {
		return nil, e
	}
	s := &Server{listener: l, Handler: handler, CancelRequests: make(chan int32, 32), peers: map[net.Conn]struct{}{}}
	s.wg.Add(1)
	go func() {
		defer s.wg.Done()
		for {
			c, e := l.Accept()
			if e != nil {
				return
			}
			s.mu.Lock()
			s.peers[c] = struct{}{}
			s.mu.Unlock()
			s.wg.Add(1)
			go s.serve(c)
		}
	}()
	return s, nil
}
func (s *Server) URL() string {
	return "postgres://fixture@" + s.listener.Addr().String() + "/fixture?sslmode=disable"
}
func (s *Server) Queries() []Query {
	s.mu.Lock()
	defer s.mu.Unlock()
	return append([]Query(nil), s.queries...)
}
func (s *Server) Close() {
	s.listener.Close()
	s.mu.Lock()
	for c := range s.peers {
		c.Close()
	}
	s.mu.Unlock()
	s.wg.Wait()
}
func i32(n uint32) []byte { b := make([]byte, 4); binary.BigEndian.PutUint32(b, n); return b }
func put(c net.Conn, t byte, p []byte) error {
	b := append([]byte{t}, i32(uint32(len(p)+4))...)
	b = append(b, p...)
	_, e := c.Write(b)
	return e
}
func cstr(s string) []byte { return append([]byte(s), 0) }
func read(c net.Conn, n int) ([]byte, error) {
	b := make([]byte, n)
	_, e := io.ReadFull(c, b)
	return b, e
}
func packet(c net.Conn) ([]byte, error) {
	h, e := read(c, 4)
	if e != nil {
		return nil, e
	}
	n := int(binary.BigEndian.Uint32(h))
	if n < 4 || n > 1<<20 {
		return nil, fmt.Errorf("invalid wire length %d", n)
	}
	return read(c, n-4)
}
func (s *Server) serve(c net.Conn) {
	defer s.wg.Done()
	defer c.Close()
	defer func() { s.mu.Lock(); delete(s.peers, c); s.mu.Unlock() }()
	p, e := packet(c)
	if e != nil || len(p) < 4 {
		return
	}
	code := binary.BigEndian.Uint32(p)
	if code == 80877102 {
		if len(p) >= 12 {
			select {
			case s.CancelRequests <- int32(binary.BigEndian.Uint32(p[4:8])):
			default:
			}
		}
		return
	}
	if code != 196608 {
		return
	}
	conn := &Conn{ID: s.next.Add(1)}
	put(c, 'R', i32(0))
	put(c, 'S', append(cstr("server_version"), cstr("15.0")...))
	put(c, 'S', append(cstr("client_encoding"), cstr("UTF8")...))
	put(c, 'S', append(cstr("standard_conforming_strings"), cstr("on")...))
	put(c, 'K', append(i32(uint32(conn.ID)), i32(4242)...))
	put(c, 'Z', []byte{'I'})
	for {
		t, e := read(c, 1)
		if e != nil {
			return
		}
		p, e := packet(c)
		if e != nil {
			return
		}
		if t[0] == 'X' {
			return
		}
		if t[0] != 'Q' {
			return
		}
		sql := strings.TrimSuffix(string(p), "\x00")
		s.mu.Lock()
		s.queries = append(s.queries, Query{conn.ID, sql})
		s.mu.Unlock()
		r := s.Handler(conn, sql)
		if r.State == 0 {
			r.State = 'I'
		}
		if r.ErrorCode != "" {
			err := append([]byte{'S'}, cstr("ERROR")...)
			err = append(err, 'C')
			err = append(err, cstr(r.ErrorCode)...)
			err = append(err, 'M')
			err = append(err, cstr(r.ErrorMessage)...)
			err = append(err, 0)
			put(c, 'E', err)
			put(c, 'Z', []byte{r.State})
			continue
		}
		if len(r.Columns) > 0 {
			desc := []byte{byte(len(r.Columns) >> 8), byte(len(r.Columns))}
			for _, col := range r.Columns {
				desc = append(desc, cstr(col.Name)...)
				desc = append(desc, 0, 0, 0, 0, 0, 0)
				desc = append(desc, i32(col.OID)...)
				desc = append(desc, 255, 255, 255, 255, 255, 255, 0, 0)
			}
			if put(c, 'T', desc) != nil {
				return
			}
		}
		for _, row := range r.Rows {
			data := []byte{byte(len(row) >> 8), byte(len(row))}
			for _, v := range row {
				data = append(data, i32(uint32(len(v)))...)
				data = append(data, []byte(v)...)
			}
			if put(c, 'D', data) != nil {
				return
			}
		}
		if r.Tag == "" {
			r.Tag = "SELECT 1"
		}
		if put(c, 'C', cstr(r.Tag)) != nil {
			return
		}
		if put(c, 'Z', []byte{r.State}) != nil {
			return
		}
	}
}
