// SPDX-FileCopyrightText: 2022-2023 The go-mail Authors
//
// SPDX-License-Identifier: MIT

package mail

import (
	"context"
	"errors"
	"fmt"
	"io"
	"net"
	"strings"
	"sync"
	"testing"
	"time"

	"github.com/wneessen/go-mail/task_support/taskcheck"
)

// TestSendContextQueue verifies that Send/SendContext calls are serialized
// in the order they acquire the session and that a waiting call can be
// cancelled by its own context without affecting the current owner.
func TestSendContextQueue(t *testing.T) {
	taskcheck.Run(t, func(c *taskcheck.C) {
		conn, fixture, trace := newContextSMTPFixture(t)
		client := newContextTestClient(t, conn)
		t.Cleanup(func() { _ = conn.Close() })

		first := contextTestMessage(t, "first", "first body")
		second := contextTestMessage(t, "second", "second body")
		late := contextTestMessage(t, "late", "late body")

		// The first message blocks in its final reply, holding the session.
		fixture.blockFinal = make(chan struct{})
		firstDone := make(chan error, 1)
		go func() { firstDone <- client.SendContext(context.Background(), first) }()
		waitForSignal(t, fixture.finalSeen, "first send final reply")

		c.Check(client.connection != nil, "connection lost while first send owns the session")
		c.Check(!second.IsDelivered(), "queued message must not be delivered before its turn")

		// A second caller queues behind the first.
		secondDone := make(chan error, 1)
		go func() { secondDone <- client.SendContext(context.Background(), second) }()

		// A third caller queues as well but gives up while waiting.
		waitCtx, waitCancel := context.WithCancel(context.Background())
		waitDone := make(chan error, 1)
		go func() { waitDone <- client.SendContext(waitCtx, late) }()
		waitCancel()

		select {
		case err := <-waitDone:
			c.Check(errors.Is(err, context.Canceled), "cancelled waiter error %v is not context.Canceled", err)
		case <-time.After(3 * time.Second):
			t.Fatal("cancelled waiter did not return")
		}
		c.Check(!late.IsDelivered(), "message of cancelled waiter must not be delivered")
		c.Check(!late.HasSendError(), "message of cancelled waiter must keep its state")

		close(fixture.blockFinal)
		select {
		case err := <-firstDone:
			c.Check(err == nil, "first send failed: %v", err)
		case <-time.After(3 * time.Second):
			t.Fatal("first send did not finish")
		}
		c.Check(first.IsDelivered(), "first message not delivered")

		select {
		case err := <-secondDone:
			c.Check(err == nil, "second send failed: %v", err)
		case <-time.After(3 * time.Second):
			t.Fatal("second send did not finish")
		}
		c.Check(second.IsDelivered(), "second message not delivered")

		// The cancelled waiter never sent anything.
		mails := trace.commandsContaining("MAIL")
		c.Check(len(mails) == 2, "expected 2 MAIL commands, got %d (%v)", len(mails), mails)
		bodies := trace.bodyCount()
		c.Check(bodies == 2, "expected 2 bodies, got %d", bodies)
		if bodies == 2 {
			c.Check(strings.Contains(trace.bodyAt(0), "first body"), "first body not received first")
			c.Check(strings.Contains(trace.bodyAt(1), "second body"), "second body not received second")
		}
		quits := trace.commandsContaining("QUIT")
		c.Check(len(quits) == 0, "unexpected QUIT after plain sends: %v", quits)

		if err := client.Close(); err != nil {
			c.Check(false, "close failed: %v", err)
		}
	})
}

