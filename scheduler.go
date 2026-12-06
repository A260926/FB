// Copyright IBM Corp. 2014, 2026
// SPDX-License-Identifier: MPL-2.0

package yamux

import (
	"bytes"
	"sync"
	"sync/atomic"
)

const (
	// defaultSchedulerMaxFrame is the default maximum payload size of a
	// single data frame emitted by the send scheduler.
	defaultSchedulerMaxFrame = 16 * 1024

	// defaultSchedulerMaxQueue is the default bound on the number of frames
	// of each class the send scheduler buffers.
	defaultSchedulerMaxQueue = 64

	// defaultSchedulerMaxBytes is the default bound on the number of payload
	// bytes the send scheduler buffers.
	defaultSchedulerMaxBytes = 4 * 1024 * 1024
)

// schedItem is a single frame tracked by the sendScheduler.
type schedItem struct {
	ready     *sendReady
	stream    *Stream // nil only for session control frames
	remaining int     // unsent payload bytes of ready.Body
	isClose   bool    // FIN: ordered after the stream's queued data

	// Fields parsed from the header of stream data frames so that the
	// scheduler can fragment them into multiple wire frames.
	msgType  uint8
	flags    uint16
	streamID uint32
	first    bool // the next fragment is the first, carrying the flags
}

// schedStream holds the per-stream scheduling state: a FIFO of queued
// frames and the deficit counter used by the weighted round robin.
type schedStream struct {
	stream  *Stream
	items   []*schedItem
	deficit int64
	inRing  bool
}

// schedFrame is a unit of work handed to the send loop: a header followed
// by up to bodyLen payload bytes taken from the front of ready.Body.
type schedFrame struct {
	ready   *sendReady
	hdr     []byte
	bodyLen int
	last    bool // last fragment of ready: signal ready.Err once written
}

// sendScheduler implements weighted fair queueing of outbound frames.
//
// Frames fall into two classes:
//
//   - control frames (window updates, pings, goaways, resets, and FINs
//     whose stream has no queued data) are sent ahead of any queued data;
//   - data frames are queued per stream and served deficit round robin
//     with a quantum proportional to the stream's send weight, so streams
//     share the connection in proportion to their weights in bytes.
//
// Large writes are fragmented into frames of at most maxFrame payload
// bytes so a single stream cannot monopolize the connection, and a FIN is
// only promoted to the control class once the data accepted before it has
// been flushed, so it can never overtake the stream's own body.
//
// The scheduler only ever holds data that had send window available when
// it was submitted, so a window-starved stream never occupies a round.
// Both the number of buffered frames and the number of buffered payload
// bytes are bounded, and streams that are reset or force-closed have
// their queued frames dropped and their waiters released.
type sendScheduler struct {
	maxFrame int
	maxItems int
	maxBytes int

	mu           sync.Mutex
	control      []*schedItem
	controlItems int
	dataItems    int
	dataBytes    int
	streams      map[*Stream]*schedStream
	ring         []*schedStream
	cur          *schedStream
	hdrBuf       []byte
}

// newSendScheduler builds a scheduler from the session configuration,
// applying defaults for unset values.
func newSendScheduler(config *Config) *sendScheduler {
	maxFrame := int(config.SchedulerMaxFrameSize)
	if maxFrame <= 0 {
		maxFrame = defaultSchedulerMaxFrame
	}
	maxItems := config.SchedulerMaxQueue
	if maxItems <= 0 {
		maxItems = defaultSchedulerMaxQueue
	}
	maxBytes := int(config.SchedulerMaxBytes)
	if maxBytes <= 0 {
		maxBytes = defaultSchedulerMaxBytes
	}
	return &sendScheduler{
		maxFrame: maxFrame,
		maxItems: maxItems,
		maxBytes: maxBytes,
		streams:  make(map[*Stream]*schedStream),
		hdrBuf:   make([]byte, headerSize),
	}
}

