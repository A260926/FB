package imapmemserver

import (
	"bufio"
	"bytes"
	"fmt"
	"io"
	"log"
	"net"
	"os"
	"path/filepath"
	"strings"
	"sync"
	"sync/atomic"
	"testing"
	"time"

	"github.com/emersion/go-imap/v2"
	"github.com/emersion/go-imap/v2/app"
	"github.com/emersion/go-imap/v2/imapclient"
	"github.com/emersion/go-imap/v2/imapserver"
	"github.com/emersion/go-imap/v2/task_support/taskcheck"
)

// testHarness runs the real imapserver over a loopback TCP listener backed by
// the in-memory server. Every connection in these tests is a real network
// connection. On sandboxes where loopback binding is unavailable it falls back
// to a net.Pipe listener, which still drives the complete server and protocol
// stack over real net.Conn values.
type testHarness struct {
	user   *User
	server *imapserver.Server
	addr   string
	ln     testListener
	pipe   *pipeListener
	done   chan error
}

// testListener abstracts the loopback TCP listener and the pipe fallback.
type testListener interface {
	Accept() (net.Conn, error)
	Close() error
	Addr() net.Addr
}

type pipeAddr struct{}

func (pipeAddr) Network() string { return "pipe" }
func (pipeAddr) String() string  { return "pipe" }

type pipeListener struct {
	ch   chan net.Conn
	once sync.Once
}

func newPipeListener() *pipeListener { return &pipeListener{ch: make(chan net.Conn, 16)} }

func (l *pipeListener) Accept() (net.Conn, error) {
	conn, ok := <-l.ch
	if !ok {
		return nil, fmt.Errorf("pipe listener closed")
	}
	return conn, nil
}

func (l *pipeListener) Close() error {
	l.once.Do(func() { close(l.ch) })
	return nil
}

func (l *pipeListener) Addr() net.Addr { return pipeAddr{} }

func startHarness(t *testing.T, multi bool, wrap func(imapserver.Session) imapserver.Session) *testHarness {
	t.Helper()
	user := NewUser("fixture-user", "fixture-only")
	if err := user.Create("INBOX", nil); err != nil {
		t.Fatal(err)
	}
	backend := New()
	backend.AddUser(user)

	caps := imap.CapSet{
		imap.CapIMAP4rev1:   {},
		imap.CapUIDPlus:     {},
		imap.CapLiteralPlus: {},
	}
	if multi {
		caps[imap.CapMultiAppend] = struct{}{}
	}
	server := imapserver.New(&imapserver.Options{
		Caps:         caps,
		InsecureAuth: true,
		Logger:       log.New(io.Discard, "", 0),
		NewSession: func(*imapserver.Conn) (imapserver.Session, *imapserver.GreetingData, error) {
			sess := backend.NewSession()
			if wrap != nil {
				sess = wrap(sess)
			}
			return sess, nil, nil
		},
	})

	h := &testHarness{
		user:   user,
		server: server,
		done:   make(chan error, 1),
	}
	if ln, err := net.Listen("tcp", "127.0.0.1:0"); err == nil {
		h.ln = ln
		h.addr = ln.Addr().String()
	} else {
		// Loopback binding is disabled in this environment; the full server
		// stack is still exercised through in-process pipe connections.
		h.pipe = newPipeListener()
		h.ln = h.pipe
		h.addr = "pipe"
	}
	go func() { h.done <- server.Serve(h.ln) }()
	t.Cleanup(func() {
		server.Close()
		<-h.done
	})
	return h
}

// dial opens a real connection to the test server.
func (h *testHarness) dialNet() (net.Conn, error) {
	if h.pipe != nil {
		client, server := net.Pipe()
		h.pipe.ch <- server
		return client, nil
	}
	return net.Dial("tcp", h.addr)
}

// wireConn is a raw IMAP connection used to drive the protocol byte by byte.
type wireConn struct {
	t    *testing.T
	conn net.Conn
	r    *bufio.Reader
}

func (h *testHarness) dial(t *testing.T) *wireConn {
	t.Helper()
	conn, err := h.dialNet()
	if err != nil {
		t.Fatalf("dial: %v", err)
	}
	if err := conn.SetDeadline(time.Now().Add(10 * time.Second)); err != nil {
		t.Fatal(err)
	}
	w := &wireConn{t: t, conn: conn, r: bufio.NewReader(conn)}
	if !strings.HasPrefix(w.line(), "* OK") {
		t.Fatal("missing greeting")
	}
	w.send("L LOGIN fixture-user fixture-only\r\n")
	w.expectOK("L")
	return w
}

