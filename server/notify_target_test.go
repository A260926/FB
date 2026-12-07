package server_test

import (
	"net"
	"strings"
	"testing"
	"time"

	"github.com/emersion/go-imap"
	"github.com/emersion/go-imap/backend/memory"
	"github.com/emersion/go-imap/client"
	"github.com/emersion/go-imap/commands"
	"github.com/emersion/go-imap/server"
	"github.com/emersion/go-imap/task_support/taskcheck"
)

// This file verifies the restricted RFC 5465 NOTIFY subset end to end with the
// real server, the in-memory backend and local IMAP connections. Interleaving
// is coordinated through buffered update channels and command completion,
// never through sleeps.

const notifyTestTimeout = 15 * time.Second

// notifyHarness bundles a running real server over a TCP listener with the
// dial function used to open local IMAP connections.
type notifyHarness struct {
	t         *testing.T
	c         *taskcheck.C
	s         *server.Server
	dial      func() (net.Conn, error)
	serveDone chan error
	clients   []*notifyClient
}

type notifyClient struct {
	c *client.Client
	u chan client.Update
}

func newNotifyHarness(t *testing.T, c *taskcheck.C, l net.Listener, dial func() (net.Conn, error)) *notifyHarness {
	be := memory.New()
	s := server.New(be)
	s.EnableNotify = true
	s.AllowInsecureAuth = true

	h := &notifyHarness{
		t:         t,
		c:         c,
		s:         s,
		dial:      dial,
		serveDone: make(chan error, 1),
	}
	go func() { h.serveDone <- s.Serve(l) }()

	t.Cleanup(func() {
		_ = s.Close()
		select {
		case <-h.serveDone:
		case <-time.After(10 * time.Second):
		}
	})
	return h
}

func newTCPNotifyHarness(t *testing.T, c *taskcheck.C) *notifyHarness {
	l, err := net.Listen("tcp", "127.0.0.1:0")
	if err != nil {
		t.Fatalf("notify harness: listen: %v", err)
	}
	return newNotifyHarness(t, c, l, func() (net.Conn, error) {
		return net.Dial("tcp", l.Addr().String())
	})
}

func (h *notifyHarness) connect() *notifyClient {
	conn, err := h.dial()
	if err != nil {
		h.t.Fatalf("notify harness: dial: %v", err)
	}

	cl, err := client.New(conn)
	if err != nil {
		h.t.Fatalf("notify harness: client.New: %v", err)
	}

	nc := &notifyClient{c: cl, u: make(chan client.Update, 512)}
	cl.Updates = nc.u

	if err := cl.Login("username", "password"); err != nil {
		h.t.Fatalf("notify harness: login: %v", err)
	}

	h.clients = append(h.clients, nc)
	return nc
}

func notifyAllEvents() client.NotifyEvents {
	return client.NotifyEvents{MessageNew: true, MessageExpunge: true, FlagChange: true}
}

func notifyDate(sec int64) time.Time { return time.Unix(sec, 0).UTC() }

func notifyBody(subject string) *strings.Reader {
	return strings.NewReader("From: sender@example.org\r\n" +
		"To: reader@example.org\r\n" +
		"Subject: " + subject + "\r\n" +
		"Date: Wed, 11 May 2016 14:31:59 +0000\r\n" +
		"Message-ID: <" + subject + "@example.org>\r\n" +
		"\r\n" +
		"body for " + subject + "\r\n")
}

func notifyDrain(ch chan client.Update) {
	for {
		select {
		case <-ch:
		default:
			return
		}
	}
}

func notifyWait(c *taskcheck.C, ch <-chan client.Update, phase string) client.Update {
	select {
	case u := <-ch:
		return u
	case <-time.After(notifyTestTimeout):
		c.Check(false, "%s: timed out waiting for a client update", phase)
		return nil
	}
}

func sameStringSlice(a, b []string) bool {
	if len(a) != len(b) {
		return false
	}
	for i := range a {
		if a[i] != b[i] {
			return false
		}
	}
	return true
}

func expectExists(c *taskcheck.C, ch <-chan client.Update, want uint32, phase string) *client.MailboxUpdate {
	u := notifyWait(c, ch, phase+":EXISTS")
	if u == nil {
		return nil
	}
	mu, ok := u.(*client.MailboxUpdate)
	c.Check(ok, "%s: expected *client.MailboxUpdate (EXISTS), got %T (%+v)", phase, u, u)
	if ok {
		c.Check(mu.Mailbox != nil && mu.Mailbox.Messages == want,
			"%s: EXISTS messages=%d want %d", phase, func() uint32 {
				if mu.Mailbox == nil {
					return 0
				}
				return mu.Mailbox.Messages
			}(), want)
	}
	return mu
}

