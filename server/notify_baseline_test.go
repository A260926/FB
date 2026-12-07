package server_test

import (
	"net"
	"strings"
	"testing"
	"time"

	"github.com/emersion/go-imap"
	"github.com/emersion/go-imap/backend"
	"github.com/emersion/go-imap/backend/memory"
	"github.com/emersion/go-imap/client"
	"github.com/emersion/go-imap/server"
)

// TestNotifyBaseline exercises existing commands through the production server.
// The default-off server remains usable after an optional NOTIFY implementation.
func TestNotifyBaseline(t *testing.T) {
	be := memory.New()
	_, updates := interface{}(be).(backend.BackendUpdater)
	t.Logf("BASELINE_UPDATE_SOURCE=%v", updates)
	listener, err := net.Listen("tcp", "127.0.0.1:0")
	if err != nil {
		t.Fatal(err)
	}
	s := server.New(be)
	s.AllowInsecureAuth = true
	done := make(chan error, 1)
	go func() { done <- s.Serve(listener) }()
	defer func() { s.Close(); <-done }()
	wire, err := net.Dial("tcp", listener.Addr().String())
	if err != nil {
		t.Fatal(err)
	}
	defer wire.Close()
	if err := wire.SetDeadline(time.Now().Add(10 * time.Second)); err != nil {
		t.Fatal(err)
	}
	c, err := client.New(wire)
	if err != nil {
		t.Fatal(err)
	}
	must := func(err error) {
		t.Helper()
		if err != nil {
			t.Fatal(err)
		}
	}
	must(c.Login("username", "password"))
	hasNotify, err := c.Support("NOTIFY")
	must(err)
	if hasNotify {
		t.Fatal("default server unexpectedly advertises NOTIFY")
	}
	reply, err := c.Execute(&imap.Command{Name: "NOTIFY", Arguments: []interface{}{imap.RawString("NONE")}}, nil)
	must(err)
	if reply == nil || reply.Type != imap.StatusRespBad {
		t.Fatalf("unexpected NOTIFY response: %+v", reply)
	}
	must(c.Noop())
	before, err := c.Select("INBOX", false)
	must(err)
	if before.Messages != 1 || before.UidNext != 7 {
		t.Fatalf("bad initial status: %+v", before)
	}
	must(c.Create("Archive"))
	body := "From: sender@example.org\r\nTo: reader@example.org\r\nSubject: baseline\r\n\r\nhello\r\n"
	must(c.Append("INBOX", nil, time.Unix(1700000000, 0), strings.NewReader(body)))
	set := new(imap.SeqSet)
	set.AddNum(2)
	messages := make(chan *imap.Message, 2)
	must(c.Fetch(set, []imap.FetchItem{imap.FetchUid, imap.FetchFlags}, messages))
	msg := <-messages
	if msg == nil || msg.Uid != 7 || msg.SeqNum != 2 || len(msg.Flags) != 0 {
		t.Fatalf("bad append/fetch result: %+v", msg)
	}
	if extra := <-messages; extra != nil {
		t.Fatal("unexpected second message")
	}
	must(c.Store(set, imap.AddFlags+".SILENT", []interface{}{imap.SeenFlag}, nil))
	messages = make(chan *imap.Message, 2)
	must(c.Fetch(set, []imap.FetchItem{imap.FetchUid, imap.FetchFlags}, messages))
	msg = <-messages
	if msg == nil || msg.Uid != 7 || len(msg.Flags) != 1 || msg.Flags[0] != imap.SeenFlag {
		t.Fatalf("bad stored flags: %+v", msg)
	}
	must(c.Copy(set, "Archive"))
	archive, err := c.Status("Archive", []imap.StatusItem{imap.StatusMessages, imap.StatusUidNext, imap.StatusUidValidity})
	must(err)
	if archive.Messages != 1 || archive.UidNext != 2 || archive.UidValidity != 1 {
		t.Fatalf("bad copy status: %+v", archive)
	}
	if c.Mailbox() == nil || c.Mailbox().Name != "INBOX" {
		t.Fatal("STATUS changed selected mailbox")
	}
	must(c.Store(set, imap.AddFlags+".SILENT", []interface{}{imap.DeletedFlag}, nil))
	removed := make(chan uint32, 2)
	must(c.Expunge(removed))
	if n := <-removed; n != 2 {
		t.Fatalf("bad expunge sequence: %d", n)
	}
	if n := <-removed; n != 0 {
		t.Fatalf("unexpected extra expunge: %d", n)
	}
	inbox, err := c.Status("INBOX", []imap.StatusItem{imap.StatusMessages})
	must(err)
	if inbox.Messages != 1 {
		t.Fatalf("bad post-expunge count: %d", inbox.Messages)
	}
	t.Log("BASELINE_NORMAL_COMMANDS_OK append_uid=7 flags=\\Seen copy_count=1 expunge_seq=2 selected=INBOX")
	t.Log("BASELINE_NOTIFY_GAP default_capability=false command=BAD")
	must(c.Logout())
}
