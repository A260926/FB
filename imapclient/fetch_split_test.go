package imapclient_test

import (
	"bytes"
	"fmt"
	"io"
	"net"
	"reflect"
	"strings"
	"sync"
	"testing"
	"time"

	"github.com/emersion/go-imap/v2"
	"github.com/emersion/go-imap/v2/imapclient"
)

// buildFetchCapture assembles a server capture: greeting, three FETCH
// responses with tricky contents (literals split-sensitive prefixes, fake
// protocol text inside bodies, non-ASCII, NILs) and a tagged completion.
func buildFetchCapture() []byte {
	body1 := "From: a@example.org\r\n\r\nT1 OK this is not a tagged response\r\n" +
		"* 99 FETCH (BODY[] {5}\r\nnot a literal either\r\n" +
		"{12345}\r\n((nested parens))\r\n" +
		strings.Repeat("line with \r\n CRLF and {7} braces\r\n", 40) +
		"非 ASCII 内容：你好，世界。\r\n" +
		string([]byte{0x00, 0x01, 0xff, 0xfe}) +
		strings.Repeat("tail", 100)
	hdr1 := "From: a@example.org\r\nTo: b@example.net\r\nSubject: hi\r\n\r\n"
	body2 := ""
	hdr2 := "X-Empty: yes\r\n\r\n"
	body3 := strings.Repeat("just text. ", 500)
	lit := func(s string) string {
		return fmt.Sprintf("{%d}\r\n%s", len(s), s)
	}
	env1 := `("Wed, 4 Dec 2024 10:00:00 +0800 (CST)" ` + lit("subj literal") +
		` (("Alice & Co" NIL "alice" "example.com")) ` +
		`((` + lit("群  啊哦") + ` NIL "bob" "example.org") ("Bob" NIL "bob" "example.org")) ` +
		`NIL NIL NIL NIL "<irt@x>" "<mid.1@mx>")`
	var b strings.Builder
	b.WriteString("* OK [CAPABILITY IMAP4rev1 LITERAL+] ready\r\n")
	fmt.Fprintf(&b, "* 1 FETCH (UID 101 FLAGS (\\Seen \\Flagged custom-flag) ENVELOPE %s INTERNALDATE \" 4-Dec-2024 10:00:00 +0800\" RFC822.SIZE 12345 MODSEQ (999) BODY[] {%d}\r\n%s BODY[HEADER] {%d}\r\n%s)\r\n",
		env1, len(body1), body1, len(hdr1), hdr1)
	fmt.Fprintf(&b, "* 2 FETCH (UID 102 FLAGS () ENVELOPE (NIL NIL NIL NIL NIL NIL NIL NIL NIL NIL) BODY[] {%d}\r\n%s BODY[HEADER] {%d}\r\n%s)\r\n",
		len(body2), body2, len(hdr2), hdr2)
	fmt.Fprintf(&b, "* 3 FETCH (UID 103 FLAGS (\\Draft) ENVELOPE (\"4 Dec 2024 10:00:00 +0800\" \"quoted subj\" NIL NIL NIL NIL NIL NIL NIL \"<mid.3@mx>\") BODYSTRUCTURE (\"TEXT\" \"PLAIN\" (\"CHARSET\" \"utf-8\") NIL NIL \"7BIT\" 1152 23) BODY[] {%d}\r\n%s BODY[HEADER] {%d}\r\n%s)\r\n",
		len(body3), body3, len(hdr1), hdr1)
	b.WriteString("T1 OK fetch completed\r\n")
	return []byte(b.String())
}

// chunkConn serves data in seg-sized chunks, one per Read.
type chunkConn struct {
	greeting  []byte
	rest      []byte
	seg       int
	cmdSent   chan struct{}
	closeOnce sync.Once
	waited    bool
}

func newChunkConn(data []byte, seg int) *chunkConn {
	n := bytes.Index(data, []byte("\r\n")) + 2
	if seg <= 0 {
		seg = 1 << 30
	}
	return &chunkConn{greeting: data[:n], rest: data[n:], seg: seg, cmdSent: make(chan struct{})}
}

func (c *chunkConn) Read(b []byte) (int, error) {
	if c.greeting != nil {
		n := copy(b, c.greeting)
		c.greeting = c.greeting[n:]
		if len(c.greeting) == 0 {
			c.greeting = nil
		}
		return n, nil
	}
	if !c.waited {
		<-c.cmdSent
		c.waited = true
	}
	if len(c.rest) == 0 {
		return 0, io.EOF
	}
	n := c.seg
	if n > len(c.rest) {
		n = len(c.rest)
	}
	if n > len(b) {
		n = len(b)
	}
	copy(b, c.rest[:n])
	c.rest = c.rest[n:]
	return n, nil
}

