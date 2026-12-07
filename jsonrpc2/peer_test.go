package jsonrpc2_test

// Tests for the bidirectional Peer endpoint. Concurrency is driven by
// net.Pipe plus channels: each connection has exactly one message reader
// (either a Peer or the test's wire pump), so wire order is observed rather
// than guessed with sleeps.

import (
	"bytes"
	"context"
	"encoding/json"
	"errors"
	"fmt"
	"net"
	"net/rpc"
	"sync"
	"testing"
	"time"

	"github.com/powerman/rpc-codec/jsonrpc2"
	"github.com/powerman/rpc-codec/task_support/taskcheck"
)

const peerTimeout = 10 * time.Second

// ---------------------------------------------------------------------------
// Services.

type PeerArgs struct{ A, B int }

type PeerReply struct{ C int }

// PeerBadArgs contains a value which encoding/json cannot marshal.
type PeerBadArgs struct {
	A  int
	Ch chan int
}

type PeerBuildArg struct {
	jsonrpc2.Ctx
	X, Y int
}

type PeerBuildReply struct {
	Sum    int
	Target string
}

// PeerBuild is served by the peer under test. Run re-enters the other end
// synchronously through the Client obtained from PeerFromContext.
type PeerBuild struct{}

func (*PeerBuild) Add(args PeerArgs, reply *PeerReply) error {
	reply.C = args.A + args.B
	return nil
}

func (*PeerBuild) Fail(PeerArgs, *PeerReply) error {
	return errors.New("build failed")
}

func (*PeerBuild) Run(args PeerBuildArg, reply *PeerBuildReply) error {
	client := jsonrpc2.PeerFromContext(args.Context())
	if client == nil {
		return errors.New("PeerFromContext returned nil")
	}
	var out PeerReply
	err := client.Call("Workspace.Read", PeerArgs{A: args.X, B: args.Y}, &out)
	if err != nil {
		return err
	}
	reply.Sum = out.C
	reply.Target = "workspace"
	return nil
}

// PeerWorkspace is the reverse-call target in the scripted scenario; it is
// also registered on the client side of the real two-peer scenarios.
type PeerWorkspace struct{}

func (*PeerWorkspace) Read(args PeerArgs, reply *PeerReply) error {
	reply.C = args.A*100 + args.B
	return nil
}

func (*PeerWorkspace) Sum(args PeerArgs, reply *PeerReply) error {
	reply.C = args.A + args.B
	return nil
}

func (*PeerWorkspace) Note(args PeerArgs, reply *PeerReply) error {
	reply.C = args.A + args.B
	return nil
}

// PeerBlock blocks until released, to keep calls pending across Close.
type PeerBlock struct {
	started chan<- struct{}
	release <-chan struct{}
}

func (b *PeerBlock) Wait(args PeerArgs, reply *PeerReply) error {
	b.started <- struct{}{}
	<-b.release
	reply.C = args.A + args.B
	return nil
}

type PeerProbeArg struct{ jsonrpc2.Ctx }

// PeerProbe reports how PeerFromContext sees a plain ServeConn request.
type PeerProbe struct{}

func (*PeerProbe) HasPeer(arg PeerProbeArg, reply *bool) error {
	*reply = jsonrpc2.PeerFromContext(arg.Context()) != nil
	return nil
}

func newServer(t *testing.T, services ...any) *rpc.Server {
	t.Helper()
	srv := rpc.NewServer()
	for _, service := range services {
		if err := srv.Register(service); err != nil {
			t.Fatalf("rpc.Server.Register(%T): %v", service, err)
		}
	}
	return srv
}

// ---------------------------------------------------------------------------
// Scripted wire endpoint: the sole reader of one connection.

type wire struct {
	conn   net.Conn
	frames chan []byte
	stop   chan struct{}
	once   sync.Once
}

func newWire(conn net.Conn) *wire {
	w := &wire{conn: conn, frames: make(chan []byte, 64), stop: make(chan struct{})}
	go w.loop()
	return w
}

