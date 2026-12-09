package redcon

import (
	"bytes"
	"fmt"
	"io"
	"os"
	"runtime"
	"strconv"
	"testing"
)

// readSizer hands out the underlying bytes in reads of at most n bytes,
// the way a socket delivers a stream in segments.
type readSizer struct {
	b []byte
	n int
}

func (r *readSizer) Read(p []byte) (int, error) {
	if len(r.b) == 0 {
		return 0, io.EOF
	}
	n := r.n
	if n > len(p) {
		n = len(p)
	}
	if n > len(r.b) {
		n = len(r.b)
	}
	copy(p, r.b[:n])
	r.b = r.b[n:]
	return n, nil
}

func replayCount(data []byte, readSize int) (int, error) {
	rd := NewReader(&readSizer{b: data, n: readSize})
	total := 0
	for {
		cmds, err := rd.ReadCommands()
		total += len(cmds)
		if err != nil {
			return total, err
		}
	}
}

// TestCaptureReplay replays a recorded client session with several socket
// read sizes, and a long pipelined session, and reports what the reader saw.
func TestCaptureReplay(t *testing.T) {
	data, err := os.ReadFile("testdata/captures/client_session.resp")
	if err != nil {
		t.Fatal(err)
	}
	sizes := []int{len(data), 1460, 512, 7, 1}
	if s := os.Getenv("REPLAY_READ_SIZE"); s != "" {
		n, err := strconv.Atoi(s)
		if err != nil || n <= 0 {
			t.Fatalf("bad REPLAY_READ_SIZE %q", s)
		}
		sizes = []int{n}
	}
	for _, n := range sizes {
		count, err := replayCount(data, n)
		t.Logf("client_session.resp read=%d: delivered %d commands, then %v", n, count, err)
	}

	// long-running pipelined session: the same traffic without the bad command
	good := data[:bytes.Index(data, []byte("$1o\r\n"))]
	good = good[:bytes.LastIndex(good, []byte("*3\r\n"))]
	var long []byte
	for len(long) < 8<<20 {
		long = append(long, good...)
	}
	rd := NewReader(&readSizer{b: long, n: 4096})
	cmds := 0
	var ms runtime.MemStats
	runtime.GC()
	runtime.ReadMemStats(&ms)
	before := ms.HeapAlloc
	for {
		got, err := rd.ReadCommands()
		cmds += len(got)
		if err != nil {
			break
		}
	}
	runtime.GC()
	runtime.ReadMemStats(&ms)
	runtime.KeepAlive(rd)
	t.Logf("long session: %s pipelined, %d commands, read=4096, reader heap still in use %d KiB",
		fmtMiB(len(long)), cmds, int64(ms.HeapAlloc-before)/1024)
}

func fmtMiB(n int) string { return fmt.Sprintf("%.1f MiB", float64(n)/(1<<20)) }
