package imapmemserver_test

import (
	"errors"
	"fmt"
	"net"
	"reflect"
	"strings"
	"sync"
	"testing"
	"time"

	"github.com/emersion/go-imap/v2"
	"github.com/emersion/go-imap/v2/imapclient"
	"github.com/emersion/go-imap/v2/imapserver"
	"github.com/emersion/go-imap/v2/imapserver/imapmemserver"
	"github.com/emersion/go-imap/v2/task_support/taskcheck"
)

const (
	threadTestUser = "demo"
	threadTestPass = "local"
)

// pipeListener serves a single in-memory connection.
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

func (p *pipeListener) Close() error {
	p.closeOnce.Do(func() { close(p.done) })
	return nil
}

func (p *pipeListener) Addr() net.Addr { return pipeAddr("memory") }

type pipeAddr string

func (a pipeAddr) Network() string { return "pipe" }
func (a pipeAddr) String() string  { return string(a) }

// newTestClient starts an in-memory server advertising (or not) THREAD.
func newTestClient(t *testing.T, advertiseThread bool) *imapclient.Client {
	t.Helper()

	user := imapmemserver.NewUser(threadTestUser, threadTestPass)
	if err := user.Create("INBOX", nil); err != nil {
		t.Fatalf("Create(INBOX) = %v", err)
	}
	mem := imapmemserver.New()
	mem.AddUser(user)

	caps := imap.CapSet{imap.CapIMAP4rev1: {}}
	if advertiseThread {
		caps[imap.CapThreadReferences] = struct{}{}
	}

	server := imapserver.New(&imapserver.Options{
		InsecureAuth: true,
		Caps:         caps,
		NewSession: func(*imapserver.Conn) (imapserver.Session, *imapserver.GreetingData, error) {
			return mem.NewSession(), nil, nil
		},
	})

	clientConn, serverConn := net.Pipe()
	ln := &pipeListener{conn: serverConn, done: make(chan struct{})}
	go func() { _ = server.Serve(ln) }()
	t.Cleanup(func() {
		_ = clientConn.Close()
		_ = server.Close()
	})

	c := imapclient.New(clientConn, nil)
	t.Cleanup(func() { _ = c.Close() })

	if err := c.WaitGreeting(); err != nil {
		t.Fatalf("WaitGreeting() = %v", err)
	}
	if err := c.Login(threadTestUser, threadTestPass).Wait(); err != nil {
		t.Fatalf("Login() = %v", err)
	}
	return c
}

// messageSpec describes a message to append to the test mailbox.
type messageSpec struct {
	id        string
	subject   string
	refs      string
	inReplyTo string
	date      string    // Date header value; empty means none
	internal  time.Time // INTERNALDATE
	group     string    // value of the X-Group header
}

func (spec messageSpec) raw() []byte {
	var b strings.Builder
	if spec.id != "" {
		fmt.Fprintf(&b, "Message-Id: %s\r\n", spec.id)
	}
	if spec.subject != "" {
		fmt.Fprintf(&b, "Subject: %s\r\n", spec.subject)
	}
	if spec.refs != "" {
		fmt.Fprintf(&b, "References: %s\r\n", spec.refs)
	}
	if spec.inReplyTo != "" {
		fmt.Fprintf(&b, "In-Reply-To: %s\r\n", spec.inReplyTo)
	}
	if spec.date != "" {
		fmt.Fprintf(&b, "Date: %s\r\n", spec.date)
	}
	if spec.group != "" {
		fmt.Fprintf(&b, "X-Group: %s\r\n", spec.group)
	}
	b.WriteString("\r\n")
	b.WriteString("body\r\n")
	return []byte(b.String())
}