// loop reads complete newline-delimited messages using a read deadline so it
// can be stopped without relying on connection closure.
func (w *wire) loop() {
	var buf []byte
	tmp := make([]byte, 8192)
	for {
		_ = w.conn.SetReadDeadline(time.Now().Add(100 * time.Millisecond))
		n, err := w.conn.Read(tmp)
		if n > 0 {
			buf = append(buf, tmp[:n]...)
		}
		for {
			i := bytes.IndexByte(buf, '\n')
			if i < 0 {
				break
			}
			frame := buf[:i+1]
			buf = buf[i+1:]
			select {
			case w.frames <- frame:
			case <-w.stop:
				return
			}
		}
		if err != nil {
			if nerr, ok := err.(net.Error); ok && nerr.Timeout() {
				select {
				case <-w.stop:
					return
				default:
					continue
				}
			}
			close(w.frames)
			return
		}
	}
}

func (w *wire) stopPump() {
	w.once.Do(func() { close(w.stop) })
}

func (w *wire) writeRaw(s string) error {
	_, err := w.conn.Write([]byte(s + "\n"))
	return err
}

func (w *wire) writeJSON(v any) error {
	b, err := json.Marshal(v)
	if err != nil {
		return err
	}
	return w.writeRaw(string(b))
}

func (w *wire) nextFrame(t *testing.T) []byte {
	t.Helper()
	select {
	case frame, ok := <-w.frames:
		if !ok {
			t.Fatal("connection closed while waiting for a message")
		}
		return frame
	case <-time.After(peerTimeout):
		t.Fatal("timed out waiting for a wire message")
		return nil
	}
}

func decodeFrame(t *testing.T, frame []byte, v any) {
	t.Helper()
	if err := json.Unmarshal(frame, v); err != nil {
		t.Fatalf("invalid JSON on the wire: %v\n%s", err, frame)
	}
}

type wireRequest struct {
	Version string          `json:"jsonrpc"`
	Method  string          `json:"method"`
	Params  json.RawMessage `json:"params"`
	ID      json.RawMessage `json:"id"`
}

type wireResponse struct {
	Version string          `json:"jsonrpc"`
	ID      json.RawMessage `json:"id"`
	Result  json.RawMessage `json:"result"`
	Error   json.RawMessage `json:"error"`
}

func newPipePair(t *testing.T) (net.Conn, net.Conn) {
	t.Helper()
	a, b := net.Pipe()
	t.Cleanup(func() {
		a.Close()
		b.Close()
	})
	return a, b
}

func waitErr(t *testing.T, errc <-chan error, what string) error {
	t.Helper()
	select {
	case err := <-errc:
		return err
	case <-time.After(peerTimeout):
		t.Fatalf("timed out waiting for %s", what)
		return nil
	}
}

func waitCall(t *testing.T, call *rpc.Call, what string) error {
	t.Helper()
	select {
	case <-call.Done:
		return call.Error
	case <-time.After(peerTimeout):
		t.Fatalf("timed out waiting for %s", what)
		return nil
	}
}

// ---------------------------------------------------------------------------
// TestPeerDuplex: both ends use sequence 0 for their first call; inbound IDs
// are echoed verbatim and responses arriving as a shuffled array still
// complete each pending call.