func expectFetch(c *taskcheck.C, ch <-chan client.Update, wantSeq, wantUID uint32, wantFlags []string, phase string) *client.MessageUpdate {
	u := notifyWait(c, ch, phase+":FETCH")
	if u == nil {
		return nil
	}
	mu, ok := u.(*client.MessageUpdate)
	c.Check(ok, "%s: expected *client.MessageUpdate (FETCH), got %T (%+v)", phase, u, u)
	if !ok {
		return nil
	}
	m := mu.Message
	c.Check(m != nil, "%s: FETCH message is nil", phase)
	if m == nil {
		return mu
	}
	c.Check(m.SeqNum == wantSeq, "%s: FETCH sequence=%d want %d", phase, m.SeqNum, wantSeq)
	c.Check(m.Uid == wantUID, "%s: FETCH UID=%d want %d", phase, m.Uid, wantUID)
	c.Check(sameStringSlice(m.Flags, wantFlags), "%s: FETCH flags=%v want %v", phase, m.Flags, wantFlags)
	return mu
}

func expectExpunge(c *taskcheck.C, ch <-chan client.Update, wantSeq uint32, phase string) *client.ExpungeUpdate {
	u := notifyWait(c, ch, phase+":EXPUNGE")
	if u == nil {
		return nil
	}
	eu, ok := u.(*client.ExpungeUpdate)
	c.Check(ok, "%s: expected *client.ExpungeUpdate, got %T (%+v)", phase, u, u)
	if ok {
		c.Check(eu.SeqNum == wantSeq, "%s: EXPUNGE seq=%d want %d", phase, eu.SeqNum, wantSeq)
	}
	return eu
}

func expectStatusUpdate(c *taskcheck.C, ch <-chan client.Update, wantName string, phase string) *client.NotifyStatusUpdate {
	u := notifyWait(c, ch, phase+":STATUS")
	if u == nil {
		return nil
	}
	su, ok := u.(*client.NotifyStatusUpdate)
	c.Check(ok, "%s: expected *client.NotifyStatusUpdate, got %T (%+v)", phase, u, u)
	if ok {
		c.Check(su.Status != nil && su.Status.Name == wantName,
			"%s: STATUS name=%q want %q (status=%+v)", phase, func() string {
				if su.Status == nil {
					return ""
				}
				return su.Status.Name
			}(), wantName, su.Status)
	}
	return su
}

// expectNoUpdate fails if any update arrives within window. The window is only
// used for negative assertions after command completion has synchronized the
// server broadcast; positive interleaving is channel-driven.
func expectNoUpdate(c *taskcheck.C, ch <-chan client.Update, window time.Duration, phase string) {
	select {
	case u := <-ch:
		c.Check(false, "%s: unexpected update: %T %+v", phase, u, u)
	case <-time.After(window):
	}
}

func addNum(seqset *imap.SeqSet, nums ...uint32) *imap.SeqSet {
	for _, n := range nums {
		seqset.AddNum(n)
	}
	return seqset
}

// TestNotifyPreferences covers preference lifecycle: capability advertisement,
// successful SET replacing preferences with initial STATUS and accumulated
// selected changes, failed SET keeping the old preferences, NOTIFY NONE, and
// SELECTED following the connection's current mailbox across box switches.
func TestNotifyPreferences(t *testing.T) {
	taskcheck.Run(t, func(c *taskcheck.C) {
		h := newTCPNotifyHarness(t, c)
		notifyPreferencesScenario(t, c, h)
	})
}