// enqueue adds a frame to the scheduler, returning false if the frame's
// class is at capacity and the caller should retry later.
func (sc *sendScheduler) enqueue(ready *sendReady) bool {
	// Read the body length under the body lock: a timed-out waiter may
	// be swapping the buffer for a private copy concurrently.
	ready.mu.Lock()
	bodyLen := len(ready.Body)
	ready.mu.Unlock()

	it := &schedItem{
		ready:     ready,
		stream:    ready.stream,
		remaining: bodyLen,
		isClose:   ready.isClose,
	}

	sc.mu.Lock()
	defer sc.mu.Unlock()

	// Session control frames bypass the data queues entirely.
	if it.stream == nil {
		if sc.controlItems >= sc.maxItems {
			return false
		}
		sc.control = append(sc.control, it)
		sc.controlItems++
		return true
	}

	st := sc.streams[it.stream]

	if it.isClose {
		// A FIN must follow any data already accepted from the same
		// stream; with no data queued it is an ordinary control frame.
		if st != nil && len(st.items) > 0 {
			st.items = append(st.items, it)
			sc.dataItems++
			return true
		}
		if sc.controlItems >= sc.maxItems {
			return false
		}
		sc.control = append(sc.control, it)
		sc.controlItems++
		return true
	}

	// Data frames are bounded in both count and total payload bytes. A
	// frame is always accepted into an empty queue so that a body larger
	// than the byte limit cannot deadlock the session.
	if sc.dataItems >= sc.maxItems || sc.dataBytes+it.remaining > sc.maxBytes {
		if sc.dataItems > 0 {
			return false
		}
	}

	// Parse the header so the body can be fragmented later.
	hdr := header(ready.Hdr)
	it.msgType = hdr.MsgType()
	it.flags = hdr.Flags()
	it.streamID = hdr.StreamID()
	it.first = true

	if st == nil {
		st = &schedStream{stream: it.stream}
		sc.streams[it.stream] = st
	}
	st.items = append(st.items, it)
	sc.dataItems++
	sc.dataBytes += it.remaining
	sc.activate(st)
	return true
}

// activate adds a stream to the round robin ring if it is not already
// scheduled. The caller must hold mu.
func (sc *sendScheduler) activate(st *schedStream) {
	if sc.cur != st && !st.inRing {
		st.inRing = true
		sc.ring = append(sc.ring, st)
	}
}

// next returns the next unit of work to write to the connection, or nil
// if the scheduler is empty.
func (sc *sendScheduler) next() *schedFrame {
	sc.mu.Lock()
	defer sc.mu.Unlock()

	for {
		// Control frames always bypass queued data.
		if len(sc.control) > 0 {
			it := sc.control[0]
			sc.control[0] = nil
			sc.control = sc.control[1:]
			sc.controlItems--
			return &schedFrame{ready: it.ready, hdr: it.ready.Hdr, last: true}
		}

		st := sc.cur
		if st == nil {
			if len(sc.ring) == 0 {
				return nil
			}
			st = sc.ring[0]
			sc.ring[0] = nil
			sc.ring = sc.ring[1:]
			st.inRing = false
			weight := atomic.LoadUint32(&st.stream.sendWeight)
			if weight == 0 {
				weight = 1
			}
			st.deficit += int64(weight) * int64(sc.maxFrame)
			sc.cur = st
		}

		if len(st.items) == 0 {
			// The queue drained; reset the deficit so an idle stream
			// cannot accumulate credit while others are sending.
			st.deficit = 0
			delete(sc.streams, st.stream)
			sc.cur = nil
			continue
		}

		it := st.items[0]
		if it.isClose {
			// The stream's data has been flushed, so the FIN may now
			// bypass other streams' data like any control frame.
			st.items[0] = nil
			st.items = st.items[1:]
			sc.dataItems--
			sc.control = append(sc.control, it)
			sc.controlItems++
			continue
		}

		n := it.remaining
		if n > sc.maxFrame {
			n = sc.maxFrame
		}
		if int64(n) > st.deficit {
			// The stream's allowance for this round is spent; move it
			// to the tail of the ring and try the next stream.
			sc.cur = nil
			sc.activate(st)
			continue
		}

		st.deficit -= int64(n)
		it.remaining -= n
		sc.dataBytes -= n
		last := it.remaining == 0
		if last {
			st.items[0] = nil
			st.items = st.items[1:]
			sc.dataItems--
		}
		if len(st.items) == 0 {
			st.deficit = 0
			delete(sc.streams, st.stream)
			sc.cur = nil
		}

		var hdr []byte
		if it.first && last {
			// The body fits in a single frame: use the header exactly
			// as the stream encoded it.
			hdr = it.ready.Hdr
		} else {
			// Fragment: only the first fragment carries the flags.
			var flags uint16
			if it.first {
				flags = it.flags
			}
			hdr = sc.hdrBuf
			header(hdr).encode(it.msgType, flags, it.streamID, uint32(n))
		}
		it.first = false
		return &schedFrame{ready: it.ready, hdr: hdr, bodyLen: n, last: last}
	}
}