func TestPeerDuplex(t *testing.T) {
	taskcheck.Run(t, func(c *taskcheck.C) {
		peerConn, remoteConn := newPipePair(t)
		peer := jsonrpc2.NewPeer(peerConn, newServer(t, new(PeerBuild)))
		t.Cleanup(func() { peer.Close() })

		remote := newWire(remoteConn)
		t.Cleanup(remote.stopPump)

		// First call of this endpoint: net/rpc sequence number is 0.
		var outerReply PeerReply
		outer := peer.Client.Go("Workspace.Sum", PeerArgs{2, 5}, &outerReply, nil)

		var outReq wireRequest
		decodeFrame(t, remote.nextFrame(t), &outReq)
		var outParams PeerArgs
		decodeFrame(t, outReq.Params, &outParams)
		c.Check(outReq.Method == "Workspace.Sum", "outbound method = %q", outReq.Method)
		c.Check(string(outReq.ID) == "0", "first outbound id = %s, want 0", outReq.ID)
		c.Check(outParams == (PeerArgs{2, 5}), "outbound params = %v", outParams)

		// The other end's first call also uses numeric id 0. It must be
		// answered with id 0 verbatim and must not consume our pending seq 0.
		c.Check(remote.writeRaw(`{"jsonrpc":"2.0","id":0,"method":"PeerBuild.Add","params":{"A":4,"B":5}}`) == nil,
			"send inbound id 0")
		var inboundResp wireResponse
		decodeFrame(t, remote.nextFrame(t), &inboundResp)
		var inboundResult PeerReply
		decodeFrame(t, inboundResp.Result, &inboundResult)
		c.Check(string(inboundResp.ID) == "0", "inbound id 0 reply id = %s", inboundResp.ID)
		c.Check(inboundResult.C == 9, "inbound id 0 result = %d, want 9", inboundResult.C)

		// Now answer our own pending call id 0. If the inbound request had
		// stolen the client's pending slot this reply would be ignored and
		// the call would never complete.
		c.Check(remote.writeRaw(`{"jsonrpc":"2.0","id":0,"result":{"C":7}}`) == nil,
			"reply to the outbound call")
		outerErr := waitCall(t, outer, "outbound call id 0")
		c.Check(outerErr == nil, "outbound call error: %v", outerErr)
		c.Check(outerReply.C == 7, "outbound reply = %d, want 7", outerReply.C)

		// A string request ID must be returned byte-for-byte.
		c.Check(remote.writeRaw(`{"jsonrpc":"2.0","id":"job-17","method":"PeerBuild.Add","params":{"A":1,"B":2}}`) == nil,
			"send string-id request")
		var strResp wireResponse
		decodeFrame(t, remote.nextFrame(t), &strResp)
		var strResult PeerReply
		decodeFrame(t, strResp.Result, &strResult)
		c.Check(string(strResp.ID) == `"job-17"`, "string id reply = %s", strResp.ID)
		c.Check(strResult.C == 3, "string id result = %d, want 3", strResult.C)

		// Several pending calls answered by one array in reverse order.
		var replyA, replyB PeerReply
		callA := peer.Client.Go("Workspace.Sum", PeerArgs{1, 1}, &replyA, nil)
		callB := peer.Client.Go("Workspace.Sum", PeerArgs{2, 2}, &replyB, nil)

		var reqA, reqB wireRequest
		decodeFrame(t, remote.nextFrame(t), &reqA)
		decodeFrame(t, remote.nextFrame(t), &reqB)
		c.Check(string(reqA.ID) == "1" && string(reqB.ID) == "2",
			"pending ids = %s, %s", reqA.ID, reqB.ID)

		shuffled := []map[string]any{
			{"jsonrpc": "2.0", "id": json.RawMessage(reqB.ID), "result": PeerReply{C: 4}},
			{"jsonrpc": "2.0", "id": json.RawMessage(reqA.ID), "result": PeerReply{C: 2}},
		}
		c.Check(remote.writeJSON(shuffled) == nil, "send shuffled response array")

		errA := waitCall(t, callA, "pending call A")
		errB := waitCall(t, callB, "pending call B")
		c.Check(errA == nil && replyA.C == 2, "call A: err=%v reply=%d", errA, replyA.C)
		c.Check(errB == nil && replyB.C == 4, "call B: err=%v reply=%d", errB, replyB.C)
	})

	// Two real Peers start their first call at the same time. Both net/rpc
	// clients use sequence 0, and each inbound request is answered with its
	// own id, so the two pending responses must stay with their own endpoints.
	t.Run("two peers first call at once", func(t *testing.T) {
		taskcheck.Run(t, func(c *taskcheck.C) {
			aConn, bConn := newPipePair(t)
			srvA := newServer(t, new(PeerWorkspace))
			srvB := newServer(t, new(PeerBuild))
			peerA := jsonrpc2.NewPeer(aConn, srvA)
			peerB := jsonrpc2.NewPeer(bConn, srvB)
			t.Cleanup(func() {
				peerA.Close()
				peerB.Close()
			})

			// Both calls begin before either can receive any reply.
			start := make(chan struct{})
			var replyA, replyB PeerReply
			errc := make(chan error, 2)
			go func() {
				<-start
				errc <- peerA.Client.Call("PeerBuild.Add", PeerArgs{11, 22}, &replyA)
			}()
			go func() {
				<-start
				errc <- peerB.Client.Call("PeerWorkspace.Sum", PeerArgs{33, 44}, &replyB)
			}()
			close(start)

			errA := waitErr(t, errc, "peer A first call")
			errB := waitErr(t, errc, "peer B first call")
			c.Check(errA == nil && replyA.C == 33, "peer A: err=%v reply=%d", errA, replyA.C)
			c.Check(errB == nil && replyB.C == 77, "peer B: err=%v reply=%d", errB, replyB.C)
		})
	})
}

// ---------------------------------------------------------------------------
// TestPeerBatchReentry: a request batch whose handlers synchronously re-enter
// the caller, and a shuffled response array completing independent calls.