func notifyPreferencesScenario(t *testing.T, c *taskcheck.C, h *notifyHarness) {
	// r is the long-lived receiver that keeps INBOX selected.
	r := h.connect()
	mbox, err := r.c.Select("INBOX", false)
	if err != nil {
		t.Fatalf("r Select INBOX: %v", err)
	}
	c.Check(mbox.Messages == 1 && mbox.UidNext == 7,
		"initial INBOX status messages=%d uidnext=%d (want 1/7)", mbox.Messages, mbox.UidNext)
	notifyDrain(r.u) // The SELECT response itself also yields EXISTS/RECENT updates.

	// Setup client creates the watched non-selected mailbox and seeds it.
	setup := h.connect()
	if err := setup.c.Create("Other"); err != nil {
		t.Fatalf("create Other: %v", err)
	}
	if err := setup.c.Append("Other", nil, notifyDate(1700000100), notifyBody("other-seed")); err != nil {
		t.Fatalf("seed Other: %v", err)
	}

	// Actor accumulates an INBOX change before r subscribes.
	actor := h.connect()
	if _, err := actor.c.Select("INBOX", false); err != nil {
		t.Fatalf("actor Select INBOX: %v", err)
	}
	notifyDrain(actor.u)
	if err := actor.c.Append("INBOX", nil, notifyDate(1700000200), notifyBody("inbox-accumulated")); err != nil {
		t.Fatalf("accumulated INBOX append: %v", err)
	}
	// INBOX state: seq1 UID6 \Seen (seed), seq2 UID7 no flags.

	// Before NOTIFY is used, the classic update path already delivered the
	// selected-mailbox EXISTS for this accumulated append to r. Consume that
	// legacy notification so the SET-time catch-up sequence is asserted in
	// order.
	expectExists(c, r.u, 2, "pre-SET classic EXISTS for accumulated change")

	hasNotify, err := r.c.Support("NOTIFY")
	c.Check(err == nil && hasNotify, "NOTIFY capability advertised with EnableNotify+updater (err=%v has=%v)", err, hasNotify)

	// First successful SET: STATUS indicator, SELECTED with UID/FLAGS for new
	// messages and all three events, plus the MAILBOXES group for Other.
	statuses, err := r.c.NotifySet(&client.NotifyPreferences{
		Status: true,
		Selected: &client.NotifySelected{
			Events:        notifyAllEvents(),
			NewFetchItems: []imap.FetchItem{imap.FetchUid, imap.FetchFlags},
		},
		Mailboxes: &client.NotifyMailboxes{
			Names:  []string{"Other"},
			Events: notifyAllEvents(),
		},
	})
	c.Check(err == nil, "first NotifySet succeeds: %v", err)
	c.Check(len(statuses) == 1, "initial STATUS responses=%d want 1 (%+v)", len(statuses), statuses)
	if len(statuses) == 1 {
		st := statuses[0]
		c.Check(st.Name == "Other", "initial STATUS name=%q want Other", st.Name)
		c.Check(st.Messages == 1, "initial Other MESSAGES=%d want 1", st.Messages)
		c.Check(st.UidNext == 2, "initial Other UIDNEXT=%d want 2", st.UidNext)
		c.Check(st.UidValidity == 1, "initial Other UIDVALIDITY=%d want 1", st.UidValidity)
		c.Check(st.Unseen == 1, "initial Other UNSEEN=%d want 1", st.Unseen)
	}

	// Accumulated selected changes are processed before the tagged OK:
	// EXISTS 2 followed by the requested FETCH for UID7.
	expectExists(c, r.u, 2, "prefs SET catch-up")
	caught := expectFetch(c, r.u, 2, 7, []string{}, "prefs SET catch-up MessageNew")
	c.Check(caught != nil, "accumulated INBOX MessageNew projection delivered")

	// Failed SET 1: unsupported selector (PERSONAL) -> tagged BAD, prefs kept.
	badSelector := &commands.Notify{Groups: []*commands.NotifyGroup{
		{Selector: "PERSONAL", Events: []string{commands.NotifyEventMessageNew, commands.NotifyEventMessageExpunge}},
	}}
	reply, execErr := r.c.Execute(badSelector, nil)
	c.Check(execErr == nil, "invalid SET transport error=%v (want nil; tagged reply carries the rejection)", execErr)
	c.Check(reply != nil && reply.Type == imap.StatusRespBad,
		"unsupported PERSONAL selector rejected BAD, got %+v", reply)

	// Failed SET 2: unsupported MessageNew fetch attribute -> BAD.
	badFetch := &commands.Notify{Groups: []*commands.NotifyGroup{
		{
			Selector:      commands.NotifySelectorSelected,
			Events:        []string{commands.NotifyEventMessageNew, commands.NotifyEventMessageExpunge},
			NewFetchItems: []imap.FetchItem{imap.FetchItem("BODY")},
		},
	}}
	reply2, _ := r.c.Execute(badFetch, nil)
	c.Check(reply2 != nil && reply2.Type == imap.StatusRespBad,
		"unsupported BODY fetch attribute rejected BAD, got %+v", reply2)

	// Failed SET 3: FlagChange without the MessageNew/MessageExpunge pair -> BAD.
	badPair := &commands.Notify{Groups: []*commands.NotifyGroup{
		{Selector: commands.NotifySelectorSelected, Events: []string{commands.NotifyEventFlagChange}},
	}}
	reply3, _ := r.c.Execute(badPair, nil)
	c.Check(reply3 != nil && reply3.Type == imap.StatusRespBad,
		"FlagChange without the pair rejected BAD, got %+v", reply3)

	// The old preferences are still active: a new INBOX message (UID8, seq3)
	// is projected exactly as the first SET requested.
	if err := actor.c.Append("INBOX", nil, notifyDate(1700000300), notifyBody("inbox-after-failed-set")); err != nil {
		t.Fatalf("append after failed SET: %v", err)
	}
	expectExists(c, r.u, 3, "retained prefs after failed SET")
	expectFetch(c, r.u, 3, 8, []string{}, "retained prefs FETCH after failed SET")

	// NOTIFY NONE stops all further pushes.
	c.Check(r.c.NotifyNone() == nil, "NotifyNone succeeds")
	notifyDrain(r.u)
	if err := actor.c.Append("INBOX", nil, notifyDate(1700000400), notifyBody("inbox-after-none")); err != nil {
		t.Fatalf("append after NONE: %v", err)
	}
	if err := setup.c.Append("Other", nil, notifyDate(1700000401), notifyBody("other-after-none")); err != nil {
		t.Fatalf("append Other after NONE: %v", err)
	}
	expectNoUpdate(c, r.u, 400*time.Millisecond, "receiver after NOTIFY NONE")

	// A second receiver switches mailboxes while its subscription stays valid.
	r2 := h.connect()
	if _, err := r2.c.Select("INBOX", false); err != nil {
		t.Fatalf("r2 Select INBOX: %v", err)
	}
	notifyDrain(r2.u)
	_, err = r2.c.NotifySet(&client.NotifyPreferences{
		Selected: &client.NotifySelected{
			Events:        notifyAllEvents(),
			NewFetchItems: []imap.FetchItem{imap.FetchUid, imap.FetchFlags},
		},
		Mailboxes: &client.NotifyMailboxes{Names: []string{"Other"}, Events: notifyAllEvents()},
	})
	c.Check(err == nil, "r2 NotifySet: %v", err)

	// While r2 is on INBOX, a flag change on the seed (seq1 UID6) is pushed.
	if err := actor.c.Store(addNum(new(imap.SeqSet), 1), imap.AddFlags,
		[]interface{}{imap.FlaggedFlag}, nil); err != nil {
		t.Fatalf("flag seed before switch: %v", err)
	}
	expectFetch(c, r2.u, 1, 6, []string{imap.SeenFlag, imap.FlaggedFlag}, "r2 before mailbox switch")

	// r2 switches to Other: SELECTED now refers to Other. The MAILBOXES rule
	// for Other must not double or override the SELECTED projection.
	otherStatus, err := r2.c.Select("Other", false)
	if err != nil {
		t.Fatalf("r2 Select Other: %v", err)
	}
	c.Check(otherStatus.Messages == 2, "r2 selected Other MESSAGES=%d want 2", otherStatus.Messages)
	notifyDrain(r2.u)

	if err := setup.c.Append("Other", nil, notifyDate(1700000500), notifyBody("other-while-selected")); err != nil {
		t.Fatalf("append Other while r2 selected: %v", err)
	}
	expectExists(c, r2.u, 3, "r2 after switch to Other")
	expectFetch(c, r2.u, 3, 3, []string{}, "r2 SELECTED follows Other new message")

	// A dedicated client with Other selected drives the flag change so the
	// receiving r2 stays a pure NOTIFY subscriber.
	otherActor := h.connect()
	if _, err := otherActor.c.Select("Other", false); err != nil {
		t.Fatalf("otherActor Select Other: %v", err)
	}
	notifyDrain(otherActor.u)
	if err := otherActor.c.Store(addNum(new(imap.SeqSet), 1), imap.AddFlags,
		[]interface{}{imap.SeenFlag}, nil); err != nil {
		t.Fatalf("flag Other seq1: %v", err)
	}
	expectFetch(c, r2.u, 1, 1, []string{imap.SeenFlag}, "r2 SELECTED follows Other flag change")

	// INBOX changes no longer match r2's SELECTED (now Other) and r2 has no
	// MAILBOXES rule for INBOX, so they must not be pushed.
	if err := actor.c.Append("INBOX", nil, notifyDate(1700000600), notifyBody("inbox-while-r2-on-other")); err != nil {
		t.Fatalf("append INBOX while r2 on Other: %v", err)
	}
	expectNoUpdate(c, r2.u, 400*time.Millisecond, "r2 on Other ignores INBOX")

	// Switch back to INBOX: SELECTED follows again.
	if _, err := r2.c.Select("INBOX", false); err != nil {
		t.Fatalf("r2 Select back INBOX: %v", err)
	}
	notifyDrain(r2.u)
	// INBOX now has 5 messages: UID6 seq1, UID7 seq2, UID8 seq3, UID9 seq4,
	// UID10 seq5.
	if err := actor.c.Store(addNum(new(imap.SeqSet), 5), imap.AddFlags,
		[]interface{}{imap.DraftFlag}, nil); err != nil {
		t.Fatalf("flag INBOX seq5 after switch back: %v", err)
	}
	expectFetch(c, r2.u, 5, 10, []string{imap.DraftFlag}, "r2 SELECTED follows INBOX again")

	_ = r.c.Logout()
	_ = r2.c.Logout()
	_ = actor.c.Logout()
	_ = setup.c.Logout()
	_ = otherActor.c.Logout()
}