func (c *chunkConn) Write(b []byte) (int, error) {
	if bytes.Contains(b, []byte("\r\n")) {
		c.closeOnce.Do(func() { close(c.cmdSent) })
	}
	return len(b), nil
}

func (c *chunkConn) Close() error                       { return nil }
func (c *chunkConn) LocalAddr() net.Addr                { return &net.TCPAddr{} }
func (c *chunkConn) RemoteAddr() net.Addr               { return &net.TCPAddr{} }
func (c *chunkConn) SetDeadline(t time.Time) error      { return nil }
func (c *chunkConn) SetReadDeadline(t time.Time) error  { return nil }
func (c *chunkConn) SetWriteDeadline(t time.Time) error { return nil }

func fetchAllOptions() *imap.FetchOptions {
	return &imap.FetchOptions{
		UID:           true,
		Flags:         true,
		Envelope:      true,
		InternalDate:  true,
		RFC822Size:    true,
		ModSeq:        true,
		BodyStructure: &imap.FetchItemBodyStructure{Extended: true},
		BodySection:   []*imap.FetchItemBodySection{{}, {Specifier: imap.PartSpecifierHeader}},
	}
}

func fetchAllSeqSet() imap.SeqSet {
	var s imap.SeqSet
	s.AddRange(1, 0)
	return s
}

func collectWithSeg(t *testing.T, data []byte, seg int) []*imapclient.FetchMessageBuffer {
	t.Helper()
	c := imapclient.New(newChunkConn(data, seg), nil)
	if err := c.WaitGreeting(); err != nil {
		t.Fatalf("seg=%d: WaitGreeting: %v", seg, err)
	}
	msgs, err := c.Fetch(fetchAllSeqSet(), fetchAllOptions()).Collect()
	if err != nil {
		t.Fatalf("seg=%d: Collect: %v", seg, err)
	}
	return msgs
}

// TestFetchSplitResponses checks that FETCH responses are decoded
// identically no matter how the byte stream is segmented.
func TestFetchSplitResponses(t *testing.T) {
	data := buildFetchCapture()
	want := collectWithSeg(t, data, 0) // whole response at once
	if len(want) != 3 {
		t.Fatalf("got %d messages, want 3", len(want))
	}

	for _, seg := range []int{1, 2, 3, 5, 7, 13, 64, 536, 1460, 4096, 65536} {
		got := collectWithSeg(t, data, seg)
		if !reflect.DeepEqual(got, want) {
			for i := range want {
				if !reflect.DeepEqual(got[i], want[i]) {
					t.Errorf("seg=%d: message %d differs:\n got: %+v\nwant: %+v", seg, i+1, got[i], want[i])
				}
			}
		}
	}
}

// TestFetchSplitResponsesStream checks that body literals can be read
// incrementally and reassemble identically under any segmentation.
func TestFetchSplitResponsesStream(t *testing.T) {
	data := buildFetchCapture()
	want := collectWithSeg(t, data, 0)

	for _, seg := range []int{1, 2, 3, 5, 7, 13, 64, 536, 1460, 4096, 65536} {
		c := imapclient.New(newChunkConn(data, seg), nil)
		if err := c.WaitGreeting(); err != nil {
			t.Fatalf("seg=%d: WaitGreeting: %v", seg, err)
		}
		cmd := c.Fetch(fetchAllSeqSet(), fetchAllOptions())
		var bodies [][]byte
		for msg := cmd.Next(); msg != nil; msg = cmd.Next() {
			for item := msg.Next(); item != nil; item = msg.Next() {
				sec, ok := item.(imapclient.FetchItemDataBodySection)
				if !ok || sec.Literal == nil {
					continue
				}
				// Read in small chunks to exercise partial reads
				var buf bytes.Buffer
				if _, err := io.CopyBuffer(&buf, sec.Literal, make([]byte, 17)); err != nil {
					t.Fatalf("seg=%d: reading body: %v", seg, err)
				}
				bodies = append(bodies, buf.Bytes())
			}
		}
		if err := cmd.Close(); err != nil {
			t.Fatalf("seg=%d: Close: %v", seg, err)
		}

		var wantBodies [][]byte
		for _, m := range want {
			for _, s := range m.BodySection {
				wantBodies = append(wantBodies, s.Bytes)
			}
		}
		if len(bodies) != len(wantBodies) {
			t.Fatalf("seg=%d: got %d bodies, want %d", seg, len(bodies), len(wantBodies))
		}
		for i := range bodies {
			if !bytes.Equal(bodies[i], wantBodies[i]) {
				t.Errorf("seg=%d: body %d differs: got %d bytes, want %d", seg, i, len(bodies[i]), len(wantBodies[i]))
			}
		}
	}
}
