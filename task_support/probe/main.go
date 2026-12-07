// This independent consumer checks the public backend API and the real wire server.
package main

import (
	"bytes"
	"fmt"
	"io"
	"os"
	"strings"
	"sync/atomic"
	"time"

	"github.com/emersion/go-imap/v2"
	"github.com/emersion/go-imap/v2/app"
	"github.com/emersion/go-imap/v2/imapserver"
	"github.com/emersion/go-imap/v2/imapserver/imapmemserver"
	ck "github.com/emersion/go-imap/v2/task_support/mailcheck"
)

type body struct {
	*bytes.Reader
	n int64
}

func (b body) Size() int64 { return b.n }
func reader(b []byte) body { return body{bytes.NewReader(b), int64(len(b))} }

type legacy struct{ imapserver.Session }
type failing struct {
	imapserver.Session
	mode                    string
	aborts, commits, stages *atomic.Int32
	aborted                 chan struct{}
}
type failTxn struct {
	imapserver.AppendTransaction
	parent *failing
	n      int
}

func (f *failing) BeginAppend(name string) (imapserver.AppendTransaction, error) {
	x, ok := f.Session.(imapserver.SessionMultiAppend)
	ck.Check(ok, "memory session lacks SessionMultiAppend")
	t, err := x.BeginAppend(name)
	if err != nil {
		return nil, err
	}
	return &failTxn{AppendTransaction: t, parent: f}, nil
}
func (f *failTxn) Append(r imap.LiteralReader, o *imap.AppendOptions) error {
	f.n++
	f.parent.stages.Add(1)
	if f.parent.mode == "stage" && f.n == 2 {
		_, _ = io.CopyN(io.Discard, r, 3)
		return &imap.Error{Type: imap.StatusResponseTypeNo, Text: "fixture stage refused"}
	}
	return f.AppendTransaction.Append(r, o)
}
func (f *failTxn) Commit() (*imapserver.MultiAppendData, error) {
	f.parent.commits.Add(1)
	if f.parent.mode == "commit" {
		return nil, &imap.Error{Type: imap.StatusResponseTypeNo, Text: "fixture commit refused"}
	}
	return f.AppendTransaction.Commit()
}
func (f *failTxn) Abort() error {
	f.parent.aborts.Add(1)
	err := f.AppendTransaction.Abort()
	if f.parent.aborted != nil {
		select {
		case f.parent.aborted <- struct{}{}:
		default:
		}
	}
	return err
}

func baseline() {
	s := ck.Start(false, nil)
	defer s.Close()
	m := ck.Fixtures()[0]
	d, err := app.ImportOne(imapmemserver.NewUserSession(s.User), "INBOX", m)
	ck.Must(err)
	ck.Check(d.UID == 1 && d.UIDValidity != 0, "single import UID")
	s.Expect(1, 2)
	ck.CheckMessages(s.ReadAll(), []app.Message{m})
	w := s.Wire()
	defer w.Close()
	w.Send("C CAPABILITY\r\n")
	ck.Check(!strings.Contains(w.OK("C"), "MULTIAPPEND"), "baseline announced unsupported extension")
	w.Noop("N")
	fmt.Printf("BASELINE_IMPORT messages=1 uid=1 next=2 bytes=%d body=exact flags=Seen date=preserved\n", len(m.Body))
}

