package quickfix

import (
	"fmt"
	"io"
	"os"
	"path/filepath"
	"runtime"
	"sort"
	"strings"
	"testing"
)

// segmentReader hands a recorded capture to the parser the way a TCP socket
// would: at most one segment per Read.
type segmentReader struct {
	data  []byte
	pos   int
	seg   int
	reads int
	hook  func()
}

func (r *segmentReader) Read(p []byte) (int, error) {
	r.reads++
	if r.hook != nil {
		r.hook()
	}
	if r.pos >= len(r.data) {
		return 0, io.EOF
	}
	n := min(len(p), r.seg, len(r.data)-r.pos)
	copy(p, r.data[r.pos:r.pos+n])
	r.pos += n
	return n, nil
}

// TestCaptureReplay replays recorded venue captures through the connection
// parser and prints what the session layer would receive.
func TestCaptureReplay(t *testing.T) {
	files, _ := filepath.Glob("testdata/captures/*.fix")
	for _, f := range files {
		data, err := os.ReadFile(f)
		if err != nil {
			t.Fatal(err)
		}
		var ms runtime.MemStats
		runtime.GC()
		runtime.ReadMemStats(&ms)
		base, peak := ms.HeapAlloc, ms.HeapAlloc
		rd := &segmentReader{data: data, seg: 1448}
		rd.hook = func() {
			if rd.reads%16 == 1 {
				runtime.GC()
				runtime.ReadMemStats(&ms)
				peak = max(peak, ms.HeapAlloc)
			}
		}
		p := newParser(rd)
		types := map[string]int{}
		delivered, unparsable := 0, 0
		var end error
		for {
			raw, err := p.ReadMessage()
			if err != nil {
				end = err
				break
			}
			delivered++
			m := NewMessage()
			if perr := ParseMessage(m, raw); perr != nil {
				unparsable++
				continue
			}
			mt, _ := m.MsgType()
			types[mt]++
		}
		var keys []string
		for k, v := range types {
			keys = append(keys, fmt.Sprintf("35=%s:%d", k, v))
		}
		sort.Strings(keys)
		t.Logf("%s: %d bytes, %d reads; delivered %d messages (%d unparsable) [%s]; stopped with %q after consuming %d bytes; peak live heap +%d KiB",
			filepath.Base(f), len(data), rd.reads, delivered, unparsable, strings.Join(keys, " "), end, rd.pos, (peak-base)/1024)
	}
}