func appendMessages(t *testing.T, c *imapclient.Client, specs []messageSpec) {
	t.Helper()
	for i, spec := range specs {
		raw := spec.raw()
		opts := &imap.AppendOptions{}
		if !spec.internal.IsZero() {
			opts.Time = spec.internal
		}
		cmd := c.Append("INBOX", int64(len(raw)), opts)
		if _, err := cmd.Write(raw); err != nil {
			t.Fatalf("appending message %d: Write() = %v", i, err)
		}
		if err := cmd.Close(); err != nil {
			t.Fatalf("appending message %d: Close() = %v", i, err)
		}
		if _, err := cmd.Wait(); err != nil {
			t.Fatalf("appending message %d: Wait() = %v", i, err)
		}
	}
}

func selectInbox(t *testing.T, c *imapclient.Client) {
	t.Helper()
	if _, err := c.Select("INBOX", nil).Wait(); err != nil {
		t.Fatalf("Select(INBOX) = %v", err)
	}
}

func allUIDs(t *testing.T, c *imapclient.Client) []imap.UID {
	t.Helper()
	data, err := c.UIDSearch(&imap.SearchCriteria{}, nil).Wait()
	if err != nil {
		t.Fatalf("UIDSearch(ALL) = %v", err)
	}
	return data.AllUIDs()
}

// expectedNode mirrors imapclient.ThreadData but contains message indexes.
type expectedNode struct {
	chain []int
	subs  []expectedNode
}

func (n expectedNode) toData(num func(int) uint32) imapclient.ThreadData {
	var data imapclient.ThreadData
	if len(n.chain) > 0 {
		data.Chain = make([]uint32, len(n.chain))
		for i, idx := range n.chain {
			data.Chain[i] = num(idx)
		}
	}
	for _, sub := range n.subs {
		data.SubThreads = append(data.SubThreads, sub.toData(num))
	}
	return data
}

func expectedData(nodes []expectedNode, num func(int) uint32) []imapclient.ThreadData {
	var l []imapclient.ThreadData
	for _, n := range nodes {
		l = append(l, n.toData(num))
	}
	return l
}

func flattenThreads(threads []imapclient.ThreadData, out *[]uint32) {
	for _, td := range threads {
		*out = append(*out, td.Chain...)
		flattenThreads(td.SubThreads, out)
	}
}

func numSetEqual(nums []uint32, want map[uint32]bool) bool {
	if len(nums) != len(want) {
		return false
	}
	seen := make(map[uint32]bool)
	for _, n := range nums {
		if !want[n] || seen[n] {
			return false
		}
		seen[n] = true
	}
	return true
}