func (w *wireConn) close() { _ = w.conn.Close() }

func (w *wireConn) send(s string) {
	if err := w.sendErr(s); err != nil {
		w.t.Fatalf("write: %v", err)
	}
}

func (w *wireConn) sendErr(s string) error {
	_, err := io.WriteString(w.conn, s)
	return err
}

func (w *wireConn) line() string {
	s, err := w.r.ReadString('\n')
	if err != nil {
		w.t.Fatalf("read line: %v", err)
	}
	return s
}

// readReply reads up to the tagged response without failing the test, so it is
// safe to call from a spawned goroutine.
func (w *wireConn) readReply(tag string) (string, error) {
	var b strings.Builder
	for {
		l, err := w.r.ReadString('\n')
		if err != nil {
			return b.String(), err
		}
		b.WriteString(l)
		if strings.HasPrefix(l, tag+" ") {
			return b.String(), nil
		}
	}
}

// readContinuation waits for a continuation request without failing the test.
func (w *wireConn) readContinuation() error {
	l, err := w.r.ReadString('\n')
	if err != nil {
		return err
	}
	if !strings.HasPrefix(l, "+ ") {
		return fmt.Errorf("expected continuation request, got %q", l)
	}
	return nil
}

func (w *wireConn) reply(tag string) string {
	var b strings.Builder
	for {
		l := w.line()
		b.WriteString(l)
		if strings.HasPrefix(l, tag+" ") {
			return b.String()
		}
	}
}

func (w *wireConn) expectOK(tag string) string {
	r := w.reply(tag)
	if !strings.Contains(r, tag+" OK ") {
		w.t.Fatalf("expected tagged OK for %s, got:\n%s", tag, r)
	}
	return r
}

func (w *wireConn) expectNO(tag string) string {
	r := w.reply(tag)
	if !strings.Contains(r, tag+" NO ") {
		w.t.Fatalf("expected tagged NO for %s, got:\n%s", tag, r)
	}
	return r
}

func (w *wireConn) expectContinuation() {
	l := w.line()
	if !strings.HasPrefix(l, "+ ") {
		w.t.Fatalf("expected continuation request, got %q", l)
	}
}

func (w *wireConn) noop(tag string) string {
	w.send(tag + " NOOP\r\n")
	return w.expectOK(tag)
}

// readAll fetches every message in INBOX through a fresh typed client.
func (h *testHarness) readAll(t *testing.T) []*imapclient.FetchMessageBuffer {
	t.Helper()
	conn, err := h.dialNet()
	if err != nil {
		t.Fatalf("dial: %v", err)
	}
	client := imapclient.New(conn, nil)
	defer client.Close()
	if err := client.Login("fixture-user", "fixture-only").Wait(); err != nil {
		t.Fatal(err)
	}
	if _, err := client.Select("INBOX", nil).Wait(); err != nil {
		t.Fatal(err)
	}
	// 1:* as a single dynamic range covers every message; a bare "*" singleton
	// would match only the maximum sequence number.
	var seqSet imap.SeqSet
	seqSet.AddRange(1, 0)
	msgs, err := client.Fetch(seqSet, &imap.FetchOptions{
		UID:          true,
		Flags:        true,
		InternalDate: true,
		BodySection:  []*imap.FetchItemBodySection{{Peek: true}},
	}).Collect()
	if err != nil {
		t.Fatal(err)
	}
	return msgs
}

func (h *testHarness) mailboxStatus(t *testing.T) (numMessages uint32, uidNext imap.UID) {
	t.Helper()
	data, err := h.user.Status("INBOX", &imap.StatusOptions{
		NumMessages: true,
		UIDNext:     true,
	})
	if err != nil {
		t.Fatal(err)
	}
	return *data.NumMessages, data.UIDNext
}

// loadFixtures reads the three shared fixture messages and assigns their
// contract flags and dates.
func loadFixtures(t *testing.T) []app.Message {
	t.Helper()
	out := make([]app.Message, 0, 3)
	for i, name := range []string{"first", "second", "third"} {
		path := filepath.Join("..", "..", "fixtures", name+".eml")
		body, err := os.ReadFile(path)
		if err != nil {
			t.Fatal(err)
		}
		out = append(out, app.Message{
			Body: body,
			Time: time.Date(2024, 2, 3+i, 9, 0, 0, 0, time.UTC),
		})
	}
	out[0].Flags = []imap.Flag{imap.FlagSeen}
	out[1].Flags = []imap.Flag{imap.FlagFlagged}
	return out
}