func TestPeerBatchReentry(t *testing.T) {
	taskcheck.Run(t, func(c *taskcheck.C) {
		peerConn, remoteConn := newPipePair(t)
		peer := jsonrpc2.NewPeer(peerConn, newServer(t, new(PeerBuild)))
		t.Cleanup(func() { peer.Close() })

		remote := newWire(remoteConn)
		t.Cleanup(remote.stopPump)

		// Three re-entrant calls; the third has no id and is a notification.
		const request = `[` +
			`{"jsonrpc":"2.0","id":"job","method":"PeerBuild.Run","params":{"X":19,"Y":23}},` +
			`{"jsonrpc":"2.0","id":0,"method":"PeerBuild.Run","params":{"X":3,"Y":4}},` +
			`{"jsonrpc":"2.0","method":"PeerBuild.Run","params":{"X":2,"Y":1}}` +
			`]`
		c.Check(remote.writeRaw(request) == nil, "write the request batch")

		// Every handler blocks in a reverse Call, so three reverse requests
		// arrive. Answer them in reverse order, echoing each ID verbatim.
		reverses := make([]wireRequest, 3)
		for i := range reverses {
			decodeFrame(t, remote.nextFrame(t), &reverses[i])
			c.Check(reverses[i].Method == "Workspace.Read", "reverse method = %q", reverses[i].Method)
		}
		c.Check(string(reverses[0].ID) != string(reverses[1].ID) &&
			string(reverses[1].ID) != string(reverses[2].ID) &&
			string(reverses[0].ID) != string(reverses[2].ID),
			"reverse request ids must be distinct: %s, %s, %s", reverses[0].ID, reverses[1].ID, reverses[2].ID)

		for i := len(reverses) - 1; i >= 0; i-- {
			var args PeerArgs
			decodeFrame(t, reverses[i].Params, &args)
			resp := map[string]any{
				"jsonrpc": "2.0",
				"id":      json.RawMessage(reverses[i].ID),
				"result":  PeerReply{C: args.A*100 + args.B},
			}
			c.Check(remote.writeJSON(resp) == nil, "reverse response %d", i)
		}

		// The batch completes only after all reverse responses arrived and
		// the existing batch machinery writes the whole response array.
		var replies []wireResponse
		decodeFrame(t, remote.nextFrame(t), &replies)
		c.Check(len(replies) == 2, "batch response count = %d, want 2 (notification does not reply)", len(replies))

		byID := map[string]PeerBuildReply{}
		for _, reply := range replies {
			c.Check(len(reply.Error) == 0, "batch member %s error: %s", reply.ID, reply.Error)
			var result PeerBuildReply
			decodeFrame(t, reply.Result, &result)
			byID[string(reply.ID)] = result
		}
		c.Check(byID[`"job"`] == (PeerBuildReply{Sum: 1923, Target: "workspace"}),
			"job result = %#v", byID[`"job"`])
		c.Check(byID["0"] == (PeerBuildReply{Sum: 304, Target: "workspace"}),
			"id 0 result = %#v", byID["0"])

		// Second scenario: two ordinary calls pending at once, answered by
		// one array with the elements swapped.
		var replyX, replyY PeerReply
		callX := peer.Client.Go("Workspace.Sum", PeerArgs{5, 5}, &replyX, nil)
		callY := peer.Client.Go("Workspace.Sum", PeerArgs{6, 6}, &replyY, nil)

		var reqX, reqY wireRequest
		decodeFrame(t, remote.nextFrame(t), &reqX)
		decodeFrame(t, remote.nextFrame(t), &reqY)

		c.Check(remote.writeJSON([]map[string]any{
			{"jsonrpc": "2.0", "id": json.RawMessage(reqY.ID), "result": PeerReply{C: 12}},
			{"jsonrpc": "2.0", "id": json.RawMessage(reqX.ID), "result": PeerReply{C: 10}},
		}) == nil, "shuffled regular response array")

		errX := waitCall(t, callX, "call X")
		errY := waitCall(t, callY, "call Y")
		c.Check(errX == nil && replyX.C == 10, "call X: err=%v reply=%d", errX, replyX.C)
		c.Check(errY == nil && replyY.C == 12, "call Y: err=%v reply=%d", errY, replyY.C)
	})
}

// ---------------------------------------------------------------------------
// TestPeerBatchSend: Client.Batch wire format, per-member business errors,
// and absence of side effects when preparation fails.