// runThreadScenario appends messages, selects INBOX, runs both THREAD and UID
// THREAD with criteria, and verifies both against the explicit expected tree.
// matched is the set of message indexes that the SEARCH criteria should match.
func runThreadScenario(t *testing.T, check taskcheck.Check, name string, specs []messageSpec, criteria *imap.SearchCriteria, matched []int, want []expectedNode, seqOf func(int) uint32) {
	t.Helper()

	c := newTestClient(t, true)
	appendMessages(t, c, specs)
	selectInbox(t, c)

	uids := allUIDs(t, c)
	if len(uids) != len(specs) {
		check(false, fmt.Sprintf("%s: got %d UIDs, want %d", name, len(uids), len(specs)))
		return
	}
	if seqOf == nil {
		seqOf = func(idx int) uint32 { return uint32(idx) + 1 }
	}
	uidOf := func(idx int) uint32 { return uint32(uids[idx]) }

	seqThreads, err := c.Thread(&imapclient.ThreadOptions{
		Algorithm:      imap.ThreadReferences,
		SearchCriteria: criteria,
	}).Wait()
	if err != nil {
		check(false, fmt.Sprintf("%s: THREAD = %v", name, err))
		return
	}
	uidThreads, err := c.UIDThread(&imapclient.ThreadOptions{
		Algorithm:      imap.ThreadReferences,
		SearchCriteria: criteria,
	}).Wait()
	if err != nil {
		check(false, fmt.Sprintf("%s: UID THREAD = %v", name, err))
		return
	}

	wantSeq := expectedData(want, seqOf)
	wantUID := expectedData(want, uidOf)

	if !reflect.DeepEqual(seqThreads, wantSeq) {
		check(false, fmt.Sprintf("%s: THREAD topology mismatch\n got: %s\nwant: %s", name, formatThreads(seqThreads), formatThreads(wantSeq)))
	} else {
		check(true, name+": THREAD topology matches expected tree")
	}
	if !reflect.DeepEqual(uidThreads, wantUID) {
		check(false, fmt.Sprintf("%s: UID THREAD topology mismatch\n got: %s\nwant: %s", name, formatThreads(uidThreads), formatThreads(wantUID)))
	} else {
		check(true, name+": UID THREAD topology matches expected tree")
	}

	// Every matched message must appear exactly once.
	var gotSeq []uint32
	flattenThreads(seqThreads, &gotSeq)
	wantSet := make(map[uint32]bool)
	for _, idx := range matched {
		wantSet[seqOf(idx)] = true
	}
	if !numSetEqual(gotSeq, wantSet) {
		check(false, fmt.Sprintf("%s: THREAD numbers = %v, want exactly %v", name, gotSeq, wantSet))
	} else {
		check(true, name+": all matched messages appear exactly once with no fabricated numbers")
	}

	var gotUID []uint32
	flattenThreads(uidThreads, &gotUID)
	wantUIDSet := make(map[uint32]bool)
	for _, idx := range matched {
		wantUIDSet[uidOf(idx)] = true
	}
	if !numSetEqual(gotUID, wantUIDSet) {
		check(false, fmt.Sprintf("%s: UID THREAD numbers = %v, want exactly %v", name, gotUID, wantUIDSet))
	} else {
		check(true, name+": UID THREAD numbers match matched UIDs")
	}
}

func formatThreads(threads []imapclient.ThreadData) string {
	var b strings.Builder
	var write func(td imapclient.ThreadData)
	write = func(td imapclient.ThreadData) {
		b.WriteString("(")
		for i, n := range td.Chain {
			if i > 0 {
				b.WriteString(" ")
			}
			fmt.Fprintf(&b, "%d", n)
		}
		for _, sub := range td.SubThreads {
			b.WriteString(" ")
			write(sub)
		}
		b.WriteString(")")
	}
	for _, td := range threads {
		write(td)
	}
	if b.Len() == 0 {
		return "<empty>"
	}
	return b.String()
}

