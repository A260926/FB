package jsonrpc2

import (
	"context"
	"encoding/json"
	"errors"
	"io"
	"net/rpc"
	"sync"
)

// batchIDBase is the first request ID used by [Client.Batch]. Regular Call and
// Go requests get their IDs from net/rpc, which starts at 0 and grows by one
// for every request. Batch IDs start far above any realistic sequence of
// regular calls so the two kinds of pending requests can never collide.
const batchIDBase = uint64(1) << 32

// BatchCall describes a single member of a batch request sent by [Client.Batch].
type BatchCall struct {
	ServiceMethod string
	Args          any
	Reply         any
	Notify        bool
	Error         error
}

type peerContextKey struct{}

// PeerFromContext returns the [Client] which should be used to make
// reverse calls from inside an RPC method served by a [Peer], or nil
// if ctx doesn't belong to a Peer (for example if the request was served
// by ServeConn, HTTPHandler or NewServerCodec).
func PeerFromContext(ctx context.Context) *Client {
	if ctx == nil {
		return nil
	}
	ep, _ := ctx.Value(peerContextKey{}).(*peerEndpoint)
	if ep == nil {
		return nil
	}
	// clientReady is closed before NewPeer returns, so this never blocks for
	// a request that could have been dispatched. After Close the client is
	// still returned; its calls simply fail with rpc.ErrShutdown.
	<-ep.clientReady
	ep.mu.Lock()
	client := ep.client
	ep.mu.Unlock()
	return client
}

// Peer is a bidirectional JSON-RPC 2.0 endpoint: it serves requests arriving
// on conn and, at the same time, can call the other side of the same
// connection using Client.
//
// Both ends of a connection may create a Peer and call each other
// concurrently. The Peer owns conn: its Close method closes the endpoint,
// terminates all pending calls in both directions and is safe to call
// multiple times.
type Peer struct {
	// Client is used to call the other side of the connection.
	// It provides all methods of net/rpc Client as well as Notify and Batch.
	Client *Client

	ep *peerEndpoint
}

// NewPeer returns a bidirectional JSON-RPC 2.0 endpoint on conn which
// serves requests using srv. If srv is nil then [rpc.DefaultServer] is used.
//
// NewPeer starts reading messages from conn immediately. Incoming requests
// are dispatched without blocking the read loop, so a request handler may
// synchronously call the other side via PeerFromContext(ctx).Client.
func NewPeer(conn io.ReadWriteCloser, srv *rpc.Server) *Peer {
	if srv == nil {
		srv = rpc.DefaultServer
	}
	_ = srv.Register(JSONRPC2{})

	ep := &peerEndpoint{
		conn:         conn,
		dec:          json.NewDecoder(conn),
		srv:          srv,
		done:         make(chan struct{}),
		clientReady:  make(chan struct{}),
		batchPending: make(map[uint64]*batchMember),
		batchSeq:     batchIDBase,
	}
	ep.w = &peerWriter{conn: conn, onErr: ep.shutdown}
	ep.ctx = context.WithValue(context.Background(), peerContextKey{}, ep)

	pc := &peerClient{ep: ep}
	rpcClient := rpc.NewClientWithCodec(pc)
	client := &Client{Client: rpcClient, codec: pc, peer: pc}
	ep.client = client
	close(ep.clientReady)

	return &Peer{Client: client, ep: ep}
}

// Close closes the endpoint and terminates all pending calls in both
// directions. It always returns nil and is safe to call multiple times.
func (p *Peer) Close() error {
	_ = p.Client.Close() // Marks the client as closing and closes the codec.
	p.ep.shutdown(rpc.ErrShutdown)
	return nil
}

// peerWriter serializes whole JSON messages written concurrently by client
// requests, batch requests, server replies and reverse calls.
type peerWriter struct {
	mu    sync.Mutex
	conn  io.Writer
	onErr func(error)
}

func (w *peerWriter) Write(p []byte) (int, error) {
	w.mu.Lock()
	defer w.mu.Unlock()
	n, err := w.conn.Write(p)
	if err == nil && n < len(p) {
		err = io.ErrShortWrite
	}
	if err != nil && w.onErr != nil {
		w.onErr(err)
	}
	return n, err
}

type batchMember struct {
	call *BatchCall
	wait *batchWait
}

type batchWait struct {
	mu        sync.Mutex
	remaining int
	err       error
	finished  bool
	done      chan struct{}
}

func (w *batchWait) complete() {
	w.mu.Lock()
	w.remaining--
	if w.remaining == 0 && !w.finished {
		w.finished = true
		close(w.done)
	}
	w.mu.Unlock()
}