func TestPeerBatchSend(t *testing.T) {
	taskcheck.Run(t, func(c *taskcheck.C) {
		peerConn, remoteConn := newPipePair(t)
		peer := jsonrpc2.NewPeer(peerConn, newServer(t, new(PeerWorkspace)))
		t.Cleanup(func() { peer.Close() })

		remote := newWire(remoteConn)
		t.Cleanup(remote.stopPump)

		// One notification, two successes and one business failure.
		calls := []jsonrpc2.BatchCall{
			{ServiceMethod: "PeerBuild.Add", Args: PeerArgs{3, 4}, Notify: true},
			{ServiceMethod: "PeerBuild.Add", Args: PeerArgs{5, 6}, Reply: new(PeerReply)},
			{ServiceMethod: "PeerBuild.Add", Args: PeerArgs{7, 8}, Reply: new(PeerReply)},
			{ServiceMethod: "PeerBuild.Fail", Args: PeerArgs{1, 1}, Reply: new(PeerReply)},
		}
		errc := make(chan error, 1)
		go func() { errc <- peer.Client.Batch(calls) }()

		// The only write is one complete request array.
		var batch []wireRequest
		decodeFrame(t, remote.nextFrame(t), &batch)
		c.Check(len(batch) == 4, "batch request count = %d, want 4", len(batch))
		if len(batch) == 4 {
			c.Check(len(batch[0].ID) == 0, "notification must not carry an id: %s", batch[0].ID)
			for i := 1; i < 4; i++ {
				c.Check(len(batch[i].ID) != 0, "call %d must carry an id", i)
			}
			c.Check(string(batch[1].ID) != string(batch[2].ID) &&
				string(batch[2].ID) != string(batch[3].ID) &&
				string(batch[1].ID) != string(batch[3].ID),
				"batch ids must be distinct: %s, %s, %s", batch[1].ID, batch[2].ID, batch[3].ID)
			c.Check(string(batch[1].ID) != "0" && string(batch[2].ID) != "0" && string(batch[3].ID) != "0",
				"batch ids must not collide with the regular sequence: %s", batch[1].ID)
			c.Check(batch[1].Method == "PeerBuild.Add" && batch[3].Method == "PeerBuild.Fail",
				"batch methods = %q, %q", batch[1].Method, batch[3].Method)
		}

		// Answer the three non-notification members as one array, shuffled.
		replies := []map[string]any{
			{"jsonrpc": "2.0", "id": json.RawMessage(batch[3].ID), "error": map[string]any{"code": -32000, "message": "build failed"}},
			{"jsonrpc": "2.0", "id": json.RawMessage(batch[2].ID), "result": PeerReply{C: 15}},
			{"jsonrpc": "2.0", "id": json.RawMessage(batch[1].ID), "result": PeerReply{C: 11}},
		}
		c.Check(remote.writeJSON(replies) == nil, "write the batch response array")

		batchErr := waitErr(t, errc, "Batch")
		c.Check(batchErr == nil, "Batch returned %v", batchErr)
		c.Check(calls[0].Error == nil, "notification error: %v", calls[0].Error)
		first, _ := calls[1].Reply.(*PeerReply)
		second, _ := calls[2].Reply.(*PeerReply)
		c.Check(first != nil && first.C == 11, "first reply = %#v, err=%v", calls[1].Reply, calls[1].Error)
		c.Check(second != nil && second.C == 15, "second reply = %#v, err=%v", calls[2].Reply, calls[2].Error)
		c.Check(calls[1].Error == nil && calls[2].Error == nil,
			"successful members: errors = %v, %v", calls[1].Error, calls[2].Error)
		c.Check(calls[3].Error != nil, "business error missing for the failing call")
		if calls[3].Error != nil {
			c.Check(jsonrpc2.ServerError(calls[3].Error).Message == "build failed",
				"business error = %v", calls[3].Error)
		}

		// Preparation failure: the second member cannot be marshalled. Nothing
		// is written and no pending call is left behind. Prove it by making the
		// next regular call and checking that it is the very next frame.
		bad := []jsonrpc2.BatchCall{
			{ServiceMethod: "PeerBuild.Add", Args: PeerArgs{1, 2}, Reply: new(PeerReply)},
			{ServiceMethod: "PeerBuild.Add", Args: PeerBadArgs{A: 1, Ch: make(chan int)}, Reply: new(PeerReply)},
		}
		prepErr := peer.Client.Batch(bad)
		c.Check(prepErr != nil, "Batch with an unmarshalable member returned nil")
		c.Check(bad[0].Error == nil && bad[1].Error == nil,
			"preparation failure set member errors: %v, %v", bad[0].Error, bad[1].Error)

		var sentinelReply PeerReply
		sentinel := peer.Client.Go("PeerBuild.Add", PeerArgs{9, 10}, &sentinelReply, nil)
		var sentinelReq wireRequest
		decodeFrame(t, remote.nextFrame(t), &sentinelReq)
		c.Check(sentinelReq.Method == "PeerBuild.Add" &&
			len(sentinelReq.Params) > 0 && sentinelReq.Params[0] == '{',
			"first frame after failed preparation is not the sentinel call: %s", sentinelReq.Method)

		// The peer is still healthy: answer the sentinel and check it completes.
		c.Check(remote.writeRaw(fmt.Sprintf(`{"jsonrpc":"2.0","id":%s,"result":{"C":19}}`, sentinelReq.ID)) == nil,
			"answer the sentinel call")
		sentinelErr := waitCall(t, sentinel, "sentinel call")
		c.Check(sentinelErr == nil && sentinelReply.C == 19,
			"call after failed batch: err=%v reply=%v", sentinelErr, sentinelReply.C)

		// Pure notification batch: written as one array, then Batch returns
		// without waiting for any reply.
		notes := []jsonrpc2.BatchCall{
			{ServiceMethod: "PeerBuild.Add", Args: PeerArgs{1, 2}, Notify: true},
			{ServiceMethod: "PeerBuild.Add", Args: PeerArgs{3, 4}, Notify: true},
		}
		notifyDone := make(chan error, 1)
		go func() { notifyDone <- peer.Client.Batch(notes) }()

		var notifBatch []wireRequest
		decodeFrame(t, remote.nextFrame(t), &notifBatch)
		c.Check(len(notifBatch) == 2, "notification batch count = %d, want 2", len(notifBatch))
		for i := range notifBatch {
			c.Check(len(notifBatch[i].ID) == 0, "notification %d has id %s", i, notifBatch[i].ID)
		}
		notifyErr := waitErr(t, notifyDone, "notification Batch")
		c.Check(notifyErr == nil, "notification-only Batch returned %v", notifyErr)
		c.Check(notes[0].Error == nil && notes[1].Error == nil,
			"notification members reported errors")

		// The regular Notify path also writes a request without an id.
		notifyDone2 := make(chan error, 1)
		go func() { notifyDone2 <- peer.Client.Notify("PeerBuild.Add", PeerArgs{8, 9}) }()
		var singleNotif wireRequest
		decodeFrame(t, remote.nextFrame(t), &singleNotif)
		c.Check(singleNotif.Method == "PeerBuild.Add" && len(singleNotif.ID) == 0,
			"Notify frame: method=%q id=%s", singleNotif.Method, singleNotif.ID)
		c.Check(waitErr(t, notifyDone2, "Notify") == nil, "Notify returned an error")

		// Ordinary Call must keep its own pending sequence while a batch is
		// in flight; schedule frames explicitly with channels.
		var concReply PeerReply
		concCall := peer.Client.Go("PeerBuild.Add", PeerArgs{10, 11}, &concReply, nil)
		var concReq wireRequest
		decodeFrame(t, remote.nextFrame(t), &concReq)

		concBatch := []jsonrpc2.BatchCall{
			{ServiceMethod: "PeerBuild.Add", Args: PeerArgs{2, 3}, Reply: new(PeerReply)},
		}
		concDone := make(chan error, 1)
		go func() { concDone <- peer.Client.Batch(concBatch) }()

		var bReq []wireRequest
		decodeFrame(t, remote.nextFrame(t), &bReq)
		c.Check(len(bReq) == 1 && string(bReq[0].ID) != string(concReq.ID),
			"concurrent batch id %s collides with call id %s", bReq[0].ID, concReq.ID)

		// Answer batch first, then the regular call.
		c.Check(remote.writeRaw(fmt.Sprintf(`[{"jsonrpc":"2.0","id":%s,"result":{"C":5}}]`, bReq[0].ID)) == nil,
			"answer the concurrent batch")
		bErr := waitErr(t, concDone, "concurrent Batch")
		c.Check(bErr == nil, "concurrent Batch returned %v", bErr)
		c.Check(remote.writeRaw(fmt.Sprintf(`{"jsonrpc":"2.0","id":%s,"result":{"C":21}}`, concReq.ID)) == nil,
			"answer the concurrent call")
		concErr := waitCall(t, concCall, "concurrent call")
		c.Check(concErr == nil && concReply.C == 21, "concurrent call: err=%v reply=%d", concErr, concReply.C)

		// Responses for a batch may also arrive split into separate single
		// objects, in reverse order; each member still completes on its own.
		split := []jsonrpc2.BatchCall{
			{ServiceMethod: "PeerBuild.Add", Args: PeerArgs{1, 1}, Reply: new(PeerReply)},
			{ServiceMethod: "PeerBuild.Add", Args: PeerArgs{2, 2}, Reply: new(PeerReply)},
		}
		splitDone := make(chan error, 1)
		go func() { splitDone <- peer.Client.Batch(split) }()

		var splitReq []wireRequest
		decodeFrame(t, remote.nextFrame(t), &splitReq)
		c.Check(len(splitReq) == 2, "split-response batch count = %d", len(splitReq))
		c.Check(remote.writeRaw(fmt.Sprintf(`{"jsonrpc":"2.0","id":%s,"result":{"C":4}}`, splitReq[1].ID)) == nil,
			"first single-object response")
		c.Check(remote.writeRaw(fmt.Sprintf(`{"jsonrpc":"2.0","id":%s,"result":{"C":2}}`, splitReq[0].ID)) == nil,
			"second single-object response")

		splitErr := waitErr(t, splitDone, "split-response Batch")
		c.Check(splitErr == nil, "split-response Batch returned %v", splitErr)
		splitA, _ := split[0].Reply.(*PeerReply)
		splitB, _ := split[1].Reply.(*PeerReply)
		c.Check(splitA != nil && splitA.C == 2, "split member 0 reply = %#v", split[0].Reply)
		c.Check(splitB != nil && splitB.C == 4, "split member 1 reply = %#v", split[1].Reply)
		c.Check(split[0].Error == nil && split[1].Error == nil,
			"split member errors = %v, %v", split[0].Error, split[1].Error)
	})
}

