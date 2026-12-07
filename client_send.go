// SPDX-FileCopyrightText: 2022-2023 The go-mail Authors
//
// SPDX-License-Identifier: MIT

package mail

import (
	"context"
	"errors"
	"io"
	"net"
	"net/textproto"
	"strings"
	"sync"
	"sync/atomic"
	"time"
)

// Send sends out the mail message using a context that cannot be cancelled.
// It shares the send logic with SendContext.
func (c *Client) Send(messages ...*Msg) error {
	return c.sendMessages(context.Background(), messages...)
}

// SendContext sends the mail messages using the given context. Unlike Send
// it can be cancelled while waiting for the SMTP server or while waiting for
// network reads and writes. Multiple Send/SendContext calls are serialized
// in the order they acquire the session. A goroutine that is still waiting
// for the session can be cancelled by its own context without affecting the
// call that currently owns the session.
func (c *Client) SendContext(ctx context.Context, messages ...*Msg) error {
	return c.sendMessages(ctx, messages...)
}

// sendMessages implements the shared send logic used by Send and SendContext.
func (c *Client) sendMessages(ctx context.Context, messages ...*Msg) error {
	if ctx == nil {
		ctx = context.Background()
	}
	if err := c.acquireSendSession(ctx); err != nil {
		return newContextSendError(err)
	}
	// The session belongs to this call from here on, including all cleanup.
	session := c.beginSendSession(ctx)

	if ctxErr := ctx.Err(); ctxErr != nil {
		c.finishAndRelease(session)
		return newContextSendError(ctxErr)
	}
	if c.connection == nil || c.smtpClient == nil {
		c.finishAndRelease(session)
		return &SendError{
			Reason:  ErrConnCheck,
			errlist: []error{ErrNoActiveConnection},
			isTemp:  isTempError(ErrNoActiveConnection),
		}
	}
	// The connection check may send a NOOP. Protocol data is then in flight,
	// so a cancellation must be able to interrupt it by closing the connection.
	session.touch()
	if err := c.checkConnWithContext(ctx); err != nil {
		c.finishAndRelease(session)
		return &SendError{Reason: ErrConnCheck, errlist: []error{err}, isTemp: isTempError(err)}
	}

	var sendErrors []*SendError
	for _, message := range messages {
		if ctx.Err() != nil {
			// The batch is stopped. Messages that have not been started keep
			// the state they had before this Send/SendContext call.
			break
		}
		sendErr, fatal := c.sendMessage(ctx, session, message)
		if sendErr != nil {
			sendErrors = append(sendErrors, sendErr)
		}
		if fatal {
			// The connection is desynchronized (or the send was cancelled).
			// Abandon it right away so that no further message can be written
			// into it and the next caller has to dial again.
			session.abandon()
			break
		}
	}

	// Release the session outside of the buffered writer's Flush. This keeps
	// a cancelled blocked Flush from observing a closed pipe while still
	// owning the session.
	c.finishAndRelease(session)

	if ctxErr := ctx.Err(); ctxErr != nil && len(sendErrors) == 0 {
		return newContextSendError(ctxErr)
	}
	return combineSendErrors(sendErrors)
}

// finishAndRelease performs the cleanup of a send session and hands the
// session to the next waiting call.
func (c *Client) finishAndRelease(session *sendSession) {
	session.finish()
	c.releaseSendSession()
}