// TestSendContextPhases verifies cancellation and error handling in the
// envelope, DATA body and final confirmation phases.
func TestSendContextPhases(t *testing.T) {
	taskcheck.Run(t, func(c *taskcheck.C) {
		// Phase 1: cancellation while waiting for the final confirmation.
		t.Run("FinalConfirmationCancelled", func(t *testing.T) {
			conn, fixture, _ := newContextSMTPFixture(t)
			client := newContextTestClient(t, conn)
			t.Cleanup(func() { _ = conn.Close() })
			msg := contextTestMessage(t, "waiting", "waiting body")

			fixture.blockFinal = make(chan struct{})
			ctx, cancel := context.WithCancel(context.Background())
			done := make(chan error, 1)
			go func() { done <- client.SendContext(ctx, msg) }()
			waitForSignal(t, fixture.finalSeen, "final reply phase")

			cancel()
			select {
			case err := <-done:
				c.Check(errors.Is(err, context.Canceled), "final phase error %v is not context.Canceled", err)
			case <-time.After(3 * time.Second):
				t.Fatal("send did not return after cancellation")
			}
			c.Check(!msg.IsDelivered(), "message with lost final reply must not be delivered")
			c.Check(msg.HasSendError(), "message with lost final reply must record an error")
			close(fixture.blockFinal)
			_ = conn.Close()
		})

		// Phase 2: cancellation while waiting for the RCPT reply.
		t.Run("RCPTReplyCancelled", func(t *testing.T) {
			conn, fixture, trace := newContextSMTPFixture(t)
			client := newContextTestClient(t, conn)
			t.Cleanup(func() { _ = conn.Close() })
			msg := contextTestMessage(t, "rcpt", "rcpt body")

			fixture.blockRcpt = make(chan struct{})
			ctx, cancel := context.WithCancel(context.Background())
			done := make(chan error, 1)
			go func() { done <- client.SendContext(ctx, msg) }()
			waitForSignal(t, fixture.rcptSeen, "RCPT reply phase")

			cancel()
			select {
			case err := <-done:
				c.Check(errors.Is(err, context.Canceled), "RCPT phase error %v is not context.Canceled", err)
			case <-time.After(3 * time.Second):
				t.Fatal("send did not return after RCPT cancellation")
			}
			c.Check(!msg.IsDelivered(), "cancelled RCPT message must not be delivered")
			close(fixture.blockRcpt)
			_ = conn.Close()
			c.Check(len(trace.commandsContaining("DATA")) == 0, "no DATA command expected")
			c.Check(len(trace.commandsContaining("RSET")) == 0, "no RSET command expected")
		})

		// Phase 3: cancellation while the body write is blocked.
		t.Run("BodyWriteCancelled", func(t *testing.T) {
			rawConn, fixture, trace := newContextSMTPFixture(t)
			counted := &countingConn{Conn: rawConn}
			client := newContextTestClient(t, counted)
			msg := contextTestMessage(t, "body", "body body")
			follow := contextTestMessage(t, "after", "after body")

			fixture.blockBody = make(chan struct{})
			ctx, cancel := context.WithCancel(context.Background())
			done := make(chan error, 1)
			go func() { done <- client.SendContext(ctx, msg, follow) }()
			waitForSignal(t, fixture.bodySeen, "DATA body phase")
			// Give the writer time to actually block on the unconsumed body.
			time.Sleep(20 * time.Millisecond)

			cancel()
			select {
			case err := <-done:
				c.Check(errors.Is(err, context.Canceled), "body phase error %v is not context.Canceled", err)
			case <-time.After(3 * time.Second):
				t.Fatal("send did not return after body cancellation")
			}
			c.Check(!msg.IsDelivered(), "body phase message must not be delivered")
			c.Check(msg.HasSendError(), "body phase message must record an error")
			c.Check(!follow.IsDelivered(), "following message must not be delivered")
			c.Check(!follow.HasSendError(), "following message must keep its state")

			closeCtxCount := counted.closeCount()
			c.Check(closeCtxCount == 1, "cancellation must close the connection exactly once, got %d", closeCtxCount)
			close(fixture.blockBody)
			_ = counted.Close()

			// The abandoned connection must never receive a MAIL command for
			// the following message, and no RSET/QUIT may leave the DATA body.
			mails := trace.commandsContaining("MAIL")
			c.Check(len(mails) == 1, "expected exactly 1 MAIL command, got %d (%v)", len(mails), mails)
			c.Check(len(trace.commandsContaining("RSET")) == 0, "RSET must not be sent after a DATA phase cancellation")
			c.Check(len(trace.commandsContaining("QUIT")) == 0, "QUIT must not be sent after a DATA phase cancellation")
			c.Check(client.connection == nil, "cancelled connection must be abandoned for redial")
		})

		// Phase 4: cancellation while waiting for the DATA reply. The client
		// must neither reset nor quit and the batch must stop.
		t.Run("DATAWaitCancelled", func(t *testing.T) {
			conn, fixture, trace := newContextSMTPFixture(t)
			client := newContextTestClient(t, conn)
			t.Cleanup(func() { _ = conn.Close() })
			first := contextTestMessage(t, "datawait", "datawait body")
			second := contextTestMessage(t, "datanext", "datanext body")

			fixture.blockDataReply = make(chan struct{})
			ctx, cancel := context.WithCancel(context.Background())
			done := make(chan error, 1)
			go func() { done <- client.SendContext(ctx, first, second) }()
			waitForSignal(t, fixture.dataSeen, "DATA reply phase")

			cancel()
			select {
			case err := <-done:
				c.Check(errors.Is(err, context.Canceled), "DATA reply phase error %v is not context.Canceled", err)
			case <-time.After(3 * time.Second):
				t.Fatal("send did not return after DATA reply cancellation")
			}
			c.Check(!first.IsDelivered(), "DATA reply cancelled message must not be delivered")
			c.Check(first.HasSendError(), "DATA reply cancelled message must record an error")
			c.Check(!second.HasSendError(), "following message must keep its state")
			close(fixture.blockDataReply)
			_ = conn.Close()
			c.Check(len(trace.commandsContaining("MAIL")) == 1, "following message must not be sent")
			c.Check(len(trace.commandsContaining("RSET")) == 0, "RSET must not be sent after DATA reply cancellation")
			c.Check(client.connection == nil, "cancelled connection must be abandoned")
		})

		// Phase 5b: a normal rejection of the final reply must fail the
		// message but keep the connection usable for the next message.
		t.Run("RejectedFinalReplyKeepsConnection", func(t *testing.T) {
			conn, fixture, trace := newContextSMTPFixture(t)
			client := newContextTestClient(t, conn)
			t.Cleanup(func() { _ = conn.Close() })
			rejected := contextTestMessage(t, "rejected", "rejected body")
			accepted := contextTestMessage(t, "accepted", "accepted body")
			fixture.finalReply <- "554 refused"
			err := client.Send(rejected)
			c.Check(err != nil, "a rejected final reply must fail the message")
			var rejectedErr *SendError
			c.Check(errors.As(err, &rejectedErr) && rejectedErr.Reason == ErrSMTPDataClose,
				"rejected final reply must be ErrSMTPDataClose, got %v", err)
			c.Check(!rejected.IsDelivered(), "rejected message must not be delivered")
			c.Check(rejected.HasSendError(), "rejected message must record its error")
			if err := client.Send(accepted); err != nil {
				c.Check(false, "follow-up send after a final reply rejection failed: %v", err)
			}
			c.Check(accepted.IsDelivered(), "follow-up message must be delivered")
			c.Check(len(trace.commandsContaining("RSET")) >= 1, "a rejection must reset the transaction")
		})

		// Phase 5: a normal SMTP rejection of a recipient must fail the
		// message but keep the connection usable for the next message.
		t.Run("RejectedRecipientKeepsConnection", func(t *testing.T) {
			conn, fixture, trace := newContextSMTPFixture(t)
			client := newContextTestClient(t, conn)
			t.Cleanup(func() { _ = conn.Close() })
			rejected := contextTestMessage(t, "rejected", "rejected body")
			accepted := contextTestMessage(t, "accepted", "accepted body")
			fixture.rcptReply <- "554 no such user"
			err := client.Send(rejected)
			c.Check(err != nil, "a rejected recipient must fail the message")
			var rejectedErr *SendError
			c.Check(errors.As(err, &rejectedErr) && rejectedErr.Reason == ErrSMTPRcptTo,
				"rejected recipient must be ErrSMTPRcptTo, got %v", err)
			c.Check(!rejected.IsDelivered(), "rejected message must not be delivered")
			c.Check(rejected.HasSendError(), "rejected message must record its error")
			if err := client.Send(accepted); err != nil {
				c.Check(false, "follow-up send after a normal rejection failed: %v", err)
			}
			c.Check(accepted.IsDelivered(), "follow-up message must be delivered")
			c.Check(len(trace.commandsContaining("RSET")) >= 1, "a rejection must reset the transaction")
		})

		// Phase 6: a MIME writer failure stops the batch and abandons the
		// connection, so the following message never enters the same DATA.
		t.Run("MIMEWriterFailureAbandonsConnection", func(t *testing.T) {
			conn, fixture, trace := newContextSMTPFixture(t)
			client := newContextTestClient(t, conn)
			follow := contextTestMessage(t, "after", "after body")
			failing := contextTestMessage(t, "failing", "failing body")
			failing.SetBodyWriter(TypeTextPlain, func(w io.Writer) (int64, error) {
				_, _ = io.WriteString(w, "partial body")
				return 0, fmt.Errorf("business writer failed")
			})
			err := client.Send(failing, follow)
			c.Check(err != nil, "a MIME writer failure must be returned")
			c.Check(!failing.IsDelivered(), "message with MIME writer failure must not be delivered")
			c.Check(failing.HasSendError(), "message with MIME writer failure must record an error")
			c.Check(!follow.HasSendError(), "following message must keep its state")
			c.Check(client.connection == nil, "connection must be abandoned after a MIME writer failure")
			_ = fixture
			_ = conn
			mails := trace.commandsContaining("MAIL")
			c.Check(len(mails) == 1, "following message must not be attempted after failure: %v", mails)
		})

		// Phase 7: a lost final reply (connection drop) is not success.
		t.Run("FinalReplyLostAbandonsConnection", func(t *testing.T) {
			conn, fixture, _ := newContextSMTPFixture(t)
			client := newContextTestClient(t, conn)
			msg := contextTestMessage(t, "lost", "lost body")
			fixture.blockFinal = make(chan struct{})
			done := make(chan error, 1)
			go func() { done <- client.Send(msg) }()
			waitForSignal(t, fixture.finalSeen, "final reply phase")
			_ = conn.Close()
			select {
			case err := <-done:
				c.Check(err != nil, "lost final reply must return an error")
			case <-time.After(3 * time.Second):
				t.Fatal("send did not return after connection drop")
			}
			c.Check(!msg.IsDelivered(), "message with lost final reply must not be delivered")
			c.Check(client.connection == nil, "connection must be abandoned after a lost final reply")
			close(fixture.blockFinal)
		})

		// Phase 8: a message whose final reply was accepted stays delivered
		// even if the connection fails during its cleanup.
		t.Run("AcceptedPrefixStaysDelivered", func(t *testing.T) {
			conn, fixture, _ := newContextSMTPFixture(t)
			client := newContextTestClient(t, conn)
			t.Cleanup(func() { _ = conn.Close() })
			fixture.blockReset = make(chan struct{})
			prefix := contextTestMessage(t, "keep", "keep body")
			follow := contextTestMessage(t, "suffix", "suffix body")
			done := make(chan error, 1)
			go func() { done <- client.Send(prefix, follow) }()
			waitForSignal(t, fixture.resetSeen, "RSET phase after accepted reply")
			// Fail the connection while the cleanup RSET is still pending.
			_ = conn.Close()
			close(fixture.blockReset)
			select {
			case <-done:
			case <-time.After(3 * time.Second):
				t.Fatal("send did not return after cleanup failure")
			}
			c.Check(prefix.IsDelivered(), "accepted message must stay delivered after cleanup failure")
			c.Check(!follow.HasSendError(), "following message must keep its state")
			c.Check(!follow.IsDelivered(), "following message must not be delivered")
		})

		// Phase 10: a Send call on a client without a connection fails without
		// blocking on a cancelled context and without touching a message.
		t.Run("NoConnection", func(t *testing.T) {
			client, err := NewClient("example.test",
				WithTLSPolicy(NoTLS),
				WithoutNoop(),
				WithTimeout(5*time.Second))
			if err != nil {
				t.Fatal(err)
			}
			msg := contextTestMessage(t, "none", "none body")
			err = client.Send(msg)
			c.Check(errors.Is(err, ErrNoActiveConnection), "missing connection error %v is not ErrNoActiveConnection", err)
			c.Check(!msg.HasSendError(), "message must keep its state when there is no connection")
			ctx, cancel := context.WithCancel(context.Background())
			cancel()
			err = client.SendContext(ctx, msg)
			c.Check(errors.Is(err, context.Canceled), "cancelled context without connection error %v is not context.Canceled", err)
			c.Check(!msg.HasSendError(), "message must keep its state for a cancelled call")
		})

		// Phase 11: DialAndSendWithContext carries the context through the
		// handshake and the send.
		t.Run("DialAndSendWithContextCarriesContext", func(t *testing.T) {
			conn, fixture, trace := newContextSMTPFixture(t)
			client, err := NewClient("example.test",
				WithTLSPolicy(NoTLS),
				WithoutNoop(),
				WithTimeout(5*time.Second),
				WithDialContextFunc(func(context.Context, string, string) (net.Conn, error) {
					return conn, nil
				}))
			if err != nil {
				t.Fatal(err)
			}
			msg := contextTestMessage(t, "dialsend", "dialsend body")

			fixture.blockFinal = make(chan struct{})
			ctx, cancel := context.WithCancel(context.Background())
			done := make(chan error, 1)
			go func() { done <- client.DialAndSendWithContext(ctx, msg) }()
			waitForSignal(t, fixture.finalSeen, "dial and send final reply")
			cancel()
			select {
			case err := <-done:
				c.Check(errors.Is(err, context.Canceled), "DialAndSendWithContext error %v is not context.Canceled", err)
			case <-time.After(3 * time.Second):
				t.Fatal("DialAndSendWithContext did not return after cancellation")
			}
			c.Check(!msg.IsDelivered(), "cancelled DialAndSendWithContext must not deliver")
			close(fixture.blockFinal)
			_ = conn.Close()

			// A context cancelled before the handshake is not ignored.
			conn2, _, _ := newContextSMTPFixture(t)
			client.dialContextFunc = func(context.Context, string, string) (net.Conn, error) {
				return conn2, nil
			}
			ctx2, cancel2 := context.WithCancel(context.Background())
			cancel2()
			err = client.DialAndSendWithContext(ctx2, contextTestMessage(t, "never", "never body"))
			c.Check(err != nil, "already-cancelled context must fail DialAndSendWithContext")
			_ = conn2.Close()
			c.Check(len(trace.commandsContaining("MAIL")) == 1, "cancelled send must stop after the first message")
		})
	})
}

