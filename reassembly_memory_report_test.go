package quic

import (
	mrand "math/rand/v2"
	"runtime"
	"testing"

	"github.com/quic-go/quic-go/internal/protocol"
	"github.com/quic-go/quic-go/internal/wire"
)

// TestReassemblyMemoryReport reports how much memory a receive stream keeps
// while it is holding out-of-order data from a peer that sends small STREAM frames.
func TestReassemblyMemoryReport(t *testing.T) {
	const length = 2 << 20
	rnd := mrand.New(mrand.NewPCG(42, 42))
	data := make([]byte, length)
	var frames [][]byte
	buffered := 0
	i := 0
	for off := 0; off < length; i++ {
		size := min(200+rnd.IntN(200), length-off)
		if i%2 == 1 {
			f := &wire.StreamFrame{StreamID: 4, Offset: protocol.ByteCount(off), Data: data[off : off+size], DataLenPresent: true}
			b, err := f.Append(nil, protocol.Version1)
			if err != nil {
				t.Fatal(err)
			}
			frames = append(frames, b)
			buffered += size
		}
		off += size
	}

	liveHeap := func() uint64 {
		runtime.GC()
		runtime.GC()
		var ms runtime.MemStats
		runtime.ReadMemStats(&ms)
		return ms.HeapAlloc
	}

	str := newReceiveStream(4, nil, newTestStreamFlowController(4))
	before := liveHeap()
	for _, b := range frames {
		f, _, err := wire.ParseStreamFrame(b[1:], wire.FrameType(b[0]), protocol.Version1)
		if err != nil {
			t.Fatal(err)
		}
		if err := str.handleStreamFrame(f, 0); err != nil {
			t.Fatal(err)
		}
	}
	after := liveHeap()
	runtime.KeepAlive(str)
	t.Logf("frames: %d, out-of-order stream data buffered: %d bytes, heap held by the stream: %d bytes (%.2fx)",
		len(frames), buffered, after-before, float64(after-before)/float64(buffered))
}