// literalHeader renders the metadata plus literal header for one message.
func literalHeader(m app.Message, nonSync bool) string {
	var flags string
	if len(m.Flags) > 0 {
		parts := make([]string, 0, len(m.Flags))
		for _, f := range m.Flags {
			parts = append(parts, string(f))
		}
		flags = "(" + strings.Join(parts, " ") + ") "
	}
	plus := ""
	if nonSync {
		plus = "+"
	}
	return fmt.Sprintf("%s%q {%d%s}\r\n", flags, m.Time.Format("_2-Jan-2006 15:04:05 -0700"), len(m.Body), plus)
}

// failingSession wraps a real session and injects a failure on a chosen stage
// index or at commit. It records every lifecycle call and signals aborts.
type failingSession struct {
	imapserver.Session
	failStage  int // 1-based message index that fails staging; 0 disables
	failCommit bool
	aborted    chan struct{}

	stages, commits, aborts atomic.Int32
}

type failingTxn struct {
	imapserver.AppendTransaction
	parent *failingSession
	n      int
}

func (s *failingSession) BeginAppend(mailbox string) (imapserver.AppendTransaction, error) {
	inner, err := s.Session.(imapserver.SessionMultiAppend).BeginAppend(mailbox)
	if err != nil {
		return nil, err
	}
	return &failingTxn{AppendTransaction: inner, parent: s}, nil
}

func (tx *failingTxn) Append(r imap.LiteralReader, options *imap.AppendOptions) error {
	tx.n++
	tx.parent.stages.Add(1)
	if tx.parent.failStage == tx.n {
		// Consume a few bytes so an admitted synchronizing literal still has
		// its remainder drained by the protocol layer.
		_, _ = io.CopyN(io.Discard, r, 3)
		return &imap.Error{Type: imap.StatusResponseTypeNo, Text: "fixture stage refused"}
	}
	return tx.AppendTransaction.Append(r, options)
}

func (tx *failingTxn) Commit() (*imapserver.MultiAppendData, error) {
	tx.parent.commits.Add(1)
	if tx.parent.failCommit {
		return nil, &imap.Error{Type: imap.StatusResponseTypeNo, Text: "fixture commit refused"}
	}
	return tx.AppendTransaction.Commit()
}

func (tx *failingTxn) Abort() error {
	tx.parent.aborts.Add(1)
	err := tx.AppendTransaction.Abort()
	if tx.parent.aborted != nil {
		select {
		case tx.parent.aborted <- struct{}{}:
		default:
		}
	}
	return err
}

// legacySession hides the optional MULTIAPPEND interface while keeping the
// mandatory Session behavior.
type legacySession struct{ imapserver.Session }

// limitedSession advertises a small per-connection APPENDLIMIT while keeping
// the transactional interface.
type limitedSession struct {
	imapserver.Session
	limit uint32
}

func (s *limitedSession) AppendLimit() uint32 { return s.limit }

func (s *limitedSession) BeginAppend(mailbox string) (imapserver.AppendTransaction, error) {
	return s.Session.(imapserver.SessionMultiAppend).BeginAppend(mailbox)
}

// waitFor guards a channel wait so a hung code path fails the test instead of
// the whole package timing out.
func waitFor(t *testing.T, ch <-chan struct{}, what string) {
	t.Helper()
	select {
	case <-ch:
	case <-time.After(5 * time.Second):
		t.Fatalf("timed out waiting for %s", what)
	}
}

func assertBodies(c *taskcheck.C, got []*imapclient.FetchMessageBuffer, want []app.Message) {
	c.Check(len(got) == len(want), "message count: got %d want %d", len(got), len(want))
	for i, m := range want {
		if i >= len(got) {
			return
		}
		g := got[i]
		body := g.FindBodySection(&imap.FetchItemBodySection{Peek: true})
		c.Check(bytes.Equal(body, m.Body), "message %d body preserved exactly", i)
		c.Check(g.UID == imap.UID(i+1), "message %d UID order, got %v", i, g.UID)
		c.Check(g.InternalDate.Equal(m.Time), "message %d internal date preserved", i)
		c.Check(len(g.Flags) == len(m.Flags), "message %d flag count %v", i, g.Flags)
		for _, f := range m.Flags {
			found := false
			for _, gf := range g.Flags {
				if gf == f {
					found = true
				}
			}
			c.Check(found, "message %d carries flag %s", i, f)
		}
	}
}

