package melody

import (
	"net"
	"net/http"
	"sync"
	"time"

	"github.com/gorilla/websocket"
)

// messageWriter is the blocking write end used by writeRaw. *websocket.Conn
// satisfies it; tests may substitute a scripted blocking sink to pin down the
// exact queue/pump scheduling.
type messageWriter interface {
	SetWriteDeadline(t time.Time) error
	WriteMessage(messageType int, data []byte) error
}

// Session wrapper around websocket connections.
type Session struct {
	Request    *http.Request
	Keys       map[string]any
	conn       *websocket.Conn
	writer     messageWriter // defaults to conn; injectable for tests
	queue      *writeQueue
	outputDone chan struct{}
	melody     *Melody
	open       bool
	rwmutex    sync.RWMutex
}

func (s *Session) writeMessage(message envelope) {
	if s.closed() {
		s.melody.errorHandler(s, ErrWriteClosed)
		return
	}

	if err := s.queue.enqueueBarrier(message); err != nil {
		s.melody.errorHandler(s, err)
	}
}

// writeKeyed enqueues a coalesceable state message carrying a business key.
// It returns true when an already-queued same-key entry was replaced in
// place. Queue-full and closed sessions are reported through the error
// handler, matching the ordinary Write path.
func (s *Session) writeKeyed(key string, message envelope) bool {
	if s.closed() {
		s.melody.errorHandler(s, ErrWriteClosed)
		return false
	}

	replaced, err := s.queue.enqueueKeyed(key, message)
	if err != nil {
		s.melody.errorHandler(s, err)
		return false
	}

	return replaced
}

// queueCloseFrame enqueues a close/control frame that must not be dropped by
// coalescing or buffer pressure.
func (s *Session) queueCloseFrame(message envelope) {
	message.t = websocket.CloseMessage
	s.queue.enqueueClose(message)
}

func (s *Session) writeRaw(message envelope) error {
	if s.closed() {
		return ErrWriteClosed
	}

	// Use per-message deadline if specified, otherwise use global config
	deadline := message.writeWait
	if deadline == 0 {
		deadline = s.melody.Config.WriteWait
	}

	writer := s.writer
	if writer == nil {
		writer = s.conn
	}

	if err := writer.SetWriteDeadline(time.Now().Add(deadline)); err != nil {
		return err
	}

	return writer.WriteMessage(message.t, message.msg)
}

func (s *Session) closed() bool {
	s.rwmutex.RLock()
	defer s.rwmutex.RUnlock()

	return !s.open
}

func (s *Session) close() {
	s.rwmutex.Lock()
	open := s.open
	s.open = false
	s.rwmutex.Unlock()
	if open {
		if s.conn != nil {
			s.conn.Close()
		}
		close(s.outputDone)
	}
}

func (s *Session) ping() {
	s.writeRaw(envelope{t: websocket.PingMessage, msg: []byte{}})
}

func (s *Session) writePump() {
	ticker := time.NewTicker(s.melody.Config.PingPeriod)
	defer ticker.Stop()
	defer s.close()

	for {
		select {
		case <-s.queue.wake:
		case <-ticker.C:
			s.ping()
			continue
		case <-s.outputDone:
			return
		}

		// Drain everything that is currently waiting. Each pop atomically
		// removes the head from the queue and its coalescing index, so the
		// entry below is exclusively owned by this goroutine and the blocking
		// write is the single serialization point for wire ordering.
		for {
			// Service a due ping between queued writes so a long backlog does
			// not starve the heartbeat.
			select {
			case <-ticker.C:
				s.ping()
			default:
			}

			entry, ok := s.queue.pop()
			if !ok {
				break
			}

			msg := entry.env
			if err := s.writeRaw(msg); err != nil {
				s.melody.errorHandler(s, err)
				return
			}

			if msg.t == websocket.CloseMessage {
				return
			}

			// The write above returned nil, so the frame really reached the
			// write end. Only now report the sent result; replaced-away
			// entries never reach this point and therefore never emit a
			// sent callback.
			if msg.t == websocket.TextMessage {
				s.melody.messageSentHandler(s, msg.msg)
			}

			if msg.t == websocket.BinaryMessage {
				s.melody.messageSentHandlerBinary(s, msg.msg)
			}
		}
	}
}

func (s *Session) readPump() {
	s.conn.SetReadLimit(s.melody.Config.MaxMessageSize)
	s.conn.SetReadDeadline(time.Now().Add(s.melody.Config.PongWait))

	s.conn.SetPongHandler(func(string) error {
		s.conn.SetReadDeadline(time.Now().Add(s.melody.Config.PongWait))
		s.melody.pongHandler(s)
		return nil
	})

	if s.melody.closeHandler != nil {
		s.conn.SetCloseHandler(func(code int, text string) error {
			return s.melody.closeHandler(s, code, text)
		})
	}

	for {
		t, message, err := s.conn.ReadMessage()

		if err != nil {
			s.melody.errorHandler(s, err)
			break
		}

		if s.melody.Config.ConcurrentMessageHandling {
			go s.handleMessage(t, message)
		} else {
			s.handleMessage(t, message)
		}
	}
}