func backend() {
	s := ck.Start(true, nil)
	defer s.Close()
	base := imapmemserver.NewUserSession(s.User)
	b, ok := any(base).(imapserver.SessionMultiAppend)
	ck.Check(ok, "memory session lacks transactional API")
	m := ck.Fixtures()
	tx, err := b.BeginAppend("INBOX")
	ck.Must(err)
	opts := &imap.AppendOptions{Flags: []imap.Flag{imap.FlagSeen}, Time: m[0].Time}
	ck.Must(tx.Append(reader(m[0].Body), opts))
	s.Expect(0, 1)
	opts.Flags[0] = imap.FlagDeleted
	ck.Must(tx.Abort())
	ck.Must(tx.Abort())
	s.Expect(0, 1)
	d, err := app.ImportBatch(base, "INBOX", m)
	ck.Must(err)
	u, valid := d.UIDs.Nums()
	ck.Check(valid && len(u) == 3 && u[0] == 1 && u[1] == 2 && u[2] == 3 && d.UIDValidity != 0, "batch UIDs %v", d)
	s.Expect(3, 4)
	ck.CheckMessages(s.ReadAll(), m)
	// Options must have been copied at staging, not merely aliased until commit.
	s2 := ck.Start(true, nil)
	defer s2.Close()
	b2, ok := any(imapmemserver.NewUserSession(s2.User)).(imapserver.SessionMultiAppend)
	ck.Check(ok, "second API")
	t2, err := b2.BeginAppend("INBOX")
	ck.Must(err)
	opts = &imap.AppendOptions{Flags: []imap.Flag{imap.FlagSeen}, Time: m[0].Time}
	ck.Must(t2.Append(reader(m[0].Body), opts))
	opts.Flags[0] = imap.FlagDeleted
	opts.Time = m[1].Time
	_, err = t2.Commit()
	ck.Must(err)
	ck.CheckMessages(s2.ReadAll(), m[:1])
	fmt.Println("BACKEND_BATCH_OK ordered_uids=3 abort=idempotent staging=invisible options=owned")
}

func wireSuccess() {
	s := ck.Start(true, nil)
	defer s.Close()
	m := ck.Fixtures()
	w := s.Wire()
	defer w.Close()
	obs := s.Wire()
	defer obs.Close()
	w.Send("C CAPABILITY\r\n")
	ck.Check(strings.Contains(w.OK("C"), "MULTIAPPEND"), "capability missing")
	obs.Send("S SELECT INBOX\r\n")
	obs.OK("S")
	w.Send("A APPEND INBOX " + ck.Literal(m[0], false))
	w.Continue()
	w.Send(string(m[0].Body) + " " + ck.Literal(m[1], false))
	w.Continue()
	s.Expect(0, 1)
	r := obs.Noop("B")
	ck.Check(!strings.Contains(r, " EXISTS"), "staged EXISTS leaked: %s", r)
	// Deliberately split the second payload at a non-line boundary.
	w.Send(string(m[1].Body[:7]))
	w.Send(string(m[1].Body[7:]) + " " + ck.Literal(m[2], true) + string(m[2].Body) + "\r\n")
	r = w.OK("A")
	ck.Check(strings.Contains(r, "APPENDUID 1 1:3"), "ordered batch APPENDUID: %s", r)
	s.Expect(3, 4)
	r = obs.Noop("D")
	ck.Check(strings.Count(r, " EXISTS") == 1 && strings.Contains(r, "* 3 EXISTS\r\n"), "partial or repeated EXISTS: %s", r)
	ck.CheckMessages(s.ReadAll(), m)
	w.Noop("N")
	fmt.Println("WIRE_BATCH_OK mixed_literals=3 before_commit=0 after_commit=3 exists=one")
}

func failure(mode string) {
	var aborts, commits, stages atomic.Int32
	s := ck.Start(true, func(x imapserver.Session) imapserver.Session {
		return &failing{Session: x, mode: mode, aborts: &aborts, commits: &commits, stages: &stages}
	})
	defer s.Close()
	m := ck.Fixtures()
	w := s.Wire()
	defer w.Close()
	obs := s.Wire()
	defer obs.Close()
	obs.Send("S SELECT INBOX\r\n")
	obs.OK("S")
	w.Send("F APPEND INBOX " + ck.Literal(m[0], true) + string(m[0].Body) + " " + ck.Literal(m[1], true) + string(m[1].Body) + "\r\nN NOOP\r\n")
	w.NO("F")
	w.OK("N")
	s.Expect(0, 1)
	ck.Check(aborts.Load() == 1, "%s abort count %d", mode, aborts.Load())
	if mode == "stage" {
		ck.Check(commits.Load() == 0, "stage failure committed")
	} else {
		ck.Check(commits.Load() == 1, "commit count")
	}
	r := obs.Noop("Q")
	ck.Check(!strings.Contains(r, " EXISTS"), "failure leaked update %s", r)
	// A new connection through the same underlying user can still perform legacy APPEND.
	d, err := app.ImportOne(imapmemserver.NewUserSession(s.User), "INBOX", m[0])
	ck.Must(err)
	ck.Check(d.UID == 1, "failed transaction consumed UID")
	fmt.Printf("FAILURE_BATCH_OK mode=%s rollback=complete next_command=aligned\n", mode)
}