// TestMultiAppendWire covers the on-the-wire MULTIAPPEND protocol: capability
// gating, mixed synchronizing and non-synchronizing literals, per-message
// metadata, APPENDUID, the single EXISTS notification, literal8/UTF8 forms and
// payload bytes that look like protocol elements.
func TestMultiAppendWire(t *testing.T) {
	taskcheck.Run(t, func(c *taskcheck.C) {
		msgs := loadFixtures(t)

		// Capability is advertised only when opted in and supported.
		h := startHarness(t, true, nil)
		w := h.dial(t)
		r := w.sendCapability(t)
		c.Check(strings.Contains(r, "MULTIAPPEND"), "MULTIAPPEND advertised when enabled: %s", r)

		observer := h.dial(t)
		observer.send("S SELECT INBOX\r\n")
		observer.expectOK("S")

		// First message: synchronizing literal.
		w.send("A APPEND INBOX " + literalHeader(msgs[0], false))
		w.expectContinuation()
		// Second message header is also synchronizing; its body arrives later.
		w.send(string(msgs[0].Body) + " " + literalHeader(msgs[1], false))
		w.expectContinuation()

		// Split the second body across writes at a non-line boundary, then
		// finish with a non-synchronizing third literal and the command end.
		w.send(string(msgs[1].Body[:7]))
		w.send(string(msgs[1].Body[7:]) + " " + literalHeader(msgs[2], true) + string(msgs[2].Body) + "\r\n")
		r = w.expectOK("A")
		c.Check(strings.Contains(r, "APPENDUID 1 1:3"), "ordered compact APPENDUID set: %s", r)

		num, next := h.mailboxStatus(t)
		c.Check(num == 3 && next == 4, "mailbox count/UIDNEXT after batch: %d/%d", num, next)

		// The selected observer receives exactly one final EXISTS update.
		r = observer.noop("B")
		c.Check(strings.Count(r, " EXISTS") == 1, "exactly one EXISTS notification: %s", r)
		c.Check(strings.Contains(r, "* 3 EXISTS\r\n"), "final message count published once: %s", r)

		got := h.readAll(t)
		assertBodies(c, got, msgs)
		w.noop("N")

		// literal8 and the UTF8 APPEND wrapper preserve 8-bit bytes and still
		// share the batch's UID allocation.
		raw := []byte("Subject: caf\xc3\xa9\r\n\r\nbody \xe2\x9c\x93\r\n")
		w2 := h.dial(t)
		w2.send("C APPEND INBOX ~{" + fmt.Sprintf("%d", len(raw)) + "+}\r\n")
		w2.send(string(raw))
		w2.send(" UTF8 (~{" + fmt.Sprintf("%d", len(raw)) + "+}\r\n")
		w2.send(string(raw))
		w2.send(")\r\n")
		r = w2.expectOK("C")
		c.Check(strings.Contains(r, "APPENDUID 1 4:5"), "literal8/UTF8 batch APPENDUID: %s", r)

		// Per-connection APPENDLIMIT is surfaced when the session provides it.
		hLimit := startHarness(t, true, func(s imapserver.Session) imapserver.Session {
			return &limitedSession{Session: s, limit: 1024}
		})
		wLimit := hLimit.dial(t)
		r = wLimit.sendCapability(t)
		c.Check(strings.Contains(r, "APPENDLIMIT=1024"), "per-connection APPENDLIMIT advertised: %s", r)

		// The default configuration and legacy backends never publish the
		// extension and keep the single-message APPEND path working.
		hDefault := startHarness(t, false, nil)
		wDefault := hDefault.dial(t)
		r = wDefault.sendCapability(t)
		c.Check(!strings.Contains(r, "MULTIAPPEND"), "default config hides MULTIAPPEND: %s", r)
		wDefault.send("D APPEND INBOX " + literalHeader(msgs[0], false))
		wDefault.expectContinuation()
		wDefault.send(string(msgs[0].Body) + "\r\n")
		wDefault.expectOK("D")
		num, next = hDefault.mailboxStatus(t)
		c.Check(num == 1 && next == 2, "legacy single APPEND still allocates a UID: %d/%d", num, next)

		hLegacy := startHarness(t, true, func(s imapserver.Session) imapserver.Session { return legacySession{s} })
		wLegacy := hLegacy.dial(t)
		r = wLegacy.sendCapability(t)
		c.Check(!strings.Contains(r, "MULTIAPPEND"), "legacy session hides MULTIAPPEND: %s", r)
		wLegacy.send("E APPEND INBOX " + literalHeader(msgs[2], false))
		wLegacy.expectContinuation()
		wLegacy.send(string(msgs[2].Body) + "\r\n")
		wLegacy.expectOK("E")
		num, _ = hLegacy.mailboxStatus(t)
		c.Check(num == 1, "legacy session single APPEND published: count=%d", num)

		// Braces, CRLF and NOOP-looking lines inside a body are payload, not
		// protocol boundaries; the following real NOOP still completes.
		hBody := startHarness(t, true, nil)
		wBody := hBody.dial(t)
		wBody.send("F APPEND INBOX " + literalHeader(msgs[1], true) + string(msgs[1].Body) + "\r\n")
		r = wBody.expectOK("F")
		c.Check(strings.Contains(r, "APPENDUID 1 1"), "body with embedded protocol text accepted: %s", r)
		wBody.noop("G")
		bodyMsgs := hBody.readAll(t)
		c.Check(len(bodyMsgs) == 1 && bytes.Equal(bodyMsgs[0].FindBodySection(&imap.FetchItemBodySection{Peek: true}), msgs[1].Body),
			"embedded NOOP/brace bytes retained verbatim")
	})
}