// sendMessage sends one message and reports whether the session can still be
// used for further messages. A fatal result means the batch has to stop and
// the connection has to be considered desynchronized.
func (c *Client) sendMessage(ctx context.Context, session *sendSession, message *Msg) (*SendError, bool) {
	if message == nil {
		return nil, false
	}
	// Rebuild the result of the message for this send. Messages that are not
	// started keep their previous state, which is handled by the caller.
	message.sendError = nil
	message.isDelivered = false

	if message.encoding == NoEncoding {
		if ok, _ := c.smtpClient.Extension("8BITMIME"); !ok {
			sendErr := &SendError{Reason: ErrNoUnencoded, isTemp: false}
			message.sendError = sendErr
			return sendErr, false
		}
	}
	from, err := message.GetSender(false)
	if err != nil {
		sendErr := &SendError{Reason: ErrGetSender, errlist: []error{err}, isTemp: isTempError(err)}
		message.sendError = sendErr
		return sendErr, false
	}
	recipients, err := message.GetRecipients()
	if err != nil {
		sendErr := &SendError{Reason: ErrGetRcpts, errlist: []error{err}, isTemp: isTempError(err)}
		message.sendError = sendErr
		return sendErr, false
	}
	if ctxErr := ctx.Err(); ctxErr != nil {
		return c.failMessage(message, ctxErr)
	}

	if c.dsn {
		if c.dsnmrtype != "" {
			c.smtpClient.SetDSNMailReturnOption(string(c.dsnmrtype))
		}
	}

	// Envelope phase: MAIL FROM. From here on, protocol data is sent, so the
	// session knows that a cancellation has to close the connection.
	session.touch()
	if err = c.smtpClient.Mail(from); err != nil {
		if ctxErr := ctx.Err(); ctxErr != nil {
			return c.failMessage(message, ctxErr)
		}
		sendErr := &SendError{Reason: ErrSMTPMailFrom, errlist: []error{err}, isTemp: isTempError(err)}
		if !isSMTPReply(err) {
			// The connection is in an unknown state and cannot be reset.
			message.sendError = sendErr
			return sendErr, true
		}
		return c.resetAfterError(message, sendErr)
	}

	// Envelope phase: RCPT TO. Any rejected recipient revokes the message.
	failed := false
	rcptSendErr := &SendError{}
	rcptSendErr.errlist = make([]error, 0)
	rcptSendErr.rcpt = make([]string, 0)
	rcptNotifyOpt := strings.Join(c.dsnrntype, ",")
	c.smtpClient.SetDSNRcptNotifyOption(rcptNotifyOpt)
	for _, recipient := range recipients {
		if err = c.smtpClient.Rcpt(recipient); err != nil {
			if ctxErr := ctx.Err(); ctxErr != nil {
				return c.failMessage(message, ctxErr)
			}
			rcptSendErr.Reason = ErrSMTPRcptTo
			rcptSendErr.errlist = append(rcptSendErr.errlist, err)
			rcptSendErr.rcpt = append(rcptSendErr.rcpt, recipient)
			rcptSendErr.isTemp = isTempError(err)
			failed = true
			if !isSMTPReply(err) {
				// A broken connection cannot be recovered by a reset.
				message.sendError = rcptSendErr
				return rcptSendErr, true
			}
		}
	}
	if failed {
		message.sendError = rcptSendErr
		if resetErr := c.smtpClient.Reset(); resetErr != nil {
			if ctxErr := ctx.Err(); ctxErr != nil {
				return c.failMessage(message, ctxErr)
			}
			rcptSendErr.errlist = append(rcptSendErr.errlist, resetErr)
			if !isSMTPReply(resetErr) {
				return rcptSendErr, true
			}
		}
		return rcptSendErr, false
	}

	// DATA phase. Once DATA has been accepted (354) the client is in the
	// message body and must never try to leave it with RSET or QUIT.
	writer, err := c.smtpClient.Data()
	if err != nil {
		if ctxErr := ctx.Err(); ctxErr != nil {
			return c.failMessage(message, ctxErr)
		}
		sendErr := &SendError{Reason: ErrSMTPData, errlist: []error{err}, isTemp: isTempError(err)}
		if !isSMTPReply(err) {
			message.sendError = sendErr
			return sendErr, true
		}
		return c.resetAfterError(message, sendErr)
	}
	if ctxErr := ctx.Err(); ctxErr != nil {
		// The 354 has already been received, but not a single body byte has
		// been written. Do not send any SMTP command and do not close the
		// writer (that would emit the end-of-data marker); abandon instead.
		return c.failMessage(message, ctxErr)
	}

	// DATA body phase.
	ctxWriter := &contextWriter{ctx: ctx, writer: writer}
	if _, err = message.WriteTo(ctxWriter); err != nil {
		if ctxErr := ctx.Err(); ctxErr != nil {
			err = ctxErr
		}
		sendErr := &SendError{Reason: ErrWriteContent, errlist: []error{err}}
		if replyErr, ok := err.(*textproto.Error); ok {
			sendErr.isTemp = replyErr.Code >= 400 && replyErr.Code < 500
		}
		message.sendError = sendErr
		// A MIME writer failure leaves the connection in an unknown DATA
		// state. Stop the batch and abandon the connection.
		return sendErr, true
	}
	if ctxErr := ctx.Err(); ctxErr != nil {
		return c.failMessage(message, ctxErr)
	}

	// Final confirmation phase. Only a positive reply after the end of DATA
	// marks the message as delivered. A lost final reply must not be guessed.
	if err = writer.Close(); err != nil {
		if ctxErr := ctx.Err(); ctxErr != nil {
			return c.failMessage(message, ctxErr)
		}
		sendErr := &SendError{Reason: ErrSMTPDataClose, errlist: []error{err}, isTemp: isTempError(err)}
		if !isSMTPReply(err) {
			message.sendError = sendErr
			return sendErr, true
		}
		// The server sent a complete negative reply. The connection is still
		// in sync, so reset the transaction and keep it usable.
		return c.resetAfterError(message, sendErr)
	}
	// From here on, the server has accepted the message. It stays delivered
	// even if the following cleanup fails or the batch is cancelled.
	message.isDelivered = true

	if err = c.smtpClient.Reset(); err != nil {
		sendErr := &SendError{Reason: ErrSMTPReset, errlist: []error{err}, isTemp: isTempError(err)}
		message.sendError = sendErr
		if !isSMTPReply(err) {
			return sendErr, true
		}
		return sendErr, false
	}
	if err = c.checkConnWithContext(ctx); err != nil {
		sendErr := &SendError{Reason: ErrConnCheck, errlist: []error{err}, isTemp: isTempError(err)}
		message.sendError = sendErr
		return sendErr, ctx.Err() != nil
	}
	return nil, false
}