// TestNotifyProjection verifies one change reaching several connections with
// independent projections: two SELECTED receivers with different FETCH item
// requests and one MAILBOXES receiver, literal '*'/'%' names, ignored missing
// names, and snapshot isolation between events.
func TestNotifyProjection(t *testing.T) {
	taskcheck.Run(t, func(c *taskcheck.C) {
		h := newTCPNotifyHarness(t, c)
		notifyProjectionScenario(t, c, h)
	})
}

func notifyProjectionScenario(t *testing.T, c *taskcheck.C, h *notifyHarness) {
	setup := h.connect()
	for _, name := range []string{"Other", "Star*", "Pct%"} {
		if err := setup.c.Create(name); err != nil {
			t.Fatalf("create mailbox %q: %v", name, err)
		}
	}
	if err := setup.c.Append("Other", nil, notifyDate(1700000100), notifyBody("other-seed")); err != nil {
		t.Fatalf("seed Other: %v", err)
	}

	// Three receivers all keep INBOX selected.
	sa := h.connect()
	if _, err := sa.c.Select("INBOX", false); err != nil {
		t.Fatalf("sa Select: %v", err)
	}
	notifyDrain(sa.u)

	sb := h.connect()
	if _, err := sb.c.Select("INBOX", false); err != nil {
		t.Fatalf("sb Select: %v", err)
	}
	notifyDrain(sb.u)

	uo := h.connect()
	if _, err := uo.c.Select("INBOX", false); err != nil {
		t.Fatalf("uo Select: %v", err)
	}
	notifyDrain(uo.u)

	// sa requests UID+FLAGS for new messages.
	saStatus, err := sa.c.NotifySet(&client.NotifyPreferences{
		Selected: &client.NotifySelected{
			Events:        notifyAllEvents(),
			NewFetchItems: []imap.FetchItem{imap.FetchUid, imap.FetchFlags},
		},
	})
	c.Check(err == nil && len(saStatus) == 0, "sa SET without STATUS indicator: err=%v statuses=%d", err, len(saStatus))

	// sb requests UID only: its projection must differ from sa's.
	sbStatus, err := sb.c.NotifySet(&client.NotifyPreferences{
		Selected: &client.NotifySelected{
			Events:        notifyAllEvents(),
			NewFetchItems: []imap.FetchItem{imap.FetchUid},
		},
	})
	c.Check(err == nil && len(sbStatus) == 0, "sb SET without STATUS indicator: err=%v statuses=%d", err, len(sbStatus))

	// uo omits SELECTED entirely and watches exact names, including literal
	// wildcard characters and a name that does not exist at registration.
	uoStatus, err := uo.c.NotifySet(&client.NotifyPreferences{
		Status: true,
		Mailboxes: &client.NotifyMailboxes{
			Names:  []string{"Other", "Star*", "Pct%", "Ghost*Missing"},
			Events: notifyAllEvents(),
		},
	})
	c.Check(err == nil, "uo NotifySet: %v", err)
	c.Check(len(uoStatus) == 3, "uo initial STATUS count=%d want 3 (missing name ignored): %+v", len(uoStatus), uoStatus)

	statusByName := make(map[string]*imap.MailboxStatus)
	orderedNames := make([]string, 0, len(uoStatus))
	for _, st := range uoStatus {
		statusByName[st.Name] = st
		orderedNames = append(orderedNames, st.Name)
	}
	c.Check(sameStringSlice(orderedNames, []string{"Other", "Star*", "Pct%"}),
		"initial STATUS order/names=%v want [Other Star* Pct%%]", orderedNames)
	if st := statusByName["Other"]; st != nil {
		c.Check(st.Messages == 1 && st.UidNext == 2 && st.UidValidity == 1 && st.Unseen == 1,
			"initial Other status msgs=%d uidnext=%d uidvalidity=%d unseen=%d want 1/2/1/1",
			st.Messages, st.UidNext, st.UidValidity, st.Unseen)
	}
	for _, name := range []string{"Star*", "Pct%"} {
		st := statusByName[name]
		c.Check(st != nil && st.Messages == 0 && st.UidNext == 1 && st.UidValidity == 1 && st.Unseen == 0,
			"initial %s status=%+v want empty 0/1/1/0", name, st)
	}

	// The wildcard-looking names are real literal mailboxes, not patterns.
	literalStar, err := setup.c.Status("Star*", []imap.StatusItem{imap.StatusMessages, imap.StatusUidNext})
	c.Check(err == nil && literalStar != nil && literalStar.Name == "Star*" && literalStar.Messages == 0,
		"typed STATUS resolves literal Star* exactly: status=%+v err=%v", literalStar, err)
	literalPct, err := setup.c.Status("Pct%", []imap.StatusItem{imap.StatusMessages})
	c.Check(err == nil && literalPct != nil && literalPct.Name == "Pct%",
		"typed STATUS resolves literal Pct%% exactly: status=%+v err=%v", literalPct, err)

	// An actor drives the shared changes.
	actor := h.connect()
	if _, err := actor.c.Select("INBOX", false); err != nil {
		t.Fatalf("actor Select: %v", err)
	}
	notifyDrain(actor.u)
	otherActor := h.connect()
	if _, err := otherActor.c.Select("Other", false); err != nil {
		t.Fatalf("otherActor Select Other: %v", err)
	}
	notifyDrain(otherActor.u)

	// Change 1: new INBOX message (UID7, seq2). Both selected receivers get
	// the complete EXISTS+FETCH sequence with their own projection; uo gets
	// nothing because it has no SELECTED group.
	if err := actor.c.Append("INBOX", nil, notifyDate(1700000200), notifyBody("projection-inbox-new")); err != nil {
		t.Fatalf("actor append INBOX: %v", err)
	}
	expectExists(c, sa.u, 2, "sa change1 EXISTS")
	saNew := expectFetch(c, sa.u, 2, 7, []string{}, "sa change1 FETCH(UID,FLAGS)")
	expectExists(c, sb.u, 2, "sb change1 EXISTS")
	sbNew := expectFetch(c, sb.u, 2, 7, nil, "sb change1 FETCH(UID only)")
	c.Check(saNew != nil && saNew.Message != nil && saNew.Message.Flags != nil && len(saNew.Message.Flags) == 0,
		"sa projection requested FLAGS and received an empty FLAGS list: %+v", saNew)
	c.Check(sbNew != nil && sbNew.Message != nil && sbNew.Message.Flags == nil,
		"sb projection requested only UID and must not contain FLAGS: %+v", sbNew)
	expectNoUpdate(c, uo.u, 400*time.Millisecond, "uo without SELECTED ignores INBOX new message")

	// Change 2: flag change on UID7. Both selected receivers receive a UID+FLAGS
	// FETCH; the earlier event snapshots must remain unchanged.
	if err := actor.c.Store(addNum(new(imap.SeqSet), 2), imap.AddFlags,
		[]interface{}{imap.FlaggedFlag}, nil); err != nil {
		t.Fatalf("actor store flags: %v", err)
	}
	saFlag := expectFetch(c, sa.u, 2, 7, []string{imap.FlaggedFlag}, "sa change2 FlagChange")
	sbFlag := expectFetch(c, sb.u, 2, 7, []string{imap.FlaggedFlag}, "sb change2 FlagChange")
	c.Check(saFlag != nil && saFlag.Message != nil && saFlag.Message.SeqNum == 2, "sa flag event sequence")
	c.Check(sbFlag != nil && sbFlag.Message != nil && sbFlag.Message.SeqNum == 2, "sb flag event sequence")
	if saNew != nil && saNew.Message != nil {
		c.Check(len(saNew.Message.Flags) == 0, "earlier sa New FETCH flags polluted by later mutation: %v", saNew.Message.Flags)
	}
	if sbNew != nil && sbNew.Message != nil {
		c.Check(sbNew.Message.Flags == nil, "earlier sb New FETCH polluted by later mutation: %v", sbNew.Message.Flags)
	}
	expectNoUpdate(c, uo.u, 400*time.Millisecond, "uo ignores INBOX flag change without SELECTED")

	// Change 3: new message in Other (the unselected watched mailbox). uo gets
	// a named STATUS with MESSAGES/UIDNEXT; sa/sb are quiet.
	if err := setup.c.Append("Other", nil, notifyDate(1700000300), notifyBody("projection-other-new")); err != nil {
		t.Fatalf("setup append Other: %v", err)
	}
	otherNew := expectStatusUpdate(c, uo.u, "Other", "uo change3 Other STATUS")
	c.Check(otherNew != nil && otherNew.Status.Messages == 2 && otherNew.Status.UidNext == 3,
		"Other change STATUS messages=%d uidnext=%d want 2/3", func() uint32 {
			if otherNew == nil || otherNew.Status == nil {
				return 0
			}
			return otherNew.Status.Messages
		}(), func() uint32 {
			if otherNew == nil || otherNew.Status == nil {
				return 0
			}
			return otherNew.Status.UidNext
		}())
	expectNoUpdate(c, sa.u, 300*time.Millisecond, "sa quiet for Other change")
	expectNoUpdate(c, sb.u, 300*time.Millisecond, "sb quiet for Other change")

	// Change 4: flag change in Other marks its first message \Seen; uo's
	// FlagChange projection is a STATUS carrying the correct UNSEEN count.
	if err := otherActor.c.Store(addNum(new(imap.SeqSet), 1), imap.AddFlags,
		[]interface{}{imap.SeenFlag}, nil); err != nil {
		t.Fatalf("otherActor store seen: %v", err)
	}
	otherFlag := expectStatusUpdate(c, uo.u, "Other", "uo change4 Other FlagChange STATUS")
	c.Check(otherFlag != nil && otherFlag.Status.Unseen == 1,
		"Other FlagChange STATUS UNSEEN=%d want 1 (one of two messages now seen)",
		func() uint32 {
			if otherFlag == nil || otherFlag.Status == nil {
				return 999
			}
			return otherFlag.Status.Unseen
		}())

	_ = sa.c.Logout()
	_ = sb.c.Logout()
	_ = uo.c.Logout()
	_ = actor.c.Logout()
	_ = otherActor.c.Logout()
	_ = setup.c.Logout()
}

