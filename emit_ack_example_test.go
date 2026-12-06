package socketio

import (
	"context"
	"fmt"
	"sync"
	"time"

	"github.com/googollee/go-socket.io/parser"
)

// ExampleNamespace_EmitWithAck shows two namespaces sharing one underlying
// connection issuing EmitWithAck requests concurrently. The /device request
// is cancelled while waiting; /telemetry still receives its complete
// acknowledgement. Both pending sets are empty afterwards. The test uses an
// in-memory transport, so no network port or Redis is required.
func ExampleNamespace_EmitWithAck() {
	srv := NewServer(nil)
	srv.OnConnect(rootNamespace, func(Conn) error { return nil })

	srvC, cliC := newMemPair()
	peer := newMemPeer(cliC)

	var ncMu sync.Mutex
	ncs := make(map[string]*namespaceConn)
	ncReady := make(chan *namespaceConn, 2)

	srv.OnConnect("/device", func(c Conn) error {
		nc := c.(*namespaceConn)
		ncMu.Lock()
		ncs["/device"] = nc
		ncMu.Unlock()
		ncReady <- nc
		return nil
	})
	srv.OnConnect("/telemetry", func(c Conn) error {
		nc := c.(*namespaceConn)
		ncMu.Lock()
		ncs["/telemetry"] = nc
		ncMu.Unlock()
		ncReady <- nc
		return nil
	})

	go srv.serveConn(srvC)
	defer func() {
		_ = cliC.Close()
		_ = srvC.Close()
	}()

	// Establish both namespace generations over the same memory connection.
	if err := peer.sendPacket(parser.Header{Type: parser.Connect, Namespace: "/device"}, nil); err != nil {
		panic(err)
	}
	if err := peer.sendPacket(parser.Header{Type: parser.Connect, Namespace: "/telemetry"}, nil); err != nil {
		panic(err)
	}

	waitNC := func() *namespaceConn {
		select {
		case nc := <-ncReady:
			return nc
		case <-time.After(5 * time.Second):
			panic("timed out waiting for namespace connect")
		}
	}

	deviceNC := waitNC()
	telemetryNC := waitNC()

	// Peer protocol loop: hold /device unanswered so the caller can cancel
	// it; answer /telemetry with a full result.
	deviceRequestSeen := make(chan struct{}, 1)

	go func() {
		for {
			h, _, _, err := peer.readPacket()
			if err != nil {
				return
			}

			if h.Type != parser.Event || !h.NeedAck {
				continue
			}

			switch h.Namespace {
			case "/device":
				select {
				case deviceRequestSeen <- struct{}{}:
				default:
				}
			case "/telemetry":
				_ = peer.sendAck(h, "telemetry-result", 42, map[string]interface{}{"ok": true})
			}
		}
	}()

	type callResult struct {
		args []interface{}
		err  error
	}

	deviceCtx, cancelDevice := context.WithCancel(context.Background())
	defer cancelDevice()

	deviceCh := make(chan callResult, 1)
	telemetryCh := make(chan callResult, 1)

	go func() {
		args, err := deviceNC.EmitWithAck(deviceCtx, "device-job", "payload")
		deviceCh <- callResult{args: args, err: err}
	}()

	go func() {
		args, err := telemetryNC.EmitWithAck(context.Background(), "telemetry-job", "payload")
		telemetryCh <- callResult{args: args, err: err}
	}()

	select {
	case <-deviceRequestSeen:
	case <-time.After(5 * time.Second):
		panic("device request never reached the peer")
	}

	cancelDevice()

	deviceResult := <-deviceCh
	telemetryResult := <-telemetryCh

	fmt.Printf("device error: %v\n", deviceResult.err)
	fmt.Printf("telemetry error: %v\n", telemetryResult.err)
	fmt.Printf("telemetry args: %v\n", telemetryResult.args)
	fmt.Printf("pending counts: device=%d telemetry=%d\n", deviceNC.acks.count(), telemetryNC.acks.count())

	// Output:
	// device error: context canceled
	// telemetry error: <nil>
	// telemetry args: [telemetry-result 42 map[ok:true]]
	// pending counts: device=0 telemetry=0
}