func (s *Session) handleMessage(t int, message []byte) {
	switch t {
	case websocket.TextMessage:
		s.melody.messageHandler(s, message)
	case websocket.BinaryMessage:
		s.melody.messageHandlerBinary(s, message)
	}
}

// Write writes message to session.
func (s *Session) Write(msg []byte) error {
	if s.closed() {
		return ErrSessionClosed
	}

	s.writeMessage(envelope{t: websocket.TextMessage, msg: msg})

	return nil
}

// WriteBinary writes a binary message to session.
func (s *Session) WriteBinary(msg []byte) error {
	if s.closed() {
		return ErrSessionClosed
	}

	s.writeMessage(envelope{t: websocket.BinaryMessage, msg: msg})

	return nil
}

// WriteCoalesced writes a text state message tagged with a caller-provided
// business key. While the message is still waiting in this session's queue, a
// later WriteCoalesced with the same key within the same ordered interval
// replaces it with the newest value instead of queueing another slot. Ordinary
// Write/WriteBinary/Close calls are ordering barriers.
//
// The payload is copied before the call returns, so the caller may reuse or
// mutate msg afterwards.
func (s *Session) WriteCoalesced(key string, msg []byte) error {
	if s.closed() {
		return ErrSessionClosed
	}

	s.writeKeyed(key, envelope{t: websocket.TextMessage, msg: msg})

	return nil
}

// WriteBinaryCoalesced is the binary counterpart of WriteCoalesced.
func (s *Session) WriteBinaryCoalesced(key string, msg []byte) error {
	if s.closed() {
		return ErrSessionClosed
	}

	s.writeKeyed(key, envelope{t: websocket.BinaryMessage, msg: msg})

	return nil
}

// Close closes session.
func (s *Session) Close() error {
	if s.closed() {
		return ErrSessionClosed
	}

	s.queueCloseFrame(envelope{t: websocket.CloseMessage, msg: []byte{}})

	return nil
}

// CloseWithMsg closes the session with the provided payload.
// Use the FormatCloseMessage function to format a proper close message payload.
func (s *Session) CloseWithMsg(msg []byte) error {
	if s.closed() {
		return ErrSessionClosed
	}

	s.queueCloseFrame(envelope{t: websocket.CloseMessage, msg: msg})

	return nil
}

// Set is used to store a new key/value pair exclusively for this session.
// It also lazy initializes s.Keys if it was not used previously.
func (s *Session) Set(key string, value any) {
	s.rwmutex.Lock()
	defer s.rwmutex.Unlock()

	if s.Keys == nil {
		s.Keys = make(map[string]any)
	}

	s.Keys[key] = value
}

// Get returns the value for the given key, ie: (value, true).
// If the value does not exists it returns (nil, false)
func (s *Session) Get(key string) (value any, exists bool) {
	s.rwmutex.RLock()
	defer s.rwmutex.RUnlock()

	if s.Keys != nil {
		value, exists = s.Keys[key]
	}

	return
}

// MustGet returns the value for the given key if it exists, otherwise it panics.
func (s *Session) MustGet(key string) any {
	if value, exists := s.Get(key); exists {
		return value
	}

	panic("Key \"" + key + "\" does not exist")
}

// UnSet will delete the key and has no return value
func (s *Session) UnSet(key string) {
	s.rwmutex.Lock()
	defer s.rwmutex.Unlock()
	if s.Keys != nil {
		delete(s.Keys, key)
	}
}

// IsClosed returns the status of the connection.
func (s *Session) IsClosed() bool {
	return s.closed()
}

// LocalAddr returns the local addr of the connection.
func (s *Session) LocalAddr() net.Addr {
	return s.conn.LocalAddr()
}

// RemoteAddr returns the remote addr of the connection.
func (s *Session) RemoteAddr() net.Addr {
	return s.conn.RemoteAddr()
}

// WebsocketConnection returns the underlying websocket connection.
// This can be used to e.g. set/read additional websocket options or to write sychronous messages.
func (s *Session) WebsocketConnection() *websocket.Conn {
	return s.conn
}

// WriteWithDeadline writes a text message to the session with a custom write deadline.
// If deadline is 0, uses Config.WriteWait.
func (s *Session) WriteWithDeadline(msg []byte, deadline time.Duration) error {
	if s.closed() {
		return ErrSessionClosed
	}

	s.writeMessage(envelope{
		t:         websocket.TextMessage,
		msg:       msg,
		writeWait: deadline,
	})

	return nil
}

// WriteBinaryWithDeadline writes a binary message to the session with a custom write deadline.
// If deadline is 0, uses Config.WriteWait.
func (s *Session) WriteBinaryWithDeadline(msg []byte, deadline time.Duration) error {
	if s.closed() {
		return ErrSessionClosed
	}

	s.writeMessage(envelope{
		t:         websocket.BinaryMessage,
		msg:       msg,
		writeWait: deadline,
	})

	return nil
}