func cancelAndCut() {
	s := ck.Start(true, nil)
	defer s.Close()
	m := ck.Fixtures()
	w := s.Wire()
	defer w.Close()
	w.Send("Z APPEND INBOX " + ck.Literal(m[0], true) + string(m[0].Body) + " {0+}\r\n " + ck.Literal(m[1], true) + string(m[1].Body) + "\r\nN NOOP\r\n")
	w.NO("Z")
	w.OK("N")
	s.Expect(0, 1)
	// A later synchronizing zero literal rejects without waiting for its payload.
	w.Send("S APPEND INBOX " + ck.Literal(m[0], false))
	w.Continue()
	w.Send(string(m[0].Body) + " {0}\r\n")
	w.NO("S")
	w.Noop("R")
	s.Expect(0, 1)
	var aborts, commits, stages atomic.Int32
	aborted := make(chan struct{}, 1)
	s2 := ck.Start(true, func(x imapserver.Session) imapserver.Session {
		return &failing{Session: x, mode: "none", aborts: &aborts, commits: &commits, stages: &stages, aborted: aborted}
	})
	defer s2.Close()
	x := s2.Wire()
	x.Send("X APPEND INBOX " + ck.Literal(m[0], false))
	x.Continue()
	x.Send(string(m[0].Body) + " " + ck.Literal(m[1], false))
	x.Continue()
	x.Send(string(m[1].Body[:3]))
	ck.Must(x.Close())
	select {
	case <-aborted:
	case <-time.After(3 * time.Second):
		panic("truncated batch abort timeout")
	}
	ck.Check(aborts.Load() == 1 && commits.Load() == 0, "truncated batch not aborted")
	s2.Expect(0, 1)
	fmt.Println("CANCEL_BATCH_OK zero=rollback sync_reject=no_wait truncation=abort")
}

func compatibility() {
	s := ck.Start(true, func(x imapserver.Session) imapserver.Session { return legacy{x} })
	defer s.Close()
	w := s.Wire()
	defer w.Close()
	w.Send("C CAPABILITY\r\n")
	ck.Check(!strings.Contains(w.OK("C"), "MULTIAPPEND"), "legacy session advertised transaction")
	m := ck.Fixtures()[0]
	w.Send("A APPEND INBOX " + ck.Literal(m, false))
	w.Continue()
	w.Send(string(m.Body) + "\r\n")
	w.OK("A")
	ck.CheckMessages(s.ReadAll(), []app.Message{m})
	s.Expect(1, 2)
	fmt.Println("LEGACY_BATCH_OK single_append=compatible capability=backend_gated")
}

func concurrentImport() {
	s := ck.Start(true, nil)
	defer s.Close()
	m := ck.Fixtures()
	w := s.Wire()
	defer w.Close()
	w.Send("A APPEND INBOX " + ck.Literal(m[0], false))
	w.Continue()
	w.Send(string(m[0].Body) + " " + ck.Literal(m[1], false))
	w.Continue()
	finished := make(chan error, 1)
	go func() {
		d, err := app.ImportOne(imapmemserver.NewUserSession(s.User), "INBOX", m[2])
		if err == nil && d.UID != 1 {
			err = fmt.Errorf("concurrent UID %d", d.UID)
		}
		finished <- err
	}()
	select {
	case err := <-finished:
		ck.Must(err)
	case <-time.After(3 * time.Second):
		panic("staging blocked ordinary import")
	}
	s.Expect(1, 2)
	w.Send(string(m[1].Body) + "\r\n")
	r := w.OK("A")
	ck.Check(strings.Contains(r, "APPENDUID 1 2:3"), "batch UID allocation raced: %s", r)
	s.Expect(3, 4)
	ck.CheckMessages(s.ReadAll(), []app.Message{m[2], m[0], m[1]})
	fmt.Println("CONCURRENT_BATCH_OK ordinary_uid=1 batch_uids=2:3 no_input_lock=1")
}

func main() {
	ck.Check(len(os.Args) == 2, "use baseline|target")
	if os.Args[1] == "baseline" {
		baseline()
		return
	}
	ck.Check(os.Args[1] == "target", "unknown mode")
	backend()
	wireSuccess()
	concurrentImport()
	failure("stage")
	failure("commit")
	cancelAndCut()
	compatibility()
	fmt.Println("TARGET_MULTIAPPEND_OK")
}
