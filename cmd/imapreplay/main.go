// Command imapreplay replays a recorded server-side IMAP session against
// imapclient, the way it arrives over a real connection.
//
// The capture holds everything the server sent: the greeting, the untagged
// responses for "T1 FETCH ..." and the tagged completion. The client issues
// the FETCH and the recorded bytes are fed back in segments.
//
//	go run ./cmd/imapreplay                      # bulk sync via Collect
//	go run ./cmd/imapreplay -stream              # attachment download via Next + Read
//	go run ./cmd/imapreplay -seg 512 some.imap
package main

import (
	"bytes"
	"crypto/sha256"
	"errors"
	"flag"
	"fmt"
	"io"
	"log"
	"net"
	"os"
	"regexp"
	"runtime"
	"strconv"
	"sync/atomic"
	"time"

	"github.com/emersion/go-imap/v2"
	"github.com/emersion/go-imap/v2/imapclient"
)

// replayConn serves pre-split segments to the client. Writes from the client
// are swallowed. When pace is set, each segment waits for pace() before being
// handed out (simulating a slow link where the next packet depends on the
// receiver making progress).
type replayConn struct {
	greeting []byte
	segs     [][]byte
	pace     func(i int)
	i        int
	cur      []byte
	cmdSent  chan struct{}
	once     atomic.Bool
}

func newReplayConn(data []byte, seg int) *replayConn {
	// The greeting goes out first; the recorded responses only after the
	// client has sent its command.
	n := bytes.Index(data, []byte("\r\n")) + 2
	return &replayConn{
		greeting: data[:n],
		segs:     split(data[n:], seg),
		cmdSent:  make(chan struct{}),
	}
}

func (c *replayConn) Read(b []byte) (int, error) {
	if c.greeting != nil {
		n := copy(b, c.greeting)
		c.greeting = c.greeting[n:]
		if len(c.greeting) == 0 {
			c.greeting = nil
		}
		return n, nil
	}
	if c.i == 0 && len(c.cur) == 0 {
		<-c.cmdSent
	}
	for len(c.cur) == 0 {
		if c.i >= len(c.segs) {
			return 0, io.EOF
		}
		if c.pace != nil {
			c.pace(c.i)
		}
		c.cur = c.segs[c.i]
		c.i++
	}
	n := copy(b, c.cur)
	c.cur = c.cur[n:]
	return n, nil
}

func (c *replayConn) Write(b []byte) (int, error) {
	if bytes.Contains(b, []byte("\r\n")) && !c.once.Swap(true) {
		close(c.cmdSent)
	}
	return len(b), nil
}

func (c *replayConn) Close() error                       { return nil }
func (c *replayConn) LocalAddr() net.Addr                { return &net.TCPAddr{} }
func (c *replayConn) RemoteAddr() net.Addr               { return &net.TCPAddr{} }
func (c *replayConn) SetDeadline(t time.Time) error      { return nil }
func (c *replayConn) SetReadDeadline(t time.Time) error  { return nil }
func (c *replayConn) SetWriteDeadline(t time.Time) error { return nil }

func split(data []byte, seg int) [][]byte {
	var out [][]byte
	for len(data) > 0 {
		n := seg
		if n > len(data) {
			n = len(data)
		}
		out = append(out, data[:n])
		data = data[n:]
	}
	return out
}

func fetchOptions() *imap.FetchOptions {
	return &imap.FetchOptions{
		UID:         true,
		Flags:       true,
		Envelope:    true,
		BodySection: []*imap.FetchItemBodySection{{}, {Specifier: imap.PartSpecifierHeader}},
	}
}

func allSeq() imap.SeqSet {
	var s imap.SeqSet
	s.AddRange(1, 0)
	return s
}

func newClient(conn net.Conn) *imapclient.Client {
	c := imapclient.New(conn, nil)
	if err := c.WaitGreeting(); err != nil {
		log.Fatalf("greeting: %v", err)
	}
	return c
}

