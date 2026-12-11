package main

// tunnel_replay replays a burst of bus signals through an in-process stand-in
// for a multiplexed tunnel and reports what the client connection received.
//
//	go run ./_examples/tunnel_replay.go
import (
	"bytes"
	"encoding/binary"
	"fmt"
	"io"
	"math/rand"
	"os"
	"runtime"
	"sync"
	"time"

	"github.com/godbus/dbus/v5"
)

// tunnel hands bytes to the client the way the tunnel's frames arrive:
// one frame per Read at most. Keepalive frames carry no payload.
type tunnel struct {
	mu     sync.Mutex
	frames [][]byte
	cur    []byte
	reads  int
}

func (t *tunnel) Read(p []byte) (int, error) {
	t.mu.Lock()
	defer t.mu.Unlock()
	t.reads++
	for len(t.cur) == 0 {
		if len(t.frames) == 0 {
			return 0, io.EOF
		}
		t.cur, t.frames = t.frames[0], t.frames[1:]
		if len(t.cur) == 0 {
			return 0, nil
		}
	}
	n := copy(p, t.cur)
	t.cur = t.cur[n:]
	return n, nil
}

func (t *tunnel) Write(p []byte) (int, error) { return len(p), nil }
func (t *tunnel) Close() error                { return nil }

func signals(n int) []byte {
	var out bytes.Buffer
	for i := 0; i < n; i++ {
		msg := &dbus.Message{
			Type: dbus.TypeSignal,
			Headers: map[dbus.HeaderField]dbus.Variant{
				dbus.FieldPath:      dbus.MakeVariant(dbus.ObjectPath("/org/example/Player")),
				dbus.FieldInterface: dbus.MakeVariant("org.freedesktop.DBus.Properties"),
				dbus.FieldMember:    dbus.MakeVariant("PropertiesChanged"),
			},
			Body: []any{"org.example.Player", map[string]dbus.Variant{
				"Position": dbus.MakeVariant(int64(i) * 1000),
				"Title":    dbus.MakeVariant(fmt.Sprintf("track %d", i)),
				"Volume":   dbus.MakeVariant(0.5),
			}, []string{}},
		}
		msg.Headers[dbus.FieldSignature] = dbus.MakeVariant(dbus.SignatureOf(msg.Body...))
		var order binary.ByteOrder = binary.LittleEndian
		if i%4 == 3 {
			order = binary.BigEndian
		}
		if err := msg.EncodeTo(&out, order); err != nil {
			panic(err)
		}
	}
	return out.Bytes()
}

func replay(name string, frames [][]byte, want int) {
	auth := [][]byte{[]byte("REJECTED EXTERNAL\r\n"), []byte("OK 0123456789abcdef0123456789abcdef\r\n")}
	t := &tunnel{frames: append(auth, frames...)}
	conn, err := dbus.NewConn(t)
	if err != nil {
		fmt.Println(name, "NewConn:", err)
		os.Exit(1)
	}
	ch := make(chan *dbus.Message, want+16)
	conn.Eavesdrop(ch)
	runtime.GC()
	var before, after runtime.MemStats
	runtime.ReadMemStats(&before)
	if err := conn.Auth([]dbus.Auth{dbus.AuthExternal("0")}); err != nil {
		fmt.Println(name, "Auth:", err)
		os.Exit(1)
	}
	select {
	case <-conn.Context().Done():
	case <-time.After(10 * time.Second):
		fmt.Println(name, "connection still open after 10s")
	}
	runtime.ReadMemStats(&after)
	got := 0
	for range ch {
		got++
	}
	fmt.Printf("%-10s received %d/%d signals, %.1f reads/msg, %.0f bytes allocated/msg\n",
		name, got, want, float64(t.reads)/float64(want), float64(after.TotalAlloc-before.TotalAlloc)/float64(want))
}

func main() {
	const n = 500
	stream := signals(n)

	// Burst delivered in large frames.
	var burst [][]byte
	for s := stream; len(s) > 0; {
		k := atMost(16384, len(s))
		burst, s = append(burst, s[:k]), s[k:]
	}
	replay("burst", burst, n)

	// Same burst as it comes out of the tunnel under load.
	r := rand.New(rand.NewSource(7))
	var frames [][]byte
	for s := stream; len(s) > 0; {
		if r.Intn(10) == 0 {
			frames = append(frames, nil)
			continue
		}
		k := atMost(1+r.Intn(700), len(s))
		frames, s = append(frames, s[:k]), s[k:]
	}
	replay("tunnel", frames, n)
}

func atMost(a, b int) int {
	if a < b {
		return a
	}
	return b
}