// TestNotifyMutations drives APPEND, STORE, COPY and EXPUNGE through typed
// client commands and asserts the notifications carry counts, UIDNEXT and
// message fields consistent with each change, including consecutive flag
// updates and sequence movement after an expunge, plus IDLE following the
// same preferences and NONE suppressing pushes while idling.
func TestNotifyMutations(t *testing.T) {
	taskcheck.Run(t, func(c *taskcheck.C) {
		h := newTCPNotifyHarness(t, c)
		notifyMutationsScenario(t, c, h)
	})
}

func notifyMutationsScenario(t *testing.T, c *taskcheck.C, h *notifyHarness) {
	r := h.connect()
	if _, err := r.c.Select("INBOX", false); err != nil {
		t.Fatalf("r Select: %v", err)
	}
	notifyDrain(r.u)
	_, err := r.c.NotifySet(&client.NotifyPreferences{
		Selected: &client.NotifySelected{
			Events:        notifyAllEvents(),
			NewFetchItems: []imap.FetchItem{imap.FetchUid, imap.FetchFlags},
		},
	})
	c.Check(err == nil, "r NotifySet: %v", err)

	actor := h.connect()
	if _, err := actor.c.Select("INBOX", false); err != nil {
		t.Fatalf("actor Select: %v", err)
	}
	notifyDrain(actor.u)
	if err := actor.c.Create("Dest"); err != nil {
		t.Fatalf("create Dest: %v", err)
	}

	// APPEND produces EXISTS then the requested FETCH with exact UID/sequence.
	if err := actor.c.Append("INBOX", nil, notifyDate(1700000100), notifyBody("mutation-append")); err != nil {
		t.Fatalf("APPEND: %v", err)
	}
	expectExists(c, r.u, 2, "mutation APPEND EXISTS")
	appendFetch := expectFetch(c, r.u, 2, 7, []string{}, "mutation APPEND FETCH")
	c.Check(appendFetch != nil, "APPEND notification fields delivered")

	// Consecutive STORE flag changes each carry the full current flag set.
	if err := actor.c.Store(addNum(new(imap.SeqSet), 2), imap.AddFlags,
		[]interface{}{imap.FlaggedFlag}, nil); err != nil {
		t.Fatalf("STORE +Flagged: %v", err)
	}
	expectFetch(c, r.u, 2, 7, []string{imap.FlaggedFlag}, "mutation flag change 1")

	if err := actor.c.Store(addNum(new(imap.SeqSet), 2), imap.AddFlags,
		[]interface{}{imap.DraftFlag}, nil); err != nil {
		t.Fatalf("STORE +Draft: %v", err)
	}
	expectFetch(c, r.u, 2, 7, []string{imap.FlaggedFlag, imap.DraftFlag}, "mutation flag change 2")

	if err := actor.c.Store(addNum(new(imap.SeqSet), 2), imap.FormatFlagsOp(imap.SetFlags, false),
		[]interface{}{imap.SeenFlag}, nil); err != nil {
		t.Fatalf("STORE FLAGS \\Seen: %v", err)
	}
	expectFetch(c, r.u, 2, 7, []string{imap.SeenFlag}, "mutation flag replace")

	// Mark the seed message (seq1 UID6) deleted and expunge it.
	if err := actor.c.Store(addNum(new(imap.SeqSet), 1), imap.AddFlags,
		[]interface{}{imap.DeletedFlag}, nil); err != nil {
		t.Fatalf("STORE +Deleted: %v", err)
	}
	expectFetch(c, r.u, 1, 6, []string{imap.SeenFlag, imap.DeletedFlag}, "mutation deleted flag")

	if err := actor.c.Expunge(nil); err != nil {
		t.Fatalf("EXPUNGE: %v", err)
	}
	expectExpunge(c, r.u, 1, "mutation EXPUNGE current seq")

	// Counts and UIDNEXT match the change: one message remains, UIDNEXT is
	// monotonic at 8 (UID7 was the highest allocated).
	inboxStatus, err := actor.c.Status("INBOX", []imap.StatusItem{
		imap.StatusMessages, imap.StatusUidNext, imap.StatusUidValidity,
	})
	c.Check(err == nil && inboxStatus != nil, "post-EXPUNGE STATUS error=%v", err)
	if inboxStatus != nil {
		c.Check(inboxStatus.Messages == 1, "post-EXPUNGE INBOX MESSAGES=%d want 1", inboxStatus.Messages)
		c.Check(inboxStatus.UidNext == 8, "post-EXPUNGE INBOX UIDNEXT=%d want 8", inboxStatus.UidNext)
		c.Check(inboxStatus.UidValidity == 1, "post-EXPUNGE UIDVALIDITY=%d want 1", inboxStatus.UidValidity)
	}

	// UID7 moved from sequence 2 to sequence 1 after the expunge; a UID STORE
	// on it must produce a FlagChange FETCH carrying the NEW current MSN.
	if err := actor.c.UidStore(addNum(new(imap.SeqSet), 7), imap.AddFlags,
		[]interface{}{imap.AnsweredFlag}, nil); err != nil {
		t.Fatalf("UID STORE after expunge: %v", err)
	}
	moved := expectFetch(c, r.u, 1, 7, []string{imap.SeenFlag, imap.AnsweredFlag}, "sequence shift after EXPUNGE")
	c.Check(moved != nil && moved.Message != nil && moved.Message.SeqNum == 1,
		"post-expunge flag event reports moved sequence 1, got %+v", moved)

	// COPY into Dest is projected to a separate MAILBOXES receiver as STATUS.
	u := h.connect()
	if _, err := u.c.Select("INBOX", false); err != nil {
		t.Fatalf("u Select: %v", err)
	}
	notifyDrain(u.u)
	destInitial, err := u.c.NotifySet(&client.NotifyPreferences{
		Status:    true,
		Mailboxes: &client.NotifyMailboxes{Names: []string{"Dest"}, Events: notifyAllEvents()},
	})
	c.Check(err == nil, "u NotifySet Dest: %v", err)
	c.Check(len(destInitial) == 1 && destInitial[0].Name == "Dest" &&
		destInitial[0].Messages == 0 && destInitial[0].UidNext == 1 && destInitial[0].UidValidity == 1,
		"initial Dest STATUS=%+v want empty 0/1/1", destInitial)

	if err := actor.c.Copy(addNum(new(imap.SeqSet), 1), "Dest"); err != nil {
		t.Fatalf("COPY to Dest: %v", err)
	}
	destUpdate := expectStatusUpdate(c, u.u, "Dest", "mutation COPY Dest STATUS")
	// A change-time STATUS for a non-selected mailbox carries MESSAGES and
	// UIDNEXT; UIDVALIDITY is part of the SET-time initial STATUS and the
	// explicit STATUS command below.
	c.Check(destUpdate != nil && destUpdate.Status.Messages == 1 && destUpdate.Status.UidNext == 2,
		"Dest after COPY change STATUS=%+v want MESSAGES1 UIDNEXT2",
		func() *imap.MailboxStatus {
			if destUpdate == nil {
				return nil
			}
			return destUpdate.Status
		}())
	destStatus, err := actor.c.Status("Dest", []imap.StatusItem{
		imap.StatusMessages, imap.StatusUidNext, imap.StatusUidValidity,
	})
	c.Check(err == nil && destStatus != nil && destStatus.Messages == 1 &&
		destStatus.UidNext == 2 && destStatus.UidValidity == 1,
		"typed STATUS Dest after COPY: %+v err=%v", destStatus, err)

	// The selected receiver r only watches INBOX and must not see the COPY
	// landing in Dest.
	expectNoUpdate(c, r.u, 300*time.Millisecond, "r quiet for COPY into Dest")

	// IDLE follows the same NOTIFY preferences: while Idle is in flight, the
	// append event is delivered through the unilateral path.
	i := h.connect()
	if _, err := i.c.Select("INBOX", false); err != nil {
		t.Fatalf("i Select: %v", err)
	}
	notifyDrain(i.u)
	_, err = i.c.NotifySet(&client.NotifyPreferences{
		Selected: &client.NotifySelected{
			Events:        notifyAllEvents(),
			NewFetchItems: []imap.FetchItem{imap.FetchUid, imap.FetchFlags},
		},
	})
	c.Check(err == nil, "i NotifySet: %v", err)

	stopIdle := make(chan struct{})
	idleDone := make(chan error, 1)
	go func() {
		idleDone <- i.c.Idle(stopIdle, &client.IdleOptions{LogoutTimeout: -1})
	}()

	if err := actor.c.Append("INBOX", nil, notifyDate(1700000700), notifyBody("mutation-idle-new")); err != nil {
		t.Fatalf("APPEND during IDLE: %v", err)
	}
	expectExists(c, i.u, 2, "IDLE INBOX EXISTS")
	expectFetch(c, i.u, 2, 8, []string{}, "IDLE INBOX FETCH")

	close(stopIdle)
	select {
	case idleErr := <-idleDone:
		c.Check(idleErr == nil, "IDLE returns cleanly after DONE: %v", idleErr)
	case <-time.After(10 * time.Second):
		c.Check(false, "IDLE did not return after stop channel closed")
	}

	// NOTIFY NONE also takes effect while IDLE is active.
	c.Check(i.c.NotifyNone() == nil, "i NotifyNone before second IDLE")
	stopIdle2 := make(chan struct{})
	idleDone2 := make(chan error, 1)
	go func() {
		idleDone2 <- i.c.Idle(stopIdle2, &client.IdleOptions{LogoutTimeout: -1})
	}()
	if err := actor.c.Append("INBOX", nil, notifyDate(1700000800), notifyBody("mutation-idle-after-none")); err != nil {
		t.Fatalf("APPEND during second IDLE: %v", err)
	}
	expectNoUpdate(c, i.u, 500*time.Millisecond, "IDLE after NOTIFY NONE")
	close(stopIdle2)
	select {
	case idleErr := <-idleDone2:
		c.Check(idleErr == nil, "second IDLE returns cleanly after DONE: %v", idleErr)
	case <-time.After(10 * time.Second):
		c.Check(false, "second IDLE did not return after stop channel closed")
	}

	_ = r.c.Logout()
	_ = actor.c.Logout()
	_ = u.c.Logout()
	_ = i.c.Logout()
}