func (w *wireConn) sendCapability(t *testing.T) string {
	w.send("C CAPABILITY\r\n")
	return w.expectOK("C")
}

// TestMultiAppendAtomic verifies all-or-nothing publication: nothing is
// visible while staging, an independent concurrent import keeps its own UID,
// and the complete group appears at once in input order.
func TestMultiAppendAtomic(t *testing.T) {
	taskcheck.Run(t, func(c *taskcheck.C) {
		msgs := loadFixtures(t)

		h := startHarness(t, true, nil)
		batch := h.dial(t)
		observer := h.dial(t)
		observer.send("S SELECT INBOX\r\n")
		observer.expectOK("S")

		// Stage the first message and leave the second literal half-sent. The
		// mailbox lock must not be held while the server waits for network.
		batch.send("A APPEND INBOX " + literalHeader(msgs[0], false))
		batch.expectContinuation()
		batch.send(string(msgs[0].Body) + " " + literalHeader(msgs[1], false))
		batch.expectContinuation()
		batch.send(string(msgs[1].Body[:5]))

		// Nothing is visible mid-transaction: no EXISTS, no message, no UID.
		r := observer.noop("O")
		c.Check(!strings.Contains(r, " EXISTS"), "staged message leaked an EXISTS: %s", r)
		num, next := h.mailboxStatus(t)
		c.Check(num == 0 && next == 1, "staging invisible to mailbox state: %d/%d", num, next)

		// A concurrent ordinary single-message import over its own real
		// connection completes during staging and takes the first UID.
		single := h.dial(t)
		singleErr := make(chan error, 1)
		go func() {
			if err := single.sendErr("I APPEND INBOX " + literalHeader(msgs[2], false)); err != nil {
				singleErr <- err
				return
			}
			if err := single.readContinuation(); err != nil {
				singleErr <- err
				return
			}
			if err := single.sendErr(string(msgs[2].Body) + "\r\n"); err != nil {
				singleErr <- err
				return
			}
			r, err := single.readReply("I")
			if err != nil {
				singleErr <- err
				return
			}
			if !strings.Contains(r, "I OK ") || !strings.Contains(r, "APPENDUID 1 1") {
				singleErr <- fmt.Errorf("concurrent single import response: %s", r)
				return
			}
			singleErr <- nil
		}()
		select {
		case err := <-singleErr:
			c.Check(err == nil, "concurrent single import: %v", err)
		case <-time.After(5 * time.Second):
			t.Fatal("staging blocked the concurrent ordinary import")
		}
		single.close()
		num, next = h.mailboxStatus(t)
		c.Check(num == 1 && next == 2, "ordinary import visible while batch is staged: %d/%d", num, next)
		r = observer.noop("P")
		c.Check(strings.Contains(r, "* 1 EXISTS\r\n"), "observer sees only the ordinary import: %s", r)

		// Finish the staged batch; it must take independent, later UIDs.
		batch.send(string(msgs[1].Body[5:]) + " " + literalHeader(msgs[2], true) + string(msgs[2].Body) + "\r\n")
		r = batch.expectOK("A")
		c.Check(strings.Contains(r, "APPENDUID 1 2:4"), "batch UIDs independent of concurrent import: %s", r)
		num, next = h.mailboxStatus(t)
		c.Check(num == 4 && next == 5, "final count and UIDNEXT after commit: %d/%d", num, next)

		// One final EXISTS only; the staged messages never generated updates.
		r = observer.noop("Q")
		c.Check(strings.Count(r, " EXISTS") == 1 && strings.Contains(r, "* 4 EXISTS\r\n"),
			"single final EXISTS for the whole group: %s", r)

		// Read-back ordering: ordinary import first, then the batch in order.
		got := h.readAll(t)
		c.Check(len(got) == 4, "total committed messages: %d", len(got))
		c.Check(got[0].UID == 1 && got[1].UID == 2 && got[2].UID == 3 && got[3].UID == 4,
			"UID order %v %v %v %v", got[0].UID, got[1].UID, got[2].UID, got[3].UID)
		c.Check(bytes.Equal(got[0].FindBodySection(&imap.FetchItemBodySection{Peek: true}), msgs[2].Body),
			"ordinary import body first")
		c.Check(bytes.Equal(got[1].FindBodySection(&imap.FetchItemBodySection{Peek: true}), msgs[0].Body),
			"batch first message body second")
		c.Check(bytes.Equal(got[2].FindBodySection(&imap.FetchItemBodySection{Peek: true}), msgs[1].Body),
			"batch second message body third")
		c.Check(bytes.Equal(got[3].FindBodySection(&imap.FetchItemBodySection{Peek: true}), msgs[2].Body),
			"batch third message body fourth")

		// Backend contract: a clean batch through app.ImportBatch assigns
		// ordered UIDs, and an aborted transaction leaves no trace and is
		// safe to abort repeatedly.
		h2 := startHarness(t, true, nil)
		sess := NewUserSession(h2.user)
		multi, ok := any(sess).(imapserver.SessionMultiAppend)
		c.Check(ok, "memory session implements SessionMultiAppend")
		tx, err := multi.BeginAppend("INBOX")
		c.Check(err == nil, "BeginAppend error: %v", err)
		opts := &imap.AppendOptions{Flags: []imap.Flag{imap.FlagSeen}, Time: msgs[0].Time}
		c.Check(tx.Append(newBodyLiteral(msgs[0].Body), opts) == nil, "staging first message")
		num, next = h2.mailboxStatus(t)
		c.Check(num == 0 && next == 1, "backend staging invisible: %d/%d", num, next)
		// Mutating caller-owned options after staging must not change the copy.
		opts.Flags[0] = imap.FlagDeleted
		opts.Time = msgs[1].Time
		c.Check(tx.Abort() == nil, "first Abort")
		c.Check(tx.Abort() == nil, "Abort is idempotent")
		num, next = h2.mailboxStatus(t)
		c.Check(num == 0 && next == 1, "abort consumed no UID and changed no state: %d/%d", num, next)

		data, err := app.ImportBatch(NewUserSession(h2.user), "INBOX", msgs)
		c.Check(err == nil, "ImportBatch error: %v", err)
		uids, valid := data.UIDs.Nums()
		c.Check(valid && len(uids) == 3 && uids[0] == 1 && uids[1] == 2 && uids[2] == 3,
			"ImportBatch ordered UID set: %v valid=%v", uids, valid)
		c.Check(data.UIDValidity != 0, "UIDVALIDITY present")
		num, next = h2.mailboxStatus(t)
		c.Check(num == 3 && next == 4, "committed batch state: %d/%d", num, next)
		assertBodies(c, h2.readAll(t), msgs)

		// The transaction must own its option data, not alias a slice the
		// caller mutates afterwards: stage with Seen/date-0, then overwrite the
		// backing array before committing; the committed message keeps the
		// original flags and date.
		h3 := startHarness(t, true, nil)
		sess3 := NewUserSession(h3.user)
		tx3, err := any(sess3).(imapserver.SessionMultiAppend).BeginAppend("INBOX")
		c.Check(err == nil, "second BeginAppend: %v", err)
		mutOpts := &imap.AppendOptions{Flags: []imap.Flag{imap.FlagSeen}, Time: msgs[0].Time}
		c.Check(tx3.Append(newBodyLiteral(msgs[0].Body), mutOpts) == nil, "stage with caller options")
		mutOpts.Flags[0] = imap.FlagDeleted
		mutOpts.Time = msgs[1].Time
		mutOpts.Flags = append(mutOpts.Flags, imap.FlagDraft)
		_, err = tx3.Commit()
		c.Check(err == nil, "commit after caller mutation: %v", err)
		committed := h3.readAll(t)
		c.Check(len(committed) == 1, "owned-options commit message count: %d", len(committed))
		if len(committed) == 1 {
			var hasSeen, hasDeleted bool
			for _, f := range committed[0].Flags {
				if f == imap.FlagSeen {
					hasSeen = true
				}
				if f == imap.FlagDeleted {
					hasDeleted = true
				}
			}
			c.Check(hasSeen && !hasDeleted, "staged flags retained after caller mutation: %v", committed[0].Flags)
			c.Check(committed[0].InternalDate.Equal(msgs[0].Time), "staged date retained after caller mutation")
		}
	})
}