func TestReferencesThreadServer(t *testing.T) {
	// Reset internal dates so absolute values are deterministic.
	base := time.Date(2030, 1, 1, 0, 0, 0, 0, time.UTC)
	at := func(minutes int) time.Time { return base.Add(time.Duration(minutes) * time.Minute) }
	dateHeader := func(minutes int) string {
		return at(minutes).Format("Mon, 02 Jan 2006 15:04:05 -0700")
	}

	taskcheck.Run(t, func(check taskcheck.Check) {
		t.Run("capability-and-protocol-errors", func(t *testing.T) {
			testCapabilityAndProtocolErrors(t, check)
		})

		t.Run("missing-ancestor-branching", func(t *testing.T) {
			c := newTestClient(t, true)
			specs := []messageSpec{
				{id: "<m1@example.test>", subject: "Topic", refs: "<ghost@example.test>", date: dateHeader(0)},
				{id: "<m2@example.test>", subject: "Re: Topic", refs: "<ghost@example.test>", date: dateHeader(10)},
			}
			appendMessages(t, c, specs)
			selectInbox(t, c)

			want := []expectedNode{{subs: []expectedNode{{chain: []int{0}}, {chain: []int{1}}}}}
			runThreadScenario(t, check, "missing-ancestor", specs, &imap.SearchCriteria{}, []int{0, 1}, want, nil)
		})

		t.Run("duplicate-and-quoted-ids", func(t *testing.T) {
			// The reference uses a quoted local part with a quoted-pair; after
			// normalization it matches the unquoted Message-ID. The duplicate
			// ID is owned only by the lowest sequence-numbered message; the
			// later duplicate stays a separate message.
			specs := []messageSpec{
				{id: "<dup.x@example.test>", subject: "Dup", date: dateHeader(0)},
				{id: "<dup.x@example.test>", subject: "Re: Dup", date: dateHeader(10)},
				{id: "<third@example.test>", subject: "Re: Dup", refs: `<"dup\.x"@example.test>`, date: dateHeader(20)},
			}
			// Message 0 owns the ID; message 2 is attached to it as a reply.
			// Message 1 (duplicate ID) remains a separate root but shares the
			// base subject and is merged as a sibling child of message 0.
			want := []expectedNode{{chain: []int{0}, subs: []expectedNode{{chain: []int{1}}, {chain: []int{2}}}}}
			runThreadScenario(t, check, "duplicate-quoted-ids", specs, &imap.SearchCriteria{}, []int{0, 1, 2}, want, nil)
		})

		t.Run("subject-table-replacement", func(t *testing.T) {
			// A reply appears first, the original second. The subject table
			// must replace the reply with the non-reply, so the original
			// becomes the root.
			specs := []messageSpec{
				{id: "<st-reply@example.test>", subject: "Re: Budget", date: dateHeader(10)},
				{id: "<st-root@example.test>", subject: "Budget", date: dateHeader(0)},
			}
			want := []expectedNode{{chain: []int{1, 0}}}
			runThreadScenario(t, check, "subject-table-replacement", specs, &imap.SearchCriteria{}, []int{0, 1}, want, nil)
		})

		t.Run("mutual-references", func(t *testing.T) {
			specs := []messageSpec{
				{id: "<loop-a@example.test>", subject: "Loop A", refs: "<loop-b@example.test>", date: dateHeader(0)},
				{id: "<loop-b@example.test>", subject: "Re: Loop A", refs: "<loop-a@example.test>", date: dateHeader(10)},
			}
			want := []expectedNode{{chain: []int{1, 0}}}
			runThreadScenario(t, check, "mutual-references", specs, &imap.SearchCriteria{}, []int{0, 1}, want, nil)
		})

		t.Run("truncated-references-reparent", func(t *testing.T) {
			specs := []messageSpec{
				{id: "<t-a@example.test>", subject: "Topic", date: dateHeader(0)},
				{id: "<t-c@example.test>", subject: "Re: Topic", refs: "<t-x@example.test> <t-b@example.test>", date: dateHeader(20)},
				{id: "<t-b@example.test>", subject: "Re: Topic", refs: "<t-a@example.test>", date: dateHeader(10)},
			}
			// b (index 2) must be reparented from the intermediate reference
			// chain to its real parent a (index 0). The dummy x is pruned.
			want := []expectedNode{{chain: []int{0, 2, 1}}}
			runThreadScenario(t, check, "truncated-references", specs, &imap.SearchCriteria{}, []int{0, 1, 2}, want, nil)
		})

		t.Run("in-reply-to-fallback", func(t *testing.T) {
			// Only In-Reply-To is present: its first valid ID is the parent.
			specs := []messageSpec{
				{id: "<ir-a@example.test>", subject: "Topic", date: dateHeader(0)},
				{id: "<ir-b@example.test>", subject: "Re: Topic", inReplyTo: "<ir-a@example.test>", date: dateHeader(10)},
			}
			want := []expectedNode{{chain: []int{0, 1}}}
			runThreadScenario(t, check, "in-reply-to-fallback", specs, &imap.SearchCriteria{}, []int{0, 1}, want, nil)
		})

		t.Run("subject-merge-reply-identity", func(t *testing.T) {
			specs := []messageSpec{
				{id: "<s-a@example.test>", subject: "Topic", date: dateHeader(0)},
				{id: "<s-b@example.test>", subject: "Re: Topic", date: dateHeader(10)},
			}
			want := []expectedNode{{chain: []int{0, 1}}}
			runThreadScenario(t, check, "subject-merge", specs, &imap.SearchCriteria{}, []int{0, 1}, want, nil)
		})

		t.Run("subject-merge-reversed-insertion", func(t *testing.T) {
			// Same logical conversation, but the reply is appended first. The
			// non-reply must still become the root.
			specs := []messageSpec{
				{id: "<r-b@example.test>", subject: "Re: Topic", date: dateHeader(10)},
				{id: "<r-a@example.test>", subject: "Topic", date: dateHeader(0)},
			}
			// Message index 1 (the original) is the root; index 0 is its child.
			want := []expectedNode{{chain: []int{1, 0}}}
			runThreadScenario(t, check, "subject-merge-reversed", specs, &imap.SearchCriteria{}, []int{0, 1}, want, nil)
		})

		t.Run("encoded-word-and-forward", func(t *testing.T) {
			specs := []messageSpec{
				{id: "<e-a@example.test>", subject: "Status", date: dateHeader(0)},
				{id: "<e-b@example.test>", subject: "=?utf-8?q?Re=3A_Status?=", date: dateHeader(10)},
				{id: "<e-c@example.test>", subject: "[fwd: Status]", date: dateHeader(20)},
			}
			want := []expectedNode{{chain: []int{0}, subs: []expectedNode{{chain: []int{1}}, {chain: []int{2}}}}}
			runThreadScenario(t, check, "encoded-word-forward", specs, &imap.SearchCriteria{}, []int{0, 1, 2}, want, nil)
		})

		t.Run("filtered-ancestors", func(t *testing.T) {
			specs := []messageSpec{
				{id: "<f-a@example.test>", subject: "Topic", date: dateHeader(0), group: "skip"},
				{id: "<f-b@example.test>", subject: "Re: Topic", refs: "<f-a@example.test>", date: dateHeader(10), group: "keep"},
				{id: "<f-c@example.test>", subject: "Re: Topic", refs: "<f-a@example.test> <f-b@example.test>", date: dateHeader(20), group: "keep"},
			}
			criteria := &imap.SearchCriteria{
				Header: []imap.SearchCriteriaHeaderField{{Key: "X-Group", Value: "keep"}},
			}
			// a is filtered out but referenced: it becomes a missing ancestor
			// and is pruned, promoting b; c stays b's child.
			want := []expectedNode{{chain: []int{1, 2}}}
			runThreadScenario(t, check, "filtered-ancestors", specs, criteria, []int{1, 2}, want, nil)
		})

		t.Run("date-fallback-to-internaldate", func(t *testing.T) {
			specs := []messageSpec{
				{id: "<d-a@example.test>", subject: "Later", date: "not a valid date", internal: at(30)},
				{id: "<d-b@example.test>", subject: "Earlier", internal: at(0)},
			}
			// Neither message has a parsable Date; ordering falls back to
			// INTERNALDATE. The earlier message (index 1) sorts first.
			want := []expectedNode{{chain: []int{1}}, {chain: []int{0}}}
			runThreadScenario(t, check, "date-fallback", specs, &imap.SearchCriteria{}, []int{0, 1}, want, nil)
		})

		t.Run("delete-seq-uid-divergence", func(t *testing.T) {
			specs := []messageSpec{
				{id: "<del-o@example.test>", subject: "Other", date: dateHeader(0)},
				{id: "<del-a@example.test>", subject: "Thread", date: dateHeader(10)},
				{id: "<del-b@example.test>", subject: "Re: Thread", refs: "<del-a@example.test>", date: dateHeader(20)},
				{id: "<del-c@example.test>", subject: "Re: Thread", refs: "<del-a@example.test> <del-b@example.test>", date: dateHeader(30)},
			}
			c := newTestClient(t, true)
			appendMessages(t, c, specs)
			selectInbox(t, c)

			// Delete the first, unrelated message.
			if err := c.Store(imap.SeqSetNum(1), &imap.StoreFlags{
				Op:    imap.StoreFlagsAdd,
				Flags: []imap.Flag{imap.FlagDeleted},
			}, nil).Close(); err != nil {
				t.Fatalf("Store(\\Deleted) = %v", err)
			}
			if _, err := c.Expunge().Collect(); err != nil {
				t.Fatalf("Expunge() = %v", err)
			}

			uids := allUIDs(t, c)
			if len(uids) != 3 {
				t.Fatalf("got %d UIDs after expunge, want 3", len(uids))
			}
			// Remaining messages are original indexes 1, 2, 3 at sequence
			// numbers 1, 2, 3 and UIDs 2, 3, 4.
			seqOf := func(idx int) uint32 { return uint32(idx) } // idx-1
			uidOf := func(idx int) uint32 { return uint32(uids[idx-1]) }
			// Build expected trees separately for seq and UID numbering.
			wantSeq := expectedData([]expectedNode{{chain: []int{1, 2, 3}}}, func(idx int) uint32 { return seqOf(idx) })
			wantUID := expectedData([]expectedNode{{chain: []int{1, 2, 3}}}, uidOf)

			seqThreads, err := c.Thread(&imapclient.ThreadOptions{Algorithm: imap.ThreadReferences, SearchCriteria: &imap.SearchCriteria{}}).Wait()
			if err != nil {
				t.Fatalf("THREAD = %v", err)
			}
			uidThreads, err := c.UIDThread(&imapclient.ThreadOptions{Algorithm: imap.ThreadReferences, SearchCriteria: &imap.SearchCriteria{}}).Wait()
			if err != nil {
				t.Fatalf("UID THREAD = %v", err)
			}

			if !reflect.DeepEqual(seqThreads, wantSeq) {
				check(false, fmt.Sprintf("delete-seq-uid: THREAD got %s want %s", formatThreads(seqThreads), formatThreads(wantSeq)))
			} else {
				check(true, "delete-seq-uid: THREAD uses post-expunge sequence numbers")
			}
			if !reflect.DeepEqual(uidThreads, wantUID) {
				check(false, fmt.Sprintf("delete-seq-uid: UID THREAD got %s want %s", formatThreads(uidThreads), formatThreads(wantUID)))
			} else {
				check(true, "delete-seq-uid: UID THREAD uses stable UIDs")
			}

			var seqNums, uidNums []uint32
			flattenThreads(seqThreads, &seqNums)
			flattenThreads(uidThreads, &uidNums)
			if !reflect.DeepEqual(seqNums, []uint32{1, 2, 3}) || !reflect.DeepEqual(uidNums, []uint32{2, 3, 4}) {
				check(false, fmt.Sprintf("delete-seq-uid: seq=%v uid=%v, want seq=[1 2 3] uid=[2 3 4]", seqNums, uidNums))
			} else {
				check(true, "delete-seq-uid: sequence numbers and UIDs differ as expected after EXPUNGE")
			}

			// All three matched messages appear exactly once.
			if len(seqNums) != 3 || len(uidNums) != 3 {
				check(false, fmt.Sprintf("delete-seq-uid: expected 3 messages, got seq=%d uid=%d", len(seqNums), len(uidNums)))
			} else {
				check(true, "delete-seq-uid: every remaining message appears exactly once")
			}
		})
	})
}