func (w *batchWait) abort(err error) {
	w.mu.Lock()
	if !w.finished {
		w.err = err
		w.finished = true
		close(w.done)
	}
	w.mu.Unlock()
}

type peerEndpoint struct {
	conn io.ReadWriteCloser
	w    *peerWriter
	dec  *json.Decoder
	srv  *rpc.Server
	ctx  context.Context

	client *Client // set before clientReady is closed.

	done         chan struct{}
	clientReady  chan struct{}
	shutdownOnce sync.Once

	mu           sync.Mutex
	err          error
	batchPending map[uint64]*batchMember
	waits        []*batchWait

	batchMu  sync.Mutex
	batchSeq uint64
}

func (ep *peerEndpoint) shutdown(err error) {
	ep.shutdownOnce.Do(func() {
		if err == nil {
			err = rpc.ErrShutdown
		}
		// Unblock any WriteRequest in progress before terminating waiters.
		_ = ep.conn.Close()
		ep.mu.Lock()
		if ep.err == nil {
			ep.err = err
		}
		waits := ep.waits
		ep.waits = nil
		ep.batchPending = nil
		ep.mu.Unlock()

		for _, w := range waits {
			w.abort(err)
		}
		close(ep.done)
	})
}

func (ep *peerEndpoint) closedErr() error {
	ep.mu.Lock()
	defer ep.mu.Unlock()
	return ep.err
}

func (ep *peerEndpoint) writeFrame(frame []byte) error {
	if err := ep.closedErr(); err != nil {
		return err
	}
	_, err := ep.w.Write(frame)
	return err
}

// oneShotConn feeds exactly one already-decoded JSON message to the net/rpc
// server codec and writes its replies through the shared peer writer.
type oneShotConn struct {
	data []byte
	off  int
	w    *peerWriter
}

func (c *oneShotConn) Read(p []byte) (int, error) {
	if c.off >= len(c.data) {
		return 0, io.EOF
	}
	n := copy(p, c.data[c.off:])
	c.off += n
	return n, nil
}

func (c *oneShotConn) Write(p []byte) (int, error) { return c.w.Write(p) }

func (c *oneShotConn) Close() error { return nil }

func newPeerServerCodec(ctx context.Context, conn io.ReadWriteCloser, srv *rpc.Server) *serverCodec {
	return &serverCodec{
		dec:     json.NewDecoder(conn),
		enc:     json.NewEncoder(conn),
		c:       conn,
		srv:     srv,
		ctx:     ctx,
		pending: make(map[uint64]*json.RawMessage),
	}
}

// serve executes one already-read JSON message (a request, a batch of
// requests, or a batch of responses misclassified elsewhere) using the
// configured rpc.Server. It runs in its own goroutine so the read loop
// never waits for a method to finish.
func (ep *peerEndpoint) serve(raw json.RawMessage) {
	data := make([]byte, 0, len(raw)+1)
	data = append(data, raw...)
	data = append(data, '\n')
	codec := newPeerServerCodec(ep.ctx, &oneShotConn{data: data, w: ep.w}, ep.srv)
	_ = ep.srv.ServeRequest(codec)
}

type peerClient struct {
	ep *peerEndpoint

	queue []*clientResponse // regular responses extracted from a response batch
	cur   *clientResponse   // response currently being delivered to net/rpc
}

func (pc *peerClient) WriteRequest(r *rpc.Request, param any) error {
	if r.Seq == seqNotify {
		frame, err := buildClientRequest(nil, r.ServiceMethod, param)
		if err != nil {
			return err
		}
		return pc.ep.writeFrame(frame)
	}

	frame, err := buildClientRequest(&r.Seq, r.ServiceMethod, param)
	if err != nil {
		return err
	}
	if err := pc.ep.closedErr(); err != nil {
		return err
	}
	return pc.ep.writeFrame(frame)
}

func buildClientRequest(id *uint64, method string, param any) ([]byte, error) {
	params, err := marshalClientParams(param)
	if err != nil {
		return nil, err
	}
	req := clientRequest{Version: protoVer, Method: method, ID: id}
	if params != nil {
		req.Params = params
	}
	b, err := json.Marshal(&req)
	if err != nil {
		return nil, NewError(errInternal.Code, err.Error())
	}
	return append(b, '\n'), nil
}

func marshalClientParams(param any) (json.RawMessage, error) {
	if param == nil {
		return nil, nil
	}
	omit, err := omitParams(param)
	if err != nil {
		return nil, err
	}
	if omit {
		return nil, nil
	}
	b, err := json.Marshal(param)
	if err != nil {
		return nil, NewError(errInternal.Code, err.Error())
	}
	return b, nil
}

