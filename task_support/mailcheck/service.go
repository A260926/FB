// Package mailcheck runs a real plaintext loopback IMAP service with synthetic mail.
package mailcheck

import (
	"bufio"
	"bytes"
	"fmt"
	"io"
	"log"
	"net"
	"os"
	"strings"
	"time"

	"github.com/emersion/go-imap/v2"
	"github.com/emersion/go-imap/v2/app"
	"github.com/emersion/go-imap/v2/imapclient"
	"github.com/emersion/go-imap/v2/imapserver"
	"github.com/emersion/go-imap/v2/imapserver/imapmemserver"
)

type Service struct {
	User   *imapmemserver.User
	Server *imapserver.Server
	Addr   string
	done   chan error
}

func Must(err error) {
	if err != nil {
		panic(err)
	}
}
func Check(ok bool, format string, args ...any) {
	if !ok {
		panic(fmt.Sprintf(format, args...))
	}
}

// Start creates only a loopback listener; no account or external mail service is used.
func Start(multi bool, wrap func(imapserver.Session) imapserver.Session) *Service {
	u := imapmemserver.NewUser("fixture-user", "fixture-only")
	Must(u.Create("INBOX", nil))
	b := imapmemserver.New()
	b.AddUser(u)
	caps := imap.CapSet{imap.CapIMAP4rev1: {}, imap.CapUIDPlus: {}, imap.CapLiteralPlus: {}}
	if multi {
		caps[imap.CapMultiAppend] = struct{}{}
	}
	s := imapserver.New(&imapserver.Options{
		Caps: caps, InsecureAuth: true, Logger: log.New(io.Discard, "", 0),
		NewSession: func(*imapserver.Conn) (imapserver.Session, *imapserver.GreetingData, error) {
			x := b.NewSession()
			if wrap != nil {
				x = wrap(x)
			}
			return x, nil, nil
		},
	})
	ln, err := net.Listen("tcp", "127.0.0.1:0")
	Must(err)
	r := &Service{User: u, Server: s, Addr: ln.Addr().String(), done: make(chan error, 1)}
	go func() { r.done <- s.Serve(ln) }()
	return r
}
func (s *Service) Close() { Must(s.Server.Close()); Must(<-s.done) }
func (s *Service) Status() (uint32, imap.UID) {
	d, err := s.User.Status("INBOX", &imap.StatusOptions{NumMessages: true, UIDNext: true})
	Must(err)
	return *d.NumMessages, d.UIDNext
}
func (s *Service) Expect(n uint32, next imap.UID) {
	a, b := s.Status()
	Check(a == n && b == next, "mailbox got count=%d next=%d, want %d/%d", a, b, n, next)
}

type Wire struct {
	net.Conn
	r *bufio.Reader
}

func (s *Service) Wire() *Wire {
	c, err := net.Dial("tcp", s.Addr)
	Must(err)
	Must(c.SetDeadline(time.Now().Add(8 * time.Second)))
	w := &Wire{c, bufio.NewReader(c)}
	Check(strings.HasPrefix(w.Line(), "* OK"), "greeting")
	w.Send("L LOGIN fixture-user fixture-only\r\n")
	w.OK("L")
	return w
}
func (w *Wire) Send(s string) { _, err := io.WriteString(w.Conn, s); Must(err) }
func (w *Wire) Line() string  { s, err := w.r.ReadString('\n'); Must(err); return s }
func (w *Wire) Continue() {
	l := w.Line()
	Check(strings.HasPrefix(l, "+ "), "wanted continuation, got %q", l)
}
func (w *Wire) Reply(tag string) string {
	var b strings.Builder
	for {
		l := w.Line()
		b.WriteString(l)
		if strings.HasPrefix(l, tag+" ") {
			return b.String()
		}
	}
}
func (w *Wire) OK(tag string) string {
	r := w.Reply(tag)
	Check(strings.Contains(r, tag+" OK "), "expected OK: %s", r)
	return r
}
func (w *Wire) NO(tag string) string {
	r := w.Reply(tag)
	Check(strings.Contains(r, tag+" NO "), "expected NO: %s", r)
	return r
}
func (w *Wire) Noop(tag string) string { w.Send(tag + " NOOP\r\n"); return w.OK(tag) }

func Fixtures() []app.Message {
	var out []app.Message
	for i, name := range []string{"first", "second", "third"} {
		b, err := os.ReadFile("fixtures/" + name + ".eml")
		Must(err)
		out = append(out, app.Message{Body: b, Time: time.Date(2024, 2, 3+i, 9, 0, 0, 0, time.UTC)})
	}
	out[0].Flags = []imap.Flag{imap.FlagSeen}
	out[1].Flags = []imap.Flag{imap.FlagFlagged}
	return out
}
func (s *Service) ReadAll() []*imapclient.FetchMessageBuffer {
	conn, err := net.Dial("tcp", s.Addr)
	Must(err)
	Must(conn.SetDeadline(time.Now().Add(8 * time.Second)))
	c := imapclient.New(conn, nil)
	defer c.Close()
	Must(c.Login("fixture-user", "fixture-only").Wait())
	_, err = c.Select("INBOX", nil).Wait()
	Must(err)
	part := &imap.FetchItemBodySection{Peek: true}
	// Fetch the whole mailbox with the dynamic range 1:*. SeqSetNum(1, 0)
	// would encode the two singleton numbers "1,*" instead, which does not
	// match the messages in between.
	var seqSet imap.SeqSet
	seqSet.AddRange(1, 0)
	data, err := c.Fetch(seqSet, &imap.FetchOptions{UID: true, Flags: true, InternalDate: true, BodySection: []*imap.FetchItemBodySection{part}}).Collect()
	Must(err)
	return data
}
func CheckMessages(got []*imapclient.FetchMessageBuffer, want []app.Message) {
	Check(len(got) == len(want), "message count %d != %d", len(got), len(want))
	for i, m := range want {
		g := got[i]
		Check(g.UID == imap.UID(i+1), "UID order %v", g.UID)
		Check(bytes.Equal(g.FindBodySection(&imap.FetchItemBodySection{Peek: true}), m.Body), "message %d body differs", i)
		Check(g.InternalDate.Equal(m.Time), "message %d date %v != %v", i, g.InternalDate, m.Time)
		Check(len(g.Flags) == len(m.Flags), "message %d flags %v", i, g.Flags)
		for _, f := range m.Flags {
			found := false
			for _, g := range g.Flags {
				found = found || g == f
			}
			Check(found, "missing flag %s", f)
		}
	}
}

func Literal(m app.Message, nonSync bool) string {
	var flags string
	if len(m.Flags) > 0 {
		a := []string{}
		for _, f := range m.Flags {
			a = append(a, string(f))
		}
		flags = "(" + strings.Join(a, " ") + ") "
	}
	plus := ""
	if nonSync {
		plus = "+"
	}
	return fmt.Sprintf("%s\"%s\" {%d%s}\r\n", flags, m.Time.Format("02-Jan-2006 15:04:05 -0700"), len(m.Body), plus)
}