// resetAfterError records the given error on the message and tries to reset
// the current SMTP transaction so that the connection can be reused. It
// reports whether the session has to be abandoned.
func (c *Client) resetAfterError(message *Msg, sendErr *SendError) (*SendError, bool) {
	if resetErr := c.smtpClient.Reset(); resetErr != nil {
		sendErr.errlist = append(sendErr.errlist, resetErr)
		message.sendError = sendErr
		if !isSMTPReply(resetErr) {
			return sendErr, true
		}
	}
	message.sendError = sendErr
	return sendErr, false
}

// failMessage records a context cancellation error on the message and marks
// the session as unusable. No SMTP command is sent for the message anymore.
func (c *Client) failMessage(message *Msg, ctxErr error) (*SendError, bool) {
	sendErr := &SendError{Reason: ErrSMTPContext, errlist: []error{ctxErr}, isTemp: false}
	message.sendError = sendErr
	return sendErr, true
}

// combineSendErrors merges the errors of a batch the same way as the Send
// implementation did before.
func combineSendErrors(sendErrors []*SendError) error {
	if len(sendErrors) == 0 {
		return nil
	}
	if len(sendErrors) == 1 {
		return sendErrors[0]
	}
	returnErr := &SendError{Reason: ErrAmbiguous}
	for i := range sendErrors {
		returnErr.errlist = append(returnErr.errlist, sendErrors[i].errlist...)
		returnErr.rcpt = append(returnErr.rcpt, sendErrors[i].rcpt...)
	}
	returnErr.isTemp = sendErrors[len(sendErrors)-1].isTemp
	return returnErr
}

// newContextSendError wraps a context error into a SendError so that
// errors.Is(err, ctx.Err()) works for callers.
func newContextSendError(err error) *SendError {
	return &SendError{Reason: ErrSMTPContext, errlist: []error{err}, isTemp: false}
}

// isSMTPReply reports whether the error is a complete SMTP reply sent by the
// server. Such a reply has been fully consumed and leaves the connection in
// a recoverable state. Network errors, truncated lines and parser failures
// are not complete replies.
func isSMTPReply(err error) bool {
	var replyErr *textproto.Error
	return errors.As(err, &replyErr)
}