func bulk(data []byte, seg int) {
	conn := newReplayConn(data, seg)
	c := newClient(conn)

	runtime.GC()
	var m0, m1 runtime.MemStats
	runtime.ReadMemStats(&m0)
	msgs, err := c.Fetch(allSeq(), fetchOptions()).Collect()
	runtime.ReadMemStats(&m1)

	var bodyBytes int
	h := sha256.New()
	for _, msg := range msgs {
		for _, s := range msg.BodySection {
			bodyBytes += len(s.Bytes)
			h.Write(s.Bytes)
		}
		if msg.Envelope != nil {
			io.WriteString(h, msg.Envelope.Subject)
		}
	}
	fmt.Printf("bulk: %d bytes in %d-byte segments, %d messages, %d body bytes, digest %x, err=%v\n",
		len(data), seg, len(msgs), bodyBytes, h.Sum(nil)[:6], err)
	fmt.Printf("bulk: %d allocs, %.4f allocs/byte\n", m1.Mallocs-m0.Mallocs, float64(m1.Mallocs-m0.Mallocs)/float64(len(data)))
}

var bodyLitRe = regexp.MustCompile(`BODY\[\] \{(\d+)\}\r\n`)

func stream(data []byte, seg int, wait time.Duration) {
	// Where does each BODY[] literal sit in the capture?
	type span struct{ start, end int }
	var spans []span
	for _, m := range bodyLitRe.FindAllSubmatchIndex(data, -1) {
		n, _ := strconv.Atoi(string(data[m[2]:m[3]]))
		spans = append(spans, span{m[1], m[1] + n})
	}

	var received atomic.Int64 // body bytes handed to the application so far
	conn := newReplayConn(data, seg)
	segs := conn.segs
	stalls, waited := 0, time.Duration(0)
	offset := len(conn.greeting)
	conn.pace = func(i int) {
		// Body bytes the client could have delivered given what was sent so far.
		var avail int64
		for _, s := range spans {
			if s.start >= offset {
				break
			}
			end := s.end
			if end > offset {
				end = offset
			}
			avail += int64(end - s.start)
		}
		t0 := time.Now()
		for received.Load() < avail {
			if time.Since(t0) > wait {
				stalls++
				break
			}
			time.Sleep(200 * time.Microsecond)
		}
		waited += time.Since(t0)
		offset += len(segs[i])
	}
	c := newClient(conn)

	cmd := c.Fetch(allSeq(), fetchOptions())
	buf := make([]byte, 32*1024)
	bodies := 0
	for msg := cmd.Next(); msg != nil; msg = cmd.Next() {
		for item := msg.Next(); item != nil; item = msg.Next() {
			sec, ok := item.(imapclient.FetchItemDataBodySection)
			if !ok || sec.Literal == nil || sec.Section.Specifier != imap.PartSpecifierNone {
				continue
			}
			bodies++
			for {
				n, err := sec.Literal.Read(buf)
				received.Add(int64(n))
				if errors.Is(err, io.EOF) {
					break
				} else if err != nil {
					log.Fatalf("reading body: %v", err)
				}
			}
		}
	}
	err := cmd.Close()
	fmt.Printf("stream: %d bodies, %d body bytes read, %d of %d segments sent while the reader was still waiting for data already on the wire (>%v each), err=%v\n",
		bodies, received.Load(), stalls, len(segs), wait, err)
}

func main() {
	seg := flag.Int("seg", 1460, "segment size in bytes")
	streamMode := flag.Bool("stream", false, "download bodies via Next/Read with a paced link")
	wait := flag.Duration("wait", 10*time.Millisecond, "how long a segment waits for the reader in -stream mode")
	flag.Parse()
	path := "cmd/imapreplay/testdata/inbox-sync.imap"
	if flag.NArg() > 0 {
		path = flag.Arg(0)
	}
	data, err := os.ReadFile(path)
	if err != nil {
		log.Fatal(err)
	}
	if !bytes.HasPrefix(data, []byte("* OK")) {
		log.Fatalf("%v: not a server capture", path)
	}
	if *streamMode {
		stream(data, *seg, *wait)
	} else {
		bulk(data, *seg)
	}
}