func testCapabilityAndProtocolErrors(t *testing.T, check taskcheck.Check) {
	t.Helper()

	c := newTestClient(t, true)
	caps, err := c.Capability().Wait()
	if err != nil {
		check(false, fmt.Sprintf("CAPABILITY = %v", err))
	} else if !caps.Has(imap.CapThreadReferences) {
		check(false, "THREAD=REFERENCES is not advertised even though the backend supports it")
	} else {
		check(true, "THREAD=REFERENCES is advertised when both configuration and backend allow it")
	}

	// THREAD must be rejected when no mailbox is selected, and the connection
	// must remain usable afterwards.
	_, err = c.Thread(&imapclient.ThreadOptions{
		Algorithm:      imap.ThreadReferences,
		SearchCriteria: &imap.SearchCriteria{},
	}).Wait()
	var imapErr *imap.Error
	if !errors.As(err, &imapErr) || imapErr.Type != imap.StatusResponseTypeBad {
		check(false, fmt.Sprintf("THREAD before SELECT: got %v, want BAD", err))
	} else {
		check(true, "THREAD before SELECT is rejected")
	}
	if err := c.Noop().Wait(); err != nil {
		check(false, fmt.Sprintf("NOOP after rejected THREAD = %v", err))
	} else {
		check(true, "connection still works after a rejected THREAD")
	}

	selectInbox(t, c)

	// ORDEREDSUBJECT is a protocol error.
	_, err = c.Thread(&imapclient.ThreadOptions{
		Algorithm:      imap.ThreadOrderedSubject,
		SearchCriteria: &imap.SearchCriteria{},
	}).Wait()
	if !errors.As(err, &imapErr) || imapErr.Type != imap.StatusResponseTypeBad {
		check(false, fmt.Sprintf("THREAD ORDEREDSUBJECT: got %v, want BAD", err))
	} else {
		check(true, "THREAD ORDEREDSUBJECT returns a protocol error")
	}

	// Unknown algorithm is a protocol error.
	_, err = c.Thread(&imapclient.ThreadOptions{
		Algorithm:      imap.ThreadAlgorithm("X-UNKNOWN"),
		SearchCriteria: &imap.SearchCriteria{},
	}).Wait()
	if !errors.As(err, &imapErr) || imapErr.Type != imap.StatusResponseTypeBad {
		check(false, fmt.Sprintf("THREAD unknown algorithm: got %v, want BAD", err))
	} else {
		check(true, "THREAD with an unknown algorithm returns a protocol error")
	}

	// Unsupported charset is rejected with BADCHARSET.
	_, err = c.Thread(&imapclient.ThreadOptions{
		Algorithm:      imap.ThreadReferences,
		SearchCriteria: &imap.SearchCriteria{},
		Charset:        "ISO-8859-1",
	}).Wait()
	if !errors.As(err, &imapErr) || imapErr.Type != imap.StatusResponseTypeNo || imapErr.Code != imap.ResponseCodeBadCharset {
		check(false, fmt.Sprintf("THREAD bad charset: got %v, want NO [BADCHARSET]", err))
	} else {
		check(true, "THREAD with an unsupported charset returns NO [BADCHARSET]")
	}

	// An empty match must still produce a well-formed (empty) THREAD response.
	empty, err := c.Thread(&imapclient.ThreadOptions{
		Algorithm: imap.ThreadReferences,
		SearchCriteria: &imap.SearchCriteria{
			Header: []imap.SearchCriteriaHeaderField{{Key: "X-Group", Value: "does-not-exist"}},
		},
	}).Wait()
	if err != nil {
		check(false, fmt.Sprintf("THREAD with no matches = %v", err))
	} else if len(empty) != 0 {
		check(false, fmt.Sprintf("THREAD with no matches returned %s, want empty", formatThreads(empty)))
	} else {
		check(true, "an empty matched set returns an empty THREAD response")
	}

	// Connection continues after all of the above errors.
	if err := c.Noop().Wait(); err != nil {
		check(false, fmt.Sprintf("NOOP after several failed THREADs = %v", err))
	} else {
		check(true, "connection continues to serve ordinary commands after THREAD failures")
	}
}