// contextWriter checks the context before and after writing. A cancelled
// context interrupts a blocked network write because the send session closes
// the connection of the owning call.
type contextWriter struct {
	ctx    context.Context
	writer io.Writer
}

func (w *contextWriter) Write(payload []byte) (int, error) {
	if err := w.ctx.Err(); err != nil {
		return 0, err
	}
	written, err := w.writer.Write(payload)
	if err != nil {
		if ctxErr := w.ctx.Err(); ctxErr != nil {
			return written, ctxErr
		}
	}
	return written, err
}

// acquireSendSession waits until no other Send/SendContext call owns the
// session. The wait can be cancelled by the caller's context without
// touching the connection or any message.
func (c *Client) acquireSendSession(ctx context.Context) error {
	c.sendQueueOnce.Do(func() {
		queue := make(chan struct{}, 1)
		queue <- struct{}{}
		c.sendQueue = queue
	})
	select {
	case <-c.sendQueue:
		return nil
	case <-ctx.Done():
		return ctx.Err()
	}
}

// releaseSendSession hands the session to the next waiting call.
func (c *Client) releaseSendSession() {
	c.sendQueue <- struct{}{}
}

// sendSession tracks the cancellation handler of one send call. The handler
// is fully stopped before the session is released to the next caller, so a
// stale context can never close the connection of a later send.
type sendSession struct {
	client  *Client
	conn    net.Conn
	ctx     context.Context
	stop    chan struct{}
	done    chan struct{}
	touched int32
	watched bool

	mu        sync.Mutex
	closed    bool
	abandoned bool
	finished  bool
}

// beginSendSession installs the connection deadline and the cancellation
// handler for the current send call.
func (c *Client) beginSendSession(ctx context.Context) *sendSession {
	session := &sendSession{
		client: c,
		conn:   c.connection,
		ctx:    ctx,
		stop:   make(chan struct{}),
		done:   make(chan struct{}),
	}
	if c.connection != nil {
		deadline := time.Now().Add(c.connTimeout)
		if d, ok := ctx.Deadline(); ok && d.Before(deadline) {
			deadline = d
		}
		_ = c.connection.SetDeadline(deadline)
	}
	// A session without a connection cannot block on network operations, so
	// there is no need to start the cancellation watcher for it.
	if c.connection != nil {
		go session.watch()
	} else {
		close(session.done)
	}
	return session
}

// touch marks the session as having sent protocol data.
func (s *sendSession) touch() {
	atomic.StoreInt32(&s.touched, 1)
}

// watch closes the connection if the context is cancelled while this send
// call still owns the session and has already sent protocol data. It never
// touches a later send's connection because finish() joins it before the
// session is released.
func (s *sendSession) watch() {
	defer close(s.done)
	select {
	case <-s.stop:
		return
	case <-s.ctx.Done():
		if atomic.LoadInt32(&s.touched) == 0 {
			// No protocol data has been sent (e.g. the caller cancelled
			// before the first command), so the connection stays intact.
			return
		}
		s.mu.Lock()
		if s.finished {
			s.mu.Unlock()
			return
		}
		s.abandoned = true
		conn := s.conn
		alreadyClosed := s.closed
		s.closed = true
		s.mu.Unlock()
		if !alreadyClosed && conn != nil {
			_ = conn.Close()
		}
	}
}

// abandon closes the connection of the current send call and marks it as
// unusable. It is idempotent.
func (s *sendSession) abandon() {
	s.mu.Lock()
	defer s.mu.Unlock()
	if s.abandoned {
		return
	}
	s.abandoned = true
	if !s.closed && s.conn != nil {
		_ = s.conn.Close()
		s.closed = true
	}
}

// finish stops and joins the cancellation handler. If the send was
// cancelled (or explicitly abandoned) it also drops the connection so that
// the next caller has to dial again. It is called while the session is still
// owned by this call.
func (s *sendSession) finish() {
	s.mu.Lock()
	s.finished = true
	s.mu.Unlock()
	close(s.stop)
	<-s.done

	if s.ctx.Err() != nil {
		s.abandon()
	}
	s.mu.Lock()
	abandoned := s.abandoned
	s.mu.Unlock()
	if abandoned {
		s.client.connection = nil
		s.client.smtpClient = nil
	}
}