// purge drops all frames queued for the given stream and releases their
// waiters with err. Frames already checked out by the send loop are not
// affected.
func (sc *sendScheduler) purge(stream *Stream, err error) {
	sc.mu.Lock()
	defer sc.mu.Unlock()

	if st := sc.streams[stream]; st != nil {
		for _, it := range st.items {
			if !it.isClose {
				sc.dataBytes -= it.remaining
			}
			sc.dataItems--
			asyncSendErr(it.ready.Err, err)
		}
		delete(sc.streams, stream)
		if sc.cur == st {
			sc.cur = nil
		}
		if st.inRing {
			st.inRing = false
			for i, other := range sc.ring {
				if other == st {
					sc.ring = append(sc.ring[:i], sc.ring[i+1:]...)
					break
				}
			}
		}
	}

	// The stream may also have a FIN waiting in the control queue.
	for i := 0; i < len(sc.control); i++ {
		if it := sc.control[i]; it.stream == stream {
			sc.control = append(sc.control[:i], sc.control[i+1:]...)
			sc.controlItems--
			asyncSendErr(it.ready.Err, err)
			i--
		}
	}
}

// sendLoopScheduled is the send loop used when the session send scheduler
// is enabled. It ingests frames from the send channel into the scheduler
// and writes them out in scheduled order, fragmenting large bodies so
// that no single write can monopolize the connection.
func (s *Session) sendLoopScheduled() error {
	sched := s.scheduler
	var bodyBuf bytes.Buffer
	var pending *sendReady

	for {
		// Check for shutdown before doing any work so that a full
		// scheduler cannot keep the send loop alive.
		select {
		case <-s.shutdownCh:
			return nil
		default:
		}

		// Ingest new frames while the scheduler has capacity. At most
		// one frame is held back in pending, keeping the total queue
		// bounded by the scheduler limits.
		if pending != nil && sched.enqueue(pending) {
			pending = nil
		}
		if pending == nil {
		ingest:
			for {
				select {
				case ready := <-s.sendCh:
					if !sched.enqueue(ready) {
						pending = ready
						break ingest
					}
				case <-s.shutdownCh:
					return nil
				default:
					break ingest
				}
			}
		}

		frame := sched.next()
		for frame == nil {
			// The scheduler is empty, so an enqueue is guaranteed to
			// have capacity; block until there is work or we shut down.
			select {
			case ready := <-s.sendCh:
				if !sched.enqueue(ready) {
					pending = ready
				}
			case <-s.shutdownCh:
				return nil
			}
			frame = sched.next()
		}

		// Send the header if there is one.
		if frame.hdr != nil {
			if _, err := s.conn.Write(frame.hdr); err != nil {
				s.logger.Printf("[ERR] yamux: Failed to write header: %v", err)
				asyncSendErr(frame.ready.Err, err)
				return err
			}
		}

		if frame.bodyLen > 0 {
			// Copy the fragment out from under the caller's buffer
			// before writing, mirroring the unscheduled send loop.
			ready := frame.ready
			ready.mu.Lock()
			bodyBuf.Reset()
			if _, err := bodyBuf.Write(ready.Body[:frame.bodyLen]); err != nil {
				ready.mu.Unlock()
				s.logger.Printf("[ERR] yamux: Failed to copy body into buffer: %v", err)
				asyncSendErr(ready.Err, err)
				return err
			}
			ready.Body = ready.Body[frame.bodyLen:]
			if frame.last {
				ready.Body = nil
			}
			ready.mu.Unlock()

			if _, err := s.conn.Write(bodyBuf.Bytes()); err != nil {
				s.logger.Printf("[ERR] yamux: Failed to write body: %v", err)
				asyncSendErr(ready.Err, err)
				return err
			}
		}

		if frame.last {
			asyncSendErr(frame.ready.Err, nil)
		}
	}
}