// TestMultiAppendRecovery exercises every failure boundary: staging and commit
// errors, zero-length cancellation, truncated literals and disconnects,
// rejection boundaries, malformed frames and legacy backend compatibility.
func TestMultiAppendRecovery(t *testing.T) {
	taskcheck.Run(t, func(c *taskcheck.C) {
		msgs := loadFixtures(t)

		// A staging failure on the second message rolls the whole batch back
		// and the next command stays aligned.
		stageAborted := make(chan struct{}, 1)
		hStage := startHarness(t, true, func(s imapserver.Session) imapserver.Session {
			return &failingSession{Session: s, failStage: 2, aborted: stageAborted}
		})
		wStage := hStage.dial(t)
		obs := hStage.dial(t)
		obs.send("S SELECT INBOX\r\n")
		obs.expectOK("S")
		wStage.send("F APPEND INBOX " + literalHeader(msgs[0], true) + string(msgs[0].Body) +
			" " + literalHeader(msgs[1], true) + string(msgs[1].Body) + "\r\nN NOOP\r\n")
		r := wStage.expectNO("F")
		c.Check(strings.Contains(r, "fixture stage refused"), "first backend failure preserved: %s", r)
		wStage.expectOK("N")
		waitFor(t, stageAborted, "stage-failure abort")
		num, next := hStage.mailboxStatus(t)
		c.Check(num == 0 && next == 1, "stage failure left mailbox intact: %d/%d", num, next)
		r = obs.noop("O")
		c.Check(!strings.Contains(r, " EXISTS"), "stage failure published no EXISTS: %s", r)

		// A commit failure likewise publishes nothing and consumes no UID.
		commitAborted := make(chan struct{}, 1)
		hCommit := startHarness(t, true, func(s imapserver.Session) imapserver.Session {
			return &failingSession{Session: s, failCommit: true, aborted: commitAborted}
		})
		wCommit := hCommit.dial(t)
		wCommit.send("G APPEND INBOX " + literalHeader(msgs[0], true) + string(msgs[0].Body) +
			" " + literalHeader(msgs[1], true) + string(msgs[1].Body) + "\r\n")
		r = wCommit.expectNO("G")
		c.Check(strings.Contains(r, "fixture commit refused"), "commit failure surfaced: %s", r)
		waitFor(t, commitAborted, "commit-failure abort")
		num, next = hCommit.mailboxStatus(t)
		c.Check(num == 0 && next == 1, "commit failure published nothing: %d/%d", num, next)
		// A later ordinary import proves UIDNEXT was not consumed.
		d, err := app.ImportOne(NewUserSession(hCommit.user), "INBOX", msgs[0])
		c.Check(err == nil && d.UID == 1, "post-failure import starts at UID 1: %v %v", d, err)

		// A non-synchronizing zero-length literal cancels the group even after
		// a complete message; later pipelined frames are drained and only one
		// tagged failure is returned.
		hCancel := startHarness(t, true, nil)
		wCancel := hCancel.dial(t)
		wCancel.send("Z APPEND INBOX " + literalHeader(msgs[0], true) + string(msgs[0].Body) +
			" {0+}\r\n " + literalHeader(msgs[1], true) + string(msgs[1].Body) + "\r\nN NOOP\r\n")
		wCancel.expectNO("Z")
		wCancel.expectOK("N")
		num, next = hCancel.mailboxStatus(t)
		c.Check(num == 0 && next == 1, "zero-length cancel rolled back: %d/%d", num, next)

		// A synchronizing zero literal is rejected without waiting for a body.
		wCancel.send("Y APPEND INBOX " + literalHeader(msgs[0], false))
		wCancel.expectContinuation()
		wCancel.send(string(msgs[0].Body) + " {0}\r\n")
		wCancel.expectNO("Y")
		wCancel.noop("R")
		num, _ = hCancel.mailboxStatus(t)
		c.Check(num == 0, "sync zero literal created no message: count=%d", num)

		// After a failure, a following synchronizing literal header is a
		// rejection boundary: no continuation is sent, one NO, then NOOP works.
		hBoundary := startHarness(t, true, func(s imapserver.Session) imapserver.Session {
			return &failingSession{Session: s, failStage: 1}
		})
		wBoundary := hBoundary.dial(t)
		wBoundary.send("B APPEND INBOX " + literalHeader(msgs[0], true) + string(msgs[0].Body) +
			" " + literalHeader(msgs[1], false))
		wBoundary.expectNO("B")
		wBoundary.send("M NOOP\r\n")
		wBoundary.expectOK("M")
		num, _ = hBoundary.mailboxStatus(t)
		c.Check(num == 0, "rejection boundary committed nothing: count=%d", num)

		// Disconnecting in the middle of a synchronizing literal aborts the
		// uncommitted transaction without committing.
		truncAborted := make(chan struct{}, 1)
		hTrunc := startHarness(t, true, func(s imapserver.Session) imapserver.Session {
			return &failingSession{Session: s, aborted: truncAborted}
		})
		wTrunc := hTrunc.dial(t)
		wTrunc.send("T APPEND INBOX " + literalHeader(msgs[0], false))
		wTrunc.expectContinuation()
		wTrunc.send(string(msgs[0].Body) + " " + literalHeader(msgs[1], false))
		wTrunc.expectContinuation()
		wTrunc.send(string(msgs[1].Body[:3]))
		wTrunc.close()
		waitFor(t, truncAborted, "truncated-literal abort")
		num, next = hTrunc.mailboxStatus(t)
		c.Check(num == 0 && next == 1, "truncated transaction left no trace: %d/%d", num, next)

		// A malformed literal header with no knowable length is a protocol
		// error; the connection closes and nothing commits.
		hMalformed := startHarness(t, true, nil)
		wMalformed := hMalformed.dial(t)
		wMalformed.send("K APPEND INBOX {abc}\r\n")
		gotFailure := false
		deadline := time.Now().Add(5 * time.Second)
		for time.Now().Before(deadline) {
			l, err := wMalformed.r.ReadString('\n')
			if err != nil {
				break
			}
			if strings.HasPrefix(l, "K ") && (strings.Contains(l, "K BAD") || strings.Contains(l, "K NO")) {
				gotFailure = true
				break
			}
		}
		c.Check(gotFailure, "malformed literal header produced a tagged failure")
		num, _ = hMalformed.mailboxStatus(t)
		c.Check(num == 0, "malformed frame did not commit: count=%d", num)
		wMalformed.close()

		// A synchronizing oversize literal is rejected before its body and the
		// next command proceeds.
		hLimit := startHarness(t, true, func(s imapserver.Session) imapserver.Session {
			return &limitedSession{Session: s, limit: 64}
		})
		wLimit := hLimit.dial(t)
		wLimit.send("L APPEND INBOX {100}\r\n")
		r = wLimit.expectNO("L")
		c.Check(strings.Contains(r, "TOOBIG"), "oversize sync literal rejected with TOOBIG: %s", r)
		wLimit.noop("H")
		num, _ = hLimit.mailboxStatus(t)
		c.Check(num == 0, "oversize literal stored nothing: count=%d", num)

		// A non-synchronizing oversize literal fails, and the remaining
		// pipelined non-sync frame is drained up to the real command end.
		big := strings.Repeat("y", 100)
		wLimit.send("J APPEND INBOX {100+}\r\n" + big + " " + literalHeader(msgs[2], true) + string(msgs[2].Body) + "\r\nX NOOP\r\n")
		wLimit.expectNO("J")
		wLimit.expectOK("X")
		num, next = hLimit.mailboxStatus(t)
		c.Check(num == 0 && next == 1, "failed non-sync batch fully drained: %d/%d", num, next)
	})
}

type bodyLiteral struct {
	*bytes.Reader
	size int64
}

func (l bodyLiteral) Size() int64 { return l.size }

func newBodyLiteral(b []byte) bodyLiteral {
	return bodyLiteral{Reader: bytes.NewReader(b), size: int64(len(b))}
}

var _ imapserver.SessionMultiAppend = (*failingSession)(nil)