// ---------------------------------------------------------------------------
// TestPeerShutdown: business errors keep the connection usable; Close ends
// pending calls in both directions, repeats safely, and a partially written
// frame closes the endpoint and releases every waiter.

type failWriteConn struct {
	net.Conn
	mu       sync.Mutex
	failNext bool
}

func (c *failWriteConn) Write(p []byte) (int, error) {
	c.mu.Lock()
	defer c.mu.Unlock()
	if c.failNext {
		c.failNext = false
		half := p[:len(p)/2]
		_, _ = c.Conn.Write(half)
		return len(half), errors.New("broken pipe after partial write")
	}
	return c.Conn.Write(p)
}

func TestPeerShutdown(t *testing.T) {
	taskcheck.Run(t, func(c *taskcheck.C) {
		// A business error is reported but the connection keeps working.
		peerConn, remoteConn := newPipePair(t)
		peer := jsonrpc2.NewPeer(peerConn, newServer(t, new(PeerWorkspace), new(PeerBuild)))
		t.Cleanup(func() { peer.Close() })
		remote := newWire(remoteConn)
		t.Cleanup(remote.stopPump)

		var reply PeerReply
		failDone := make(chan error, 1)
		go func() { failDone <- peer.Client.Call("PeerBuild.Fail", PeerArgs{}, &reply) }()
		var req wireRequest
		decodeFrame(t, remote.nextFrame(t), &req)
		c.Check(remote.writeRaw(fmt.Sprintf(`{"jsonrpc":"2.0","id":%s,"error":{"code":-32000,"message":"build failed"}}`, req.ID)) == nil,
			"answer the failing call")
		failErr := waitErr(t, failDone, "failing call")
		c.Check(failErr != nil, "expected a business error")
		if failErr != nil {
			c.Check(jsonrpc2.ServerError(failErr).Message == "build failed", "business error = %v", failErr)
		}

		// The same connection still serves the next call.
		nextDone := make(chan error, 1)
		var nextReply PeerReply
		go func() { nextDone <- peer.Client.Call("PeerBuild.Add", PeerArgs{2, 2}, &nextReply) }()
		decodeFrame(t, remote.nextFrame(t), &req)
		c.Check(remote.writeRaw(fmt.Sprintf(`{"jsonrpc":"2.0","id":%s,"result":{"C":4}}`, req.ID)) == nil,
			"answer the next call")
		nextErr := waitErr(t, nextDone, "call after business error")
		c.Check(nextErr == nil && nextReply.C == 4, "call after error: err=%v reply=%d", nextErr, nextReply.C)

		// PeerFromContext is nil for plain, one-way entry points.
		c.Check(jsonrpc2.PeerFromContext(context.Background()) == nil,
			"PeerFromContext(context.Background()) != nil")
		plainConn, plainRemote := newPipePair(t)
		plainSrv := newServer(t, new(PeerProbe))
		go plainSrv.ServeCodec(jsonrpc2.NewServerCodec(plainConn, plainSrv))
		plainClient := jsonrpc2.NewClient(plainRemote)
		t.Cleanup(func() { plainClient.Close() })
		var hasPeer bool
		plainErr := plainClient.Call("PeerProbe.HasPeer", PeerProbeArg{jsonrpc2.Ctx{}}, &hasPeer)
		c.Check(plainErr == nil && !hasPeer,
			"ServeCodec request context: err=%v hasPeer=%v", plainErr, hasPeer)

		// Real two-peer setup: pending calls in both directions, then Close.
		aConn, bConn := newPipePair(t)
		started := make(chan struct{}, 4)
		release := make(chan struct{})
		t.Cleanup(func() { close(release) })
		srvA := newServer(t, &PeerBlock{started: started, release: release})
		srvB := newServer(t, &PeerBlock{started: started, release: release})
		peerA := jsonrpc2.NewPeer(aConn, srvA)
		peerB := jsonrpc2.NewPeer(bConn, srvB)
		t.Cleanup(func() {
			peerA.Close()
			peerB.Close()
		})

		pendingA := peerA.Client.Go("PeerBlock.Wait", PeerArgs{1, 2}, new(PeerReply), nil)
		<-started // The B-side handler is blocked.
		pendingB := peerB.Client.Go("PeerBlock.Wait", PeerArgs{3, 4}, new(PeerReply), nil)
		<-started // The A-side handler is blocked.

		// Closing A must terminate A's own pending call ...
		c.Check(peerA.Close() == nil, "first Close")
		errA := waitCall(t, pendingA, "peer A pending call")
		c.Check(errA != nil && errors.Is(errA, rpc.ErrShutdown), "peer A pending error = %v", errA)

		// ... and B's pending call to A as well.
		errB := waitCall(t, pendingB, "peer B pending call")
		c.Check(errB != nil, "peer B pending error = nil")

		// Repeated Close is safe and later calls fail instead of hanging.
		c.Check(peerA.Close() == nil, "second Close")
		c.Check(peerA.Close() == nil, "third Close")
		c.Check(peerB.Close() == nil, "peer B Close")
		lateErr := peerA.Client.Call("PeerBlock.Wait", PeerArgs{1, 1}, new(PeerReply))
		c.Check(lateErr != nil, "call after Close returned nil")

		// A write that fails after only part of the frame reached the wire must
		// close the endpoint and release every batch waiter.
		aConn2, bConn2 := newPipePair(t)
		broken := &failWriteConn{Conn: aConn2, failNext: true}
		brokenPeer := jsonrpc2.NewPeer(broken, newServer(t, new(PeerWorkspace)))
		go func() { // Drain whatever partially reached the wire.
			buf := make([]byte, 4096)
			for {
				if _, err := bConn2.Read(buf); err != nil {
					return
				}
			}
		}()

		partialCalls := []jsonrpc2.BatchCall{
			{ServiceMethod: "PeerBuild.Add", Args: PeerArgs{1, 2}, Reply: new(PeerReply)},
			{ServiceMethod: "PeerBuild.Add", Args: PeerArgs{3, 4}, Reply: new(PeerReply)},
		}
		partialDone := make(chan error, 1)
		go func() { partialDone <- brokenPeer.Client.Batch(partialCalls) }()
		partialErr := waitErr(t, partialDone, "partially written Batch")
		c.Check(partialErr != nil, "Batch over a broken connection returned nil")
		c.Check(partialCalls[0].Error == nil && partialCalls[1].Error == nil,
			"partial write should fail the whole batch, not members")
		c.Check(brokenPeer.Close() == nil, "Close after partial write")
		callErr := brokenPeer.Client.Call("PeerBuild.Add", PeerArgs{1, 1}, new(PeerReply))
		c.Check(callErr != nil, "call after partial-write shutdown returned nil")
	})
}