// TestSendContextReuse verifies that a normal send keeps the connection
// reusable and that a cancelled send allows a fresh Dial. It also checks
// that a stale cancelled context never affects the next send.
func TestSendContextReuse(t *testing.T) {
	taskcheck.Run(t, func(c *taskcheck.C) {
		// A cancelled session must abandon the old connection and allow a
		// redial. A late cancellation of the old context must not touch the
		// connection used by the next send.
		conn1, fixture1, _ := newContextSMTPFixture(t)
		client := newContextTestClient(t, conn1)
		msg1 := contextTestMessage(t, "cancel", "cancel body")
		msg2 := contextTestMessage(t, "second", "second body")

		fixture1.blockFinal = make(chan struct{})
		ctx1, cancel1 := context.WithCancel(context.Background())
		firstDone := make(chan error, 1)
		go func() { firstDone <- client.SendContext(ctx1, msg1) }()
		waitForSignal(t, fixture1.finalSeen, "first final reply")
		cancel1()
		select {
		case err := <-firstDone:
			c.Check(errors.Is(err, context.Canceled), "cancelled send error %v is not context.Canceled", err)
		case <-time.After(3 * time.Second):
			t.Fatal("cancelled send did not return")
		}
		c.Check(client.connection == nil, "cancelled send must drop the connection")
		_ = conn1.Close()
		close(fixture1.blockFinal)

		// Re-dialing is required and must use a new connection.
		var dials int
		var dialMu sync.Mutex
		conn2, fixture2, trace2 := newContextSMTPFixture(t)
		client.dialContextFunc = func(context.Context, string, string) (net.Conn, error) {
			dialMu.Lock()
			defer dialMu.Unlock()
			dials++
			return conn2, nil
		}
		if err := client.DialWithContext(context.Background()); err != nil {
			c.Check(false, "redial failed: %v", err)
		}
		c.Check(dials >= 1, "redial must dial again")
		t.Cleanup(func() { _ = conn2.Close() })

		// The old context is already cancelled. The next send must not be
		// affected by a late cancellation of it.
		fixture2.blockFinal = make(chan struct{})
		secondDone := make(chan error, 1)
		go func() { secondDone <- client.Send(msg2) }()
		waitForSignal(t, fixture2.finalSeen, "second final reply")
		cancel1()
		close(fixture2.blockFinal)
		select {
		case err := <-secondDone:
			c.Check(err == nil, "second send after redial failed: %v", err)
		case <-time.After(3 * time.Second):
			t.Fatal("second send after redial did not finish")
		}
		c.Check(msg2.IsDelivered(), "second message after redial not delivered")
		c.Check(client.connection != nil, "stale cancellation must not close the new connection")
		c.Check(len(trace2.commandsContaining("MAIL")) == 1, "new connection must only see its own MAIL")

		// A normal send keeps the session and the connection usable.
		msg3 := contextTestMessage(t, "third", "third body")
		if err := client.Send(msg3); err != nil {
			c.Check(false, "third send failed: %v", err)
		}
		c.Check(msg3.IsDelivered(), "third message not delivered")
		c.Check(client.connection != nil, "connection must stay usable after normal sends")
		if err := client.Close(); err != nil {
			c.Check(false, "close failed: %v", err)
		}
	})
}
