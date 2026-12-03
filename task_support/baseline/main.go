package main

import (
	"errors"
	"fmt"
	"github.com/emersion/go-imap/v2"
	"github.com/emersion/go-imap/v2/imapclient"
	"github.com/emersion/go-imap/v2/imapserver"
	"github.com/emersion/go-imap/v2/imapserver/imapmemserver"
	"net"
	"os"
	"sync"
)

type pipeListener struct {
	conn      net.Conn
	once      sync.Once
	done      chan struct{}
	closeOnce sync.Once
}

func (p *pipeListener) Accept() (net.Conn, error) {
	var conn net.Conn
	p.once.Do(func() { conn = p.conn })
	if conn != nil {
		return conn, nil
	}
	<-p.done
	return nil, net.ErrClosed
}
func (p *pipeListener) Close() error   { p.closeOnce.Do(func() { close(p.done) }); return nil }
func (p *pipeListener) Addr() net.Addr { return pipeAddr("memory") }

type pipeAddr string

func (a pipeAddr) Network() string { return "pipe" }
func (a pipeAddr) String() string  { return string(a) }
func must(err error) {
	if err != nil {
		panic(err)
	}
}
func main() {
	user := imapmemserver.NewUser("demo", "local")
	must(user.Create("INBOX", nil))
	mem := imapmemserver.New()
	mem.AddUser(user)
	server := imapserver.New(&imapserver.Options{InsecureAuth: true, NewSession: func(*imapserver.Conn) (imapserver.Session, *imapserver.GreetingData, error) {
		return mem.NewSession(), nil, nil
	}})
	clientConn, serverConn := net.Pipe()
	ln := &pipeListener{conn: serverConn, done: make(chan struct{})}
	go func() { _ = server.Serve(ln) }()
	defer server.Close()
	c := imapclient.New(clientConn, nil)
	defer c.Close()
	must(c.WaitGreeting())
	must(c.Login("demo", "local").Wait())
	raw := "Message-ID: <root@example.test>\r\nSubject: Status\r\nDate: Tue, 01 Jan 2030 12:00:00 +0000\r\n\r\nhello\r\n"
	app := c.Append("INBOX", int64(len(raw)), nil)
	_, err := app.Write([]byte(raw))
	must(err)
	must(app.Close())
	data, err := app.Wait()
	must(err)
	if data == nil {
		panic("append missing")
	}
	_, err = c.Select("INBOX", nil).Wait()
	must(err)
	result, err := c.UIDSearch(&imap.SearchCriteria{}, nil).Wait()
	must(err)
	uids := result.AllUIDs()
	if len(uids) != 1 || uids[0] != data.UID {
		panic(fmt.Sprintf("unexpected search: %v", uids))
	}
	fmt.Println("MAIL_APPEND_SELECT_SEARCH_OK")
	_, err = c.Thread(&imapclient.ThreadOptions{Algorithm: imap.ThreadReferences, SearchCriteria: &imap.SearchCriteria{}}).Wait()
	var imapErr *imap.Error
	if !errors.As(err, &imapErr) || imapErr.Type != imap.StatusResponseTypeBad {
		fmt.Fprintln(os.Stderr, "expected unsupported THREAD BAD, got", err)
		os.Exit(1)
	}
	fmt.Println("SERVER_THREAD_GAP_CONFIRMED")
	must(c.Noop().Wait())
	fmt.Println("CONNECTION_CONTINUES_OK")
}
