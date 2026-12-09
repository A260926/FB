// gwreplay replays synthetic client and server traffic through pgproto3 the way a connection-pooling gateway sees it:
// TCP segments of arbitrary size and a short read deadline that fires whenever the peer is slower than the gateway.
// It prints what was decoded and how much heap the decoders allocated.
package main

import (
	"errors"
	"flag"
	"fmt"
	"io"
	"math/rand/v2"
	"net"
	"os"
	"runtime"

	"github.com/jackc/pgx/v5/pgproto3"
)

type deadlineErr struct{}

func (deadlineErr) Error() string   { return "read deadline exceeded" }
func (deadlineErr) Timeout() bool   { return true }
func (deadlineErr) Temporary() bool { return true }

// segReader delivers data in segments of 1..maxSeg bytes; between segments the read deadline fires with
// probability pDeadline.
type segReader struct {
	data      []byte
	pos       int
	rnd       *rand.Rand
	maxSeg    int
	pDeadline float64
}

func (r *segReader) Read(p []byte) (int, error) {
	if r.pos >= len(r.data) {
		return 0, io.EOF
	}
	if r.rnd.Float64() < r.pDeadline {
		return 0, deadlineErr{}
	}
	n := 1 + r.rnd.IntN(r.maxSeg)
	n = min(n, len(p), len(r.data)-r.pos)
	copy(p, r.data[r.pos:r.pos+n])
	r.pos += n
	return n, nil
}

func isDeadline(err error) bool {
	var ne net.Error
	return errors.As(err, &ne) && ne.Timeout()
}

func clientTraffic(blob int) []byte {
	var b []byte
	b, _ = (&pgproto3.SSLRequest{}).Encode(b)
	b, _ = (&pgproto3.StartupMessage{ProtocolVersion: pgproto3.ProtocolVersion30, Parameters: map[string]string{
		"user": "app_rw", "database": "orders", "application_name": "checkout-svc"}}).Encode(b)
	b, _ = (&pgproto3.Query{String: "SELECT id, status FROM orders WHERE customer_id = 42"}).Encode(b)
	if blob > 0 {
		b, _ = (&pgproto3.Bind{PreparedStatement: "put_attachment", ParameterFormatCodes: []int16{1},
			Parameters: [][]byte{make([]byte, blob)}}).Encode(b)
		b, _ = (&pgproto3.Execute{}).Encode(b)
		b, _ = (&pgproto3.Sync{}).Encode(b)
	}
	b, _ = (&pgproto3.Terminate{}).Encode(b)
	return b
}

// replayClient decodes one client connection; deadlines are retried like a gateway poll loop does.
func replayClient(data []byte, rnd *rand.Rand, maxSeg int, pDeadline float64) (msgs int, err error) {
	be := pgproto3.NewBackend(&segReader{data: data, rnd: rnd, maxSeg: maxSeg, pDeadline: pDeadline}, io.Discard)
	startup := true
	for {
		var msg pgproto3.FrontendMessage
		if startup {
			msg, err = be.ReceiveStartupMessage()
		} else {
			msg, err = be.Receive()
		}
		if err != nil {
			if isDeadline(err) {
				continue
			}
			return msgs, err
		}
		msgs++
		switch msg.(type) {
		case *pgproto3.StartupMessage:
			startup = false
		case *pgproto3.Terminate:
			return msgs, nil
		}
	}
}

func main() {
	conns := flag.Int("conns", 200, "client connections to replay in the startup check")
	flag.Parse()

	// 1. Many short client sessions over small segments with deadlines.
	failed := 0
	var firstErr error
	for i := 0; i < *conns; i++ {
		rnd := rand.New(rand.NewPCG(uint64(i), 1))
		if _, err := replayClient(clientTraffic(0), rnd, 16, 0.2); err != nil {
			failed++
			if firstErr == nil {
				firstErr = err
			}
		}
	}
	fmt.Printf("short sessions: %d/%d decoded cleanly", *conns-failed, *conns)
	if firstErr != nil {
		fmt.Printf(" (first error: %v)", firstErr)
	}
	fmt.Println()

	// 2. One upload of a large bytea parameter arriving in 16 KiB segments, deadline between segments.
	for _, size := range []int{256 << 10, 1 << 20, 4 << 20} {
		data := clientTraffic(size)
		rnd := rand.New(rand.NewPCG(7, 7))
		runtime.GC()
		var a, b runtime.MemStats
		runtime.ReadMemStats(&a)
		msgs, err := replayClient(data, rnd, 16<<10, 0.5)
		runtime.ReadMemStats(&b)
		fmt.Printf("slow upload %5d KiB: messages=%d err=%v heap_allocated=%d KiB (%.2f bytes per wire byte)\n",
			size>>10, msgs, err, (b.TotalAlloc-a.TotalAlloc)>>10, float64(b.TotalAlloc-a.TotalAlloc)/float64(len(data)))
	}
	os.Exit(0)
}