func (pc *peerClient) ReadResponseHeader(r *rpc.Response) error {
	for {
		if len(pc.queue) != 0 {
			resp := pc.queue[0]
			pc.queue[0] = nil
			pc.queue = pc.queue[1:]
			return pc.deliver(r, resp)
		}

		var raw json.RawMessage
		err := pc.ep.dec.Decode(&raw)
		if err != nil {
			pc.ep.shutdown(err)
			if errors.Is(pc.ep.closedErr(), rpc.ErrShutdown) {
				// Local Close: let net/rpc report rpc.ErrShutdown to callers.
				return io.EOF
			}
			return err
		}

		resp, err := pc.ep.routeIncoming(raw, pc)
		if err != nil {
			pc.ep.shutdown(err)
			return err
		}
		if resp != nil {
			return pc.deliver(r, resp)
		}
		select {
		case <-pc.ep.done:
			return io.EOF
		default:
		}
	}
}

func (pc *peerClient) deliver(r *rpc.Response, resp *clientResponse) error {
	pc.cur = resp
	r.Error = ""
	r.Seq = *resp.ID
	if resp.Error != nil {
		r.Error = resp.Error.Error()
	}
	return nil
}

func (pc *peerClient) ReadResponseBody(x any) error {
	resp := pc.cur
	pc.cur = nil
	if x == nil || resp == nil || resp.Result == nil {
		return nil
	}
	return unmarshalClientResult(resp, x)
}

func unmarshalClientResult(resp *clientResponse, x any) error {
	err := json.Unmarshal(*resp.Result, x)
	if err != nil {
		e := NewError(errInternal.Code, err.Error())
		e.Data = NewError(errInternal.Code, "some other Call failed to unmarshal Reply")
		return e
	}
	return nil
}

func (pc *peerClient) Close() error {
	pc.ep.shutdown(rpc.ErrShutdown)
	return nil
}

func isJSONArray(raw json.RawMessage) bool {
	for i := 0; i < len(raw); i++ {
		switch raw[i] {
		case ' ', '\t', '\r', '\n':
			continue
		case '[':
			return true
		default:
			return false
		}
	}
	return false
}

type jsonObjectKind int

const (
	jsonObjectInvalid jsonObjectKind = iota
	jsonObjectRequest
	jsonObjectResponse
)

// classifyJSONObject inspects an already decoded JSON value and reports
// whether it is a Request (has "method"), a Response (has "id" but no
// "method"), or something else. Classification is intentionally lenient:
// structurally valid but protocol-invalid requests are still served so
// net/rpc can produce the proper JSON-RPC error reply.
func classifyJSONObject(raw json.RawMessage) jsonObjectKind {
	var o map[string]json.RawMessage
	if err := json.Unmarshal(raw, &o); err != nil || o == nil {
		return jsonObjectInvalid
	}
	if _, ok := o["method"]; ok {
		return jsonObjectRequest
	}
	if _, ok := o["id"]; ok {
		return jsonObjectResponse
	}
	return jsonObjectInvalid
}

func (ep *peerEndpoint) routeIncoming(raw json.RawMessage, pc *peerClient) (*clientResponse, error) {
	if isJSONArray(raw) {
		return nil, ep.routeIncomingArray(raw, pc)
	}

	switch classifyJSONObject(raw) {
	case jsonObjectRequest:
		go ep.serve(raw)
		return nil, nil
	case jsonObjectInvalid:
		return nil, badResponse(raw)
	}

	resp := new(clientResponse)
	if err := resp.UnmarshalJSON(raw); err != nil {
		return nil, err
	}
	if resp.ID == nil {
		// An untargeted error reply (for example a reply to a malformed
		// inbound request) cannot belong to any of our pending calls.
		return nil, nil
	}
	if ep.completeBatch(*resp.ID, resp) {
		return nil, nil
	}
	return resp, nil
}

func (ep *peerEndpoint) routeIncomingArray(raw json.RawMessage, pc *peerClient) error {
	var elems []json.RawMessage
	if err := json.Unmarshal(raw, &elems); err != nil {
		return badResponse(raw)
	}
	if len(elems) == 0 {
		return nil
	}

	// Only pure request batches and pure response batches are supported.
	// An array containing any Response object is a response batch; an array
	// with no Response object is a request batch (possibly with malformed
	// members, which the server answers with error replies). A mix of both
	// kinds is ignored.
	hasResponse := false
	hasRequestOrInvalid := false
	for _, elem := range elems {
		switch classifyJSONObject(elem) {
		case jsonObjectRequest:
			hasRequestOrInvalid = true
		case jsonObjectResponse:
			hasResponse = true
		default:
			hasRequestOrInvalid = true
		}
	}
	if hasResponse && hasRequestOrInvalid {
		return nil
	}
	if hasRequestOrInvalid {
		go ep.serve(raw)
		return nil
	}

	// Pure response batch: complete batch members by their IDs, queue any
	// responses belonging to regular calls for net/rpc's input loop.
	for _, elem := range elems {
		resp := new(clientResponse)
		if err := resp.UnmarshalJSON(elem); err != nil {
			continue
		}
		if resp.ID == nil {
			continue
		}
		if ep.completeBatch(*resp.ID, resp) {
			continue
		}
		pc.queue = append(pc.queue, resp)
	}
	return nil
}

// completeBatch delivers resp to a pending batch member. It reports
// whether a member with this ID was registered. Member fields are written
// while holding ep.mu so a concurrent shutdown cannot abort the wait and
// hand the member slice back to Batch before its errors are final.
func (ep *peerEndpoint) completeBatch(id uint64, resp *clientResponse) bool {
	ep.mu.Lock()
	member := ep.batchPending[id]
	if member == nil {
		ep.mu.Unlock()
		return false
	}
	delete(ep.batchPending, id)

	if resp.Error != nil {
		member.call.Error = resp.Error
	} else if member.call.Reply != nil && resp.Result != nil {
		if err := unmarshalClientResult(resp, member.call.Reply); err != nil {
			member.call.Error = err
		}
	}
	member.wait.complete()
	ep.mu.Unlock()
	return true
}

// Batch sends calls as a single JSON-RPC 2.0 request array. Non-notification
// calls wait for their own response; business errors are stored in the
// corresponding BatchCall.Error and do not make Batch itself fail.
//
// Batch returns an error only if the batch cannot be prepared (nothing is
// sent in that case) or if the connection fails.
func (c *Client) Batch(calls []BatchCall) error {
	if c.peer == nil {
		return NewError(errInternal.Code, "batch is not supported by this client")
	}
	return c.peer.batch(calls)
}

func (pc *peerClient) batch(calls []BatchCall) error {
	if len(calls) == 0 {
		return nil
	}

	// Phase 1: encode every member's parameters before registering or
	// writing anything, so a bad member cannot leave earlier ones sent
	// with nobody waiting for their replies.
	params := make([]json.RawMessage, len(calls))
	for i := range calls {
		p, err := marshalClientParams(calls[i].Args)
		if err != nil {
			return err
		}
		params[i] = p
	}

	// Phase 2: assemble the whole frame. IDs are reserved only after
	// every member encoded successfully.
	pc.ep.batchMu.Lock()
	start := pc.ep.batchSeq
	reqs := make([]json.RawMessage, len(calls))
	ids := make([]uint64, len(calls))
	id := start
	for i := range calls {
		var idp *uint64
		if !calls[i].Notify {
			ids[i] = id
			id++
			idp = &ids[i]
		}
		req := clientRequest{Version: protoVer, Method: calls[i].ServiceMethod, ID: idp}
		if params[i] != nil {
			req.Params = params[i]
		}
		b, err := json.Marshal(&req)
		if err != nil {
			pc.ep.batchMu.Unlock()
			return NewError(errInternal.Code, err.Error())
		}
		reqs[i] = b
	}
	pc.ep.batchSeq = id
	pc.ep.batchMu.Unlock()

	size := 2 // '[' and ']'
	for _, b := range reqs {
		size += len(b) + 1
	}
	frame := make([]byte, 0, size)
	frame = append(frame, '[')
	for i, b := range reqs {
		if i != 0 {
			frame = append(frame, ',')
		}
		frame = append(frame, b...)
	}
	frame = append(frame, ']', '\n')

	remaining := 0
	for i := range calls {
		calls[i].Error = nil
		if !calls[i].Notify {
			remaining++
		}
	}
	if remaining == 0 {
		// Pure notification batch: no reply is expected.
		return pc.ep.writeFrame(frame)
	}

	wait := &batchWait{remaining: remaining, done: make(chan struct{})}
	pc.ep.mu.Lock()
	if pc.ep.err != nil {
		err := pc.ep.err
		pc.ep.mu.Unlock()
		return err
	}
	for i := range calls {
		if calls[i].Notify {
			continue
		}
		pc.ep.batchPending[ids[i]] = &batchMember{call: &calls[i], wait: wait}
	}
	pc.ep.waits = append(pc.ep.waits, wait)
	pc.ep.mu.Unlock()

	if err := pc.ep.writeFrame(frame); err != nil {
		return err
	}

	<-wait.done
	ep := pc.ep
	ep.mu.Lock()
	for i, w := range ep.waits {
		if w == wait {
			ep.waits = append(ep.waits[:i], ep.waits[i+1:]...)
			break
		}
	}
	ep.mu.Unlock()
	return wait.err
}
